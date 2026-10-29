#pragma once

#include "AppContext.h"

#include <gtk/gtk.h>

#include <optional>
#include <string>

namespace Gibson
{
    // What is hovered and selected, and the hover card that shows what a
    // block (or a piece of the landscape) is after a short delay.
    class Highlights
    {
    public:
        explicit Highlights(AppContext& app);
        ~Highlights();

        void SetHover(int index);
        void SetLandHover(std::optional<LandPick> pick);
        void Select(int index);
        std::string SelectedUri() const;

        void ShowCard(int index);
        void CancelCard();
        // A card is about to show.
        bool CardPending() const { return m_cardTimer != 0; }

    private:
        std::string Describe(const Entry& entry) const;

        AppContext& m_app;
        guint m_cardTimer{};
        std::optional<LandPick> m_landHover;
    };
}
