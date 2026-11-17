#include "Highlights.h"

#include "Describe.h"
#include "FrameLoop.h"
#include "Navigator.h"
#include "ShareUri.h"
#include "Sharing.h"

namespace Gibson
{
    namespace
    {
        constexpr guint CardDelayMs = 350;
    }

    Highlights::Highlights(AppContext& app)
        : m_app{app}
    {
    }

    Highlights::~Highlights()
    {
        if (m_cardTimer)
        {
            g_source_remove(m_cardTimer);
        }
    }

    void Highlights::SetHover(int index)
    {
        if (index == m_app.scene.Hovered())
        {
            return;
        }
        CancelCard();
        m_app.scene.SetHighlight(index, m_app.scene.Selected());
        if (index >= 0)
        {
            m_landHover.reset();
            m_cardTimer = g_timeout_add_once(CardDelayMs, [](gpointer data) {
                auto* self = static_cast<Highlights*>(data);
                self->m_cardTimer = 0;
                self->ShowCard(self->m_app.scene.Hovered());
            }, this);
        }
        m_app.frames->Animate();
    }

    void Highlights::SetLandHover(std::optional<LandPick> pick)
    {
        const bool same = pick.has_value() == m_landHover.has_value() && (!pick || pick->title == m_landHover->title);
        m_landHover = std::move(pick);
        if (same)
        {
            return;
        }
        // A worker's figure comes out of its hat while the pointer is on it.
        m_app.landscape.SetHoveredWorker(m_landHover && IsWorkerUri(m_landHover->uri) ? m_landHover->uri : std::string(), m_app.frames->Clock());
        m_app.frames->Animate();
        if (m_app.scene.Hovered() >= 0)
        {
            return;
        }
        CancelCard();
        if (m_landHover)
        {
            m_cardTimer = g_timeout_add_once(CardDelayMs, [](gpointer data) {
                auto* self = static_cast<Highlights*>(data);
                self->m_cardTimer = 0;
                if (self->m_landHover && !self->m_app.navigator->Busy())
                {
                    const WindowPoint at = self->m_app.frames->ScreenPoint(self->m_landHover->anchor + Vec3{0, 0.25f, 0});
                    self->m_app.window->ShowCard(self->m_landHover->title, self->m_landHover->detail, at.x, at.y);
                }
            }, this);
        }
    }

    std::string Highlights::Describe(const Entry& entry) const
    {
        const WorldObject* object = m_app.formats.Runs(entry) ? m_app.world.Find(entry.id) : nullptr;
        std::string command = object ? object->command : std::string();
        if (object == nullptr && m_app.sharing && IsRunUri(entry.uri))
        {
            command = m_app.sharing->SharedCommandText(entry.uri);
        }
        return DescribeEntry(m_app.formats, entry, command, m_app.commands.State(entry.id),
            static_cast<double>(g_get_real_time()) / G_USEC_PER_SEC);
    }

    void Highlights::ShowCard(int index)
    {
        if (index < 0 || m_app.navigator->Busy())
        {
            return;
        }
        const WindowPoint at = m_app.frames->ScreenPoint(m_app.scene.Anchor(index) + Vec3{0, 0.25f, 0});
        const Entry& entry = m_app.scene.Entries()[index];
        m_app.window->ShowCard(entry.name, Describe(entry), at.x, at.y);
    }

    void Highlights::CancelCard()
    {
        if (m_cardTimer)
        {
            g_source_remove(m_cardTimer);
            m_cardTimer = 0;
        }
        if (m_app.window)
        {
            m_app.window->HideCard();
        }
    }

    void Highlights::Select(int index)
    {
        m_app.scene.SetHighlight(m_app.scene.Hovered(), index);
        m_app.frames->Animate();
    }

    std::string Highlights::SelectedUri() const
    {
        const int selected = m_app.scene.Selected();
        return selected >= 0 ? m_app.scene.Entries()[selected].uri : std::string{};
    }
}
