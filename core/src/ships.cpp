#include "swbfo/core/ships.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>
#include <numbers>
#include <sstream>
#include <utility>

#include "swbfo/core/conquest.h"
#include "swbfo/core/nav.h"
#include "swbfo/core/structures.h"
#include "swbfo/core/world.h"

namespace swbfo::core {

namespace {

// An improvement's share scaled by a grade: x over 1 for "more is better",
// under 1 for "less is better" (heat, reload).
double scale_more(double x, double g) { return x > 1 ? 1 + (x - 1) * g : x; }
double scale_less(double x, double g) { return x < 1 ? 1 - (1 - x) * g : x; }

bool owned(std::span<const ItemInstance> items, uint64_t id, const ItemInstance** out = nullptr) {
    if (id == 0) return false;
    for (const ItemInstance& inst : items) {
        if (inst.id == id) {
            if (out != nullptr) *out = &inst;
            return true;
        }
    }
    return false;
}

void combine(ShipMods& into, const ShipMods& part) {
    into.damage *= part.damage;
    into.fire_rate *= part.fire_rate;
    into.heat *= part.heat;
    into.ordnance_damage *= part.ordnance_damage;
    into.ordnance_reload *= part.ordnance_reload;
    into.rounds += part.rounds;
    into.speed *= part.speed;
    into.turn *= part.turn;
    into.boost *= part.boost;
    into.energy *= part.energy;
    into.hull *= part.hull;
    into.shield = std::max(into.shield, part.shield);
    into.shield_recharge *= part.shield_recharge;
    into.turret_damage *= part.turret_damage;
    into.turret_fire_rate *= part.turret_fire_rate;
    into.turret_heat *= part.turret_heat;
    into.cannons = into.cannons || part.cannons;
    into.ordnance = into.ordnance || part.ordnance;
}

// A ship gun's fire rate and heat from its parts (bug report 213): a part's
// heat divides the stock gun's shots from cold, whatever its fire rate, as an
// item's HeatMult divides a converted gun's clip (heat 1.15: 87% as many),
// and however cooled it fires at most max_heat_shots_gain times the stock
// gun's shots from cold before it overheats. (Scaling the net heat, as
// 0d1449d did, a slower part cooled more between shots and fired more from
// cold than stock, by how much differing ship to ship.) A gun that never
// overheats firing non-stop has its heat scaled whole; the stock part
// leaves the gun as Battlefront II has it.
void tune_ship_gun(WeaponDef& gun, double fire_rate, double heat) {
    const double stock_shots = heat_shots_exact(gun);
    gun.heat_shots_cap = stock_shots > 0 ? stock_shots * max_heat_shots_gain : 0;
    if (fire_rate == 1 && heat == 1) return;
    gun.shot_delay /= std::max(0.1, fire_rate);
    if (stock_shots > 0) {
        const double shots = std::max(1.0, std::round(stock_shots / std::max(0.01, heat)));
        gun.heat_per_shot = heat_for_shots(gun, std::min(shots, gun.heat_shots_cap));
    } else {
        gun.heat_per_shot = scaled_heat_per_shot(gun, heat, true);
    }
    enforce_heat_cap(gun);
}

std::string clean_name(std::string_view name, int slot) {
    std::string out;
    for (char c : name) {
        if (c != '|' && c != '\n' && c != '\r' && c != ',' && c != '=') out += c;
    }
    while (!out.empty() && out.front() == ' ') out.erase(out.begin());
    while (!out.empty() && out.back() == ' ') out.pop_back();
    if (out.size() > 20) out.resize(20);
    // Unnamed: blank (admin report 279: its chassis names it, ship_loadout_names).
    // "Ship N" was the slot's old default, kept in saves made before.
    if (out == std::format("Ship {}", slot + 1)) out.clear();
    return out;
}

} // namespace

double ship_part_grade_scale(ItemGrade grade) {
    switch (grade) {
    case ItemGrade::flawed: return 0.5;
    case ItemGrade::standard: return 1.0;
    case ItemGrade::fine: return 1.25;
    case ItemGrade::exceptional: return 1.5;
    case ItemGrade::legendary: return 1.75;
    }
    return 1.0;
}

bool move_ship_part_tier(ItemInstance& item) {
    static constexpr std::array<std::string_view, 7> parts{"ship_weapon_cannon", "ship_ordnance_launcher",
                                                           "ship_engine",        "ship_booster",
                                                           "ship_shield",        "ship_armor",
                                                           "ship_turret_guns"};
    static constexpr std::array<int, 4> tier_mark{0, 2, 5, 7};
    const std::string_view id = item.def_id;
    if (id.size() < 4 || id.substr(id.size() - 4, 3) != "_mk") return false;
    const int tier = id.back() - '1';
    if (tier < 0 || tier >= int(tier_mark.size())) return false;
    const std::string_view base = id.substr(0, id.size() - 4);
    if (std::find(parts.begin(), parts.end(), base) == parts.end()) return false;
    item.def_id = std::string(base);
    item.mark = tier_mark[size_t(tier)];
    return true;
}

ShipMods ship_part_mark_mods(ShipMods m, std::string_view slot, int mark) {
    const double s = mark_scale(mark);
    const auto gain = [s](double& x) { x = 1 + (x - 1) * s; };
    // Only the slot's own stats (the rest stand at stock, 1, and a loadout
    // multiplies its parts': an engine's mark is no cannon's). Power, as a
    // weapon's damage and worn gear's health, times the mark's; handling,
    // its gain over stock times the mark's (a ship twice as fast would fly
    // off its maps). Fire rate, heat, reload and rounds are sidegrade
    // stats: no mark changes them.
    if (slot == "weapon") {
        m.damage *= s;
    } else if (slot == "ordnance") {
        m.ordnance_damage *= s;
    } else if (slot == "turret") {
        m.turret_damage *= s;
    } else if (slot == "armor") {
        m.hull *= s;
    } else if (slot == "shield") {
        m.shield *= s;  // capacity and recharge, as a Deflector Shield's
        m.shield_recharge *= s;
    } else if (slot == "engine") {
        gain(m.speed);
        gain(m.turn);
    } else if (slot == "booster") {
        gain(m.boost);
        gain(m.energy);
    }
    return m;
}

ShipMods ship_part_mods(const ItemDef& def, const ItemInstance& inst) {
    ShipMods m = ship_part_mark_mods(def.ship, def.slot, inst.mark);
    const double g = ship_part_grade_scale(def.grade ? *def.grade : inst.grade);
    m.damage = scale_more(m.damage, g);
    m.fire_rate = scale_more(m.fire_rate, g);
    m.heat = scale_less(m.heat, g);
    m.ordnance_damage = scale_more(m.ordnance_damage, g);
    m.ordnance_reload = scale_less(m.ordnance_reload, g);
    if (m.rounds > 0) m.rounds = int(std::lround(m.rounds * g));
    m.speed = scale_more(m.speed, g);
    m.turn = scale_more(m.turn, g);
    m.boost = scale_more(m.boost, g);
    m.energy = scale_more(m.energy, g);
    m.hull = scale_more(m.hull, g);
    m.shield = std::clamp(m.shield * g, 0.0, 1.0);
    m.shield_recharge = scale_more(m.shield_recharge, g);
    m.turret_damage = scale_more(m.turret_damage, g);
    m.turret_fire_rate = scale_more(m.turret_fire_rate, g);
    m.turret_heat = scale_less(m.turret_heat, g);
    // Built with Reinforced Hulls (its "hull" field: the damage a speeder
    // takes, 0.9): an Armor part gives that much more hull.
    if (def.slot == "armor") {
        if (const std::string hull = item_json_field(inst.color_json, "hull"); !hull.empty()) {
            try {
                m.hull /= std::clamp(std::stod(hull), 0.5, 1.0);
            } catch (const std::exception&) {
            }
        }
    }
    return m;
}

ShipMods stock_ship_mods() {
    ShipMods m;
    m.cannons = m.ordnance = true;
    return m;
}

std::optional<ShipSpec> resolve_ship(const ShipLoadout& loadout, std::span<const ItemInstance> items,
                                     const ItemCatalog& catalog) {
    const ItemInstance* chassis_inst = nullptr;
    if (!owned(items, loadout.chassis_id, &chassis_inst)) return std::nullopt;
    const ItemDef* chassis = catalog.find(chassis_inst->def_id);
    if (chassis == nullptr || chassis->kind != ItemKind::ship_chassis) return std::nullopt;
    ShipSpec spec;
    spec.slot = loadout.slot_index;
    spec.name = loadout.name;
    spec.vehicle = chassis->vehicle;
    spec.faction = chassis->faction;
    spec.role = chassis->ship_role;
    for (const std::string_view slot : ship_part_slots) {
        const auto it = loadout.part_ids.find(std::string(slot));
        const ItemInstance* inst = nullptr;
        if (it == loadout.part_ids.end() || !owned(items, it->second, &inst)) continue;
        const ItemDef* def = catalog.find(inst->def_id);
        if (def == nullptr || def->kind != ItemKind::ship_part || def->slot != slot) continue;
        combine(spec.mods, ship_part_mods(*def, *inst));
    }
    spec.mods = quantize_ship_mods(spec.mods);
    return spec;
}

std::vector<ShipSpec> resolve_ships(std::span<const ShipLoadout> loadouts, std::span<const ItemInstance> items,
                                    const ItemCatalog& catalog) {
    std::vector<ShipSpec> out;
    const std::vector<std::string> names = ship_loadout_names(loadouts, items, catalog);
    for (size_t i = 0; i < loadouts.size(); ++i) {
        if (auto spec = resolve_ship(loadouts[i], items, catalog)) {
            spec->name = names[i];
            out.push_back(std::move(*spec));
        }
    }
    return out;
}

std::string ship_chassis_label(std::string_view chassis_name) {
    constexpr std::string_view suffix = " Chassis";
    if (chassis_name.size() > suffix.size() && chassis_name.ends_with(suffix)) {
        chassis_name.remove_suffix(suffix.size());
    }
    return std::string(chassis_name);
}

std::vector<std::string> ship_loadout_names(std::span<const ShipLoadout> loadouts, std::span<const ItemInstance> items,
                                            const ItemCatalog& catalog) {
    std::vector<std::string> out(loadouts.size());
    std::vector<size_t> order(loadouts.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(),
                     [&](size_t a, size_t b) { return loadouts[a].slot_index < loadouts[b].slot_index; });
    // The player's names first: taken wherever they are.
    std::vector<std::string> taken;
    for (size_t i : order) {
        out[i] = clean_name(loadouts[i].name, loadouts[i].slot_index);
        if (!out[i].empty()) taken.push_back(out[i]);
    }
    const auto is_taken = [&](const std::string& n) { return std::find(taken.begin(), taken.end(), n) != taken.end(); };
    // The rest by their chassis, in slot order: a name already taken gets
    // the lowest free number from 2 ("Vulture Droid", "Vulture Droid 2").
    // Empty slots are all just "Empty Ship" (nothing to tell apart).
    for (size_t i : order) {
        if (!out[i].empty()) continue;
        std::string base;
        const ItemInstance* inst = nullptr;
        if (owned(items, loadouts[i].chassis_id, &inst)) {
            const ItemDef* def = catalog.find(inst->def_id);
            if (def != nullptr && def->kind == ItemKind::ship_chassis) base = ship_chassis_label(def->display_name);
        }
        if (base.empty()) {
            out[i] = "Empty Ship";
            continue;
        }
        std::string name = base;
        for (int n = 2; is_taken(name); ++n) name = std::format("{} {}", base, n);
        taken.push_back(name);
        out[i] = std::move(name);
    }
    return out;
}

ShipLoadout clean_ship_loadout(const ShipLoadout& loadout, std::span<const ItemInstance> items,
                               const ItemCatalog& catalog) {
    ShipLoadout out;
    out.slot_index = std::clamp(loadout.slot_index, 0, ship_loadout_count - 1);
    out.name = clean_name(loadout.name, out.slot_index);
    const ItemInstance* inst = nullptr;
    if (owned(items, loadout.chassis_id, &inst)) {
        if (const ItemDef* def = catalog.find(inst->def_id); def != nullptr && def->kind == ItemKind::ship_chassis) {
            out.chassis_id = loadout.chassis_id;
        }
    }
    for (const auto& [slot, id] : loadout.part_ids) {
        if (!owned(items, id, &inst)) continue;
        const ItemDef* def = catalog.find(inst->def_id);
        if (def != nullptr && def->kind == ItemKind::ship_part && def->slot == slot) out.part_ids[slot] = id;
    }
    return out;
}

bool item_in_ship_loadouts(std::span<const ShipLoadout> loadouts, uint64_t item_id) {
    if (item_id == 0) return false;
    for (const ShipLoadout& lo : loadouts) {
        if (lo.chassis_id == item_id) return true;
        for (const auto& [slot, id] : lo.part_ids) {
            if (id == item_id) return true;
        }
    }
    return false;
}

std::string encode_ship_loadouts(std::span<const ShipLoadout> loadouts) {
    std::string out;
    for (const ShipLoadout& lo : loadouts) {
        out += std::format("{}|{}|{}|", lo.slot_index, clean_name(lo.name, lo.slot_index), lo.chassis_id);
        bool first = true;
        for (const auto& [slot, id] : lo.part_ids) {
            if (id == 0) continue;
            out += std::format("{}{}={}", first ? "" : ",", slot, id);
            first = false;
        }
        out += '\n';
    }
    return out;
}

std::vector<ShipLoadout> decode_ship_loadouts(std::string_view text) {
    std::vector<ShipLoadout> out;
    std::istringstream lines{std::string(text)};
    std::string line;
    while (std::getline(lines, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::vector<std::string> fields;
        std::string field;
        std::istringstream parts(line);
        while (std::getline(parts, field, '|')) fields.push_back(field);
        if (fields.size() < 3) continue;
        ShipLoadout lo;
        try {
            lo.slot_index = std::stoi(fields[0]);
            lo.chassis_id = std::stoull(fields[2]);
        } catch (const std::exception&) {
            continue;
        }
        if (lo.slot_index < 0 || lo.slot_index >= ship_loadout_count) continue;
        lo.name = clean_name(fields[1], lo.slot_index);
        if (fields.size() > 3) {
            std::istringstream entries(fields[3]);
            std::string entry;
            while (std::getline(entries, entry, ',')) {
                const size_t eq = entry.find('=');
                if (eq == std::string::npos) continue;
                try {
                    lo.part_ids[entry.substr(0, eq)] = std::stoull(entry.substr(eq + 1));
                } catch (const std::exception&) {
                }
            }
        }
        std::erase_if(out, [&](const ShipLoadout& o) { return o.slot_index == lo.slot_index; });
        out.push_back(std::move(lo));
    }
    std::sort(out.begin(), out.end(),
              [](const ShipLoadout& a, const ShipLoadout& b) { return a.slot_index < b.slot_index; });
    return out;
}

std::array<uint16_t, ship_mods_packed> pack_ship_mods(const ShipMods& m) {
    const auto q = [](double v) { return uint16_t(std::clamp(std::lround(v * 4096.0), 0L, 65535L)); };
    return {q(m.damage),  q(m.fire_rate), q(m.heat),   q(m.ordnance_damage), q(m.ordnance_reload),
            uint16_t(std::clamp(m.rounds, 0, 255) | (m.cannons ? 0x100 : 0) | (m.ordnance ? 0x200 : 0)),
            q(m.speed),   q(m.turn),      q(m.boost),  q(m.energy),          q(m.hull),
            q(m.shield),  q(m.shield_recharge), q(m.turret_damage), q(m.turret_fire_rate), q(m.turret_heat)};
}

ShipMods unpack_ship_mods(const std::array<uint16_t, ship_mods_packed>& p) {
    const auto d = [](uint16_t v) { return double(v) / 4096.0; };
    ShipMods m;
    m.damage = d(p[0]);
    m.fire_rate = d(p[1]);
    m.heat = d(p[2]);
    m.ordnance_damage = d(p[3]);
    m.ordnance_reload = d(p[4]);
    m.rounds = p[5] & 0xff;
    m.cannons = (p[5] & 0x100) != 0;
    m.ordnance = (p[5] & 0x200) != 0;
    m.speed = d(p[6]);
    m.turn = d(p[7]);
    m.boost = d(p[8]);
    m.energy = d(p[9]);
    m.hull = d(p[10]);
    m.shield = d(p[11]);
    m.shield_recharge = d(p[12]);
    m.turret_damage = d(p[13]);
    m.turret_fire_rate = d(p[14]);
    m.turret_heat = d(p[15]);
    return m;
}

ShipLooks ship_looks(const ShipMods& m) {
    // A part's gain at Mk V (mark_scale 1.5), Standard: the second tier's
    // threshold, less a little for the sent modifiers' rounding.
    constexpr double mk5 = 1.5, eps = 2.0 / 4096;
    ShipLooks l;
    l.engine = m.speed >= 1 + 0.045 * mk5 - eps ? 2 : 1;
    l.booster = m.boost >= 1 + 0.075 * mk5 - eps ? 2 : 1;
    if (!m.cannons) {
        l.cannon = 0;
    } else {
        l.cannon = m.fire_rate < 1 - eps ? 2 : m.fire_rate > 1 + eps ? 3 : 1;
        const double base = l.cannon == 2 ? 1.15 : l.cannon == 3 ? 0.85 : 1.0;
        l.high_cannon = m.damage / base >= mk5 - eps;
    }
    l.ordnance = m.ordnance;
    return l;
}

VehicleClass derive_ship_class(const VehicleClass& base, const ShipMods& m) {
    VehicleClass c = base;
    c.max_health = base.max_health * m.hull;
    // A faster engine lifts its top speed, never its least (bug report 46):
    // a slower one may bring that down with it.
    c.min_speed = base.min_speed * std::min(1.0, m.speed);
    c.max_speed = base.max_speed * m.speed;
    c.forward_speed = base.forward_speed * m.speed;
    c.boost_speed = std::max(c.max_speed, base.boost_speed * m.speed * m.boost);
    c.energy_restore = base.energy_restore * m.energy;
    c.turn_rate = base.turn_rate * m.turn;
    c.pitch_rate = base.pitch_rate * m.turn;
    c.max_shield = c.max_health * m.shield;
    // Proposal: a full shield back in 10 s (its recharge part's multiplier
    // faster), 4 s after the last hit.
    c.shield_recharge = c.max_shield / 10.0 * m.shield_recharge;
    auto& guns = c.loadout.weapons[0];
    if (!m.cannons) {
        guns.reset();
    } else if (guns) {
        guns->damage *= m.damage;
        guns->explosion_damage *= m.damage;
        tune_ship_gun(*guns, m.fire_rate, m.heat);
    }
    auto& ordnance = c.loadout.weapons[1];
    if (!m.ordnance) {
        ordnance.reset();
    } else if (ordnance) {
        ordnance->damage *= m.ordnance_damage;
        ordnance->explosion_damage *= m.ordnance_damage;
        ordnance->reload_time *= m.ordnance_reload;
        if (ordnance->rounds_per_clip > 0) ordnance->rounds_per_clip += m.rounds;
    }
    // The gunner seats' guns: a turret part's (without one, the chassis's own).
    for (VehicleSeat& seat : c.seats) {
        for (auto& gun : seat.loadout.weapons) {
            if (!gun) continue;
            gun->damage *= m.turret_damage;
            gun->explosion_damage *= m.turret_damage;
            tune_ship_gun(*gun, m.turret_fire_rate, m.turret_heat);
        }
    }
    return c;
}

double ship_footprint(const VehicleClass& cls) {
    double r = 0;
    for (const double x : {cls.bounds_min.x, cls.bounds_max.x}) {
        for (const double z : {cls.bounds_min.z, cls.bounds_max.z}) r = std::max(r, std::hypot(x, z));
    }
    return r;
}

double ship_half_width(const VehicleClass& cls) { return std::max(std::abs(cls.bounds_min.x), std::abs(cls.bounds_max.x)); }
double ship_half_length(const VehicleClass& cls) { return std::max(std::abs(cls.bounds_min.z), std::abs(cls.bounds_max.z)); }

bool oversized_ship(const VehicleClass& cls) {
    // Battlefront's largest flyer, its Rebel gunship: 10.4 m across and
    // 11.9 m along from its middle.
    return galaxies_ship_class(cls.name) && (ship_half_width(cls) > 10.5 || ship_half_length(cls) > 12.0);
}

std::optional<Vec3> hangar_mouth_spot(const World& world, const ShipPad& pad, const VehicleClass& ship) {
    if (pad.post >= 0 || pad.team < 0) return std::nullopt;  // (on the ground: no hangar to leave)
    const double s = std::sin(pad.yaw), c = std::cos(pad.yaw);
    const Vec3 forward{-s, 0, -c};  // (a vehicle's forward: -z turned by its yaw)
    const double radius = std::max(ship_half_width(ship), 2.0);
    const double tall = std::max(ship.bounds_max.y - ship.bounds_min.y, 2.0);
    for (double along = 4; along <= summon_mouth_reach; along += 2) {
        const Vec3 p{pad.position.x + forward.x * along, pad.position.y, pad.position.z + forward.z * along};
        if (world.overlaps_walls(p, radius, tall, 0.45)) continue;
        if (world.floor_between(p.x, p.z, pad.position.y - 30, pad.position.y + 1)) continue;
        const double out = along + ship_half_length(ship) + 6;
        return Vec3{pad.position.x + forward.x * out, pad.position.y + ship.landed_height + 2,
                    pad.position.z + forward.z * out};
    }
    return std::nullopt;
}

bool ship_fits_pad(const VehicleClass& cls, const ShipPad& pad) {
    return ship_half_width(cls) <= pad.half_width + 1e-6 && ship_half_length(cls) <= pad.half_length + 1e-6;
}

namespace {

// The team a flyer spawn is for (its class's), or -1 if it isn't a flyer's.
int flyer_spawn_team(const Battlefield& field, const VehicleSpawn& spawn) {
    if (spawn.turret_team >= 0 || spawn.post < 0) return -1;
    for (int t = 0; t < 2; ++t) {
        const int v = spawn.vehicle[size_t(t)];
        if (v >= 0 && size_t(v) < field.vehicles.size() && field.vehicles[size_t(v)].kind == VehicleKind::flyer &&
            spawn.vehicle[size_t(1 - t)] < 0) {
            return t;
        }
    }
    return -1;
}

// A hangar's own frame: a ship's heading (`fwd`, as its spawns face) and
// across it (`right`), round the hangar's middle on its floor.
struct Frame {
    Vec3 mid;
    double floor = 0, yaw = 0;
    Vec3 fwd, right;
    Vec3 at(double across, double along) const {
        Vec3 p = mid + right * across + fwd * along;
        p.y = floor;
        return p;
    }
    double across(Vec3 p) const { return (p.x - mid.x) * right.x + (p.z - mid.z) * right.z; }
    double along(Vec3 p) const { return (p.x - mid.x) * fwd.x + (p.z - mid.z) * fwd.z; }
};

// A box in the frame: its middle (across, along) and half sizes.
struct Box {
    double x = 0, z = 0, hw = 0, hl = 0;
};

bool boxes_overlap(const Box& a, const Box& b) {
    return std::abs(a.x - b.x) < a.hw + b.hw + pad_margin && std::abs(a.z - b.z) < a.hl + b.hl + pad_margin;
}

// Whether a ship's box fits on the hangar floor there: level floor under its
// corners and edges, inside the hangar (its landing region), and no wall in
// it (circles of its half width along its length, a little over).
bool box_fits(const Battlefield& field, const World& world, const Frame& f, const Box& b) {
    for (const double sx : {-1.0, -0.5, 0.0, 0.5, 1.0}) {
        for (const double sz : {-1.0, -0.5, 0.0, 0.5, 1.0}) {
            const Vec3 p = f.at(b.x + sx * b.hw, b.z + sz * b.hl);
            if (std::abs(world.ground_at(p.x, p.z, f.floor + 1.0, 2.0).height - f.floor) > 1.0) return false;
            if (!field.landing_regions.empty() && !field.in_landing_region(p + Vec3{0, 1, 0})) return false;
        }
    }
    const double r = b.hw + 0.5;
    const int circles = std::max(1, int(std::ceil(2 * b.hl / std::max(1.0, r))));
    for (int k = 0; k <= circles; ++k) {
        const double z = b.z - b.hl + 2 * b.hl * k / circles;
        if (world.overlaps_walls(f.at(b.x, z) + Vec3{0, 0.3, 0}, r, 5.0, 0.6)) return false;
    }
    return true;
}

} // namespace

HangarPlan plan_hangars(const Battlefield& field, const World& world) {
    HangarPlan plan;
    plan.keep.assign(field.vehicle_spawns.size(), true);
    plan.position.resize(field.vehicle_spawns.size());
    for (size_t i = 0; i < field.vehicle_spawns.size(); ++i) plan.position[i] = field.vehicle_spawns[i].position;
    if (!field.has_fleet()) return plan;

    for (int team = 0; team < 2; ++team) {
        // (Orbital Assault: its hangar's spawns, aboard; the ground's flyers
        // stand where the map has them.)
        std::vector<size_t> spawns;
        for (size_t i = 0; i < field.vehicle_spawns.size(); ++i) {
            const VehicleSpawn& spawn = field.vehicle_spawns[i];
            if (flyer_spawn_team(field, spawn) != team) continue;
            if (!field.is_space() && !(size_t(spawn.post) < field.posts.size() && field.posts[size_t(spawn.post)].aboard)) {
                continue;
            }
            spawns.push_back(i);
        }
        if (spawns.empty()) continue;
        const auto cls_of = [&](size_t i) -> const VehicleClass& {
            return field.vehicles[size_t(field.vehicle_spawns[i].vehicle[size_t(team)])];
        };
        // Loaners: the first spawn of each class; the rest are freed.
        std::vector<size_t> loaners, freed;
        // Pads: the large one takes every ship in the battle, the small ones
        // the side's own but its transport. A pilot flies their own ship of
        // any side's for theirs (the battle knows every chassis), so the
        // large pad is where another side's that the small ones don't fit
        // lands. (Small pads for every side's ships too cost the tight
        // hangars half their pads: Yavin's Rebels 4 to 2.)
        Box large, small;
        for (size_t c = 0; c < field.vehicles.size(); ++c) {
            const VehicleClass& cls = field.vehicles[c];
            // (Galaxies' ships take the pads they fit and are put outside
            // where they fit none: Battlefront's alone size the pads.)
            if (cls.kind != VehicleKind::flyer || galaxies_ship_class(cls.name)) continue;
            large.hw = std::max(large.hw, ship_half_width(cls));
            large.hl = std::max(large.hl, ship_half_length(cls));
            const bool own = std::any_of(spawns.begin(), spawns.end(), [&](size_t i) {
                return field.vehicle_spawns[i].vehicle[size_t(team)] == int(c);
            });
            if (own && flyer_role(field, int(c)) != ship_roles[3]) {
                small.hw = std::max(small.hw, ship_half_width(cls));
                small.hl = std::max(small.hl, ship_half_length(cls));
            }
        }
        for (const size_t i : spawns) {
            const bool seen = std::any_of(loaners.begin(), loaners.end(), [&](size_t l) {
                return field.vehicle_spawns[l].vehicle[size_t(team)] == field.vehicle_spawns[i].vehicle[size_t(team)];
            });
            (seen ? freed : loaners).push_back(i);
        }
        if (small.hw <= 0) small = large;

        Frame f;
        for (const size_t i : spawns) {
            const Vec3 p = field.vehicle_spawns[i].position;
            f.mid = f.mid + p;
            f.floor += world.ground_at(p.x, p.z, p.y + 2.0, 3.0).height;
        }
        f.mid = f.mid * (1.0 / double(spawns.size()));
        f.floor /= double(spawns.size());
        f.yaw = field.vehicle_spawns[loaners.front()].yaw;
        f.fwd = Vec3{-std::sin(f.yaw), 0, -std::cos(f.yaw)};  // a game yaw of 0 faces -z
        f.right = Vec3{-f.fwd.z, 0, f.fwd.x};

        const auto loaner_box = [&](size_t i, Vec3 at) {
            return Box{f.across(at), f.along(at), ship_half_width(cls_of(i)), ship_half_length(cls_of(i))};
        };
        // Pads round the loaners (`taken`): the freed spots first, then one
        // large pad and small ones on a 2 m grid, nearest the middle first.
        // Spots on a 2 m grid round the middle, nearest first; and offsets on
        // a 1 m one, for drawing a loaner in from where it stood.
        std::vector<std::pair<double, double>> grid, near_grid;
        for (int a = -40; a <= 40; ++a) {
            for (int b = -40; b <= 40; ++b) {
                grid.push_back({a * 2.0, b * 2.0});
                near_grid.push_back({a * 1.0, b * 1.0});
            }
        }
        const auto by_distance = [](const auto& p, const auto& q) {
            return std::hypot(p.first, p.second) < std::hypot(q.first, q.second);
        };
        std::stable_sort(grid.begin(), grid.end(), by_distance);
        std::stable_sort(near_grid.begin(), near_grid.end(), by_distance);
        const auto place = [&](std::vector<Box> taken, std::optional<Box> big = std::nullopt) {
            std::vector<std::pair<Box, bool>> pads;  // (box, large)
            if (big) {
                pads.push_back({*big, true});
                taken.push_back(*big);
            }
            const auto try_add = [&](Box b, bool is_large) {
                if (int(pads.size()) >= max_pads_per_side) return false;
                if (std::any_of(taken.begin(), taken.end(), [&](const Box& t) { return boxes_overlap(t, b); })) return false;
                if (!box_fits(field, world, f, b)) return false;
                pads.push_back({b, is_large});
                taken.push_back(b);
                return true;
            };
            bool have_large = big.has_value();
            for (const size_t i : freed) {
                const Vec3 at = field.vehicle_spawns[i].position;
                if (!have_large) have_large = try_add(Box{f.across(at), f.along(at), large.hw, large.hl}, true);
                if (!have_large || pads.empty() || pads.back().first.x != f.across(at) || pads.back().first.z != f.along(at)) {
                    try_add(Box{f.across(at), f.along(at), small.hw, small.hl}, false);
                }
            }
            for (const auto& [x, z] : grid) {
                if (have_large) break;
                have_large = try_add(Box{x, z, large.hw, large.hl}, true);
            }
            for (const auto& [x, z] : grid) {
                if (int(pads.size()) >= max_pads_per_side) break;
                try_add(Box{x, z, small.hw, small.hl}, false);
            }
            return pads;
        };

        std::vector<Box> at_home;
        for (const size_t i : loaners) at_home.push_back(loaner_box(i, field.vehicle_spawns[i].position));
        auto pads = place(at_home);
        // How good a set of pads is: a large one first, then how many.
        const auto score = [](const std::vector<std::pair<Box, bool>>& set) {
            const bool any_large = std::any_of(set.begin(), set.end(), [](const auto& p) { return p.second; });
            return (any_large ? 100 : 0) + int(set.size());
        };
        // Too few, or none a transport fits: the hangar laid out afresh, the
        // large pad first where it fits nearest the middle, each loaner as
        // near where it stood as it fits, then the small pads round them.
        if (score(pads) < 100 + min_pads_per_side) {
            std::optional<Box> big;
            for (const auto& [x, z] : grid) {
                if (box_fits(field, world, f, Box{x, z, large.hw, large.hl})) {
                    big = Box{x, z, large.hw, large.hl};
                    break;
                }
            }
            std::vector<Box> moved;
            for (const size_t i : loaners) {
                if (!big) break;
                const Box home = loaner_box(i, field.vehicle_spawns[i].position);
                for (const auto& [dx, dz] : near_grid) {
                    const Box b{home.x + dx, home.z + dz, home.hw, home.hl};
                    if (boxes_overlap(b, *big) ||
                        std::any_of(moved.begin(), moved.end(), [&](const Box& m) { return boxes_overlap(m, b); })) {
                        continue;
                    }
                    if (box_fits(field, world, f, b)) {
                        moved.push_back(b);
                        break;
                    }
                }
            }
            if (big && moved.size() == loaners.size()) {
                auto packed = place(moved, big);
                if (score(packed) > score(pads)) {
                    pads = std::move(packed);
                    for (size_t k = 0; k < loaners.size(); ++k) {
                        Vec3 at = f.at(moved[k].x, moved[k].z);
                        at.y = field.vehicle_spawns[loaners[k]].position.y;
                        plan.position[loaners[k]] = at;
                    }
                }
            }
        }
        for (const size_t i : freed) plan.keep[i] = false;
        for (const auto& [b, is_large] : pads) {
            plan.pads.push_back({f.at(b.x, b.z), f.yaw, std::hypot(b.hw, b.hl), b.hw, b.hl, team});
        }
    }
    // Orbital Assault's pads on the ground (Battlefield::ground_pads): no
    // side's, but their post holder's (pad_at). A large one takes every ship
    // in the battle; a small one every ship but the transports.
    if (!field.ground_pads.empty()) {
        double large_hw = 0, large_hl = 0, small_hw = 0, small_hl = 0;
        for (size_t c = 0; c < field.vehicles.size(); ++c) {
            const VehicleClass& cls = field.vehicles[c];
            // (Battlefront's ships size the pads; a bigger Galaxies one
            // overhangs them: oversized_ship.)
            if (cls.kind != VehicleKind::flyer || galaxies_ship_class(cls.name)) continue;
            large_hw = std::max(large_hw, ship_half_width(cls));
            large_hl = std::max(large_hl, ship_half_length(cls));
            if (flyer_role(field, int(c)) != ship_roles[3]) {
                small_hw = std::max(small_hw, ship_half_width(cls));
                small_hl = std::max(small_hl, ship_half_length(cls));
            }
        }
        if (small_hw <= 0) small_hw = large_hw, small_hl = large_hl;
        for (const GroundPad& g : field.ground_pads) {
            ShipPad pad;
            pad.position = g.position;
            pad.position.y = world.terrain().height_at(g.position.x, g.position.z);
            pad.yaw = g.yaw;
            pad.half_width = g.large ? large_hw : small_hw;
            pad.half_length = g.large ? large_hl : small_hl;
            pad.radius = std::hypot(pad.half_width, pad.half_length);
            pad.post = g.post;
            plan.pads.push_back(pad);
        }
    }
    return plan;
}

namespace {

// Whether `p` is in a pad's box grown by `grow` (turned to its yaw).
bool in_pad(const ShipPad& pad, Vec3 p, double grow) {
    const Vec3 fwd{-std::sin(pad.yaw), 0, -std::cos(pad.yaw)};
    const double dx = p.x - pad.position.x, dz = p.z - pad.position.z;
    const double along = dx * fwd.x + dz * fwd.z, across = dx * -fwd.z + dz * fwd.x;
    return std::abs(along) <= pad.half_length + grow && std::abs(across) <= pad.half_width + grow;
}

} // namespace

bool pad_blocked(const ShipPad& pad, const VehicleClass& ship, Vec3 position) {
    if (std::abs(position.y - pad.position.y) > 8.0) return false;
    return in_pad(pad, position, 0.5 * std::min(ship_half_width(ship), ship_half_length(ship)));
}

bool ship_on_pad(const ShipPad& pad, const VehicleClass& ship, Vec3 position) {
    const double up = position.y - pad.position.y;
    return up > -2.0 && up < ship.landed_height + 4.0 && in_pad(pad, position, 0);
}

std::vector<VehicleClass> load_world_ships(const std::filesystem::path& dir) {
    std::vector<VehicleClass> out;
    for (const std::string_view name : world_ship_classes) {
        const std::string stem(name);
        const std::filesystem::path file = dir / stem / (stem + ".ini");
        if (!std::filesystem::exists(file)) break;
        out.push_back(load_vehicle_class(file));
    }
    return out;
}

bool galaxies_ship_class(std::string_view name) {
    return name.size() > galaxies_ship_prefix.size() &&
           std::equal(galaxies_ship_prefix.begin(), galaxies_ship_prefix.end(), name.begin(),
                      [](char a, char b) { return a == std::tolower(static_cast<unsigned char>(b)); });
}

bool veteran_ship_class(std::string_view name) {
    return name.size() > veteran_ship_prefix.size() &&
           std::equal(veteran_ship_prefix.begin(), veteran_ship_prefix.end(), name.begin(),
                      [](char a, char b) { return a == std::tolower(static_cast<unsigned char>(b)); });
}

std::vector<VehicleClass> load_galaxies_ships(const std::filesystem::path& game_vehicles_dir) {
    std::vector<std::filesystem::path> files;
    if (std::filesystem::is_directory(game_vehicles_dir)) {
        for (const auto& entry : std::filesystem::directory_iterator(game_vehicles_dir)) {
            const std::string file = entry.path().filename().string();
            if (entry.is_regular_file() && entry.path().extension() == ".ini" &&
                (galaxies_ship_class(file) || veteran_ship_class(file))) {
                files.push_back(entry.path());
            }
        }
    }
    std::sort(files.begin(), files.end());
    std::vector<VehicleClass> out;
    for (const auto& file : files) out.push_back(load_vehicle_class(file));
    return out;
}

std::filesystem::path galaxies_ships_dir(const std::filesystem::path& exported_vehicles_dir) {
    std::filesystem::path dir = exported_vehicles_dir;
    if (!dir.has_filename()) dir = dir.parent_path();  // (a trailing slash)
    return dir.parent_path().parent_path() / "vehicles";
}

bool starship_class(std::string_view name) {
    if (galaxies_ship_class(name) || veteran_ship_class(name)) return true;
    return std::any_of(world_ship_classes.begin(), world_ship_classes.end(), [&](std::string_view s) {
        return s.size() == name.size() && std::equal(s.begin(), s.end(), name.begin(), [](char a, char b) {
                   return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
               });
    });
}

double starship_min_speed(double battlefront_min_speed) {
    return std::min(battlefront_min_speed / 2, starship_min_speed_cap);
}

std::vector<VehicleClass> load_world_ground_vehicles(const std::filesystem::path& dir) {
    std::vector<VehicleClass> out;
    for (const std::string_view name : world_ground_classes) {
        const std::string stem(name);
        const std::filesystem::path file = dir / stem / (stem + ".ini");
        if (!std::filesystem::exists(file)) break;
        out.push_back(load_vehicle_class(file));
    }
    return out;
}

std::vector<VehicleClass> load_world_turrets(const std::filesystem::path& dir) {
    std::vector<VehicleClass> out;
    for (const std::string_view name : world_turret_classes) {
        const std::string stem(name);
        const std::filesystem::path file = dir / stem / (stem + ".ini");
        if (!std::filesystem::exists(file)) break;
        out.push_back(load_vehicle_class(file));
    }
    return out;
}

std::filesystem::path world_ships_dir(const std::filesystem::path& world_vehicles_dir) {
    std::filesystem::path dir = world_vehicles_dir;
    if (!dir.has_filename()) dir = dir.parent_path();  // (a trailing slash)
    return dir.parent_path() / "imported_assets" / "vehicles";
}

bool transport_class(const VehicleClass& cls) {
    return cls.name.find("gunship") != std::string::npos || cls.name.find("trooptrans") != std::string::npos ||
           cls.name.find("transport") != std::string::npos;
}

char pad_ground_fault(const World& world, const ShipPad& pad, double margin, double level, double slope,
                      double* height, bool floors) {
    const Vec3 c = pad.position;
    const double terrain = world.terrain().height_at(c.x, c.z);
    if (world.terrain().water_at(c.x, c.z).value_or(-1e9) > terrain + 0.3) return '~';
    // (A floor: the highest within pad_floor_rise over the terrain.)
    const World::Ground g = world.ground_at(c.x, c.z, terrain + (floors ? pad_floor_rise : 1.0), 0.45);
    if (g.water) return '~';
    if (g.on_floor && !floors) return 'f';
    if (g.height < -1e8 || g.normal.y < std::cos(slope * std::numbers::pi / 180)) return '^';
    if (world.floor_between(c.x, c.z, g.height + 0.5, g.height + 60)) return 'r';
    const double s = std::sin(pad.yaw), co = std::cos(pad.yaw);
    const double hw = pad.half_width + margin, hl = pad.half_length + margin;
    for (int i = -2; i <= 2; ++i) {
        for (int j = -2; j <= 2; ++j) {
            const double across = hw * i / 2.0, along = hl * j / 2.0;
            // (Along its yaw: forward is -z turned by yaw, as a vehicle's.)
            const double x = c.x + co * across - s * along;
            const double z = c.z - s * across - co * along;
            const World::Ground here = world.ground_at(x, z, g.height + 1.5, 0.45);
            if (here.water || world.terrain().water_at(x, z).value_or(-1e9) > here.height + 0.3) return '~';
            if (here.on_floor && !floors) return 'f';
            if (std::abs(here.height - g.height) > level) return '^';
            if (world.floor_between(x, z, here.height + 0.5, here.height + 60)) return 'r';
            if (world.overlaps_walls(Vec3{x, here.height, z}, 0.6, 2.5, 0.45)) return 'w';
        }
    }
    if (world.near_structure(Vec3{c.x, g.height, c.z}, std::hypot(hw, hl))) return 's';
    if (height != nullptr) *height = g.height;
    return 0;
}

void starport_pad_size(std::span<const VehicleClass> ships, bool large, double& half_width, double& half_length) {
    double large_w = 0, large_l = 0, small_w = 0, small_l = 0;
    for (const VehicleClass& cls : ships) {
        if (galaxies_ship_class(cls.name)) continue;  // (Battlefront's ships size the pads: oversized_ship)
        large_w = std::max(large_w, ship_half_width(cls));
        large_l = std::max(large_l, ship_half_length(cls));
        if (!transport_class(cls)) {
            small_w = std::max(small_w, ship_half_width(cls));
            small_l = std::max(small_l, ship_half_length(cls));
        }
    }
    if (small_w <= 0) small_w = large_w, small_l = large_l;
    half_width = (large ? large_w : small_w) + pad_margin;
    half_length = (large ? large_l : small_l) + pad_margin;
}

bool is_landing_pad(const StructureType& type) { return type.function == "landing_pad"; }

ShipPad structure_pad(const StructureType& type, Vec3 position, double yaw) {
    ShipPad pad;
    pad.position = place_point({position, yaw}, {(type.min_x + type.max_x) * 0.5, 0, (type.min_z + type.max_z) * 0.5});
    pad.position.y = position.y;
    pad.yaw = yaw;
    pad.half_width = (type.max_x - type.min_x) * 0.5;
    pad.half_length = (type.max_z - type.min_z) * 0.5;
    pad.radius = std::hypot(pad.half_width, pad.half_length);
    return pad;
}

namespace {

// Whether a pad's box is open ground (pad_ground_fault finds nothing).
bool open_pad_ground(const World& world, const ShipPad& pad, double margin, double level, double slope,
                     double& height) {
    return pad_ground_fault(world, pad, margin, level, slope, &height) == 0;
}

} // namespace

bool pad_walked_to(const NavGrid& grid, Vec3 from, const ShipPad& pad, size_t most) {
    return grid.walkable(pad.position) && grid.walks_to(from, pad.position, most);
}

std::vector<ShipPad> plan_starport_pads(const World& world, Vec3 starport, std::span<const VehicleClass> ships,
                                        int count, double reach) {
    std::vector<ShipPad> pads;
    if (ships.empty() || count <= 0) return pads;
    // Where soldiers walk (a bot's grid, out past the farthest spot looked
    // at: a pad no one walks to from the starport is no use to a pilot),
    // worked out as the routes go.
    Battlefield around;
    const double out = reach * 1.6 + 80;
    around.min_x = starport.x - out, around.max_x = starport.x + out;
    around.min_z = starport.z - out, around.max_z = starport.z + out;
    const NavGrid grid(world, around);
    // Spots no one walks to. A spot that walks to one of them (in the same
    // yard, on the same mesa) is no more walked to itself: told by a short
    // search, not more long ones (Dathomir's Trade Outpost has mesas' flat
    // tops in reach, a hundred spots on them).
    std::vector<Vec3> unwalked;
    const auto walked_to = [&](const ShipPad& spot) {
        std::vector<std::pair<double, Vec3>> near;
        for (const Vec3& p : unwalked) {
            const double apart = std::hypot(p.x - spot.position.x, p.z - spot.position.z);
            if (apart < 1.0 && std::abs(p.y - spot.position.y) < 2.0) return false;
            if (apart <= 150) near.emplace_back(apart, p);
        }
        std::sort(near.begin(), near.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        for (size_t i = 0; i < near.size() && i < 3; ++i) {
            if (grid.walks_to(spot.position, near[i].second, 20000)) return false;
        }
        // (A route to a pad in reach is a few thousand surfaces; one that
        // isn't sees all this many, twice.)
        if (pad_walked_to(grid, starport, spot, 100000)) return true;
        unwalked.push_back(spot.position);
        return false;
    };
    // The large pad's box fits every ship; the small ones', all but the transports.
    for (int k = 0; k < count; ++k) {
        ShipPad pad;
        starport_pad_size(ships, k == 0, pad.half_width, pad.half_length);
        pad.radius = std::hypot(pad.half_width, pad.half_length);
        bool placed = false;
        // Outward from the starport on rings 6 m apart, from just past its
        // walls; the nearest open spot clear of the pads placed already.
        // None: further out, on ground a little rougher (an outpost in
        // the hills or the jungle).
        for (int pass = 0; pass < 2 && !placed; ++pass) {
            const double level = pass == 0 ? 1.0 : 1.5, slope = pass == 0 ? 10.0 : 15.0;
            for (double r = 40; r <= reach * (pass == 0 ? 1.0 : 1.6) && !placed; r += 6) {
                const int steps = std::max(8, int(2 * std::numbers::pi * r / 6));
                for (int a = 0; a < steps && !placed; ++a) {
                    const double angle = a * (2 * std::numbers::pi / steps);
                    pad.position = Vec3{starport.x + std::cos(angle) * r, 0, starport.z + std::sin(angle) * r};
                    // Facing away from the starport (a ship takes off straight out).
                    pad.yaw = std::atan2(-(pad.position.x - starport.x), -(pad.position.z - starport.z));
                    const bool clear = std::all_of(pads.begin(), pads.end(), [&](const ShipPad& other) {
                        return std::hypot(other.position.x - pad.position.x, other.position.z - pad.position.z) >
                               other.radius + pad.radius + pad_margin;
                    });
                    double height = 0;
                    if (!clear || !open_pad_ground(world, pad, 1.0, level, slope, height)) continue;
                    pad.position.y = height;
                    if (!walked_to(pad)) continue;
                    pads.push_back(pad);
                    placed = true;
                }
            }
        }
    }
    return pads;
}

namespace {

// Whether two pads' boxes stay apart (separating axes: each box's own two).
bool pad_boxes_apart(const ShipPad& a, const ShipPad& b) {
    const auto axes = [](const ShipPad& p) {
        const double s = std::sin(p.yaw), c = std::cos(p.yaw);
        return std::array<std::array<double, 2>, 2>{{{c, -s}, {-s, -c}}};  // across, along
    };
    const double dx = b.position.x - a.position.x, dz = b.position.z - a.position.z;
    const auto aa = axes(a), bb = axes(b);
    const auto reach = [](const ShipPad& p, const std::array<std::array<double, 2>, 2>& own, const std::array<double, 2>& axis) {
        return p.half_width * std::abs(own[0][0] * axis[0] + own[0][1] * axis[1]) +
               p.half_length * std::abs(own[1][0] * axis[0] + own[1][1] * axis[1]);
    };
    for (const auto* set : {&aa, &bb}) {
        for (const auto& axis : *set) {
            if (std::abs(dx * axis[0] + dz * axis[1]) > reach(a, aa, axis) + reach(b, bb, axis)) return true;
        }
    }
    return false;
}

} // namespace

std::vector<ShipPad> suggest_starport_pads(const World& world, Vec3 starport, std::span<const VehicleClass> ships,
                                           int count, double reach) {
    std::vector<ShipPad> pads;
    if (ships.empty() || count <= 0) return pads;
    for (int k = 0; k < count; ++k) {
        ShipPad pad;
        starport_pad_size(ships, k == 0, pad.half_width, pad.half_length);
        pad.radius = std::hypot(pad.half_width, pad.half_length);
        bool placed = false;
        for (int pass = 0; pass < 2 && !placed; ++pass) {
            const double level = pass == 0 ? 1.0 : 1.5, slope = pass == 0 ? 10.0 : 15.0;
            for (double r = 30; r <= reach * (pass == 0 ? 1.0 : 1.6) && !placed; r += 3) {
                const int steps = std::max(8, int(2 * std::numbers::pi * r / 3));
                for (int a = 0; a < steps && !placed; ++a) {
                    const double angle = a * (2 * std::numbers::pi / steps);
                    pad.position = Vec3{starport.x + std::cos(angle) * r, 0, starport.z + std::sin(angle) * r};
                    pad.yaw = std::atan2(-(pad.position.x - starport.x), -(pad.position.z - starport.z));
                    if (!std::all_of(pads.begin(), pads.end(), [&](const ShipPad& other) { return pad_boxes_apart(pad, other); })) {
                        continue;
                    }
                    double height = 0;
                    if (pad_ground_fault(world, pad, 1.0, level, slope, &height, true) != 0) continue;
                    if (height - world.terrain().height_at(pad.position.x, pad.position.z) > pad_plaza_rise) continue;
                    pad.position.y = height;
                    pads.push_back(pad);
                    placed = true;
                }
            }
        }
    }
    return pads;
}

std::optional<size_t> pad_at(const HangarPlan& plan, Vec3 feet, int team, std::span<const PostState> posts) {
    std::optional<size_t> best;
    double best_d = 1e30;
    for (size_t i = 0; i < plan.pads.size(); ++i) {
        const ShipPad& pad = plan.pads[i];
        const int owner = pad.post < 0                     ? pad.team
                          : size_t(pad.post) < posts.size() ? int(posts[size_t(pad.post)].owner)
                                                            : -1;
        if (owner != team || std::abs(feet.y - pad.position.y) > 4.0 || !in_pad(pad, feet, 0)) continue;
        const double d = std::hypot(feet.x - pad.position.x, feet.z - pad.position.z);
        if (d < best_d) {
            best_d = d;
            best = i;
        }
    }
    return best;
}

std::optional<size_t> summon_pad_at(const HangarPlan& plan, Vec3 feet, int team, std::span<const PostState> posts) {
    std::optional<size_t> best;
    double best_d = 1e30;
    for (size_t i = 0; i < plan.pads.size(); ++i) {
        const ShipPad& pad = plan.pads[i];
        // (A hangar's or a starport's: anyone's. A ground pad: its holder's.)
        if (pad.post >= 0 && !(size_t(pad.post) < posts.size() && int(posts[size_t(pad.post)].owner) == team && team >= 0)) {
            continue;
        }
        if (std::abs(feet.y - pad.position.y) > 4.0 || !in_pad(pad, feet, 0)) continue;
        const double d = std::hypot(feet.x - pad.position.x, feet.z - pad.position.z);
        if (d < best_d) {
            best_d = d;
            best = i;
        }
    }
    return best;
}

std::string_view bot_ship_role(double roll) {
    if (roll < 0.40) return ship_roles[0];
    if (roll < 0.65) return ship_roles[1];
    if (roll < 0.90) return ship_roles[2];
    return ship_roles[3];
}

namespace {

// Bombs make a bomber (the TIE Bomber has a gunner's seat, too).
bool carries_bombs(const VehicleClass& cls) {
    const WeaponDef* second = weapon_in_slot(cls.loadout, 1);
    return second != nullptr && second->projectile == Projectile::grenade;
}

bool carries_troops(const VehicleClass& cls) {
    const std::string& n = cls.name;
    return cls.is_transport || cls.seats.size() >= 2 || n.find("gunship") != std::string::npos ||
           n.find("trooptrans") != std::string::npos || n.find("transport") != std::string::npos;
}

} // namespace

std::string_view flyer_role(const Battlefield& field, int vehicle_index) {
    if (vehicle_index < 0 || size_t(vehicle_index) >= field.vehicles.size()) return {};
    const VehicleClass& cls = field.vehicles[size_t(vehicle_index)];
    if (cls.kind != VehicleKind::flyer) return {};
    if (carries_bombs(cls)) return ship_roles[2];
    if (carries_troops(cls)) return ship_roles[3];
    // The fastest of a side's remaining flyers is its interceptor.
    for (const VehicleSpawn& s : field.vehicle_spawns) {
        for (int t = 0; t < 2; ++t) {
            if (s.vehicle[size_t(t)] != vehicle_index) continue;
            for (const VehicleSpawn& o : field.vehicle_spawns) {
                const int other = o.vehicle[size_t(t)];
                if (other < 0 || other == vehicle_index || size_t(other) >= field.vehicles.size()) continue;
                const VehicleClass& oc = field.vehicles[size_t(other)];
                if (oc.kind != VehicleKind::flyer || carries_bombs(oc) || carries_troops(oc)) continue;
                if (oc.max_speed > cls.max_speed) return ship_roles[0];
            }
            return ship_roles[1];
        }
    }
    return ship_roles[0];
}

std::optional<int> stock_ship_class(const Battlefield& field, int team, std::string_view role) {
    if (team < 0 || team > 1) return std::nullopt;
    std::optional<int> any;
    for (const VehicleSpawn& s : field.vehicle_spawns) {
        const int v = s.vehicle[size_t(team)];
        if (v < 0 || size_t(v) >= field.vehicles.size() || field.vehicles[size_t(v)].kind != VehicleKind::flyer) {
            continue;
        }
        if (flyer_role(field, v) == role) return v;
        if (!any) any = v;
    }
    return any;
}

std::optional<int> world_stock_ship_class(std::span<const VehicleClass> classes, int side, std::string_view role) {
    static constexpr std::array<std::string_view, 4> prefixes{"all_", "imp_", "rep_", "cis_"};
    if (side < 0 || size_t(side) >= prefixes.size()) return std::nullopt;
    std::vector<int> mine;
    for (size_t i = 0; i < classes.size(); ++i) {
        const VehicleClass& c = classes[i];
        if (c.kind != VehicleKind::flyer || !c.name.starts_with(prefixes[size_t(side)])) continue;
        if (std::find(world_ship_classes.begin(), world_ship_classes.end(), c.name) == world_ship_classes.end()) continue;
        mine.push_back(int(i));
    }
    if (mine.empty()) return std::nullopt;
    // Its role: bombs a bomber, troops a transport, the fastest of the rest
    // the interceptor, the others fighters.
    int fastest = -1;
    for (const int i : mine) {
        const VehicleClass& c = classes[size_t(i)];
        if (carries_bombs(c) || carries_troops(c)) continue;
        if (fastest < 0 || c.max_speed > classes[size_t(fastest)].max_speed) fastest = i;
    }
    const auto role_of = [&](int i) -> std::string_view {
        const VehicleClass& c = classes[size_t(i)];
        if (carries_bombs(c)) return ship_roles[2];
        if (carries_troops(c)) return ship_roles[3];
        int others = 0;  // (a lone one of the rest: a fighter)
        for (const int k : mine) others += !carries_bombs(classes[size_t(k)]) && !carries_troops(classes[size_t(k)]);
        return i == fastest && others > 1 ? ship_roles[1] : ship_roles[0];
    };
    for (const int i : mine) {
        if (role_of(i) == role) return i;
    }
    return mine.front();
}

} // namespace swbfo::core
