#pragma once
// The arcade cabinets in the casinos (a "gambling" service named "Arcade:
// <game>", at a slot machine terminal): what a play costs, the high scores,
// and Brickbreaker's rules.
//
// A score anyone can see has to be the server's. The player's own computer
// draws the game and plays it at once, and sends what the player did in each
// step; the server plays the very same game from that and its own seed
// (server_arcade.cpp), and only the score it comes to counts. So the rules
// are whole numbers throughout: a Windows client and a Linux server must
// come to the same game, bit for bit.

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace swbfo::core {

inline constexpr int64_t arcade_play_cost = 5;       // credits a play
inline constexpr int arcade_steps_per_second = 120;  // a game's fixed step
inline constexpr size_t arcade_board_size = 10;      // places on a high score board

// The game a service's name gives ("Arcade: Brickbreaker": "brickbreaker");
// empty if it isn't a cabinet, or not of a game there is.
std::string arcade_game_of(std::string_view service_name);

// --- High scores ------------------------------------------------------------

struct ArcadeScore {
    int64_t score = 0;
    uint64_t character = 0;
    std::string name;

    friend bool operator==(const ArcadeScore&, const ArcadeScore&) = default;
};

// A board as text for the store (one "score<tab>character<tab>name" a line,
// best first), and back. Lines it can't read are left out.
std::vector<ArcadeScore> parse_arcade_board(std::string_view text);
std::string arcade_board_text(std::span<const ArcadeScore> board);

// `score` put on the board: each character has one place, their best. Ties
// go to whoever was there first. The place it took (1: first), or 0 if it
// made none (too low, or no better than their own).
int add_arcade_score(std::vector<ArcadeScore>& board, const ArcadeScore& score);

// --- Brickbreaker -----------------------------------------------------------

// A wall of bricks, a paddle and a ball, on a field of 160 x 120 pixels.
// Positions are in 1/65536ths of a pixel, directions in 1/256ths of a degree
// clockwise from straight up.
class Brickbreaker {
public:
    static constexpr int cols = 13;
    static constexpr int one = 65536;  // a pixel
    static constexpr int field_w = 160, field_h = 120;
    static constexpr int brick_w = 11, brick_h = 4, pitch_x = 12, pitch_y = 5;
    static constexpr int wall_x = 2, wall_y = 18;    // the first brick's corner
    static constexpr int top = 10, left = 1, right = 159;  // the field's edges
    static constexpr int paddle_y = 112, paddle_h = 3, paddle_w = 24, wide_w = 38;
    static constexpr int ball_size = 3, drop_size = 9;
    static constexpr int start_lives = 3, most_lives = 6, most_balls = 9;
    static constexpr int extra_life = 5000;  // points for each ball more in hand
    static constexpr int wall_bonus = 250;   // times the wall's number
    static constexpr int most_chain = 8;     // a chain's bricks are worth 10, 20 ... 80

    enum class Phase : uint8_t { serve, play, lost, cleared, over };

    // What happened in a step, for the screen to sound and show.
    enum class Event : uint8_t {
        wall, paddle, brick, crack, launch, power, life, lost, clear, over
    };
    struct Happened {
        Event what;
        int at = 0;  // brick: its index
    };

    struct Ball {
        int x = 0, y = 0;  // its corner
        int angle = 0;
    };
    struct Drop {
        int x = 0, y = 0;
        char kind = 'W';  // W wide, S slow, M three balls, + another in hand
    };

    explicit Brickbreaker(uint64_t seed);

    // One step: where the player wants the paddle's middle (eighths of a
    // pixel from the field's left, 0 .. 1280) and whether they pressed to
    // launch. Past the game's end nothing changes.
    void step(int want, bool press);

    Phase phase() const { return phase_; }
    bool over() const { return phase_ == Phase::over; }
    uint32_t steps() const { return steps_; }
    int64_t score() const { return score_; }
    int lives() const { return lives_; }
    int wall() const { return wall_; }  // walls broken through
    int bricks_left() const { return left_; }
    int chain() const { return chain_; }
    int paddle() const { return paddle_; }
    int paddle_width() const { return wide_ > 0 ? wide_w : paddle_w; }
    int wide_steps() const { return wide_; }
    int speed() const;  // pixels a second
    std::span<const uint8_t> bricks() const { return bricks_; }    // hits left, cols to a row
    std::span<const uint8_t> riveted() const { return riveted_; }  // 1: it began with two
    const std::vector<Ball>& balls() const { return balls_; }
    const std::vector<Drop>& drops() const { return drops_; }

    // What has happened since the last call.
    std::vector<Happened> take_events();

    // The walls there are, in turn (then round again, faster).
    static int wall_count();
    static const char* wall_name(int wall);
    static std::span<const std::string_view> wall_rows(int wall);

    // For tests: what a caught capsule does.
    void caught(char kind);
    // A number that differs when two games do (every position, brick and count).
    uint64_t digest() const;

private:
    uint32_t random();
    void build();
    void serve();
    void enter(Phase phase);
    void step_balls();
    void step_ball(Ball& ball, int travel);
    void step_drops();
    bool strike(int x, int y);
    void hit(int index);
    void add_score(int64_t points);
    void happened(Event what, int at = 0);

    uint64_t rng_ = 0;
    Phase phase_ = Phase::serve;
    uint32_t steps_ = 0;
    uint32_t phase_at_ = 0;
    int64_t score_ = 0;
    int lives_ = start_lives;
    int wall_ = 0;
    int left_ = 0;
    int chain_ = 0;
    int hits_ = 0;  // bricks since the serve: the ball speeds up
    int paddle_ = field_w / 2 * one;
    int wide_ = 0, slow_ = 0;  // steps left of each
    std::vector<uint8_t> bricks_, riveted_;
    std::vector<Ball> balls_;
    std::vector<Drop> drops_;
    std::vector<Happened> events_;
};

// A player's steps on the wire: each `want` (0 .. 1280) with the launch press
// in its top bit.
inline constexpr uint16_t arcade_press_bit = 0x8000;
inline constexpr uint16_t arcade_step(int want, bool press) {
    return uint16_t((want < 0 ? 0 : want > Brickbreaker::field_w * 8 ? Brickbreaker::field_w * 8 : want) |
                    (press ? arcade_press_bit : 0));
}

} // namespace swbfo::core
