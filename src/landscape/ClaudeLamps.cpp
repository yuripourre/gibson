#include "ClaudeLamps.h"

#include "LandParts.h"

#include <glib.h>

#include <algorithm>
#include <cstdlib>
#include <set>

namespace Gibson
{
    namespace
    {
        bool Busy(const ClaudeSession& session)
        {
            return session.status == "busy";
        }

        // The title and the session say the same: at work, or not.
        bool Agree(ClaudeGlyph glyph, const ClaudeSession& session)
        {
            return glyph != ClaudeGlyph::None && (glyph == ClaudeGlyph::Spinner) == Busy(session);
        }
    }

    ClaudeGlyph TitleGlyph(const std::string& title)
    {
        if (title.empty() || !g_utf8_validate(title.c_str(), -1, nullptr))
        {
            return ClaudeGlyph::None;
        }
        const gunichar c = g_utf8_get_char(title.c_str());
        // ✳, and the quarter circles and braille dots spinners turn through.
        if (c == 0x2733)
        {
            return ClaudeGlyph::Ready;
        }
        if ((c >= 0x25d0 && c <= 0x25d3) || (c > 0x2800 && c <= 0x28ff))
        {
            return ClaudeGlyph::Spinner;
        }
        return ClaudeGlyph::None;
    }

    std::string ClaudeLampLine(const ClaudeLamp& lamp, const std::string& home)
    {
        std::string line;
        switch (lamp.state)
        {
        case ClaudeState::None: return {};
        case ClaudeState::Working: line = "Claude: working"; break;
        case ClaudeState::Waiting: line = "Claude: waiting for an answer"; break;
        case ClaudeState::Done: line = "Claude: done"; break;
        case ClaudeState::Idle: line = "Claude: stopped (waiting or done)"; break;
        }
        if (!lamp.cwd.empty())
        {
            const bool inHome = !home.empty() && lamp.cwd.starts_with(home) && (lamp.cwd.size() == home.size() || lamp.cwd[home.size()] == '/');
            line += " · " + (inHome ? "~" + lamp.cwd.substr(home.size()) : lamp.cwd);
        }
        return line;
    }

    void ClaudePairing::SeeWindows(const std::vector<OpenWindow>& windows, int64_t nowMs)
    {
        std::map<uint64_t, Seen> seen;
        for (const OpenWindow& window : windows)
        {
            Seen now{TitleGlyph(window.title), WithoutLeadingSymbols(window.title), 0};
            const auto before = m_windows.find(window.id);
            if (before != m_windows.end())
            {
                now.flippedMs = before->second.flippedMs;
                const bool flipped = before->second.glyph != now.glyph && before->second.glyph != ClaudeGlyph::None && now.glyph != ClaudeGlyph::None;
                if (flipped)
                {
                    now.flippedMs = nowMs;
                }
                // Another tab came forward, or the session took a new title.
                if (before->second.text != now.text)
                {
                    m_pairs.erase(window.id);
                    now.flippedMs = 0;
                }
            }
            seen[window.id] = std::move(now);
        }
        std::erase_if(m_pairs, [&](const auto& pair) { return seen.count(pair.first) == 0; });
        m_windows = std::move(seen);
        m_last = windows;
    }

    void ClaudePairing::Bind(uint64_t windowId, const ClaudeSession& session)
    {
        m_pairs[windowId] = {session, 0};
    }

    void ClaudePairing::SeeSessions(const std::vector<RunningApp>& apps, int64_t nowMs)
    {
        std::map<std::string, const ClaudeSession*> running;
        for (const RunningApp& app : apps)
        {
            for (const ClaudeSession& session : app.claude)
            {
                running[session.pid] = &session;
            }
        }
        for (auto it = m_pairs.begin(); it != m_pairs.end();)
        {
            const auto session = running.find(it->second.session.pid);
            const auto window = m_windows.find(it->first);
            if (session == running.end() || window == m_windows.end())
            {
                it = m_pairs.erase(it);
                continue;
            }
            Pair& pair = it->second;
            pair.session = *session->second;
            if (Agree(window->second.glyph, pair.session))
            {
                pair.disagreeSinceMs = 0;
            }
            else if (pair.disagreeSinceMs == 0)
            {
                pair.disagreeSinceMs = nowMs;
            }
            else if (nowMs - pair.disagreeSinceMs > DisagreeMs)
            {
                it = m_pairs.erase(it);
                continue;
            }
            ++it;
        }
        std::set<std::string> paired;
        for (const auto& [id, pair] : m_pairs)
        {
            paired.insert(pair.session.pid);
        }
        for (const RunningApp& app : apps)
        {
            if (app.claude.empty())
            {
                continue;
            }
            // What is left to pair in this terminal.
            std::vector<uint64_t> windows;
            for (const OpenWindow* window : WindowsOf(m_last, app.desktopId))
            {
                if (m_pairs.count(window->id) == 0 && m_windows[window->id].glyph != ClaudeGlyph::None)
                {
                    windows.push_back(window->id);
                }
            }
            std::vector<const ClaudeSession*> sessions;
            for (const ClaudeSession& session : app.claude)
            {
                if (paired.count(session.pid) == 0)
                {
                    sessions.push_back(&session);
                }
            }
            const auto bind = [&](uint64_t window, const ClaudeSession* session) {
                Bind(window, *session);
                paired.insert(session->pid);
                std::erase(windows, window);
                std::erase(sessions, session);
            };
            // Pairs each window with the one session `fits` it, when that
            // session fits no other window either.
            const auto pairWhere = [&](const auto& fits) {
                for (bool bound = true; bound;)
                {
                    bound = false;
                    for (const uint64_t window : windows)
                    {
                        const Seen& seen = m_windows[window];
                        const ClaudeSession* only = nullptr;
                        int count = 0;
                        for (const ClaudeSession* session : sessions)
                        {
                            if (fits(seen, *session))
                            {
                                only = session;
                                ++count;
                            }
                        }
                        if (count != 1)
                        {
                            continue;
                        }
                        const int windowsItFits = static_cast<int>(std::count_if(windows.begin(), windows.end(), [&](uint64_t other) {
                            return fits(m_windows[other], *only);
                        }));
                        if (windowsItFits == 1)
                        {
                            bind(window, only);
                            bound = true;
                            break;
                        }
                    }
                }
            };
            pairWhere([](const Seen& seen, const ClaudeSession& session) { return !session.name.empty() && seen.text == session.name; });
            pairWhere([](const Seen& seen, const ClaudeSession& session) {
                return seen.flippedMs != 0 && session.statusChangedMs != 0 && Agree(seen.glyph, session) &&
                    std::llabs(seen.flippedMs - session.statusChangedMs) <= FlipWindowMs;
            });
            if (windows.size() == 1 && sessions.size() == 1 && Agree(m_windows[windows.front()].glyph, *sessions.front()))
            {
                bind(windows.front(), sessions.front());
            }
        }
    }

    ClaudeLamp ClaudePairing::LampOf(uint64_t windowId) const
    {
        const auto seen = m_windows.find(windowId);
        if (seen == m_windows.end() || seen->second.glyph == ClaudeGlyph::None)
        {
            return {};
        }
        const auto pair = m_pairs.find(windowId);
        const std::string cwd = pair == m_pairs.end() ? std::string{} : pair->second.session.cwd;
        // The title is the first to know it started again.
        if (seen->second.glyph == ClaudeGlyph::Spinner)
        {
            return {ClaudeState::Working, cwd};
        }
        if (pair == m_pairs.end() || Busy(pair->second.session))
        {
            // Its session has yet to say why it stopped.
            return {ClaudeState::Idle, cwd};
        }
        return {pair->second.session.status == "waiting" ? ClaudeState::Waiting : ClaudeState::Done, cwd};
    }

    std::string ClaudePairing::PairedPid(uint64_t windowId) const
    {
        const auto pair = m_pairs.find(windowId);
        return pair == m_pairs.end() ? std::string{} : pair->second.session.pid;
    }
}
