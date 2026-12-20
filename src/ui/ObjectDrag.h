#pragma once

#include "AppContext.h"

#include <string>

namespace Gibson
{
    // Moving a world object or a peer island by dragging it: a press on an
    // object (not the gateway) or on another computer's island picks it up once
    // the pointer has moved a few pixels, it follows the floor under the
    // pointer, and lands on the grid. An island's place is remembered.
    class ObjectDrag
    {
    public:
        explicit ObjectDrag(AppContext& app)
            : m_app{app}
        {
        }

        // Whether the press is on an object or island to move (else it orbits).
        bool Begin(int button, double x, double y);
        bool Holding() const { return m_index >= 0 || !m_island.empty() || !m_figure.empty(); }
        void Move(double x, double y);
        void End();
        // The release that ends a move must not also count as a click.
        bool JustMoved() const { return m_moved; }
        // Open hand over something that can be moved; closed hand from the press.
        void UpdateCursor(double x, double y) const;
        void ClearCursor() const;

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
        // Another computer's island being moved (empty: a world object, or none).
        std::string m_island;
        // A walking service or worker held up in the air (empty: none).
        std::string m_figure;
        // The height of the plane the held figure's body is kept on, so it draws under the pointer.
        float m_holdPlane{};

        // The computer whose door is under the pointer, when the held command can run there.
        std::string RunDoorAt(double x, double y) const;
        void ShowRunDoor(const std::string& fingerprint);
        bool BeginFigure(double x, double y);
        void MoveFigure(double x, double y);
        void EndFigure();
        bool BeginIsland(double x, double y);
        void MoveIsland(double x, double y);
        void EndIsland();
    };
}
