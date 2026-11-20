#include "WindowStreams.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>

// PipeWire's headers include <math.h> inside extern "C", and on our include
// path that name is Gibson's math.h. Including it here first makes theirs a
// no-op; they then need from the C one only these.
#include "math.h"
using std::isinf;
using std::isnormal;
using std::signbit;

#include <pipewire/pipewire.h>
#include <spa/buffer/meta.h>
#include <spa/param/video/format-utils.h>
#include <spa/pod/builder.h>

namespace Gibson
{
    namespace
    {
        constexpr const char* ScreenCastName = "org.gnome.Mutter.ScreenCast";
        constexpr const char* ScreenCastPath = "/org/gnome/Mutter/ScreenCast";
        constexpr const char* ScreenCastInterface = "org.gnome.Mutter.ScreenCast";
        constexpr const char* SessionInterface = "org.gnome.Mutter.ScreenCast.Session";
        constexpr const char* StreamInterface = "org.gnome.Mutter.ScreenCast.Stream";
        constexpr int MaxFramesPerSecond = 5;
        // How the shell shows it: as recording, which has no Stop Sharing button
        // that would end every stream at once. The indicator itself stays.
        constexpr const char* RecordingProperty = "is-recording";
        // Hidden: the pointer is not part of a window's picture.
        constexpr guint32 CursorHidden = 0;
        constexpr guint32 AnyWindowSize = 16384;
        constexpr int MinBuffers = 2;
        constexpr int MaxBuffers = 3;
    }

    struct WindowStreams::Stream
    {
        WindowStreams* owner{};
        uint64_t id{};
        GDBusConnection* bus{};
        // Closed while a reply was on its way; whoever gets the reply cleans up.
        bool closed{};
        std::string session;
        guint closedSignal{};
        guint addedSignal{};

        // Touched on PipeWire's thread once connected.
        pw_stream* stream{};
        spa_hook listener{};
        spa_video_info_raw format{};

        ~Stream() { g_clear_object(&bus); }
    };

    namespace
    {
        using Stream = WindowStreams::Stream;
        using Reply = std::function<void(GVariant* reply, const char* error)>;

        void Call(GDBusConnection* bus, const std::string& path, const char* interface, const char* method, GVariant* parameters, Reply reply)
        {
            g_dbus_connection_call(bus, ScreenCastName, path.c_str(), interface, method, parameters, nullptr, G_DBUS_CALL_FLAGS_NO_AUTO_START, -1, nullptr,
                [](GObject* source, GAsyncResult* result, gpointer data) {
                    std::unique_ptr<Reply> reply{static_cast<Reply*>(data)};
                    g_autoptr(GError) error = nullptr;
                    g_autoptr(GVariant) ret = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, &error);
                    (*reply)(ret, error ? error->message : nullptr);
                },
                new Reply{std::move(reply)});
        }

        void StopSession(GDBusConnection* bus, const std::string& session)
        {
            if (!session.empty())
            {
                // Nothing to do if it fails: the session is gone already.
                Call(bus, session, SessionInterface, "Stop", nullptr, [](GVariant*, const char*) {});
            }
        }

        std::string ObjectPathFrom(GVariant* reply)
        {
            const char* path = nullptr;
            g_variant_get(reply, "(&o)", &path);
            return path;
        }

        void OnParamChanged(void* data, uint32_t id, const spa_pod* param)
        {
            auto* self = static_cast<Stream*>(data);
            if (param == nullptr || id != SPA_PARAM_Format || spa_format_video_raw_parse(param, &self->format) < 0)
            {
                return;
            }
            // Mapped memory only, and where in the buffer the window is: Mutter
            // sends a monitor-sized buffer with the window in its corner. Each
            // buffer is that big and only the newest is ever read, so few of them.
            uint8_t storage[256];
            spa_pod_builder builder = SPA_POD_BUILDER_INIT(storage, sizeof(storage));
            const spa_pod* params[2];
            params[0] = static_cast<const spa_pod*>(spa_pod_builder_add_object(&builder, SPA_TYPE_OBJECT_ParamBuffers, SPA_PARAM_Buffers,
                SPA_PARAM_BUFFERS_buffers, SPA_POD_CHOICE_RANGE_Int(MinBuffers, MinBuffers, MaxBuffers), SPA_PARAM_BUFFERS_dataType, SPA_POD_CHOICE_FLAGS_Int((1 << SPA_DATA_MemFd) | (1 << SPA_DATA_MemPtr))));
            params[1] = static_cast<const spa_pod*>(spa_pod_builder_add_object(&builder, SPA_TYPE_OBJECT_ParamMeta, SPA_PARAM_Meta, SPA_PARAM_META_type,
                SPA_POD_Id(SPA_META_VideoCrop), SPA_PARAM_META_size, SPA_POD_Int(sizeof(spa_meta_region))));
            pw_stream_update_params(self->stream, params, 2);
        }

        std::shared_ptr<ThumbImage> ImageOf(const Stream& self, const spa_buffer& buffer)
        {
            const spa_data& data = buffer.datas[0];
            if (buffer.n_datas < 1 || data.data == nullptr || data.chunk == nullptr || (data.chunk->flags & SPA_CHUNK_FLAG_CORRUPTED) != 0 ||
                data.chunk->offset >= data.maxsize)
            {
                return nullptr;
            }
            const int width = static_cast<int>(self.format.size.width);
            const int height = static_cast<int>(self.format.size.height);
            FrameCrop crop{0, 0, width, height};
            const auto* region = static_cast<const spa_meta_region*>(spa_buffer_find_meta_data(&buffer, SPA_META_VideoCrop, sizeof(spa_meta_region)));
            if (region && spa_meta_region_is_valid(region))
            {
                crop = {region->region.position.x, region->region.position.y, static_cast<int>(region->region.size.width),
                    static_cast<int>(region->region.size.height)};
            }
            const auto* pixels = static_cast<const uint8_t*>(data.data) + data.chunk->offset;
            const size_t size = std::min<size_t>(data.chunk->size, data.maxsize - data.chunk->offset);
            const int stride = data.chunk->stride != 0 ? data.chunk->stride : width * 4;
            return ScaleWindowFrame(pixels, size, stride, width, height, crop, self.format.format == SPA_VIDEO_FORMAT_BGRA, self.owner->MaxPixels());
        }
    }

    WindowStreams::WindowStreams(FrameHandler frame, EndedHandler ended, int maxPixels)
        : m_frame{std::move(frame)}
        , m_ended{std::move(ended)}
        , m_maxPixels{maxPixels}
        , m_bus{g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr)}
    {
    }

    WindowStreams::~WindowStreams()
    {
        SetWanted({});
        StopPipeWire();
        {
            std::lock_guard lock{m_mutex};
            if (m_drain)
            {
                g_source_remove(m_drain);
                m_drain = 0;
            }
        }
        g_clear_object(&m_bus);
    }

    void WindowStreams::SetWanted(const std::vector<uint64_t>& ids)
    {
        const std::set<uint64_t> wanted{ids.begin(), ids.end()};
        std::erase_if(m_gone, [&](uint64_t id) { return wanted.count(id) == 0; });
        for (auto it = m_streams.begin(); it != m_streams.end();)
        {
            if (wanted.count(it->first) == 0)
            {
                Close(it->second);
                it = m_streams.erase(it);
            }
            else
            {
                ++it;
            }
        }
        if (m_bus == nullptr)
        {
            return;
        }
        for (const uint64_t id : wanted)
        {
            if (m_streams.count(id) == 0 && m_gone.count(id) == 0)
            {
                Open(id);
            }
        }
        if (m_streams.empty())
        {
            StopPipeWire();
        }
    }

    void WindowStreams::Open(uint64_t id)
    {
        auto stream = std::make_shared<Stream>();
        stream->owner = this;
        stream->id = id;
        stream->bus = G_DBUS_CONNECTION(g_object_ref(m_bus));
        m_streams[id] = stream;

        GVariantBuilder properties;
        g_variant_builder_init(&properties, G_VARIANT_TYPE("a{sv}"));
        g_variant_builder_add(&properties, "{sv}", RecordingProperty, g_variant_new_boolean(TRUE));
        Call(m_bus, ScreenCastPath, ScreenCastInterface, "CreateSession", g_variant_new("(a{sv})", &properties), [stream](GVariant* reply, const char* error) {
            if (stream->closed)
            {
                if (reply)
                {
                    StopSession(stream->bus, ObjectPathFrom(reply));
                }
                return;
            }
            if (error)
            {
                std::cerr << "cannot capture window " << stream->id << ": " << error << std::endl;
                stream->owner->OnStreamGone(stream->id);
                return;
            }
            stream->session = ObjectPathFrom(reply);
            stream->closedSignal = g_dbus_connection_signal_subscribe(stream->bus, ScreenCastName, SessionInterface, "Closed", stream->session.c_str(), nullptr,
                G_DBUS_SIGNAL_FLAGS_NONE,
                [](GDBusConnection*, const char*, const char*, const char*, const char*, GVariant*, gpointer data) {
                    const auto* self = static_cast<Stream*>(data);
                    self->owner->OnStreamGone(self->id);
                },
                stream.get(), nullptr);

            GVariantBuilder source;
            g_variant_builder_init(&source, G_VARIANT_TYPE("a{sv}"));
            g_variant_builder_add(&source, "{sv}", "window-id", g_variant_new_uint64(stream->id));
            g_variant_builder_add(&source, "{sv}", "cursor-mode", g_variant_new_uint32(CursorHidden));
            Call(stream->bus, stream->session, SessionInterface, "RecordWindow", g_variant_new("(a{sv})", &source), [stream](GVariant* reply, const char* error) {
                if (stream->closed)
                {
                    return;
                }
                if (error)
                {
                    // Usually a window that closed a moment ago.
                    std::cerr << "cannot capture window " << stream->id << ": " << error << std::endl;
                    stream->owner->OnStreamGone(stream->id);
                    return;
                }
                const std::string path = ObjectPathFrom(reply);
                // Told before Start, which is what makes Mutter send it.
                stream->addedSignal = g_dbus_connection_signal_subscribe(stream->bus, ScreenCastName, StreamInterface, "PipeWireStreamAdded", path.c_str(), nullptr,
                    G_DBUS_SIGNAL_FLAGS_NONE,
                    [](GDBusConnection*, const char*, const char*, const char*, const char*, GVariant* parameters, gpointer data) {
                        auto* self = static_cast<Stream*>(data);
                        guint32 node = 0;
                        g_variant_get(parameters, "(u)", &node);
                        const auto found = self->owner->m_streams.find(self->id);
                        if (found != self->owner->m_streams.end() && found->second.get() == self)
                        {
                            self->owner->OnStreamReady(found->second, node);
                        }
                    },
                    stream.get(), nullptr);
                Call(stream->bus, stream->session, SessionInterface, "Start", nullptr, [stream](GVariant*, const char* error) {
                    if (error && !stream->closed)
                    {
                        std::cerr << "cannot capture window " << stream->id << ": " << error << std::endl;
                        stream->owner->OnStreamGone(stream->id);
                    }
                });
            });
        });
    }

    void WindowStreams::Close(const std::shared_ptr<Stream>& stream)
    {
        stream->closed = true;
        if (stream->closedSignal)
        {
            g_dbus_connection_signal_unsubscribe(stream->bus, stream->closedSignal);
            stream->closedSignal = 0;
        }
        if (stream->addedSignal)
        {
            g_dbus_connection_signal_unsubscribe(stream->bus, stream->addedSignal);
            stream->addedSignal = 0;
        }
        if (stream->stream)
        {
            pw_thread_loop_lock(m_loop);
            spa_hook_remove(&stream->listener);
            pw_stream_destroy(stream->stream);
            stream->stream = nullptr;
            pw_thread_loop_unlock(m_loop);
        }
        StopSession(stream->bus, stream->session);
    }

    bool WindowStreams::StartPipeWire()
    {
        if (m_core)
        {
            return true;
        }
        static const bool initialized = [] {
            pw_init(nullptr, nullptr);
            return true;
        }();
        (void)initialized;
        m_loop = pw_thread_loop_new("gibson-windows", nullptr);
        m_context = m_loop ? pw_context_new(pw_thread_loop_get_loop(m_loop), nullptr, 0) : nullptr;
        if (m_context == nullptr || pw_thread_loop_start(m_loop) < 0)
        {
            StopPipeWire();
            return false;
        }
        pw_thread_loop_lock(m_loop);
        m_core = pw_context_connect(m_context, nullptr, 0);
        pw_thread_loop_unlock(m_loop);
        if (m_core == nullptr)
        {
            StopPipeWire();
            return false;
        }
        return true;
    }

    void WindowStreams::StopPipeWire()
    {
        if (m_loop)
        {
            pw_thread_loop_stop(m_loop);
        }
        if (m_core)
        {
            pw_core_disconnect(m_core);
            m_core = nullptr;
        }
        if (m_context)
        {
            pw_context_destroy(m_context);
            m_context = nullptr;
        }
        if (m_loop)
        {
            pw_thread_loop_destroy(m_loop);
            m_loop = nullptr;
        }
    }

    void WindowStreams::OnStreamReady(const std::shared_ptr<Stream>& stream, uint32_t node)
    {
        if (stream->stream || !StartPipeWire())
        {
            if (!stream->stream)
            {
                std::cerr << "cannot reach PipeWire to capture windows" << std::endl;
                OnStreamGone(stream->id);
            }
            return;
        }
        static const pw_stream_events events = [] {
            pw_stream_events e{};
            e.version = PW_VERSION_STREAM_EVENTS;
            e.param_changed = OnParamChanged;
            e.state_changed = [](void* data, pw_stream_state, pw_stream_state state, const char* error) {
                auto* self = static_cast<Stream*>(data);
                if (state == PW_STREAM_STATE_ERROR)
                {
                    std::cerr << "window capture failed: " << (error ? error : "unknown error") << std::endl;
                    self->owner->DeliverEnded(self->id);
                }
            };
            e.process = [](void* data) {
                auto* self = static_cast<Stream*>(data);
                pw_buffer* buffer = pw_stream_dequeue_buffer(self->stream);
                if (buffer == nullptr)
                {
                    return;
                }
                std::shared_ptr<ThumbImage> image = ImageOf(*self, *buffer->buffer);
                pw_stream_queue_buffer(self->stream, buffer);
                if (image)
                {
                    self->owner->Deliver(self->id, std::move(image));
                }
            };
            return e;
        }();

        uint8_t storage[512];
        spa_pod_builder builder = SPA_POD_BUILDER_INIT(storage, sizeof(storage));
        spa_rectangle minSize = SPA_RECTANGLE(1, 1), defaultSize = SPA_RECTANGLE(1920, 1080), maxSize = SPA_RECTANGLE(AnyWindowSize, AnyWindowSize);
        spa_fraction variable = SPA_FRACTION(0, 1), slowest = SPA_FRACTION(1, 1), fastest = SPA_FRACTION(MaxFramesPerSecond, 1);
        // No modifiers offered, so shared memory: what the images are scaled from anyway.
        const spa_pod* params[1];
        params[0] = static_cast<const spa_pod*>(spa_pod_builder_add_object(&builder, SPA_TYPE_OBJECT_Format, SPA_PARAM_EnumFormat, SPA_FORMAT_mediaType,
            SPA_POD_Id(SPA_MEDIA_TYPE_video), SPA_FORMAT_mediaSubtype, SPA_POD_Id(SPA_MEDIA_SUBTYPE_raw), SPA_FORMAT_VIDEO_format,
            SPA_POD_CHOICE_ENUM_Id(3, SPA_VIDEO_FORMAT_BGRA, SPA_VIDEO_FORMAT_BGRA, SPA_VIDEO_FORMAT_BGRx), SPA_FORMAT_VIDEO_size,
            SPA_POD_CHOICE_RANGE_Rectangle(&defaultSize, &minSize, &maxSize), SPA_FORMAT_VIDEO_framerate, SPA_POD_Fraction(&variable), SPA_FORMAT_VIDEO_maxFramerate,
            SPA_POD_CHOICE_RANGE_Fraction(&fastest, &slowest, &fastest)));

        pw_thread_loop_lock(m_loop);
        // Without the media type the session manager refuses to link it.
        stream->stream = pw_stream_new(m_core, "gibson-window",
            pw_properties_new(PW_KEY_MEDIA_TYPE, "Video", PW_KEY_MEDIA_CATEGORY, "Capture", PW_KEY_MEDIA_ROLE, "Screen", nullptr));
        int result = -1;
        if (stream->stream)
        {
            pw_stream_add_listener(stream->stream, &stream->listener, &events, stream.get());
            result = pw_stream_connect(stream->stream, PW_DIRECTION_INPUT, node, static_cast<pw_stream_flags>(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS),
                params, 1);
        }
        pw_thread_loop_unlock(m_loop);
        if (result < 0)
        {
            std::cerr << "cannot connect to window " << stream->id << "'s stream" << std::endl;
            OnStreamGone(stream->id);
        }
    }

    void WindowStreams::OnStreamGone(uint64_t id)
    {
        const auto found = m_streams.find(id);
        if (found == m_streams.end())
        {
            return;
        }
        // Keep it alive past the erase: this may run inside its own signal.
        const std::shared_ptr<Stream> stream = found->second;
        m_streams.erase(found);
        m_gone.insert(id);
        Close(stream);
        if (m_streams.empty())
        {
            StopPipeWire();
        }
        m_ended(id);
    }

    void WindowStreams::Deliver(uint64_t id, std::shared_ptr<ThumbImage> image)
    {
        std::lock_guard lock{m_mutex};
        m_latest[id] = std::move(image);
        ScheduleDrain();
    }

    void WindowStreams::DeliverEnded(uint64_t id)
    {
        std::lock_guard lock{m_mutex};
        m_endedIds.insert(id);
        ScheduleDrain();
    }

    void WindowStreams::ScheduleDrain()
    {
        if (m_drain == 0)
        {
            m_drain = g_idle_add(
                [](gpointer data) -> gboolean {
                    static_cast<WindowStreams*>(data)->Drain();
                    return G_SOURCE_REMOVE;
                },
                this);
        }
    }

    void WindowStreams::Drain()
    {
        std::map<uint64_t, std::shared_ptr<ThumbImage>> latest;
        std::set<uint64_t> ended;
        {
            std::lock_guard lock{m_mutex};
            m_drain = 0;
            latest.swap(m_latest);
            ended.swap(m_endedIds);
        }
        for (auto& [id, image] : latest)
        {
            // It may have been closed while the frame waited here.
            if (m_streams.count(id) != 0)
            {
                m_frame(id, std::move(image));
            }
        }
        for (const uint64_t id : ended)
        {
            OnStreamGone(id);
        }
    }
}
