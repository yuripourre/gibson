#pragma once

#include "AppContext.h"
#include "Navigation.h"

#include <string>
#include <vector>

namespace Gibson
{
    // Where we are: the world at the bottom of the folder stack, then the
    // folders opened from it as rooms. Lists them, lays them out, and flies
    // the camera in and out.
    class Navigator
    {
    public:
        enum class Mode
        {
            Start,
            Enter,
            Up,
            Refresh,
        };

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

    private:
        void ShowWorld(Mode mode, const std::string& focusUri);
        void Present(std::vector<Entry> entries, const Layout* placed, Mode mode, const std::string& focusUri, unsigned generation);
        void SeedWorld();
        // Flies out (Mode::Up) or in, then shows the top of `stack`, selecting `focusUri`.
        void GoTo(std::vector<Folder> stack, Mode mode, const std::string& focusUri);
        // The world followed by the folders from Home (or the root) down to `uri`.
        std::vector<Folder> StackFor(const std::string& uri, const std::string& name = {}) const;

        AppContext& m_app;
        std::vector<Folder> m_stack;
        // Bumped per listing, so late results for a folder we left are dropped.
        unsigned m_generation{};
        bool m_busy{};
    };
}
