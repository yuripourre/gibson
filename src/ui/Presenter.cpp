#include "Presenter.h"

#include "AppIcons.h"
#include "FrameLoop.h"
#include "Highlights.h"
#include "LiveMarks.h"

#include <set>

namespace Gibson
{
    void Presenter::Present(Scenery scenery, Arrival arrival, const std::string& focusUri, std::function<bool()> current,
        std::function<void()> landed)
    {
        std::set<std::string> appearing;
        std::string selectedUri = focusUri;
        const bool starting = arrival == Arrival::Start;
        if (!starting)
        {
            appearing = AppearingUris(m_app.scene.Entries(), scenery.entries);
            if (selectedUri.empty() && arrival == Arrival::Refresh)
            {
                selectedUri = m_app.highlights->SelectedUri();
            }
        }
        ResolveAppIcons(scenery.entries, gtk_widget_get_display(m_app.window->Area()));

        m_app.highlights->CancelCard();
        if (scenery.hasBrowsePad)
        {
            m_app.scene.SetBrowsePad(scenery.padStart, scenery.pad, *scenery.padLayout, *scenery.worldLayout);
        }
        else
        {
            m_app.scene.ClearBrowsePad();
        }
        m_app.scene.SetEntries(std::move(scenery.entries), appearing, starting, scenery.placed ? &*scenery.placed : nullptr);
        m_app.scene.SetTheme(m_app.dark);
        m_app.scene.SetHighlight(-1, m_app.scene.IndexOf(selectedUri));
        m_app.scene.Upload(m_app.renderer);

        m_app.camera.SetObstacles(ObstaclesFor(m_app.scene.GetLayout()));
        const Layout& district = m_app.scene.DistrictLayout();
        m_app.landscape.SetArea(scenery.inWorld ? &district : nullptr);
        m_app.landscape.SetPadBorder(scenery.hasBrowsePad ? std::optional<PadRect>{scenery.pad} : std::nullopt);
        m_app.marks->UpdateMarks();

        RasterizeText(m_app.scene.TextRequests(scenery.crumbs, scenery.emptyNote),
            [this, current, count = scenery.crumbs.size()](std::shared_ptr<TextImage> image) {
                if (current() && image)
                {
                    m_app.scene.SetTextRects(*image, count, m_app.renderer);
                    m_app.renderer.SetTextAtlas(std::move(image));
                    m_app.frames->Invalidate();
                }
            });
        auto thumbs = m_app.scene.ThumbRequests();
        if (!thumbs.empty())
        {
            LoadThumbnails(std::move(thumbs), [this, current](std::shared_ptr<ThumbImage> image) {
                if (current() && image)
                {
                    m_app.scene.SetThumbTiles(*image, m_app.renderer);
                    m_app.renderer.SetThumbAtlas(std::move(image));
                    m_app.frames->Invalidate();
                }
            });
        }

        if (starting)
        {
            CameraPose home = Camera::HomePose(m_app.scene.GetLayout());
            if (scenery.inWorld && !scenery.hasBrowsePad)
            {
                // The world opens on this computer's island: its pad and what stands around it.
                constexpr float IslandRadius = 26.0f;
                home.target = m_app.landscape.StationCenter();
                home.radius = IslandRadius;
            }
            m_app.camera.pose = ArrivalStart(home, arrival);
            if (m_app.camera.Walking())
            {
                m_app.camera.PlaceWalker(m_app.scene.GetLayout());
            }
            m_app.camera.FlyTo(home, ArrivalSeconds(arrival), std::move(landed));
        }
        else if (landed)
        {
            landed();
        }
        m_app.frames->Animate();
        m_app.frames->Ambient();
        m_app.frames->Invalidate();
    }
}
