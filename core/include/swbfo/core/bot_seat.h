#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <mutex>

#include "swbfo/core/movement.h"
#include "swbfo/core/net/protocol.h"

namespace swbfo::core {

// A bot's place at a server in its own process. Joined like a player (a
// Hello over its link, which keeps carrying everything rare: spawn requests,
// inventory, goodbyes), its two busy streams skip the network: the server
// puts each tick's snapshot here as it built it (not encoded, packed, sent,
// unpacked and decoded, for every bot, every tick), and reads here, once a
// tick, the controls the bot holds now. No queue of inputs to run late, come
// in a burst or be dropped: a bot that hasn't thought since the last tick
// goes on as it was going (GameServer::bot_ticket's rule).
struct BotSeat {
    std::mutex mutex;
    // Server to bot: the snapshots it hasn't taken yet, oldest first (a few
    // at most: a bot that falls behind skips to the newest).
    std::deque<std::shared_ptr<const net::Snapshot>> snapshots;
    // Bot to server: its controls now, and how many times it has set them
    // (a count that stands still is a bot that hasn't thought).
    MoveInput input;
    uint32_t input_serial = 0;

    static constexpr size_t max_waiting = 4;
};

// A server's seats, by the entity sitting in each: shared by the server and
// its bots (BotPlayers), on whatever threads they run.
class BotSeats {
public:
    // The bot's side: sits `entity` (the one its Welcome gave it) down.
    std::shared_ptr<BotSeat> take(uint32_t entity) {
        std::lock_guard lock(mutex_);
        auto& seat = seats_[entity];
        if (!seat) {
            seat = std::make_shared<BotSeat>();
        }
        return seat;
    }
    // The server's side: the seat `entity` took, if it has.
    std::shared_ptr<BotSeat> find(uint32_t entity) const {
        std::lock_guard lock(mutex_);
        const auto it = seats_.find(entity);
        return it != seats_.end() ? it->second : nullptr;
    }
    // Whether no one has sat down yet (the server needn't look then).
    bool empty() const {
        std::lock_guard lock(mutex_);
        return seats_.empty();
    }
    // The bot left (or the server dropped it).
    void leave(uint32_t entity) {
        std::lock_guard lock(mutex_);
        seats_.erase(entity);
    }
    // The server's side: tick `tick`'s snapshots are in the seats.
    void publish(uint32_t tick) {
        {
            std::lock_guard lock(mutex_);
            tick_ = tick;
        }
        ticked_.notify_all();
    }
    // The bots' side: waits for a tick other than `seen`, `most` at most.
    // The newest tick published.
    uint32_t wait(uint32_t seen, std::chrono::microseconds most) const {
        std::unique_lock lock(mutex_);
        ticked_.wait_for(lock, most, [&] { return tick_ != seen; });
        return tick_;
    }
    uint32_t tick() const {
        std::lock_guard lock(mutex_);
        return tick_;
    }

private:
    mutable std::mutex mutex_;
    mutable std::condition_variable ticked_;
    uint32_t tick_ = 0;
    std::map<uint32_t, std::shared_ptr<BotSeat>> seats_;
};

} // namespace swbfo::core
