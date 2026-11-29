#pragma once

#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <vector>

namespace swbfo::core {

// A line of the server's one chat channel: a player's, or the system's (who
// came online or went offline).
struct ChatLine {
    uint32_t id = 0;     // from 1, in order
    std::string from;    // the player; empty for the system's
    std::string text;

    friend bool operator==(const ChatLine&, const ChatLine&) = default;
};

inline constexpr size_t chat_max_length = 200;  // characters of a line a player says
inline constexpr size_t chat_kept = 64;          // lines the channel keeps
// Seconds a player who left one of the process's servers has to arrive at
// another (a starship to another planet, into a battle and back) before the
// channel says they went offline.
inline constexpr double chat_offline_grace = 20.0;

// The one channel every server in the process shares (the planets' and their
// battles'): what players say, and who came online and went offline. A
// player is online while on any of them; leaving one for another isn't
// going offline. Not thread-safe: the process's servers update on one thread.
class ChatChannel {
public:
    // A player's line (cleaned: control characters out, trimmed, cut to
    // chat_max_length); its id, or 0 if nothing's left of it.
    uint32_t say(const std::string& from, const std::string& text);
    // On one of the servers now; says they came online if they weren't.
    void arrive(const std::string& name);
    // Off one of the servers (left, timed out, moved on) at `now`.
    void depart(const std::string& name, double now);
    // Says who went offline: off every server for chat_offline_grace.
    void update(double now);

    uint32_t latest() const { return next_id_ - 1; }
    // The lines after `id` the channel still keeps, oldest first, at most `most`.
    std::vector<ChatLine> since(uint32_t id, size_t most = chat_kept) const;
    bool online(const std::string& name) const;

private:
    uint32_t post(const std::string& from, const std::string& text);

    std::deque<ChatLine> lines_;
    uint32_t next_id_ = 1;
    std::map<std::string, int> on_;           // name -> servers they're on
    std::map<std::string, double> leaving_;   // name -> when they left the last
};

} // namespace swbfo::core
