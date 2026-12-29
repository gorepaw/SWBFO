#include "swbfo/core/vehicle.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <numbers>
#include <sstream>
#include <stdexcept>

#include "swbfo/core/conquest.h"
#include "swbfo/core/ini.h"
#include "swbfo/core/ships.h"
#include "swbfo/core/world.h"

namespace swbfo::core {
namespace {

constexpr double degrees = std::numbers::pi / 180;

Vec3 read_vec3(const Ini::Section& s, const char* key, Vec3 fallback) {
    const auto text = s.get(key);
    if (!text) return fallback;
    std::istringstream in(*text);
    Vec3 v = fallback;
    in >> v.x >> v.y >> v.z;
    return v;
}

std::pair<double, double> read_pair(const Ini::Section& s, const char* key, std::pair<double, double> fallback) {
    const auto text = s.get(key);
    if (!text) return fallback;
    std::istringstream in(*text);
    double a = fallback.first, b = fallback.second;
    in >> a >> b;
    return {std::min(a, b), std::max(a, b)};
}

// A turret's name as a player reads it (bug report 221: a capital ship's
// ceiling gun showed as "Chaingun_roof"). The export names a class it hasn't a
// name for from the tail of its class (`tur_bldg_chaingun_roof` -> "Chaingun_roof",
// `imp_bldg_boxturret` -> "Boxturret"); one with a readable Label (a space in
// it: "Minigun Turret", "Geonosian Turret") keeps it. Else the first of these
// the class name has in it, so the faction's variants share one name.
std::string readable_turret_label(const std::string& name, const std::string& label) {
    if (label.find(' ') != std::string::npos) return label;
    static const std::array<std::pair<const char*, const char*>, 7> known{{
        {"chaingun", "Chaingun Turret"},
        {"beam", "Beam Turret"},
        {"recoilless", "Recoilless Cannon"},
        {"moncal_roundturret", "Mon Calamari Turret"},
        {"boxturret", "Box Turret"},
        {"frigateturret", "Frigate Turret"},
        {"shipturret", "Ship Turret"},
    }};
    std::string lower = name;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    for (const auto& [key, text] : known) {
        if (lower.find(key) != std::string::npos) return text;
    }
    return label;
}

double wrap_angle(double a) {
    a = std::fmod(a + std::numbers::pi, 2 * std::numbers::pi);
    if (a < 0) a += 2 * std::numbers::pi;
    return a - std::numbers::pi;
}

// The model faces +z; a vehicle at yaw 0 faces -z (as everything with a yaw
// does), so its model is turned by yaw + pi.
Vec3 to_local(Vec3 point, Vec3 position, double yaw) {
    const double t = -(yaw + std::numbers::pi);
    const double c = std::cos(t), s = std::sin(t);
    const Vec3 d = point - position;
    return {d.x * c + d.z * s, d.y, -d.x * s + d.z * c};
}

// The same for a vehicle tilted as it's drawn (a flyer's nose up `pitch`,
// banked `roll`: Godot's YXZ order, undone).
Vec3 to_local(Vec3 point, Vec3 position, double yaw, double pitch, double roll) {
    const Vec3 p = to_local(point, position, yaw);
    if (pitch == 0 && roll == 0) return p;
    const double cp = std::cos(pitch), sp = std::sin(pitch);
    const double y = p.y * cp - p.z * sp, z = p.y * sp + p.z * cp;
    const double cr = std::cos(roll), sr = std::sin(roll);
    return {p.x * cr + y * sr, -p.x * sr + y * cr, z};
}

} // namespace

double VehicleClass::radius() const {
    return std::max(0.3, std::min(bounds_max.x - bounds_min.x, bounds_max.z - bounds_min.z) / 2);
}

namespace {

bool same_key(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(uint8_t(x)) == std::tolower(uint8_t(y));
           });
}

// A class file built on another (docs/SHIPS.md Part 7: a Galaxies chassis on
// its base class): `Base = <class>` in its [vehicle] names the base's file,
// beside it (<class>.ini) or exported (../imported_assets/vehicles/<class>/
// <class>.ini). The base's [vehicle] with this one's keys over it (a key set
// here drops every value the base gave it, so a repeated key, a Thrust or a
// Contrail, is this file's alone); every other kind of section ([weapon],
// [seat], [damage], [chunk], [wheel]) the base's unless this file has any
// of that kind, or names that kind in its `Drop` (a list: "chunk damage",
// the base's wreck pieces and smoke, made for the base's model). The base's
// own file names (Model, DestroyedModel, a chunk's Model) are made whole, so
// they still find its files. A base may have a base of its own.
Ini merged_class_ini(const Ini& ini, const std::filesystem::path& path, int depth) {
    const Ini::Section* main = ini.section("vehicle");
    const auto base_name = main ? main->get("Base") : std::nullopt;
    if (!base_name || base_name->empty()) return ini;
    if (depth > 4) throw std::runtime_error(path.string() + ": Base nested too deeply");
    std::filesystem::path base_path = path.parent_path() / (*base_name + ".ini");
    if (!std::filesystem::exists(base_path)) {
        base_path = path.parent_path() / ".." / "imported_assets" / "vehicles" / *base_name / (*base_name + ".ini");
    }
    if (!std::filesystem::exists(base_path)) {
        throw std::runtime_error(path.string() + ": no base class " + *base_name);
    }
    const Ini base = merged_class_ini(Ini::load(base_path), base_path, depth + 1);
    const std::filesystem::path base_dir = base_path.parent_path();
    std::vector<std::string> dropped;
    {
        std::istringstream words(main->get("Drop").value_or(""));
        for (std::string word; words >> word;) dropped.push_back(word);
    }
    // (Relative to this file's folder, as its own names are read: a Clone
    // Wars veteran keeps its base's model.)
    const std::filesystem::path here = path.parent_path().lexically_normal();
    const auto whole = [&](std::pair<std::string, std::string>& kv) {
        if ((same_key(kv.first, "Model") || same_key(kv.first, "DestroyedModel")) && !kv.second.empty() &&
            std::filesystem::path(kv.second).is_relative()) {
            const std::filesystem::path file = (base_dir / kv.second).lexically_normal();
            const std::filesystem::path near = here.empty() ? file : file.lexically_relative(here);
            kv.second = (near.empty() ? file : near).generic_string();
        }
    };
    std::vector<Ini::Section> out;
    for (const Ini::Section& section : base.sections()) {
        if (same_key(section.name, "vehicle")) {
            Ini::Section merged = section;
            std::erase_if(merged.values, [&](const auto& kv) {
                return same_key(kv.first, "Base") || same_key(kv.first, "Drop") ||
                       std::any_of(main->values.begin(), main->values.end(),
                                   [&](const auto& mine) { return same_key(mine.first, kv.first); });
            });
            for (auto& kv : merged.values) whole(kv);
            for (const auto& kv : main->values) {
                if (!same_key(kv.first, "Base") && !same_key(kv.first, "Drop")) merged.values.push_back(kv);
            }
            out.push_back(std::move(merged));
            continue;
        }
        const bool replaced = std::any_of(ini.sections().begin(), ini.sections().end(),
                                          [&](const Ini::Section& mine) { return same_key(mine.name, section.name); });
        if (replaced || std::any_of(dropped.begin(), dropped.end(),
                                    [&](const std::string& d) { return same_key(d, section.name); })) {
            continue;
        }
        Ini::Section kept = section;
        for (auto& kv : kept.values) whole(kv);
        out.push_back(std::move(kept));
    }
    for (const Ini::Section& section : ini.sections()) {
        if (!same_key(section.name, "vehicle") && !section.name.empty()) out.push_back(section);
    }
    return Ini::from_sections(std::move(out));
}

VehicleClass parse_vehicle_class(const Ini& ini, const std::filesystem::path& path);

} // namespace

// A class's tier (docs/SHIPS.md Part 7): `TierFactor` scales its hull, its
// top and boosted speeds and its guns' damage (a Galaxies starter's 0.75, an
// upgraded ship's 1.1); its least speed, handling, boost energy and seats
// stay.
VehicleClass load_vehicle_class(const std::filesystem::path& path) {
    const Ini ini = merged_class_ini(Ini::load(path), path, 0);
    VehicleClass v = parse_vehicle_class(ini, path);
    const Ini::Section& s = *ini.section("vehicle");
    const double tier = s.number("TierFactor", 1.0);
    if (tier > 0 && tier != 1.0) {
        v.max_health *= tier;
        v.max_speed *= tier;
        v.forward_speed *= tier;
        v.boost_speed *= tier;
        v.min_speed = std::min(v.min_speed, v.max_speed);
        const auto scale = [&](Loadout& loadout) {
            for (auto& gun : loadout.weapons) {
                if (!gun) continue;
                gun->damage *= tier;
                gun->explosion_damage *= tier;
            }
        };
        scale(v.loadout);
        for (VehicleSeat& seat : v.seats) scale(seat.loadout);
    }
    return v;
}

namespace {

VehicleClass parse_vehicle_class(const Ini& ini, const std::filesystem::path& path) {
    const std::string where = path.string();
    const Ini::Section* main = ini.section("vehicle");
    if (main == nullptr) {
        throw std::runtime_error(where + ": no [vehicle] section");
    }
    const Ini::Section& s = *main;
    VehicleClass v;
    v.name = s.get("Name").value_or(path.stem().string());
    v.label = s.get("Label").value_or(v.name);
    v.model = path.parent_path() / s.get("Model").value_or(v.name + ".gltf");
    const std::string kind = s.get("Kind").value_or("hover");
    if (kind != "hover" && kind != "walker" && kind != "turret" && kind != "flyer") {
        throw std::runtime_error(where + ": Kind is hover, walker, turret or flyer, not " + kind);
    }
    v.kind = kind == "walker"   ? VehicleKind::walker
             : kind == "turret" ? VehicleKind::turret
             : kind == "flyer"  ? VehicleKind::flyer
                                : VehicleKind::hover;
    if (v.kind == VehicleKind::turret) v.label = readable_turret_label(v.name, v.label);
    v.max_health = std::max(1.0, s.number("MaxHealth", v.max_health));
    if (v.kind == VehicleKind::turret) {
        v.forward_speed = v.reverse_speed = v.strafe_speed = 0;
        v.turn_rate = s.number("MaxTurnSpeed", 2);
    } else if (v.kind == VehicleKind::flyer) {
        v.max_speed = v.forward_speed = s.number("MaxSpeed", v.max_speed);
        v.min_speed = std::min(v.max_speed, s.number("MinSpeed", v.min_speed));
        v.boost_speed = s.number("BoostSpeed", 0);
        v.acceleration = std::max(5.0, (v.max_speed - v.min_speed) / 2);  // ASSUMPTION: two seconds over its range
        v.boost_acceleration = std::max(v.acceleration, (v.boost_speed - v.max_speed) / 2);
        // A starship flies slower than Battlefront let it (bug report 46,
        // starship_min_speed); its acceleration stays as Battlefront's range gave it.
        if (starship_class(v.name)) v.min_speed = starship_min_speed(v.min_speed);
        v.turn_rate = s.number("TurnRate", 0.8);
        v.pitch_rate = s.number("PitchRate", v.pitch_rate);
        v.energy_restore = s.number("EnergyAutoRestore", v.energy_restore);
        v.energy_boost_drain = s.number("EnergyBoostDrain", v.energy_boost_drain);
        v.takeoff_height = s.number("TakeoffHeight", v.takeoff_height);
        v.takeoff_time = std::max(0.1, s.number("TakeoffTime", v.takeoff_time));
        v.landed_height = s.number("LandedHeight", v.landed_height);
        v.landing_speed = s.number("LandingSpeed", v.landing_speed);
    } else if (v.kind == VehicleKind::walker) {
        v.forward_speed = s.number("MaxSpeed", 5);
        v.reverse_speed = v.strafe_speed = s.number("MaxStrafeSpeed", 3);
        v.turn_rate = s.number("MaxTurnSpeed", 1.5);
        // ASSUMPTION: a walker gets to speed in about half a second.
        v.acceleration = v.deceleration = v.traction = v.forward_speed * 2;
        // Its run (the AT-ST's BoostSpeed), on energy.
        v.boost_speed = s.number("BoostSpeed", 0);
        v.boost_acceleration = std::min(s.number("BoostAcceleration", v.acceleration), v.acceleration * 2);
        v.energy_restore = s.number("EnergyAutoRestore", v.energy_restore);
        v.energy_boost_drain = s.number("EnergyBoostDrain", v.energy_boost_drain);
    } else {
        v.forward_speed = s.number("ForwardSpeed", v.forward_speed);
        v.reverse_speed = s.number("ReverseSpeed", v.reverse_speed);
        v.strafe_speed = s.number("StrafeSpeed", v.strafe_speed);
        v.boost_speed = s.number("BoostSpeed", 0);
        v.acceleration = s.number("Acceleration", v.acceleration);
        v.boost_acceleration = s.number("BoostAcceleration", v.acceleration);
        v.deceleration = s.number("Deceleration", v.deceleration);
        v.traction = s.number("Traction", v.traction);
        v.energy_restore = s.number("EnergyAutoRestore", v.energy_restore);
        v.energy_boost_drain = s.number("EnergyBoostDrain", v.energy_boost_drain);
        v.turn_rate = s.number("TurnRate", v.turn_rate);
        v.altitude = s.number("SetAltitude", v.altitude);
        v.gravity_scale = s.number("GravityScale", v.gravity_scale);
        v.follow_ground = s.number("FollowGround", 0) != 0;
    }
    if (const auto bounds = s.get("Bounds")) {
        std::istringstream in(*bounds);
        Vec3 lo, hi;
        if (in >> lo.x >> lo.y >> lo.z >> hi.x >> hi.y >> hi.z) {
            v.bounds_min = lo;
            v.bounds_max = {hi.x, std::max(hi.y, lo.y + 0.5), hi.z};
        }
    }
    if (v.kind == VehicleKind::flyer) {
        // Landed, on its lowest point: most starfighters give no
        // LandedHeight (and some too little), and sat on their middle sank
        // half into a hangar's deck.
        // (LandedBottom: its lowest point with its wings shut, where a
        // Galaxies ship's open ones reach lower: the B-wing's wing, open,
        // hangs 12 m under the cockpit and lies flat landed.)
        v.landed_height = std::max(v.landed_height, -s.number("LandedBottom", v.bounds_min.y));
        v.takeoff_height = std::max(v.takeoff_height, v.landed_height + 1.0);  // (it lifts before it flies)
    }
    // A walker steps over a third of its height (ASSUMPTION); a hover
    // vehicle glides over what's under its altitude and a bit.
    v.step_up = v.kind == VehicleKind::walker ? std::max(0.6, v.bounds_max.y / 3) : std::max(0.6, v.altitude + 0.4);
    v.wall_step = v.step_up;
    // Or as its file has it: Galaxies' speeders ride lower than they did
    // (bug report 77) and keep the step they had over the ground. Not
    // against walls: there the step from its own altitude keeps the walls
    // it's stopped by the ones it was (a wall low enough to be passed over
    // before, under its old altitude, now stops its lower hull).
    v.step_up = std::max(0.0, s.number("StepUp", v.step_up));
    v.eye = read_vec3(s, "EyePointOffset", v.eye);
    if (v.eye.y <= 0) {
        // None (an AT-ST's is zero): from high on its body, ahead of its
        // middle (ASSUMPTION: where a walker's head and guns are).
        v.eye = {0, v.bounds_max.y * 0.75, v.bounds_max.z * 0.5};
    }
    const auto [yaw_lo, yaw_hi] = read_pair(s, "YawLimits", {-15, 15});
    const auto [pitch_lo, pitch_hi] = read_pair(s, "PitchLimits", {-5, 5});
    v.yaw_min = yaw_lo * degrees, v.yaw_max = yaw_hi * degrees;
    v.pitch_min = pitch_lo * degrees, v.pitch_max = pitch_hi * degrees;
    // A turret hung from a ceiling (Battlefront II's tur_bldg_chaingun_roof,
    // the capital ships' ceiling guns): its body all high over its origin,
    // starting more than half its own height up, its mount at the top and
    // the gun hanging under it.
    const bool hung = v.kind == VehicleKind::turret && v.bounds_min.y > 0 &&
                      v.bounds_min.y > (v.bounds_max.y - v.bounds_min.y) / 2;
    if (hung) {
        // A hung gun's PitchLimits run the other way: the most it turns up
        // to its ceiling, then the most it turns down to the floor (the roof
        // chaingun's -10 60: 10 up, 60 down). Read as an upright gun's, 10
        // down and 60 up, it never aimed lower than 10 degrees, and fired
        // level over the heads of the boarders under it (bug report 223).
        v.pitch_min = -pitch_hi * degrees, v.pitch_max = -pitch_lo * degrees;
    }
    v.track_center = read_vec3(s, "TrackCenter", v.track_center);
    v.track_offset = read_vec3(s, "TrackOffset", v.track_offset);
    v.explosion_damage = s.number("ExplosionDamage", 0);
    v.explosion_inner = s.number("ExplosionRadiusInner", 0);
    v.explosion_outer = std::max(v.explosion_inner, s.number("ExplosionRadiusOuter", 0));
    v.explosion_effect = s.get("ExplosionEffect").value_or("");
    v.death_sound = s.get("DeathSound").value_or("");
    v.explosion_sound = s.get("ExplosionSound").value_or("");
    if (s.get("ExplosionOffset")) v.explosion_offset = read_vec3(s, "ExplosionOffset", {});
    if (const auto shake = s.get("ExplosionShake")) {
        std::istringstream fields(*shake);
        double amount = 0, length = 0, radius = 0;
        if (fields >> amount >> length >> radius && amount > 0 && length > 0 && radius > 0) {
            v.explosion_shake = amount, v.explosion_shake_length = length, v.explosion_shake_radius = radius;
        }
    }
    v.final_explosion_effect = s.get("FinalExplosionEffect").value_or("");
    v.final_explosion_sound = s.get("FinalExplosionSound").value_or("");
    v.final_explosion_offset = read_vec3(s, "FinalExplosionOffset", {});
    if (const auto wreck = s.get("DestroyedModel"); wreck && !wreck->empty()) {
        v.destroyed_model = path.parent_path() / *wreck;
    }
    v.swg_explosion = s.get("SwgExplosion").value_or("");
    v.swg_damage_effect = s.get("SwgDamageEffect").value_or("");
    v.engine_sound = s.get("EngineSound").value_or("");
    v.stride_speed = s.number("StrideSpeed", 0);
    v.rider_seat = read_vec3(s, "RiderSeat", v.rider_seat);
    v.wake_effect = s.get("WakeEffect").value_or("");
    v.contrail_effect = s.get("ContrailEffect").value_or("");
    const std::string vtype = s.get("VehicleType").value_or("");
    v.is_transport = vtype.size() == 9 &&
                     std::equal(vtype.begin(), vtype.end(), "transport",
                                [](char a, char b) { return std::tolower(uint8_t(a)) == b; });
    for (const auto& [key, val] : s.values) {
        if (key.size() == 6 &&
            std::equal(key.begin(), key.end(), "thrust", [](char a, char b) { return std::tolower(uint8_t(a)) == b; })) {
            // Thrust = <effect> x y z <min scale> <max scale>
            VehicleClass::Thrust t;
            std::istringstream in(val);
            if (in >> t.effect >> t.at.x >> t.at.y >> t.at.z >> t.min_scale >> t.max_scale) {
                v.thrusts.push_back(t);
            }
        }
        if (key.size() == 8 &&
            std::equal(key.begin(), key.end(), "contrail", [](char a, char b) { return std::tolower(uint8_t(a)) == b; })) {
            // Contrail = <effect> x y z <min speed> <min scale> <max scale>
            VehicleClass::Contrail c;
            std::istringstream in(val);
            if (in >> c.effect >> c.at.x >> c.at.y >> c.at.z >> c.min_speed >> c.min_scale >> c.max_scale) {
                v.contrails.push_back(c);
            }
        }
        if (key.size() == 10 &&
            std::equal(key.begin(), key.end(), "boostsound",
                       [](char a, char b) { return std::tolower(uint8_t(a)) == b; })) {
            // BoostSound = <sound> <speed, of its boosted speed> <1 going up, 0 down>
            VehicleClass::BoostSound b;
            int up = 1;
            std::istringstream in(val);
            if (in >> b.sound >> b.at >> up) {
                b.up = up != 0;
                v.boost_sounds.push_back(b);
            }
        }
        if (key.size() == 10 &&
            std::equal(key.begin(), key.end(), "spawnpoint",
                       [](char a, char b) { return std::tolower(uint8_t(a)) == b; })) {
            Vec3 pt;
            std::istringstream sp_in(val);
            if (sp_in >> pt.x >> pt.y >> pt.z) {
                v.spawn_points.push_back(pt);
            }
        }
    }
    v.step_sound = s.get("StepSound").value_or("");
    v.stomp_effect = s.get("StompEffect").value_or("");
    v.rider_pose = s.get("RiderPose").value_or("");
    {
        const double width = v.bounds_max.x - v.bounds_min.x;
        const double tall = v.bounds_max.y - v.bounds_min.y;
        v.exposed_rider = !v.rider_pose.empty() &&
                          (v.kind == VehicleKind::turret ||
                           ((v.kind == VehicleKind::hover || v.kind == VehicleKind::walker) && width < 4.0 && tall < 3.5));
        if (const auto exposed = s.get("ExposedRider")) {
            std::string e = *exposed;
            for (char& ch : e) ch = char(std::tolower(uint8_t(ch)));
            v.exposed_rider = e == "yes" || e == "true" || e == "1";
        }
    }
    for (const Ini::Section& section : ini.sections()) {
        if (section.name != "damage") continue;
        VehicleClass::DamageEffect d;
        d.effect = section.get("Effect").value_or("");
        d.start = section.number("Start", 100);
        d.stop = section.number("Stop", 0);
        d.at = read_vec3(section, "At", {});
        if (!d.effect.empty()) v.damage_effects.push_back(d);
    }
    for (const Ini::Section& section : ini.sections()) {
        if (section.name != "wheel") continue;
        VehicleClass::Wheel w;
        w.node = section.get("Node").value_or("");
        std::istringstream materials(section.get("Materials").value_or(""));
        for (std::string m; materials >> m;) w.materials.push_back(m);
        w.veloc_to_u = section.number("VelocToU", 0);
        w.veloc_to_v = section.number("VelocToV", 0);
        w.omega_to_u = section.number("OmegaToU", 0);
        w.omega_to_v = section.number("OmegaToV", 0);
        if (!w.node.empty() || !w.materials.empty()) v.wheels.push_back(std::move(w));
    }
    for (const Ini::Section& section : ini.sections()) {
        if (section.name != "chunk") continue;
        const auto model = section.get("Model");
        if (!model || model->empty()) continue;
        VehicleClass::Chunk c;
        c.model = path.parent_path() / *model;
        c.speed = std::max(0.0, section.number("Speed", c.speed));
        c.up_factor = std::max(0.0, section.number("UpFactor", c.up_factor));
        c.omega = read_vec3(section, "Omega", {});
        c.trail = section.get("Trail").value_or("");
        c.terrain_effect = section.get("TerrainEffect").value_or("");
        c.smoke = section.get("Smoke").value_or("");
        c.smoke_at = read_vec3(section, "SmokeAt", {});
        v.chunks.push_back(std::move(c));
    }
    // Its explosion's debris (admin report 358): Count of its Model, thrown
    // from its middle at speeds spread over Speed's least and most.
    for (const Ini::Section& section : ini.sections()) {
        if (section.name != "debris") continue;
        const auto model = section.get("Model");
        if (!model || model->empty()) continue;
        const int count = std::clamp(int(section.number("Count", 1)), 0, 16);
        double lo = 10, hi = -1;  // (one number: that speed for all)
        std::istringstream speeds(section.get("Speed").value_or("10"));
        speeds >> lo >> hi;
        if (hi < lo) hi = lo;
        for (int i = 0; i < count; ++i) {
            VehicleClass::Chunk c;
            c.model = path.parent_path() / *model;
            c.speed = std::max(0.0, count > 1 ? lo + (hi - lo) * i / (count - 1) : (lo + hi) / 2);
            c.up_factor = 0.5;  // (ASSUMPTION: Battlefront's says none; a little up, round about)
            c.omega = read_vec3(section, "Omega", {});
            c.trail = section.get("Trail").value_or("");
            c.debris = true;
            v.chunks.push_back(std::move(c));
        }
    }
    v.map_texture = s.get("MapTexture").value_or("");
    v.health_texture = s.get("HealthTexture").value_or("");
    v.loadout.name = v.name;
    v.loadout.weapons = {};
    for (const Ini::Section& section : ini.sections()) {
        if (section.name != "seat") continue;
        VehicleSeat seat;
        seat.name = section.get("Name").value_or("seat");
        seat.loadout.name = v.name + "_" + seat.name;
        seat.loadout.weapons = {};
        seat.eye = read_vec3(section, "EyePointOffset", v.eye);
        // (Unset, or at or under the floor: the pilot's. A Galaxies freighter's
        // belly turret fires from under its hull: as written.)
        if (seat.eye.y <= 0 && !galaxies_ship_class(v.name)) seat.eye = v.eye;
        const auto [syaw_lo, syaw_hi] = read_pair(section, "YawLimits", {-180, 180});
        const auto [spitch_lo, spitch_hi] = read_pair(section, "PitchLimits", {-30, 30});
        seat.yaw_min = syaw_lo * degrees, seat.yaw_max = syaw_hi * degrees;
        seat.turret_node = section.get("TurretNode").value_or("");
        seat.pitch_node = section.get("PitchNode").value_or("");
        seat.pitch_min = spitch_lo * degrees, seat.pitch_max = spitch_hi * degrees;
        if (const auto tow = section.get("TowCable")) {
            std::istringstream fields(*tow);
            fields >> seat.tow_lock_range >> seat.tow_lock_time;
            seat.tow_lock_range = std::max(0.0, seat.tow_lock_range);
        }
        v.seats.push_back(std::move(seat));
    }
    std::vector<int> slots(v.seats.size() + 1, 0);
    for (size_t i = 0; i < ini.sections().size(); ++i) {
        if (ini.sections()[i].name != "weapon") continue;
        const int seat = int(ini.sections()[i].number("Seat", 0));
        if (seat < 0 || seat > int(v.seats.size()) || slots[size_t(seat)] >= hand_slots) continue;
        Loadout& loadout = seat == 0 ? v.loadout : v.seats[size_t(seat - 1)].loadout;
        WeaponDef& w = *(loadout.weapons[size_t(slots[size_t(seat)]++)] =
                             weapon_from_section(ini, i, where, v.name + "_weapon"));
        // Where its shots leave the model, by turns (bug report 265).
        if (const auto points = ini.sections()[i].get("FirePoints")) {
            auto& by_slot = seat == 0 ? v.fire_points : v.seats[size_t(seat - 1)].fire_points;
            std::istringstream words(*points);
            for (std::string word; words >> word;) by_slot[size_t(slots[size_t(seat)] - 1)].push_back(word);
        }
        // A gun its file gives no FireSound fires silently (Battlefront's
        // AT-ST guided rocket: its rocket's hum alone), not with the rifle's
        // sound a soldier's weapon starts from (bug report 217: the chainguns,
        // whose sound is their BarrelSound, fired with an E-11's).
        if (!ini.sections()[i].get("FireSound")) {
            w.fire_sound.clear();
        }
        // A vehicle's or turret's guns never run dry: a WeaponAmmo there
        // (the beam turret's 1, an AT-ST's 6) left one clip and no spare, so
        // after a shot or a few it was dead for good. Clips still reload.
        w.ammo = 0;
        // A starfighter's guns go where its reticle is: Battlefront's
        // ShotElevate on its missiles (0.1) sent them about 6 degrees over
        // it (100 m high at a kilometer).
        if (v.kind == VehicleKind::flyer && seat == 0) {
            w.shot_elevate = 0;
        }
    }
    return v;
}

} // namespace

// A flyer. Landed (grounded) it sits at LandedHeight; the jump button (its
// take-off) lifts it straight up to TakeoffHeight in TakeoffTime, and it
// flies off at MinSpeed. Flying, its nose turns and pitches toward the look
// (TurnRate, PitchRate) and it goes along it at a speed between MinSpeed and
// MaxSpeed (forward speeds up, back slows; BoostSpeed on energy), never into
// the ground. The crouch button (its landing) over the ground (in space, a
// hangar's) slows it and sets it down at LandingSpeed, a press enough (it
// keeps on down, `crouched`, until throttle or take-off breaks it off, or
// it's no longer over the floor); low, slow and level
// with the throttle back, it settles and lands too (ASSUMPTION). Hitting the
// ground or a wall stops it (the server reckons the damage).
std::vector<VehicleClass> load_vehicle_classes(const std::filesystem::path& dir) {
    std::vector<std::filesystem::path> files;
    if (std::filesystem::is_directory(dir)) {
        for (const auto& entry : std::filesystem::directory_iterator(dir)) {
            if (entry.is_regular_file() && entry.path().extension() == ".ini") files.push_back(entry.path());
        }
    }
    std::sort(files.begin(), files.end());
    std::vector<VehicleClass> out;
    for (const auto& file : files) {
        out.push_back(load_vehicle_class(file));
    }
    return out;
}

namespace {

// The ground under a landing point at (x, z) of a flyer whose middle is
// over `under` (ground_at's, at (cx, cz)): the terrain's height there over
// the terrain, else the plane of the floor (or water) under its middle.
double landing_ground(const World& world, const World::Ground& under, double cx, double cz, double x, double z) {
    if (!under.on_floor && !under.water && !world.terrain().cut_at(x, z)) {
        return world.terrain().height_at(x, z);
    }
    const Vec3 n = under.normal;
    if (n.y < 0.2) return under.height;
    return under.height - (n.x * (x - cx) + n.z * (z - cz)) / n.y;
}

// Ground rising or falling away more steeply than this from under a
// flyer's middle to a landing point is a wall or a drop, not ground it lies
// on: parked with its tail to a mesa's face (or over its edge), it sits on
// the ground under its middle, as before, and isn't stood up the face.
constexpr double landing_wall = 40 * std::numbers::pi / 180;

// Its landing points (landed_contacts) lying at `pitch` and `roll` there:
// how far each is under its origin, and the ground under it.
struct Contacts {
    std::array<double, 5> below{}, ground{};
};
Contacts contacts_at(const World& world, const VehicleClass& vehicle, const World::Ground& under, Vec3 position,
                     double yaw, double pitch, double roll) {
    Contacts out;
    const std::array<Vec3, 5> locals = landed_contacts(vehicle);
    std::array<Vec3, 5> at;
    for (size_t k = 0; k < 5; ++k) {
        at[k] = vehicle_to_world(position, yaw, pitch, roll, locals[k]);
        out.below[k] = position.y - at[k].y;
        out.ground[k] = landing_ground(world, under, position.x, position.z, at[k].x, at[k].z);
    }
    // (From the ground under its origin, where it was set down.)
    const double middle = landing_ground(world, under, position.x, position.z, position.x, position.z);
    const double steep = std::tan(landing_wall);
    for (size_t k = 0; k < 5; ++k) {
        const double run = std::hypot(at[k].x - position.x, at[k].z - position.z);
        if (std::abs(out.ground[k] - middle) > steep * run + 0.05) out.ground[k] = middle;
    }
    return out;
}

double rest_y(const World& world, const VehicleClass& vehicle, const World::Ground& under, Vec3 position, double yaw,
              double pitch, double roll) {
    if (under.height <= World::void_height) return under.height + vehicle.landed_height;
    const Contacts c = contacts_at(world, vehicle, under, position, yaw, pitch, roll);
    double y = -1e18;
    for (size_t k = 0; k < 5; ++k) y = std::max(y, c.ground[k] + c.below[k]);
    return y;
}

LandedRest rest_on(const World& world, const VehicleClass& vehicle, const World::Ground& under, Vec3 position,
                   double yaw) {
    LandedRest rest;
    if (under.height <= World::void_height) {
        rest.y = under.height + vehicle.landed_height;
        return rest;
    }
    const std::array<Vec3, 5> contacts = landed_contacts(vehicle);
    const double length = contacts[0].z - contacts[1].z, width = contacts[2].x - contacts[3].x;
    // Pitch from its nose and tail, bank from its sides, sought again where
    // they come to lie tilted (a little nearer its middle).
    for (int pass = 0; pass < 3; ++pass) {
        const std::array<double, 5> h =
            contacts_at(world, vehicle, under, position, yaw, rest.pitch, rest.roll).ground;
        const double pitch = length > 0.1 ? std::asin(std::clamp((h[0] - h[1]) / length, -1.0, 1.0)) : 0.0;
        const double roll =
            width > 0.1 ? std::asin(std::clamp((h[2] - h[3]) / (width * std::cos(pitch)), -1.0, 1.0)) : 0.0;
        // At most max_landed_tilt from level, either way or both (scaled
        // back, a few times over: the tilt of both together isn't linear).
        rest.pitch = pitch;
        rest.roll = roll;
        for (int fit = 0; fit < 4; ++fit) {
            const double tilt = std::acos(std::clamp(std::cos(rest.pitch) * std::cos(rest.roll), -1.0, 1.0));
            if (tilt <= max_landed_tilt) break;
            rest.pitch *= max_landed_tilt / tilt;
            rest.roll *= max_landed_tilt / tilt;
        }
    }
    rest.y = rest_y(world, vehicle, under, position, yaw, rest.pitch, rest.roll);
    return rest;
}

double ease_toward(double from, double to, double step) {
    return from + std::clamp(to - from, -step, step);
}

} // namespace

std::array<Vec3, 5> landed_contacts(const VehicleClass& vehicle) {
    const Vec3 lo = vehicle.bounds_min, hi = vehicle.bounds_max;
    const double x = (lo.x + hi.x) / 2, z = (lo.z + hi.z) / 2, y = -vehicle.landed_height;
    // Its nose, tail, left side (+x), right side, and middle.
    return {Vec3{x, y, hi.z}, Vec3{x, y, lo.z}, Vec3{hi.x, y, z}, Vec3{lo.x, y, z}, Vec3{x, y, z}};
}

LandedRest landed_rest(const World& world, const VehicleClass& vehicle, Vec3 position, double yaw) {
    return rest_on(world, vehicle, world.ground_at(position.x, position.z, position.y + 0.5, 1.5), position, yaw);
}

double landed_rest_y(const World& world, const VehicleClass& vehicle, Vec3 position, double yaw, double pitch,
                     double roll) {
    return rest_y(world, vehicle, world.ground_at(position.x, position.z, position.y + 0.5, 1.5), position, yaw,
                  pitch, roll);
}

void set_landed(MoveState& state, const World& world, const VehicleClass& vehicle) {
    if (vehicle.kind != VehicleKind::flyer) return;
    // (The floor it was set on: the highest surface no higher than that.)
    const double floor = state.position.y - vehicle.landed_height;
    const LandedRest rest =
        rest_on(world, vehicle, world.ground_at(state.position.x, state.position.z, floor, 0.05), state.position,
                state.yaw);
    state.position.y = rest.y;
    state.pitch = float(rest.pitch);
    state.roll = float(rest.roll);
}

void settle_empty_flyer(MoveState& state, const World& world, const VehicleClass& vehicle, double dt) {
    const MoveState before = state;
    const World::Ground under = world.ground_at(before.position.x, before.position.z, before.position.y + 0.5, 1.5);
    const double floor = under.height;
    const Vec3 flat{before.velocity.x, 0, before.velocity.z};
    const double h = flat.length();
    const double slowed = std::max(0.0, h - std::max(vehicle.acceleration, 10.0) * 2 * dt);
    Vec3 velocity = h > 1e-6 ? flat * (slowed / h) : Vec3{};
    velocity.y = before.position.y - floor > empty_flyer_settle
                     ? std::max(-empty_flyer_fall, before.velocity.y - 9.8 * dt)
                     : -std::max(1.0, vehicle.landing_speed);
    Vec3 position = before.position + velocity * dt;
    // Level as it falls; its last few meters down, turning to lie as the
    // ground under it does (bug report 323).
    const bool low = before.position.y - floor <= empty_flyer_settle;
    const LandedRest rest = low ? rest_on(world, vehicle, under, position, before.yaw) : LandedRest{};
    const double ease = std::max(0.0, 1 - 4 * dt);
    state.pitch = float(rest.pitch + (double(before.pitch) - rest.pitch) * ease);
    state.roll = float(rest.roll + (double(before.roll) - rest.roll) * ease);
    state.crouched = false;
    state.sprinting = false;
    const double touch =
        low ? rest_y(world, vehicle, under, position, before.yaw, state.pitch, state.roll) : floor + vehicle.landed_height;
    if (position.y <= touch) {
        position.y = touch;
        state.position = world.clamp(position);
        state.velocity = {};
        state.grounded = true;
        return;
    }
    state.position = world.clamp(world.resolve_walls(before.position, position, vehicle.radius(), vehicle.height(),
                                                     vehicle.step_up, velocity, blocks_vehicles));
    state.velocity = velocity;
}

void simulate_flyer(MoveState& state, const MoveState& before, const MoveInput& input, const World& world,
                    const VehicleClass& vehicle, double dt, const Battlefield* field, double scale,
                    double boost_drain) {
    const double f = input.forward / 127.0;
    const bool space = field != nullptr && field->is_space();
    const bool in_hangar = space && field->in_landing_region(before.position);
    const World::Ground under = world.ground_at(state.position.x, state.position.z, state.position.y, 1.5);
    const double ground = under.height;
    const double speed = state.velocity.length();
    if (state.grounded) {
        state.velocity = {};
        if (space) {
            state.pitch = 0;
            state.roll = 0;
            if (in_hangar || ground > field->min_fly_y) {
                state.position.y = ground + vehicle.landed_height;
            }
        } else {
            // Over a planet: lying as the ground under it does (bug report
            // 323), turned to it at landed_tilt_rate (set down tilted a
            // little otherwise, from its descent: a skim landing's), never
            // into it on the way.
            const LandedRest rest = rest_on(world, vehicle, under, state.position, state.yaw);
            state.pitch = float(ease_toward(before.pitch, rest.pitch, landed_tilt_rate * dt));
            state.roll = float(ease_toward(before.roll, rest.roll, landed_tilt_rate * dt));
            state.position.y = rest_y(world, vehicle, under, state.position, state.yaw, state.pitch, state.roll);
        }
        if (input.held(MoveInput::jump)) {
            // Taking off: straight up to its takeoff height, then away.
            state.grounded = false;
            state.velocity = {0, (vehicle.takeoff_height - vehicle.landed_height) / vehicle.takeoff_time, 0};
        }
        return;
    }
    if (state.velocity.y > 0 && std::hypot(state.velocity.x, state.velocity.z) < 0.01) {
        // Still lifting off: up, level, then forward at MinSpeed.
        const World::Ground below =
            world.ground_at(before.position.x, before.position.z, before.position.y + 0.5, 1.5);
        double floor = below.height;
        if (space) {
            state.pitch = 0;
            state.roll = 0;
        } else {
            // From a slope (bug report 323): levelling out on the way up, by
            // the top, never into the ground, and up to its takeoff height
            // over the highest ground under it.
            const double level = max_landed_tilt / std::max(0.1, vehicle.takeoff_time) * dt;
            state.pitch = float(ease_toward(before.pitch, 0, level));
            state.roll = float(ease_toward(before.roll, 0, level));
            if (below.height > World::void_height) {
                floor = std::max(floor, rest_y(world, vehicle, below, before.position, state.yaw, 0, 0) -
                                            vehicle.landed_height);
            }
        }
        const double top = floor + vehicle.takeoff_height;
        // (Far over any floor, as out in open space: away at once.)
        state.position.y = std::min(top, before.position.y + state.velocity.y * dt);
        if (!space && below.height > World::void_height) {
            state.position.y = std::max(state.position.y, rest_y(world, vehicle, below, before.position, state.yaw,
                                                                 state.pitch, state.roll));
        }
        if (before.position.y - floor > vehicle.takeoff_height + 2.0) {
            state.position.y = before.position.y;
        }
        if (state.position.y >= top - 1e-6 || before.position.y - floor > vehicle.takeoff_height + 2.0) {
            const double s = std::sin(double(state.yaw)), c = std::cos(double(state.yaw));
            state.velocity = Vec3{-s, 0, -c} * vehicle.min_speed;
        }
        return;
    }
    {
        // Landing (the crouch button), over the ground near enough: slowing
        // to a stop as it comes straight down.
        const World::Ground below =
            world.ground_at(before.position.x, before.position.z, before.position.y + 0.5, 1.5);
        const double floor = below.height;
        const bool over_floor = space ? field->in_landing_region(before.position) && before.position.y - floor <= 35.0
                                      : before.position.y - floor <= vehicle.takeoff_height + 12.0;
        const bool landing = input.held(MoveInput::crouch) ||
                             (before.crouched && f <= 0.1 && !input.held(MoveInput::jump));
        if (landing && over_floor) {
            state.crouched = true;  // (on down, without the button held)
            const Vec3 flat{state.velocity.x, 0, state.velocity.z};
            const double h = flat.length();
            const double slowed = std::max(0.0, h - std::max(vehicle.acceleration, 10.0) * 2 * dt);
            Vec3 velocity = h > 1e-6 ? flat * (slowed / h) : Vec3{};
            velocity.y = -std::max(1.0, vehicle.landing_speed);
            Vec3 position = before.position + velocity * dt;
            // Turning as it comes down to lie as the ground under it does
            // (bug report 323; level out in space), touching down on it.
            const LandedRest rest =
                space ? LandedRest{floor + vehicle.landed_height} : rest_on(world, vehicle, below, position, state.yaw);
            const double ease = std::max(0.0, 1 - 4 * dt);
            state.pitch = float(rest.pitch + (double(before.pitch) - rest.pitch) * ease);
            state.roll = float(rest.roll + (double(before.roll) - rest.roll) * ease);
            const double touch = space ? floor + vehicle.landed_height
                                       : rest_y(world, vehicle, below, position, state.yaw, state.pitch, state.roll);
            if (position.y <= touch) {
                position.y = touch;
                state.position = world.clamp(position);
                state.velocity = {};
                state.grounded = true;
                state.crouched = false;
                if (space) {
                    state.pitch = 0;
                    state.roll = 0;
                }
                return;
            }
            const Vec3 moved = world.resolve_walls(before.position, position, vehicle.radius(), vehicle.height(),
                                                   vehicle.step_up, velocity, blocks_vehicles);
            state.position = world.clamp(moved);
            state.velocity = velocity;
            return;
        }
    }
    // Visual roll/bank into turns.
    const double yaw_delta = wrap_angle(double(state.yaw) - double(before.yaw));
    const double yaw_vel = dt > 1e-6 ? yaw_delta / dt : 0.0;
    const double target_bank = std::clamp(-yaw_vel * 0.45 - (input.right / 127.0) * 0.35, -0.75, 0.75);
    state.roll = float(double(before.roll) + std::clamp(target_bank - double(before.roll), -2.5 * dt, 2.5 * dt));

    // Nose toward the look (deeper pitch range in 3D space).
    const double max_pitch = space ? 1.4 : 1.0;
    const double pitch_to = std::clamp(double(input.pitch), -max_pitch, max_pitch);
    const double pitch = double(before.pitch) + std::clamp(pitch_to - double(before.pitch),
                                                           -vehicle.pitch_rate * dt, vehicle.pitch_rate * dt);
    state.pitch = float(pitch);
    // Not with the throttle back (bug reports 95 and 98): braking comes off
    // the boost, as a ground vehicle's and a soldier's sprint need forward.
    // (With it held, S did nothing: the boost won.)
    const bool boosting = vehicle.boost_speed > 0 && input.held(MoveInput::sprint) && f >= -0.1 && state.energy > 0;
    state.sprinting = boosting;
    state.energy = boosting ? std::max(0.0, state.energy - vehicle.energy_boost_drain * boost_drain * dt)
                            : std::min(100.0, state.energy + vehicle.energy_restore * dt);
    const double top = vehicle.max_speed * scale;
    const double wished = boosting ? vehicle.boost_speed * scale
                          : f > 0.1 ? top
                          : f < -0.1 ? vehicle.min_speed
                                     : std::clamp(speed, vehicle.min_speed, std::max(vehicle.min_speed, top));
    const double rate = boosting ? vehicle.boost_acceleration : vehicle.acceleration;
    // (Slowed by a landing it broke off: back up to MinSpeed at once.)
    double next = std::max(vehicle.min_speed, speed + std::clamp(wished - speed, -rate * dt, rate * dt));
    const double s = std::sin(double(state.yaw)), c = std::cos(double(state.yaw));
    const double cp = std::cos(pitch), sp = std::sin(pitch);
    Vec3 velocity{-s * cp * next, sp * next, -c * cp * next};
    Vec3 position = before.position + velocity * dt;

    if (!space) {
        if (field != nullptr) {
            position.y = std::min(position.y, field->max_fly_y);  // Orbital Assault's ceiling (none elsewhere)
        } else {
            // The open world's (docs/CITY_BATTLES.md, Part 3).
            position.y = std::min(position.y, world.terrain().height_at(position.x, position.z) + open_world_flight_ceiling);
        }
        // A city battle's capital ships, met along the way, as a space
        // battle meets its hulls (below). Their decks, roofs and undersides
        // are floors and ceilings, which resolve_walls leaves alone, so a
        // fighter went in through the hull and out the other side, or down
        // through it onto the hangar's deck (bug report 95).
        if (const Vec3 delta = position - before.position; delta.length() > 1e-4) {
            if (const auto hit = world.battle_hit(before.position + Vec3{0, 0.5, 0}, position + Vec3{0, 0.5, 0})) {
                const double approach = velocity.x * hit->normal.x + velocity.y * hit->normal.y +
                                        velocity.z * hit->normal.z;
                position = before.position + delta * std::max(0.0, hit->t - 0.05) + hit->normal * 0.5;
                if (approach < -next * 0.55) {
                    velocity = {};  // head on: stopped (the server reckons the damage)
                } else if (approach < 0) {
                    velocity = velocity - hit->normal * approach;
                }
            }
        }
        // The ground under it there, sought from as high as it came (a
        // dive through a roof or the ground in one step found only what was
        // under where it ended: a cellar's floor, or nothing), or the
        // terrain's rise over where it ends (flown into a dune's or a mesa's
        // face). Under it, it flew on beneath the terrain until the fall
        // rescue took its pilot to a clone bay, unhurt (bug report 280).
        World::Ground met =
            world.ground_at(position.x, position.z, std::max(position.y, before.position.y), 0.5);
        if (const auto rise = world.terrain_rise(before.position, position.x, position.z, position.y);
            rise && rise->height > met.height) {
            met = *rise;
        }
        const double floor = met.height;
        const double low = floor + vehicle.takeoff_height;
        // Into it head on: stopped short, as by a wall head on (the server
        // reckons the damage: a crash, at speed its death). Down onto it
        // (head on by the ground's slope there), it reaches the ground this
        // step or would the next (whether a fast dive's last step ends in its
        // skimming height or under it is chance); into a rise (head on by how
        // steeply it rose from under where it was: a face a cell wide, met
        // beyond it on the level top), it ends 2 m or more under its top
        // (a lip or a pad's edge it skims up, as ever; in a capital ship's
        // hangar fighters taking off meet a few). Glancing, it skims along
        // over it below.
        const double touch = floor + vehicle.landed_height;
        bool crashed =
            position.y + std::min(0.0, velocity.y) * dt < touch && velocity.dot(met.normal) < -next * 0.55;
        if (const double run = std::hypot(position.x - before.position.x, position.z - before.position.z);
            !crashed && run > 1e-6 && position.y < floor - 2.0) {
            const double rose =
                floor - world.ground_at(before.position.x, before.position.z, before.position.y, 0.5).height;
            if (rose > 0) {
                const double grade = rose / run;
                const Vec3 up_face{-(position.x - before.position.x) / run * grade, 1,
                                   -(position.z - before.position.z) / run * grade};
                crashed = velocity.dot(up_face * (1.0 / up_face.length())) < -next * 0.55;
            }
        }
        if (crashed) {
            state.position = before.position;  // (over the ground it came over)
            state.velocity = {};
            state.pitch = float(std::max(0.0, pitch));
            return;
        }
        // Low (skimming), slow and level with the throttle back: it lands,
        // as tilted as it was (a little), turning from there to lie as the
        // ground does (bug report 323), none of it into the ground.
        if (position.y < low + 0.5 && f < -0.1 && next <= vehicle.min_speed + 1 && std::abs(pitch) < 0.2) {
            position.y = rest_y(world, vehicle, met, position, state.yaw, pitch, state.roll);
            state.position = world.clamp(position);
            state.velocity = {};
            state.grounded = true;
            state.pitch = float(pitch);
            return;
        }
        if (position.y < low) {
            // Not into the ground: it skims along over it.
            position.y = low;
            velocity.y = std::max(0.0, velocity.y);
            state.pitch = float(std::max(0.0, pitch));
        }
    } else {
        position.y = std::clamp(position.y, field->min_fly_y, field->max_fly_y);
        if (field->in_landing_region(position)) {
            const double floor = world.ground_at(position.x, position.z, position.y + 2.0, 1.5).height;
            const double low = floor + vehicle.takeoff_height;
            if (position.y - floor <= 35.0) {
                if (position.y < low + 4.0 && f < -0.1 && next <= vehicle.min_speed + 2.0 && std::abs(pitch) < 0.45) {
                    position.y = floor + vehicle.landed_height;
                    state.position = world.clamp(position);
                    state.velocity = {};
                    state.grounded = true;
                    state.pitch = 0;
                    state.roll = 0;
                    return;
                }
                if (position.y < low) {
                    position.y = low;
                    velocity.y = std::max(0.0, velocity.y);
                    state.pitch = float(std::max(0.0, pitch));
                }
            }
        }
    }

    // Check 3D solid ship hull / structure hits in space before horizontal wall resolution.
    if (space) {
        const Vec3 delta = position - before.position;
        if (delta.length() > 1e-4) {
            if (const auto hit = world.raycast_hit(before.position + Vec3{0, 0.5, 0}, position + Vec3{0, 0.5, 0},
                                                   blocks_vehicles)) {
                const double approach = velocity.x * hit->normal.x + velocity.y * hit->normal.y +
                                        velocity.z * hit->normal.z;
                position = before.position + delta * std::max(0.0, hit->t - 0.05) + hit->normal * 0.5;
                if (approach < -next * 0.55) {
                    velocity = {};
                } else if (approach < 0) {
                    velocity = velocity - hit->normal * approach;
                }
            }
        }
    }
    const Vec3 incoming = velocity;
    Vec3 moved = world.resolve_walls(before.position, position, vehicle.radius(), vehicle.height(),
                                     vehicle.step_up, velocity, blocks_vehicles);
    // Ran into something: head on, stopped (the server reckons the damage);
    // glancing, it slides along it (resolve_walls took off what went into
    // it), as off a hull above. (Stopped dead by any touch, fighters leaving
    // Space Hoth's hangars at 100 m/s grazed what was beside them and died of
    // it, scores a battle.)
    if (const Vec3 push = moved - position; push.length() > 0.05) {
        const Vec3 normal = push * (1.0 / push.length());
        const double approach = incoming.x * normal.x + incoming.y * normal.y + incoming.z * normal.z;
        if (approach < -incoming.length() * 0.55) {
            velocity = {};
            next = 0;
        }
    }
    if (!space) {
        // However the hull check above and the walls moved it, its move
        // never ends past a capital ship's hull: pushed half a meter off one
        // face of a ship's underside, it could go through the next one in a
        // corner (bug report 95). It stops short, sliding along it.
        if (const auto hit = world.battle_hit(before.position + Vec3{0, 0.5, 0}, moved + Vec3{0, 0.5, 0})) {
            moved = before.position + (moved - before.position) * std::max(0.0, hit->t - 0.05);
            const double into = velocity.x * hit->normal.x + velocity.y * hit->normal.y + velocity.z * hit->normal.z;
            if (into < 0) velocity = velocity - hit->normal * into;
        }
    }
    state.position = world.clamp(moved);
    state.velocity = velocity;
    (void)next;
}

void simulate_vehicle(MoveState& state, const MoveInput& input, const World& world, const VehicleClass& vehicle,
                      double dt, const Battlefield* field, double speed, double boost_drain) {
    speed = std::clamp(speed, 0.1, 3.0);
    boost_drain = std::max(0.0, boost_drain);
    const MoveState before = state;
    // Turn toward where the pilot looks, at most turn_rate.
    const double turn = std::clamp(wrap_angle(double(input.yaw) - double(state.yaw)), -vehicle.turn_rate * dt,
                                   vehicle.turn_rate * dt);
    state.yaw = float(wrap_angle(double(state.yaw) + turn));
    state.pitch = input.pitch;
    state.crouched = false;
    state.roll = 0;
    if (vehicle.kind == VehicleKind::turret) {
        state.velocity = {};
        state.grounded = true;
        state.sprinting = false;
        return;  // it stays where it stands
    }
    if (vehicle.kind == VehicleKind::flyer) {
        simulate_flyer(state, before, input, world, vehicle, dt, field, speed, boost_drain);
        return;
    }
    const double s = std::sin(double(state.yaw)), c = std::cos(double(state.yaw));
    const Vec3 forward{-s, 0, -c};
    const Vec3 right{c, 0, -s};
    const double f = input.forward / 127.0, r = input.right / 127.0;

    // Boost (sprint) drains energy; energy comes back otherwise.
    const bool boosting = vehicle.boost_speed > 0 && input.held(MoveInput::sprint) && f > 0 && state.energy > 0;
    state.sprinting = boosting;
    state.energy = boosting ? std::max(0.0, state.energy - vehicle.energy_boost_drain * boost_drain * dt)
                            : std::min(100.0, state.energy + vehicle.energy_restore * dt);

    // Along its heading: toward the wished speed at its acceleration (its
    // deceleration with nothing pressed); sideways: toward the strafe,
    // its traction taking out any slide.
    double along = state.velocity.x * forward.x + state.velocity.z * forward.z;
    double side = state.velocity.x * right.x + state.velocity.z * right.z;
    const double wish_along = f >= 0 ? f * (boosting ? vehicle.boost_speed : vehicle.forward_speed) * speed
                                     : f * vehicle.reverse_speed * speed;
    const double wish_side = r * vehicle.strafe_speed * speed;
    const auto toward = [&](double value, double target, double rate) {
        const double step = rate * dt;
        return std::abs(target - value) <= step ? target : value + (target > value ? step : -step);
    };
    const double accel = boosting ? vehicle.boost_acceleration : vehicle.acceleration;
    along = toward(along, wish_along, f == 0 || wish_along * along < 0 ? vehicle.deceleration : accel);
    side = toward(side, wish_side, r == 0 ? vehicle.traction : std::max(vehicle.traction, accel));
    Vec3 velocity = forward * along + right * side;
    velocity.y = state.velocity.y;

    if (vehicle.kind == VehicleKind::walker) {
        // On the ground as a soldier is: steps, slopes, falls.
        MoveParams params;
        params.radius = vehicle.radius();
        params.height = vehicle.height();
        params.step_up = vehicle.step_up;
        params.snap_down = vehicle.step_up;
        params.headroom = vehicle.height();
        Vec3 position = world.clamp(before.position + Vec3{velocity.x, 0, velocity.z} * dt);
        position = world.resolve_walls(before.position, position, params.radius, params.height, params.step_up,
                                       velocity, blocks_vehicles);
        World::Ground ground = world.support_at(position.x, position.z, before.position.y, params.step_up);
        // Into a rise more than a step up (at speed): not under it (bug
        // report 30). Onto it if walkable, else stopped short of it.
        if (const auto rise = world.terrain_rise(before.position, position.x, position.z,
                                                 before.position.y + params.step_up);
            rise && rise->height > ground.height) {
            if (rise->normal.y >= std::cos(55 * degrees)) {
                ground = *rise;
            } else {
                position.x = before.position.x;
                position.z = before.position.z;
                velocity.x = velocity.z = 0;
                ground = world.support_at(position.x, position.z, before.position.y, params.step_up);
            }
        }
        // Into the void under the terrain: stopped, as by a wall (movement.cpp).
        if ((position.x != before.position.x || position.z != before.position.z) &&
            world.under_ground(position.x, position.z, ground)) {
            position.x = before.position.x;
            position.z = before.position.z;
            velocity.x = velocity.z = 0;
            ground = world.support_at(position.x, position.z, before.position.y, params.step_up);
        }
        if (state.grounded && position.y - ground.height <= params.snap_down) {
            position.y = ground.height;
            velocity.y = 0;
        } else {
            velocity.y -= 9.8 * dt;
            position.y += velocity.y * dt;
            state.grounded = false;
        }
        if (position.y <= ground.height) {
            position.y = ground.height;
            velocity.y = 0;
            state.grounded = true;
        }
        state.position = position;
        state.velocity = velocity;
        return;
    }

    // Hovering: its altitude over the ground (or a floor) under it; off a
    // ledge, it falls (GravityScale times gravity) until it's back over it.
    Vec3 position = world.clamp(before.position + Vec3{velocity.x, 0, velocity.z} * dt);
    position = world.resolve_walls(before.position, position, vehicle.radius(), vehicle.height(), vehicle.walls_step(),
                                   velocity, blocks_vehicles);
    const double feet = before.position.y - vehicle.altitude;
    // The ground under it there, or a rise of the terrain more than a step
    // over its feet (over a crest at speed, or coming down off one onto the
    // next): met, not passed under and fallen through (bug report 30).
    const auto reach_ground = [&](double x, double z) {
        World::Ground g = world.support_at(x, z, feet, vehicle.step_up);
        if (const auto rise = world.terrain_rise({before.position.x, feet, before.position.z}, x, z,
                                                 feet + vehicle.step_up);
            rise && rise->height > g.height) {
            g = *rise;
        }
        return g;
    };
    World::Ground ground = reach_ground(position.x, position.z);
    // Ground too steep to climb (ASSUMPTION: as a soldier's, 55 degrees):
    // it slides along the face (the part of its move up the slope taken
    // out), and stays put only if that's steep too. (It used to stop dead,
    // and at speed every steep lip of a dune or rock caught it.)
    const auto too_steep = [&](const World::Ground& g) {
        return !g.on_floor && g.height > feet + 0.05 && g.normal.y < std::cos(55 * degrees);
    };
    if (too_steep(ground)) {
        Vec3 downhill{ground.normal.x, 0, ground.normal.z};
        const double len = downhill.length();
        bool slid = false;
        if (len > 1e-6) {
            downhill = downhill * (1.0 / len);
            Vec3 move{position.x - before.position.x, 0, position.z - before.position.z};
            const double into = move.dot(downhill);
            if (into < 0) {
                move = move - downhill * into;
                Vec3 along_face = world.clamp(before.position + move);
                along_face = world.resolve_walls(before.position, along_face, vehicle.radius(), vehicle.height(),
                                                 vehicle.walls_step(), velocity, blocks_vehicles);
                const World::Ground g = reach_ground(along_face.x, along_face.z);
                if (!too_steep(g)) {
                    position.x = along_face.x;
                    position.z = along_face.z;
                    ground = g;
                    const double v_into = velocity.x * downhill.x + velocity.z * downhill.z;
                    if (v_into < 0) {
                        velocity.x -= downhill.x * v_into;
                        velocity.z -= downhill.z * v_into;
                    }
                    slid = true;
                }
            }
        }
        if (!slid) {
            position.x = before.position.x;
            position.z = before.position.z;
            velocity.x = velocity.z = 0;
            ground = world.support_at(position.x, position.z, feet, vehicle.step_up);
        }
    }
    // Into the void under the terrain: stopped, as by a wall (movement.cpp).
    if ((position.x != before.position.x || position.z != before.position.z) &&
        world.under_ground(position.x, position.z, ground)) {
        position.x = before.position.x;
        position.z = before.position.z;
        velocity.x = velocity.z = 0;
        ground = world.support_at(position.x, position.z, feet, vehicle.step_up);
    }
    // Over deep water, it hovers over the surface (not a swimmer's depth).
    const double ride = ground.height + (ground.water ? World::swim_depth : 0.0) + vehicle.altitude;
    if (state.grounded && before.position.y - ride <= vehicle.step_up) {
        position.y = ride;  // following the ground, up or down
        velocity.y = 0;
    } else {
        velocity.y -= 9.8 * vehicle.gravity_scale * dt;  // off a ledge
        position.y = before.position.y + velocity.y * dt;
        state.grounded = false;
        if (position.y <= ride) {
            position.y = ride;
            velocity.y = 0;
            state.grounded = true;
        }
    }
    state.position = position;
    state.velocity = velocity;
}

std::pair<double, double> vehicle_aim(const MoveState& state, const MoveInput& input, const VehicleClass& vehicle) {
    const double yaw = double(state.yaw) +
                       std::clamp(wrap_angle(double(input.yaw) - double(state.yaw)), vehicle.yaw_min, vehicle.yaw_max);
    // A flyer's guns are fixed to its nose, which pitches: within its limits
    // round the nose's pitch (not round level, which left a climbing or
    // diving starfighter firing almost flat, nowhere near its reticle).
    const double base_pitch = vehicle.kind == VehicleKind::flyer ? double(state.pitch) : 0.0;
    const double pitch = base_pitch + std::clamp(double(input.pitch) - base_pitch, vehicle.pitch_min, vehicle.pitch_max);
    return {yaw, pitch};
}

Vec3 vehicle_to_world(Vec3 position, double yaw, Vec3 local) {
    const double t = yaw + std::numbers::pi;
    const double c = std::cos(t), s = std::sin(t);
    return position + Vec3{local.x * c + local.z * s, local.y, -local.x * s + local.z * c};
}

Vec3 vehicle_to_world(Vec3 position, double yaw, double pitch, double roll, Vec3 local) {
    // Banked, then pitched (Godot's YXZ order: to_local's, done), then turned.
    const double cr = std::cos(roll), sr = std::sin(roll);
    const Vec3 banked{local.x * cr - local.y * sr, local.x * sr + local.y * cr, local.z};
    const double cp = std::cos(pitch), sp = std::sin(pitch);
    const Vec3 pitched{banked.x, banked.y * cp + banked.z * sp, -banked.y * sp + banked.z * cp};
    return vehicle_to_world(position, yaw, pitched);
}

Vec3 vehicle_muzzle(const MoveState& state, const VehicleClass& vehicle) {
    return vehicle_to_world(state.position, state.yaw, vehicle.eye);
}

const VehicleSeat* vehicle_seat(const VehicleClass& vehicle, int seat) {
    return seat >= 1 && size_t(seat) <= vehicle.seats.size() ? &vehicle.seats[size_t(seat - 1)] : nullptr;
}

std::pair<double, double> seat_aim(const MoveState& state, const MoveInput& input, const VehicleSeat& seat) {
    const double yaw = double(state.yaw) +
                       std::clamp(wrap_angle(double(input.yaw) - double(state.yaw)), seat.yaw_min, seat.yaw_max);
    const double pitch = std::clamp(double(input.pitch), seat.pitch_min, seat.pitch_max);
    return {yaw, pitch};
}

Vec3 seat_muzzle(const MoveState& state, const VehicleSeat& seat) {
    return vehicle_to_world(state.position, state.yaw, seat.eye);
}

std::optional<double> segment_hits_vehicle(Vec3 a, Vec3 b, Vec3 position, double yaw, const VehicleClass& vehicle,
                                           double pitch, double roll) {
    // Slab test in the vehicle's own space.
    const Vec3 la = to_local(a, position, yaw, pitch, roll), lb = to_local(b, position, yaw, pitch, roll);
    const Vec3 d = lb - la;
    double t0 = 0, t1 = 1;
    const double lo[3] = {vehicle.bounds_min.x, vehicle.bounds_min.y, vehicle.bounds_min.z};
    const double hi[3] = {vehicle.bounds_max.x, vehicle.bounds_max.y, vehicle.bounds_max.z};
    const double o[3] = {la.x, la.y, la.z};
    const double v[3] = {d.x, d.y, d.z};
    for (int k = 0; k < 3; ++k) {
        if (std::abs(v[k]) < 1e-12) {
            if (o[k] < lo[k] || o[k] > hi[k]) return std::nullopt;
            continue;
        }
        double near = (lo[k] - o[k]) / v[k], far = (hi[k] - o[k]) / v[k];
        if (near > far) std::swap(near, far);
        t0 = std::max(t0, near);
        t1 = std::min(t1, far);
        if (t0 > t1) return std::nullopt;
    }
    return t0;
}

double distance_to_vehicle(Vec3 point, Vec3 position, double yaw, const VehicleClass& vehicle, double pitch,
                           double roll) {
    const Vec3 p = to_local(point, position, yaw, pitch, roll);
    const double dx = std::max({vehicle.bounds_min.x - p.x, 0.0, p.x - vehicle.bounds_max.x});
    const double dy = std::max({vehicle.bounds_min.y - p.y, 0.0, p.y - vehicle.bounds_max.y});
    const double dz = std::max({vehicle.bounds_min.z - p.z, 0.0, p.z - vehicle.bounds_max.z});
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

Vec3 vehicle_exit(const World& world, const MoveState& state, const VehicleClass& vehicle, const MoveParams& body) {
    const Vec3 at = state.position;
    const double yaw = state.yaw;
    // Clear of its body on its left, else its right, behind it, ahead of it.
    const std::array<Vec3, 4> sides{Vec3{vehicle.bounds_max.x + 0.8, 0, 0}, Vec3{vehicle.bounds_min.x - 0.8, 0, 0},
                                    Vec3{0, 0, vehicle.bounds_min.z - 0.8}, Vec3{0, 0, vehicle.bounds_max.z + 0.8}};
    // What it's on, or over (a hover vehicle rides its altitude over it, a
    // landed flyer its landed height): never anything over it.
    const World::Ground under = world.ground_at(at.x, at.z, at.y, 0.5);
    if (under.height <= World::void_height) {
        // Over nothing at all: beside it, as ever (no wall between).
        Vec3 out = vehicle_to_world(at, yaw, sides[0]);
        if (world.raycast(at + Vec3{0, 0.5, 0}, out + Vec3{0, 0.5, 0})) out = vehicle_to_world(at, yaw, sides[1]);
        out = world.clamp(out);
        out.y = world.ground_at(out.x, out.z, at.y + 2.0, 3).height;
        return out;
    }
    const double base = under.height;
    // A flyer landed tilted on a slope (bug report 323): the ground beside
    // it as high as the slope it lies on climbs there, not its middle's.
    const bool tilted = vehicle.kind == VehicleKind::flyer && state.grounded && (state.pitch != 0 || state.roll != 0);
    // Walked out to at a body's middle, nothing that stops shots or bodies
    // (either face: a building's skin, a tree, a rise of the ground) between.
    const double middle = std::min(1.0, body.height * 0.5);
    for (const Vec3& side : sides) {
        Vec3 out = world.clamp(vehicle_to_world(at, yaw, side));
        const double level = tilted ? base + vehicle_to_world(at, yaw, state.pitch, state.roll, side).y - at.y : base;
        if (world.raycast_hit({at.x, base + middle, at.z}, {out.x, level + middle, out.z},
                              uint8_t(blocks_shots | blocks_characters))) {
            continue;
        }
        // The ground there from a step over the vehicle's own: not a roof
        // over the street, nor a drop off a ledge (a bridge's, a deck's).
        const World::Ground ground = world.ground_at(out.x, out.z, level, exit_climb);
        if (ground.height > level + exit_climb || ground.height < level - exit_drop) continue;
        out.y = ground.height;
        if (world.overlaps_walls(out, body.radius, body.height, body.step_up)) continue;
        return out;
    }
    return {at.x, base, at.z};
}

bool towable(const VehicleClass& vehicle) {
    return vehicle.kind == VehicleKind::walker && vehicle.name.find("atat") != std::string::npos;
}

} // namespace swbfo::core
