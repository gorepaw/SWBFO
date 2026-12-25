#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <atomic>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "swbfo/core/conquest.h"
#include "swbfo/core/movement.h"
#include "swbfo/core/vec3.h"

namespace swbfo::core {

class World;

// Where a soldier can walk on a battlefield, for bots: a grid of small cells,
// each with the surfaces stacked in it, top down (the ground; a walkway or
// a bunker's floor under the hill; a bridge over a river), with room for a
// body between them. A surface is walkable if a body (a little wider than a
// character's) fits there: it isn't too steep (with a margin), no wall overlaps it between
// its knees and head, and nothing hangs over it much below head height. From a
// surface, a soldier stepping into the next cell lands on the highest
// surface there it can reach: one at most a step up (or a walkable slope),
// or any lower one, dropping onto it; it must be walkable. Barriers
// (Battlefront's AI barriers) are walkable but cost more, so paths go around
// them when that's not a long way (unless a route starts or ends in one: a
// post inside it). So do surfaces at an edge (a drop within
// a body's reach: the side of a ramp, a ledge's lip), and straight lines
// between corners don't run along them, so a bot that strays a little
// doesn't fall off: routes keep to the middle of a ramp or a walkway. Cells outside the battlefield (its bounds
// and boundaries) aren't walkable, nor are death regions. Surfaces sealed
// inside a big solid (the middle of a boulder, a bunker's roof under its
// hill) look walkable but can't be reached; a search for one ends at the
// nearest place it can reach, after visiting everything else it may.
//
// The grid is worked out lazily, in tiles, where searches go, so a big map
// costs only where bots walk. Searches share the grid's scratch space: use
// one NavGrid from one thread (but see build_apart).
class NavGrid {
    struct Tile;

public:
    struct Settings {
        double cell = 0.5;               // m
        double clearance = 0.15;         // m kept from walls, beyond the body's radius
        double barrier_cost = 4;         // a barrier's cells cost this many times their length
        double edge_cost = 3;            // an edge's cells, likewise
        // Deep water's cells (swum: World::swim_floor_at), likewise. Over 1,
        // straight lines between corners don't run into water from dry
        // ground either (but may end in it), so a route kept to a bridge
        // isn't straightened across the river. A route out of water costs
        // the same as ever: a soldier who fell in swims out the nearest way
        // that leads on. 1 (a match's): water is ground like any other.
        double water_cost = 1;
        // Degrees under the steepest slope a soldier walks up that a route
        // may take: bots keep off slopes they'd barely climb.
        double slope_margin = 5;
        // Cells a search may visit. Hoth's 1-flag routes, from the main
        // hangar round the glacier into the second hangar and back, need
        // about 250000; with fewer a route ends on the glacier over the flag.
        size_t max_expansions = 300000;
        // Cells leads_back looks at: pockets bigger than this (5000 m2 of
        // half-meter cells) lead back as far as it's concerned. A drop from
        // where the ground below can't climb back to (a cliff top, a ledge
        // only a jetpack reaches) sees everything it may before it gives up,
        // at each new landing a bot looks over: with max_expansions' worth, a
        // simulated Felucia battle took 17 s a second of play (1.5 s with this).
        size_t drop_expansions = 20000;
        // Shut in where the grid sees no way on (somewhere a soldier got to
        // that the grid says it can't), a route starts straight out to the
        // nearest place within this far that leads on.
        double pocket_reach = 8;  // m
        // How far around a cell to look for the model it may be shut in.
        double inside_reach = 40;  // m
    };

    // `world` must outlive the grid. `move` gives the body's size, step and
    // steepest walkable slope.
    NavGrid(const World& world, const Battlefield& field, const MoveParams& move = {});
    NavGrid(const World& world, const Battlefield& field, const MoveParams& move, const Settings& settings);
    ~NavGrid();
    NavGrid(const NavGrid&) = delete;
    NavGrid& operator=(const NavGrid&) = delete;

    // A route for a soldier with feet at `from` to `to` (on the surface
    // nearest its height): the corners to walk to, in order, on the ground
    // (straight lines between them are walkable), ending at `to`, or at the
    // nearest place to it that can be reached. Empty if `from` has nowhere
    // to go. With `most`, none of its searches looks at more than that many
    // surfaces (0: Settings::max_expansions), and a route it can't find in
    // them ends at the nearest place to `to` it saw: for whoever needn't get
    // there (a town's walker, a creature after someone), in a loop that
    // can't wait a quarter second for the answer.
    std::vector<Vec3> find_path(Vec3 from, Vec3 to, size_t most = 0) const;
    // Whether a soldier with feet at `from` walks to `to` (the walkable
    // surface nearest it, within a few meters). Searched back from `to`
    // first: a place with no way in (a yard walled all round, a mesa's top)
    // is told by the little that walks to it, not by a search of everything
    // round `from`. Each search in at most `most` surfaces (0:
    // Settings::max_expansions); not found in them, no.
    bool walks_to(Vec3 from, Vec3 to, size_t most = 0) const;
    // Whether a soldier with feet at a can walk straight to b (and end up at
    // its height) without leaving the walkable surfaces or entering a
    // barrier.
    bool clear_line(Vec3 a, Vec3 b) const;
    // Whether the surface under feet at `point` is walkable.
    bool walkable(Vec3 point) const;
    // Whether the surface under feet at `point` is deep water's (swum).
    bool water(Vec3 point) const;
    const Settings& settings() const { return settings_; }
    // Whether there's walkable ground at (x, z) between heights low and high
    // (the highest surface up to a step over high).
    bool walkable_between(double x, double z, double low, double high) const;
    // Whether a soldier with feet at `point` stands on ground a grid made
    // with `move` and `settings` would call walkable: the surface at most a
    // step over the feet, tested as a grid tests a cell's (the slope, no
    // wall in the widened body, nothing overhead, no rail's coping, not shut
    // inside a model, no too-steep ground beside it), with no battlefield
    // (its bounds, barriers and death regions aren't looked at). For a spot
    // picked with no grid at hand (city_spawn_spot: Coronet's South-East
    // Outskirts put two fighters against a wall no bot's grid stands on).
    static bool stands(const World& world, Vec3 point, const MoveParams& move, const Settings& settings);
    // The same with the default Settings. (Not `const Settings& = {}`: GCC
    // can't take a default argument of a nested class with member
    // initialisers inside its enclosing class; the VPS's server build broke.)
    static bool stands(const World& world, Vec3 point, const MoveParams& move);
    // Whether a soldier with feet at `from` who drops to `landing` can walk
    // back from there (off a walkway onto Kamino's pod roofs, no way up from
    // them: no). Remembered: a pocket once found is known in all of it.
    // At most Settings::drop_expansions surfaces, or with `most`, no more
    // than that many (not remembered when it finds a way back): a pocket is
    // smaller, so somewhere that leads on past them leads back (cheap where
    // `from` is far, or out of reach: only small pockets are found).
    bool leads_back(Vec3 from, Vec3 landing, size_t most = 0) const;
    // Forgets what it worked out over the area (x, z; and a little around
    // it), and every pocket and climb it found anywhere: something there
    // changed (was destroyed, or stands again). Worked out again as needed.
    void forget(double min_x, double max_x, double min_z, double max_z) const;
    // Tiles worked out so far (here, or copied: from its store, or installed).
    size_t tiles_built() const { return built_; }
    // Tiles it worked out itself (not copied), its guide's too.
    size_t tiles_worked_out() const { return worked_out_ + (guide_ ? guide_->tiles_worked_out() : 0); }

    // Ground worked out once for grids made alike (the same world,
    // battlefield, body and settings: a city battle's planner, its bots'
    // grid, and the warming before it goes live, NavWarmup): the tiles one
    // works out, the others copy, and the climbs one finds (walks_up), the
    // others know; its guide's too. Safe to share between threads.
    class Store;
    static std::shared_ptr<Store> make_store();
    // Shares `store` from now on (none: shares nothing). The first grid to
    // share a store makes it its own kind; one unlike that (another
    // battlefield's, or other settings) isn't let in: false. A grid that
    // builds apart (build_apart) or forgets (forget) leaves its store.
    bool share(std::shared_ptr<Store> store) const;

    // From now on it works nothing out itself, and may be read from several
    // threads at once (a battle's bots, thinking on a few): where it hasn't
    // the ground yet nothing's walkable and no line is clear, and the tile
    // is wanted (take_wanted) from whoever works them out (RoutePlanner, on
    // a grid of its own: built_tile there, install here). No routes from it:
    // find_path and leads_back throw. forget, install and this: only while
    // no other thread reads it.
    void build_apart() const;
    bool builds_apart() const { return apart_; }
    // The tiles asked of it since the last call that it hasn't (each once).
    std::vector<size_t> take_wanted() const;
    // Wants the tiles over an area (x, z) it hasn't, ahead of anyone asking.
    void want(double min_x, double max_x, double min_z, double max_z) const;
    // A tile of this grid's (worked out now, if it wasn't) for another grid
    // of the same battlefield, and that grid taking it.
    struct Built {
        size_t index = 0;
        std::shared_ptr<Tile> tile;
    };
    Built built_tile(size_t index) const;
    void install(Built built) const;

private:
    struct Cell {
        int x, z;
    };
    static constexpr int tile_bits = 5;  // 32 x 32 cells
    static constexpr int tile_size = 1 << tile_bits;
    static constexpr int max_layers = 6;  // surfaces kept per cell, from the top
    static constexpr int node_bits = 13;  // a tile's surfaces: up to 32 x 32 x 6
    static constexpr uint8_t walkable_bit = 1, barrier_bit = 2, edge_bit = 4;
    static constexpr uint8_t pocket_bit = 8;  // found shut in, no way out to where soldiers came from
    static constexpr uint8_t water_bit = 16;  // deep water's swim floor
    // A surface: its tile's index, then its own within the tile.
    using Node = int64_t;

    Node make_node(int tx, int tz, int n) const { return ((int64_t(tz) * tiles_x_ + tx) << node_bits) | n; }

    bool inside(int x, int z) const { return x >= 0 && z >= 0 && x < width_ && z < depth_; }
    // The steepest slope a route takes.
    double slope_degrees() const { return move_.max_slope_degrees - settings_.slope_margin; }
    Cell cell_at(Vec3 p) const;
    Vec3 center(int x, int z) const;
    Tile& tile(int x, int z) const;  // the tile holding cell (x, z), worked out if it isn't yet
    void want_tile(size_t index) const;
    Tile& tile_of(Node node) const;
    void build(Tile& tile, int tile_x, int tile_z) const;  // its ground (no search scratch space)
    std::vector<double> likeness() const;  // what grids sharing a store must have alike
    NavGrid& guide() const;  // guide_, made if it isn't yet
    std::shared_ptr<Store> guide_store() const;  // its store's guide's (none without a store)
    float height(Node node) const;
    uint8_t flags(Node node) const;
    Cell cell_of(Node node) const;
    // The surface a soldier at height `from` lands on stepping into cell
    // (x, z) from cell `source`: the highest it can reach (a step up, or up
    // a slope rising toward it, or any way down). -1 if none.
    Node land(int x, int z, float from, Cell source) const;
    // land, for a soldier on surface `source` (in cell `at`) stepping
    // (dx, dz) (each -1 to 1): remembered (but not on a grid that builds
    // apart). A search asks it the same of each surface again and again,
    // and a drop's checks look at the world all round.
    Node land_from(Node source, Cell at, int dx, int dz) const;
    // Whether a soldier at height `from` in cell `source`, walking toward
    // the middle of cell (x, z), gets there at `to_height` (remembered).
    bool walks_up(Cell source, double from, int x, int z, double to_height) const;
    // The surface under feet at p: the highest at most a step above them.
    Node under(Vec3 p) const;
    // The walkable surface nearest p (horizontally, then in height), within
    // `reach` meters.
    Node nearest_walkable(Vec3 p, double reach) const;
    // Walkable surfaces within `reach` of feet at p that a soldier there
    // could walk straight onto (at most a step up, nothing in the way at
    // knee or chest height), nearest first; none a search with visit stamp
    // `except` saw (0: any).
    std::vector<Node> ways_from(Vec3 p, double reach, uint32_t except) const;
    // find_path; with `shut_in`, only whether its first search saw all it
    // could reach without getting there (marking all that a pocket). Each
    // search in at most `most` surfaces (0: Settings::max_expansions).
    // Water's cells cost `water_cost` (below 0: Settings::water_cost). With
    // `ran_out`, whether it stopped short of a goal it may yet reach: out of
    // surfaces to look at, not out of places to go. With `walks`, only
    // walks_to's answer (no route).
    std::vector<Vec3> route(Vec3 from, Vec3 to, bool* shut_in, size_t most = 0, double water_cost = -1,
                            bool* ran_out = nullptr, bool* walks = nullptr) const;
    // Water dear (Settings::water_cost over 1), a route whose search ran
    // out: found first on guide_ (the same ground in cells guide_cell
    // across, a quarter as many to look at; 2 m lost Tyrena's high bridge,
    // narrow and slanting across the cells), then walked out on this grid a
    // stretch at a time between its corners. None if the guide's search
    // (twice `most`) runs out too (then `ran_out_too`), or a stretch
    // can't be walked out.
    std::optional<std::vector<Vec3>> guided_route(Vec3 from, Vec3 to, size_t most, bool* ran_out_too) const;
    static constexpr double guide_cell = 1.0;  // m

    const World& world_;
    MoveParams move_;
    Settings settings_;
    double max_rise_;  // m per m: the steepest walkable slope
    std::vector<Barrier> barriers_;
    Battlefield area_;  // the battlefield's bounds, boundaries and death regions (no teams or posts)
    double x0_ = 0, z0_ = 0;  // corner of cell (0, 0)
    int width_ = 0, depth_ = 0;
    int tiles_x_ = 0, tiles_z_ = 0;
    mutable std::vector<std::unique_ptr<Tile>> tiles_;
    mutable std::vector<size_t> built_indices_;
    mutable std::unordered_map<uint64_t, bool> climbs_;  // walks_up's answers
    mutable std::unordered_map<uint64_t, bool> leads_back_;  // landings found to lead back, by 2 m square and height
    mutable size_t built_ = 0;
    mutable size_t worked_out_ = 0;
    mutable std::shared_ptr<Store> store_;  // shared (share), if any
    mutable uint32_t search_ = 0;
    // build_apart: what its readers share besides the tiles.
    mutable bool apart_ = false;
    mutable std::mutex apart_mutex_;       // wanted_, asked_, and climbs_ then
    mutable std::vector<size_t> wanted_;
    mutable std::vector<uint8_t> asked_;   // per tile: wanted already
    mutable std::unique_ptr<NavGrid> guide_;  // guided_route's, made when first wanted
};

// Routes worked out off the thread that asks for them: a battle's bots ask
// here and walk on (their old route, or stand) until the answer comes, so
// one long search (a quarter second across a big map, over a second at
// times) holds up no one's thinking. Each worker thread has a grid of its
// own (NavGrid is one thread's), worked out where its searches go. The
// ground itself too, for the grid the bots think with (NavGrid::build_apart):
// the tiles it wants, mostly worked out already by the searches.
class RoutePlanner {
public:
    // `world` must outlive the planner. `threads`: workers (at least one),
    // each grid's `settings` those of the grid its routes are for.
    // With `store`, its grids share it (NavGrid::share): ground worked out
    // ahead (NavWarmup), or by grids before.
    RoutePlanner(const World& world, const Battlefield& field, int threads = 1,
                 const NavGrid::Settings& settings = {}, std::shared_ptr<NavGrid::Store> store = nullptr);
    ~RoutePlanner();
    RoutePlanner(const RoutePlanner&) = delete;
    RoutePlanner& operator=(const RoutePlanner&) = delete;

    // Asks for NavGrid::find_path(from, to): the number to take() it by.
    uint64_t ask(Vec3 from, Vec3 to);
    // The route asked for as `ticket`, once it's worked out (handed over
    // once: forgotten then); nothing while it isn't.
    std::optional<std::vector<Vec3>> take(uint64_t ticket);
    // A route no longer wanted (asked for, worked out or not).
    void cancel(uint64_t ticket);
    // Something was destroyed, or stands again: every grid forgets what it
    // worked out (NavGrid::forget) before its next route, and the tiles
    // wanted or waiting to be taken are dropped (asked for again).
    void forget();
    // Tiles a grid that builds apart wants (NavGrid::take_wanted), and those
    // ready for it since the last call (NavGrid::install).
    void want_tiles(std::vector<size_t> tiles);
    std::vector<NavGrid::Built> take_tiles();
    // Whether a soldier at `from` who drops to `landing` can walk back
    // (NavGrid::leads_back), as far as is known: looked into here from the
    // first time it's asked, and until it's found out, yes (most drops
    // do; the search for the way back round a cliff is the long one),
    // unless that landing was found to lead nowhere from somewhere else.
    bool leads_back(Vec3 from, Vec3 landing);

    // What its routes cost since the last call.
    struct Perf {
        uint64_t routes = 0;
        double seconds = 0;      // working them out, summed
        double worst = 0;        // the longest one
        double worst_wait = 0;   // the longest from asked to worked out
        uint64_t tiles = 0;      // tiles handed over
        double tile_seconds = 0;
        uint64_t drops = 0;      // drops looked into (leads_back)
        double drop_seconds = 0;
    };
    Perf take_perf();

private:
    struct Request {
        uint64_t ticket = 0;
        Vec3 from, to;
        std::chrono::steady_clock::time_point asked;
    };
    void work(size_t worker);

    const World& world_;
    Battlefield field_;
    NavGrid::Settings settings_;
    std::shared_ptr<NavGrid::Store> store_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<Request> waiting_;
    std::unordered_map<uint64_t, std::vector<Vec3>> done_;
    std::unordered_set<uint64_t> working_;    // being worked out now
    std::unordered_set<uint64_t> cancelled_;  // of those: not wanted when done
    std::deque<size_t> tiles_wanted_;
    std::vector<NavGrid::Built> tiles_done_;
    // Drops (leads_back), by the 2 m squares (and meter of height) of where
    // it's from and where it lands.
    struct Drop {
        uint64_t from = 0, landing = 0;
        bool operator==(const Drop&) const = default;
    };
    struct DropHash {
        size_t operator()(const Drop& d) const {
            return std::hash<uint64_t>()(d.from * 0x9E3779B97F4A7C15ull ^ d.landing);
        }
    };
    struct DropAsked {
        Drop key;
        Vec3 from, landing;
    };
    std::deque<DropAsked> drops_wanted_;
    std::unordered_map<Drop, int8_t, DropHash> drops_;  // -1: not known yet; 0: no way back; 1: leads back
    std::unordered_set<uint64_t> pockets_;              // landings found to lead nowhere
    uint64_t next_ticket_ = 1;
    uint32_t forgets_ = 0;  // how many times forget() was called
    Perf perf_;
    bool stop_ = false;
    std::vector<std::thread> threads_;
};

// A battlefield's ground worked out ahead of its bots (a city battle's, in
// its minute's warning, so their first routes don't wait seconds on it),
// on threads of its own, into a store their grids share (NavGrid::share):
// the routes asked for (each staging point to each post: the first they'll
// want), longest first, as find_path works them out, for the tiles they
// cross (their guide's too) and the climbs on them. Not every tile: a big
// town's guide tiles alone took 40 s on two threads, most never searched.
// A route from a grid sharing the store is the one a grid of its own finds.
// Destroyed, it stops, after the routes being worked out then.
class NavWarmup {
public:
    // `world` must outlive it.
    NavWarmup(const World& world, const Battlefield& field, const NavGrid::Settings& settings,
              std::vector<std::pair<Vec3, Vec3>> routes, int threads = 2);
    ~NavWarmup();
    NavWarmup(const NavWarmup&) = delete;
    NavWarmup& operator=(const NavWarmup&) = delete;

    const std::shared_ptr<NavGrid::Store>& store() const { return store_; }
    bool done() const { return finished_.load() == threads_.size(); }
    // Starts no more routes (done once those being worked out are).
    void stop() { stop_ = true; }
    // When done: how long it took (s), and the routes worked out.
    double seconds() const { return seconds_.load(); }
    size_t routes_done() const { return routes_done_.load(); }

private:
    void work(const World& world, const Battlefield& field, const NavGrid::Settings& settings);

    std::shared_ptr<NavGrid::Store> store_;
    std::vector<std::pair<Vec3, Vec3>> routes_;
    std::atomic<bool> stop_{false};
    std::atomic<size_t> next_{0}, routes_done_{0}, finished_{0};
    std::atomic<double> seconds_{0};
    std::chrono::steady_clock::time_point began_;
    std::vector<std::thread> threads_;
};

} // namespace swbfo::core
