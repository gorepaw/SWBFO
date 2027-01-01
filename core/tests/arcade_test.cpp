// The arcade cabinets (arcade.h, server_arcade.cpp): Brickbreaker's rules,
// the same on every computer; a play paid for, played over by the server;
// and the high scores, a cabinet's and the galaxy's.

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <optional>
#include <vector>

#include "swbfo/core/arcade.h"
#include "swbfo/core/client.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/items.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/server.h"
#include "swbfo/core/sqlite_store.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;
using Stage = Brickbreaker::Phase;

namespace {

// A player who never misses: under the ball coming down that gets there
// first, hitting it a little off the middle, another way every bounce.
uint16_t perfect(const Brickbreaker& game) {
    if (game.phase() == Stage::serve) return arcade_step(Brickbreaker::field_w * 4, game.steps() % 30 == 0);
    const Brickbreaker::Ball* lowest = nullptr;
    for (const Brickbreaker::Ball& b : game.balls()) {
        const bool down = std::abs(b.angle) > 90 * 256;
        if (lowest == nullptr || (down && b.y > lowest->y)) lowest = &b;
    }
    if (lowest == nullptr) return arcade_step(game.paddle() * 8 / Brickbreaker::one, false);
    const int swing = int((game.score() / 10 + game.steps() / 600) % 17) - 8;  // (never the same bounce for ever)
    return arcade_step((lowest->x / Brickbreaker::one + 1 + swing) * 8, false);
}

// A player who wants to lose: at the far side from the ball.
uint16_t idle(const Brickbreaker& game) {
    const bool right = !game.balls().empty() && game.balls()[0].x < 80 * Brickbreaker::one;
    return arcade_step(right ? 1280 : 0, game.phase() == Stage::serve);
}

void play(Brickbreaker& game, uint16_t step) { game.step(step & ~arcade_press_bit, (step & arcade_press_bit) != 0); }

void test_rules() {
    Brickbreaker game(1);
    CHECK(game.phase() == Stage::serve && game.lives() == 3 && game.score() == 0);
    CHECK(game.bricks_left() == 6 * Brickbreaker::cols);
    for (int w = 0; w < Brickbreaker::wall_count(); ++w) {
        for (const std::string_view row : Brickbreaker::wall_rows(w)) CHECK(row.size() == size_t(Brickbreaker::cols));
    }
    // The ball waits on the paddle, and goes where it goes, until the press.
    for (int i = 0; i < 200; ++i) game.step(0, false);
    CHECK(game.phase() == Stage::serve && game.balls().size() == 1);
    CHECK(game.paddle() == (Brickbreaker::left + Brickbreaker::paddle_w / 2) * Brickbreaker::one);
    game.step(640, true);
    CHECK(game.phase() == Stage::play);
    CHECK(game.paddle() == 80 * Brickbreaker::one);
    // A wide paddle and its end; three balls; one more in hand, no more than most_lives.
    game.caught('W');
    CHECK(game.paddle_width() == Brickbreaker::wide_w);
    const int fast = game.speed();
    game.caught('S');
    CHECK(game.speed() < fast);
    game.caught('M');
    CHECK(game.balls().size() == 3);
    game.caught('M');
    CHECK(game.balls().size() == size_t(Brickbreaker::most_balls));
    for (int i = 0; i < 10; ++i) game.caught('+');
    CHECK(game.lives() == Brickbreaker::most_lives);
}

void test_lost() {
    // Staying away from it loses every ball, and the game ends and stays ended.
    Brickbreaker game(7);
    int lost = 0, over = 0;
    for (int i = 0; i < 120 * 60 * 10 && !game.over(); ++i) {
        play(game, idle(game));
        for (const Brickbreaker::Happened& h : game.take_events()) {
            lost += h.what == Brickbreaker::Event::lost;
            over += h.what == Brickbreaker::Event::over;
        }
    }
    CHECK(game.over() && game.lives() == 0);
    CHECK(over == 1 && lost >= 2);
    const uint64_t at_end = game.digest();
    game.step(640, true);
    CHECK(game.digest() == at_end);
}

void test_every_wall() {
    // Every wall can be broken through, the balls never outside the field,
    // and the score only ever going up.
    Brickbreaker game(3);
    int64_t score = 0;
    bool inside = true, rising = true;
    for (int i = 0; i < 120 * 60 * 60 && game.wall() < Brickbreaker::wall_count() && !game.over(); ++i) {
        play(game, perfect(game));
        for (const Brickbreaker::Ball& b : game.balls()) {
            inside &= b.x >= Brickbreaker::left * Brickbreaker::one &&
                      b.x <= (Brickbreaker::right - Brickbreaker::ball_size) * Brickbreaker::one &&
                      b.y >= Brickbreaker::top * Brickbreaker::one;
        }
        rising &= game.score() >= score;
        score = game.score();
    }
    std::printf("every wall: %d broken through, %u steps, score %lld, digest %llx\n", game.wall(), game.steps(),
                static_cast<long long>(game.score()), static_cast<unsigned long long>(game.digest()));
    CHECK(inside && rising);
    CHECK(game.wall() == Brickbreaker::wall_count());
}

void test_same_everywhere() {
    // The same seed and the same player: the same game, in this build and
    // every other one (the client's is MSVC's, the live server's GCC's). If
    // the rules change, so does this number; if only a compiler does, it mustn't.
    Brickbreaker a(12345), b(12345), other(12346);
    uint64_t h = 0;
    for (int i = 0; i < 120 * 120; ++i) {
        const uint16_t step = i % 7000 > 6000 ? idle(a) : perfect(a);
        play(a, step);
        play(b, step);
        play(other, step);
        h = h * 31 + a.digest();
    }
    CHECK(a.digest() == b.digest());
    CHECK(a.digest() != other.digest());
    std::printf("same everywhere: %llx\n", static_cast<unsigned long long>(h));
    CHECK(h == 0x6e940e14aca11f84ull);
}

void test_boards() {
    std::vector<ArcadeScore> board;
    CHECK(add_arcade_score(board, {0, 1, "Ann"}) == 0);
    CHECK(add_arcade_score(board, {500, 1, "Ann"}) == 1);
    CHECK(add_arcade_score(board, {500, 2, "Ben"}) == 2);  // (a tie: whoever was first)
    CHECK(add_arcade_score(board, {900, 3, "Cy"}) == 1);
    CHECK(add_arcade_score(board, {400, 1, "Ann"}) == 0);  // (not her best)
    CHECK(add_arcade_score(board, {950, 1, "Ann"}) == 1);
    CHECK(board.size() == 3);
    CHECK(parse_arcade_board(arcade_board_text(board)) == board);
    CHECK(parse_arcade_board("junk\n12\tx\tNo\n-5\t3\tNo\n70\t4\tYes\n") ==
          (std::vector<ArcadeScore>{{70, 4, "Yes"}}));
    for (uint64_t i = 10; i < 30; ++i) add_arcade_score(board, {int64_t(i), i, "P"});
    CHECK(board.size() == arcade_board_size);
    CHECK(add_arcade_score(board, {5, 99, "Low"}) == 0);
    CHECK(arcade_game_of("Arcade: Brickbreaker") == "brickbreaker");
    CHECK(arcade_game_of("Arcade: Other").empty() && arcade_game_of("Slot Machine").empty());
}

std::filesystem::path repo_root() {
    auto p = std::filesystem::current_path();
    while (!p.empty() && !std::filesystem::exists(p / "game" / "items" / "swg_catalog.ini")) {
        auto parent = p.parent_path();
        if (parent == p) break;
        p = parent;
    }
    return p;
}

// A player at their own computer: pays, plays the game it's given at the
// steps' own pace, and tells the server each.
struct Player {
    GameClient& client;
    std::optional<Brickbreaker> game;
    uint32_t serial = 0;
    double next = 0;
    double pace = 1;     // times as fast as it should be
    bool good = false;   // plays perfectly until `until`, then loses
    int64_t until = 0;

    void update(double now) {
        if (client.arcade().game != serial) {
            serial = client.arcade().game;
            game.emplace(client.arcade().seed);
            next = now;
        }
        while (game && !game->over() && next <= now) {
            next += 1.0 / arcade_steps_per_second / pace;
            const uint16_t step = good && game->score() < until ? perfect(*game) : idle(*game);
            play(*game, step);
            client.arcade_step(serial, step);
        }
    }
};

void test_server(double loss) {
    const auto db_path = std::filesystem::temp_directory_path() /
                         std::format("swbfo_arcade_test_{}.sqlite", loss > 0 ? "lossy" : "clean");
    std::filesystem::remove(db_path);
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    ProfessionBook book;
    book.load(root / "game" / "professions" / "professions.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    const net::Vendor first{"Arcade: Brickbreaker", "gambling", {0, 0, 0}, 4, "Cantina"};
    const net::Vendor second{"Arcade: Brickbreaker", "gambling", {1, 0, 1}, 4, "Cantina"};
    const net::Vendor slots{"Slot Machine", "gambling", {0, 0, 0}, 4, "Cantina"};
    int64_t anns = 0, bens = 0;
    {
        SqliteCharacterStore store(db_path);
        net::LoopbackHub links;
        const net::Endpoint server_ep{1, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink a_link{links, {2, 1}}, b_link{links, {3, 1}};
        ServerConfig config;
        config.catalog = &catalog;
        config.professions = &book;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        GameServer server(srv_link, world, config, &store);
        double now = 0;
        const double lag = loss > 0 ? 0.05 : 0;
        net::ImpairedLink a_line{a_link, {.latency = lag, .jitter = lag, .loss = loss}, [&now] { return now; }};
        std::optional<GameClient> a, b;
        a.emplace(a_line, world, ClientConfig{.server = server_ep, .name = "Ann"});
        b.emplace(b_link, world, ClientConfig{.server = server_ep, .name = "Ben"});
        Player ann{*a}, ben{*b};
        const auto run = [&](double seconds, auto until) {
            for (const double end = now + seconds; now < end && !until(); now += 1.0 / 60.0) {
                server.update(now);
                if (a) {
                    a->update(now);
                    ann.update(now);
                }
                if (b) {
                    b->update(now);
                    ben.update(now);
                }
            }
        };
        const auto wait = [&](double seconds) { run(seconds, [] { return false; }); };
        // Asked until it's answered, as the cabinet's screen does.
        const auto ask = [&](uint8_t action) {
            const uint32_t before = a->arcade().revision;
            const int64_t game = a->arcade().game;
            for (int i = 0; i < 40 && a->arcade().revision == before; ++i) {
                a->service(action, "", game, 0);
                wait(0.3);
            }
            CHECK(a->arcade().revision != before);
        };
        server.set_vendors({slots});
        run(20, [&] { return a->player_status().credits > 0 && b->player_status().credits > 0; });
        CHECK(a->status() == GameClient::Status::connected && b->status() == GameClient::Status::connected);
        const int64_t start = a->player_status().credits;

        // A slot machine is no arcade cabinet.
        ask(net::ServiceRequest::arcade_play);
        CHECK(a->arcade().game == 0 && !a->arcade().note.empty());
        CHECK(a->player_status().credits == start);

        // The boards at a cabinet nobody has played: empty.
        server.set_vendors({first});
        ask(net::ServiceRequest::arcade_open);
        CHECK(!a->arcade().here.empty() && a->arcade().here_scores.empty() && a->arcade().galaxy_scores.empty());
        CHECK(a->arcade().note.empty());

        // A play costs 5 credits, once however often it's asked for.
        for (int i = 0; i < 3; ++i) a->service(net::ServiceRequest::arcade_play, "", 0, 0);
        wait(0.1);
        if (loss > 0 && a->arcade().game == 0) ask(net::ServiceRequest::arcade_play);
        CHECK(a->arcade().game == 1 && ann.game);
        wait(loss > 0 ? 3 : 0.5);
        CHECK(a->player_status().credits == start - arcade_play_cost);

        // Played to its end, the server comes to the same score, and puts it
        // on both boards.
        ann.good = true;
        ann.until = 600;
        run(900, [&] { return a->arcade().over; });
        CHECK(ann.game->over());
        anns = ann.game->score();
        CHECK(anns >= 600);
        CHECK(a->arcade().score == anns);
        run(10, [&] { return a->arcade_progress().over; });  // (the last of them can come after the score)
        CHECK(a->arcade_progress().over && a->arcade_progress().steps == ann.game->steps());
        CHECK(a->arcade().here_place == 1 && a->arcade().galaxy_place == 1);
        CHECK(a->arcade().here_scores == (std::vector<net::ArcadeSync::Line>{{"Ann", anns}}));
        CHECK(a->arcade().galaxy_scores == a->arcade().here_scores);
        CHECK(a->arcade().best == anns);
        if (loss > 0) return;  // (the rest needs no bad line)

        // At another cabinet: its own board, and the galaxy's with both. Ben
        // plays 20 times as fast as it goes: the server plays no faster than
        // the time there's been, and gets there in the end.
        server.set_vendors({second});
        b->service(net::ServiceRequest::arcade_open, "", 0, 0);
        wait(0.3);
        CHECK(b->arcade().here != a->arcade().here && b->arcade().here_scores.empty());
        CHECK(b->arcade().galaxy_scores.size() == 1);
        ben.good = true;
        ben.until = 1500;
        ben.pace = 20;
        b->service(net::ServiceRequest::arcade_play, "", 0, 0);
        wait(0.2);
        CHECK(ben.game && b->arcade().game == 1);
        wait(3);
        CHECK(ben.game->steps() > 3000);
        CHECK(b->arcade_progress().steps > 200 && b->arcade_progress().steps < 560);
        run(900, [&] { return b->arcade().over; });
        bens = ben.game->score();
        CHECK(b->arcade().over && b->arcade().score == bens && bens >= 1500);
        CHECK(b->arcade().here_place == 1 && b->arcade().galaxy_place == 1);
        CHECK(b->arcade().here_scores.size() == 1 && b->arcade().galaxy_scores.size() == 2);
        CHECK(b->arcade().galaxy_scores[0].name == "Ben" && b->arcade().galaxy_scores[1].name == "Ann");

        // A worse game leaves the board as it was.
        ann.until = 50;
        a->service(net::ServiceRequest::arcade_play, "", 1, 0);
        wait(0.2);
        CHECK(a->arcade().game == 2 && !a->arcade().over);
        run(900, [&] { return a->arcade().over; });
        CHECK(a->arcade().over && a->arcade().score < anns && a->arcade().galaxy_place == 0);
        CHECK(a->arcade().best == anns && a->arcade().galaxy_scores[1].score == anns);

        // Without 5 credits on you: no game, and told why.
        CHECK(store.find_by_name("Ann")->credits >= arcade_play_cost);

        // Leaving in the middle of a better one still counts, as far as it got.
        ann.until = 1'000'000;
        a->service(net::ServiceRequest::arcade_play, "", 2, 0);
        run(900, [&] { return ann.serial == 3 && ann.game->score() > bens + 100; });
        wait(1);
        const int64_t reached = a->arcade_progress().score;
        CHECK(!ann.game->over() && reached > bens);
        a->disconnect();
        wait(0.3);
        b->service(net::ServiceRequest::arcade_open, "", 0, 0);
        wait(0.3);
        CHECK(b->arcade().galaxy_scores[0].name == "Ann");
        CHECK(b->arcade().galaxy_scores[0].score >= reached);
        anns = b->arcade().galaxy_scores[0].score;
        b->disconnect();
        wait(0.3);
    }
    {
        // Kept across a restart; too poor to play; and someone who's gone
        // leaves the boards.
        SqliteCharacterStore store(db_path);
        CHECK(store.get_extra(store.find_by_name("Ben")->id, "arcade_brickbreaker") == std::format("{} 1", bens));
        CHECK(store.get_extra(store.find_by_name("Ann")->id, "arcade_brickbreaker") == std::format("{} 3", anns));
        store.remove(store.find_by_name("Ann")->id);
        const CharacterRecord ben = *store.find_by_name("Ben");
        store.update_economy(ben.id, arcade_play_cost - 1, 0, 0, 0);
        net::LoopbackHub links;
        net::LoopbackLink srv_link{links, {1, 1}};
        net::LoopbackLink b_link{links, {3, 1}};
        ServerConfig config;
        config.catalog = &catalog;
        config.professions = &book;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        GameServer server(srv_link, world, config, &store);
        server.set_vendors({second});
        GameClient b(b_link, world, ClientConfig{.server = {1, 1}, .name = "Ben"});
        double now = 0;
        const auto wait = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                b.update(now);
            }
        };
        wait(0.5);
        b.service(net::ServiceRequest::arcade_play, "", 0, 0);
        wait(0.3);
        CHECK(b.arcade().game == 0 && !b.arcade().note.empty());
        CHECK(b.player_status().credits == arcade_play_cost - 1);
        CHECK(b.arcade().here_scores == (std::vector<net::ArcadeSync::Line>{{"Ben", bens}}));
        CHECK(b.arcade().galaxy_scores == b.arcade().here_scores);
    }
    std::filesystem::remove(db_path);
}

} // namespace

int main() {
    test_rules();
    test_lost();
    test_every_wall();
    test_same_everywhere();
    test_boards();
    test_server(0);
    test_server(0.3);
    return swbfo::test::finish("arcade_test");
}
