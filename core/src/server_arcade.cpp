// The arcade cabinets in the casinos (arcade.h): a "gambling" service named
// "Arcade: <game>". A play costs arcade_play_cost and wins nothing but a
// place on the high scores: each cabinet has its own, and there's one of all
// of them. The player's computer plays the game at once from the seed it's
// given and sends what the player did; the server plays the same game from
// that, and its score is the one that counts.
#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <random>

#include "swbfo/core/arcade.h"
#include "swbfo/core/server.h"

namespace swbfo::core {

namespace {

// Kept beside the characters as extras of none (owner 0): a board a cabinet
// ("arcade:brickbreaker:Tatooine:-3331,2276") and one for the galaxy.
constexpr const char* galaxy_board = "arcade:brickbreaker";
// The character's own: "<best> <plays>" (server/public_export.cpp reads it).
constexpr const char* own_extra = "arcade_brickbreaker";

struct OwnRecord {
    int64_t best = 0;
    int64_t plays = 0;
};

OwnRecord read_own(CharacterStore& store, PersistentId character) {
    const std::string text = store.get_extra(character, own_extra);
    OwnRecord own;
    const char* end = text.data() + text.size();
    const auto r = std::from_chars(text.data(), end, own.best);
    if (r.ec == std::errc{} && r.ptr != end) std::from_chars(r.ptr + 1, end, own.plays);
    return own;
}

void write_own(CharacterStore& store, PersistentId character, const OwnRecord& own) {
    store.set_extra(character, own_extra, std::format("{} {}", own.best, own.plays));
}

std::string board_key(const std::string& cabinet) { return std::format("{}:{}", galaxy_board, cabinet); }

} // namespace

const net::Vendor* GameServer::arcade_near(const Client& client) const {
    const net::Vendor* best = nullptr;
    double nearest = 0;
    for (const net::Vendor& v : vendors_) {
        if (v.kind != "gambling" || arcade_game_of(v.name).empty()) continue;
        const Vec3 d = client.state.position - v.position;
        const double away = std::hypot(d.x, d.z);
        if (away > v.radius + 1.5 || (best != nullptr && away >= nearest) || barred_from(client, v)) continue;
        best = &v;
        nearest = away;
    }
    return best;
}

std::string GameServer::arcade_key(const net::Vendor& cabinet) const {
    return std::format("{}:{},{}", config_.planet, std::lround(cabinet.position.x), std::lround(cabinet.position.z));
}

void GameServer::handle_arcade_request(Client& client, const net::ServiceRequest& req) {
    const bool play = req.action == net::ServiceRequest::arcade_play;
    if (play && req.amount != int64_t(client.arcade_game)) return;  // (asked for twice: that one has begun)
    client.arcade.note.clear();
    const net::Vendor* cabinet = arcade_near(client);
    if (cabinet == nullptr) {
        client.arcade.note = "You are too far from the machine to play.";
        fill_arcade_boards(client, {});
        return;
    }
    const std::string here = arcade_key(*cabinet);
    if (play && client.credits < arcade_play_cost) {
        client.arcade.note = std::format("You need {} Cr on you to play.", arcade_play_cost);
    } else if (play) {
        record_arcade_score(client);  // (a game left unfinished counts as far as it got)
        client.credits -= arcade_play_cost;
        store_->update_economy(client.character, client.credits, client.faction_points, client.experience,
                               int(client.loadout));
        ++client.inventory_rev;  // (their credits)
        client.last_sync_tick = 0;
        OwnRecord own = read_own(*store_, client.character);
        ++own.plays;
        write_own(*store_, client.character, own);
        // Not from slot_rng_: a seed the client is told would give the reels away.
        std::random_device random;
        client.arcade_seed = (uint64_t(random()) << 32) | random();
        ++client.arcade_game;
        client.arcade_cabinet = here;
        client.arcade_play.emplace(client.arcade_seed);
        client.arcade_since = now_;
        client.arcade.over = false;
        client.arcade.score = 0;
        client.arcade.here_place = client.arcade.galaxy_place = 0;
        quest_event(client, "gamble", "arcade");
    }
    fill_arcade_boards(client, here);
}

void GameServer::handle_arcade_input(Client& client, const net::ArcadeInput& input) {
    if (input.game == 0 || input.game != client.arcade_game) return;
    net::ArcadeProgress progress;
    progress.game = input.game;
    if (client.arcade_play) {
        Brickbreaker& game = *client.arcade_play;
        // No faster than the time there has been to play it in (and a second
        // for the clocks to differ by). Slower is a player who paused.
        const double time = now_ - client.arcade_since + 1;
        const uint32_t most = uint32_t(std::max(0.0, time) * arcade_steps_per_second);
        for (size_t i = 0; i < input.steps.size() && !game.over(); ++i) {
            const uint64_t at = uint64_t(input.first) + i;
            if (at < game.steps()) continue;  // (had it already)
            if (at > game.steps() || at >= most) break;
            game.step(input.steps[i] & ~arcade_press_bit, (input.steps[i] & arcade_press_bit) != 0);
        }
        progress.steps = game.steps();
        progress.score = game.score();
        progress.over = game.over();
        if (game.over()) finish_arcade_play(client);
    } else {
        progress.steps = input.first + uint32_t(input.steps.size());
        progress.score = client.arcade.score;
        progress.over = true;
    }
    link_.send(client.endpoint, net::encode(progress));
}

// Put on the boards if it's a better one than what's there of theirs: at the
// game's end, and each time the character is saved until then, so that
// whatever ends their visit, what they had reached is kept.
void GameServer::record_arcade_score(const Client& client) {
    if (!client.arcade_play || store_ == nullptr || client.character == 0) return;
    const ArcadeScore score{client.arcade_play->score(), client.character, client.name};
    if (score.score <= 0) return;
    OwnRecord own = read_own(*store_, client.character);
    if (score.score > own.best) {
        own.best = score.score;
        write_own(*store_, client.character, own);
    }
    for (const std::string& key : {board_key(client.arcade_cabinet), std::string(galaxy_board)}) {
        std::vector<ArcadeScore> board = parse_arcade_board(store_->get_extra(0, key));
        if (add_arcade_score(board, score) > 0) store_->set_extra(0, key, arcade_board_text(board));
    }
}

void GameServer::finish_arcade_play(Client& client) {
    if (!client.arcade_play) return;
    record_arcade_score(client);
    const int64_t score = client.arcade_play->score();
    client.arcade_play.reset();
    client.arcade.over = true;
    client.arcade.score = score;
    client.arcade.note.clear();
    // The places it holds (none when their best there is another game's).
    const auto place = [&](const std::string& key) {
        const std::vector<ArcadeScore> board = parse_arcade_board(store_->get_extra(0, key));
        for (size_t i = 0; i < board.size(); ++i) {
            if (board[i].character == client.character) return uint8_t(board[i].score == score ? i + 1 : 0);
        }
        return uint8_t(0);
    };
    client.arcade.here_place = place(board_key(client.arcade_cabinet));
    client.arcade.galaxy_place = place(galaxy_board);
    say(std::format("{} scored {} at Brickbreaker ({})", client.name, score, client.arcade_cabinet));
    fill_arcade_boards(client, client.arcade_cabinet);
}

// The ArcadeSync, anew: the boards of `here` (empty: none) and of the galaxy.
void GameServer::fill_arcade_boards(Client& client, const std::string& here) {
    net::ArcadeSync& sync = client.arcade;
    // As the characters are called now; one who's gone leaves the board.
    const auto lines = [&](const std::string& key) {
        const std::vector<ArcadeScore> board = parse_arcade_board(store_->get_extra(0, key));
        std::vector<ArcadeScore> kept;
        std::vector<net::ArcadeSync::Line> out;
        for (const ArcadeScore& s : board) {
            const std::optional<CharacterRecord> who = store_->find(s.character);
            if (!who) continue;
            kept.push_back({s.score, s.character, who->name});
            out.push_back({who->name, s.score});
        }
        if (kept != board) store_->set_extra(0, key, arcade_board_text(kept));
        return out;
    };
    sync.game = client.arcade_game;
    sync.seed = client.arcade_seed;
    sync.cabinet = client.arcade_cabinet;
    sync.here = here;
    sync.here_scores = here.empty() ? std::vector<net::ArcadeSync::Line>{} : lines(board_key(here));
    sync.galaxy_scores = lines(galaxy_board);
    sync.best = read_own(*store_, client.character).best;
    ++sync.revision;
    client.arcade_sync_tick = 0;
}

void GameServer::send_arcade_sync(Client& client) {
    client.arcade_sync_tick = std::max(1u, tick_);
    link_.send(client.endpoint, net::encode(client.arcade));
}

} // namespace swbfo::core
