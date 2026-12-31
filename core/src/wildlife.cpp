#include "swbfo/core/wildlife.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>
#include <limits>
#include <numbers>
#include <sstream>
#include <stdexcept>
#include <tuple>

#include "swbfo/core/ini.h"
#include "swbfo/core/nav.h"
#include "swbfo/core/server.h"
#include "swbfo/core/specialist.h"
#include "swbfo/core/world.h"

namespace swbfo::core {

namespace {

// A boss's body (boss_growth, bug report 172): where it's hit, and so what it
// bumps into (its move radius is its hit radius), times `grow`.
void grow_spec(GameServer::NpcCombatSpec& spec, double grow) {
    spec.hit_radius *= grow;
    spec.hit_height *= grow;
    spec.hit_length *= grow;
    spec.hit_lift *= grow;
}

bool same_ci(std::string_view a, std::string_view b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(),
                      [](char x, char y) { return std::tolower(uint8_t(x)) == std::tolower(uint8_t(y)); });
}

double horiz_dist(Vec3 a, Vec3 b) {
    return std::hypot(a.x - b.x, a.z - b.z);
}

// The seconds of a blinding (GameServer::impairment) that still hold an NPC
// (bug report 260): a boss shakes one off in half the time.
double blind_holds(const GameServer::Impairment& held, bool boss) {
    return boss ? held.blind - 0.5 * held.blind_for : held.blind;
}

// "a, b,c" -> {"a", "b", "c"} (blanks left out).
std::vector<std::string> split_list(std::string_view text) {
    std::vector<std::string> out;
    while (!text.empty()) {
        const size_t comma = text.find(',');
        std::string_view item = text.substr(0, comma);
        while (!item.empty() && std::isspace(static_cast<unsigned char>(item.front()))) item.remove_prefix(1);
        while (!item.empty() && std::isspace(static_cast<unsigned char>(item.back()))) item.remove_suffix(1);
        if (!item.empty()) out.emplace_back(item);
        if (comma == text.npos) break;
        text.remove_prefix(comma + 1);
    }
    return out;
}

Vec3 parse_xz(std::string_view text, const std::string& what) {
    std::istringstream in{std::string(text)};
    double x = 0, z = 0;
    if (!(in >> x >> z)) {
        throw std::runtime_error(what + " needs x z");
    }
    return {-x, 0, z};  // Galaxies to game coordinates
}

// A spot: Galaxies x z, then a height (the floor's) if given, then a yaw
// (Galaxies degrees) if given.
struct ParsedSpot {
    Vec3 at;
    bool has_height = false;
    double yaw = 0;
};
ParsedSpot parse_spot(std::istringstream& in, const std::string& what) {
    double x = 0, z = 0;
    if (!(in >> x >> z)) throw std::runtime_error(what + " needs x z");
    ParsedSpot spot{{-x, 0, z}};
    double h = 0, yaw = 0;
    if (in >> h) {
        spot.at.y = h;
        spot.has_height = true;
        if (in >> yaw) spot.yaw = std::numbers::pi - yaw * std::numbers::pi / 180;  // (a hub person's)
    }
    return spot;
}

// A wave's or a ward's when: start, cleared, <n>s, <n>%.
std::pair<EncounterWave::When, double> parse_when(const std::string& when, const std::string& what) {
    if (same_ci(when, "start")) return {EncounterWave::When::start, 0};
    if (same_ci(when, "cleared")) return {EncounterWave::When::cleared, 0};
    if (when.size() > 1 && (when.back() == 's' || when.back() == '%')) {
        try {
            return {when.back() == 's' ? EncounterWave::When::seconds : EncounterWave::When::health,
                    std::stod(when.substr(0, when.size() - 1))};
        } catch (const std::exception&) {
        }
    }
    throw std::runtime_error(what + "'s when \"" + when + "\" isn't start, cleared, <n>s or <n>%");
}

// docs/DUNGEONS.md, E2: an [encounter].
//   Room = x z radius [height]
//   Boss = <type> x z [height [yaw]]                   (each one)
//   Wave = <when> <type> <count> x z [height] [hunt]    (each one; when: start,
//          cleared, <n>s seconds after the start, <n>% a boss's health; hunt:
//          after the newest ward)
//   Ward = <when> <ward type> <count> x z [height] [to x z, x z, ...]
//   FailDeaths, MustLive (ward types), FailText
//   Shielded, Requires, Sets, Event, StartText, WinText, ResetSeconds
EncounterConfig parse_encounter(const Ini::Section& s, const std::string& where) {
    EncounterConfig e;
    e.name = s.get("Name").value_or("Encounter");
    const std::string what = where + ": [encounter] " + e.name;
    {
        std::istringstream in{std::string(s.get("Room").value_or(""))};
        double x = 0, z = 0, r = 0, h = 0;
        if (!(in >> x >> z >> r)) throw std::runtime_error(what + ": Room needs x z radius");
        e.center = {-x, 0, z};
        e.radius = std::max(2.0, r);
        if (in >> h) {
            e.center.y = h;
            e.has_height = true;
        }
    }
    for (const auto& [k, v] : s.values) {
        if (same_ci(k, "Boss")) {
            std::istringstream in{v};
            EncounterBoss b;
            if (!(in >> b.type)) throw std::runtime_error(what + ": Boss needs a type");
            const ParsedSpot spot = parse_spot(in, what + ": Boss " + b.type);
            b.at = spot.at;
            b.has_height = spot.has_height;
            b.yaw = spot.yaw;
            e.bosses.push_back(std::move(b));
        } else if (same_ci(k, "Wave")) {
            std::string line = v;
            EncounterWave w;
            // (A last word "hunt": after the newest ward.)
            if (const size_t last = line.find_last_not_of(" \t"); last != std::string::npos) {
                const size_t start = line.find_last_of(" \t", last);
                const std::string word = line.substr(start == std::string::npos ? 0 : start + 1, last - (start == std::string::npos ? 0 : start + 1) + 1);
                if (same_ci(word, "hunt")) {
                    w.hunt = true;
                    line = line.substr(0, start == std::string::npos ? 0 : start);
                }
            }
            std::istringstream in{line};
            std::string when;
            if (!(in >> when >> w.type >> w.count)) throw std::runtime_error(what + ": Wave needs when, a type and a count");
            std::tie(w.when, w.value) = parse_when(when, what + ": Wave");
            w.count = std::clamp(w.count, 1, 30);
            const ParsedSpot spot = parse_spot(in, what + ": Wave " + w.type);
            w.at = spot.at;
            w.has_height = spot.has_height;
            e.waves.push_back(std::move(w));
        } else if (same_ci(k, "Ward")) {
            // <when> <type> <count> x z [height] [to x z, x z, ...]
            std::string head = v, path;
            for (size_t at = 0; (at = head.find("to", at)) != std::string::npos; ++at) {
                const bool word = (at == 0 || head[at - 1] == ' ' || head[at - 1] == '\t') &&
                                  (at + 2 == head.size() || head[at + 2] == ' ' || head[at + 2] == '\t');
                if (!word) continue;
                path = head.substr(at + 2);
                head = head.substr(0, at);
                break;
            }
            std::istringstream in{head};
            EncounterWard w;
            std::string when;
            if (!(in >> when >> w.type >> w.count)) throw std::runtime_error(what + ": Ward needs when, a type and a count");
            std::tie(w.when, w.value) = parse_when(when, what + ": Ward");
            w.count = std::clamp(w.count, 1, 30);
            const ParsedSpot spot = parse_spot(in, what + ": Ward " + w.type);
            w.at = spot.at;
            w.has_height = spot.has_height;
            std::string point;
            std::istringstream points{path};
            while (std::getline(points, point, ',')) {
                if (point.find_first_not_of(" \t") == std::string::npos) continue;
                w.path.push_back(parse_xz(point, what + ": Ward " + w.type + "'s to"));
            }
            e.wards.push_back(std::move(w));
        }
    }
    if (e.bosses.empty() && e.waves.empty() && e.wards.empty()) {
        throw std::runtime_error(what + " needs a Boss, a Wave or a Ward");
    }
    e.fail_deaths = std::max(0, int(s.number("FailDeaths", 0)));
    e.must_live = split_list(s.get("MustLive").value_or(""));
    e.fail_text = s.get("FailText").value_or("");
    if (const auto sh = s.get("Shielded")) e.shielded = same_ci(*sh, "yes") || same_ci(*sh, "true") || *sh == "1";
    e.requires_flag = s.get("Requires").value_or("");
    e.sets = s.get("Sets").value_or("");
    e.event = s.get("Event").value_or("");
    e.start_text = s.get("StartText").value_or("");
    e.win_text = s.get("WinText").value_or("");
    e.reset_seconds = std::max(1.0, s.number("ResetSeconds", e.reset_seconds));
    return e;
}

// Resists = laser 0.25, electro 2: what a type takes of each damage type.
std::array<double, damage_type_count> parse_resists(std::string_view text, const std::string& where) {
    std::array<double, damage_type_count> taken{1, 1, 1, 1, 1, 1};
    std::string entry;
    std::istringstream all{std::string(text)};
    while (std::getline(all, entry, ',')) {
        std::istringstream in{entry};
        std::string name;
        double share = 1;
        if (!(in >> name)) continue;
        if (!(in >> share)) throw std::runtime_error(where + ": Resists " + entry + " needs a type and a share");
        const auto type = damage_type_from_name(name);
        if (!type) throw std::runtime_error(where + ": Resists: no damage type " + name);
        taken[size_t(*type)] = std::clamp(share, 0.0, 4.0);
    }
    return taken;
}

CreatureBehavior parse_behavior(std::string_view text) {
    if (same_ci(text, "herd")) return CreatureBehavior::herd;
    if (same_ci(text, "territorial")) return CreatureBehavior::territorial;
    if (same_ci(text, "aggressive")) return CreatureBehavior::aggressive;
    return CreatureBehavior::passive;
}

WeaponDef fallback_bandit_weapon() {
    WeaponDef w;
    w.name = "blaster_carbine";
    w.damage_type = DamageType::laser;
    w.projectile = Projectile::bolt;
    w.damage = 28.0;
    w.shot_delay = 0.28;
    w.rounds_per_clip = 24;
    w.reload_time = 1.8;
    w.bolt_speed = 95.0;
    w.bolt_life = 2.0;
    w.yaw_spread = 0.025;
    w.pitch_spread = 0.025;
    return w;
}

constexpr double corpse_visible_seconds = 45.0;
// A grazing point's room (random_point_around): this far from any wall, up
// to this height, seen straight from its herd's middle this high up (over
// the ground's small bumps, under any wall).
constexpr double wander_clearance = 1.0;
constexpr double wander_clearance_height = 1.5;
constexpr double wander_sight_height = 1.0;
// How far off an indoor camp's floor (CampSpawn::height) a spot may be, for a
// step or a ramp: not a storey (random_point_around).
constexpr double indoor_floor_slack = 1.5;
// The least Radius a camp or lair with a Height (a building's or a cave's
// rooms) keeps; out of doors it's 5 m (a lair's 4). Indoors, as its file
// says: a room's camp held at 5 m put its members up to 3.25 m out, past its
// room's walls (admin report 369: a Tosche Station raider put in the wall,
// out of anyone's reach; see swbfo_hub_audit --indoor-camps).
constexpr double indoor_min_radius = 0.5;
// Moving and not this far on in this long: stuck (a wall in the way).
constexpr double stuck_distance = 0.5;
constexpr double stuck_seconds = 2.0;
// Surfaces a fighting mob's route may look at (CombatBrain::route_budget):
// whoever it's after is within its leash, a few thousand away at most.
constexpr size_t mob_route_budget = 20000;
// Meters off past which a bandit gives up whoever it's after (hitting
// back, mob_lose_target_hit: whoever shot it from as far as a gun carries,
// out to the edge of its open_world_chase_leash, bug report 299). A player
// flying a ship 100 m over the open desert stayed in sight of a camp's
// bandits held at their leash; each of them looked for a route to the ship
// every half second, and on open ground a search runs straight at its goal,
// so each built the grid's tiles along a new line kilometers long. With a
// few of them on Tatooine's live server, its loop took 1-1.7 s a pass and
// the ship rubberbanded until it landed.
constexpr double mob_lose_target = 150.0;
constexpr double mob_lose_target_hit = 450.0;

} // namespace

WorldSpawns load_world_spawns(const std::filesystem::path& path) {
    const Ini ini = Ini::load(path);
    const std::string where = path.string();
    WorldSpawns out;
    // (Each lair's and camp's section, for the placement editor.)
    const auto source = [&](HubPlaceKind kind, size_t index, const Ini::Section& s) {
        out.sources.push_back({kind, uint32_t(index), path, size_t(&s - ini.sections().data())});
    };
    for (const Ini::Section& s : ini.sections()) {
        if (s.name == "creature_type") {
            CreatureArchetype a;
            a.id = s.get("Id").value_or("");
            a.name = s.get("Name").value_or(a.id);
            a.template_path = s.get("Template").value_or("");
            if (a.id.empty() || a.template_path.empty()) {
                throw std::runtime_error(where + ": [creature_type] needs Id and Template");
            }
            a.lair_template = s.get("Lair").value_or(default_lair_template);
            a.tier = std::max(1, int(s.number("Tier", 1)));
            a.level = std::clamp(int(s.number("Level", tier_level(a.tier))), 1, 100);
            a.behavior = parse_behavior(s.get("Behavior").value_or("passive"));
            a.pack = !same_ci(s.get("Pack").value_or("yes"), "no");
            a.health = std::max(10.0, s.number("Health", 120));
            a.walk_speed = std::max(0.5, s.number("WalkSpeed", 2.6));
            a.run_speed = std::max(a.walk_speed, s.number("RunSpeed", 6.0));
            a.radius = std::max(0.2, s.number("Radius", 0.6));
            a.height = std::max(0.4, s.number("Height", 1.2));
            a.length = std::max(0.0, s.number("Length", 0));
            a.hover = std::max(0.0, s.number("Hover", creature_hover(a.template_path)));
            a.damage = std::max(0.0, s.number("Damage", 14));
            a.attack_range = std::max(1.2, s.number("AttackRange", 2.4));
            a.attack_cooldown = std::max(0.4, s.number("AttackCooldown", 1.4));
            a.aggro_radius = std::max(0.0, s.number("AggroRadius", 18));
            a.leash_radius = std::max(20.0, s.number("LeashRadius", 70));
            a.respawn_time = std::max(2.0, s.number("RespawnTime", 25));
            a.xp_reward = std::max<int64_t>(0, int64_t(s.number("Xp", 50)));
            a.loot_table = s.get("LootTable").value_or("");
            {
                const std::string yes = s.get("Boss").value_or("no");
                a.boss = yes == "yes" || yes == "true" || yes == "1";
            }
            a.lair_health = std::max(0.0, s.number("LairHealth", 0));
            a.specials = split_list(s.get("Specials").value_or(""));
            a.taken = parse_resists(s.get("Resists").value_or(""), where);
            a.spit = s.get("Spit").value_or("");
            for (const char* part : {"Meat", "Hide", "Bone"}) {
                const std::string type = s.get(part).value_or("");
                const int amount = int(s.number(std::string(part) + "Amount", type.empty() ? 0 : 1));
                if (!type.empty() && amount > 0) a.body.push_back({type, amount});
            }
            out.creatures.push_back(std::move(a));
        } else if (s.name == "lair") {
            LairSpawn l;
            l.type_id = s.get("Type").value_or("");
            if (l.type_id.empty()) {
                throw std::runtime_error(where + ": [lair] needs Type");
            }
            l.position = parse_xz(s.get("Position").value_or(""), where + ": [lair] Position");
            if (s.get("Height")) {
                l.height = s.number("Height", 0);
            }
            l.radius = std::max(l.height ? indoor_min_radius : 4.0, s.number("Radius", 25));
            l.count = std::clamp(int(s.number("Count", 4)), 1, 16);
            l.den = !same_ci(s.get("Den").value_or("yes"), "no");
            source(HubPlaceKind::lair, out.lairs.size(), s);
            out.lairs.push_back(std::move(l));
        } else if (s.name == "bandit_type") {
            BanditArchetype b;
            b.id = s.get("Id").value_or("");
            b.name = s.get("Name").value_or(b.id);
            b.template_path = s.get("Template").value_or("");
            if (b.id.empty() || b.template_path.empty()) {
                throw std::runtime_error(where + ": [bandit_type] needs Id and Template");
            }
            b.gang = s.get("Gang").value_or("Bandits");
            b.faction = s.get("Faction").value_or("");
            b.tier = std::max(1, int(s.number("Tier", 1)));
            b.level = std::clamp(int(s.number("Level", tier_level(b.tier))), 1, 100);
            b.health = std::max(20.0, s.number("Health", 220));
            b.skill = BotSkill::preset(s.get("Difficulty").value_or("normal"));
            b.skill.fire_range = std::max(15.0, s.number("FireRange", b.skill.fire_range));
            b.weapon_id = s.get("Weapon").value_or("wp_rifle_e11");
            b.aggro_radius = std::max(5.0, s.number("AggroRadius", 35));
            b.leash_radius = std::max(25.0, s.number("LeashRadius", 85));
            b.respawn_time = std::max(2.0, s.number("RespawnTime", 30));
            b.xp_reward = std::max<int64_t>(0, int64_t(s.number("Xp", 90)));
            b.loot_table = s.get("LootTable").value_or("");
            {
                const std::string yes = s.get("Surrenders").value_or("no");
                b.surrenders = yes == "yes" || yes == "true" || yes == "1";
            }
            {
                const std::string yes = s.get("Boss").value_or("no");
                b.boss = yes == "yes" || yes == "true" || yes == "1";
            }
            b.specials = split_list(s.get("Specials").value_or(""));
            b.taken = parse_resists(s.get("Resists").value_or(""), where);
            out.bandits.push_back(std::move(b));
        } else if (s.name == "camp") {
            CampSpawn c;
            c.name = s.get("Name").value_or("Bandit Camp");
            c.position = parse_xz(s.get("Position").value_or(""), where + ": [camp] Position");
            if (s.get("Height")) {
                c.height = s.number("Height", 0);
            }
            c.radius = std::max(c.height ? indoor_min_radius : 5.0, s.number("Radius", 22));
            if (const auto missions = s.get("Missions")) {
                c.missions = !(same_ci(*missions, "no") || same_ci(*missions, "false") || *missions == "0");
            }
            for (const auto& [k, v] : s.values) {
                if (same_ci(k, "Member")) {
                    c.members.push_back(v);
                }
            }
            if (c.members.empty()) {
                throw std::runtime_error(where + ": [camp] needs at least one Member");
            }
            source(HubPlaceKind::camp, out.camps.size(), s);
            out.camps.push_back(std::move(c));
        } else if (s.name == "encounter") {
            out.encounters.push_back(parse_encounter(s, where));
        } else if (s.name == "ward_type") {
            WardType w;
            w.id = s.get("Id").value_or("");
            w.name = s.get("Name").value_or(w.id);
            w.template_path = s.get("Template").value_or("");
            if (w.id.empty() || w.template_path.empty()) throw std::runtime_error(where + ": [ward_type] needs Id and Template");
            w.health = std::max(10.0, s.number("Health", w.health));
            w.damage = std::max(0.0, s.number("Damage", 0));
            w.range = std::max(2.0, s.number("Range", w.range));
            w.cooldown = std::max(0.3, s.number("AttackCooldown", w.cooldown));
            w.weapon = s.get("Weapon").value_or("");
            if (const auto t = s.get("DamageType")) {
                const auto parsed = damage_type_from_name(*t);
                if (!parsed) throw std::runtime_error(where + ": [ward_type] " + w.id + ": DamageType " + *t + "?");
                w.damage_type = *parsed;
            }
            out.wards.push_back(std::move(w));
        }
    }
    return out;
}

void scale_troops_to_planet(std::vector<BanditArchetype>& troops,
                            const std::vector<BanditArchetype>& planet_bandits) {
    int floor = 0;
    for (const BanditArchetype& b : planet_bandits) {
        if (!b.boss && b.faction.empty()) floor = floor == 0 ? b.level : std::min(floor, b.level);
    }
    if (floor == 0) return;
    for (BanditArchetype& t : troops) {
        const int level = std::clamp(std::max(t.level, floor + t.tier - 1), 1, 100);
        const double grow = std::max(1.0, (15.0 + level) / (15.0 + std::max(t.level, 4)));
        t.level = level;
        t.health = std::round(t.health * grow / 10.0) * 10.0;
        t.xp_reward = int64_t(std::llround(double(t.xp_reward) * grow / 5.0) * 5);
    }
}

bool bandit_ranged(const BanditArchetype& type) {
    const std::string& w = type.weapon_id;
    return w.starts_with("wp_pistol_") || w.starts_with("wp_carbine_") || w.starts_with("wp_rifle_") ||
           w.starts_with("wp_heavy_");
}

std::vector<std::string> thin_ranged_packs(WorldSpawns& spawns) {
    std::vector<std::string> notes;
    const auto gun = [&](const std::string& id) {
        const auto it = std::find_if(spawns.bandits.begin(), spawns.bandits.end(),
                                     [&](const BanditArchetype& b) { return b.id == id; });
        return it != spawns.bandits.end() && !it->boss && bandit_ranged(*it);
    };
    for (CampSpawn& camp : spawns.camps) {
        if (!camp.worth.empty()) continue;  // (thinned already)
        const double share = camp.height ? pack_keep_indoors : pack_keep_outdoors;
        std::vector<int> worth(camp.members.size(), 1);
        std::vector<bool> drop(camp.members.size(), false);
        int veterans = 0;
        // Each kind of gun on its own: of n, ceil(n x share) stand (never
        // fewer than half, so none stands for more than two), the first of
        // them veterans for the rest.
        std::vector<std::string> done;
        for (const std::string& kind : camp.members) {
            if (std::find(done.begin(), done.end(), kind) != done.end()) continue;
            done.push_back(kind);
            if (!gun(kind)) continue;
            std::vector<size_t> of_kind;
            for (size_t i = 0; i < camp.members.size(); ++i) {
                if (camp.members[i] == kind) of_kind.push_back(i);
            }
            const int n = int(of_kind.size());
            const int keep = std::max({1, (n + 1) / 2, int(std::ceil(double(n) * share - 1e-9))});
            if (keep >= n) continue;
            for (int k = 0; k < n - keep; ++k) worth[of_kind[size_t(k)]] = 2;
            for (int k = keep; k < n; ++k) drop[of_kind[size_t(k)]] = true;
            veterans += n - keep;
        }
        if (veterans == 0) continue;
        const int was = int(camp.members.size());
        std::vector<std::string> members;
        std::vector<int> kept_worth;
        for (size_t i = 0; i < camp.members.size(); ++i) {
            if (drop[i]) continue;
            members.push_back(camp.members[i]);
            kept_worth.push_back(worth[i]);
        }
        camp.members = std::move(members);
        camp.worth = std::move(kept_worth);
        notes.push_back(std::format("camp {} at {:.0f} {:.0f}: {} -> {} ({} veteran{})", camp.name, 0.0 - camp.position.x,
                                    camp.position.z, was, camp.members.size(), veterans, veterans == 1 ? "" : "s"));
    }
    return notes;
}

bool big_creature(const CreatureArchetype& c) {
    // (Living creatures only: a droid's kind stays as it was.)
    return !c.boss && !mechanical_look(c.template_path) && creature_size(c) >= big_creature_size;
}

std::vector<std::string> thin_big_packs(WorldSpawns& spawns) {
    std::vector<std::string> notes;
    for (LairSpawn& lair : spawns.lairs) {
        if (lair.veterans > 0 || lair.count < 2) continue;  // (thinned already, or one alone)
        const auto it = std::find_if(spawns.creatures.begin(), spawns.creatures.end(),
                                     [&](const CreatureArchetype& c) { return c.id == lair.type_id; });
        if (it == spawns.creatures.end() || !big_creature(*it)) continue;
        // Of n, ceil(n x share) stand (never fewer than half, so none stands
        // for more than two), the first of them alphas for the rest.
        const int n = lair.count;
        const int keep = std::max({1, (n + 1) / 2, int(std::ceil(double(n) * big_pack_keep - 1e-9))});
        if (keep >= n) continue;
        lair.count = keep;
        lair.veterans = n - keep;
        notes.push_back(std::format("lair of {} at {:.0f} {:.0f}: {} -> {} ({} alpha{})", lair.type_id,
                                    0.0 - lair.position.x, lair.position.z, n, keep, n - keep,
                                    n - keep == 1 ? "" : "s"));
    }
    return notes;
}

std::vector<std::string> make_minibosses(WorldSpawns& spawns, const std::set<std::string>& quest_targets,
                                         const std::vector<bool>& dungeon_camps, const std::vector<bool>& dungeon_lairs) {
    std::vector<std::string> notes;
    const auto dungeon_camp = [&](size_t i) { return i < dungeon_camps.size() && dungeon_camps[i]; };
    const auto dungeon_lair = [&](size_t i) { return i < dungeon_lairs.size() && dungeon_lairs[i]; };
    const auto bandit = [&](const std::string& id) -> BanditArchetype* {
        const auto it = std::find_if(spawns.bandits.begin(), spawns.bandits.end(),
                                     [&](const BanditArchetype& b) { return b.id == id; });
        return it == spawns.bandits.end() ? nullptr : &*it;
    };
    const auto creature = [&](const std::string& id) -> CreatureArchetype* {
        const auto it = std::find_if(spawns.creatures.begin(), spawns.creatures.end(),
                                     [&](const CreatureArchetype& c) { return c.id == id; });
        return it == spawns.creatures.end() ? nullptr : &*it;
    };
    const auto median = [](std::vector<double> v) {
        if (v.empty()) return 0.0;
        std::sort(v.begin(), v.end());
        return v.size() % 2 ? v[v.size() / 2] : 0.5 * (v[v.size() / 2 - 1] + v[v.size() / 2]);
    };
    const auto near = [](Vec3 a, Vec3 b) { return horiz_dist(a, b) <= miniboss_escort_reach; };
    const auto escort = [&](const std::string& id) {
        const BanditArchetype* b = bandit(id);
        return b != nullptr && !b->boss;
    };

    // The lone quest targets: the one member of a quest's own camp (Missions
    // = no) that a kill step names, a kind found in no other camp, made a boss.
    const auto lone = [&](const CampSpawn& camp) { return !camp.missions && camp.members.size() == 1; };
    for (size_t i = 0; i < spawns.camps.size(); ++i) {
        const CampSpawn& camp = spawns.camps[i];
        if (!lone(camp) || dungeon_camp(i) || !quest_targets.contains(camp.members[0])) continue;
        BanditArchetype* b = bandit(camp.members[0]);
        if (b == nullptr || b->boss || !b->faction.empty()) continue;
        const bool elsewhere = std::any_of(spawns.camps.begin(), spawns.camps.end(), [&](const CampSpawn& o) {
            return !lone(o) && std::find(o.members.begin(), o.members.end(), b->id) != o.members.end();
        });
        if (elsewhere) continue;
        b->boss = true;
        notes.push_back(std::format("{} ({}): a lone quest target, a boss now", b->name, b->id));
    }

    // Their planet's median health about their level: the non-boss kinds
    // within miniboss_band_levels of it (twice that if fewer than three are,
    // else all of them).
    std::vector<std::pair<int, double>> outlaws, beasts;
    for (const BanditArchetype& b : spawns.bandits) {
        if (!b.boss && b.faction.empty()) outlaws.emplace_back(b.level, b.health);
    }
    for (const CreatureArchetype& c : spawns.creatures) {
        if (!c.boss) beasts.emplace_back(c.level, c.health);
    }
    const auto band = [&](const std::vector<std::pair<int, double>>& kinds, int level) {
        for (const int reach : {miniboss_band_levels, 2 * miniboss_band_levels, 1000}) {
            std::vector<double> near_level;
            for (const auto& [l, health] : kinds) {
                if (std::abs(l - level) <= reach) near_level.push_back(health);
            }
            if (near_level.size() >= 3 || reach == 1000) return median(near_level);
        }
        return 0.0;
    };
    const auto made = [&](std::string_view name, std::string_view id, double was, double health) {
        notes.push_back(std::format("{} ({}): a miniboss, health {:.0f} -> {:.0f}", name, id, was, health));
    };

    // Outlaw bosses placed out of the dungeons (and in none of them).
    for (BanditArchetype& b : spawns.bandits) {
        if (!b.boss || !b.faction.empty()) continue;
        bool open = false, dungeon = false;
        std::vector<double> kind;
        for (size_t i = 0; i < spawns.camps.size(); ++i) {
            const CampSpawn& camp = spawns.camps[i];
            if (std::find(camp.members.begin(), camp.members.end(), b.id) == camp.members.end()) continue;
            (dungeon_camp(i) ? dungeon : open) = true;
            for (size_t j = 0; j < spawns.camps.size(); ++j) {
                if (!near(spawns.camps[j].position, camp.position)) continue;
                for (const std::string& m : spawns.camps[j].members) {
                    if (escort(m)) kind.push_back(bandit(m)->health);
                }
            }
        }
        if (!open || dungeon) continue;
        b.miniboss = true;
        const double was = b.health;
        b.health = std::max({b.health, miniboss_kind_health * median(kind),
                             miniboss_band_health * band(outlaws, b.level)});
        b.xp_reward = int64_t(std::llround(double(b.xp_reward) * miniboss_xp));
        made(b.name, b.id, was, b.health);
    }
    // Creature bosses the same, their escort the lairs by theirs.
    for (CreatureArchetype& c : spawns.creatures) {
        if (!c.boss) continue;
        bool open = false, dungeon = false;
        std::vector<double> kind;
        for (size_t i = 0; i < spawns.lairs.size(); ++i) {
            const LairSpawn& lair = spawns.lairs[i];
            if (lair.type_id != c.id) continue;
            (dungeon_lair(i) ? dungeon : open) = true;
            for (const LairSpawn& o : spawns.lairs) {
                const CreatureArchetype* mate = creature(o.type_id);
                if (mate != nullptr && !mate->boss && near(o.position, lair.position)) kind.push_back(mate->health);
            }
        }
        if (!open || dungeon) continue;
        c.miniboss = true;
        const double was = c.health;
        c.health = std::max({c.health, miniboss_kind_health * median(kind),
                             miniboss_band_health * band(beasts, c.level)});
        c.xp_reward = int64_t(std::llround(double(c.xp_reward) * miniboss_xp));
        if (std::find(c.specials.begin(), c.specials.end(), miniboss_signature_bite) == c.specials.end()) {
            c.specials.push_back(std::string(miniboss_signature_bite));
        }
        made(c.name, c.id, was, c.health);
    }

    // Their escorts: one body fewer for each miniboss, from the camp (or
    // lair) by it holding the most, never under half of what they were, and
    // none emptied.
    const auto escorts_in = [&](const CampSpawn& camp) {
        return int(std::count_if(camp.members.begin(), camp.members.end(), escort));
    };
    std::vector<int> camp_was(spawns.camps.size(), 0);
    for (size_t i = 0; i < spawns.camps.size(); ++i) {
        for (size_t j = 0; j < spawns.camps.size(); ++j) {
            if (!dungeon_camp(j) && near(spawns.camps[j].position, spawns.camps[i].position)) {
                camp_was[i] += escorts_in(spawns.camps[j]);
            }
        }
    }
    for (size_t i = 0; i < spawns.camps.size(); ++i) {
        if (dungeon_camp(i)) continue;
        const int bosses = int(std::count_if(spawns.camps[i].members.begin(), spawns.camps[i].members.end(),
                                             [&](const std::string& m) {
                                                 const BanditArchetype* b = bandit(m);
                                                 return b != nullptr && b->miniboss;
                                             }));
        for (int k = 0; k < bosses; ++k) {
            int now = 0, most = 1;
            size_t from = spawns.camps.size();
            for (size_t j = 0; j < spawns.camps.size(); ++j) {
                if (dungeon_camp(j) || !near(spawns.camps[j].position, spawns.camps[i].position)) continue;
                const int n = escorts_in(spawns.camps[j]);
                now += n;
                if (n > most) most = n, from = j;
            }
            if (from == spawns.camps.size() || now - 1 < (camp_was[i] + 1) / 2) break;
            CampSpawn& donor = spawns.camps[from];
            for (size_t m = donor.members.size(); m-- > 0;) {
                if (!escort(donor.members[m])) continue;
                notes.push_back(std::format("camp {} at {:.0f} {:.0f}: one {} fewer, for the miniboss at {}", donor.name,
                                            0.0 - donor.position.x, donor.position.z, donor.members[m],
                                            spawns.camps[i].name));
                donor.members.erase(donor.members.begin() + std::ptrdiff_t(m));
                if (m < donor.worth.size()) donor.worth.erase(donor.worth.begin() + std::ptrdiff_t(m));
                break;
            }
        }
    }
    const auto lair_escort = [&](const LairSpawn& lair) {
        const CreatureArchetype* c = creature(lair.type_id);
        return c != nullptr && !c->boss ? std::max(0, lair.count) : 0;
    };
    std::vector<int> lair_was(spawns.lairs.size(), 0);
    for (size_t i = 0; i < spawns.lairs.size(); ++i) {
        for (size_t j = 0; j < spawns.lairs.size(); ++j) {
            if (!dungeon_lair(j) && near(spawns.lairs[j].position, spawns.lairs[i].position)) {
                lair_was[i] += lair_escort(spawns.lairs[j]);
            }
        }
    }
    for (size_t i = 0; i < spawns.lairs.size(); ++i) {
        const CreatureArchetype* c = creature(spawns.lairs[i].type_id);
        if (dungeon_lair(i) || c == nullptr || !c->miniboss) continue;
        for (int k = 0; k < spawns.lairs[i].count; ++k) {
            int now = 0, most = 1;
            size_t from = spawns.lairs.size();
            for (size_t j = 0; j < spawns.lairs.size(); ++j) {
                if (dungeon_lair(j) || !near(spawns.lairs[j].position, spawns.lairs[i].position)) continue;
                const int n = lair_escort(spawns.lairs[j]);
                now += n;
                if (n > most) most = n, from = j;
            }
            if (from == spawns.lairs.size() || now - 1 < (lair_was[i] + 1) / 2) break;
            LairSpawn& donor = spawns.lairs[from];
            --donor.count;
            donor.veterans = std::min(donor.veterans, donor.count);
            notes.push_back(std::format("lair of {} at {:.0f} {:.0f}: one fewer, for the miniboss {}", donor.type_id,
                                        0.0 - donor.position.x, donor.position.z, c->id));
        }
    }
    return notes;
}

PackRole pack_role(size_t order, size_t guns) {
    if (guns < 2) return PackRole::none;
    static constexpr std::array<PackRole, 8> cycle{PackRole::rifleman,  PackRole::skirmisher, PackRole::grenadier,
                                                   PackRole::rifleman,  PackRole::medic,      PackRole::skirmisher,
                                                   PackRole::rifleman,  PackRole::grenadier};
    const PackRole role = cycle[order % cycle.size()];
    return role == PackRole::medic && order >= cycle.size() ? PackRole::skirmisher : role;  // (one medic a camp)
}

const char* pack_role_name(PackRole role) {
    switch (role) {
    case PackRole::rifleman: return "rifleman";
    case PackRole::skirmisher: return "skirmisher";
    case PackRole::grenadier: return "grenadier";
    case PackRole::medic: return "medic";
    default: return "";
    }
}

BotSkill pack_role_skill(const BotSkill& base, PackRole role) {
    BotSkill s = base;
    if (role == PackRole::none) return s;
    s.hold_needs_sight = true;
    switch (role) {
    case PackRole::rifleman:
        s.hold_range = std::clamp(0.5 * base.fire_range, 12.0, 28.0);
        s.sidestep = 0.35;
        s.dodge = std::min(base.dodge, 0.15);
        s.reaction = base.reaction + 0.5;
        s.pace = 0.8;
        s.cover = 1.0;
        break;
    case PackRole::skirmisher:
        s.hold_range = 7.0;
        s.sidestep = 1.0;
        s.dodge = std::max(base.dodge, 0.6);
        s.reaction = base.reaction + 0.2;
        s.cover = std::min(base.cover, 0.5);
        break;
    case PackRole::grenadier:
        s.hold_range = 16.0;
        s.sidestep = 0.3;
        s.dodge = 0.0;
        s.reaction = base.reaction + 0.9;
        s.pace = 0.6;
        break;
    case PackRole::medic:
        s.hold_range = 18.0;
        s.sidestep = 0.5;
        s.reaction = base.reaction + 0.6;
        s.pace = 0.8;
        s.cover = 1.0;
        break;
    default: break;
    }
    s.hold_range = std::min(s.hold_range, 0.9 * base.fire_range);  // (never out past its own reach)
    return s;
}

const char* pack_role_special(PackRole role) {
    return role == PackRole::grenadier ? "outlaw_thermal_detonator" : role == PackRole::medic ? "outlaw_field_aid" : "";
}

double pack_role_alert_delay(PackRole role, double spread) {
    spread = std::clamp(spread, 0.0, 1.0);
    switch (role) {
    case PackRole::rifleman: return 0.6 + 1.0 * spread;
    case PackRole::skirmisher: return 0.3 + 0.7 * spread;
    case PackRole::grenadier: return 1.2 + 1.2 * spread;
    case PackRole::medic: return 1.0 + 1.0 * spread;
    default: return 0.0;
    }
}

WorldPopulation::WorldPopulation(GameServer& server, const World& world, const NavGrid* nav, const WorldSpawns& spawns,
                                 const ItemCatalog* catalog, const std::map<std::string, uint16_t>& look_indices)
    : server_(server), world_(world), nav_(nav), spawns_(spawns), catalog_(catalog), look_indices_(look_indices) {
    for (const CreatureArchetype& a : spawns_.creatures) {
        creature_specials_.push_back(spawns_.specials.resolve_all(a.specials));
        creature_spit_.push_back(a.spit.empty() ? std::nullopt : spawns_.specials.spit_index(a.spit));
    }
    for (const BanditArchetype& b : spawns_.bandits) {
        bandit_specials_.push_back(spawns_.specials.resolve_all(b.specials));
    }
    if (const NpcSpecial* s = spawns_.specials.find("creaturerangedattack")) {
        plain_spit_ = *s;
    } else {
        plain_spit_.id = "creaturerangedattack";
        plain_spit_.name = "Spit";
        plain_spit_.delivery = SpecialDelivery::ranged;
        plain_spit_.clip = pose_ranged;
        plain_spit_.windup = 0.35;
    }
}

int WorldPopulation::creature_level(const CreatureMob& mob) const {
    return mob.level > 0 ? mob.level : spawns_.creatures[mob.archetype].level;
}

double WorldPopulation::creature_reach(const CreatureMob& mob, const CreatureArchetype& arch) const {
    return arch.attack_range + (mob.size - 1.0) * std::max(arch.radius, 0.5 * arch.length);
}

bool WorldPopulation::creature_special(CreatureMob& mob, const CreatureArchetype& arch, Vec3 pos, const MoveState& target,
                                       double dist, double now) {
    const std::vector<SpecialUse>& uses = creature_specials_[mob.archetype];
    const std::optional<size_t> spit = creature_spit_[mob.archetype];
    const double raw = arch.damage * creature_bite_factor(creature_level(mob)) * mob.damage_scale;
    const double reach = creature_reach(mob, arch);
    const Vec3 mouth = pos + Vec3{0, (creature_hover_lift(arch.hover, arch.height) + arch.height * 0.7) * mob.size, 0};
    const Vec3 chest = target.position + Vec3{0, 1.0, 0};
    const auto special_of = [&](int i) -> const NpcSpecial& {
        return i < 0 ? plain_spit_ : spawns_.specials.specials()[uses[size_t(i)].special];
    };
    // Winding up: it stands, facing its target, until it strikes.
    if (mob.pending != -1) {
        if (now < mob.pending_at) return true;
        const int index = mob.pending == -2 ? -1 : mob.pending;
        const NpcSpecial& s = special_of(index);
        const int rank = index < 0 ? 1 : uses[size_t(index)].rank;
        mob.pending = -1;
        mob.attack_pose_until = now + 0.5;
        mob.next_attack = std::max(mob.next_attack, now + arch.attack_cooldown);
        switch (s.delivery) {
        case SpecialDelivery::melee:
        case SpecialDelivery::shot:
            // (Stepped or rolled out of its reach meanwhile: a miss.)
            if (dist <= reach + s.reach + 0.6) server_.npc_special_hit(mob.entity, mob.target, s, rank, raw);
            break;
        case SpecialDelivery::area:
            server_.npc_special_area(mob.entity, s, rank, raw, arch.radius * mob.size);
            break;
        case SpecialDelivery::ranged:
            if (spit) server_.npc_special_spit(mob.entity, mouth, chest, s, rank, raw, *spit);
            break;
        case SpecialDelivery::marker:
        case SpecialDelivery::field:
            break;  // (its circle went down as it began)
        case SpecialDelivery::heal:
            server_.npc_special_heal(mob.entity, s, rank);
            break;
        case SpecialDelivery::trap:
            server_.npc_special_trap(mob.entity, s, rank, raw, mob.target);
            break;
        case SpecialDelivery::buff:
            server_.npc_special_buff(mob.entity, s);
            break;
        }
        return true;
    }
    if (mob.special_ready.size() != uses.size()) mob.special_ready.assign(uses.size(), 0.0);
    if (mob.next_special <= 0) mob.next_special = now + 1.5 + random_unit() * 3.0;  // (not straight away)
    const double spit_range = plain_spit_.reach > 0 ? plain_spit_.reach : 30.0;
    const auto sees = [&] { return !world_.raycast(mouth, chest); };
    const auto start = [&](int index) {
        const NpcSpecial& s = special_of(index);
        mob.pending = index < 0 ? -2 : index;
        mob.pending_at = now + s.windup;
        mob.pose = s.clip;
        mob.attack_pose_until = mob.pending_at + 0.5;
        server_.set_npc_pose(mob.entity, s.clip);
        server_.npc_special_tell(mob.entity, s, mob.target, s.windup);
        if (index >= 0) place_circles(mob.entity, s, uses[size_t(index)].rank, raw, mob.target, pos);
    };
    // One of its specials, now and then, each on its own cooldown.
    if (now >= mob.next_special && !uses.empty()) {
        std::vector<int> usable;
        for (size_t i = 0; i < uses.size(); ++i) {
            if (now < mob.special_ready[i]) continue;
            const NpcSpecial& s = spawns_.specials.specials()[uses[i].special];
            bool in_reach = false;
            switch (s.delivery) {
            case SpecialDelivery::melee:
            case SpecialDelivery::shot: in_reach = dist <= reach + s.reach; break;
            case SpecialDelivery::area: in_reach = dist <= s.radius + arch.radius * mob.size; break;
            case SpecialDelivery::ranged:
                in_reach = spit.has_value() && dist <= (s.reach > 0 ? s.reach : 30.0) && sees();
                break;
            case SpecialDelivery::marker:
            case SpecialDelivery::field: in_reach = dist <= (s.reach > 0 ? s.reach : 30.0); break;
            case SpecialDelivery::trap: in_reach = dist <= (s.reach > 0 ? s.reach : 30.0); break;
            case SpecialDelivery::heal:
            case SpecialDelivery::buff: in_reach = true; break;
            }
            if (in_reach) usable.push_back(int(i));
        }
        if (!usable.empty()) {
            const int pick = usable[std::min(usable.size() - 1, size_t(random_unit() * double(usable.size())))];
            mob.special_ready[size_t(pick)] = now + spawns_.specials.specials()[uses[size_t(pick)].special].cooldown;
            mob.next_special = now + special_interval * (1.0 + 0.5 * random_unit());
            start(pick);
            return true;
        }
    }
    // A spitter's plain attack beyond its bite's reach (Galaxies' creatures
    // armed with a spit fought from range).
    if (spit && dist > reach && dist <= spit_range && now >= mob.next_attack && sees()) {
        mob.next_attack = now + arch.attack_cooldown * 1.5;
        start(-1);
        return true;
    }
    return false;
}

void WorldPopulation::bandit_special(BanditMob& mob, double dist, double now) {
    if (dist > spawns_.bandits[mob.archetype].skill.fire_range) return;
    // Its part's (admin report 380: a grenadier's detonator, a medic's aid),
    // on its own clock: first a while into the fight, then each its cooldown
    // (and up to a third more) on.
    if (mob.role_special) {
        const NpcSpecial& s = spawns_.specials.specials()[mob.role_special->special];
        if (mob.role_ready <= 0) {
            mob.role_ready = now + 3.0 + random_unit() * 4.0;
        } else if (now >= mob.role_ready) {
            mob.role_ready = now + s.cooldown * (1.0 + random_unit() / 3.0);
            use_bandit_special(mob, s, mob.role_special->rank);
            return;
        }
    }
    const std::vector<SpecialUse>& uses = bandit_specials_[mob.archetype];
    if (uses.empty()) return;
    if (mob.special_ready.size() != uses.size()) mob.special_ready.assign(uses.size(), 0.0);
    if (mob.next_special <= 0) mob.next_special = now + 2.0 + random_unit() * 4.0;
    if (now < mob.next_special) return;
    std::vector<size_t> usable;
    for (size_t i = 0; i < uses.size(); ++i) {
        if (now >= mob.special_ready[i]) usable.push_back(i);
    }
    if (usable.empty()) return;
    const size_t pick = usable[std::min(usable.size() - 1, size_t(random_unit() * double(usable.size())))];
    const NpcSpecial& s = spawns_.specials.specials()[uses[pick].special];
    mob.special_ready[pick] = now + s.cooldown;
    mob.next_special = now + special_interval * (1.0 + 0.5 * random_unit());
    use_bandit_special(mob, s, uses[pick].rank);
}

void WorldPopulation::use_bandit_special(BanditMob& mob, const NpcSpecial& s, int rank) {
    // A boss's circles and heals (docs/DUNGEONS.md, E3), as it begins; else
    // its next shot carries it, the tell showing while it's armed.
    if (s.delivery == SpecialDelivery::marker || s.delivery == SpecialDelivery::field ||
        s.delivery == SpecialDelivery::heal || s.delivery == SpecialDelivery::trap ||
        s.delivery == SpecialDelivery::buff) {
        server_.npc_special_tell(mob.entity, s, mob.target, s.windup);
        const WeaponDef* w = weapon_in_slot(mob.loadout, primary_slot);
        const MoveState* me = server_.state_of(mob.entity);
        if (s.delivery == SpecialDelivery::heal) {
            server_.npc_special_heal(mob.entity, s, rank);
        } else if (s.delivery == SpecialDelivery::trap) {
            server_.npc_special_trap(mob.entity, s, rank, w ? w->damage : 50.0, mob.target);
        } else if (s.delivery == SpecialDelivery::buff) {
            server_.npc_special_buff(mob.entity, s);
        } else if (me != nullptr) {
            place_circles(mob.entity, s, rank, w ? w->damage : 50.0, mob.target, me->position);
        }
        return;
    }
    server_.arm_npc_special(mob.entity, s, rank);
    server_.npc_special_tell(mob.entity, s, mob.target, std::min(1.0, s.windup));
}

void WorldPopulation::place_circles(uint32_t entity, const NpcSpecial& s, int rank, double raw, uint32_t target,
                                    Vec3 from) {
    if (s.delivery != SpecialDelivery::marker && s.delivery != SpecialDelivery::field) return;
    std::vector<Vec3> spots;
    if (s.each) {
        for (const uint32_t v : server_.special_victims(entity, from, s.reach > 0 ? s.reach : 30.0)) {
            if (const MoveState* st = server_.state_of(v)) spots.push_back(st->position);
        }
    } else if (const MoveState* st = server_.state_of(target)) {
        spots.push_back(st->position);
    }
    for (const Vec3 at : spots) {
        if (s.delivery == SpecialDelivery::marker) {
            server_.npc_special_marker(entity, s, rank, raw, at, s.windup);
        } else {
            server_.npc_special_field(entity, s, rank, raw, at, s.windup);
        }
    }
}

double WorldPopulation::random_unit() {
    uint64_t z = (rng_ += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    z ^= z >> 31;
    return double(z >> 11) / double(1ull << 53);
}

Vec3 WorldPopulation::random_point_around(Vec3 center, double radius, std::optional<double> floor) {
    const auto feet_at = [&](Vec3 p) {
        const double h = world_.terrain().height_at(p.x, p.z);
        p.y = world_.ground_at(p.x, p.z, (floor ? *floor : h) + 1.0, 0.5).height;
        if (p.y < -1e8) p.y = floor ? *floor : h;
        return p;
    };
    // Somewhere dry and open, reached straight from the middle (not in a
    // building, behind its wall nor up against one: by Mos Eisley an eopie
    // grazing toward a point past a house's wall pressed into it for good);
    // else somewhere dry reached straight from the middle, though by a wall;
    // indoors (a floor given) else its middle; out of doors else somewhere
    // dry; else anywhere (a lair on a lake's shore). Never, indoors, a spot
    // seen only through a wall: in the room behind it, or shut in between
    // a room's wall and the building's outer one (admin report 369: a Tosche
    // Station raider put in the wall, where no one could get at him).
    const Vec3 middle = feet_at(world_.clamp(center)) + Vec3{0, wander_sight_height, 0};
    std::optional<Vec3> dry, any, seen;
    for (int attempt = 0; attempt < 8; ++attempt) {
        const double angle = random_unit() * 2.0 * std::numbers::pi;
        const double r = std::sqrt(random_unit()) * radius;
        const Vec3 p = feet_at(world_.clamp(center + Vec3{std::cos(angle) * r, 0.0, std::sin(angle) * r}));
        // Indoors (a floor given), only on that floor: not past a wall onto
        // what's outside nor down a storey (a Corvette's decks, D3).
        if (floor && std::abs(p.y - *floor) > indoor_floor_slack) continue;
        if (!any) any = p;
        if (world_.swim_floor_at(p.x, p.z, p.y)) continue;  // (a bunker under a lake is dry)
        if (!dry) dry = p;
        const bool clear = !world_.overlaps_walls(p, wander_clearance, wander_clearance_height, 0.4);
        if (clear || !seen) {
            const bool in_sight = !world_.walk_blocked(middle, p + Vec3{0, wander_sight_height, 0});
            if (in_sight && clear) return p;
            if (in_sight) seen = p;
        }
    }
    if (seen) return *seen;
    if (floor) return middle - Vec3{0, wander_sight_height, 0};  // (its middle, then)
    return dry ? *dry : *any;
}

const CreatureArchetype* WorldPopulation::find_creature_type(const std::string& id, size_t& out_index) const {
    for (size_t i = 0; i < spawns_.creatures.size(); ++i) {
        if (spawns_.creatures[i].id == id) {
            out_index = i;
            return &spawns_.creatures[i];
        }
    }
    return nullptr;
}

const BanditArchetype* WorldPopulation::find_bandit_type(const std::string& id, size_t& out_index) const {
    for (size_t i = 0; i < spawns_.bandits.size(); ++i) {
        if (spawns_.bandits[i].id == id) {
            out_index = i;
            return &spawns_.bandits[i];
        }
    }
    return nullptr;
}

std::optional<WeaponDef> WorldPopulation::catalog_weapon(const std::string& item_id) const {
    const ItemDef* item = catalog_ != nullptr ? catalog_->find(item_id) : nullptr;
    if (item == nullptr || item->kind != ItemKind::weapon) return std::nullopt;
    return catalog_->resolve_weapon(*item);
}

Loadout WorldPopulation::build_bandit_loadout(const BanditArchetype& arch, PackRole role, int worth) const {
    // A skirmisher's sidearm (admin report 380): an outlaw's, whose kind
    // carries one of the common blasters any gang buys (a trooper keeps his
    // issue, a Tusken his cycler rifle, a droid its own).
    static constexpr std::array<std::string_view, 12> common{
        "wp_carbine_dh17", "wp_carbine_dh17_snubnose", "wp_carbine_ee3", "wp_carbine_e11", "wp_carbine_e11_marksman",
        "wp_carbine_laser", "wp_rifle_e11", "wp_rifle_dlt20a", "wp_rifle_t21", "wp_rifle_laser", "wp_rifle_sg82",
        "wp_pistol_cdef"};
    std::string weapon_id = arch.weapon_id;
    if (role == PackRole::skirmisher && arch.faction.empty() &&
        std::find(common.begin(), common.end(), arch.weapon_id) != common.end()) {
        weapon_id = "wp_pistol_dh17";
    }
    Loadout lo;
    lo.name = arch.name;
    std::optional<WeaponDef> gun;
    if (catalog_ != nullptr) {
        const ItemDef* item = catalog_->find(weapon_id);
        if (item == nullptr || item->kind != ItemKind::weapon) item = catalog_->find(arch.weapon_id);  // (its own)
        if (item != nullptr && item->kind == ItemKind::weapon) gun = catalog_->resolve_weapon(*item);
    }
    lo.weapons[primary_slot] = gun ? *gun : fallback_bandit_weapon();
    if (worth > 1) lo.weapons[primary_slot]->damage *= veteran_damage;  // (a veteran's)
    if (arch.miniboss) lo.weapons[primary_slot]->damage *= miniboss_damage;  // (and its shots' specials)
    return lo;
}

double creature_hover(std::string_view template_path) {
    // Its look's name: object/mobile/shared_mynock.iff -> mynock.
    std::string_view stem = template_path;
    if (const size_t slash = stem.find_last_of('/'); slash != stem.npos) stem.remove_prefix(slash + 1);
    if (stem.size() >= 7 && same_ci(stem.substr(0, 7), "shared_")) stem.remove_prefix(7);
    if (stem.size() >= 4 && same_ci(stem.substr(stem.size() - 4), ".iff")) stem.remove_suffix(4);
    // Its body's middle in its idle (m), as game/tests/flier_hover_test.gd
    // measures the exports; the many that share one skeleton listed by it.
    struct Flier {
        double middle;
        std::vector<std::string_view> looks;
    };
    static const std::vector<Flier> fliers{
        {1.5, {"mynock", "fynock", "vynock"}},                                                      // mynock
        {1.6, {"gackle_bat", "bloodfanged_gackle_bat", "giant_gackle_bat", "borgle", "flit"}},     // bat
        {1.7, {"capper_spineflap", "capper_spineflap_hue", "flewt"}},                              // insect_moth
        {3.3, {"kai_tok", "perlek", "mantigrue_night_stalker"}},                                   // griffon
        {3.45, {"lantern_bird"}},                                                                  // bird_giant
        {3.7, {"reptilian_flier"}},
    };
    for (const Flier& f : fliers) {
        for (std::string_view look : f.looks) {
            if (same_ci(look, stem)) return f.middle;
        }
    }
    return 0;
}

LairDenSize lair_den_size(const std::string& lair_template) {
    // Its look's name: object/tangible/lair/ronto/shared_lair_ronto.iff -> lair_ronto.
    std::string_view stem = lair_template;
    if (const size_t slash = stem.find_last_of('/'); slash != stem.npos) stem.remove_prefix(slash + 1);
    if (stem.size() >= 7 && same_ci(stem.substr(0, 7), "shared_")) stem.remove_prefix(7);
    if (stem.size() >= 4 && same_ci(stem.substr(stem.size() - 4), ".iff")) stem.remove_suffix(4);
    // Measured from game/imported_assets' exports of the looks (m): round,
    // high, under the ground. The many that share one model are listed by it.
    struct Shape {
        double radius, height, below;
        std::vector<std::string_view> looks;
    };
    static const std::vector<Shape> shapes{
        // A great pile of boulders, 22 m across.
        {9.1, 8.7, 20.6,
         {"lair_bantha", "lair_cu_pa", "lair_dewback", "lair_graul", "lair_gronda", "lair_huurton", "lair_kimogila",
          "lair_krayt_dragon_desert", "lair_malkloc", "lair_rancor", "lair_ronto"}},
        // A mound of rocks, 14 m across.
        {6.0, 6.7, 6.9,
         {"lair_bageraset", "lair_blurrg", "lair_bolma", "lair_brackaset", "lair_corellian_sand_panther",
          "lair_corellian_slice_hound", "lair_fambaa", "lair_gualama", "lair_gurk", "lair_krayt_dragon"}},
        {2.3, 3.0, 4.3,
         {"lair_angler", "lair_bark_mite", "lair_capper_spineflap", "lair_dalyrake", "lair_eopie", "lair_kwi",
          "lair_merek"}},
        {1.4, 2.2, 2.3, {"lair_gaping_spider", "lair_ikopi", "lair_kaadu", "lair_kaitok", "lair_murra"}},
        {1.6, 1.6, 2.1, {"lair_boar_wolf", "lair_gurnaset", "lair_squill"}},
        {1.4, 1.3, 1.7,
         {"lair_bol", "lair_bolle_bol", "lair_bordok", "lair_crystal_snake", "lair_falumpaset", "lair_guf_drolg",
          "lair_gurreck", "lair_kusak"}},
        {1.1, 1.2, 1.4,
         {"lair_baz_nitch", "lair_durni", "lair_kima", "lair_kliknik", "lair_mamien", "lair_mott", "lair_worrt"}},
        {2.5, 3.2, 2.5, {"poi_all_lair_bones_large"}},
        {0.6, 2.8, 0.9, {"poi_all_lair_insecthill_small"}},
        {1.1, 1.9, 0.9, {"poi_all_lair_mound_small"}},
        {2.9, 2.6, 1.2, {"poi_all_lair_nest_large"}},
        {2.0, 3.2, 1.3, {"poi_all_lair_rock_shelter_large"}},
        {1.3, 2.6, 1.6, {"poi_all_lair_thicket_small"}},
        {1.3, 5.9, 1.0, {"poi_all_lair_warren_large"}},
        {0.6, 2.9, 0.5, {"poi_all_lair_warren_small"}},
    };
    LairDenSize size;
    for (const Shape& shape : shapes) {
        for (const std::string_view look : shape.looks) {
            if (!same_ci(look, stem)) continue;
            size.radius = std::max(size.radius, shape.radius);
            size.height = std::max(size.height, shape.height);
            size.below = std::min(shape.below, size.radius);
            return size;
        }
    }
    return size;
}

void WorldPopulation::spawn_all() {
    for (size_t li = 0; li < spawns_.lairs.size(); ++li) {
        const LairSpawn& lair = spawns_.lairs[li];
        size_t arch_idx = 0;
        const CreatureArchetype* arch = find_creature_type(lair.type_id, arch_idx);
        if (!arch) continue;

        Vec3 center = world_.clamp(lair.position);
        center.y = lair.height ? *lair.height : world_.terrain().height_at(center.x, center.z);
        lair_states_.push_back({center, lair.radius, false, center, 3.0 + random_unit() * 5.0});
        lair_states_.back().floor = lair.height;
        lair_states_.back().leash_floor = lair.height ? 0.0 : chase_leash_;  // (a cave's rooms: its type's)

        const auto lit = look_indices_.find(arch->template_path);
        const uint16_t look = lit != look_indices_.end() ? lit->second : 0;

        // Its den, in its middle: still, harmless, there to be destroyed.
        if (lair.den) {
            const auto den_look = look_indices_.find(arch->lair_template);
            GameServer::NpcCombatSpec den;
            den.actor_kind = 5;
            den.passive = true;
            den.max_health = arch->lair_health > 0 ? arch->lair_health : arch->health * lair_health_factor;
            den.level = arch->level;
            // Shot where it's drawn (bug reports 163, 164), but against the
            // ground a body as it always was: it's set down at its middle.
            const LairDenSize size = lair_den_size(arch->lair_template);
            den.hit_radius = size.radius;
            den.hit_height = size.height;
            den.hit_below = size.below;
            den.move_radius = 1.5;
            den.walk_speed = 0.5;
            den.run_speed = 0.5;
            const uint32_t entity = server_.add_combat_npc(arch->name + " Lair", center, random_unit() * 2.0 * std::numbers::pi,
                                                           den_look != look_indices_.end() ? den_look->second : 0, den);
            lair_states_.back().structure = entity;
            lair_by_entity_[entity] = lair_states_.size() - 1;
            if (lair.gate) server_.set_npc_gate(entity, lair.gate);  // (a quest-only foe's: admin report 348)
        }

        for (int i = 0; i < lair.count; ++i) {
            const Vec3 pos = random_point_around(center, lair.radius * 0.7, lair.height);
            const double yaw = random_unit() * 2.0 * std::numbers::pi;
            // An alpha (thin_big_packs, admin report 383): the first of them.
            const int worth = i < lair.veterans ? 2 : 1;
            GameServer::NpcCombatSpec spec;
            spec.actor_kind = 2;
            spec.passive = arch->behavior == CreatureBehavior::passive;
            spec.max_health = arch->health * double(worth);
            spec.taken = arch->taken;
            spec.level = arch->level;
            spec.hit_radius = arch->radius;
            spec.hit_height = arch->height;
            spec.hit_length = arch->length;
            spec.hit_lift = creature_hover_lift(arch->hover, arch->height);
            spec.walk_speed = arch->walk_speed;
            spec.run_speed = arch->run_speed;
            // A boss, out of doors, bigger (bug report 172; a cave's keeps its
            // size), and an alpha alpha_growth bigger (out of doors too).
            const double grow = lair.height     ? 1.0
                                : arch->miniboss ? miniboss_creature_growth(*arch)
                                : arch->boss     ? boss_growth(*arch)
                                : worth > 1      ? alpha_growth
                                                 : 1.0;
            grow_spec(spec, grow);
            spec.elite = arch->miniboss;  // (its name in gold: make_minibosses)
            const uint16_t colors = uint16_t((li * 17 + i * 7) % 100 + 1);
            const uint32_t entity =
                server_.add_combat_npc(worth > 1 ? "Alpha " + arch->name : arch->name, pos, yaw, look, spec, colors);
            if (grow != 1.0) server_.set_npc_scale(entity, grow);
            CreatureMob mob;
            mob.entity = entity;
            mob.size = grow;
            mob.worth = worth;
            mob.damage_scale = worth > 1 ? veteran_damage : 1.0;  // (an alpha's bite)
            if (arch->miniboss) mob.damage_scale *= miniboss_damage;
            mob.archetype = arch_idx;
            mob.lair = lair_states_.size() - 1;  // lairs of unknown types have no state
            mob.gate = lair.gate;
            if (mob.gate) server_.set_npc_gate(entity, mob.gate);
            mob.home = pos;
            mob.goal = pos;
            mob.wait_until = random_unit() * 4.0;
            lair_states_.back().mobs.push_back(creatures_.size());
            by_entity_[entity] = {false, creatures_.size()};
            creatures_.push_back(mob);
        }
    }

    for (size_t ci = 0; ci < spawns_.camps.size(); ++ci) {
        const CampSpawn& camp = spawns_.camps[ci];
        Vec3 center = world_.clamp(camp.position);
        center.y = camp.height ? *camp.height : world_.terrain().height_at(center.x, center.z);
        camp_states_.push_back({center, camp.radius});
        camp_states_.back().floor = camp.height;
        camp_states_.back().leash_floor = camp.height ? 0.0 : chase_leash_;  // (a bunker's rooms: its type's)

        // Its guns (bosses and blades aside), each with its part in the
        // fight (pack_role, admin report 380).
        const auto gun = [&](const BanditArchetype* a) { return a != nullptr && !a->boss && bandit_ranged(*a); };
        size_t guns = 0, order = 0;
        for (const std::string& m : camp.members) {
            size_t i = 0;
            if (gun(find_bandit_type(m, i))) ++guns;
        }
        for (size_t mi = 0; mi < camp.members.size(); ++mi) {
            size_t arch_idx = 0;
            const BanditArchetype* arch = find_bandit_type(camp.members[mi], arch_idx);
            if (!arch) continue;
            const PackRole role = gun(arch) ? pack_role(order++, guns) : PackRole::none;
            const int worth = camp_member_worth(camp, mi);  // (a veteran's 2: thin_ranged_packs)
            const auto lit = look_indices_.find(arch->template_path);
            const uint16_t look = lit != look_indices_.end() ? lit->second : 0;
            const Vec3 pos = random_point_around(center, camp.radius * 0.65, camp.height);
            const double yaw = random_unit() * 2.0 * std::numbers::pi;
            GameServer::NpcCombatSpec spec;
            spec.actor_kind = 3;
            spec.max_health = arch->health * double(worth);
            spec.taken = arch->taken;
            spec.level = arch->level;
            spec.surrenders = arch->surrenders;
            spec.hit_radius = 0.45;
            spec.hit_height = 1.8;
            spec.walk_speed = 4.2;
            spec.run_speed = 6.5;
            spec.loadout = build_bandit_loadout(*arch, role, worth);
            if (const WeaponDef* w = weapon_in_slot(spec.loadout, primary_slot)) {
                spec.weapon_model = w->model;
                spec.anim_set = w->anim_set;
            }
            // A miniboss (make_minibosses): bigger out of doors, its name in gold.
            const double grow = arch->miniboss && !camp.height ? miniboss_growth : 1.0;
            grow_spec(spec, grow);
            spec.elite = arch->miniboss;
            const uint16_t colors = uint16_t((ci * 23 + mi * 11) % 100 + 1);
            const uint32_t entity =
                server_.add_combat_npc(worth > 1 ? "Veteran " + arch->name : arch->name, pos, yaw, look, spec, colors);
            if (grow != 1.0) server_.set_npc_scale(entity, grow);
            BanditMob mob;
            mob.entity = entity;
            mob.archetype = arch_idx;
            mob.camp = ci;
            mob.worth = worth;
            mob.max_health = spec.max_health;
            mob.role = role;
            mob.skill = pack_role_skill(arch->skill, role);
            // (And a little its own, 0-0.6 s, so two of a part don't fire as one.)
            if (role != PackRole::none) mob.skill.reaction += 0.6 * std::fmod(double(entity) * 0.6180339887, 1.0);
            if (const std::string_view special = pack_role_special(role); !special.empty()) {
                mob.role_special = spawns_.specials.resolve(special);
            }
            if (arch->miniboss) mob.role_special = spawns_.specials.resolve(miniboss_signature_gun);  // (its signature)
            if (const auto g = camp.gates.find(camp.members[mi]); g != camp.gates.end()) {
                mob.gate = g->second;  // a quest-only foe (admin report 348)
                server_.set_npc_gate(entity, mob.gate);
            }
            mob.home = pos;
            mob.patrol_goal = pos;
            mob.wait_until = random_unit() * 3.0;
            mob.loadout = std::move(spec.loadout);
            mob.brain.aim_phase = random_unit() * 100.0;
            camp_states_.back().mobs.push_back(bandits_.size());
            by_entity_[entity] = {true, bandits_.size()};
            bandits_.push_back(std::move(mob));
        }
    }

    // Everyone starts asleep; groups wake as players come near.
    if (activity_.wake_radius > 0) {
        for (LairState& lair : lair_states_) {
            lair.awake = false;
            for (const size_t idx : lair.mobs) {
                sleep_creature(creatures_[idx]);
            }
            if (lair.structure != 0) server_.set_npc_hidden(lair.structure, true);
        }
        for (CampState& camp : camp_states_) {
            camp.awake = false;
            for (const size_t idx : camp.mobs) {
                sleep_bandit(bandits_[idx]);
            }
        }
    }
}

void WorldPopulation::sleep_creature(CreatureMob& mob) {
    const auto info = server_.npc_info(mob.entity);
    if (!info || info->life != Life::alive) {
        return;  // the dead wait to come back when their lair wakes
    }
    // Home, healed, and out of the world.
    server_.respawn_npc(mob.entity, mob.home, random_unit() * 2.0 * std::numbers::pi);
    server_.set_npc_hidden(mob.entity, true);
    mob.dormant = true;
    mob.goal = mob.home;
    mob.target = 0;
    mob.returning = false;
    mob.flee_until = 0;
    mob.pose = 0;
    mob.attack_pose_until = 0;
    mob.last_seen_damage_tick = 0;
}

void WorldPopulation::sleep_bandit(BanditMob& mob) {
    const auto info = server_.npc_info(mob.entity);
    if (!info || info->life != Life::alive) {
        return;
    }
    server_.respawn_npc(mob.entity, mob.home, random_unit() * 2.0 * std::numbers::pi);
    server_.set_npc_hidden(mob.entity, true);
    mob.dormant = true;
    mob.patrol_goal = mob.home;
    mob.target = 0;
    mob.returning = false;
    mob.lost_target_at = 0;
    mob.brain.reset();
    mob.last_seen_damage_tick = 0;
}

void WorldPopulation::update_activity(double now) {
    if (activity_.wake_radius <= 0 || now < next_activity_check_) {
        return;
    }
    next_activity_check_ = now + activity_.check_interval;
    const auto decide = [&](Vec3 center, double radius, bool& awake, double& quiet_since, bool engaged) {
        // Returns +1 to wake, -1 to sleep, 0 to stay as it is.
        const double reach = radius + activity_.wake_radius;
        if (!awake) {
            return server_.player_near(center, reach) ? 1 : 0;
        }
        if (engaged || server_.player_near(center, reach + activity_.sleep_margin)) {
            quiet_since = -1;
            return 0;
        }
        if (quiet_since < 0) {
            quiet_since = now;
        }
        return now - quiet_since >= activity_.linger ? -1 : 0;
    };
    for (LairState& lair : lair_states_) {
        bool engaged = false;
        for (const size_t idx : lair.mobs) {
            const CreatureMob& m = creatures_[idx];
            engaged = engaged || (m.dead_since < 0 && (m.target != 0 || m.returning || m.flee_until > now));
        }
        const int change = decide(lair.center, lair.radius, lair.awake, lair.quiet_since, engaged);
        if (change > 0) {
            lair.awake = true;
            lair.quiet_since = -1;
            for (const size_t idx : lair.mobs) {
                CreatureMob& mob = creatures_[idx];
                if (mob.dormant) {
                    mob.dormant = false;
                    mob.wait_until = now + random_unit() * 3.0;
                    server_.set_npc_hidden(mob.entity, false);
                }
            }
            if (lair.structure != 0 && lair.destroyed_at < 0) server_.set_npc_hidden(lair.structure, false);
        } else if (change < 0) {
            lair.awake = false;
            for (const size_t idx : lair.mobs) {
                sleep_creature(creatures_[idx]);
            }
            if (lair.structure != 0) {
                if (lair.destroyed_at < 0) {
                    server_.heal_npc(lair.structure, 1e9);  // (left alone, it mends)
                }
                server_.set_npc_hidden(lair.structure, true);
            }
        }
    }
    for (CampState& camp : camp_states_) {
        bool engaged = false;
        for (const size_t idx : camp.mobs) {
            const BanditMob& m = bandits_[idx];
            engaged = engaged || (m.dead_since < 0 && (m.target != 0 || m.returning));
        }
        const int change = decide(camp.center, camp.radius, camp.awake, camp.quiet_since, engaged);
        if (change > 0) {
            camp.awake = true;
            camp.quiet_since = -1;
            for (const size_t idx : camp.mobs) {
                BanditMob& mob = bandits_[idx];
                if (mob.dormant) {
                    mob.dormant = false;
                    mob.wait_until = now + random_unit() * 3.0;
                    server_.set_npc_hidden(mob.entity, false);
                }
            }
        } else if (change < 0) {
            camp.awake = false;
            for (const size_t idx : camp.mobs) {
                sleep_bandit(bandits_[idx]);
            }
        }
    }
}

double WorldPopulation::respawn_scale(Vec3 center, double radius) const {
    if (activity_.respawn_players <= 0) return 1.0;
    const double reach = radius + (activity_.wake_radius > 0 ? activity_.wake_radius : 300.0);
    int near = 0;
    for (const PlayerPos& p : players_) {
        const double dx = p.pos.x - center.x;
        const double dz = p.pos.z - center.z;
        near += dx * dx + dz * dz <= reach * reach ? 1 : 0;
    }
    return std::clamp(activity_.respawn_players / std::max(1, near), 1.0, std::max(1.0, activity_.respawn_max_scale));
}

uint32_t WorldPopulation::slot_pool(uint32_t target) const {
    for (const PlayerPos& p : players_) {
        if (p.entity == target) return target;  // a player's own (or an escort's person's)
    }
    for (const PlayerPos& p : players_) {
        if (const auto c = server_.companion_of(p.entity); c && c->entity == target) return p.entity;
    }
    return target;
}

bool WorldPopulation::slot_held(uint32_t entity, uint32_t pool, double now, bool idle_frees, bool rest_if_idle) {
    const auto it = by_entity_.find(entity);
    if (it == by_entity_.end()) return false;
    const auto info = server_.npc_info(entity);
    if (!info || info->life != Life::alive) return false;
    uint32_t target = 0;
    double attacked_at = 0;
    double* rest = nullptr;
    if (it->second.first) {
        BanditMob& m = bandits_[it->second.second];
        if (m.gone || m.dormant || m.returning || m.dead_since >= 0) return false;
        target = m.target;
        attacked_at = m.attacked_at;
        rest = &m.slot_rest_until;
    } else {
        CreatureMob& m = creatures_[it->second.second];
        if (m.gone || m.dormant || m.returning || m.dead_since >= 0) return false;
        target = m.target;
        attacked_at = m.attacked_at;
        rest = &m.slot_rest_until;
    }
    if (target == 0 || slot_pool(target) != pool) return false;
    if (idle_frees && now - attacked_at > attack_slot_idle_seconds) {
        if (rest_if_idle) *rest = now + attack_slot_rest_seconds;  // (the next waiting one's turn)
        return false;
    }
    return true;
}

bool WorldPopulation::attack_slot(uint32_t entity, uint32_t target, bool boss, double now) {
    if (boss || target == 0 || attack_slots_ == 0 || server_.config().instance) return true;
    const uint32_t pool = slot_pool(target);
    std::vector<uint32_t>& holders = slot_holders_[pool];
    // (Dead, gone, home, after someone else: free. Idle, only when one waits
    // for it: a lone chaser keeps its slot all the way.)
    std::erase_if(holders, [&](uint32_t h) { return !slot_held(h, pool, now, false, false); });
    if (std::find(holders.begin(), holders.end(), entity) != holders.end()) return true;
    if (holders.size() >= size_t(attack_slots_)) {
        std::erase_if(holders, [&](uint32_t h) { return !slot_held(h, pool, now, true, true); });
    }
    if (holders.size() >= size_t(attack_slots_)) return false;
    const auto it = by_entity_.find(entity);
    if (it == by_entity_.end()) return true;  // (none of the wild's)
    double& rest = it->second.first ? bandits_[it->second.second].slot_rest_until
                                    : creatures_[it->second.second].slot_rest_until;
    double& attacked = it->second.first ? bandits_[it->second.second].attacked_at
                                        : creatures_[it->second.second].attacked_at;
    if (now < rest) return false;
    holders.push_back(entity);
    attacked = now;  // (its time to get at them starts now)
    return true;
}

bool WorldPopulation::has_attack_slot(uint32_t entity) const {
    for (const auto& [pool, holders] : slot_holders_) {
        if (std::find(holders.begin(), holders.end(), entity) == holders.end()) continue;
        // (Still held: as slot_held, without resting anyone.)
        return const_cast<WorldPopulation*>(this)->slot_held(entity, pool, last_update_, false, false);
    }
    return false;
}

int WorldPopulation::attack_slots_held(uint32_t player) const {
    const auto it = slot_holders_.find(player);
    if (it == slot_holders_.end()) return 0;
    int n = 0;
    for (const uint32_t h : it->second) {
        n += const_cast<WorldPopulation*>(this)->slot_held(h, player, last_update_, false, false) ? 1 : 0;
    }
    return n;
}

size_t WorldPopulation::awake_groups() const {
    size_t n = 0;
    for (const LairState& l : lair_states_) n += l.awake ? 1 : 0;
    for (const CampState& c : camp_states_) n += c.awake ? 1 : 0;
    return n;
}

size_t WorldPopulation::dormant_mobs() const {
    size_t n = 0;
    for (const CreatureMob& m : creatures_) n += m.dormant ? 1 : 0;
    for (const BanditMob& m : bandits_) n += m.dormant ? 1 : 0;
    return n;
}

bool WorldPopulation::dormant(uint32_t entity) const {
    const auto it = by_entity_.find(entity);
    if (it == by_entity_.end()) return false;
    return it->second.first ? bandits_[it->second.second].dormant : creatures_[it->second.second].dormant;
}

void WorldPopulation::update(double now) {
    if (last_update_ == 0.0) {
        last_update_ = now;
    }
    update_activity(now);
    players_.clear();
    for (const uint32_t id : server_.entities()) {
        if (server_.alive(id) && !server_.cloaked(id)) {  // Stage 12: a cloak hides you from the wild too
            if (const MoveState* st = server_.state_of(id)) {
                players_.push_back({id, st->position, st->velocity, server_.notice_of(id),
                                    server_.notice_reach_of(id), server_.beast_friend_level_of(id)});
            }
        }
    }
    // Quest escorts' people: noticed and gone for as players are.
    for (const uint32_t id : server_.escort_targets()) {
        if (!server_.alive(id)) continue;
        if (const MoveState* st = server_.state_of(id)) players_.push_back({id, st->position, st->velocity, 1.0});
    }
    update_lairs(now);
    update_creatures(now);
    update_bandits(now);
    last_update_ = now;
}

// The dens: destroyed (their creatures stop coming back), standing again
// later; hit, their creatures turn on whoever hit them.
void WorldPopulation::update_lairs(double now) {
    for (size_t li = 0; li < lair_states_.size(); ++li) {
        LairState& lair = lair_states_[li];
        if (lair.structure == 0) continue;
        const auto info = server_.npc_info(lair.structure);
        if (!info) continue;
        if (info->life != Life::alive) {
            if (lair.destroyed_at < 0) {
                lair.destroyed_at = now;
            }
            // Down a moment (clients see it fall), then gone till it stands again.
            if (!info->hidden && now - lair.destroyed_at >= 3.0) {
                server_.set_npc_hidden(lair.structure, true);
            }
            if (lair.awake && now - lair.destroyed_at >= lair_respawn_seconds * respawn_scale(lair.center, lair.radius)) {
                lair.destroyed_at = -1;
                lair.structure_damage_tick = 0;
                server_.respawn_npc(lair.structure, lair.center, random_unit() * 2.0 * std::numbers::pi);
                server_.set_npc_hidden(lair.structure, false);
            }
            continue;
        }
        if (!lair.awake || info->last_damaged_tick == lair.structure_damage_tick || info->last_attacker == 0) continue;
        lair.structure_damage_tick = info->last_damaged_tick;
        for (const size_t idx : lair.mobs) {
            CreatureMob& mob = creatures_[idx];
            if (mob.dormant || mob.dead_since >= 0 || mob.returning || mob.target != 0) continue;
            if (spawns_.creatures[mob.archetype].behavior == CreatureBehavior::passive) {
                mob.flee_until = now + 8.0;  // the timid scatter
            }
            mob.target = info->last_attacker;
        }
    }
}

// Bug report 244: rockmites, a pack, were picked off one at a time; only a
// herd's mates within 25 m ever joined in, and only when one was hit. Now a
// pack's do (CreatureArchetype::pack), hit or going for someone, and theirs
// near them, so the whole of a group standing together comes.
void WorldPopulation::alert_pack(size_t first, uint32_t target) {
    const CreatureMob& lead = creatures_[first];
    const auto lead_info = server_.npc_info(lead.entity);
    if (!lead_info || target == 0) return;
    const Vec3 from = lead_info->state.position;
    const LairState& own = lair_states_[lead.lair];
    // Who may come: awake, alive, home (not going back), not already in a
    // fight, of a pack that fights (a passive kind flees alone). Its own
    // lair's, and its kind's from lairs beside it, out of doors (indoors, a
    // room's lair stays its own).
    std::vector<std::pair<size_t, Vec3>> mates;
    for (size_t li = 0; li < lair_states_.size(); ++li) {
        const LairState& lair = lair_states_[li];
        if (!lair.awake) continue;
        const bool same_lair = li == lead.lair;
        if (!same_lair && (own.floor || lair.floor ||
                           horiz_dist(lair.center, from) > lair.radius + 2.0 * pack_assist_radius)) {
            continue;
        }
        for (const size_t i : lair.mobs) {
            const CreatureMob& m = creatures_[i];
            if (i == first || m.dormant || m.gone || m.dead_since >= 0 || m.returning || m.target != 0) continue;
            if (!same_lair && m.archetype != lead.archetype) continue;
            if (!server_.gate_open(m.gate.get(), target)) continue;  // (not theirs: admin report 348)
            const CreatureArchetype& kind = spawns_.creatures[m.archetype];
            if (!kind.pack || kind.behavior == CreatureBehavior::passive) continue;
            const auto info = server_.npc_info(m.entity);
            if (!info || info->life != Life::alive) continue;
            if (!same_lair && horiz_dist(info->state.position, from) > 2.0 * pack_assist_radius) continue;
            mates.push_back({i, info->state.position});
        }
    }
    // Outward from the one that called: each its call reaches passes it on
    // to those near it. Of all it reaches, the nearest pack_pull_most come.
    std::vector<std::pair<size_t, Vec3>> reached;
    std::vector<Vec3> callers{from};
    while (!callers.empty() && !mates.empty()) {
        const Vec3 at = callers.back();
        callers.pop_back();
        for (size_t k = 0; k < mates.size();) {
            if (horiz_dist(mates[k].second, at) <= pack_assist_radius) {
                callers.push_back(mates[k].second);
                reached.push_back(mates[k]);
                mates[k] = mates.back();
                mates.pop_back();
            } else {
                ++k;
            }
        }
    }
    std::sort(reached.begin(), reached.end(), [&](const auto& a, const auto& b) {
        return horiz_dist(a.second, from) < horiz_dist(b.second, from);
    });
    for (size_t k = 0; k < reached.size() && k < size_t(pack_pull_most); ++k) {
        creatures_[reached[k].first].target = target;
    }
}

void WorldPopulation::update_creatures(double now) {
    const double dt = std::clamp(now - last_update_, 0.0, 0.25);

    for (LairState& lair : lair_states_) {
        if (now >= lair.next_herd_move) {
            lair.herd_anchor = random_point_around(lair.center, lair.radius * 0.6, lair.floor);
            lair.next_herd_move = now + 10.0 + random_unit() * 8.0;
        }
    }

    const std::vector<PlayerPos>& players = players_;

    for (size_t idx = 0; idx < creatures_.size(); ++idx) {
        CreatureMob& mob = creatures_[idx];
        if (mob.dormant) continue;  // asleep: out of the world
        const CreatureArchetype& arch = spawns_.creatures[mob.archetype];
        const bool awake = lair_states_[mob.lair].awake;
        const auto info = server_.npc_info(mob.entity);
        if (!info) continue;

        if (info->life != Life::alive) {
            if (mob.dead_since < 0) {
                mob.dead_since = now;
                mob.target = 0;
                mob.returning = false;
                mob.flee_until = 0;
            }
            // (A body stays while there's loot on it, bug report 231: what its
            // killer sees a beam for isn't left standing over nothing.)
            if (!mob.corpse_hidden && now - mob.dead_since >= corpse_visible_seconds &&
                !server_.npc_has_loot(mob.entity)) {
                server_.set_npc_hidden(mob.entity, true);
                mob.corpse_hidden = true;
            }
            // (A respawn stays on time and takes the body, and what's left on it, with it.)
            if (awake && !lair_states_[mob.lair].temporary && lair_states_[mob.lair].destroyed_at < 0 &&
                now - mob.dead_since >= arch.respawn_time * respawn_scale(lair_states_[mob.lair].center,
                                                                                  lair_states_[mob.lair].radius)) {
                const Vec3 spawn_pos = random_point_around(lair_states_[mob.lair].center, lair_states_[mob.lair].radius * 0.5,
                                                           lair_states_[mob.lair].floor);
                mob.home = spawn_pos;
                mob.goal = spawn_pos;
                mob.dead_since = -1;
                mob.corpse_hidden = false;
                mob.last_seen_damage_tick = info->last_damaged_tick;
                server_.respawn_npc(mob.entity, spawn_pos, random_unit() * 2.0 * std::numbers::pi);
            }
            continue;
        }
        if (!awake) continue;

        const Vec3 pos = info->state.position;
        MoveInput input;
        input.yaw = info->state.yaw;

        if (now >= mob.attack_pose_until && mob.pose >= pose_attack && mob.pending == -1) {
            mob.pose = 0;
            server_.set_npc_pose(mob.entity, 0);
        }
        // Got somewhere since last time? Else, moving, stuck (below).
        if (horiz_dist(pos, mob.progress_at) > stuck_distance) {
            mob.progress_at = pos;
            mob.progress_since = now;
        }
        const auto stuck = [&] { return now - mob.progress_since > stuck_seconds; };
        const auto unstuck = [&] {
            mob.progress_at = pos;
            mob.progress_since = now;
        };

        // Handle returning / leashing
        // Going home with no player near (out past npc_sim_radius, where the
        // server doesn't move it): home at once, whole, not standing out in
        // the wastes until someone comes by (bug report 299's chases run far).
        if (mob.returning && !server_.npc_awake_at(pos)) {
            server_.respawn_npc(mob.entity, mob.home, info->state.yaw);
            mob.returning = false;
            mob.target = 0;
            mob.chase_target = 0;
            mob.goal = mob.home;
            mob.last_seen_damage_tick = 0;  // (respawn_npc's)
            continue;
        }
        if (mob.returning) {
            server_.heal_npc(mob.entity, arch.health * mob.worth * 0.15 * dt);  // (an alpha's twice its kind's)
            if (horiz_dist(pos, mob.home) <= 4.0) {
                mob.returning = false;
                mob.target = 0;
                server_.heal_npc(mob.entity, arch.health * mob.worth);
            } else {
                const Vec3 d{mob.home.x - pos.x, 0, mob.home.z - pos.z};
                input.yaw = float(std::atan2(-d.x, -d.z));
                input.forward = 127;
                input.buttons = MoveInput::sprint;
                server_.steer_npc(mob.entity, input);
                continue;
            }
        }

        // Check if damaged since last update
        if (info->last_damaged_tick != mob.last_seen_damage_tick && info->last_attacker != 0) {
            mob.last_seen_damage_tick = info->last_damaged_tick;
            mob.engaged_at = now;
            if (arch.behavior == CreatureBehavior::passive) {
                mob.flee_until = now + 8.0;
                mob.target = info->last_attacker;
            } else {
                // Its pack comes too, however far off the shot came from: when
                // it turns on someone, not at every hit (pack_pull_most).
                const bool turning = mob.target == 0;
                mob.target = info->last_attacker;
                if (arch.pack && turning) alert_pack(idx, info->last_attacker);
            }
        }
        // A companion's Taunt (docs/COMPANIONS.md, 3): on it while it lasts.
        if (const uint32_t taunter = server_.taunted_by(mob.entity);
            taunter != 0 && !mob.returning && server_.gate_open(mob.gate.get(), taunter)) {
            mob.target = taunter;
        }
        // A quest-only foe lets go of one no longer on its steps (admin report 348).
        if (mob.target != 0 && !server_.gate_open(mob.gate.get(), mob.target)) {
            mob.target = 0;
            mob.chase_target = 0;
        }

        // Crowd control (bug report 260: before, a creature read none of it,
        // and bit on through a stun or a flashbang). Dazed by a flashbang it
        // stops attacking and reels about; staggered (stunned, knocked down,
        // choked, a combo's third hit) it can't bite or begin a special, and
        // a wind-up under way is lost. Its target is kept: it's back on them
        // after.
        if (const GameServer::Impairment held = server_.impairment(mob.entity);
            blind_holds(held, arch.boss) > 0 || held.stunned > 0) {
            if (mob.pending != -1) {
                mob.pending = -1;
                mob.attack_pose_until = now;
            }
            if (blind_holds(held, arch.boss) > 0) {
                input.yaw = float(info->state.yaw + 1.5 * dt * std::sin(now * 2.5 + double(mob.entity)));
                input.forward = 50;
            }
            server_.steer_npc(mob.entity, input);
            continue;
        }

        // Fleeing (passive creatures)
        if (arch.behavior == CreatureBehavior::passive && now < mob.flee_until) {
            Vec3 away{1, 0, 0};
            if (const MoveState* att = server_.state_of(mob.target)) {
                away = {pos.x - att->position.x, 0, pos.z - att->position.z};
            }
            if (away.length() < 1e-3) away = {1, 0, 0};
            // Against a wall, off along it (a quarter turn more each time).
            if (stuck()) {
                mob.flee_turn += (mob.entity % 2 == 0 ? 1.0 : -1.0) * std::numbers::pi * 0.5;
                unstuck();
            }
            input.yaw = float(std::atan2(-away.x, -away.z) + mob.flee_turn);
            input.forward = 127;
            input.buttons = MoveInput::sprint;
            server_.steer_npc(mob.entity, input);
            continue;
        }

        // Leash check (from its lair's middle: its type's LeashRadius, out of
        // doors open_world_chase_leash at least, bug report 299).
        const double leash = std::max(arch.leash_radius, lair_states_[mob.lair].leash_floor);
        if (mob.target != 0 && horiz_dist(pos, lair_states_[mob.lair].center) > leash) {
            mob.returning = true;
            mob.target = 0;
            mob.chase_target = 0;
            mob.pending = -1;
            mob.next_special = 0;
            mob.pose = 0;
            server_.set_npc_pose(mob.entity, 0);
            server_.steer_npc(mob.entity, input);
            continue;
        }

        // Aggro scan for territorial / aggressive creatures
        if (mob.target == 0 && (arch.behavior == CreatureBehavior::aggressive || arch.behavior == CreatureBehavior::territorial)) {
            const double scan = arch.behavior == CreatureBehavior::aggressive ? arch.aggro_radius : std::min(12.0, arch.aggro_radius);
            double best = scan;
            for (const PlayerPos& p : players) {
                if (!server_.gate_open(mob.gate.get(), p.entity)) continue;  // (admin report 348)
                const double d = horiz_dist(pos, p.pos);
                // (A Beast Friend's: a creature up to their level leaves them be.)
                if (p.beast_friend >= creature_level(mob)) continue;
                if (d < best && d < scan * p.notice && d < p.notice_reach &&
                    !world_.raycast(pos + Vec3{0, arch.height * mob.size * 0.7, 0}, p.pos + Vec3{0, 1.2, 0})) {
                    best = d;
                    mob.target = p.entity;
                }
            }
            if (mob.target != 0 && arch.pack) alert_pack(idx, mob.target);
        }

        // Combat chase & melee
        if (mob.target != 0) {
            const MoveState* target_st = server_.state_of(mob.target);
            if (!target_st || !server_.alive(mob.target)) {
                mob.target = 0;
                mob.pending = -1;
                mob.next_special = 0;
                mob.returning = horiz_dist(pos, mob.home) > 12.0;
                server_.steer_npc(mob.entity, input);
                continue;
            }
            if (mob.pose == 1) {
                mob.pose = 0;
                server_.set_npc_pose(mob.entity, 0);
            }
            const Vec3 d{target_st->position.x - pos.x, 0, target_st->position.z - pos.z};
            const double dist = (target_st->position - pos).length();
            input.yaw = float(std::atan2(-d.x, -d.z));
            // Getting nowhere with them (chase_give_up_seconds, bug report
            // 299): not hurt, not at them, no closer. It gives up and goes
            // home, healing.
            if (mob.chase_target != mob.target) {
                mob.chase_target = mob.target;
                mob.chase_closest = dist;
                mob.engaged_at = now;
            } else if (dist < mob.chase_closest - 1.0) {
                mob.chase_closest = dist;
                mob.engaged_at = now;
            }
            if (now - mob.engaged_at > chase_give_up_seconds) {
                mob.target = 0;
                mob.chase_target = 0;
                mob.pending = -1;
                mob.next_special = 0;
                mob.returning = true;
                server_.steer_npc(mob.entity, input);
                continue;
            }
            // Attack slots (attack_slots, admin report 386): waiting for one,
            // it stays in the fight but keeps off, no bite, spit or special.
            if (!attack_slot(mob.entity, mob.target, arch.boss || mob.level > 0, now)) {
                const double hold = std::max(attack_slot_hold_creature, creature_reach(mob, arch) + 3.0);
                if (dist <= hold + 4.0) mob.engaged_at = now;  // (holding by them: not giving up)
                if (dist > hold + 2.0) {
                    input.forward = 127;
                    if (dist > hold + 8.0) input.buttons = MoveInput::sprint;  // (coming with the rest)
                } else if (dist < hold) {
                    input.forward = -80;
                }
                server_.steer_npc(mob.entity, input);
                continue;
            }
            // Its specials (and a spitter's spit): winding up, it stands.
            if (creature_special(mob, arch, pos, *target_st, dist, now)) {
                mob.engaged_at = now;
                mob.attacked_at = now;
                server_.steer_npc(mob.entity, input);
                continue;
            }
            // A spitter keeps its distance once in range (a third of its spit's
            // reach and on), closing to bite only when it can't see its target.
            const bool spitting = creature_spit_[mob.archetype].has_value() &&
                                  dist <= (plain_spit_.reach > 0 ? plain_spit_.reach : 30.0) * 0.6 &&
                                  dist > creature_reach(mob, arch) * 3.0 &&
                                  !world_.raycast(pos + Vec3{0, arch.height * mob.size * 0.7, 0},
                                                  target_st->position + Vec3{0, 1.0, 0});
            if (spitting) {
                mob.engaged_at = now;
                mob.attacked_at = now;
                server_.steer_npc(mob.entity, input);
                continue;
            }
            if (dist > creature_reach(mob, arch)) {
                input.forward = 127;
                input.buttons = MoveInput::sprint;
            } else {
                mob.engaged_at = now;  // (at them)
                mob.attacked_at = now;
                if (now >= mob.next_attack) {
                    mob.next_attack = now + arch.attack_cooldown;
                    mob.pose = 2;
                    mob.attack_pose_until = now + 0.45;
                    server_.set_npc_pose(mob.entity, 2);
                    server_.npc_melee(mob.entity, mob.target,
                                      arch.damage * creature_bite_factor(creature_level(mob)) * mob.damage_scale,
                                      DamageType::melee);
                }
            }
            server_.steer_npc(mob.entity, input);
            continue;
        }

        mob.flee_turn = 0;  // (not fleeing)
        // Idle / Wander / Herd. A goal it can't get on toward (a wall in
        // the way), given up: it waits there, then picks another.
        if (horiz_dist(pos, mob.goal) > 1.2 && stuck()) {
            mob.goal = pos;
            mob.wait_until = now + 1.0 + random_unit() * 2.0;
        }
        if (horiz_dist(pos, mob.goal) <= 1.2) {
            unstuck();  // (standing still isn't stuck)
            if (now >= mob.wait_until) {
                const Vec3 anchor = arch.behavior == CreatureBehavior::herd ? lair_states_[mob.lair].herd_anchor : mob.home;
                mob.goal = random_point_around(anchor, arch.behavior == CreatureBehavior::herd ? 10.0 : 14.0,
                                               mob.lair < lair_states_.size() ? lair_states_[mob.lair].floor
                                                                              : std::nullopt);
                mob.wait_until = now + 3.0 + random_unit() * 5.0;
                if (mob.pose == 1) {
                    mob.pose = 0;
                    server_.set_npc_pose(mob.entity, 0);
                }
            }
        } else {
            const Vec3 d{mob.goal.x - pos.x, 0, mob.goal.z - pos.z};
            input.yaw = float(std::atan2(-d.x, -d.z));
            input.forward = 105;
        }
        server_.steer_npc(mob.entity, input);
    }
}

void WorldPopulation::update_bandits(double now) {
    const double dt = std::clamp(now - last_update_, 0.0, 0.25);

    const std::vector<PlayerPos>& players = players_;
    // How long a hit (to it or its camp) keeps a bandit hitting back.
    constexpr double retaliate_seconds = 20.0;
    // Its campmates near `from` (the camp's whole spread and then some: a
    // sniper's shot at one is heard across the camp) turn on `attacker`.
    const auto alert_camp = [&](size_t camp, uint32_t self, Vec3 from, uint32_t attacker) {
        const double reach = std::max(30.0, camp_states_[camp].radius + 40.0);
        for (const size_t i : camp_states_[camp].mobs) {
            BanditMob& mate = bandits_[i];
            if (mate.entity == self || mate.dormant || mate.gone) continue;
            if (!server_.gate_open(mate.gate.get(), attacker)) continue;  // (not theirs: admin report 348)
            if (const auto mi = server_.npc_info(mate.entity);
                mi && mi->life == Life::alive && horiz_dist(mi->state.position, from) <= reach) {
                mate.retaliating_until = now + retaliate_seconds;
                if (mate.target == 0 && !mate.returning && mate.role != PackRole::none) {
                    // One with a part in the fight turns a moment later, its
                    // own (admin report 380: not the whole camp at once).
                    if (mate.pending_target == 0) {
                        mate.pending_target = attacker;
                        mate.pending_at = now + pack_role_alert_delay(mate.role, random_unit());
                    }
                } else if (mate.target == 0 || mate.returning) {
                    mate.target = attacker;
                    mate.lost_target_at = 0;
                    mate.returning = false;
                }
            }
        }
    };

    for (BanditMob& mob : bandits_) {
        if (mob.dormant) continue;
        const BanditArchetype& arch = spawns_.bandits[mob.archetype];
        const bool awake = camp_states_[mob.camp].awake;
        const auto info = server_.npc_info(mob.entity);
        if (!info) continue;

        if (info->life != Life::alive) {
            if (mob.dead_since < 0) {
                mob.dead_since = now;
                mob.target = 0;
                mob.pending_target = 0;
                mob.role_ready = 0;
                mob.returning = false;
                mob.brain.reset();
                // Killed (one sniper shot does it): the camp sees its dead.
                if (info->last_attacker != 0 && server_.alive(info->last_attacker)) {
                    alert_camp(mob.camp, mob.entity, info->state.position, info->last_attacker);
                }
            }
            // (A body stays while there's loot on it: bug report 231.)
            if (!mob.corpse_hidden && now - mob.dead_since >= corpse_visible_seconds &&
                !server_.npc_has_loot(mob.entity)) {
                server_.set_npc_hidden(mob.entity, true);
                mob.corpse_hidden = true;
            }
            if (awake && !camp_states_[mob.camp].temporary &&
                now - mob.dead_since >= arch.respawn_time * respawn_scale(camp_states_[mob.camp].center,
                                                                                  camp_states_[mob.camp].radius)) {
                const Vec3 spawn_pos = random_point_around(camp_states_[mob.camp].center, camp_states_[mob.camp].radius * 0.65,
                                                           camp_states_[mob.camp].floor);
                mob.home = spawn_pos;
                mob.patrol_goal = spawn_pos;
                mob.dead_since = -1;
                mob.corpse_hidden = false;
                mob.last_seen_damage_tick = info->last_damaged_tick;
                server_.respawn_npc(mob.entity, spawn_pos, random_unit() * 2.0 * std::numbers::pi);
            }
            continue;
        }
        if (!awake) continue;

        const Vec3 pos = info->state.position;
        MoveInput input;
        input.yaw = info->state.yaw;

        if (info->last_damaged_tick != mob.last_seen_damage_tick && info->last_attacker != 0) {
            mob.last_seen_damage_tick = info->last_damaged_tick;
            mob.target = info->last_attacker;
            mob.lost_target_at = 0;
            mob.engaged_at = now;
            mob.retaliating_until = now + retaliate_seconds;
            if (mob.returning) {
                mob.returning = false;  // (hit on the way home: it turns back)
            }
            alert_camp(mob.camp, mob.entity, pos, info->last_attacker);
        }
        // A campmate's call, answered once its delay is up (admin report
        // 380); one already fighting (hit, or it saw them first) has no need.
        if (mob.pending_target != 0) {
            if (mob.target != 0 && !mob.returning) {
                mob.pending_target = 0;
            } else if (now >= mob.pending_at) {
                if (server_.alive(mob.pending_target) && server_.gate_open(mob.gate.get(), mob.pending_target)) {
                    mob.target = mob.pending_target;
                    mob.lost_target_at = 0;
                    mob.returning = false;
                }
                mob.pending_target = 0;
            }
        }
        // A companion's Taunt (docs/COMPANIONS.md, 3): on it while it lasts.
        if (const uint32_t taunter = server_.taunted_by(mob.entity);
            taunter != 0 && !mob.returning && server_.gate_open(mob.gate.get(), taunter)) {
            mob.target = taunter;
            mob.lost_target_at = 0;
        }
        // A quest-only foe lets go of one no longer on its steps (admin report 348).
        if (mob.target != 0 && !server_.gate_open(mob.gate.get(), mob.target)) {
            mob.target = 0;
            mob.chase_target = 0;
        }

        if (mob.returning && !server_.npc_awake_at(pos)) {  // (as a creature's)
            server_.respawn_npc(mob.entity, mob.home, info->state.yaw);
            mob.returning = false;
            mob.target = 0;
            mob.chase_target = 0;
            mob.brain.reset();
            mob.patrol_goal = mob.home;
            mob.last_seen_damage_tick = 0;
            continue;
        }
        // (Its own health: a veteran's twice its kind's.)
        const double max_health = mob.max_health > 0 ? mob.max_health : arch.health;
        if (mob.returning) {
            server_.heal_npc(mob.entity, max_health * 0.2 * dt);
            if (horiz_dist(pos, mob.home) <= 4.0) {
                mob.returning = false;
                mob.target = 0;
                mob.brain.reset();
                server_.heal_npc(mob.entity, max_health);
            } else {
                const Vec3 d{mob.home.x - pos.x, 0, mob.home.z - pos.z};
                input.yaw = float(std::atan2(-d.x, -d.z));
                input.forward = 127;
                input.buttons = MoveInput::sprint;
                server_.steer_npc(mob.entity, input);
                continue;
            }
        }

        // Crowd control (bug report 260). Its stagger already stops its
        // shots (simulate_character); blinded, it can't see anyone.
        const GameServer::Impairment held = server_.impairment(mob.entity);
        const bool blinded = blind_holds(held, arch.boss) > 0;
        if (mob.target == 0 && !blinded) {
            double best = arch.aggro_radius;
            for (const PlayerPos& p : players) {
                if (!server_.gate_open(mob.gate.get(), p.entity)) continue;  // (admin report 348)
                const double d = horiz_dist(pos, p.pos);
                if (d < best && d < arch.aggro_radius * p.notice && d < p.notice_reach &&
                    !world_.raycast(pos + Vec3{0, 1.6, 0}, p.pos + Vec3{0, 1.2, 0})) {
                    best = d;
                    mob.target = p.entity;
                    mob.lost_target_at = 0;
                }
            }
            // A staggered start (admin report 386; the owner, 2026-12-31:
            // "do A and B"): the first of a camp to see someone goes for
            // them at once; while it's on them, a campmate seeing them too
            // (a quest-only foe's, its gate just open, among them) answers
            // its call as it would a campmate hit (pack_role_alert_delay).
            if (const uint32_t seen = mob.target; seen != 0) {
                CampState& camp = camp_states_[mob.camp];
                bool first_on_them = false;
                if (const auto sp = camp.spotter.find(seen); sp != camp.spotter.end() && sp->second != mob.entity) {
                    if (const auto it = by_entity_.find(sp->second); it != by_entity_.end() && it->second.first) {
                        const BanditMob& first = bandits_[it->second.second];
                        const auto first_info = server_.npc_info(first.entity);
                        first_on_them = first_info && first_info->life == Life::alive && !first.returning &&
                                        (first.target == seen || first.pending_target == seen);
                    }
                }
                if (first_on_them && mob.role != PackRole::none) {
                    mob.target = 0;
                    if (mob.pending_target == 0) {
                        mob.pending_target = seen;
                        mob.pending_at = now + pack_role_alert_delay(mob.role, random_unit());
                    }
                } else if (!first_on_them) {
                    camp.spotter[seen] = mob.entity;
                }
            }
        }

        // Past the leash it goes home, unless it's hitting back: then it holds
        // at the leash's edge (up to 15 m past it) and fights from there. Its
        // leash: its type's LeashRadius, out of doors open_world_chase_leash
        // at least (bug report 299).
        const Vec3 camp_center = camp_states_[mob.camp].center;
        const double from_camp = horiz_dist(pos, camp_center);
        const double leash = std::max(arch.leash_radius, camp_states_[mob.camp].leash_floor);
        const bool retaliating = mob.target != 0 && now < mob.retaliating_until;
        if (from_camp > leash + (retaliating ? 15.0 : 0.0)) {
            mob.returning = true;
            mob.target = 0;
            mob.chase_target = 0;
            mob.brain.reset();
            server_.steer_npc(mob.entity, input);
            continue;
        }

        if (mob.target != 0) {
            const MoveState* target_st = server_.state_of(mob.target);
            if (!target_st || !server_.alive(mob.target)) {
                mob.target = 0;
                mob.brain.reset();
                mob.returning = horiz_dist(pos, mob.home) > 12.0;
                server_.steer_npc(mob.entity, input);
                continue;
            }
            // (Hitting back at a sniper: as far as a gun carries and more.)
            const double apart = horiz_dist(pos, target_st->position);
            if (apart > (now < mob.retaliating_until ? mob_lose_target_hit : mob_lose_target)) {
                mob.target = 0;
                mob.brain.reset();
                mob.returning = horiz_dist(pos, mob.home) > 12.0;
                server_.steer_npc(mob.entity, input);
                continue;
            }
            if (blinded) {
                // Blinded (a flashbang's): it can't see to aim, so no shots
                // or specials, and its lock on them is gone (its reaction
                // time again after); it stumbles where it stands.
                mob.brain.reset();
                mob.lost_target_at = 0;
                input.yaw = float(info->state.yaw + 1.5 * dt * std::sin(now * 2.5 + double(mob.entity)));
                input.forward = 40;
                server_.steer_npc(mob.entity, input);
                continue;
            }
            const bool los = !world_.raycast(pos + Vec3{0, 1.6, 0}, target_st->position + Vec3{0, 1.2, 0});
            // Getting nowhere with them (chase_give_up_seconds, bug report
            // 299): not hurt, not shooting at them, no closer.
            const double shoots_to = retaliating ? std::max(arch.skill.fire_range, std::min(120.0, apart + 5.0))
                                                 : arch.skill.fire_range;
            if (mob.chase_target != mob.target) {
                mob.chase_target = mob.target;
                mob.chase_closest = apart;
                mob.engaged_at = now;
            } else if (apart < mob.chase_closest - 1.0) {
                mob.chase_closest = apart;
                mob.engaged_at = now;
            }
            if (los && apart <= shoots_to) mob.engaged_at = now, mob.attacked_at = now;
            // Attack slots (attack_slots, admin report 386): waiting for one,
            // it stays in the fight (no giving up) but holds off, in cover,
            // without a shot or a special.
            const bool slotted = attack_slot(mob.entity, mob.target, arch.boss, now);
            if (now - mob.engaged_at > chase_give_up_seconds) {
                mob.target = 0;
                mob.chase_target = 0;
                mob.brain.reset();
                mob.returning = true;
                server_.steer_npc(mob.entity, input);
                continue;
            }
            if (los) {
                mob.lost_target_at = 0;
            } else {
                if (mob.lost_target_at <= 0) mob.lost_target_at = now;
                if (now - mob.lost_target_at > 8.0) {
                    mob.target = 0;
                    mob.brain.reset();
                    mob.returning = horiz_dist(pos, mob.home) > 12.0;
                    server_.steer_npc(mob.entity, input);
                    continue;
                }
            }
            CharacterStats stats;
            stats.max_health = max_health;
            // Hitting back, it shoots from as far as its target is (to 120 m;
            // its aim error spreads the shots the further it is). As its part
            // in its camp's fight has it (admin report 380).
            BotSkill skill = mob.role == PackRole::none ? arch.skill : mob.skill;
            if (retaliating) {
                skill.fire_range = std::max(skill.fire_range,
                                            std::min(120.0, (target_st->position - pos).length() + 5.0));
            }
            if (!slotted) {
                skill.hold_range = std::min(0.9 * skill.fire_range, std::max(skill.hold_range, attack_slot_hold_gun));
                skill.hold_needs_sight = true;
                skill.cover = 1.0;
                skill.sidestep = std::min(skill.sidestep, 0.5);
            }
            if (slotted && los && held.stunned <= 0) bandit_special(mob, (target_st->position - pos).length(), now);
            mob.brain.route_budget = mob_route_budget;
            // (At a player's own body: a Jawa's chest is lower than a human's.)
            const BodySize* target_body = server_.body_of(mob.target);
            input = mob.brain.step_combat(info->state, info->health / std::max(1.0, info->max_health), mob.loadout,
                                          stats, mob.target, target_st->position, target_st->velocity, world_, nav_,
                                          skill, now, rng_, target_body != nullptr ? *target_body : human_body);
            if (!slotted) input.buttons &= uint8_t(~(MoveInput::fire | MoveInput::secondary));
            // At the leash's edge: no further out (it keeps aiming and firing).
            if (from_camp > leash - 3.0) {
                const double s = std::sin(double(input.yaw)), c = std::cos(double(input.yaw));
                const Vec3 fwd{-s, 0, -c}, right{c, 0, -s};
                Vec3 move = fwd * (input.forward / 127.0) + right * (input.right / 127.0);
                Vec3 out{pos.x - camp_center.x, 0, pos.z - camp_center.z};
                if (out.length() > 1e-3) {
                    out = out * (1.0 / out.length());
                    const double outward = move.dot(out);
                    if (outward > 0) move = move - out * outward;
                    if (from_camp > leash) move = move - out * 0.5;  // (past it: back in)
                }
                input.forward = int8_t(std::lround(std::clamp(move.dot(fwd), -1.0, 1.0) * 127.0));
                input.right = int8_t(std::lround(std::clamp(move.dot(right), -1.0, 1.0) * 127.0));
            }
            server_.steer_npc(mob.entity, input);
            continue;
        }

        // Guard / Patrol inside camp
        if (horiz_dist(pos, mob.patrol_goal) <= 1.2) {
            if (now >= mob.wait_until) {
                mob.patrol_goal = random_point_around(camp_states_[mob.camp].center, camp_states_[mob.camp].radius * 0.7,
                                                         camp_states_[mob.camp].floor);
                mob.wait_until = now + 4.0 + random_unit() * 6.0;
            }
        } else {
            const Vec3 d{mob.patrol_goal.x - pos.x, 0, mob.patrol_goal.z - pos.z};
            input.yaw = float(std::atan2(-d.x, -d.z));
            input.forward = 95;
        }
        server_.steer_npc(mob.entity, input);
    }
}

std::vector<uint32_t> WorldPopulation::mob_entities() const {
    std::vector<uint32_t> ids;
    ids.reserve(creatures_.size() + bandits_.size());
    for (const CreatureMob& m : creatures_) {
        if (!m.gone) ids.push_back(m.entity);
    }
    for (const BanditMob& m : bandits_) {
        if (!m.gone) ids.push_back(m.entity);
    }
    return ids;
}

std::vector<uint32_t> WorldPopulation::spawn_mark(const std::string& name, Vec3 center, int tier, int guards,
                                                  std::string_view faction) {
    std::vector<uint32_t> out;
    // The toughest bandits (or the faction's troopers) up to its tier (the
    // weakest there are, if none is).
    std::vector<size_t> fit;
    int best = -1;
    for (size_t i = 0; i < spawns_.bandits.size(); ++i) {
        if (spawns_.bandits[i].faction == faction && spawns_.bandits[i].tier <= tier) best = std::max(best, spawns_.bandits[i].tier);
    }
    if (best < 0) {
        for (const BanditArchetype& b : spawns_.bandits) {
            if (b.faction == faction) best = best < 0 ? b.tier : std::min(best, b.tier);
        }
    }
    for (size_t i = 0; i < spawns_.bandits.size(); ++i) {
        if (spawns_.bandits[i].faction == faction && spawns_.bandits[i].tier == best) fit.push_back(i);
    }
    if (fit.empty()) return out;
    center = world_.clamp(center);
    center.y = world_.terrain().height_at(center.x, center.z);
    const size_t camp = camp_states_.size();
    camp_states_.push_back({center, 12.0, true});
    camp_states_.back().leash_floor = chase_leash_;
    for (int m = 0; m <= guards; ++m) {
        const size_t arch_idx = fit[size_t(random_unit() * double(fit.size())) % fit.size()];
        const BanditArchetype& arch = spawns_.bandits[arch_idx];
        const auto lit = look_indices_.find(arch.template_path);
        GameServer::NpcCombatSpec spec;
        spec.actor_kind = 3;
        // The mark himself is tougher than his gang, more so the higher the tier.
        spec.max_health = m == 0 ? arch.health * (1.5 + 0.25 * tier) : arch.health;
        spec.taken = arch.taken;
        spec.level = arch.level;
        spec.hit_radius = 0.45;
        spec.hit_height = 1.8;
        spec.walk_speed = 4.2;
        spec.run_speed = 6.5;
        spec.loadout = build_bandit_loadout(arch);
        if (const WeaponDef* w = weapon_in_slot(spec.loadout, primary_slot)) {
            spec.weapon_model = w->model;
            spec.anim_set = w->anim_set;
        }
        const Vec3 pos = m == 0 ? center : random_point_around(center, 8.0);
        const uint32_t entity = server_.add_combat_npc(m == 0 && !name.empty() ? name : arch.name, pos,
                                                       random_unit() * 2.0 * std::numbers::pi,
                                                       lit != look_indices_.end() ? lit->second : 0, spec,
                                                       uint16_t(random_unit() * 99.0) + 1);
        BanditMob mob;
        mob.entity = entity;
        mob.archetype = arch_idx;
        mob.camp = camp;
        mob.home = pos;
        mob.patrol_goal = pos;
        mob.wait_until = random_unit() * 3.0;
        mob.loadout = std::move(spec.loadout);
        mob.brain.aim_phase = random_unit() * 100.0;
        camp_states_[camp].mobs.push_back(bandits_.size());
        by_entity_[entity] = {true, bandits_.size()};
        bandits_.push_back(std::move(mob));
        out.push_back(entity);
    }
    return out;
}

uint32_t WorldPopulation::spawn_quarry(const std::string& name, Vec3 center, int level) {
    level = std::clamp(level, 1, 100);
    // Of the planet's wild kinds (one with a lair, not a boss; any kind if
    // there are none), the toughest up to its level (the weakest there is,
    // if none is).
    std::vector<size_t> kinds;
    for (size_t i = 0; i < spawns_.creatures.size(); ++i) {
        const CreatureArchetype& c = spawns_.creatures[i];
        const bool wild = std::any_of(spawns_.lairs.begin(), spawns_.lairs.end(),
                                      [&](const LairSpawn& l) { return l.type_id == c.id; });
        if (wild && !c.boss) kinds.push_back(i);
    }
    if (kinds.empty()) {
        for (size_t i = 0; i < spawns_.creatures.size(); ++i) kinds.push_back(i);
    }
    int best = -1;
    for (const size_t i : kinds) {
        if (spawns_.creatures[i].level <= level) best = std::max(best, spawns_.creatures[i].level);
    }
    if (best < 0) {
        for (const size_t i : kinds) best = best < 0 ? spawns_.creatures[i].level : std::min(best, spawns_.creatures[i].level);
    }
    std::vector<size_t> fit;
    for (const size_t i : kinds) {
        if (spawns_.creatures[i].level == best) fit.push_back(i);
    }
    if (fit.empty()) return 0;
    // Of those, the one its name picks (FNV-1a), so the same quarry comes back
    // as the same beast each time it's spawned again (a relog, a battle, a
    // restart: bug report 325, Nightstalker a Bull Ronto, then a Canyon Krayt
    // Dragon, then a Bull Ronto again), and different quarries still differ.
    uint32_t pick = 2166136261u;
    for (const char ch : name) pick = (pick ^ uint8_t(ch)) * 16777619u;
    const size_t arch_idx = fit[pick % fit.size()];
    const CreatureArchetype& arch = spawns_.creatures[arch_idx];
    center = world_.clamp(center);
    center.y = world_.terrain().height_at(center.x, center.z);
    lair_states_.push_back({center, 20.0, true, center, 3.0 + random_unit() * 5.0});
    lair_states_.back().leash_floor = chase_leash_;
    const auto lit = look_indices_.find(arch.template_path);
    GameServer::NpcCombatSpec spec;
    spec.actor_kind = 2;
    spec.passive = arch.behavior == CreatureBehavior::passive;
    // An elite of its level (bug report 170): its kind grown to that level, then tougher.
    const double grow = level_growth(arch.level, level);
    spec.max_health = arch.health * grow * quarry_elite_health;
    spec.taken = arch.taken;
    spec.level = level;
    spec.hit_radius = arch.radius;
    spec.hit_height = arch.height;
    spec.hit_length = arch.length;
    spec.hit_lift = creature_hover_lift(arch.hover, arch.height);
    spec.walk_speed = arch.walk_speed;
    spec.run_speed = arch.run_speed;
    // A boss: bigger, the smaller its kind (bug report 172).
    const double size = boss_growth(arch);
    grow_spec(spec, size);
    const uint32_t entity = server_.add_combat_npc(std::format("{} the {}", name, arch.name), center,
                                                   random_unit() * 2.0 * std::numbers::pi,
                                                   lit != look_indices_.end() ? lit->second : 0, spec,
                                                   uint16_t(random_unit() * 99.0) + 1);
    server_.set_npc_scale(entity, size);
    CreatureMob mob;
    mob.entity = entity;
    mob.archetype = arch_idx;
    mob.lair = lair_states_.size() - 1;
    mob.home = center;
    mob.goal = center;
    mob.wait_until = random_unit() * 4.0;
    mob.level = level;
    mob.damage_scale = grow * quarry_elite_damage;
    mob.xp_scale = grow * quarry_elite_xp;
    mob.size = size;
    lair_states_.back().mobs.push_back(creatures_.size());
    by_entity_[entity] = {false, creatures_.size()};
    creatures_.push_back(mob);
    return entity;
}

std::vector<uint32_t> WorldPopulation::spawn_ambush(const std::string& type_id, int count, Vec3 center,
                                                    uint32_t target, bool on_spot) {
    std::vector<uint32_t> out;
    count = std::clamp(count, 1, 30);
    center = world_.clamp(center);
    // Indoors (a cave's or a building's rooms: the terrain, or a floor, over
    // the player: Nym's caves, his palace's arena), they come from round the
    // room, on its floor and in sight, 4-10 m off: 15 m out would be in the
    // rock, or on the hillside over it.
    // A building's top floor too (the Nightsister Stronghold's upstairs): on
    // a floor well over the terrain, with none over it.
    const double terrain_y = world_.terrain().height_at(center.x, center.z);
    const bool indoors = center.y < terrain_y - 3.0 ||
                         world_.floor_between(center.x, center.z, center.y + 2.5, center.y + 60.0) ||
                         (center.y > terrain_y + 2.0 &&
                          std::abs(world_.ground_at(center.x, center.z, center.y + 1.0, 0.5).height - center.y) < 0.5);
    // Each from a different side, out of the open ground round the player.
    const auto around = [&] {
        if (on_spot) return random_point_around(center, 0.5, indoors ? std::optional<double>(center.y) : std::nullopt);
        if (indoors) {
            const Vec3 eye{0, 1.2, 0};
            for (int attempt = 0; attempt < 16; ++attempt) {
                const double angle = random_unit() * 2.0 * std::numbers::pi;
                const double distance = 4.0 + random_unit() * 6.0;
                Vec3 at{center.x + std::cos(angle) * distance, center.y, center.z + std::sin(angle) * distance};
                at.y = world_.ground_at(at.x, at.z, center.y + 1.0, 0.5).height;
                if (std::abs(at.y - center.y) > 1.5) continue;  // (off the floor: a drop, a wall's top)
                if (world_.walk_blocked(center + eye, at + eye)) continue;
                return at;
            }
            return random_point_around(center, 1.0, center.y);
        }
        const double angle = random_unit() * 2.0 * std::numbers::pi;
        const double distance = 15.0 + random_unit() * 7.0;
        Vec3 at = world_.clamp({center.x + std::cos(angle) * distance, center.y, center.z + std::sin(angle) * distance});
        return random_point_around(at, 1.5);
    };
    size_t arch_idx = 0;
    if (const CreatureArchetype* arch = find_creature_type(type_id, arch_idx)) {
        lair_states_.push_back({center, 30.0, true, center, 3.0});
        // (An encounter's, or one indoors: its type's leash alone.)
        lair_states_.back().leash_floor = on_spot || indoors ? 0.0 : chase_leash_;
        const auto lit = look_indices_.find(arch->template_path);
        for (int i = 0; i < count; ++i) {
            GameServer::NpcCombatSpec spec;
            spec.actor_kind = 2;
            spec.passive = arch->behavior == CreatureBehavior::passive;
            spec.max_health = arch->health;
            spec.taken = arch->taken;
            spec.level = arch->level;
            spec.hit_radius = arch->radius;
            spec.hit_height = arch->height;
            spec.hit_length = arch->length;
            spec.hit_lift = creature_hover_lift(arch->hover, arch->height);
            spec.walk_speed = arch->walk_speed;
            spec.run_speed = arch->run_speed;
            // A boss in a quest's ambush out of doors, bigger (bug report 172);
            // an encounter's (on_spot, in its rooms) or one indoors keeps its size.
            const double grow = !arch->boss || on_spot || indoors ? 1.0
                                : arch->miniboss                  ? miniboss_creature_growth(*arch)
                                                                  : boss_growth(*arch);
            grow_spec(spec, grow);
            spec.elite = arch->miniboss;
            const Vec3 pos = around();
            const uint32_t entity = server_.add_combat_npc(arch->name, pos, random_unit() * 2.0 * std::numbers::pi,
                                                           lit != look_indices_.end() ? lit->second : 0, spec,
                                                           uint16_t(random_unit() * 99.0) + 1);
            if (grow != 1.0) server_.set_npc_scale(entity, grow);
            CreatureMob mob;
            mob.entity = entity;
            mob.size = grow;
            mob.damage_scale = arch->miniboss ? miniboss_damage : 1.0;
            mob.archetype = arch_idx;
            mob.lair = lair_states_.size() - 1;
            mob.home = pos;
            mob.goal = pos;
            mob.target = target;
            lair_states_.back().mobs.push_back(creatures_.size());
            by_entity_[entity] = {false, creatures_.size()};
            creatures_.push_back(mob);
            out.push_back(entity);
        }
        return out;
    }
    if (const BanditArchetype* arch = find_bandit_type(type_id, arch_idx)) {
        camp_states_.push_back({center, 30.0, true});
        camp_states_.back().leash_floor = on_spot || indoors ? 0.0 : chase_leash_;
        const auto lit = look_indices_.find(arch->template_path);
        for (int i = 0; i < count; ++i) {
            GameServer::NpcCombatSpec spec;
            spec.actor_kind = 3;
            spec.max_health = arch->health;
            spec.taken = arch->taken;
            spec.level = arch->level;
            spec.surrenders = arch->surrenders;
            spec.hit_radius = 0.45;
            spec.hit_height = 1.8;
            spec.walk_speed = 4.2;
            spec.run_speed = 6.5;
            spec.loadout = build_bandit_loadout(*arch);
            if (const WeaponDef* w = weapon_in_slot(spec.loadout, primary_slot)) {
                spec.weapon_model = w->model;
                spec.anim_set = w->anim_set;
            }
            const double grow = arch->miniboss && !on_spot && !indoors ? miniboss_growth : 1.0;
            grow_spec(spec, grow);
            spec.elite = arch->miniboss;
            const Vec3 pos = around();
            const uint32_t entity = server_.add_combat_npc(arch->name, pos, random_unit() * 2.0 * std::numbers::pi,
                                                           lit != look_indices_.end() ? lit->second : 0, spec,
                                                           uint16_t(random_unit() * 99.0) + 1);
            if (grow != 1.0) server_.set_npc_scale(entity, grow);
            BanditMob mob;
            mob.entity = entity;
            mob.archetype = arch_idx;
            mob.camp = camp_states_.size() - 1;
            if (arch->miniboss) mob.role_special = spawns_.specials.resolve(miniboss_signature_gun);
            mob.home = pos;
            mob.patrol_goal = pos;
            mob.target = target;
            mob.loadout = std::move(spec.loadout);
            mob.brain.aim_phase = random_unit() * 100.0;
            camp_states_.back().mobs.push_back(bandits_.size());
            by_entity_[entity] = {true, bandits_.size()};
            bandits_.push_back(std::move(mob));
            out.push_back(entity);
        }
    }
    return out;
}

void WorldPopulation::retire_mark(const std::vector<uint32_t>& entities) {
    for (const uint32_t entity : entities) {
        const auto it = by_entity_.find(entity);
        if (it == by_entity_.end()) continue;
        if (!it->second.first) {
            // A quarry.
            CreatureMob& mob = creatures_[it->second.second];
            std::erase(lair_states_[mob.lair].mobs, it->second.second);
            mob.gone = true;
            mob.dormant = true;  // (never updated again)
            by_entity_.erase(it);
            server_.remove_npc(entity);
            continue;
        }
        BanditMob& mob = bandits_[it->second.second];
        std::erase(camp_states_[mob.camp].mobs, it->second.second);
        mob.gone = true;
        mob.dormant = true;  // (never updated again)
        by_entity_.erase(it);
        server_.remove_npc(entity);
    }
}

std::vector<BodyResource> WorldPopulation::body_of(uint32_t entity) const {
    const auto it = by_entity_.find(entity);
    if (it == by_entity_.end() || it->second.first) return {};
    return spawns_.creatures[creatures_[it->second.second].archetype].body;
}

int64_t WorldPopulation::xp_for(uint32_t entity) const {
    if (const auto den = lair_by_entity_.find(entity); den != lair_by_entity_.end()) {
        const LairState& lair = lair_states_[den->second];
        return lair.mobs.empty() ? 0 : spawns_.creatures[creatures_[lair.mobs.front()].archetype].xp_reward * lair_xp_factor;
    }
    const auto it = by_entity_.find(entity);
    if (it == by_entity_.end()) return 0;
    const auto [bandit, index] = it->second;
    if (bandit) return spawns_.bandits[bandits_[index].archetype].xp_reward * bandits_[index].worth;  // (a veteran's twice)
    const CreatureMob& mob = creatures_[index];
    const int64_t xp = spawns_.creatures[mob.archetype].xp_reward;
    // (A quarry's, an elite's: its kind's grown and times quarry_elite_xp; an alpha's twice.)
    return mob.xp_scale == 1.0 ? xp * mob.worth : int64_t(std::llround(double(xp) * mob.xp_scale / 5.0) * 5);
}

bool WorldPopulation::surrenders(uint32_t entity) const {
    const auto it = by_entity_.find(entity);
    return it != by_entity_.end() && it->second.first && spawns_.bandits[bandits_[it->second.second].archetype].surrenders;
}

std::string WorldPopulation::loot_table_for(uint32_t entity) const {
    const auto it = by_entity_.find(entity);
    if (it == by_entity_.end()) return {};
    const auto [bandit, index] = it->second;
    return bandit ? spawns_.bandits[bandits_[index].archetype].loot_table
                  : spawns_.creatures[creatures_[index].archetype].loot_table;
}

int WorldPopulation::bandit_level(uint32_t entity) const {
    const auto it = by_entity_.find(entity);
    if (it == by_entity_.end() || !it->second.first) return 0;
    return std::max(1, spawns_.bandits[bandits_[it->second.second].archetype].level);
}

int WorldPopulation::mob_level(uint32_t entity) const {
    const auto it = by_entity_.find(entity);
    if (it == by_entity_.end()) return 0;
    const auto [bandit, index] = it->second;
    return std::max(1, bandit ? spawns_.bandits[bandits_[index].archetype].level : creature_level(creatures_[index]));
}

int WorldPopulation::boss_level(uint32_t entity) const {
    const auto it = by_entity_.find(entity);
    if (it == by_entity_.end()) return 0;
    const auto [bandit, index] = it->second;
    if (bandit) {
        const BanditArchetype& b = spawns_.bandits[bandits_[index].archetype];
        return b.boss ? std::max(1, b.level) : 0;
    }
    const CreatureMob& mob = creatures_[index];
    const CreatureArchetype& c = spawns_.creatures[mob.archetype];
    if (mob.level > 0) return mob.level;  // a Ranger's quarry: a named elite (bug report 170)
    return c.boss ? std::max(1, c.level) : 0;
}

double WorldPopulation::hit_damage(uint32_t entity) const {
    const auto it = by_entity_.find(entity);
    if (it == by_entity_.end()) return 0;
    const auto [bandit, index] = it->second;
    if (bandit) {
        const WeaponDef* w = weapon_in_slot(bandits_[index].loadout, primary_slot);
        return w != nullptr ? w->damage : 0;
    }
    return spawns_.creatures[creatures_[index].archetype].damage * creatures_[index].damage_scale;
}

bool WorldPopulation::miniboss(uint32_t entity) const {
    const auto it = by_entity_.find(entity);
    if (it == by_entity_.end()) return false;
    const auto [bandit, index] = it->second;
    return bandit ? spawns_.bandits[bandits_[index].archetype].miniboss
                  : creatures_[index].level == 0 && spawns_.creatures[creatures_[index].archetype].miniboss;
}

int WorldPopulation::force_user_level(uint32_t entity) const {
    const auto it = by_entity_.find(entity);
    if (it == by_entity_.end() || !it->second.first) return 0;
    const BanditArchetype& b = spawns_.bandits[bandits_[it->second.second].archetype];
    const bool force = std::any_of(b.specials.begin(), b.specials.end(), [](const std::string& s) {
        return s.starts_with("force") || s.starts_with("mindblast");
    });
    return force ? std::max(1, b.level) : 0;
}

KillTags WorldPopulation::kill_tags(uint32_t entity) const {
    if (const auto den = lair_by_entity_.find(entity); den != lair_by_entity_.end()) {
        const LairState& lair = lair_states_[den->second];
        if (lair.mobs.empty()) return {};
        return {lair_target(spawns_.creatures[creatures_[lair.mobs.front()].archetype].id), "", false, true};
    }
    const auto it = by_entity_.find(entity);
    if (it == by_entity_.end()) return {};
    const auto [bandit, index] = it->second;
    // Where it lives (a lair's or camp's; an ambush's or mark's lives nowhere).
    if (!bandit) {
        const CreatureMob& mob = creatures_[index];
        KillTags tags{spawns_.creatures[mob.archetype].id, "", false};
        if (const LairState& lair = lair_states_[mob.lair]; !lair.temporary) {
            tags.home = lair.center;
            tags.home_radius = lair.radius;
        }
        tags.worth = mob.worth;  // (an alpha counts as two: admin report 383)
        return tags;
    }
    const BanditMob& mob = bandits_[index];
    const BanditArchetype& type = spawns_.bandits[mob.archetype];
    KillTags tags{type.id, type.gang, true};
    if (const CampState& camp = camp_states_[mob.camp]; !camp.temporary) {
        tags.home = camp.center;
        tags.home_radius = camp.radius;
    }
    tags.worth = mob.worth;  // (a veteran counts as two: admin report 380)
    return tags;
}

int WorldPopulation::worth_of(uint32_t entity) const {
    const auto it = by_entity_.find(entity);
    if (it == by_entity_.end()) return 1;
    return it->second.first ? bandits_[it->second.second].worth : creatures_[it->second.second].worth;
}

PackRole WorldPopulation::bandit_role(uint32_t entity) const {
    const auto it = by_entity_.find(entity);
    return it != by_entity_.end() && it->second.first ? bandits_[it->second.second].role : PackRole::none;
}

std::string WorldPopulation::bandit_weapon(uint32_t entity) const {
    const auto it = by_entity_.find(entity);
    if (it == by_entity_.end() || !it->second.first) return {};
    const WeaponDef* w = weapon_in_slot(bandits_[it->second.second].loadout, primary_slot);
    return w != nullptr ? w->name : std::string();
}

uint32_t WorldPopulation::bandit_target(uint32_t entity) const {
    const auto it = by_entity_.find(entity);
    return it != by_entity_.end() && it->second.first ? bandits_[it->second.second].target : 0;
}

} // namespace swbfo::core
