#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "swbfo/core/body.h"
#include "swbfo/core/client.h"
#include "swbfo/core/conquest.h"
#include "swbfo/core/nav.h"
#include "swbfo/core/net/udp.h"
#include "swbfo/core/vec3.h"

namespace swbfo::core {

class BotSeats;
class World;
struct VehicleClass;

// Orbital Assault (docs/ORBITAL_ASSAULT.md, Part 6). Out of a capital
// ship's hangar from `from` for a flyer of `cls`: of directions all round
// (level, a little up and down), the one its hull clears (rays at its middle
// and out at its sides, top and bottom, to past the ship's box) nearest `out`;
// else `out`.
Vec3 hangar_launch(const World& world, const CapitalShip& ship, Vec3 from, Vec3 out, const VehicleClass& cls);
// Boarding: where to stand to fire on a destructible inside a capital ship
// (its middle is often out of sight: a shield generator under a floor), the
// nearest to `from` of the floors round it from which a shot at its middle
// meets it, and with `nav`, that a walk from `from` reaches; or none. The
// shot leaves `eye` over the feet (a body's own: body_size; a battle's spots
// worked out for every bot, boarding_spots, a human's).
std::optional<Vec3> firing_spot(const World& world, const NavGrid* nav, const Battlefield& field, int destructible,
                                Vec3 from, double eye = eye_height);
// A city battle's bot pilot's mark (docs/CITY_BATTLES.md, C9 step 3): the
// nearest to `from`, within `range`, of the systems on the other sides' capital
// ships (not lost) that their shields no longer cover, the outside ones (those
// inside are boarders'), as `client`'s fleet has them: its part and the nearest
// point of its bounds.
inline constexpr double city_mark_range = 3000;
std::optional<std::pair<int, Vec3>> city_ship_mark(const GameClient& client, Vec3 from, double range = city_mark_range);

// A city battle's bots' ground (docs/CITY_BATTLES.md): the battle's area
// (and a little round it), and out past its capital ships' hulls (C9: pilots
// walk their own hangars' decks, boarders the others' ships). Kilometres
// across: their searches are capped.
Battlefield city_battle_ground(Vec3 center, double area_radius, std::span<const CityShip> ships);
// How they route over it: deep water this many times as dear as ground, so
// they keep to Theed's and Tyrena's bridges and banks rather than swim their
// rivers and channels (a soldier swims at half its run, and can't sprint),
// yet one that falls in still swims out. (At 4, Tyrena's fighters swam 25
// to 60 m across its river rather than walk 200 to 700 m round by a bridge.)
inline constexpr double city_water_cost = 25;
NavGrid::Settings city_navigation_settings();

// Soldiers walk through one another (nothing collides them), so bots that
// stop at one spot were drawn as one (two clones at Dearic's post in a city
// battle, two super battle droids and a B1 at Nym's Stronghold). A bot
// steps out of each soldier on foot within this (m, apart at the feet; a
// super battle droid's shoulders are about a meter across) of its own, by
// make_room's push.
inline constexpr double bot_personal_space = 1.2;
// The way out of the soldiers on foot within bot_personal_space of `feet`
// (whoever's `self`, the bot's own id, left out): from each, 1 at its very
// spot to 0 at the edge, summed. Two on one spot part each its own way.
Vec3 make_room(uint32_t self, Vec3 feet, std::span<const GameClient::Remote> others);

// Each destructible's firing spot for boarders landed on its ship's deck (a
// system inside a capital ship; none for the rest): worked out once for a
// battle, on a grid that routes itself (a battle's bots' grid builds apart).
std::vector<std::optional<Vec3>> boarding_spots(const World& world, const NavGrid& nav, const Battlefield& field);

// A battle's bots' ways, worked out before they join: seconds on a big map,
// most for Orbital Assault (its grid reaches up onto the capital ships'
// decks, and the boarding spots are walked to). A hub works them out in the
// background with the battle's world (Hub::Next::Loaded): on its own loop
// Yavin 4's Clone Wars one held the galaxy up 13 s, and a player sent there
// timed out before the battle was up.
struct BotNavigation {
    std::shared_ptr<const NavGrid> grid;
    std::shared_ptr<const std::vector<std::optional<Vec3>>> boarding_spots;  // Orbital Assault's; else none
};
BotNavigation prepare_bot_navigation(const World& world, const Battlefield& field);

// --- Which of its loadouts a bot spawns with (bug report 65) ---
//
// A bot has up to five loadouts (a stock bot's, bot_roster.h: its look's own
// kit first, and nearly always a rocket launcher among them; a plain bot's,
// its team's Battlefront II classes). It spawns with the first one most
// often, the rest evenly: the first has weight (loadouts + 1), each other 1
// (with five, the first 60% of the time, each other 10%), unless it has
// weights of its own (`base`: a roster bot's, its [loadout]s' Weights;
// ClientConfig::loadout_weights). A blank loadout (no weapon but fists: a
// character's unused slot, nothing worn) has weight 0 while another has a
// weapon: a client's bot playing a new character (the website's shots) spent
// two lives in five bare and unarmed in one, and the spawn screen kept it.
//
// Killed, it's more likely to come back with its rocket launcher: its
// anti-vehicle loadouts' weights are multiplied by one of these. THE TWO
// TUNABLES: after any death, and (instead) after a death to someone driving
// or gunning a vehicle. 1 turns one off (vehicle deaths only: set
// rocket_weight_after_death to 1).
inline constexpr double rocket_weight_after_death = 3.0;
inline constexpr double rocket_weight_after_vehicle_death = 6.0;

// How its last life ended, as far as its next loadout cares.
enum class BotDeath : uint8_t {
    none,        // its first spawn (or sent back to spawn alive: not a death)
    killed,      // killed (by anyone or anything)
    by_vehicle,  // killed by someone in a vehicle (its driver or a gunner)
};

// Whether a loadout is for vehicles: its primary a launcher whose missiles
// home on vehicles (Battlefront's rocket and torpedo launchers), or its
// tactical slot a rocket that does (a super battle droid's wrist rocket,
// tactical since bug report 105).
bool anti_vehicle_loadout(const Loadout& loadout);
// Each loadout's weight for a spawn after `last` (the rules above).
std::vector<double> spawn_loadout_weights(std::span<const Loadout> loadouts, BotDeath last,
                                          std::span<const double> base = {});
// The loadout `weights` pick for `roll` (0..1); 0 with none.
size_t pick_weighted(std::span<const double> weights, double roll);

struct BotSkill {
    double aim_error = 1.2;    // degrees: locked to Hard difficulty
    double reaction = 0.25;    // seconds from spotting an enemy to shooting
    double fire_range = 80;    // m
    double cover = 1.0;        // 0..1: how often it takes cover to reload or when hurt
    double dodge = 0.35;       // 0..1: how often it rolls aside in a fight (every few seconds)
    double chain = 0.75;       // 0..1: with a melee combo, how often a hit goes on into the next
    double guard = 0.5;        // 0..1: how often it raises its guard against a melee swing coming
    // An open-world outlaw's part in its camp's fight (CombatBrain, wildlife.h
    // PackRole, admin report 380); match bots leave these be.
    double hold_range = 10;         // m: how close a gun closes on whoever it fights
    bool hold_needs_sight = false;  // holds there only seeing them; else closes on (to 3 m)
    double sidestep = 0.7;          // 0..1: how much a gun strafes as it fights
    double pace = 1.0;              // times its pace closing in

    // Match bots are locked to Hard difficulty.
    static BotSkill preset(std::string_view difficulty = "hard");
};

// How fast (of full speed) to go from `position` heading for `path[corner]`:
// slower within a couple of meters along the route of a drop, so as to land
// near its foot (off the edge at a run, a soldier lands meters past it).
double drop_pace(Vec3 position, const std::vector<Vec3>& path, size_t corner);

// Shared combat helpers for battle bots and open-world bandits. Cover hides
// `own` (the body taking it: a Yoda's ducks behind what a human's eyes look
// over), standing or crouched behind it.
std::optional<Vec3> find_cover_spot(const World& world, const NavGrid* nav, const Battlefield* field,
                                    Vec3 position, Vec3 enemy_eye, double step_up, uint64_t& rng,
                                    bool& out_crouch, const BodySize& own = human_body);
// `aim_height`: how far above the target's feet it aims (a person's chest;
// a creature's, bot_aim_height).
bool aim_at_target(Vec3 eye, Vec3 target_pos, Vec3 target_vel, const WeaponDef& weapon, double gravity,
                   double aim_error_deg, double now, double aim_phase, float& out_yaw, float& out_pitch,
                   double aim_height = 1.2);
// Where a bot aims on someone, above their feet: a person's chest (1.2 m on
// a human; a player's or a bot's by its body, body_size: a Yoda's 0.51 m);
// a creature or a lair's den low, inside the smallest one's body (a hit
// counts from the feet up to its height, 0.4 m at least: at 1.2 m its
// shots went over worrts and kreetles).
double bot_aim_height(const net::EntityState& target);

// A fighter with a melee weapon (docs/JEDI.md, J2): within its reach it
// presses fire as its combo wants (a press each other step: a combo counts
// presses, not a held button), going on into the next hit as often as its
// skill's chain says; against a swing coming (its foe's combo in an
// attacking state; not knowing, now and then) it raises its guard a moment,
// which its own combo shows as its deflect stance. A weapon without a combo
// is held on fire within reach, as the old swing wants.
struct MeleeTactics {
    struct Act {
        bool fire = false;
        bool block = false;
    };
    int last_state = -2;  // its combo's state last step
    bool chaining = true;
    bool foe_was_swinging = false;
    double guard_until = 0;
    double next_guard = 0;
    double next_guess = 0;

    // `distance`: to its foe, flat. `foe_swinging`: whether the foe's combo
    // is in an attacking state (nullopt: not known). `roll_a`/`roll_b`: two
    // random numbers 0..1.
    Act step(const MoveState& me, const WeaponDef& weapon, double distance, std::optional<bool> foe_swinging,
             const BotSkill& skill, double now, double roll_a, double roll_b);
};
// m from a foe a melee weapon closes to (inside its reach), and strikes from.
double melee_stop_distance(const WeaponDef& weapon);
double melee_strike_distance(const WeaponDef& weapon);
// Whether `fighter`'s combo (WeaponDef::combo, by name) is in an attacking
// state; false for no combo, or one not loaded.
bool combo_attacking(const MoveState& fighter, std::string_view combo);

struct CombatBrain {
    MeleeTactics melee;
    std::optional<Vec3> cover;
    bool cover_crouch = false;
    bool cover_reached = false;
    double cover_hold = 0;
    double cover_until = 0;
    double next_cover = 0;
    double strafe = 1;
    double next_strafe = 0;
    double next_roll = 0;
    uint32_t target_id = 0;
    double target_since = 0;
    double aim_phase = 0;
    double slow_since = -1;
    double unstick_until = 0;
    std::vector<Vec3> path;
    size_t corner = 0;
    Vec3 path_goal;
    double replan_at = 0;
    double earliest_plan = 0;
    // Each of its routes' searches looks at no more than this many surfaces
    // (NavGrid::find_path's `most`; 0: all it takes). A hub's creatures and
    // bandits, steered in the server's loop: a route to someone the grid has
    // no quick way to (on a roof, indoors) took a quarter second of it,
    // every few seconds, for each of them.
    size_t route_budget = 0;

    void reset();
    // `target_body`: its target's body (a player's: GameServer::body_of),
    // whose chest it aims at and whose eyes it hides from.
    MoveInput step_combat(const MoveState& me, double health_frac, const Loadout& loadout,
                          const CharacterStats& stats, uint32_t target_id_in, Vec3 target_pos,
                          Vec3 target_vel, const World& world, const NavGrid* nav,
                          const BotSkill& skill, double now, uint64_t& rng,
                          const BodySize& target_body = human_body);
};

// A simple soldier that plays through a GameClient, with the same controls
// and the same view of the world a player has. In a match it spawns at the
// post nearest the fighting, runs to the nearest post its team doesn't hold
// (or guards one), and shoots enemies it can see, leading them (and lobbing
// grenades and mortar shells on a ballistic arc). Hurt or short of ammo, it
// goes to a health or ammo droid nearby first, and stays until it's
// patched up or rearmed. In a fight it takes cover (somewhere near the
// enemy can't see, crouched behind something low) to reload or when hurt,
// falls back toward a post its team holds when badly hurt with no droid
// near, and now and then rolls aside, as often as its skill says. Out of a
// fight it gets into an empty vehicle near it (or a free gun on one of its
// side's), drives it toward its objective, turns it on enemies in range to
// shoot (a gunner aims its seat's guns), and gets out stuck for good or with
// it nearly destroyed. In a hub it
// walks to the nearest war terminal and queues for a battle. Elsewhere it
// hunts the nearest other character. With a NavGrid it walks around
// obstacles on the grid's routes; without one it runs straight. Either way
// it jumps when stuck.
class Bot {
public:
    explicit Bot(uint64_t seed, BotSkill skill = {});

    // Sets the client's controls (and spawn requests) for the next ticks.
    // Call before client.update().
    void update(GameClient& client, const World& world, double now);

    // The command post it's heading for, or -1.
    int objective() const { return objective_; }
    // The vehicle (id) it's going to get into, or 0.
    uint32_t vehicle() const { return vehicle_; }
    // Whether it flies this life (a pilot: Orbital Assault's, a city battle's).
    bool pilot() const { return pilot_; }
    // The health or ammo droid (index into the battlefield's powerups) it's
    // going to, or -1.
    int powerup() const { return powerup_; }
    // The dropped health/ammo pickup id it's heading for, or 0.
    uint32_t pickup() const { return pickup_; }
    void set_skill(BotSkill skill) { skill_ = skill; }
    const BotSkill& skill() const { return skill_; }
    // Where it's taking cover, if it is.
    const std::optional<Vec3>& cover() const { return cover_; }
    // The destructible (index into the battlefield's) it's shooting its way
    // through, or -1.
    int breach() const { return breach_; }
    // Whether it's going to mend something with its fusion cutter, or
    // mending it (choose_mend).
    bool mending() const { return mend_kind_ != MendKind::none; }
    // The side it queues for in a hub (default: picked from the seed).
    void set_queue_team(int team) {
        queue_team_ = team;
        queue_team_set_ = true;
    }
    // The walkable grid of the battlefield it plays on (shared between bots;
    // null: run straight).
    void set_navigation(std::shared_ptr<const NavGrid> navigation) { navigation_ = std::move(navigation); }
    // Its routes worked out apart (RoutePlanner: on threads of their own),
    // not as it thinks: it asks, and walks on along its old route (or
    // stands, with none) until the answer comes. None: worked out as it
    // thinks, on its grid, however long that takes.
    void set_route_planner(std::shared_ptr<RoutePlanner> planner);
    // Orbital Assault: where to fire on each system inside a capital ship
    // from (boarding_spots), shared between bots.
    void set_boarding_spots(std::shared_ptr<const std::vector<std::optional<Vec3>>> spots) {
        boarding_spots_ = std::move(spots);
    }
    // Its route forgotten (a new life; leaving), and the one asked for not wanted.
    void drop_route();
    // The route it's following (corners on the ground), and the next corner.
    const std::vector<Vec3>& path() const { return path_; }
    size_t next_corner() const { return corner_; }
    // Stage 11: in a flag mode, where the flags send it (carrying one: its
    // side's capture region; else the flag to take, or its own lying
    // dropped, or its spot by a teammate's carry, when `escort` says so);
    // nothing for a defender with nothing to do, or other modes.
    std::optional<Vec3> flag_objective(const GameClient& client, bool* escort = nullptr) const;

private:
    double random();  // 0..1
    void go_to_recruiter(GameClient& client, double now);
    // A city battle's fighter (docs/CITY_BATTLES.md, C4): where to go, a
    // post its side doesn't hold (the nearest, now and then another), a
    // spot in it.
    Vec3 city_objective(const GameClient& client, double now);
    void choose_spawn(GameClient& client);
    // Notes how its last life ended (GameClient::last_death), once it's dead.
    void note_death(const GameClient& client);
    // The loadout its next life takes (spawn_loadout_weights, by how its
    // last life ended).
    int choose_loadout(const GameClient& client);
    void choose_objective(const GameClient& client, double now);
    // Whether it needs a droid (hurt, or short of ammo), and if so heads for
    // the nearest that helps; lets go once it's patched up or rearmed.
    void choose_powerup(const GameClient& client, double now);
    // Somewhere near (on ground it can stand on) that the enemy at `enemy`
    // (its eyes) can't see: behind something tall, or low (then crouched).
    std::optional<Vec3> find_cover(const GameClient& client, const World& world, Vec3 enemy, bool& crouch);
    // Its route ending short of `destination` by something standing that can
    // be destroyed (Kashyyyk's barricades), in sight from `eye` and range:
    // that (its index), or -1.
    int find_breach(const GameClient& client, const World& world, Vec3 destination, Vec3 eye) const;
    // With a fusion cutter (a repair gadget), no one to shoot: the nearest
    // damaged thing its side may mend within mend_reach (an allied vehicle
    // standing still, a health or ammo droid, something the enemy wants
    // destroyed, rebuilt if it is), kept until whole or given up on. Where to
    // stand by it and aim at it, and how far it is from `eye`.
    enum class MendKind : uint8_t { none, vehicle, station, object };
    struct MendAim {
        Vec3 stand;       // where to walk to (on its ground)
        Vec3 at;          // where to aim
        double distance;  // from the eye to it, m
    };
    std::optional<MendAim> choose_mend(const GameClient& client, Vec3 eye, double reach, double now);
    // In a vehicle: drives it (or guns) and sets the client's controls.
    void ride(GameClient& client, const World& world, double now);
    // On foot, out of a fight: the vehicle near it to get into (vehicle_).
    void choose_vehicle(const GameClient& client, double now);
    // docs/CITY_BATTLES.md, Part 4: within `reach` m (less in a fight)
    void choose_city_vehicle(const GameClient& client, double now, double reach = 40);
    // In space, nothing to board: the nearest free summon pad of its side to
    // walk to, and there its flat ship summoned (docs/SHIPS.md); where to go.
    // (In a city battle, docs/CITY_BATTLES.md, Part 5: a starport's pad
    // near the battle, and its side's stock ship of the world's classes.)
    std::optional<Vec3> seek_pad(GameClient& client, double now);
    // A city battle's pilot, picked each life (Part 5): the air share's, with
    // a pad near the battle to fly from. Dead, it asks to come back at the
    // post nearest that pad.
    void choose_city_pilot(GameClient& client, bool dead);
    // Orbital Assault, flying a flyer: out of its own hangar, into the
    // enemy's to board it, or at its systems; sets the client's controls.
    // False: none of those, it fights the battle below (ride's ground flyer).
    bool orbital_flight(GameClient& client, const World& world, double now);
    // Out of its own capital ship's hangar (Space Assault, Orbital Assault,
    // a city battle's: bug report 219): a way out its hull clears
    // (hangar_launch, from where it lifts to), turned to it on the pad
    // before lifting off, then flown along that line, held to it, not
    // speeding up until its nose is on it, out past the ship's box. False
    // once it's out (or not in its hangar). `field`: the battlefield whose
    // landing regions the hangar's are (a city battle's: its fleet's). A
    // city battle's (bug report 264): back in its hangar, airborne under its
    // roof, it goes out again from there; getting nowhere along its line
    // for a while, it's hung (hung_), and false.
    bool leave_hangar(GameClient& client, const World& world, const Battlefield& field, const CapitalShip& own,
                      Vec3 out, double now);
    // Space Assault, flying a flyer: a boarder into the enemy's hangar and
    // out on its deck; a striker (and any bomber) at its systems outside its
    // shields no longer cover, its frigates from the start; sets the
    // client's controls. False: neither, it dogfights as the rest.
    bool space_mission_flight(GameClient& client, const World& world, double now);
    // A city battle's boarder (docs/CITY_BATTLES.md, C9), flying: into another
    // side's capital ship's hangar, down on its deck and out; sets the
    // client's controls. False: no ship to board (not out of its own hangar
    // yet, or taking off), it flies as any pilot.
    bool city_board_flight(GameClient& client, const World& world, double now);
    // ... on foot aboard another side's ship: where to fire on the system it's
    // after from (board_system_; its shield generator first), or none (nothing
    // left there, or it's been aboard too long: back to the battle).
    std::optional<Vec3> city_boarding(GameClient& client, const World& world, double now);
    // Orbital Assault, on foot aboard the enemy's capital ship: the system
    // there to destroy (its destructible), or -1.
    int boarding_target(const GameClient& client) const;
    // Where to head now on the way to `destination`: the next corner of its
    // route (planned again when the destination moves, when it's stuck, and
    // now and then), or the destination itself without a grid. Sets pace_.
    Vec3 steer(Vec3 position, Vec3 destination, double now);
    // Its routes' searches look at no more than this many surfaces (0: the
    // grid's own cap): a city battle's (city_route_budget).
    size_t route_budget_ = 0;
    // Takes a route to `destination` planned from `from` as the one it follows.
    void follow(std::vector<Vec3> path, Vec3 from, Vec3 destination, double now);
    // Standing at the end of its route to `goal` (planned for it, and worked
    // out), which ends short of it: where that is (the nearest place to it
    // a walk reaches). Else none.
    std::optional<Vec3> stood_short(Vec3 position, Vec3 goal) const;
    // In a city battle with no grid given it (a player's client's bot: the
    // site's captures), one of its own over the battle's ground
    // (city_battle_ground), its routes worked out as it thinks.
    void own_city_grid(const GameClient& client, const World& world);

    uint64_t rng_;
    BotSkill skill_;
    bool requested_ = false;  // asked to spawn since it last died
    BotDeath last_death_ = BotDeath::none;  // how its last life ended (choose_loadout)
    uint32_t deaths_noted_ = 0;  // GameClient::LastDeath::count, as far as noted
    int spawn_post_ = -1;     // the post it asked to spawn at
    int guard_post_ = -1;     // this life, the post it guards (Battlefield::defend), or -1
    int objective_ = -1;
    int powerup_ = -1;
    uint32_t pickup_ = 0;     // dropped pickup id it's heading for
    Vec3 powerup_spot_;       // beside the droid, or on the pickup, where it goes
    double powerup_until_ = 0;  // gives up then
    double next_powerup_ = 0;   // looks for one again then
    std::optional<Vec3> cover_;  // where it's taking cover
    bool cover_crouch_ = false;  // ...crouched, behind something low
    bool cover_reached_ = false;
    double cover_hold_ = 0;      // seconds it stays once there
    double cover_until_ = 0;     // leaves (or gives up getting there) then
    double next_cover_ = 0;      // thinks about cover again then
    double retreat_until_ = 0;   // falling back to a held post until then
    double next_roll_ = 0;       // may roll aside then
    MeleeTactics melee_;         // its swings and guard with a melee weapon
    int breach_ = -1;            // the destructible in its way it's shooting, or -1
    double next_breach_ = 0;     // looks for one again then
    MendKind mend_kind_ = MendKind::none;  // what it's mending (choose_mend)
    uint32_t mend_id_ = 0;       // ...the vehicle's id, else the droid's or the object's index
    double mend_since_ = 0;      // chosen then
    double mend_until_ = 0;      // gives up then (later while it's in reach)
    double next_mend_ = 0;       // looks for something again then
    Vec3 offset_;           // where in the post it stands
    Vec3 home_;              // the post's console (or middle), from its middle: where a spot out of reach gives way to
    double next_objective_ = 0;
    uint32_t target_ = 0;
    double target_since_ = 0;
    double strafe_ = 1;
    double next_strafe_ = 0;
    double aim_phase_ = 0;
    double flag_role_ = 0;      // Stage 11: under 0.7 it goes for flags; else it holds the posts
    bool chasing_flag_ = false;  // this tick its destination is a flag's
    bool carrying_flag_ = false; // ... and it has one, so where it scores
    bool escorting_ = false;     // ... or it's its spot by a teammate carrying one
    double slow_since_ = -1;  // moving too slowly since
    double unstick_until_ = 0;
    double next_grenade_ = 0;
    double throw_until_ = 0;
    double jet_until_ = 0;      // its jetpack's button held till then (a press: a moment)
    double next_jet_ = 0;       // may light it again then
    double grenade_pitch_ = 0;
    int queue_team_ = 0;
    bool queue_team_set_ = false;  // set_queue_team, or picked from the hub's sides
    int city_post_ = -1;           // a city battle's post it's after (city_objective)
    bool city_pilot_chosen_ = false;  // this life's choose_city_pilot made
    double next_city_post_ = 0;
    Vec3 city_offset_;             // where in it
    int city_post_out_ = -1;       // a post no walk reaches (stood short of its ring), or -1
    double city_post_out_until_ = 0;  // ... not gone for again until then
    // City battles' pads found out of reach (no route ends where it summons:
    // one of Theed's planned in a walled yard), or not got to in time: not
    // gone for again until then. (Before, the nearest pad was picked again
    // each time it gave up on it, and two pilots stood in a corner of the
    // yard's wall for the rest of the battle.)
    std::vector<std::pair<Vec3, double>> pads_out_of_reach_;
    std::shared_ptr<const NavGrid> own_grid_;  // own_city_grid's
    const World* own_world_ = nullptr;         // ... over this world
    Vec3 own_center_;                          // ... and battle
    size_t own_ships_ = 0;                     // ... and its capital ships
    std::shared_ptr<const NavGrid> navigation_;
    std::vector<Vec3> path_;
    size_t corner_ = 0;
    Vec3 path_goal_;
    Vec3 path_from_;           // where the route was planned from: its first leg's start
    bool rejoin_ = false;      // off its leg, its own way to the corner not clear: back onto the leg
    double replan_at_ = 0;     // plans again then (sooner if the destination moves)
    double earliest_plan_ = 0;  // but not before then
    std::shared_ptr<RoutePlanner> planner_;  // works its routes out apart, if set
    std::shared_ptr<const std::vector<std::optional<Vec3>>> boarding_spots_;
    uint64_t route_asked_ = 0;  // the route it's waiting for (RoutePlanner's ticket), or 0
    Vec3 route_from_;           // ... asked for from here
    Vec3 route_goal_;           // ... to here
    double next_look_ = 0;     // checks then whether the corner after next is in a straight line
    double pace_ = 1;          // of full speed: slower coming to a drop (drop_pace)
    uint32_t vehicle_ = 0;        // the vehicle it's going to get into, or 0
    double next_vehicle_ = 0;     // looks for one then
    double vehicle_until_ = 0;    // gives up getting to it then
    int pad_ = -1;                // in space: the summon pad it's going to (docs/SHIPS.md), or -1
    double pad_until_ = 0;        // gives up getting to it then
    double next_summon_ = 0;      // may ask for its ship again then
    int ship_role_ = -1;          // the role of flat ship it flies this life (ship_roles), -1: not picked
    double use_until_ = 0;        // holding use until then (a press: held a moment, then let go)
    double next_use_ = 0;         // may press it again then
    double stuck_since_ = -1;     // driving: getting nowhere since
    double reverse_until_ = 0;    // driving: backing off what it ran into until then
    int stuck_count_ = 0;         // driving: times stuck since it last got going
    double undriven_since_ = -1;  // gunning a vehicle no one drives since
    double grounded_since_ = -1;  // flying over a battle: sat on the ground since (it takes off)
    double hover_since_ = -1;     // flying over a battle: inside a capital ship, near hover_from_ since
    Vec3 hover_from_;             // ... (stuck there long: out, on foot)
    bool hung_ = false;           // ... and so: down to the deck, landed and out (bug report 264)
    double break_off_until_ = 0;  // flying over a battle: away from its last strafing run until then
    double avoid_until_ = 0;      // flying over a battle: round what's in its way until then, on
    float avoid_yaw_ = 0, avoid_pitch_ = 0;  // this heading
    // Orbital Assault (docs/ORBITAL_ASSAULT.md, Part 6), picked each life: a
    // pilot (about a quarter of a side's bots), and what it flies for.
    bool pilot_ = false;
    int mission_ = 0;  // 0: the battle below; 1: boarding the enemy's capital ship; 2: its systems, from outside
    int board_system_ = -1;  // aboard the enemy's: the system it's after (its destructible), or -1
    Vec3 board_spot_;        // ... and where it fires from (its center, if it found nowhere)
    bool leap_off_ = false;  // ... done there: off the ship's edge (city_boarding's spot past its hangar's mouth)
    Vec3 launch_dir_;        // out of its own hangar: a way clear of the hull (zero: not chosen)
    Vec3 bay_mouth_;         // Space Assault: the way out of the enemy's hangar (zero: not worked out)
    Vec3 launch_from_;       // ... from where it lifted to (the line it flies out along)
    double launch_end_ = 0;  // ... how far along it that's out past its ship's box
    double launch_since_ = 0;  // ... when it was chosen
    bool launch_done_ = false;  // ... out of the hangar this flight
    double hangar_since_ = -1;  // on foot in its own capital ship's hangar since (no ship yet), or -1
    double boarded_since_ = -1;     // on foot aboard the enemy's capital ship since, or -1
    double board_idle_since_ = -1;  // ... with nothing left there to fire on since, or -1
};

// Bots connected to a server like players, each with its own UDP socket,
// e.g. to fill the teams of a match. They're named "Bot 1", "Bot 2", ...
class BotPlayers {
public:
    using LinkFactory = std::function<std::unique_ptr<net::Link>()>;

    // `base` is each bot's client config: the server, and the soldier or
    // battlefield the server uses. Each bot gets a link from `open_link`
    // (default: a UDP socket on a free port). Throws if one can't be opened.
    BotPlayers(int count, const World& world, const ClientConfig& base, LinkFactory open_link = {},
               BotSkill skill = {});
    // `prepared`: their ways, worked out already for this world and
    // battlefield (prepare_bot_navigation); none, they're worked out here.
    BotPlayers(std::span<const ClientConfig> custom_bots, const World& world, const ClientConfig& base,
               LinkFactory open_link = {}, BotSkill skill = {}, const BotNavigation* prepared = nullptr);
    ~BotPlayers();
    BotPlayers(const BotPlayers&) = delete;
    BotPlayers& operator=(const BotPlayers&) = delete;
    // Every bot's skill, from now on.
    void set_skill(BotSkill skill);
    // On a simulated clock (swbfo_balance's: the server and the bots both
    // told the time, which waits for them): a slow pass isn't caught up on
    // with the time it took, which would put the bots' clocks seconds ahead
    // of the server's, silent until it caught up (Kamino's first routes: 15 s
    // and the server dropped them all).
    void set_simulated_clock(bool simulated) { simulated_clock_ = simulated; }
    // The seats of the server they play on (its GameServer::bot_seats; both
    // in this process): once welcomed, each bot sits down (BotSeat), reads
    // the server's snapshots there as the server built them, and leaves its
    // controls there for the server's next tick, thinking once for each
    // tick it's shown. Its link still carries the rest (joining, spawning,
    // its inventory, leaving).
    void set_seats(std::shared_ptr<BotSeats> seats) { seats_ = std::move(seats); }
    const std::shared_ptr<BotSeats>& seats() const { return seats_; }
    // Their routes worked out apart, on `threads` threads (RoutePlanner):
    // a long one holds no one up. And the ground they think with (which
    // lines are clear, where there's cover): its tiles come from there too
    // (NavGrid::build_apart), none worked out as a bot thinks. For bots on
    // a thread of their own, on a real clock (worked out as they think, a
    // battle plays the same again from its seed: the balance simulator's,
    // the tests').
    void plan_routes_apart(int threads = 1);
    // Thinking on `threads` threads (a battle of sixty-odd bots is more
    // than one keeps up with): the bots are dealt out among them, sharing
    // the grid that builds apart (without plan_routes_apart: each thread's
    // with a grid of their own). Their links must stand alone
    // (HubNetwork::independent_links). Call before the first update.
    void think_on(int threads);
    // Outside a match (a city battle's bots, docs/CITY_BATTLES.md): the
    // ground they walk and route over, `field`'s (the battle's area), as a
    // match's bots do theirs, routed with `settings` (a city battle's:
    // city_navigation_settings). Call before plan_routes_apart and think_on.
    // With `store`, their grids share it (NavGrid::share): the ground worked
    // out before they came (NavWarmup, in the battle's warning), or by bots
    // before them.
    void navigate_on(const Battlefield& field, const NavGrid::Settings& settings = {},
                     std::shared_ptr<NavGrid::Store> store = nullptr);
    void update(double now);
    void disconnect();
    // A player taking a bot's place (a battle of their queue already going):
    // one bot of `team` leaves, a dead one if there is (not in the middle of
    // a fight). False if none of them is on it.
    bool retire(int team);
    size_t size() const { return players_.size(); }
    // The `i`th bot's client (the balance simulator asks for its companion through it).
    GameClient& client_at(size_t i) { return players_[i]->client; }
    // Seconds spent in update() since the last call: thinking (routes
    // included) and the bots' clients (prediction, packets).
    struct Perf {
        double thinking = 0;   // summed over its threads
        double clients = 0;
        double worst = 0;  // the longest update()
        double worst_bot = 0;  // the longest one bot's thinking in it
        uint64_t thinks = 0;   // times a bot thought
        // Routes worked out apart (plan_routes_apart): how many, the seconds
        // they took, the longest, and the longest a bot waited for its own.
        uint64_t routes = 0;
        double route_seconds = 0;
        double worst_route = 0;
        double worst_route_wait = 0;
        // ... and the tiles of the ground handed to their grid.
        uint64_t tiles = 0;
        double tile_seconds = 0;
        // ... and the drops looked into for them (RoutePlanner::leads_back).
        uint64_t drops = 0;
        double drop_seconds = 0;
    };
    Perf take_perf();

private:
    Perf perf_;
    struct Player {
        std::unique_ptr<net::Link> link;
        GameClient client;
        Bot bot;
        size_t group = 0;           // the thinking thread it's dealt to (think_on)
        bool seated = false;        // in its seat at the server (set_seats)
        uint32_t thought_tick = 0;  // seated: the server tick it last thought about
        Player(std::unique_ptr<net::Link> l, const World& world, ClientConfig config, uint64_t seed)
            : link(std::move(l)), client(*link, world, std::move(config)), bot(seed) {}
    };
    // One bot's part of update(): its thinking and its client. Adds what it
    // cost to `perf`.
    void update_player(Player& player, double now, Perf& perf);
    // Every bot of thinking thread `group`, in turn.
    void update_group(size_t group, double now, Perf& perf);
    // The thinking threads (think_on): each waits to be told to run its
    // group through update_group, and says when it has.
    struct Thinkers;
    std::shared_ptr<Thinkers> thinkers_;
    const World& world_;
    std::optional<Battlefield> field_;           // the battlefield's (for grids of the thinking threads')
    NavGrid::Settings nav_settings_;             // ... and how they route (navigate_on's)
    std::shared_ptr<NavGrid::Store> nav_store_;  // ... and the ground their grids share, if any
    std::shared_ptr<BotSeats> seats_;
    std::shared_ptr<RoutePlanner> planner_;
    std::vector<std::shared_ptr<const NavGrid>> grids_;  // each thinking thread's (the first: navigation_)
    std::shared_ptr<const NavGrid> navigation_;  // the battlefield's, shared by the bots
    std::vector<Destructible> destructibles_;    // the battlefield's
    std::vector<uint8_t> destroyed_;             // as last seen, to forget routes past them when it changes
    std::vector<std::unique_ptr<Player>> players_;
    bool simulated_clock_ = false;
};

} // namespace swbfo::core
