#pragma once

#include "AppContext.h"

#include <string>

namespace Gibson
{
    // Moving a world object by dragging it: a press on an object (not the
    // gateway) picks it up once the pointer has moved a few pixels, it
    // follows the floor under the pointer, and lands on the grid.
    class ObjectDrag
    {
    public:
        explicit ObjectDrag(AppContext& app)
            : m_app{app}
        {
        }

        // Whether the press is on an object to move (else it orbits).
        bool Begin(int button, double x, double y);
        bool Holding() const { return m_index >= 0; }
        void Move(double x, double y);
        void End();
        // The release that ends a move must not also count as a click.
        bool JustMoved() const { return m_moved; }

    private:
        AppContext& m_app;
        int m_index{-1};
        bool m_moved{};
        bool m_padDrag{};
        float m_snapX{}, m_snapZ{};
        float m_offsetX{}, m_offsetZ{};
        double m_startX{}, m_startY{};
        double m_lastX{}, m_lastY{};
        // The computer a command is held over: its door glows, and letting go runs it there.
        std::string m_runDoor;

        // The computer whose door is under the pointer, when the held command can run there.
        std::string RunDoorAt(double x, double y) const;
        void ShowRunDoor(const std::string& fingerprint);
    };
}
