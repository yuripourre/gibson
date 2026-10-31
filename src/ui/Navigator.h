#pragma once

#include "AppContext.h"
#include "Arrival.h"
#include "LocationPrompt.h"
#include "Navigation.h"
#include "Places.h"
#include "Presenter.h"

#include <string>
#include <vector>

namespace Gibson
{
    // Where we are: the world at the bottom of the folder stack, then the
    // folders opened from it as rooms. Decides where to go and when; what a
    // room or the world shows comes from Places, putting it on screen from
    // the Presenter, and Go to Folder from the LocationPrompt.
    class Navigator
    {
    public:
        using Mode = Arrival;

        explicit Navigator(AppContext& app);

        // Shows the saved world, or seeds it from the configured folder on first run.
        void Start();

        bool InWorld() const { return m_stack.size() == 1; }
        const std::vector<Folder>& Stack() const { return m_stack; }
        // Flying or listing; input waits.
        bool Busy() const { return m_busy; }

        void Show(Mode mode, const std::string& focusUri = {});
        void Refresh();
        void Enter(int index);
        void Up(int levels = 1);
        // Asks for a path; `retry` is one that was not found, to fix.
        void GoToLocation(const std::string& retry = {});
        bool IsDoor(const std::string& uri) const;
        // Flies to a folder (a uri) as if it had been entered from the world.
        void GoToFolder(const std::string& uri);
        // Flies into another computer's shared folder, or a folder in it.
        void GoToPeer(const std::string& fingerprint, const std::string& path);
        // Back to the world when the room we are in is on a computer that went away.
        void LeavePeer();

    private:
        void ShowWorld(Mode mode, const std::string& focusUri);
        void PresentWorld(WorldEntries world, Mode mode, const std::string& focusUri, unsigned generation);
        void ShowBrowse(Mode mode, const std::string& focusUri);
        void PresentBrowse(BrowseScene browse, Mode mode, const std::string& focusUri, unsigned generation);
        void SeedWorld();
        // Flies out (Mode::Up) or in, then shows the top of `stack`, selecting `focusUri`.
        void GoTo(std::vector<Folder> stack, Mode mode, const std::string& focusUri);
        // The world followed by the folders from Home (or the root) down to `uri`.
        std::vector<Folder> StackFor(const std::string& uri, const std::string& name = {}) const;
        // The same for a place on another computer.
        std::vector<Folder> PeerStackFor(const std::string& uri) const;
        // Where going up from the current stack leads.
        std::vector<Folder> UpStack() const;
        std::vector<std::string> Crumbs() const;

        AppContext& m_app;
        Presenter m_presenter;
        LocationPrompt m_prompt;
        std::vector<Folder> m_stack;
        // Where the folder pad sits while browsing; cleared when back at the world.
        std::optional<std::pair<float, float>> m_padAnchor;
        // Bumped per listing, so late results for a folder we left are dropped.
        unsigned m_generation{};
        bool m_busy{};
    };
}
