#include "WindowPreviews.h"

#include "Apps.h"
#include "Culling.h"
#include "FrameLoop.h"

#include <algorithm>
#include <iostream>
#include <set>

namespace Gibson
{
    WindowPreviews::WindowPreviews(AppContext& app)
        : m_app{app}
        , m_streams{[this](uint64_t id, std::shared_ptr<ThumbImage> image) { OnFrame(id, std::move(image)); }, [this](uint64_t id) { OnEnded(id); }}
    {
    }

    void WindowPreviews::Sync()
    {
        std::vector<uint64_t> wanted;
        const LandGeometry& geometry = m_app.landscape.Geometry();
        // GTK realizes the area while the window is still being made, so no window yet.
        if (m_app.config.windowPreviews && m_app.config.telemetry && !m_app.paused && m_app.realized && m_app.window)
        {
            const Frustum frustum = FrustumFrom(m_app.frames->ViewProjection());
            const Vec3 eye = m_app.camera.Position();
            const float reach = m_app.camera.FogEnd();
            wanted = WantedPreviews(geometry.screens, MaxPreviews, [&](const LandScreen& screen) {
                const Vec3 half{ScreenSize / 2, ScreenSize, ScreenSize / 2};
                return BoxVisible(frustum, {screen.x - half.x, screen.y, screen.z - half.z}, {screen.x + half.x, screen.y + half.y, screen.z + half.z}, eye, reach);
            });
        }
        for (size_t i = 0; i < m_slots.size(); ++i)
        {
            if (m_slots[i].id != 0 && std::find(wanted.begin(), wanted.end(), m_slots[i].id) == wanted.end())
            {
                Release(m_slots[i], static_cast<int>(i));
            }
        }
        for (const uint64_t id : wanted)
        {
            const bool placed = std::any_of(m_slots.begin(), m_slots.end(), [&](const Slot& slot) { return slot.id == id; });
            const auto free = std::find_if(m_slots.begin(), m_slots.end(), [](const Slot& slot) { return slot.id == 0; });
            if (!placed && free != m_slots.end())
            {
                free->id = id;
            }
        }
        m_streams.SetWanted(wanted);
        PlaceQuads();
        PublishPreviewed();
    }

    void WindowPreviews::Toggle()
    {
        if (!Available())
        {
            return;
        }
        m_app.config.windowPreviews = !m_app.config.windowPreviews;
        std::cout << (m_app.config.windowPreviews ? "window previews on" : "window previews off") << std::endl;
        if (!Config::SaveWindowPreviews(m_app.config.windowPreviews))
        {
            std::cerr << "cannot save window-previews to gibson.conf; it holds until Gibson restarts" << std::endl;
        }
        Sync();
        m_app.frames->Invalidate();
    }

    void WindowPreviews::Register(ActionRegistry& actions)
    {
        actions.Add("toggle-window-previews", [this](const std::string&) { Toggle(); });
    }

    void WindowPreviews::Realized()
    {
        for (size_t i = 0; i < m_slots.size(); ++i)
        {
            if (m_slots[i].image)
            {
                m_app.renderer.SetPreviewImage(static_cast<int>(i), m_slots[i].image);
            }
        }
        PlaceQuads();
    }

    void WindowPreviews::OnFrame(uint64_t id, std::shared_ptr<ThumbImage> image)
    {
        const auto slot = std::find_if(m_slots.begin(), m_slots.end(), [&](const Slot& candidate) { return candidate.id == id; });
        if (slot == m_slots.end())
        {
            return;
        }
        const bool first = !slot->image;
        slot->image = image;
        m_app.renderer.SetPreviewImage(static_cast<int>(slot - m_slots.begin()), std::move(image));
        // A window that changed shape needs another quad, so place them on every frame.
        PlaceQuads();
        if (first)
        {
            PublishPreviewed();
        }
        m_app.frames->Invalidate();
    }

    void WindowPreviews::OnEnded(uint64_t id)
    {
        for (size_t i = 0; i < m_slots.size(); ++i)
        {
            if (m_slots[i].id == id)
            {
                Release(m_slots[i], static_cast<int>(i));
            }
        }
        PublishPreviewed();
        m_app.frames->Invalidate();
    }

    void WindowPreviews::Release(Slot& slot, int index)
    {
        slot = {};
        m_app.renderer.SetPreviewQuad(index, std::nullopt);
    }

    void WindowPreviews::PlaceQuads()
    {
        const std::vector<LandScreen>& screens = m_app.landscape.Geometry().screens;
        for (size_t i = 0; i < m_slots.size(); ++i)
        {
            const Slot& slot = m_slots[i];
            const auto screen = std::find_if(screens.begin(), screens.end(), [&](const LandScreen& candidate) { return candidate.windowId == slot.id; });
            if (slot.image && screen != screens.end())
            {
                m_app.renderer.SetPreviewQuad(static_cast<int>(i), QuadForScreen(*screen, static_cast<float>(slot.image->width) / std::max(1, slot.image->height)));
            }
            else
            {
                m_app.renderer.SetPreviewQuad(static_cast<int>(i), std::nullopt);
            }
        }
    }

    void WindowPreviews::PublishPreviewed()
    {
        std::set<uint64_t> previewed;
        for (const Slot& slot : m_slots)
        {
            if (slot.image)
            {
                previewed.insert(slot.id);
            }
        }
        m_app.landscape.SetPreviewed(std::move(previewed));
    }
}
