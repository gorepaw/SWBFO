#include "swbfo/core/arcade.h"

#include <algorithm>
#include <charconv>
#include <cstdlib>

namespace swbfo::core {

namespace {

constexpr int degree = 256;  // an angle's

// sin of 0 .. 90 degrees, in 65536ths.
constexpr std::array<int, 91> sines{
    0, 1144, 2287, 3430, 4572, 5712, 6850, 7987, 9121, 10252,
    11380, 12505, 13626, 14742, 15855, 16962, 18064, 19161, 20252, 21336,
    22415, 23486, 24550, 25607, 26656, 27697, 28729, 29753, 30767, 31772,
    32768, 33754, 34729, 35693, 36647, 37590, 38521, 39441, 40348, 41243,
    42126, 42995, 43852, 44695, 45525, 46341, 47143, 47930, 48703, 49461,
    50203, 50931, 51643, 52339, 53020, 53684, 54332, 54963, 55578, 56175,
    56756, 57319, 57865, 58393, 58903, 59396, 59870, 60326, 60764, 61183,
    61584, 61966, 62328, 62672, 62997, 63303, 63589, 63856, 64104, 64332,
    64540, 64729, 64898, 65048, 65177, 65287, 65376, 65446, 65496, 65526,
    65536,
};

// An angle brought within -180 .. 180 degrees.
int wrapped(int angle) {
    while (angle > 180 * degree) angle -= 360 * degree;
    while (angle < -180 * degree) angle += 360 * degree;
    return angle;
}

int sine(int angle) {
    angle = wrapped(angle);
    if (angle < 0) return -sine(-angle);
    if (angle > 90 * degree) angle = 180 * degree - angle;
    const int whole = angle / degree, part = angle % degree;
    if (whole >= 90) return sines[90];
    return sines[size_t(whole)] + (sines[size_t(whole) + 1] - sines[size_t(whole)]) * part / degree;
}

int cosine(int angle) { return sine(angle + 90 * degree); }

struct Wall {
    const char* name;
    std::vector<std::string_view> rows;  // Brickbreaker::cols across: '#' a brick, 'X' a riveted one
};

const std::vector<Wall>& walls() {
    static const std::vector<Wall> all{
        {"THE WALL",
         {"#############",
          "#############",
          "#############",
          "#############",
          "#############",
          "#############"}},
        {"TIE FIGHTER",
         {"X...........X",
          "X...........X",
          "X....###....X",
          "X...#XXX#...X",
          "#####XXX#####",
          "X...#XXX#...X",
          "X....###....X",
          "X...........X",
          "X...........X"}},
        {"CHECKPOINT",
         {"#.#.#.#.#.#.#",
          ".X.X.X.X.X.X.",
          "#.#.#.#.#.#.#",
          ".#.#.#.#.#.#.",
          "#.#.#.#.#.#.#",
          ".X.X.X.X.X.X.",
          "#.#.#.#.#.#.#"}},
        {"STAR DESTROYER",
         {"......X......",
          ".....###.....",
          ".....#X#.....",
          "....##X##....",
          "...###X###...",
          "..####X####..",
          ".#####X#####.",
          "XXXXXXXXXXXXX",
          "...##...##..."}},
        {"WALKER",
         {"...#########.",
          "XX.#########.",
          "XXXXXXXXXXXX.",
          "XX.#########.",
          "...##.....##.",
          "...#.......#.",
          "...#.......#.",
          "..##......##."}},
        {"X-WING",
         {"X...........X",
          ".##.......##.",
          "...##...##...",
          ".....XXX.....",
          "#####XXX#####",
          ".....XXX.....",
          "...##...##...",
          ".##.......##.",
          "X...........X"}},
        {"BATTLE STATION",
         {"....#####....",
          "..####..###..",
          ".####....###.",
          ".#####..####.",
          "XXXXXXXXXXXXX",
          ".###########.",
          ".###########.",
          "..#########..",
          "....#####...."}},
        {"BLAST DOOR",
         {"XXXXXXXXXXXXX",
          "X#####.#####X",
          "X####...####X",
          "X###..X..###X",
          "X##..XXX..##X",
          "X###..X..###X",
          "X####...####X",
          "X#####.#####X"}},
    };
    return all;
}

constexpr int second = arcade_steps_per_second;
constexpr int steepest = 60 * degree;  // off straight up, at the paddle's very end
constexpr int split = 20 * degree;     // between the balls an M makes
constexpr int base_speed = 74, level_speed = 5, top_speed = 150;  // pixels a second
constexpr int ramp = 3, ramp_hits = 8;  // faster by this for every so many bricks since the serve
constexpr int slow_percent = 62;
constexpr int drop_speed = 32;
constexpr int drop_percent = 13;        // of bricks broken drop a capsule
constexpr size_t most_drops = 2;        // falling at once
constexpr int wide_time = 16 * second, slow_time = 10 * second;
constexpr int lost_time = second * 9 / 10, cleared_time = second * 9 / 5;
constexpr std::string_view drops_in_turn = "WWWSSMM+";  // each as likely as it's listed

} // namespace

std::string arcade_game_of(std::string_view service_name) {
    constexpr std::string_view before = "Arcade: ";
    if (!service_name.starts_with(before)) return {};
    return service_name.substr(before.size()) == "Brickbreaker" ? "brickbreaker" : "";
}

std::vector<ArcadeScore> parse_arcade_board(std::string_view text) {
    std::vector<ArcadeScore> board;
    while (!text.empty()) {
        const size_t end = text.find('\n');
        const std::string_view line = text.substr(0, end);
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
        const size_t a = line.find('\t');
        const size_t b = a == std::string_view::npos ? a : line.find('\t', a + 1);
        if (b == std::string_view::npos) continue;
        ArcadeScore s;
        const auto number = [&](size_t from, size_t to, auto& out) {
            const char* last = line.data() + to;
            const auto r = std::from_chars(line.data() + from, last, out);
            return r.ec == std::errc{} && r.ptr == last;
        };
        if (!number(0, a, s.score) || !number(a + 1, b, s.character) || s.score <= 0) continue;
        s.name = std::string(line.substr(b + 1));
        if (!s.name.empty()) board.push_back(std::move(s));
    }
    std::stable_sort(board.begin(), board.end(),
                     [](const ArcadeScore& x, const ArcadeScore& y) { return x.score > y.score; });
    if (board.size() > arcade_board_size) board.resize(arcade_board_size);
    return board;
}

std::string arcade_board_text(std::span<const ArcadeScore> board) {
    std::string text;
    for (const ArcadeScore& s : board) {
        text += std::to_string(s.score) + '\t' + std::to_string(s.character) + '\t' + s.name + '\n';
    }
    return text;
}

int add_arcade_score(std::vector<ArcadeScore>& board, const ArcadeScore& score) {
    if (score.score <= 0) return 0;
    const auto own = std::find_if(board.begin(), board.end(),
                                  [&](const ArcadeScore& s) { return s.character == score.character; });
    if (own != board.end()) {
        if (own->score >= score.score) return 0;
        board.erase(own);
    }
    const auto at = std::find_if(board.begin(), board.end(),
                                 [&](const ArcadeScore& s) { return s.score < score.score; });
    const int place = int(at - board.begin()) + 1;
    board.insert(at, score);
    if (board.size() > arcade_board_size) board.resize(arcade_board_size);
    return place <= int(arcade_board_size) ? place : 0;
}

// --- Brickbreaker -----------------------------------------------------------

int Brickbreaker::wall_count() { return int(walls().size()); }
const char* Brickbreaker::wall_name(int wall) { return walls()[size_t(wall) % walls().size()].name; }
std::span<const std::string_view> Brickbreaker::wall_rows(int wall) {
    return walls()[size_t(wall) % walls().size()].rows;
}

Brickbreaker::Brickbreaker(uint64_t seed) : rng_(seed) {
    build();
    serve();
}

// (splitmix64: the same numbers everywhere, which <random>'s distributions aren't.)
uint32_t Brickbreaker::random() {
    rng_ += 0x9E3779B97F4A7C15ull;
    uint64_t z = rng_;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return uint32_t((z ^ (z >> 31)) >> 32);
}

void Brickbreaker::happened(Event what, int at) {
    if (events_.size() < 256) events_.push_back({what, at});  // (the server never takes them)
}

std::vector<Brickbreaker::Happened> Brickbreaker::take_events() {
    std::vector<Happened> out;
    out.swap(events_);
    return out;
}

void Brickbreaker::enter(Phase phase) {
    phase_ = phase;
    phase_at_ = steps_;
}

void Brickbreaker::build() {
    bricks_.clear();
    riveted_.clear();
    left_ = 0;
    for (const std::string_view row : wall_rows(wall_)) {
        for (const char c : row) {
            const uint8_t n = c == 'X' ? 2 : c == '#' ? 1 : 0;
            bricks_.push_back(n);
            riveted_.push_back(n == 2);
            left_ += n > 0;
        }
    }
}

void Brickbreaker::serve() {
    balls_.assign(1, Ball{paddle_ - ball_size * one / 2, (paddle_y - ball_size) * one, 0});
    drops_.clear();
    wide_ = slow_ = chain_ = hits_ = 0;
    enter(Phase::serve);
}

int Brickbreaker::speed() const {
    const int s = std::min(top_speed, base_speed + wall_ * level_speed + hits_ / ramp_hits * ramp);
    return slow_ > 0 ? s * slow_percent / 100 : s;
}

void Brickbreaker::step(int want, bool press) {
    if (over()) return;
    ++steps_;
    const int half = paddle_width() * one / 2;
    want = std::clamp(want, 0, field_w * 8);
    paddle_ = std::clamp(want * (one / 8), left * one + half, right * one - half);
    const uint32_t since = steps_ - phase_at_;
    switch (phase_) {
    case Phase::serve:
        balls_[0].x = paddle_ - ball_size * one / 2;
        if (press) {
            const int off = (11 + int(random() % 18)) * degree;
            balls_[0].angle = random() % 2 == 0 ? off : -off;
            happened(Event::launch);
            enter(Phase::play);
        }
        break;
    case Phase::play:
        if (wide_ > 0) --wide_;
        if (slow_ > 0) --slow_;
        step_drops();
        step_balls();
        break;
    case Phase::lost:
        if (since > uint32_t(lost_time)) serve();
        break;
    case Phase::cleared:
        if (since > uint32_t(cleared_time)) {
            ++wall_;
            build();
            serve();
        }
        break;
    case Phase::over:
        break;
    }
}

void Brickbreaker::step_balls() {
    const int travel = speed() * one / second;
    for (Ball& ball : balls_) {
        step_ball(ball, travel);
        if (left_ == 0) break;
    }
    std::erase_if(balls_, [](const Ball& b) { return b.y >= field_h * one; });
    if (left_ == 0) {
        balls_.clear();
        drops_.clear();
        add_score(int64_t(wall_bonus) * (wall_ + 1));
        happened(Event::clear);
        enter(Phase::cleared);
    } else if (balls_.empty()) {
        --lives_;
        happened(lives_ <= 0 ? Event::over : Event::lost);
        enter(lives_ <= 0 ? Phase::over : Phase::lost);
    }
}

// One axis, then the other: what it runs into turns that axis back. (A step
// is at most top_speed / 120, under two pixels: it can't pass through a brick.)
void Brickbreaker::step_ball(Ball& ball, int travel) {
    const int dx = int(int64_t(travel) * sine(ball.angle) / one);
    int x = ball.x + dx;
    if (x < left * one || x > (right - ball_size) * one) {
        ball.angle = -ball.angle;
        x = std::clamp(x, left * one, (right - ball_size) * one);
        happened(Event::wall);
    } else if (strike(x, ball.y)) {
        ball.angle = -ball.angle;
        x = ball.x;
    }
    const int dy = int(-int64_t(travel) * cosine(ball.angle) / one);
    int y = ball.y + dy;
    if (y < top * one) {
        ball.angle = wrapped(180 * degree - ball.angle);
        y = top * one;
        happened(Event::wall);
    } else if (strike(x, y)) {
        ball.angle = wrapped(180 * degree - ball.angle);
        y = ball.y;
    }
    const int half = paddle_width() * one / 2;
    const int size = ball_size * one;
    if (dy > 0 && ball.y + size <= (paddle_y + paddle_h) * one && y + size >= paddle_y * one &&
        x + size > paddle_ - half && x < paddle_ + half) {
        // Where it meets the paddle sets the way it leaves.
        const int64_t off = std::clamp<int64_t>(x + size / 2 - paddle_, -half, half);
        ball.angle = int(off * steepest / half);
        y = (paddle_y - ball_size) * one;
        chain_ = 0;
        happened(Event::paddle);
    }
    ball.x = x;
    ball.y = y;
}

// The brick a ball with its corner at x, y overlaps, if any, takes a hit.
bool Brickbreaker::strike(int x, int y) {
    const int rows = int(bricks_.size()) / cols;
    for (int corner = 0; corner < 4; ++corner) {
        const int px = (x + (corner % 2) * (ball_size * one - 1)) / one - wall_x;
        const int py = (y + (corner / 2) * (ball_size * one - 1)) / one - wall_y;
        if (px < 0 || py < 0 || px % pitch_x >= brick_w || py % pitch_y >= brick_h) continue;
        const int col = px / pitch_x, row = py / pitch_y;
        if (col >= cols || row >= rows || bricks_[size_t(row * cols + col)] == 0) continue;
        hit(row * cols + col);
        return true;
    }
    return false;
}

void Brickbreaker::hit(int index) {
    if (--bricks_[size_t(index)] > 0) {
        happened(Event::crack);
        return;
    }
    --left_;
    ++hits_;
    chain_ = std::min(chain_ + 1, most_chain);
    happened(Event::brick, index);
    add_score(10 * chain_);
    if (drops_.size() < most_drops && left_ > 0 && random() % 100 < uint32_t(drop_percent)) {
        drops_.push_back({(wall_x + index % cols * pitch_x + 1) * one, (wall_y + index / cols * pitch_y) * one,
                          drops_in_turn[random() % drops_in_turn.size()]});
    }
}

void Brickbreaker::add_score(int64_t points) {
    const int64_t before = score_ / extra_life;
    score_ += points;
    if (score_ / extra_life > before && lives_ < most_lives) {
        ++lives_;
        happened(Event::life);
    }
}

void Brickbreaker::step_drops() {
    const int half = paddle_width() * one / 2;
    std::string got;
    std::erase_if(drops_, [&](Drop& d) {
        d.y += drop_speed * one / second;
        if (d.y + drop_size * one >= paddle_y * one && d.y < (paddle_y + paddle_h) * one &&
            d.x + drop_size * one > paddle_ - half && d.x < paddle_ + half) {
            got += d.kind;
            return true;
        }
        return d.y >= field_h * one;
    });
    for (const char kind : got) caught(kind);
}

void Brickbreaker::caught(char kind) {
    switch (kind) {
    case 'W': wide_ = wide_time; break;
    case 'S': slow_ = slow_time; break;
    case 'M':
        for (size_t i = 0, n = balls_.size(); i < n; ++i) {
            for (const int turn : {-split, split}) {
                if (balls_.size() >= size_t(most_balls)) break;
                Ball b = balls_[i];
                // Never so flat that it takes an age to come down.
                const bool up = std::abs(b.angle) <= 90 * degree;
                const int from = up ? 0 : 180 * degree;
                b.angle = wrapped(from + std::clamp(wrapped(b.angle + turn - from), -steepest, steepest));
                balls_.push_back(b);
            }
        }
        break;
    case '+': lives_ = std::min(lives_ + 1, most_lives); break;
    default: return;
    }
    happened(kind == '+' ? Event::life : Event::power);
}

uint64_t Brickbreaker::digest() const {
    uint64_t h = 14695981039346656037ull;
    const auto add = [&](int64_t v) {
        for (int i = 0; i < 8; ++i) h = (h ^ uint8_t(uint64_t(v) >> (8 * i))) * 1099511628211ull;
    };
    for (const int64_t v : {int64_t(rng_), int64_t(phase_), int64_t(steps_), score_, int64_t(lives_), int64_t(wall_),
                            int64_t(left_), int64_t(chain_), int64_t(hits_), int64_t(paddle_), int64_t(wide_),
                            int64_t(slow_)}) {
        add(v);
    }
    for (const uint8_t b : bricks_) add(b);
    for (const Ball& b : balls_) add(b.x), add(b.y), add(b.angle);
    for (const Drop& d : drops_) add(d.x), add(d.y), add(d.kind);
    return h;
}

} // namespace swbfo::core
