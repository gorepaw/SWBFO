#include "swbfo/core/net/protocol.h"

#include <algorithm>
#include <cmath>
#include <format>

#include "swbfo/core/net/bytes.h"

namespace swbfo::core::net {

namespace {

enum class Type : uint8_t {
    hello = 1,
    welcome,
    input_batch,
    snapshot,
    goodbye,
    refused,
    spawn_request,
    queue_request,
    transfer,
    inventory_sync,
    inventory_ack,
    save_loadout,
    switch_loadout,
    shop_buy,
    destroy_item,
    loot_take,
    vendor_sell,
    use_item,
    quest_sync,
    quest_ack,
    quest_request,
    profession_sync,
    profession_ack,
    crafting_sync,
    crafting_ack,
    gather_request,
    craft_request,
    service_request,
    specialist_request,
    specialist_sync,
    specialist_ack,
    packed_snapshot,
    chat_send,
    chat_sync,
    chat_ack,
    sabacc_sync,
    sabacc_ack,
    bug_report,
    career_sync,
    career_ack,
    structure_sync,
    structure_ack,
    structure_place_request,
    structure_place_reply,
    structure_request,
    structure_reply,
    decor_request,
    decor_sync,
    decor_edit,
    decor_reply,
    container_request,
    container_sync,
    resource_request,
    resource_reply,
    target_request,
    vendor_request,
    vendor_sync,
    group_sync,
    group_ack,
    group_request,
    bug_shot_part,
    bug_shot_ack,
    player_report,
    site_shot,
    social_sync,
    social_ack,
    hub_edit_request,
    hub_edit_reply,
    hub_place_moved,
    city_quest_request,
    city_quest_sync,
    arcade_sync,
    arcade_ack,
    arcade_input,
    arcade_progress,
};

void put_vec3(ByteWriter& out, Vec3 v) {
    out.put(v.x);
    out.put(v.y);
    out.put(v.z);
}

Vec3 get_vec3(ByteReader& in) {
    Vec3 v;
    v.x = in.get<double>();
    v.y = in.get<double>();
    v.z = in.get<double>();
    return v;
}

CityQuestStepWire get_city_step(ByteReader& in) {
    CityQuestStepWire st;
    st.kind = in.get<uint8_t>();
    st.target = in.get_string();
    st.label = in.get_string();
    st.count = in.get<uint16_t>();
    st.has_where = in.get<uint8_t>() != 0;
    st.where = get_vec3(in);
    st.radius = in.get<float>();
    return st;
}

void put_quest(ByteWriter& out, const QuestInfo& q) {
    out.put_string(q.id);
    out.put_string(q.title);
    out.put_string(q.giver);
    out.put_long_string(q.summary);
    out.put(uint8_t(std::min<size_t>(q.steps.size(), 32)));
    for (size_t i = 0; i < q.steps.size() && i < 32; ++i) {
        out.put_string(q.steps[i]);
    }
    out.put(q.step);
    out.put(q.count);
    out.put(q.needed);
    out.put(uint8_t(q.has_waypoint));
    if (q.has_waypoint) {
        put_vec3(out, q.waypoint);
    }
    out.put(q.credits);
    out.put(q.experience);
    out.put(q.faction_points);
    out.put(uint8_t(std::min<size_t>(q.items.size(), 16)));
    for (size_t i = 0; i < q.items.size() && i < 16; ++i) {
        out.put_string(q.items[i]);
    }
    out.put(uint8_t(q.mission));
    out.put(q.level);
    out.put_string(q.step_npc);
    out.put(uint8_t(std::min<size_t>(q.targets.size(), 32)));
    for (size_t i = 0; i < q.targets.size() && i < 32; ++i) {
        out.put_string(q.targets[i]);
    }
    out.put(q.area_radius);
    out.put(uint8_t(std::min<size_t>(q.objects.size(), 16)));
    for (size_t i = 0; i < q.objects.size() && i < 16; ++i) {
        const QuestObject& o = q.objects[i];
        out.put(o.index);
        out.put_string(o.name);
        out.put_string(o.look);
        put_vec3(out, o.position);
        out.put(uint8_t(o.has_height));
        out.put(o.reach);
    }
    out.put(uint8_t(std::min<size_t>(q.choices.size(), 8)));
    for (size_t i = 0; i < q.choices.size() && i < 8; ++i) {
        out.put_string(q.choices[i]);
    }
    out.put(uint8_t(q.choosing));
    out.put(uint8_t(q.can_skip));
    out.put_string(q.skip_to);
    out.put(q.time_left);
    out.put(q.time_limit);
    out.put(uint8_t(std::min<size_t>(q.course.size(), 32)));
    for (size_t i = 0; i < q.course.size() && i < 32; ++i) {
        put_vec3(out, q.course[i]);
    }
    out.put_string(q.apply_item);
    out.put_string(q.bounty_target);
    out.put_string(q.line);
    out.put(uint8_t(std::min<size_t>(q.standing.size(), 8)));
    for (size_t i = 0; i < q.standing.size() && i < 8; ++i) {
        out.put_string(q.standing[i]);
    }
}

QuestInfo get_quest(ByteReader& in) {
    QuestInfo q;
    q.id = in.get_string();
    q.title = in.get_string();
    q.giver = in.get_string();
    q.summary = in.get_long_string();
    const size_t steps = in.get<uint8_t>();
    if (steps > 32) throw PacketError("too many quest steps");
    for (size_t i = 0; i < steps; ++i) {
        q.steps.push_back(in.get_string());
    }
    q.step = in.get<uint8_t>();
    q.count = in.get<uint16_t>();
    q.needed = in.get<uint16_t>();
    q.has_waypoint = in.get<uint8_t>() != 0;
    if (q.has_waypoint) {
        q.waypoint = get_vec3(in);
    }
    q.credits = in.get<int64_t>();
    q.experience = in.get<int64_t>();
    q.faction_points = in.get<int64_t>();
    const size_t items = in.get<uint8_t>();
    if (items > 16) throw PacketError("too many quest reward items");
    for (size_t i = 0; i < items; ++i) {
        q.items.push_back(in.get_string());
    }
    q.mission = in.get<uint8_t>() != 0;
    q.level = in.get<uint8_t>();
    q.step_npc = in.get_string();
    const size_t targets = in.get<uint8_t>();
    if (targets > 32) throw PacketError("too many quest targets");
    for (size_t i = 0; i < targets; ++i) {
        q.targets.push_back(in.get_string());
    }
    q.area_radius = in.get<float>();
    const size_t objects = in.get<uint8_t>();
    if (objects > 16) throw PacketError("too many quest objects");
    for (size_t i = 0; i < objects; ++i) {
        QuestObject o;
        o.index = in.get<uint8_t>();
        o.name = in.get_string();
        o.look = in.get_string();
        o.position = get_vec3(in);
        o.has_height = in.get<uint8_t>() != 0;
        o.reach = in.get<float>();
        q.objects.push_back(std::move(o));
    }
    const size_t choices = in.get<uint8_t>();
    if (choices > 8) throw PacketError("too many reward choices");
    for (size_t i = 0; i < choices; ++i) {
        q.choices.push_back(in.get_string());
    }
    q.choosing = in.get<uint8_t>() != 0;
    q.can_skip = in.get<uint8_t>() != 0;
    q.skip_to = in.get_string();
    q.time_left = in.get<float>();
    q.time_limit = in.get<float>();
    const size_t course = in.get<uint8_t>();
    if (course > 32) throw PacketError("too many race checkpoints");
    for (size_t i = 0; i < course; ++i) {
        q.course.push_back(get_vec3(in));
    }
    q.apply_item = in.get_string();
    q.bounty_target = in.get_string();
    q.line = in.get_string();
    const size_t standing = in.get<uint8_t>();
    if (standing > 8) throw PacketError("too many quest standing lines");
    for (size_t i = 0; i < standing; ++i) {
        q.standing.push_back(in.get_string());
    }
    return q;
}

// Full precision for now. Quantizing positions and velocities is a later
// bandwidth optimization; clients would then re-simulate from the quantized
// state, as the server must too.
void put_state(ByteWriter& out, const MoveState& state) {
    put_vec3(out, state.position);
    put_vec3(out, state.velocity);
    out.put(state.yaw);
    out.put(state.pitch);
    out.put(uint8_t(uint8_t(state.grounded) | (uint8_t(state.on_floor) << 1)));  // (on_floor: a lid's hold)
    out.put(state.energy);
    out.put(state.force);
    out.put(uint8_t(state.sprinting));
    out.put(uint8_t(uint8_t(state.crouched) | (uint8_t(state.crouch_held) << 1) | (uint8_t(state.blocking) << 2) |
                    (uint8_t(state.stowed) << 3) | (uint8_t(state.jetting) << 4)));
    out.put(state.scanner);
    out.put(state.roll);
    out.put(state.roll_yaw);
    out.put(state.slide);
    out.put(state.rolls);
    out.put(state.parry_window);
    out.put(state.stagger);
    out.put(state.vehicle);
    out.put(state.seat);
    const CombatState& c = state.combat;
    out.put(c.weapon);
    out.put(c.cooldown);
    out.put(c.reload);
    out.put(c.spread);
    out.put(c.idle);
    out.put(c.ammo_credit);  // (so a free shot's predicted as the server has it)
    for (const WeaponState& w : c.weapons) {
        out.put(w.rounds);
        out.put(w.reserve);
        out.put(w.heat);
        // (Its shots, round muzzle_cycle, in the six bits over: bug report 265.)
        out.put(uint8_t(uint8_t(w.overheated) | (uint8_t(w.out) << 1) | uint8_t((w.shots % muzzle_cycle) << 2)));
        out.put(w.reload);
        out.put(w.cooldown);  // a vehicle's weapon not in hand: its own refire left
    }
    // Triggered perks' timers (the trailing zeros left off) and stillness.
    size_t timers = state.perk_time.size();
    while (timers > 0 && state.perk_time[timers - 1] <= 0) --timers;
    out.put(uint8_t(timers));
    for (size_t i = 0; i < timers; ++i) out.put(state.perk_time[i]);
    out.put(state.still);
    out.put(state.planted);
    // A burst's shots left, the tactical button held, and whether a charge is
    // building (its fraction follows only then).
    out.put(uint8_t((std::min<int>(c.burst, 63) << 2) | (uint8_t(c.tactical_held) << 1) | uint8_t(c.charge > 0)));
    if (c.charge > 0) out.put(c.charge);
    // A melee combo's state (-1: none), then how long it's been in it, its
    // buttons held, and the presses held over (each set bit's time).
    out.put(c.combo);
    if (c.combo >= 0) {
        out.put(c.combo_time);
        out.put(c.combo_held);
        out.put(c.combo_buffered);
        for (size_t i = 0; i < c.combo_pressed.size(); ++i) {
            if (c.combo_buffered & (1u << i)) out.put(c.combo_pressed[i]);
        }
    }
}

// What's drawn of someone else's state (Stage 13): floats (a millimeter at
// a planet's edge), posture as bits, the held weapon and whether it's
// reloading; not its ammunition, heat, energy or timers.
void put_remote_state(ByteWriter& out, const MoveState& state) {
    out.put(float(state.position.x));
    out.put(float(state.position.y));
    out.put(float(state.position.z));
    out.put(float(state.velocity.x));
    out.put(float(state.velocity.y));
    out.put(float(state.velocity.z));
    out.put(state.yaw);
    out.put(state.pitch);
    out.put(uint8_t(uint8_t(state.grounded) | (uint8_t(state.sprinting) << 1) | (uint8_t(state.crouched) << 2) |
                    (uint8_t(state.crouch_held) << 3) | (uint8_t(state.blocking) << 4) |
                    (uint8_t(state.combat.reload > 0) << 5) | (uint8_t(state.slide > 0) << 6) |
                    (uint8_t(state.stowed) << 7)));
    // The resource scanner in hand (its mode), drawn in place of the weapon;
    // its top bit, a jetpack burning (its flame).
    out.put(uint8_t(state.scanner | (uint8_t(state.jetting) << 7)));
    out.put(state.roll);
    out.put(state.roll_yaw);
    out.put(state.stagger);
    out.put(state.vehicle);
    out.put(state.seat);
    out.put(state.combat.weapon);
    // Its melee combo's state and time in it, for its clips.
    out.put(state.combat.combo);
    if (state.combat.combo >= 0) out.put(state.combat.combo_time);
}

MoveState get_remote_state(ByteReader& in) {
    MoveState state;
    state.position.x = in.get<float>();
    state.position.y = in.get<float>();
    state.position.z = in.get<float>();
    state.velocity.x = in.get<float>();
    state.velocity.y = in.get<float>();
    state.velocity.z = in.get<float>();
    state.yaw = in.get<float>();
    state.pitch = in.get<float>();
    const uint8_t bits = in.get<uint8_t>();
    state.grounded = (bits & 1) != 0;
    state.sprinting = (bits & 2) != 0;
    state.crouched = (bits & 4) != 0;
    state.crouch_held = (bits & 8) != 0;
    state.blocking = (bits & 16) != 0;
    state.combat.reload = (bits & 32) != 0 ? 1.0 : 0.0;
    state.slide = (bits & 64) != 0 ? 1.0f : 0.0f;  // (sliding; how long, not drawn)
    state.stowed = (bits & 128) != 0;
    const uint8_t scanner = in.get<uint8_t>();
    state.jetting = (scanner & 0x80) != 0;
    state.scanner = uint8_t(scanner & 0x7f);
    if (state.scanner > scanner_modes) throw PacketError("bad scanner mode");
    state.roll = in.get<float>();
    state.roll_yaw = in.get<float>();
    state.stagger = in.get<float>();
    state.vehicle = in.get<int8_t>();
    state.seat = in.get<int8_t>();
    state.combat.weapon = in.get<uint8_t>();
    if (state.combat.weapon >= hand_slots) {
        throw PacketError("bad weapon slot");
    }
    state.combat.combo = in.get<int8_t>();
    if (state.combat.combo >= 0) state.combat.combo_time = in.get<float>();
    return state;
}

MoveState get_state(ByteReader& in) {
    MoveState state;
    state.position = get_vec3(in);
    state.velocity = get_vec3(in);
    state.yaw = in.get<float>();
    state.pitch = in.get<float>();
    const uint8_t standing = in.get<uint8_t>();
    state.grounded = (standing & 1) != 0;
    state.on_floor = (standing & 2) != 0;
    state.energy = in.get<double>();
    state.force = in.get<double>();
    state.sprinting = in.get<uint8_t>() != 0;
    const uint8_t posture = in.get<uint8_t>();
    state.crouched = (posture & 1) != 0;
    state.crouch_held = (posture & 2) != 0;
    state.blocking = (posture & 4) != 0;
    state.stowed = (posture & 8) != 0;
    state.jetting = (posture & 16) != 0;
    state.scanner = in.get<uint8_t>();
    if (state.scanner > scanner_modes) throw PacketError("bad scanner mode");
    state.roll = in.get<float>();
    state.roll_yaw = in.get<float>();
    state.slide = in.get<float>();
    state.rolls = in.get<uint8_t>();
    state.parry_window = in.get<float>();
    state.stagger = in.get<float>();
    state.vehicle = in.get<int8_t>();
    state.seat = in.get<int8_t>();
    CombatState& c = state.combat;
    c.weapon = in.get<uint8_t>();
    c.cooldown = in.get<double>();
    c.reload = in.get<double>();
    c.spread = in.get<double>();
    c.idle = in.get<float>();
    c.ammo_credit = uint16_t(std::min<int>(in.get<uint16_t>(), 999));
    for (WeaponState& w : c.weapons) {
        w.rounds = in.get<int16_t>();
        w.reserve = in.get<int16_t>();
        w.heat = in.get<float>();
        const uint8_t flags = in.get<uint8_t>();
        w.overheated = (flags & 1) != 0;
        w.out = (flags & 2) != 0;
        w.shots = uint8_t((flags >> 2) % muzzle_cycle);
        w.reload = in.get<float>();
        w.cooldown = in.get<float>();
    }
    const size_t timers = in.get<uint8_t>();
    if (timers > state.perk_time.size()) throw PacketError("too many perk timers");
    for (size_t i = 0; i < timers; ++i) state.perk_time[i] = in.get<float>();
    state.still = in.get<float>();
    state.planted = in.get<float>();
    {
        const uint8_t packed = in.get<uint8_t>();
        c.burst = uint8_t(packed >> 2);
        c.tactical_held = (packed & 2) != 0;
        c.charge = (packed & 1) != 0 ? in.get<float>() : 0.0f;
    }
    c.combo = in.get<int8_t>();
    if (c.combo >= 0) {
        c.combo_time = in.get<float>();
        c.combo_held = in.get<uint8_t>();
        c.combo_buffered = in.get<uint8_t>();
        for (size_t i = 0; i < c.combo_pressed.size(); ++i) {
            if (c.combo_buffered & (1u << i)) c.combo_pressed[i] = in.get<float>();
        }
    }
    if (c.weapon >= hand_slots) {
        throw PacketError("bad weapon slot");
    }
    return state;
}

void put_input(ByteWriter& out, const MoveInput& input) {
    out.put(input.sequence);
    out.put(input.forward);
    out.put(input.right);
    out.put(input.yaw);
    out.put(input.pitch);
    out.put(input.buttons);
    // The slot in the low bits, stowed and aiming in the top two.
    out.put(uint8_t((input.weapon & 0x3f) | (input.stowed ? 0x40 : 0) | (input.aiming ? 0x80 : 0)));
    out.put(input.scanner);
    out.put(input.view_tick);
    out.put(input.assist);
}

MoveInput get_input(ByteReader& in) {
    MoveInput input;
    input.sequence = in.get<uint32_t>();
    input.forward = in.get<int8_t>();
    input.right = in.get<int8_t>();
    input.yaw = in.get<float>();
    input.pitch = in.get<float>();
    input.buttons = in.get<uint8_t>();
    const uint8_t weapon = in.get<uint8_t>();
    input.weapon = uint8_t(weapon & 0x3f);
    input.stowed = (weapon & 0x40) != 0;
    input.aiming = (weapon & 0x80) != 0;
    input.scanner = in.get<uint8_t>();
    if (input.scanner > scanner_modes) throw PacketError("bad scanner mode");
    input.view_tick = in.get<double>();
    input.assist = in.get<uint32_t>();
    return input;
}

void put_match(ByteWriter& out, const MatchState& m) {
    out.put(uint8_t(m.phase));
    out.put(float(m.time_left));
    out.put(float(m.tickets[0]));
    out.put(float(m.tickets[1]));
    out.put(float(m.scores[0]));
    out.put(float(m.scores[1]));
    out.put(m.score_limit);
    out.put(m.dominant);
    out.put(float(m.victory_left));
    out.put(m.winner);
    out.put(uint8_t(m.posts.size()));
    for (const PostState& post : m.posts) {
        out.put(post.owner);
        out.put(post.holder);
        out.put(post.charge);
        out.put(uint8_t(post.contested));
    }
    out.put(uint16_t(m.powerup_health.size()));
    for (const float health : m.powerup_health) {
        out.put(health);
    }
    out.put(uint16_t(m.doors.size()));
    for (const float open : m.doors) {
        out.put(uint8_t(std::lround(std::clamp(open, 0.0f, 1.0f) * 255)));
    }
    out.put(uint16_t(m.destructibles.size()));
    for (const float health : m.destructibles) {
        out.put(health);
    }
    out.put(uint8_t(std::min<size_t>(m.shields.size(), 255)));
    for (size_t i = 0; i < m.shields.size() && i < 255; ++i) {
        out.put(float(m.shields[i]));
    }
    out.put(m.clock);
    out.put(uint8_t(m.mode));
    out.put(uint8_t(std::min<size_t>(m.flags.size(), 8)));
    for (size_t i = 0; i < m.flags.size() && i < 8; ++i) {
        put_vec3(out, m.flags[i].position);
        out.put(m.flags[i].carrier);
        out.put(uint8_t(m.flags[i].home));
        out.put(m.flags[i].dropped_for);
    }
}

// A character's team: a side's, or the natives' (2).
int8_t get_character_team(ByteReader& in) {
    const int8_t team = in.get<int8_t>();
    if (team < -1 || team > 2) {
        throw PacketError("bad team");
    }
    return team;
}

int8_t get_team(ByteReader& in) {
    const int8_t team = in.get<int8_t>();
    if (team < -1 || team > 1) {
        throw PacketError("bad team");
    }
    return team;
}

// A city battle (docs/CITY_BATTLES.md): its town, area, phase, sides and posts.
void put_city_battle(ByteWriter& out, const CityBattleState& b) {
    out.put(uint8_t(b.phase));
    out.put_string(b.town);
    put_vec3(out, b.center);
    out.put(b.area_radius);
    out.put(b.time_left);
    out.put(b.elapsed);
    for (int s = 0; s < city_battle_sides; ++s) {
        out.put(b.tickets[size_t(s)]);
        out.put(b.fighters[size_t(s)]);
        put_vec3(out, b.staging[size_t(s)]);
    }
    out.put(uint8_t(std::min<size_t>(b.posts.size(), 32)));
    for (size_t i = 0; i < b.posts.size() && i < 32; ++i) {
        const CityPostState& p = b.posts[i];
        out.put_string(p.name);
        put_vec3(out, p.position);
        out.put(p.radius);
        out.put(p.owner);
        out.put(p.holder);
        out.put(p.charge);
        out.put(uint8_t(p.contested));
    }
    // Part 6: a big town's capital ships.
    out.put(uint8_t(std::min<size_t>(b.ships.size(), city_battle_sides)));
    for (size_t i = 0; i < b.ships.size() && i < size_t(city_battle_sides); ++i) {
        out.put(b.ships[i].side);
        put_vec3(out, b.ships[i].at);
        out.put(b.ships[i].yaw);
    }
    out.put(b.winner);
}

CityBattleState get_city_battle(ByteReader& in) {
    CityBattleState b;
    const uint8_t phase = in.get<uint8_t>();
    if (phase > uint8_t(CityPhase::ended)) throw PacketError("bad city battle phase");
    b.phase = CityPhase(phase);
    b.town = in.get_string();
    b.center = get_vec3(in);
    b.area_radius = in.get<float>();
    b.time_left = in.get<float>();
    b.elapsed = in.get<float>();
    for (int s = 0; s < city_battle_sides; ++s) {
        b.tickets[size_t(s)] = in.get<float>();
        b.fighters[size_t(s)] = in.get<uint16_t>();
        b.staging[size_t(s)] = get_vec3(in);
    }
    const size_t posts = in.get<uint8_t>();
    if (posts > 32) throw PacketError("too many city battle posts");
    for (size_t i = 0; i < posts; ++i) {
        CityPostState p;
        p.name = in.get_string();
        p.position = get_vec3(in);
        p.radius = in.get<float>();
        p.owner = in.get<int8_t>();
        p.holder = in.get<int8_t>();
        if (p.owner < -1 || p.owner >= city_battle_sides || p.holder < -1 || p.holder >= city_battle_sides) {
            throw PacketError("bad city battle post side");
        }
        p.charge = in.get<float>();
        p.contested = in.get<uint8_t>() != 0;
        b.posts.push_back(std::move(p));
    }
    const size_t ships = in.get<uint8_t>();
    if (ships > city_battle_sides) throw PacketError("too many city battle ships");
    for (size_t i = 0; i < ships; ++i) {
        CityShipPlacement s;
        s.side = in.get<int8_t>();
        if (s.side < 0 || s.side >= city_battle_sides) throw PacketError("bad city battle ship side");
        s.at = get_vec3(in);
        s.yaw = in.get<float>();
        b.ships.push_back(s);
    }
    b.winner = in.get<int8_t>();
    if (b.winner < -1 || b.winner >= city_battle_sides) throw PacketError("bad city battle winner");
    return b;
}

MatchState get_match(ByteReader& in) {
    MatchState m;
    const uint8_t phase = in.get<uint8_t>();
    if (phase > uint8_t(Phase::ended)) {
        throw PacketError("bad match phase");
    }
    m.phase = Phase(phase);
    m.time_left = in.get<float>();
    m.tickets[0] = in.get<float>();
    m.tickets[1] = in.get<float>();
    m.scores[0] = in.get<float>();
    m.scores[1] = in.get<float>();
    m.score_limit = in.get<uint16_t>();
    m.dominant = get_team(in);
    m.victory_left = in.get<float>();
    m.winner = get_team(in);
    const size_t count = in.get<uint8_t>();
    for (size_t i = 0; i < count; ++i) {
        PostState post;
        post.owner = get_team(in);
        post.holder = get_team(in);
        post.charge = in.get<float>();
        post.contested = in.get<uint8_t>() != 0;
        m.posts.push_back(post);
    }
    const size_t powerups = in.get<uint16_t>();
    m.powerup_health.reserve(powerups);
    for (size_t i = 0; i < powerups; ++i) {
        m.powerup_health.push_back(in.get<float>());
    }
    const size_t doors = in.get<uint16_t>();
    m.doors.reserve(doors);
    for (size_t i = 0; i < doors; ++i) {
        m.doors.push_back(in.get<uint8_t>() / 255.0f);
    }
    const size_t destructibles = in.get<uint16_t>();
    m.destructibles.reserve(destructibles);
    for (size_t i = 0; i < destructibles; ++i) {
        m.destructibles.push_back(in.get<float>());
    }
    const size_t shields = in.get<uint8_t>();
    m.shields.reserve(shields);
    for (size_t i = 0; i < shields; ++i) {
        m.shields.push_back(in.get<float>());
    }
    m.clock = in.get<double>();
    const uint8_t mode = in.get<uint8_t>();
    if (!known_game_mode(mode)) {
        throw PacketError("bad game mode");
    }
    m.mode = GameMode(mode);
    const size_t flags = in.get<uint8_t>();
    if (flags > 8) {
        throw PacketError("too many flags");
    }
    for (size_t i = 0; i < flags; ++i) {
        FlagState flag;
        flag.position = get_vec3(in);
        flag.carrier = in.get<uint32_t>();
        flag.home = in.get<uint8_t>() != 0;
        flag.dropped_for = in.get<float>();
        m.flags.push_back(flag);
    }
    return m;
}

// Stat modifiers in full precision: gear, weapons and triggered perks all feed
// the client's predicted simulation, which must match the server's exactly.
void put_modifiers(ByteWriter& out, const std::vector<StatModifier>& mods) {
    out.put(uint8_t(std::min<size_t>(mods.size(), 64)));
    for (size_t i = 0; i < mods.size() && i < 64; ++i) {
        out.put(uint8_t(mods[i].stat));
        out.put(mods[i].add);
        out.put(mods[i].multiply);
    }
}

std::vector<StatModifier> get_modifiers(ByteReader& in) {
    const size_t n = in.get<uint8_t>();
    if (n > 64) throw PacketError("too many modifiers");
    std::vector<StatModifier> mods;
    mods.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        const uint8_t s = in.get<uint8_t>();
        if (s > uint8_t(last_stat)) {
            throw PacketError("bad stat");
        }
        StatModifier m;
        m.stat = Stat(s);
        m.add = in.get<double>();
        m.multiply = in.get<double>();
        mods.push_back(m);
    }
    return mods;
}

// A loadout's triggered perks (docs/PERKS.md), for its own client to predict with.
void put_triggered(ByteWriter& out, const std::vector<TriggeredPerk>& perks) {
    out.put(uint8_t(std::min<size_t>(perks.size(), max_perk_timers)));
    for (size_t i = 0; i < perks.size() && i < size_t(max_perk_timers); ++i) {
        const TriggeredPerk& p = perks[i];
        out.put_string(p.id);
        out.put_string(p.name);
        out.put(uint8_t(p.trigger));
        for (const double v : {p.after, p.below, p.within, p.chain, p.chance, p.duration, p.cooldown, p.stamina,
                               p.shield, p.cool, p.cloak, p.mark, p.target_duration, p.damage_taken, p.resist}) {
            out.put(v);
        }
        out.put(p.slots);
        out.put(uint8_t(uint8_t(p.reload) | (uint8_t(p.recharge) << 1) | (uint8_t(p.crit) << 2) |
                        (uint8_t(p.one_hit) << 3) | (uint8_t(p.once_per_life) << 4) | (uint8_t(p.aimed) << 5) |
                        (uint8_t(p.signature) << 6)));
        put_modifiers(out, p.stats);
        put_modifiers(out, p.target);
        out.put(uint8_t(std::min<size_t>(p.weapons.size(), 16)));
        for (size_t k = 0; k < p.weapons.size() && k < 16; ++k) {
            out.put(uint8_t(p.weapons[k].field));
            out.put(p.weapons[k].multiply);
        }
    }
}

std::vector<TriggeredPerk> get_triggered(ByteReader& in) {
    std::vector<TriggeredPerk> perks;
    const size_t n = in.get<uint8_t>();
    if (n > size_t(max_perk_timers)) throw PacketError("too many triggered perks");
    for (size_t i = 0; i < n; ++i) {
        TriggeredPerk p;
        p.id = in.get_string();
        p.name = in.get_string();
        const uint8_t trigger = in.get<uint8_t>();
        if (trigger > uint8_t(last_perk_trigger)) throw PacketError("bad perk trigger");
        p.trigger = PerkTrigger(trigger);
        for (double* v : {&p.after, &p.below, &p.within, &p.chain, &p.chance, &p.duration, &p.cooldown, &p.stamina,
                          &p.shield, &p.cool, &p.cloak, &p.mark, &p.target_duration, &p.damage_taken, &p.resist}) {
            *v = in.get<double>();
        }
        p.slots = in.get<uint8_t>();
        const uint8_t flags = in.get<uint8_t>();
        p.reload = (flags & 1) != 0;
        p.recharge = (flags & 2) != 0;
        p.crit = (flags & 4) != 0;
        p.one_hit = (flags & 8) != 0;
        p.once_per_life = (flags & 16) != 0;
        p.aimed = (flags & 32) != 0;
        p.signature = (flags & 64) != 0;
        p.stats = get_modifiers(in);
        p.target = get_modifiers(in);
        const size_t w = in.get<uint8_t>();
        if (w > 16) throw PacketError("too many perk handling changes");
        for (size_t k = 0; k < w; ++k) {
            const uint8_t field = in.get<uint8_t>();
            if (field > uint8_t(WeaponModifier::last_field)) throw PacketError("bad weapon handling");
            p.weapons.push_back({WeaponModifier::Field(field), in.get<double>()});
        }
        perks.push_back(std::move(p));
    }
    return perks;
}

void put_weapon_def(ByteWriter& out, const WeaponDef& w) {
    out.put_string(w.name);
    out.put_string(w.model);
    out.put_string(w.anim_set);
    out.put_string(w.archetype);
    out.put(uint8_t(w.damage_type));
    out.put(uint8_t(w.projectile));
    out.put(int16_t(w.ammo));
    out.put(double(w.shot_delay));
    out.put(int16_t(w.rounds_per_clip));
    out.put(double(w.reload_time));
    out.put(double(w.heat_per_shot));
    out.put(double(w.heat_recover_rate));
    out.put(double(w.heat_threshold));
    out.put(double(w.yaw_spread));
    out.put(double(w.pitch_spread));
    out.put(double(w.spread_per_shot));
    out.put(double(w.spread_recover_rate));
    out.put(double(w.spread_limit));
    out.put(uint8_t(std::clamp(w.shots_per_salvo, 1, 255)));
    out.put(double(w.zoom_min));
    out.put(double(w.zoom_max));
    out.put(uint8_t(w.zoom_first_person));
    out.put(double(w.damage));
    out.put(double(w.bolt_speed));
    out.put(double(w.bolt_gravity));
    out.put(double(w.bolt_life));
    out.put(double(w.damage_transition_delay));
    out.put(double(w.damage_transition_period));
    out.put(double(w.damage_final));
    out.put(double(w.bolt_acceleration));
    out.put(double(w.rebound));
    out.put(double(w.friction));
    out.put(uint8_t(w.explode_on_impact));
    out.put(double(w.fuse));
    out.put(uint8_t(w.timer_on_contact));
    out.put(double(w.trigger_radius));
    out.put(double(w.arm_time));
    out.put(uint8_t(std::clamp(w.trap_shots, 0, 255)));
    out.put(double(w.trap_interval));
    out.put(double(w.heal));
    out.put(double(w.heal_time));
    out.put(double(w.jump));
    out.put(uint8_t(w.jet_hover));
    for (const double v : {w.jet_jump, w.jet_push, w.jet_acceleration, w.jet_fuel_recharge, w.jet_fuel_cost,
                           w.jet_fuel_initial, w.jet_fuel_min}) {
        out.put(v);
    }
    out.put(double(w.shot_elevate));
    out.put(double(w.explosion_damage));
    out.put(double(w.explosion_inner));
    out.put(double(w.explosion_outer));
    out.put(double(w.explosion_push));
    out.put(double(w.push_inner));
    out.put(double(w.push_outer));
    out.put(double(w.melee_range));
    out.put(double(w.melee_arc));
    out.put(double(w.melee_lunge));
    out.put(double(w.melee_stagger));
    out.put(double(w.shield_disrupt));
    out.put(double(w.headshot_multiplier));
    out.put(double(w.crit_chance));
    out.put(double(w.crit_multiplier));
    out.put(double(w.shield_factor));
    out.put(double(w.vehicle_factor));
    out.put(double(w.explosion_vehicle_factor));
    out.put(double(w.swap_time));
    out.put(double(w.recoil));
    out.put(double(w.aim_speed));
    for (const double v : {w.body_multiplier, w.flank_multiplier, w.holster_cooling, w.proximity_fuse, w.block_leak,
                           w.block_cost, w.deflect, w.parry_window, w.combo_stagger, w.knockback}) {
        out.put(v);
    }
    out.put(uint8_t(std::clamp(w.ricochets, 0, 255)));
    out.put(uint8_t(std::clamp(w.pierces, 0, 255)));
    out.put(uint8_t(uint8_t(w.holster_reload) | (uint8_t(w.reload_sprinting) << 1) | (uint8_t(w.fire_rolling) << 2) |
                    (uint8_t(w.riposte) << 3) | (uint8_t(w.unblockable) << 4)));
    // Battlefront II's: bursts, charging, homing, cones, gadgets.
    out.put(uint8_t(std::clamp(w.salvo_count, 1, 255)));
    for (const double v : {w.salvo_delay, w.max_pressed_time, w.lock_on_range, w.turn_rate, w.cone_length, w.cone_angle,
                           w.cone_max_damage, w.cloak_drain, w.deploy_health, w.lock_time, w.lock_on_angle,
                           w.lock_off_angle, w.target_lock_distance, w.target_lock_lose, w.auto_aim_size}) {
        out.put(v);
    }
    out.put(uint8_t(std::clamp(w.max_targets, 0, 255)));
    out.put(uint8_t(uint8_t(w.guided) | (uint8_t(w.trigger_single) << 1) | (uint8_t(w.remote_detonate) << 2) |
                    (uint8_t(w.drone) << 3) | (uint8_t(!w.ai_people) << 4)));
    out.put(w.dispense);
    out.put_string(w.combo);
    out.put_string(w.saber_color);
    out.put(uint8_t(w.hit_effect.has_value()));
    if (w.hit_effect) {
        const HitEffect& e = *w.hit_effect;
        out.put_string(e.id);
        out.put_string(e.name);
        out.put(double(e.chance));
        out.put(double(e.duration));
        out.put(double(e.damage_per_second));
        out.put(uint8_t(e.damage_type));
        put_modifiers(out, e.modifiers);
    }
    for (double c : w.bolt_color) out.put(float(c));
    out.put(float(w.bolt_length));
    out.put(float(w.bolt_width));
    out.put_string(w.bolt_texture);
    out.put(float(w.glow_length));
    out.put(float(w.blur_length));
    for (double c : w.light_color) out.put(float(c));
    out.put(float(w.light_radius));
    out.put_string(w.ordnance_model);
    out.put_string(w.trail_effect);
    out.put_string(w.impact_effect);
    out.put_string(w.explosion_effect);
    out.put_string(w.muzzle_flash);
    for (double c : w.flash_color) out.put(float(c));
    out.put(float(w.flash_length));
    for (double c : w.flash_light_color) out.put(float(c));
    out.put(float(w.flash_light_radius));
    out.put(float(w.flash_light_duration));
    out.put_string(w.fire_sound);
    out.put_string(w.fire_empty_sound);
    out.put_string(w.reload_sound);
    out.put_string(w.overheat_sound);
    out.put_string(w.overheat_stop_sound);
    out.put_string(w.weapon_change_sound);
    out.put_string(w.ordnance_sound);
    out.put_string(w.bounce_sound);
    out.put_string(w.explosion_sound);
    put_modifiers(out, w.modifiers);
}

WeaponDef get_weapon_def(ByteReader& in) {
    WeaponDef w;
    w.name = in.get_string();
    w.model = in.get_string();
    w.anim_set = in.get_string();
    w.archetype = in.get_string();
    const uint8_t dt = in.get<uint8_t>();
    if (dt >= damage_type_count) throw PacketError("bad damage type");
    w.damage_type = DamageType(dt);
    const uint8_t proj = in.get<uint8_t>();
    if (proj > uint8_t(Projectile::jet)) throw PacketError("bad projectile");
    w.projectile = Projectile(proj);
    w.ammo = in.get<int16_t>();
    w.shot_delay = in.get<double>();
    w.rounds_per_clip = in.get<int16_t>();
    w.reload_time = in.get<double>();
    w.heat_per_shot = in.get<double>();
    w.heat_recover_rate = in.get<double>();
    w.heat_threshold = in.get<double>();
    w.yaw_spread = in.get<double>();
    w.pitch_spread = in.get<double>();
    w.spread_per_shot = in.get<double>();
    w.spread_recover_rate = in.get<double>();
    w.spread_limit = in.get<double>();
    w.shots_per_salvo = in.get<uint8_t>();
    w.zoom_min = in.get<double>();
    w.zoom_max = in.get<double>();
    w.zoom_first_person = in.get<uint8_t>() != 0;
    w.damage = in.get<double>();
    w.bolt_speed = in.get<double>();
    w.bolt_gravity = in.get<double>();
    w.bolt_life = in.get<double>();
    w.damage_transition_delay = in.get<double>();
    w.damage_transition_period = in.get<double>();
    w.damage_final = in.get<double>();
    w.bolt_acceleration = in.get<double>();
    w.rebound = in.get<double>();
    w.friction = in.get<double>();
    w.explode_on_impact = in.get<uint8_t>() != 0;
    w.fuse = in.get<double>();
    w.timer_on_contact = in.get<uint8_t>() != 0;
    w.trigger_radius = in.get<double>();
    w.arm_time = in.get<double>();
    w.trap_shots = in.get<uint8_t>();
    w.trap_interval = in.get<double>();
    w.heal = in.get<double>();
    w.heal_time = in.get<double>();
    w.jump = in.get<double>();
    w.jet_hover = in.get<uint8_t>() != 0;
    for (double* v : {&w.jet_jump, &w.jet_push, &w.jet_acceleration, &w.jet_fuel_recharge, &w.jet_fuel_cost,
                      &w.jet_fuel_initial, &w.jet_fuel_min}) {
        *v = in.get<double>();
    }
    w.shot_elevate = in.get<double>();
    w.explosion_damage = in.get<double>();
    w.explosion_inner = in.get<double>();
    w.explosion_outer = in.get<double>();
    w.explosion_push = in.get<double>();
    w.push_inner = in.get<double>();
    w.push_outer = in.get<double>();
    w.melee_range = in.get<double>();
    w.melee_arc = in.get<double>();
    w.melee_lunge = in.get<double>();
    w.melee_stagger = in.get<double>();
    w.shield_disrupt = in.get<double>();
    w.headshot_multiplier = in.get<double>();
    w.crit_chance = in.get<double>();
    w.crit_multiplier = in.get<double>();
    w.shield_factor = in.get<double>();
    w.vehicle_factor = in.get<double>();
    w.explosion_vehicle_factor = in.get<double>();
    w.swap_time = in.get<double>();
    w.recoil = in.get<double>();
    w.aim_speed = in.get<double>();
    for (double* v : {&w.body_multiplier, &w.flank_multiplier, &w.holster_cooling, &w.proximity_fuse, &w.block_leak,
                      &w.block_cost, &w.deflect, &w.parry_window, &w.combo_stagger, &w.knockback}) {
        *v = in.get<double>();
    }
    w.ricochets = in.get<uint8_t>();
    w.pierces = in.get<uint8_t>();
    {
        const uint8_t flags = in.get<uint8_t>();
        w.holster_reload = (flags & 1) != 0;
        w.reload_sprinting = (flags & 2) != 0;
        w.fire_rolling = (flags & 4) != 0;
        w.riposte = (flags & 8) != 0;
        w.unblockable = (flags & 16) != 0;
    }
    w.salvo_count = std::max<int>(1, in.get<uint8_t>());
    for (double* v : {&w.salvo_delay, &w.max_pressed_time, &w.lock_on_range, &w.turn_rate, &w.cone_length,
                      &w.cone_angle, &w.cone_max_damage, &w.cloak_drain, &w.deploy_health, &w.lock_time,
                      &w.lock_on_angle, &w.lock_off_angle, &w.target_lock_distance, &w.target_lock_lose,
                      &w.auto_aim_size}) {
        *v = in.get<double>();
    }
    w.max_targets = in.get<uint8_t>();
    {
        const uint8_t flags = in.get<uint8_t>();
        w.guided = (flags & 1) != 0;
        w.trigger_single = (flags & 2) != 0;
        w.remote_detonate = (flags & 4) != 0;
        w.drone = (flags & 8) != 0;
        w.ai_people = (flags & 16) == 0;
    }
    w.dispense = in.get<uint8_t>();
    w.combo = in.get_string();
    w.saber_color = in.get_string();
    if (in.get<uint8_t>() != 0) {
        HitEffect e;
        e.id = in.get_string();
        e.name = in.get_string();
        e.chance = in.get<double>();
        e.duration = in.get<double>();
        e.damage_per_second = in.get<double>();
        const uint8_t et = in.get<uint8_t>();
        if (et >= damage_type_count) throw PacketError("bad effect damage type");
        e.damage_type = DamageType(et);
        e.modifiers = get_modifiers(in);
        w.hit_effect = std::move(e);
    }
    for (double& c : w.bolt_color) c = in.get<float>();
    w.bolt_length = in.get<float>();
    w.bolt_width = in.get<float>();
    w.bolt_texture = in.get_string();
    w.glow_length = in.get<float>();
    w.blur_length = in.get<float>();
    for (double& c : w.light_color) c = in.get<float>();
    w.light_radius = in.get<float>();
    w.ordnance_model = in.get_string();
    w.trail_effect = in.get_string();
    w.impact_effect = in.get_string();
    w.explosion_effect = in.get_string();
    w.muzzle_flash = in.get_string();
    for (double& c : w.flash_color) c = in.get<float>();
    w.flash_length = in.get<float>();
    for (double& c : w.flash_light_color) c = in.get<float>();
    w.flash_light_radius = in.get<float>();
    w.flash_light_duration = in.get<float>();
    w.fire_sound = in.get_string();
    w.fire_empty_sound = in.get_string();
    w.reload_sound = in.get_string();
    w.overheat_sound = in.get_string();
    w.overheat_stop_sound = in.get_string();
    w.weapon_change_sound = in.get_string();
    w.ordnance_sound = in.get_string();
    w.bounce_sound = in.get_string();
    w.explosion_sound = in.get_string();
    w.modifiers = get_modifiers(in);
    return w;
}

void put_char_loadout(ByteWriter& out, const CharacterLoadout& lo) {
    out.put(uint8_t(lo.slot_index));
    out.put_string(lo.name);
    out.put(lo.primary_id);
    out.put(lo.sidearm_id);
    out.put(lo.secondary_id);
    out.put(uint8_t(std::min<size_t>(lo.gear_ids.size(), 32)));
    for (const auto& [k, v] : lo.gear_ids) {
        out.put_string(k);
        out.put(v);
    }
    out.put(uint8_t(std::min<size_t>(lo.appearance_ids.size(), 32)));
    for (const auto& [k, v] : lo.appearance_ids) {
        out.put_string(k);
        out.put(v);
    }
    out.put_string(lo.companion);
    // Its hidden Cosmetic Override slots (bug report 318, protocol 165).
    const size_t hn = std::min<size_t>(lo.appearance_hidden.size(), 16);
    out.put(uint8_t(hn));
    size_t written = 0;
    for (const std::string& slot : lo.appearance_hidden) {
        if (written++ == hn) break;
        out.put_string(slot);
    }
}

CharacterLoadout get_char_loadout(ByteReader& in) {
    CharacterLoadout lo;
    lo.slot_index = in.get<uint8_t>();
    if (lo.slot_index >= max_character_loadouts) {
        throw PacketError("bad loadout slot");
    }
    lo.name = in.get_string();
    lo.primary_id = in.get<uint64_t>();
    lo.sidearm_id = in.get<uint64_t>();
    lo.secondary_id = in.get<uint64_t>();
    const size_t gn = in.get<uint8_t>();
    for (size_t i = 0; i < gn; ++i) {
        const std::string k = in.get_string();
        lo.gear_ids[k] = in.get<uint64_t>();
    }
    const size_t an = in.get<uint8_t>();
    for (size_t i = 0; i < an; ++i) {
        const std::string k = in.get_string();
        lo.appearance_ids[k] = in.get<uint64_t>();
    }
    lo.companion = in.get_string();
    const size_t hn = in.get<uint8_t>();
    for (size_t i = 0; i < hn; ++i) lo.appearance_hidden.insert(in.get_string());
    return lo;
}

// Stage 12 (specialist.h).
void put_companion(ByteWriter& out, const CompanionRecord& r) {
    out.put(r.id);
    out.put_string(r.template_id);
    out.put_string(r.name);
    out.put_string(r.origin);
    out.put(float(r.health));
    out.put(float(r.damage));
    out.put(float(r.speed));
    out.put(r.colors);
    out.put(uint8_t(std::min<size_t>(r.modules.size(), 8)));
    for (size_t i = 0; i < r.modules.size() && i < 8; ++i) out.put_string(r.modules[i]);
    out.put(uint8_t(uint8_t(r.mount) | (uint8_t(r.tactical) << 1)));
    // docs/COMPANIONS.md (protocol 153): Mk, grade, lean, sockets, perks.
    out.put(int8_t(std::clamp(r.mark, -1, companion_max_mark)));
    out.put(float(r.mark_xp));
    out.put(uint8_t(r.grade));
    out.put(uint8_t(r.lean));
    out.put(uint8_t(std::clamp(r.sockets, 0, companion_max_sockets)));
    for (int i = 0; i < companion_max_sockets; ++i) {
        out.put_string(i < r.sockets && size_t(i) < r.augments.size() ? r.augments[size_t(i)] : std::string());
    }
    for (const uint8_t p : r.perks) out.put(p);
    out.put(r.behaviors_off);
}

CompanionRecord get_companion(ByteReader& in) {
    CompanionRecord r;
    r.id = in.get<uint64_t>();
    r.template_id = in.get_string();
    r.name = in.get_string();
    r.origin = in.get_string();
    r.health = in.get<float>();
    r.damage = in.get<float>();
    r.speed = in.get<float>();
    r.colors = in.get<uint16_t>();
    const size_t n = in.get<uint8_t>();
    if (n > 8) throw PacketError("too many droid modules");
    for (size_t i = 0; i < n; ++i) r.modules.push_back(in.get_string());
    const uint8_t flags = in.get<uint8_t>();
    r.mount = (flags & 1) != 0;
    r.tactical = (flags & 2) != 0;
    r.mark = std::clamp<int>(in.get<int8_t>(), -1, companion_max_mark);
    r.mark_xp = std::max(0.0f, in.get<float>());
    r.grade = clamp_grade(in.get<uint8_t>());
    r.lean = CompanionLean(std::min<int>(in.get<uint8_t>(), companion_lean_count - 1));
    r.sockets = std::min<int>(in.get<uint8_t>(), companion_max_sockets);
    for (int i = 0; i < companion_max_sockets; ++i) {
        std::string a = in.get_string();
        if (i < r.sockets) r.augments.push_back(std::move(a));
    }
    for (uint8_t& p : r.perks) p = std::min<uint8_t>(in.get<uint8_t>(), 3);
    r.behaviors_off = in.get<uint16_t>();
    return r;
}

void put_listing(ByteWriter& out, const BazaarListing& l) {
    out.put(l.id);
    out.put(l.seller);
    out.put_string(l.seller_name);
    out.put_string(l.shop);
    out.put(l.item.id);
    out.put_string(l.item.def_id);
    out.put(uint8_t(l.item.grade));
    out.put(uint8_t(clamp_mark(l.item.mark)));
    out.put(uint16_t(std::clamp(l.item.quantity, 1, 65535)));
    out.put_string(l.item.custom_name);
    out.put_long_string(l.item.color_json);
    out.put(l.price);
    out.put(l.listed_at);
    out.put(l.vendor);
    out.put_string(l.place);
    put_vec3(out, l.position);
    out.put(uint8_t(l.other_planet));
}

BazaarListing get_listing(ByteReader& in) {
    BazaarListing l;
    l.id = in.get<uint64_t>();
    l.seller = in.get<uint64_t>();
    l.seller_name = in.get_string();
    l.shop = in.get_string();
    l.item.id = in.get<uint64_t>();
    l.item.def_id = in.get_string();
    l.item.grade = clamp_grade(in.get<uint8_t>());
    l.item.mark = clamp_mark(in.get<uint8_t>());
    l.item.quantity = std::max<int>(1, in.get<uint16_t>());
    l.item.custom_name = in.get_string();
    l.item.color_json = in.get_long_string();
    l.price = in.get<int64_t>();
    l.listed_at = in.get<int64_t>();
    l.vendor = in.get<uint64_t>();
    l.place = in.get_string();
    l.position = get_vec3(in);
    l.other_planet = in.get<uint8_t>() != 0;
    return l;
}

void put_field(ByteWriter& out, const FieldState& f) {
    out.put(uint16_t(std::min<size_t>(f.marks.size(), 512)));
    for (size_t i = 0; i < f.marks.size() && i < 512; ++i) {
        out.put(f.marks[i].entity);
        out.put(f.marks[i].remaining);
        out.put(f.marks[i].kind);
    }
    out.put(uint16_t(std::min<size_t>(f.cloaked.size(), 512)));
    for (size_t i = 0; i < f.cloaked.size() && i < 512; ++i) out.put(f.cloaked[i]);
    out.put(uint16_t(std::min<size_t>(f.performers.size(), 512)));
    for (size_t i = 0; i < f.performers.size() && i < 512; ++i) {
        out.put(f.performers[i].entity);
        out.put(f.performers[i].style);
        out.put(f.performers[i].radius);
        out.put_string(f.performers[i].instrument);
        out.put_string(f.performers[i].choice);
    }
    out.put(uint16_t(std::min<size_t>(f.companions.size(), 512)));
    for (size_t i = 0; i < f.companions.size() && i < 512; ++i) {
        out.put(f.companions[i].first);
        out.put(f.companions[i].second);
    }
    out.put(uint16_t(std::min<size_t>(f.hostile_companions.size(), 512)));
    for (size_t i = 0; i < f.hostile_companions.size() && i < 512; ++i) out.put(f.hostile_companions[i]);
    out.put(uint16_t(std::min<size_t>(f.deployables.size(), 512)));
    for (size_t i = 0; i < f.deployables.size() && i < 512; ++i) {
        const FieldDeployable& d = f.deployables[i];
        out.put(d.id);
        out.put(d.kind);
        out.put(d.owner);
        out.put(uint8_t(d.friendly));
        put_vec3(out, d.position);
        out.put(d.radius);
        out.put(d.remaining);
    }
    out.put(uint16_t(std::min<size_t>(f.hazards.size(), 512)));
    for (size_t i = 0; i < f.hazards.size() && i < 512; ++i) {
        const FieldHazard& h = f.hazards[i];
        out.put(h.id);
        out.put_string(h.kind);
        put_vec3(out, h.position);
        out.put(h.radius);
        out.put(h.remaining);
    }
    out.put(uint16_t(std::min<size_t>(f.flair.size(), 512)));
    for (size_t i = 0; i < f.flair.size() && i < 512; ++i) {
        out.put(f.flair[i].first);
        out.put(f.flair[i].second);
    }
    out.put(uint16_t(std::min<size_t>(f.actions.size(), 512)));
    for (size_t i = 0; i < f.actions.size() && i < 512; ++i) {
        const FieldAction& a = f.actions[i];
        out.put(a.entity);
        out.put_string(a.action);
        out.put(a.target);
        put_vec3(out, a.position);
        out.put(a.serial);
        out.put(uint8_t(a.ongoing));
    }
    out.put(uint16_t(std::min<size_t>(f.spectators.size(), 512)));
    for (size_t i = 0; i < f.spectators.size() && i < 512; ++i) out.put(f.spectators[i]);
    out.put(uint16_t(std::min<size_t>(f.quest_prey.size(), 512)));
    for (size_t i = 0; i < f.quest_prey.size() && i < 512; ++i) out.put(f.quest_prey[i]);
}

FieldState get_field(ByteReader& in) {
    FieldState f;
    const auto count = [&](const char* what) {
        const size_t n = in.get<uint16_t>();
        if (n > 512) throw PacketError(std::string("too many field ") + what);
        return n;
    };
    for (size_t i = 0, n = count("marks"); i < n; ++i) {
        FieldMark m;
        m.entity = in.get<uint32_t>();
        m.remaining = in.get<float>();
        m.kind = in.get<uint8_t>();
        f.marks.push_back(m);
    }
    for (size_t i = 0, n = count("cloaks"); i < n; ++i) f.cloaked.push_back(in.get<uint32_t>());
    for (size_t i = 0, n = count("performers"); i < n; ++i) {
        net::FieldPerformer p;
        p.entity = in.get<uint32_t>();
        p.style = in.get<uint8_t>();
        p.radius = in.get<float>();
        p.instrument = in.get_string();
        p.choice = in.get_string();
        f.performers.push_back(p);
    }
    for (size_t i = 0, n = count("companions"); i < n; ++i) {
        const uint32_t entity = in.get<uint32_t>();
        f.companions.emplace_back(entity, in.get<uint32_t>());
    }
    for (size_t i = 0, n = count("hostile companions"); i < n; ++i) f.hostile_companions.push_back(in.get<uint32_t>());
    for (size_t i = 0, n = count("deployables"); i < n; ++i) {
        FieldDeployable d;
        d.id = in.get<uint32_t>();
        d.kind = in.get<uint8_t>();
        d.owner = in.get<uint32_t>();
        d.friendly = in.get<uint8_t>() != 0;
        d.position = get_vec3(in);
        d.radius = in.get<float>();
        d.remaining = in.get<float>();
        f.deployables.push_back(d);
    }
    for (size_t i = 0, n = count("hazards"); i < n; ++i) {
        FieldHazard h;
        h.id = in.get<uint32_t>();
        h.kind = in.get_string();
        h.position = get_vec3(in);
        h.radius = in.get<float>();
        h.remaining = in.get<float>();
        f.hazards.push_back(std::move(h));
    }
    for (size_t i = 0, n = count("flair"); i < n; ++i) {
        const uint32_t entity = in.get<uint32_t>();
        f.flair.emplace_back(entity, in.get<uint16_t>());
    }
    for (size_t i = 0, n = count("actions"); i < n; ++i) {
        FieldAction a;
        a.entity = in.get<uint32_t>();
        a.action = in.get_string();
        a.target = in.get<uint32_t>();
        a.position = get_vec3(in);
        a.serial = in.get<uint8_t>();
        a.ongoing = in.get<uint8_t>() != 0;
        f.actions.push_back(std::move(a));
    }
    for (size_t i = 0, n = count("spectators"); i < n; ++i) f.spectators.push_back(in.get<uint32_t>());
    for (size_t i = 0, n = count("quest prey"); i < n; ++i) f.quest_prey.push_back(in.get<uint32_t>());
    return f;
}

struct Encoder {
    ByteWriter& out;

    void operator()(const Hello& m) {
        out.put(uint8_t(Type::hello));
        out.put_string(m.name);
        out.put(m.ticket);
        out.put(m.team);
        out.put_long_string(m.join_token);
        out.put_string(m.species);
        out.put_string(m.gender);
        out.put_long_string(m.appearance);
        out.put(uint8_t(uint8_t(m.gm) | (uint8_t(m.fresh) << 1)));
    }
    void operator()(const Welcome& m) {
        out.put(uint8_t(Type::welcome));
        out.put(m.entity_id);
        out.put(m.tick_rate);
        out.put(m.server_tick);
        out.put(m.character_id);
        out.put(uint8_t(m.recruiters.size()));
        for (const Recruiter& r : m.recruiters) {
            out.put_string(r.name);
            put_vec3(out, r.position);
            out.put(r.radius);
            out.put(uint8_t(r.kind));
        }
        out.put(uint8_t(std::min<size_t>(m.factions.size(), 16)));
        for (size_t i = 0; i < m.factions.size() && i < 16; ++i) {
            out.put_string(m.factions[i]);
        }
        out.put(uint16_t(std::min<size_t>(m.looks.size(), max_looks)));
        for (size_t i = 0; i < m.looks.size() && i < max_looks; ++i) {
            out.put_string(m.looks[i]);
        }
        out.put(uint8_t(std::min<size_t>(m.quartermasters.size(), 255)));
        for (size_t i = 0; i < m.quartermasters.size() && i < 255; ++i) {
            const Quartermaster& q = m.quartermasters[i];
            out.put_string(q.name);
            out.put_string(q.faction);
            out.put_string(q.town);
            out.put_string(q.town_name);
            put_vec3(out, q.position);
            out.put(q.radius);
        }
        // (Two bytes: a planet's towns have more than 255 trainers, shops and terminals.)
        out.put(uint16_t(std::min<size_t>(m.vendors.size(), 65535)));
        for (size_t i = 0; i < m.vendors.size() && i < 65535; ++i) {
            const Vendor& v = m.vendors[i];
            out.put_string(v.name);
            out.put_string(v.kind);
            put_vec3(out, v.position);
            out.put(v.radius);
            out.put_string(v.detail);
        }
        out.put(uint8_t(std::min<size_t>(m.quest_npcs.size(), 255)));
        for (size_t i = 0; i < m.quest_npcs.size() && i < 255; ++i) {
            const QuestNpc& n = m.quest_npcs[i];
            out.put(n.entity);
            out.put_string(n.name);
            put_vec3(out, n.position);
            out.put(uint8_t(n.giver));
        }
        out.put(uint8_t(std::min<size_t>(m.mission_terminals.size(), 255)));
        for (size_t i = 0; i < m.mission_terminals.size() && i < 255; ++i) {
            const MissionTerminal& t = m.mission_terminals[i];
            out.put_string(t.name);
            out.put_string(t.kind);
            put_vec3(out, t.position);
            out.put(t.radius);
        }
        out.put(uint8_t(std::min<size_t>(m.workbenches.size(), 255)));
        for (size_t i = 0; i < m.workbenches.size() && i < 255; ++i) {
            const Workbench& wb = m.workbenches[i];
            out.put_string(wb.name);
            out.put_string(wb.kind);
            put_vec3(out, wb.position);
            out.put(wb.radius);
        }
        out.put(uint8_t(std::min<size_t>(m.battles.size(), 255)));
        for (size_t i = 0; i < m.battles.size() && i < 255; ++i) {
            const BattleChoice& b = m.battles[i];
            out.put_string(b.id);
            out.put_string(b.name);
            out.put(b.sides);
            out.put(uint8_t(b.space));
            out.put(uint8_t(std::min<size_t>(b.modes.size(), game_mode_count)));
            for (size_t j = 0; j < b.modes.size() && j < game_mode_count; ++j) out.put(b.modes[j]);
        }
        out.put(uint8_t(std::min(m.pads.size(), max_world_pads)));
        for (size_t i = 0; i < m.pads.size() && i < max_world_pads; ++i) {
            const Welcome::Pad& p = m.pads[i];
            put_vec3(out, p.position);
            out.put(p.yaw);
            out.put(p.half_width);
            out.put(p.half_length);
        }
    }
    void operator()(const Refused& m) {
        out.put(uint8_t(Type::refused));
        out.put_string(m.reason);
    }
    void operator()(const InputBatch& m) {
        out.put(uint8_t(Type::input_batch));
        const size_t count = std::min(m.inputs.size(), max_batched_inputs);
        out.put(uint8_t(count));
        for (size_t i = m.inputs.size() - count; i < m.inputs.size(); ++i) {
            put_input(out, m.inputs[i]);
        }
        out.put(m.snapshot_ack);
    }
    void operator()(const Snapshot& m) {
        out.put(uint8_t(Type::snapshot));
        out.put(m.server_tick);
        out.put(m.last_input);
        out.put(uint16_t(m.entities.size()));
        for (const EntityState& entity : m.entities) {
            out.put(entity.id);
            out.put(uint8_t(entity.full_state));
            if (entity.full_state) {
                put_state(out, entity.state);
            } else {
                put_remote_state(out, entity.state);
            }
            out.put(entity.health);
            out.put(entity.max_health);
            out.put(entity.shield);
            out.put(entity.max_shield);
            out.put(uint8_t(entity.life));
            out.put(entity.spawn_count);
            out.put(entity.team);
            out.put(entity.loadout);
            out.put(entity.kills);
            out.put(entity.deaths);
            out.put(entity.captures);
            // A look under 255 in a byte (most); 255, then the look, past that.
            if (entity.look < 255) {
                out.put(uint8_t(entity.look));
            } else {
                out.put(uint8_t(255));
                out.put(entity.look);
            }
            out.put(entity.pose);
            out.put(entity.actor_kind);
            // (Bits 4-6: its PvP side + 1, 0 none; bit 7 a miniboss's gold name.)
            const uint8_t pvp = uint8_t(std::clamp<int>(entity.pvp_side + 1, 0, 7));
            out.put(uint8_t(uint8_t(entity.passive) | (uint8_t(entity.quiet) << 1) | (uint8_t(entity.bot) << 2) |
                            (uint8_t(entity.gm) << 3) | uint8_t(pvp << 4) | (uint8_t(entity.elite) << 7)));
            out.put(entity.colors);
            out.put(entity.scale);
            out.put(entity.species);
            out.put(entity.gender);
            out.put(entity.level);
            out.put(entity.static_key);
            out.put(uint8_t(entity.has_static));
            if (entity.has_static) {
                out.put_string(entity.name);
                out.put_long_string(entity.appearance);
                out.put_string(entity.weapon_model);
                out.put_string(entity.anim_set);
                out.put_string(entity.combo);
                out.put_string(entity.saber);
                out.put_long_string(entity.worn);
            }
        }
        out.put(uint16_t(m.bolts.size()));
        for (const BoltState& bolt : m.bolts) {
            out.put(bolt.id);
            out.put(bolt.owner);
            out.put(bolt.weapon);
            out.put(uint8_t(bolt.kind));
            put_vec3(out, bolt.position);
            put_vec3(out, bolt.velocity);
            // (Its fire point, round muzzle_cycle, in the seven bits over: bug report 265.)
            out.put(uint8_t(uint8_t(bolt.deflected) | uint8_t((bolt.muzzle % muzzle_cycle) << 1)));
        }
        out.put(uint16_t(m.events.size()));
        for (const CombatEvent& event : m.events) {
            out.put(uint8_t(event.kind));
            out.put(event.attacker);
            out.put(event.victim);
            out.put(event.damage);
        }
        out.put(uint16_t(m.explosions.size()));
        for (const Explosion& e : m.explosions) {
            out.put(e.owner);
            out.put(e.weapon);
            put_vec3(out, e.position);
            put_vec3(out, e.normal);
            out.put(e.radius);
            out.put(e.vehicle);
            if (e.vehicle != 0) put_vec3(out, e.offset);
        }
        out.put(uint16_t(m.impacts.size()));
        for (const Impact& imp : m.impacts) {
            out.put(imp.owner);
            out.put(imp.weapon);
            put_vec3(out, imp.position);
            put_vec3(out, imp.normal);
            // (1: a body; 2: a ship's shield; 4: on a vehicle, its id and offset follow.)
            out.put(uint8_t((imp.hit_character ? 1 : 0) | (imp.shield ? 2 : 0) | (imp.vehicle != 0 ? 4 : 0)));
            if (imp.vehicle != 0) {
                out.put(imp.vehicle);
                put_vec3(out, imp.offset);
            }
        }
        out.put(uint16_t(m.pickups.size()));
        for (const PickupState& p : m.pickups) {
            out.put(p.id);
            out.put(uint8_t(p.kind));
            put_vec3(out, p.position);
            out.put(p.time_left);
        }
        out.put(uint16_t(m.targets.size()));
        for (const TargetState& t : m.targets) {
            out.put(t.id);
            out.put_string(t.name);
            put_vec3(out, t.position);
            out.put(t.health);
            out.put(t.max_health);
            out.put(uint8_t(t.alive));
        }
        out.put(uint16_t(m.vehicles.size()));
        for (const VehicleState& v : m.vehicles) {
            out.put(v.id);
            out.put(v.vehicle);
            put_vec3(out, v.position);
            put_vec3(out, v.velocity);
            out.put(v.yaw);
            out.put(v.pitch);
            out.put(v.bank);
            out.put(v.health);
            out.put(v.max_health);
            out.put(v.driver);
            out.put(v.team);
            out.put(uint8_t(v.alive));
            out.put(v.flags);
            out.put(uint8_t(std::min<size_t>(v.gunners.size(), 8)));
            for (size_t g = 0; g < v.gunners.size() && g < 8; ++g) {
                out.put(v.gunners[g]);
            }
            out.put(v.owner);
            out.put(v.towing);
            out.put(v.tow_wraps);
            out.put(v.shield);
            out.put(v.max_shield);
        }
        const uint8_t ccount = uint8_t(std::min<size_t>(m.corpses.size(), 255));
        out.put(ccount);
        for (size_t ci = 0; ci < ccount; ++ci) {
            const CorpseLootState& c = m.corpses[ci];
            out.put(c.entity_id);
            out.put_string(c.name);
            put_vec3(out, c.position);
            out.put(uint8_t(c.remains));
            const uint8_t icount = uint8_t(std::min<size_t>(c.items.size(), 255));
            out.put(icount);
            for (size_t ii = 0; ii < icount; ++ii) {
                out.put(c.items[ii].slot);
                out.put_string(c.items[ii].def_id);
                out.put(uint8_t(c.items[ii].grade));
                out.put(c.items[ii].mark);
                out.put(uint8_t(std::min<int>(c.items[ii].sockets, max_sockets)));
            }
        }
        out.put(uint8_t(m.match.has_value()));
        if (m.match) {
            put_match(out, *m.match);
        }
        out.put(uint8_t(m.city_battle.has_value()));
        if (m.city_battle) {
            put_city_battle(out, *m.city_battle);
        }
        out.put(uint8_t(m.you.queue));
        out.put(m.you.team);
        out.put(m.you.in_queue);
        out.put(m.you.starts_in);
        out.put_string(m.you.battlefield);
        out.put(m.you.notice_id);
        out.put_string(m.you.notice);
        out.put(m.you.credits);
        out.put(m.you.faction_points);
        out.put(m.you.experience);
        out.put(m.you.active_loadout);
        out.put(m.you.switching_loadout);
        out.put(m.you.switch_progress);
        out.put(m.you.combat_level);
        out.put(m.you.extract_progress);
        out.put(m.you.extract_site_x);
        out.put(m.you.extract_site_z);
        out.put(m.you.extract_spacing);
        out.put(m.you.forage_spacing);
        out.put(m.you.inventory_rev);
        out.put(m.you.tactical_next);
        out.put(m.you.target);
        out.put(m.you.missile_target);
        out.put(m.you.missile_lock);
        out.put(m.you.incoming_missile);
        out.put(uint8_t(uint8_t(m.you.admin) | (uint8_t(m.you.gm) << 1) | (uint8_t(m.you.city_fighter) << 2)));
        out.put(m.you.pvp_side);
        out.put(m.you.pvp_kind);
        out.put(m.you.unflag_in);
        out.put(m.you.battle_flag_in);
        out.put(m.you.pick_in);
        put_field(out, m.field);
        out.put(uint8_t(m.ship_classes_sent));
        if (m.ship_classes_sent) {
            out.put(uint8_t(std::min<size_t>(m.ship_classes.size(), 128)));
            for (size_t i = 0; i < m.ship_classes.size() && i < 128; ++i) {
                out.put(m.ship_classes[i].index);
                out.put(m.ship_classes[i].base);
                for (const uint16_t v : m.ship_classes[i].mods) out.put(v);
            }
        }
        out.put(uint8_t(m.next_city_sent));
        if (m.next_city_sent) {
            out.put_string(m.next_city.town);
            put_vec3(out, m.next_city.center);
            out.put(m.next_city.area_radius);
            out.put(m.next_city.starts_in);
        }
        out.put(uint8_t(m.city_fleet_sent));
        if (m.city_fleet_sent) {
            const size_t parts = std::min<size_t>(m.city_fleet_health.size(), World::max_destructibles);
            out.put(uint16_t(parts));
            for (size_t i = 0; i < parts; ++i) out.put(m.city_fleet_health[i]);
            const size_t shields = std::min<size_t>(m.city_fleet_shields.size(), 255);
            out.put(uint8_t(shields));
            for (size_t i = 0; i < shields; ++i) out.put(m.city_fleet_shields[i]);
        }
    }
    void operator()(const Goodbye&) { out.put(uint8_t(Type::goodbye)); }
    void operator()(const SpawnRequest& m) {
        out.put(uint8_t(Type::spawn_request));
        out.put(m.loadout);
        out.put(m.post);
    }
    void operator()(const QueueRequest& m) {
        out.put(uint8_t(Type::queue_request));
        out.put(m.team);
        out.put(m.mode);
        out.put_string(m.battlefield);
    }
    void operator()(const Transfer& m) {
        out.put(uint8_t(Type::transfer));
        out.put(m.address);
        out.put(m.port);
        out.put(m.ticket);
        out.put_string(m.battlefield);
        out.put_string(m.planet);
    }
    void operator()(const InventorySync& m) {
        out.put(uint8_t(Type::inventory_sync));
        out.put(m.revision);
        out.put(uint16_t(m.items.size()));
        for (const ItemInstance& inst : m.items) {
            out.put(inst.id);
            out.put(inst.owner_id);
            out.put_string(inst.def_id);
            out.put(uint8_t(inst.grade));
            out.put(uint8_t(clamp_mark(inst.mark)));
            out.put(uint16_t(std::clamp(inst.quantity, 1, 65535)));
            out.put_string(inst.custom_name);
            out.put_string(inst.color_json);
        }
        out.put(uint8_t(std::min<size_t>(m.loadouts.size(), max_character_loadouts)));
        for (size_t i = 0; i < m.loadouts.size() && i < size_t(max_character_loadouts); ++i) {
            put_char_loadout(out, m.loadouts[i]);
        }
        out.put(uint8_t(std::min<size_t>(m.resolved_loadouts.size(), max_character_loadouts)));
        for (size_t i = 0; i < m.resolved_loadouts.size() && i < size_t(max_character_loadouts); ++i) {
            const Loadout& lo = m.resolved_loadouts[i];
            out.put_string(lo.name);
            for (int s = 0; s < weapon_slots; ++s) {
                const bool has_w = lo.weapons[size_t(s)].has_value();
                out.put(uint8_t(has_w));
                if (has_w) {
                    put_weapon_def(out, *lo.weapons[size_t(s)]);
                }
            }
            out.put(uint8_t(std::min<size_t>(lo.gear.size(), 32)));
            for (size_t gi = 0; gi < lo.gear.size() && gi < 32; ++gi) {
                out.put_string(lo.gear[gi].name);
                out.put_string(lo.gear[gi].slot);
                put_modifiers(out, lo.gear[gi].modifiers);
            }
            out.put_string(lo.armor_class);
            put_triggered(out, lo.triggered);
            // Its ammo pools (-1: not counted), so the client predicts a gun
            // with none left refusing to fire (bug report 189).
            out.put(int32_t(lo.unified_standard_ammo));
            out.put(int32_t(lo.unified_heavy_ammo));
        }
            out.put(m.bank_credits);
        out.put(uint16_t(std::min<size_t>(m.bank_items.size(), 512)));
        for (size_t i = 0; i < m.bank_items.size() && i < 512; ++i) {
            const ItemInstance& inst = m.bank_items[i];
            out.put(inst.id);
            out.put_string(inst.def_id);
            out.put(uint8_t(inst.grade));
            out.put(uint8_t(clamp_mark(inst.mark)));
            out.put(uint16_t(std::clamp(inst.quantity, 1, 65535)));
            out.put_string(inst.custom_name);
            out.put_string(inst.color_json);
        }
        out.put(uint8_t(std::min<size_t>(m.reputation.size(), 32)));
        for (const auto& [faction, rep] : m.reputation) {
            out.put_string(faction);
            out.put(rep);
        }
        out.put(m.slot_spin.serial);
        for (const uint8_t symbol : m.slot_spin.reels) out.put(symbol);
        out.put(m.slot_spin.bet);
        out.put(m.slot_spin.payout);
        out.put(m.slot_spin.lifetime_pulls);
        out.put(m.slot_spin.lifetime_staked);
        out.put(m.slot_spin.lifetime_paid);
        out.put(m.roulette_spin.serial);
        out.put(m.roulette_spin.pocket);
        out.put_string(m.roulette_spin.spot);
        out.put(m.roulette_spin.stake);
        out.put(m.roulette_spin.payout);
        out.put(m.roulette_spin.lifetime_spins);
        out.put(m.roulette_spin.lifetime_staked);
        out.put(m.roulette_spin.lifetime_paid);
        out.put(uint8_t(std::min<size_t>(m.ship_loadouts.size(), ship_loadout_count)));
        for (size_t i = 0; i < m.ship_loadouts.size() && i < size_t(ship_loadout_count); ++i) {
            const ShipLoadout& lo = m.ship_loadouts[i];
            out.put(uint8_t(lo.slot_index));
            out.put_string(lo.name);
            out.put(lo.chassis_id);
            out.put(uint8_t(std::min<size_t>(lo.part_ids.size(), ship_part_slots.size())));
            size_t n = 0;
            for (const auto& [slot, id] : lo.part_ids) {
                if (n++ >= ship_part_slots.size()) break;
                out.put_string(slot);
                out.put(id);
            }
        }
        out.put_string(m.beacon_planet);
        out.put_string(m.beacon_starport);
        out.put_string(m.beacon_here);
    }

    void operator()(const InventoryAck& m) {
        out.put(uint8_t(Type::inventory_ack));
        out.put(m.revision);
    }
    void operator()(const SaveLoadoutRequest& m) {
        out.put(uint8_t(Type::save_loadout));
        put_char_loadout(out, m.loadout);
    }
    void operator()(const SwitchLoadoutRequest& m) {
        out.put(uint8_t(Type::switch_loadout));
        out.put(m.slot);
    }
    void operator()(const ShopBuyRequest& m) {
        out.put(uint8_t(Type::shop_buy));
        out.put_string(m.def_id);
        out.put(uint8_t(m.use_faction_points));
    }
    void operator()(const DestroyItemRequest& m) {
        out.put(uint8_t(Type::destroy_item));
        out.put(m.item_id);
    }
    void operator()(const LootTakeRequest& m) {
        out.put(uint8_t(Type::loot_take));
        out.put(m.corpse_entity);
        out.put(m.slot);
    }
    void operator()(const VendorSellRequest& m) {
        out.put(uint8_t(Type::vendor_sell));
        out.put(m.item_id);
        out.put(uint8_t(m.sell_all_junk));
    }
    void operator()(const UseItemRequest& m) {
        out.put(uint8_t(Type::use_item));
        out.put(m.item_id);
    }
    void operator()(const QuestSync& m) {
        out.put(uint8_t(Type::quest_sync));
        out.put(m.revision);
        out.put(uint8_t(std::min<size_t>(m.active.size(), 64)));
        for (size_t i = 0; i < m.active.size() && i < 64; ++i) {
            put_quest(out, m.active[i]);
        }
        out.put(uint16_t(std::min<size_t>(m.completed.size(), 1024)));
        for (size_t i = 0; i < m.completed.size() && i < 1024; ++i) {
            out.put_string(m.completed[i]);
            out.put_string(i < m.completed_lines.size() ? m.completed_lines[i] : std::string());
        }
        out.put(uint8_t(std::min<size_t>(m.offers.size(), 64)));
        for (size_t i = 0; i < m.offers.size() && i < 64; ++i) {
            put_quest(out, m.offers[i]);
        }
        out.put_string(m.offer_source);
        out.put(m.offer_serial);
        out.put_string(m.offer_note);
        out.put(uint8_t(std::min<size_t>(m.ready_givers.size(), 255)));
        for (size_t i = 0; i < m.ready_givers.size() && i < 255; ++i) {
            out.put_string(m.ready_givers[i]);
            out.put_string(i < m.ready_lines.size() ? m.ready_lines[i] : std::string());
        }
        out.put(uint8_t(std::min<size_t>(m.waiting_givers.size(), 255)));
        for (size_t i = 0; i < m.waiting_givers.size() && i < 255; ++i) {
            out.put_string(m.waiting_givers[i]);
            out.put_string(i < m.waiting_lines.size() ? m.waiting_lines[i] : std::string());
        }
        out.put(uint8_t(std::min<size_t>(m.easy_givers.size(), 255)));
        for (size_t i = 0; i < m.easy_givers.size() && i < 255; ++i) {
            out.put_string(m.easy_givers[i]);
        }
        out.put(uint8_t(std::min<size_t>(m.comms.size(), 16)));
        for (size_t i = 0; i < m.comms.size() && i < 16; ++i) {
            out.put(m.comms[i].id);
            out.put_string(m.comms[i].quest_id);
            out.put_string(m.comms[i].from);
            out.put_long_string(m.comms[i].text);
        }
        out.put(uint8_t(std::min<size_t>(m.collections.size(), 128)));
        for (size_t i = 0; i < m.collections.size() && i < 128; ++i) {
            const CollectionInfo& c = m.collections[i];
            put_quest(out, c.quest);
            const size_t slots = std::min<size_t>(c.quest.steps.size(), 32);
            for (size_t j = 0; j < slots; ++j) {
                out.put(j < c.counts.size() ? c.counts[j] : uint16_t(0));
                out.put(j < c.needs.size() ? c.needs[j] : uint16_t(1));
            }
            out.put(uint8_t((c.open ? 1 : 0) | (c.done ? 2 : 0)));
            out.put_string(c.badge);
        }
        out.put(uint8_t(std::min<size_t>(m.collection_objects.size(), 64)));
        for (size_t i = 0; i < m.collection_objects.size() && i < 64; ++i) {
            put_quest(out, m.collection_objects[i]);
        }
        out.put(uint8_t(std::min<size_t>(m.badges.size(), 255)));
        for (size_t i = 0; i < m.badges.size() && i < 255; ++i) {
            out.put_string(m.badges[i]);
        }
    }
    void operator()(const QuestAck& m) {
        out.put(uint8_t(Type::quest_ack));
        out.put(m.revision);
    }
    void operator()(const QuestRequest& m) {
        out.put(uint8_t(Type::quest_request));
        out.put(uint8_t(m.action));
        out.put(m.target);
        out.put_string(m.quest_id);
    }
    void operator()(const ProfessionSync& m) {
        out.put(uint8_t(Type::profession_sync));
        out.put(m.revision);
        out.put(uint8_t(std::min<size_t>(m.professions.size(), 255)));
        for (size_t i = 0; i < m.professions.size() && i < 255; ++i) {
            const ProfessionProgress& p = m.professions[i];
            out.put_string(p.id);
            out.put(p.xp);
            out.put(uint8_t(p.trained));
            out.put(uint8_t(p.paid));
            for (const std::vector<std::string>* list : {&p.perks, &p.paid_perks}) {
                out.put(uint8_t(std::min<size_t>(list->size(), 16)));
                for (size_t k = 0; k < list->size() && k < 16; ++k) {
                    out.put_string((*list)[k]);
                }
            }
        }
    }
    void operator()(const ProfessionAck& m) {
        out.put(uint8_t(Type::profession_ack));
        out.put(m.revision);
    }
    void operator()(const CraftingSync& m) {
        out.put(uint8_t(Type::crafting_sync));
        out.put(m.revision);
        out.put(uint16_t(std::min<size_t>(m.materials.size(), 65535)));
        for (size_t i = 0; i < m.materials.size() && i < 65535; ++i) {
            out.put_string(m.materials[i].resource_id);
            out.put(m.materials[i].amount);
        }
        out.put(uint16_t(std::min<size_t>(m.presets.size(), 65535)));
        for (size_t i = 0; i < m.presets.size() && i < 65535; ++i) {
            const RecipePreset& p = m.presets[i];
            out.put_string(p.name);
            out.put_string(p.schematic_id);
            out.put(uint8_t(std::min<size_t>(p.resource_ids.size(), 16)));
            for (size_t j = 0; j < p.resource_ids.size() && j < 16; ++j) {
                out.put_string(p.resource_ids[j]);
            }
            out.put(uint8_t(std::min<size_t>(p.enhancement_defs.size(), 8)));
            for (size_t j = 0; j < p.enhancement_defs.size() && j < 8; ++j) {
                out.put_string(p.enhancement_defs[j]);
            }
            out.put(p.exp_quality_pct);
            out.put(p.mark);
        }
        out.put(uint16_t(std::min<size_t>(m.blueprints.size(), 65535)));
        for (size_t i = 0; i < m.blueprints.size() && i < 65535; ++i) {
            out.put_string(m.blueprints[i]);
        }
    }
    void operator()(const CraftingAck& m) {
        out.put(uint8_t(Type::crafting_ack));
        out.put(m.revision);
    }
    void operator()(const GatherRequest& m) {
        out.put(uint8_t(Type::gather_request));
        out.put(uint8_t(m.action));
        out.put(m.category);
        out.put(m.target_id);
        out.put_string(m.resource_id);
        const size_t ids = std::min(m.item_ids.size(), max_salvage_batch);
        out.put(uint16_t(ids));
        for (size_t i = 0; i < ids; ++i) out.put(m.item_ids[i]);
    }
    void operator()(const ServiceRequest& m) {
        out.put(uint8_t(Type::service_request));
        out.put(m.action);
        out.put_string(m.id);
        out.put(m.amount);
        out.put(m.item_id);
    }
    void operator()(const CraftRequest& m) {
        out.put(uint8_t(Type::craft_request));
        out.put(uint8_t(m.action));
        out.put_string(m.schematic_id);
        out.put(uint8_t(std::min<size_t>(m.resource_ids.size(), 16)));
        for (size_t i = 0; i < m.resource_ids.size() && i < 16; ++i) {
            out.put_string(m.resource_ids[i]);
        }
        out.put(uint8_t(std::min<size_t>(m.enhancement_item_ids.size(), 8)));
        for (size_t i = 0; i < m.enhancement_item_ids.size() && i < 8; ++i) {
            out.put(m.enhancement_item_ids[i]);
        }
        out.put(uint8_t(std::min<size_t>(m.enhancement_defs.size(), 8)));
        for (size_t i = 0; i < m.enhancement_defs.size() && i < 8; ++i) {
            out.put_string(m.enhancement_defs[i]);
        }
        out.put(m.exp_quality_pct);
        out.put(m.batch_count);
        out.put_string(m.preset_name);
        out.put(m.mark);
        out.put(m.item_id);
        out.put_string(m.dye_values);
    }
    void operator()(const SpecialistRequest& m) {
        out.put(uint8_t(Type::specialist_request));
        out.put(m.action);
        out.put_string(m.id);
        out.put(m.target);
        put_vec3(out, m.position);
        out.put(m.amount);
        out.put(m.item_id);
        out.put_long_string(m.text);
    }
    void operator()(const SpecialistSync& m) {
        out.put(uint8_t(Type::specialist_sync));
        out.put(m.revision);
        out.put(uint8_t(std::min<size_t>(m.abilities.size(), 64)));
        for (size_t i = 0; i < m.abilities.size() && i < 64; ++i) {
            out.put_string(m.abilities[i].id);
            out.put(m.abilities[i].cooldown);
        }
        out.put(uint8_t(std::min<size_t>(m.effects.size(), 64)));
        for (size_t i = 0; i < m.effects.size() && i < 64; ++i) {
            out.put_string(m.effects[i].id);
            out.put_string(m.effects[i].name);
            out.put(m.effects[i].remaining);
            out.put(m.effects[i].duration);
            out.put(m.effects[i].flags);
            const std::vector<StatModifier>& mods = m.effects[i].modifiers;
            out.put(uint8_t(std::min<size_t>(mods.size(), 16)));
            for (size_t k = 0; k < mods.size() && k < 16; ++k) {
                out.put(uint8_t(mods[k].stat));
                out.put(float(mods[k].add));
                out.put(float(mods[k].multiply));
            }
            out.put(m.effects[i].heal_per_second);
            out.put(m.effects[i].damage_per_second);
            out.put(m.effects[i].damage_type);
        }
        out.put(uint8_t(std::min<size_t>(m.companions.size(), 64)));
        for (size_t i = 0; i < m.companions.size() && i < 64; ++i) put_companion(out, m.companions[i]);
        out.put(m.active_companion);
        out.put(m.companion_entity);
        out.put(m.second_companion);
        out.put(m.second_entity);
        out.put(m.companion_cooldown);
        out.put(m.companion_mode);
        out.put(m.companion_slot);
        out.put(uint8_t(std::min<size_t>(m.samples.size(), 128)));
        for (size_t i = 0; i < m.samples.size() && i < 128; ++i) {
            out.put(m.samples[i].id);
            out.put_string(m.samples[i].template_id);
            out.put(float(m.samples[i].quality));
        }
        out.put(uint8_t(std::min<size_t>(m.bazaar.size(), 40)));
        for (size_t i = 0; i < m.bazaar.size() && i < 40; ++i) put_listing(out, m.bazaar[i]);
        out.put(uint8_t(std::min<size_t>(m.my_listings.size(), 40)));
        for (size_t i = 0; i < m.my_listings.size() && i < 40; ++i) put_listing(out, m.my_listings[i]);
        out.put(uint8_t(std::min<size_t>(m.prices.size(), 40)));
        for (size_t i = 0; i < m.prices.size() && i < 40; ++i) {
            out.put_string(m.prices[i].first);
            const PriceStats& p = m.prices[i].second;
            out.put(int32_t(p.count));
            out.put(p.low);
            out.put(p.high);
            out.put(p.average);
            out.put(p.last);
        }
        out.put(uint8_t(m.performing));
        out.put(uint8_t(m.bounty_flag));
        out.put_string(m.inspiration_choice);
        out.put_string(m.channel);
        out.put(m.channel_remaining);
        out.put(uint16_t(m.slice_jobs.size()));
        for (const SliceJob& j : m.slice_jobs) {
            out.put(j.id);
            out.put(j.owner);
            out.put_string(j.owner_name);
            out.put(j.item_id);
            out.put_string(j.item_name);
            out.put_string(j.slice);
            out.put(j.fee);
            out.put(j.expires);
        }
        out.put(uint8_t(std::min<size_t>(m.planet_control.size(), 32)));
        for (size_t i = 0; i < m.planet_control.size() && i < 32; ++i) {
            out.put_string(m.planet_control[i].planet);
            out.put(m.planet_control[i].side);
            out.put_string(m.planet_control[i].buff);
            out.put_string(m.planet_control[i].detail);
        }
    }
    void operator()(const SpecialistAck& m) {
        out.put(uint8_t(Type::specialist_ack));
        out.put(m.revision);
    }
    void operator()(const ChatSend& m) {
        out.put(uint8_t(Type::chat_send));
        out.put_string(m.text.substr(0, 255));
        out.put(m.target);
    }
    void operator()(const ChatSync& m) {
        out.put(uint8_t(Type::chat_sync));
        const size_t n = std::min<size_t>(m.lines.size(), 32);
        out.put(uint8_t(n));
        for (size_t i = m.lines.size() - n; i < m.lines.size(); ++i) {
            out.put(m.lines[i].id);
            out.put_string(m.lines[i].from);
            out.put_string(m.lines[i].text);
            out.put(uint8_t(m.lines[i].kind));
            out.put(m.lines[i].entity);
        }
    }
    void operator()(const ChatAck& m) {
        out.put(uint8_t(Type::chat_ack));
        out.put(m.id);
    }
    void put_sabacc_cards(const std::vector<SabaccCardState>& cards) {
        out.put(uint8_t(std::min<size_t>(cards.size(), 16)));
        for (size_t i = 0; i < cards.size() && i < 16; ++i) {
            out.put(cards[i].type);
            out.put(cards[i].value);
            out.put(cards[i].counted);
            // (from_hand, the grade above it, its emblems' count above that.)
            const size_t emblems = std::min<size_t>(cards[i].emblems.size(), 3);
            out.put(uint8_t(uint8_t(cards[i].from_hand) | (std::min<uint8_t>(cards[i].grade, 7) << 1) |
                            (uint8_t(emblems) << 4)));
            for (size_t e = 0; e < emblems; ++e) out.put_string(cards[i].emblems[e]);
        }
    }
    void operator()(const SabaccSync& m) {
        out.put(uint8_t(Type::sabacc_sync));
        out.put(m.revision);
        out.put_string(m.table);
        out.put(uint8_t(std::min<size_t>(m.deck.size(), 16)));
        for (size_t i = 0; i < m.deck.size() && i < 16; ++i) out.put_string(m.deck[i]);
        out.put(uint8_t(std::min<size_t>(m.seekers.size(), 16)));
        for (size_t i = 0; i < m.seekers.size() && i < 16; ++i) {
            out.put(m.seekers[i].entity);
            out.put_string(m.seekers[i].name);
            out.put(m.seekers[i].stake);
        }
        out.put(m.seeking);
        out.put_string(m.note);
        out.put(m.game);
        out.put(uint8_t(m.house));
        out.put(uint8_t(m.practice));
        out.put(m.stake);
        out.put_string(m.opponent);
        out.put(m.you);
        out.put(m.turn);
        out.put(m.phase);
        out.put(m.set_number);
        out.put(m.sets_to_win);
        out.put(m.set_end);
        out.put(m.set_winner);
        out.put(m.winner);
        out.put(uint8_t(m.played));
        for (size_t p = 0; p < 2; ++p) {
            put_sabacc_cards(m.boards[p]);
            out.put(uint8_t(m.standing[p]));
            out.put(uint8_t(m.tiebreaker[p]));
            out.put(m.sets[p]);
        }
        put_sabacc_cards(m.hand);
        out.put(m.their_hand);
        out.put(m.turn_left);
        out.put(m.payout);
        out.put(m.next_draw);
    }
    void operator()(const SabaccAck& m) {
        out.put(uint8_t(Type::sabacc_ack));
        out.put(m.revision);
    }
    void operator()(const ArcadeSync& m) {
        out.put(uint8_t(Type::arcade_sync));
        out.put(m.revision);
        out.put(m.game);
        out.put(m.seed);
        out.put_string(m.cabinet);
        out.put(uint8_t(m.over));
        out.put(m.score);
        out.put(m.here_place);
        out.put(m.galaxy_place);
        out.put_string(m.here);
        for (const auto* board : {&m.here_scores, &m.galaxy_scores}) {
            const size_t count = std::min(board->size(), arcade_board_size);
            out.put(uint8_t(count));
            for (size_t i = 0; i < count; ++i) {
                out.put_string((*board)[i].name);
                out.put((*board)[i].score);
            }
        }
        out.put(m.best);
        out.put_string(m.note);
    }
    void operator()(const ArcadeAck& m) {
        out.put(uint8_t(Type::arcade_ack));
        out.put(m.revision);
    }
    void operator()(const ArcadeInput& m) {
        out.put(uint8_t(Type::arcade_input));
        out.put(m.game);
        out.put(m.first);
        const size_t count = std::min(m.steps.size(), max_arcade_input);
        out.put(uint16_t(count));
        for (size_t i = 0; i < count; ++i) out.put(m.steps[i]);
    }
    void operator()(const ArcadeProgress& m) {
        out.put(uint8_t(Type::arcade_progress));
        out.put(m.game);
        out.put(m.steps);
        out.put(m.score);
        out.put(uint8_t(m.over));
    }
    void operator()(const BugReportSend& m) {
        out.put(uint8_t(Type::bug_report));
        out.put_long_string(m.text);
        out.put_long_string(m.context);
        out.put(m.shot_token);
        out.put(m.shot_size);
    }
    void operator()(const BugShotPart& m) {
        out.put(uint8_t(Type::bug_shot_part));
        out.put(m.token);
        out.put(m.offset);
        out.put_blob(m.data);
    }
    void operator()(const BugShotAck& m) {
        out.put(uint8_t(Type::bug_shot_ack));
        out.put(m.token);
        out.put(m.received);
        out.put(uint8_t((m.done ? 1 : 0) | (m.refused ? 2 : 0)));
    }
    void operator()(const PlayerReportSend& m) {
        out.put(uint8_t(Type::player_report));
        out.put_string(m.target);
        out.put(m.reason);
        out.put_long_string(m.text);
    }
    void operator()(const SiteShotSend& m) {
        out.put(uint8_t(Type::site_shot));
        out.put(m.token);
        out.put(m.size);
        out.put_long_string(m.context);
    }
    void operator()(const CareerSync& m) {
        out.put(uint8_t(Type::career_sync));
        out.put(m.revision);
        const size_t count = std::min<size_t>(m.career.size(), 1024);
        out.put(uint16_t(count));
        size_t n = 0;
        for (const auto& [key, value] : m.career) {
            if (n++ == count) break;
            out.put_string(key);
            out.put(value);
        }
    }
    void operator()(const CareerAck& m) {
        out.put(uint8_t(Type::career_ack));
        out.put(m.revision);
    }
    void operator()(const StructureSync& m) {
        out.put(uint8_t(Type::structure_sync));
        out.put(m.revision);
        // The types named once, in a table; each structure by its index there.
        const size_t count = std::min(m.structures.size(), max_structures_synced);
        std::vector<std::string> types;
        std::vector<uint16_t> type_of(count);
        for (size_t i = 0; i < count; ++i) {
            const auto it = std::find(types.begin(), types.end(), m.structures[i].type);
            type_of[i] = uint16_t(it - types.begin());
            if (it == types.end()) types.push_back(m.structures[i].type);
        }
        out.put(uint16_t(types.size()));
        for (const std::string& t : types) out.put_string(t);
        // Owners likewise (a player owns up to ten).
        std::vector<std::string> owners;
        std::vector<uint16_t> owner_of(count);
        for (size_t i = 0; i < count; ++i) {
            const auto it = std::find(owners.begin(), owners.end(), m.structures[i].owner);
            owner_of[i] = uint16_t(it - owners.begin());
            if (it == owners.end()) owners.push_back(m.structures[i].owner);
        }
        out.put(uint16_t(owners.size()));
        for (const std::string& o : owners) out.put_string(o);
        out.put(uint16_t(count));
        for (size_t i = 0; i < count; ++i) {
            const StructureEntry& e = m.structures[i];
            out.put(e.id);
            out.put(type_of[i]);
            out.put(owner_of[i]);
            out.put(float(e.position.x));
            out.put(float(e.position.y));
            out.put(float(e.position.z));
            out.put(e.yaw);
            out.put_string(e.name.substr(0, max_structure_name));
            out.put(e.state);
            out.put(e.ready_in);
            out.put(e.condition);
            out.put(uint8_t(e.locked));
            out.put(e.decor_rev);
        }
        const size_t services = std::min(m.services.size(), max_city_services);
        out.put(uint8_t(services));
        for (size_t i = 0; i < services; ++i) {
            const Vendor& v = m.services[i];
            out.put_string(v.name);
            out.put_string(v.kind);
            put_vec3(out, v.position);
            out.put(v.radius);
            out.put_string(v.detail);
        }
        const size_t cities = std::min(m.cities.size(), max_city_marks);
        out.put(uint8_t(cities));
        for (size_t i = 0; i < cities; ++i) {
            const CityMark& c = m.cities[i];
            out.put_string(c.name);
            put_vec3(out, c.center);
            out.put(c.radius);
            out.put(c.rank);
            out.put(uint8_t((c.registered ? 1 : 0) | (c.settlement ? 2 : 0)));
        }
        const size_t gates = std::min(m.gates.size(), max_gates_synced);
        out.put(uint8_t(gates));
        for (size_t i = 0; i < gates; ++i) {
            const GateInfo& g = m.gates[i];
            out.put_string(g.name);
            put_vec3(out, g.from);
            put_vec3(out, g.to);
            out.put(g.height);
            put_vec3(out, g.outside);
            out.put(uint8_t(g.has_panel));
            put_vec3(out, g.panel);
            out.put_string(g.panel_look);
            out.put(uint8_t(uint8_t(g.shut) | (g.keypad ? 2 : 0)));
        }
        const size_t villagers = std::min(m.villagers.size(), max_villagers_synced);
        out.put(uint8_t(villagers));
        for (size_t i = 0; i < villagers; ++i) {
            const VillagerEntry& v = m.villagers[i];
            out.put(v.structure);
            out.put_string(v.name);
            put_vec3(out, v.position);
            out.put(v.yaw);
            out.put_long_string(v.worn);
        }
    }
    void operator()(const StructureAck& m) {
        out.put(uint8_t(Type::structure_ack));
        out.put(m.revision);
    }
    void operator()(const StructurePlaceRequest& m) {
        out.put(uint8_t(Type::structure_place_request));
        out.put(m.item_id);
        out.put(float(m.position.x));
        out.put(float(m.position.y));
        out.put(float(m.position.z));
        out.put(m.yaw);
        out.put(uint8_t(m.check_only));
        out.put(m.serial);
        out.put(m.move);
        out.put_string(m.type);
        out.put_string(m.owner);
    }
    void operator()(const StructureRequest& m) {
        out.put(uint8_t(Type::structure_request));
        out.put(m.structure);
        out.put(m.action);
        out.put_string(m.text);
        out.put(m.amount);
        out.put_long_string(m.note.substr(0, 2048));
    }
    void operator()(const StructureReply& m) {
        out.put(uint8_t(Type::structure_reply));
        out.put(m.serial);
        out.put(uint8_t(m.ok));
        out.put_long_string(m.message);
        out.put(m.lots_used);
        const size_t count = std::min(m.structures.size(), max_structure_details);
        out.put(uint8_t(count));
        const auto names = [&](const std::vector<std::string>& list) {
            const size_t n = std::min(list.size(), max_structure_list);
            out.put(uint8_t(n));
            for (size_t i = 0; i < n; ++i) out.put_string(list[i]);
        };
        for (size_t i = 0; i < count; ++i) {
            const StructureDetail& d = m.structures[i];
            out.put(d.id);
            out.put_string(d.type);
            out.put_string(d.name);
            out.put_string(d.owner);
            out.put_string(d.planet);
            out.put(float(d.position.x));
            out.put(float(d.position.y));
            out.put(float(d.position.z));
            out.put(d.state);
            out.put(d.condition);
            out.put(uint8_t((d.is_public ? 1 : 0) | (d.residence ? 2 : 0) | (d.can_manage ? 4 : 0) |
                            (d.is_owner ? 8 : 0) | (d.can_collect ? 16 : 0) | (d.can_move ? 32 : 0) |
                            (d.gm ? 64 : 0)));
            out.put(d.pool);
            out.put(d.maintenance);
            out.put(d.repair);
            names(d.admins);
            names(d.entry);
            names(d.bans);
            out.put_string(d.resource);
            out.put_string(d.status);
            out.put(uint8_t(d.running));
            out.put(d.concentration);
            out.put(d.rate);
            out.put(d.power);
            out.put(d.power_draw);
            out.put(d.powered);
            out.put(d.hopper_capacity);
            out.put(d.spawn_ends_in);
            const size_t hopper = std::min(d.hopper.size(), max_hopper_entries);
            out.put(uint8_t(hopper));
            for (size_t k = 0; k < hopper; ++k) {
                out.put_string(d.hopper[k].resource);
                out.put(d.hopper[k].amount);
            }
            names(d.hoppers);
            names(d.vendors);
            out.put(d.grid_supply);
            out.put(d.grid_demand);
            const size_t choices = std::min({d.choices.size(), d.choice_concentration.size(), max_structure_choices});
            out.put(uint8_t(choices));
            for (size_t k = 0; k < choices; ++k) {
                out.put_string(d.choices[k]);
                out.put(d.choice_concentration[k]);
            }
            out.put_string(d.factory_preset);
            out.put_string(d.factory_schematic);
            out.put_string(d.factory_item);
            out.put(d.factory_mark);
            out.put(d.factory_count);
            out.put(d.factory_made);
            out.put(d.factory_supplied);
            out.put(d.factory_progress);
            for (const float o : d.factory_odds) out.put(o);
            const size_t materials = std::min(d.factory_materials.size(), max_hopper_entries);
            out.put(uint8_t(materials));
            for (size_t k = 0; k < materials; ++k) {
                out.put_string(d.factory_materials[k].resource);
                out.put(d.factory_materials[k].amount);
            }
            const size_t modules = std::min(d.factory_modules.size(), max_factory_modules);
            out.put(uint8_t(modules));
            for (size_t k = 0; k < modules; ++k) {
                out.put_string(d.factory_modules[k].item);
                out.put(d.factory_modules[k].per_craft);
                out.put(d.factory_modules[k].held);
            }
            const size_t outputs = std::min(d.output.size(), max_factory_outputs);
            out.put(uint8_t(outputs));
            for (size_t k = 0; k < outputs; ++k) {
                out.put_string(d.output[k].item);
                out.put(d.output[k].grade);
                out.put(d.output[k].mark);
                out.put(d.output[k].quantity);
                out.put(d.output[k].count);
            }
            out.put(d.output_capacity);
            out.put_string(d.city);
            out.put_string(d.civic_note);
            out.put_string(d.villager);
            out.put_string(d.villager_faction);
            out.put(uint8_t((d.may_settle ? 1 : 0) | (d.may_house_villager ? 2 : 0)));
            out.put_long_string(d.appeal.substr(0, 2048));
            out.put(d.appeal_cost);
            out.put(d.appeal_wait);
            out.put(uint8_t(d.is_city_hall));
            if (d.is_city_hall) {
                const StructureDetail::CityHall& c = d.city_hall;
                out.put(c.id);
                out.put_string(c.name);
                out.put_string(c.mayor);
                out.put(uint8_t(c.is_mayor));
                out.put(c.rank);
                out.put_string(c.rank_name);
                out.put(c.citizens);
                out.put(c.next_citizens);
                out.put(c.radius);
                out.put(c.deadline_in);
                out.put(c.update_in);
                const size_t citizens = std::min(c.citizen_names.size(), max_city_citizen_names);
                out.put(uint8_t(citizens));
                for (size_t k = 0; k < citizens; ++k) out.put_string(c.citizen_names[k]);
                const size_t civic = std::min(c.civic.size(), max_city_civic);
                out.put(uint8_t(civic));
                for (size_t k = 0; k < civic; ++k) {
                    out.put_string(c.civic[k].name);
                    out.put_string(c.civic[k].problem);
                }
                out.put(c.warning_in);
                out.put(c.treasury);
                out.put(c.income_tax);
                out.put(c.property_tax);
                out.put(c.sales_tax);
                out.put(c.travel_fee);
                out.put(uint8_t(c.registered));
                out.put(c.weekly_upkeep);
                const size_t ballot = std::min(c.ballot.size(), max_city_candidates);
                out.put(uint8_t(ballot));
                for (size_t k = 0; k < ballot; ++k) {
                    out.put_string(c.ballot[k].name);
                    out.put(c.ballot[k].votes);
                }
                out.put(c.term_in);
                out.put_string(c.my_vote);
                out.put(uint8_t((c.is_citizen ? 1 : 0) | (c.standing ? 2 : 0) | (c.may_stand ? 4 : 0) |
                                (c.is_militia ? 8 : 0) | (c.zoned ? 16 : 0) | (c.may_build ? 32 : 0)));
                for (const std::vector<std::string>* list : {&c.militia, &c.bans, &c.permits}) {
                    const size_t n = std::min(list->size(), max_city_people);
                    out.put(uint8_t(n));
                    for (size_t k = 0; k < n; ++k) out.put_string((*list)[k]);
                }
                out.put_string(c.specialization);
                out.put(c.specialize_in);
                out.put(c.specialization_rank);
                const size_t specs = std::min(c.specializations.size(), max_city_specializations);
                out.put(uint8_t(specs));
                for (size_t k = 0; k < specs; ++k) {
                    const auto& s = c.specializations[k];
                    out.put_string(s.id);
                    out.put_string(s.name);
                    out.put_string(s.effect);
                    out.put(s.upkeep);
                    out.put(uint8_t(s.known));
                }
                const size_t lines = std::min(c.ledger.size(), max_city_ledger_lines);
                out.put(uint8_t(lines));
                for (size_t k = c.ledger.size() - lines; k < c.ledger.size(); ++k) {
                    const auto& l = c.ledger[k];
                    out.put(l.days_ago);
                    out.put_string(l.kind);
                    out.put_string(l.who);
                    out.put(l.amount);
                }
                out.put(uint8_t(c.settlement));
                out.put_string(c.faction);
                const size_t villagers = std::min(c.villagers.size(), max_city_citizen_names);
                out.put(uint8_t(villagers));
                for (size_t k = 0; k < villagers; ++k) out.put_string(c.villagers[k]);
                out.put(c.perk_sales);
                out.put(c.perk_travel);
                out.put(c.perk_build);
                out.put(c.my_standing);
            }
        }
        out.put(uint8_t(m.at_network));
        const size_t resources = std::min(m.resources.size(), max_resource_active);
        out.put(uint8_t(resources));
        for (size_t i = 0; i < resources; ++i) put_resource(m.resources[i]);
    }
    void operator()(const HubEditRequest& m) {
        out.put(uint8_t(Type::hub_edit_request));
        out.put(m.serial);
        out.put(m.action);
        out.put(m.kind);
        out.put(m.index);
        put_vec3(out, m.position);
        out.put(m.yaw);
    }
    void operator()(const HubEditReply& m) {
        out.put(uint8_t(Type::hub_edit_reply));
        out.put(m.serial);
        out.put(uint8_t(m.ok));
        out.put_string(m.message);
        const size_t n = std::min(m.entries.size(), max_hub_edit_entries);
        out.put(uint8_t(n));
        for (size_t i = 0; i < n; ++i) {
            const HubEditEntry& e = m.entries[i];
            out.put(e.kind);
            out.put(e.index);
            out.put_string(e.name);
            put_vec3(out, e.position);
            out.put(e.yaw);
            out.put(uint8_t(e.has_yaw));
            out.put_string(e.file);
            out.put(e.line);
        }
    }
    void operator()(const HubPlaceMoved& m) {
        out.put(uint8_t(Type::hub_place_moved));
        out.put(m.kind);
        out.put(m.index);
        out.put(m.entity);
        put_vec3(out, m.position);
    }
    void put_city_step(const CityQuestStepWire& st) {
        out.put(st.kind);
        out.put_string(st.target);
        out.put_string(st.label);
        out.put(st.count);
        out.put(uint8_t(st.has_where));
        put_vec3(out, st.where);
        out.put(st.radius);
    }
    void operator()(const CityQuestRequest& m) {
        out.put(uint8_t(Type::city_quest_request));
        out.put(m.serial);
        out.put(m.structure);
        out.put(m.piece);
        out.put(m.action);
        out.put(m.quest);
        out.put_string(m.title);
        out.put_string(m.text);
        const size_t steps = std::min<size_t>(m.steps.size(), 8);
        out.put(uint8_t(steps));
        for (size_t i = 0; i < steps; ++i) put_city_step(m.steps[i]);
        out.put(m.credits);
        out.put(m.times);
        out.put(m.tier);
        const size_t items = std::min<size_t>(m.items.size(), 32);
        out.put(uint8_t(items));
        for (size_t i = 0; i < items; ++i) out.put(m.items[i]);
    }
    void operator()(const CityQuestSync& m) {
        out.put(uint8_t(Type::city_quest_sync));
        out.put(m.serial);
        out.put(m.structure);
        out.put(m.piece);
        out.put(uint8_t(m.ok));
        out.put_string(m.message);
        out.put_string(m.city);
        out.put(m.standing);
        out.put(uint8_t(m.citizen));
        out.put(m.mine_posted);
        out.put(m.mine_limit);
        out.put(m.city_posted);
        out.put(m.city_limit);
        out.put(m.xp_left);
        const size_t count = std::min(m.quests.size(), max_city_quest_list);
        out.put(uint16_t(count));
        for (size_t i = 0; i < count; ++i) {
            const CityQuestSync::Entry& e = m.quests[i];
            out.put(e.id);
            out.put_string(e.title);
            out.put_string(e.text);
            out.put_string(e.author);
            out.put(e.credits);
            const size_t items = std::min<size_t>(e.items.size(), 32);
            out.put(uint8_t(items));
            for (size_t k = 0; k < items; ++k) {
                const ItemInstance& inst = e.items[k];
                out.put(inst.id);
                out.put_string(inst.def_id);
                out.put(uint8_t(inst.grade));
                out.put(uint8_t(clamp_mark(inst.mark)));
                out.put(uint16_t(std::clamp(inst.quantity, 1, 65535)));
                out.put_string(inst.custom_name);
                out.put_string(inst.color_json);
            }
            out.put(e.times);
            out.put(e.open);
            out.put(e.tier);
            out.put(e.expires);
            out.put(uint8_t(uint8_t(e.mine) | (uint8_t(e.taken) << 1) | (uint8_t(e.done) << 2)));
            const size_t steps = std::min<size_t>(e.steps.size(), 8);
            out.put(uint8_t(steps));
            for (size_t k = 0; k < steps; ++k) put_city_step(e.steps[k]);
        }
        for (const std::vector<CityQuestSync::Choice>* list : {&m.creatures, &m.villagers}) {
            const size_t n = std::min(list->size(), max_city_quest_choices);
            out.put(uint16_t(n));
            for (size_t i = 0; i < n; ++i) {
                const CityQuestSync::Choice& c = (*list)[i];
                out.put_string(c.id);
                out.put_string(c.name);
                out.put(c.level);
                put_vec3(out, c.where);
            }
        }
    }
    void operator()(const StructurePlaceReply& m) {
        out.put(uint8_t(Type::structure_place_reply));
        out.put(m.serial);
        out.put(uint8_t(m.ok));
        out.put(uint8_t(m.placed));
        out.put_string(m.reason);
        out.put(uint8_t(m.has_blocker));
        if (m.has_blocker) {
            put_vec3(out, m.blocker);
            out.put(m.blocker_radius);
        }
    }
    void operator()(const DecorRequest& m) {
        out.put(uint8_t(Type::decor_request));
        out.put(m.structure);
    }
    void operator()(const DecorSync& m) {
        out.put(uint8_t(Type::decor_sync));
        out.put(m.structure);
        out.put(m.rev);
        // Item ids named once, in a table; each piece by its index there.
        const size_t count = std::min(m.pieces.size(), max_decor_synced);
        std::vector<std::string> defs;
        std::vector<uint16_t> def_of(count);
        for (size_t i = 0; i < count; ++i) {
            const auto it = std::find(defs.begin(), defs.end(), m.pieces[i].def_id);
            def_of[i] = uint16_t(it - defs.begin());
            if (it == defs.end()) defs.push_back(m.pieces[i].def_id);
        }
        out.put(m.quality_total);
        out.put(m.quality_pieces);
        out.put(uint16_t(defs.size()));
        for (const std::string& d : defs) out.put_string(d);
        out.put(uint16_t(count));
        for (size_t i = 0; i < count; ++i) {
            const DecorPiece& p = m.pieces[i];
            out.put(p.id);
            out.put(def_of[i]);
            out.put(p.grade);
            out.put(p.quality);
            out.put_string(p.name);
            out.put(p.cell);
            out.put(float(p.position.x));
            out.put(float(p.position.y));
            out.put(float(p.position.z));
            out.put(p.yaw);
            out.put(p.pitch);
            out.put(p.roll);
        }
    }
    void operator()(const DecorEdit& m) {
        out.put(uint8_t(Type::decor_edit));
        out.put(m.serial);
        out.put(m.structure);
        out.put(m.action);
        out.put(m.id);
        out.put(float(m.position.x));
        out.put(float(m.position.y));
        out.put(float(m.position.z));
        out.put(m.yaw);
        out.put(m.pitch);
        out.put(m.roll);
    }
    void operator()(const DecorReply& m) {
        out.put(uint8_t(Type::decor_reply));
        out.put(m.serial);
        out.put(uint8_t(m.ok));
        out.put(m.piece);
        out.put_string(m.message);
    }
    void operator()(const ContainerRequest& m) {
        out.put(uint8_t(Type::container_request));
        out.put(m.serial);
        out.put(m.structure);
        out.put(m.piece);
        out.put(m.action);
        out.put(m.item);
    }
    void operator()(const ContainerSync& m) {
        out.put(uint8_t(Type::container_sync));
        out.put(m.serial);
        out.put(m.structure);
        out.put(m.piece);
        out.put(uint8_t(m.ok));
        out.put_string(m.message);
        out.put(m.capacity);
        const size_t count = std::min(m.items.size(), max_container_items);
        out.put(uint16_t(count));
        for (size_t i = 0; i < count; ++i) {
            const ItemInstance& inst = m.items[i];
            out.put(inst.id);
            out.put_string(inst.def_id);
            out.put(uint8_t(inst.grade));
            out.put(uint8_t(clamp_mark(inst.mark)));
            out.put(uint16_t(std::clamp(inst.quantity, 1, 65535)));
            out.put_string(inst.custom_name);
            out.put_string(inst.color_json);
        }
    }
    void operator()(const VendorRequest& m) {
        out.put(uint8_t(Type::vendor_request));
        out.put(m.serial);
        out.put(m.structure);
        out.put(m.piece);
        out.put(m.action);
        out.put(m.item);
        out.put(m.amount);
        out.put_string(m.text);
        out.put(m.tier);
    }
    void operator()(const VendorSync& m) {
        out.put(uint8_t(Type::vendor_sync));
        out.put(m.serial);
        out.put(m.structure);
        out.put(m.piece);
        out.put(uint8_t(m.ok));
        out.put_string(m.message);
        out.put_string(m.name);
        out.put_string(m.owner);
        out.put(uint8_t(uint8_t(m.mine) | (uint8_t(m.selling) << 1) | (uint8_t(m.quartermaster) << 2)));
        out.put(m.sales_tax);
        out.put(m.pool);
        out.put(m.upkeep);
        out.put(m.capacity);
        out.put_string(m.look);
        out.put_string(m.city);
        out.put(m.my_standing);
        const size_t count = std::min(m.stock.size(), max_vendor_stock);
        out.put(uint16_t(count));
        for (size_t i = 0; i < count; ++i) {
            const ItemInstance& inst = m.stock[i].item;
            out.put(inst.id);
            out.put_string(inst.def_id);
            out.put(uint8_t(inst.grade));
            out.put(uint8_t(clamp_mark(inst.mark)));
            out.put(uint16_t(std::clamp(inst.quantity, 1, 65535)));
            out.put_string(inst.custom_name);
            out.put_string(inst.color_json);
            out.put(m.stock[i].price);
            out.put(m.stock[i].tier);
        }
    }
    void put_resource(const ResourceDef& r) {
        out.put_string(r.id);
        out.put_string(r.name);
        out.put(uint8_t(r.category));
        out.put_string(r.profession);
        for (const int stat : r.stats) out.put(uint16_t(std::clamp(stat, 0, 1000)));
        out.put(r.seed);
        out.put(float(r.peak_x));
        out.put(float(r.peak_z));
        out.put(float(r.radius));
        out.put(uint8_t(uint8_t(r.legacy) | (uint8_t(r.generator) << 1)));
        out.put_string(r.class_id);
        out.put_string(r.class_name);
        out.put_string(r.planet);
        out.put(r.starts);
        out.put(r.ends);
        const size_t peaks = std::min(r.peaks.size(), max_resource_peaks);
        out.put(uint8_t(peaks));
        for (size_t i = 0; i < peaks; ++i) {
            out.put(float(r.peaks[i].x));
            out.put(float(r.peaks[i].z));
            out.put(float(r.peaks[i].radius));
        }
    }
    void operator()(const ResourceRequest& m) {
        out.put(uint8_t(Type::resource_request));
        out.put(m.active_rev);
        const size_t count = std::min(m.ids.size(), max_resource_ids);
        out.put(uint8_t(count));
        for (size_t i = 0; i < count; ++i) out.put_string(m.ids[i]);
    }
    void operator()(const ResourceReply& m) {
        out.put(uint8_t(Type::resource_reply));
        out.put(m.active_rev);
        out.put(uint8_t(m.has_active));
        const size_t active = std::min(m.active.size(), max_resource_active);
        out.put(uint8_t(active));
        for (size_t i = 0; i < active; ++i) put_resource(m.active[i]);
        const size_t infos = std::min(m.infos.size(), max_resource_ids);
        out.put(uint8_t(infos));
        for (size_t i = 0; i < infos; ++i) put_resource(m.infos[i]);
    }
    void operator()(const TargetRequest& m) {
        out.put(uint8_t(Type::target_request));
        out.put(uint8_t(m.action));
        out.put(m.vehicle);
    }
    void operator()(const GroupSync& m) {
        out.put(uint8_t(Type::group_sync));
        out.put(m.revision);
        out.put_string(m.leader);
        const size_t members = std::min(m.members.size(), group_max_members);
        out.put(uint8_t(members));
        for (size_t i = 0; i < members; ++i) {
            out.put_string(m.members[i].name);
            out.put_string(m.members[i].where);
            out.put(m.members[i].entity);
        }
        out.put_string(m.invite_from);
        const size_t rolls = std::min(m.rolls.size(), max_group_rolls);
        out.put(uint8_t(rolls));
        for (size_t i = 0; i < rolls; ++i) {
            const LootRollState& r = m.rolls[i];
            out.put(r.id);
            out.put_string(r.item.def_id);
            out.put(uint8_t(r.item.grade));
            out.put(uint8_t(clamp_mark(r.item.mark)));
            out.put(uint8_t(std::min<int>(r.item.sockets, max_sockets)));
            out.put(r.seconds_left);
            out.put(r.choice);
            out.put_string(r.from);
        }
        out.put_string(m.trip_from);
        out.put_string(m.trip);
    }
    void operator()(const GroupAck& m) {
        out.put(uint8_t(Type::group_ack));
        out.put(m.revision);
    }
    void operator()(const SocialSync& m) {
        out.put(uint8_t(Type::social_sync));
        out.put(m.revision);
        const size_t friends = std::min(m.friends.size(), friends_max);
        out.put(uint8_t(friends));
        for (size_t i = 0; i < friends; ++i) {
            const FriendState& f = m.friends[i];
            out.put_string(f.name);
            out.put_string(f.where);
            out.put(uint8_t((f.mutual ? 1 : 0) | (f.shown ? 2 : 0)));
            if (f.shown) {
                out.put(f.x);
                out.put(f.z);
            }
        }
        const size_t ignores = std::min(m.ignores.size(), ignores_max);
        out.put(uint8_t(ignores));
        for (size_t i = 0; i < ignores; ++i) out.put_string(m.ignores[i]);
    }
    void operator()(const SocialAck& m) {
        out.put(uint8_t(Type::social_ack));
        out.put(m.revision);
    }
    void operator()(const GroupRequest& m) {
        out.put(uint8_t(Type::group_request));
        out.put(uint8_t(m.action));
        out.put(m.roll_id);
        out.put(uint8_t(m.choice));
    }
    void operator()(const PackedSnapshot& m) {
        out.put(uint8_t(Type::packed_snapshot));
        out.put(m.tick);
        out.put(m.baseline);
        for (const uint8_t b : m.data) {
            out.put(b);
        }
    }
};

} // namespace

const char* report_reason_name(uint8_t reason) {
    switch (ReportReason(reason)) {
    case ReportReason::harassment: return "Harassment or hate speech";
    case ReportReason::offensive_name: return "Offensive name";
    case ReportReason::cheating: return "Cheating or exploits";
    case ReportReason::bots: return "Bots or multiboxing";
    case ReportReason::scamming: return "Scamming";
    case ReportReason::other: break;
    }
    return "Other";
}

std::vector<uint8_t> encode(const Message& message) {
    ByteWriter out;
    out.put(protocol_magic);
    out.put(protocol_version);
    std::visit(Encoder{out}, message);
    return out.data();
}

namespace {

// A ResourceDef as Encoder::put_resource puts it.
ResourceDef read_resource(ByteReader& in) {
    ResourceDef r;
    r.id = in.get_string();
    r.name = in.get_string();
    const uint8_t category = in.get<uint8_t>();
    if (category >= resource_category_count) throw PacketError("bad resource category");
    r.category = ResourceCategory(category);
    r.profession = in.get_string();
    for (int& stat : r.stats) stat = std::min<int>(1000, in.get<uint16_t>());
    r.seed = in.get<uint32_t>();
    r.peak_x = in.get<float>();
    r.peak_z = in.get<float>();
    r.radius = in.get<float>();
    const uint8_t flags = in.get<uint8_t>();
    r.legacy = (flags & 1) != 0;
    r.generator = (flags & 2) != 0;
    r.class_id = in.get_string();
    r.class_name = in.get_string();
    r.planet = in.get_string();
    r.starts = in.get<int64_t>();
    r.ends = in.get<int64_t>();
    const size_t peaks = in.get<uint8_t>();
    if (peaks > max_resource_peaks) throw PacketError("too many resource peaks");
    for (size_t i = 0; i < peaks; ++i) {
        ResourcePeak p;
        p.x = in.get<float>();
        p.z = in.get<float>();
        p.radius = in.get<float>();
        r.peaks.push_back(p);
    }
    return r;
}

} // namespace

Message decode(std::span<const uint8_t> packet) {
    ByteReader in(packet);
    if (in.get<uint16_t>() != protocol_magic) {
        throw PacketError("not a game packet");
    }
    if (const uint16_t version = in.get<uint16_t>(); version != protocol_version) {
        throw PacketError(std::format("protocol version {} (expected {})", version, protocol_version));
    }
    Message message;
    switch (Type(in.get<uint8_t>())) {
    case Type::hello: {
        Hello m;
        m.name = in.get_string();
        m.ticket = in.get<uint64_t>();
        m.team = in.get<int8_t>();
        m.join_token = in.get_long_string();
        m.species = in.get_string();
        m.gender = in.get_string();
        m.appearance = in.get_long_string();
        const uint8_t flags = in.get<uint8_t>();
        m.gm = (flags & 1) != 0;
        m.fresh = (flags & 2) != 0;
        message = m;
        break;
    }
    case Type::welcome: {
        Welcome m;
        m.entity_id = in.get<uint32_t>();
        m.tick_rate = in.get<double>();
        m.server_tick = in.get<uint32_t>();
        m.character_id = in.get<uint64_t>();
        if (!(m.tick_rate >= 1 && m.tick_rate <= 240)) {
            throw PacketError("bad tick rate");
        }
        const size_t recruiters = in.get<uint8_t>();
        for (size_t i = 0; i < recruiters; ++i) {
            Recruiter r;
            r.name = in.get_string();
            r.position = get_vec3(in);
            r.radius = in.get<double>();
            const uint8_t kind = in.get<uint8_t>();
            if (kind > Recruiter::both) {
                throw PacketError("bad terminal kind");
            }
            r.kind = Recruiter::Kind(kind);
            m.recruiters.push_back(r);
        }
        const size_t fcount = in.get<uint8_t>();
        if (fcount > 16) throw PacketError("too many factions");
        for (size_t i = 0; i < fcount; ++i) {
            m.factions.push_back(in.get_string());
        }
        const size_t looks = in.get<uint16_t>();
        if (looks > max_looks) throw PacketError("too many looks");
        for (size_t i = 0; i < looks; ++i) {
            m.looks.push_back(in.get_string());
        }
        const size_t qms = in.get<uint8_t>();
        for (size_t i = 0; i < qms; ++i) {
            Quartermaster q;
            q.name = in.get_string();
            q.faction = in.get_string();
            q.town = in.get_string();
            q.town_name = in.get_string();
            q.position = get_vec3(in);
            q.radius = in.get<double>();
            m.quartermasters.push_back(std::move(q));
        }
        const size_t vs = in.get<uint16_t>();
        for (size_t i = 0; i < vs; ++i) {
            Vendor v;
            v.name = in.get_string();
            v.kind = in.get_string();
            v.position = get_vec3(in);
            v.radius = in.get<double>();
            v.detail = in.get_string();
            m.vendors.push_back(std::move(v));
        }
        const size_t npcs = in.get<uint8_t>();
        for (size_t i = 0; i < npcs; ++i) {
            QuestNpc n;
            n.entity = in.get<uint32_t>();
            n.name = in.get_string();
            n.position = get_vec3(in);
            n.giver = in.get<uint8_t>() != 0;
            m.quest_npcs.push_back(std::move(n));
        }
        const size_t terminals = in.get<uint8_t>();
        for (size_t i = 0; i < terminals; ++i) {
            MissionTerminal t;
            t.name = in.get_string();
            t.kind = in.get_string();
            t.position = get_vec3(in);
            t.radius = in.get<double>();
            m.mission_terminals.push_back(std::move(t));
        }
        const size_t workbenches = in.get<uint8_t>();
        for (size_t i = 0; i < workbenches; ++i) {
            Workbench wb;
            wb.name = in.get_string();
            wb.kind = in.get_string();
            wb.position = get_vec3(in);
            wb.radius = in.get<double>();
            m.workbenches.push_back(std::move(wb));
        }
        const size_t battles = in.get<uint8_t>();
        for (size_t i = 0; i < battles; ++i) {
            BattleChoice b;
            b.id = in.get_string();
            b.name = in.get_string();
            b.sides = in.get<uint8_t>();
            b.space = in.get<uint8_t>() != 0;
            const size_t modes = in.get<uint8_t>();
            if (modes > game_mode_count) throw PacketError("too many game modes");
            for (size_t j = 0; j < modes; ++j) {
                const uint8_t mode = in.get<uint8_t>();
                if (!known_game_mode(mode)) throw PacketError("bad game mode");
                b.modes.push_back(mode);
            }
            m.battles.push_back(std::move(b));
        }
        const size_t pads = in.get<uint8_t>();
        for (size_t i = 0; i < pads; ++i) {
            Welcome::Pad p;
            p.position = get_vec3(in);
            p.yaw = in.get<float>();
            p.half_width = in.get<float>();
            p.half_length = in.get<float>();
            if (!std::isfinite(p.yaw) || !(p.half_width >= 0 && p.half_width < 200) ||
                !(p.half_length >= 0 && p.half_length < 200)) {
                throw PacketError("bad pad");
            }
            m.pads.push_back(p);
        }
        message = m;
        break;
    }
    case Type::input_batch: {
        InputBatch m;
        const size_t count = in.get<uint8_t>();
        if (count > max_batched_inputs) {
            throw PacketError("too many inputs");
        }
        for (size_t i = 0; i < count; ++i) {
            m.inputs.push_back(get_input(in));
        }
        m.snapshot_ack = in.get<uint32_t>();
        message = std::move(m);
        break;
    }
    case Type::snapshot: {
        Snapshot m;
        m.server_tick = in.get<uint32_t>();
        m.last_input = in.get<uint32_t>();
        const size_t count = in.get<uint16_t>();
        for (size_t i = 0; i < count; ++i) {
            EntityState entity;
            entity.id = in.get<uint32_t>();
            entity.full_state = in.get<uint8_t>() != 0;
            entity.state = entity.full_state ? get_state(in) : get_remote_state(in);
            entity.health = in.get<float>();
            entity.max_health = in.get<float>();
            entity.shield = in.get<float>();
            entity.max_shield = in.get<float>();
            const uint8_t life = in.get<uint8_t>();
            if (life > uint8_t(Life::dead)) {
                throw PacketError("bad life state");
            }
            entity.life = Life(life);
            entity.spawn_count = in.get<uint8_t>();
            entity.team = get_character_team(in);
            entity.loadout = in.get<uint8_t>();
            entity.kills = in.get<uint16_t>();
            entity.deaths = in.get<uint16_t>();
            entity.captures = in.get<uint16_t>();
            entity.look = in.get<uint8_t>();
            if (entity.look == 255) entity.look = in.get<uint16_t>();
            entity.pose = in.get<uint8_t>();
            entity.actor_kind = in.get<uint8_t>();
            {
                const uint8_t flags = in.get<uint8_t>();
                entity.passive = (flags & 1) != 0;
                entity.quiet = (flags & 2) != 0;
                entity.bot = (flags & 4) != 0;
                entity.gm = (flags & 8) != 0;
                entity.elite = (flags & 128) != 0;
                const int pvp = (flags >> 4) & 7;
                entity.pvp_side = pvp >= 1 && pvp <= pvp_side_count ? int8_t(pvp - 1) : int8_t(-1);
            }
            entity.colors = in.get<uint16_t>();
            entity.scale = std::max<uint8_t>(1, in.get<uint8_t>());
            entity.species = in.get<uint8_t>();
            if (entity.species >= species_count) {
                throw PacketError("bad species");
            }
            entity.gender = in.get<uint8_t>();
            if (entity.gender > 1) {
                throw PacketError("bad gender");
            }
            entity.level = in.get<uint8_t>();
            entity.static_key = in.get<uint32_t>();
            entity.has_static = in.get<uint8_t>() != 0;
            if (entity.has_static) {
                entity.name = in.get_string();
                entity.appearance = in.get_long_string();
                entity.weapon_model = in.get_string();
                entity.anim_set = in.get_string();
                entity.combo = in.get_string();
                entity.saber = in.get_string();
                entity.worn = in.get_long_string();
            }
            m.entities.push_back(std::move(entity));
        }
        const size_t bolts = in.get<uint16_t>();
        for (size_t i = 0; i < bolts; ++i) {
            BoltState bolt;
            bolt.id = in.get<uint32_t>();
            bolt.owner = in.get<uint32_t>();
            bolt.weapon = in.get<uint8_t>();
            const uint8_t kind = in.get<uint8_t>();
            if (kind > uint8_t(Projectile::melee) && kind != uint8_t(Projectile::saber)) {
                throw PacketError("bad projectile");
            }
            bolt.kind = Projectile(kind);
            bolt.position = get_vec3(in);
            bolt.velocity = get_vec3(in);
            const uint8_t bits = in.get<uint8_t>();
            bolt.deflected = (bits & 1) != 0;
            bolt.muzzle = uint8_t((bits >> 1) % muzzle_cycle);
            m.bolts.push_back(bolt);
        }
        const size_t events = in.get<uint16_t>();
        for (size_t i = 0; i < events; ++i) {
            CombatEvent event;
            const uint8_t kind = in.get<uint8_t>();
            if (kind < CombatEvent::hit || kind > CombatEvent::force) {
                throw PacketError("unknown combat event");
            }
            event.kind = CombatEvent::Kind(kind);
            event.attacker = in.get<uint32_t>();
            event.victim = in.get<uint32_t>();
            event.damage = in.get<float>();
            m.events.push_back(event);
        }
        const size_t explosions = in.get<uint16_t>();
        for (size_t i = 0; i < explosions; ++i) {
            Explosion e;
            e.owner = in.get<uint32_t>();
            e.weapon = in.get<uint8_t>();
            e.position = get_vec3(in);
            e.normal = get_vec3(in);
            e.radius = in.get<float>();
            e.vehicle = in.get<uint32_t>();
            if (e.vehicle != 0) e.offset = get_vec3(in);
            m.explosions.push_back(e);
        }
        const size_t impacts = in.get<uint16_t>();
        for (size_t i = 0; i < impacts; ++i) {
            Impact imp;
            imp.owner = in.get<uint32_t>();
            imp.weapon = in.get<uint8_t>();
            imp.position = get_vec3(in);
            imp.normal = get_vec3(in);
            const uint8_t flags = in.get<uint8_t>();
            imp.hit_character = (flags & 1) != 0;
            imp.shield = (flags & 2) != 0;
            if (flags & 4) {
                imp.vehicle = in.get<uint32_t>();
                imp.offset = get_vec3(in);
            }
            m.impacts.push_back(imp);
        }
        const size_t pickups = in.get<uint16_t>();
        for (size_t i = 0; i < pickups; ++i) {
            PickupState p;
            p.id = in.get<uint32_t>();
            const uint8_t kind = in.get<uint8_t>();
            if (kind >= pickup_kind_count) {
                throw PacketError("bad pickup kind");
            }
            p.kind = PickupKind(kind);
            p.position = get_vec3(in);
            p.time_left = in.get<float>();
            m.pickups.push_back(p);
        }
        const size_t targets = in.get<uint16_t>();
        for (size_t i = 0; i < targets; ++i) {
            TargetState t;
            t.id = in.get<uint32_t>();
            t.name = in.get_string();
            t.position = get_vec3(in);
            t.health = in.get<float>();
            t.max_health = in.get<float>();
            t.alive = in.get<uint8_t>() != 0;
            m.targets.push_back(std::move(t));
        }
        const size_t vehicles = in.get<uint16_t>();
        for (size_t i = 0; i < vehicles; ++i) {
            VehicleState v;
            v.id = in.get<uint32_t>();
            v.vehicle = in.get<uint8_t>();
            v.position = get_vec3(in);
            v.velocity = get_vec3(in);
            v.yaw = in.get<float>();
            v.pitch = in.get<float>();
            v.bank = in.get<float>();
            v.health = in.get<float>();
            v.max_health = in.get<float>();
            v.driver = in.get<uint32_t>();
            v.team = in.get<int8_t>();
            v.alive = in.get<uint8_t>() != 0;
            v.flags = in.get<uint8_t>();
            const size_t gunners = in.get<uint8_t>();
            if (gunners > 8) throw PacketError("too many gunners");
            for (size_t g = 0; g < gunners; ++g) {
                v.gunners.push_back(in.get<uint32_t>());
            }
            v.owner = in.get<uint32_t>();
            v.towing = in.get<uint32_t>();
            v.tow_wraps = in.get<float>();
            v.shield = in.get<float>();
            v.max_shield = in.get<float>();
            m.vehicles.push_back(v);
        }
        const size_t corpses = in.get<uint8_t>();
        for (size_t ci = 0; ci < corpses; ++ci) {
            CorpseLootState c;
            c.entity_id = in.get<uint32_t>();
            c.name = in.get_string();
            c.position = get_vec3(in);
            c.remains = Remains(std::min<uint8_t>(in.get<uint8_t>(), uint8_t(Remains::salvage)));
            const size_t icount = in.get<uint8_t>();
            for (size_t ii = 0; ii < icount; ++ii) {
                LootItemEntry entry;
                entry.slot = in.get<uint8_t>();
                entry.def_id = in.get_string();
                entry.grade = clamp_grade(in.get<uint8_t>());
                entry.mark = uint8_t(clamp_mark(in.get<uint8_t>()));
                entry.sockets = uint8_t(std::min<int>(in.get<uint8_t>(), max_sockets));
                c.items.push_back(std::move(entry));
            }
            m.corpses.push_back(std::move(c));
        }
        if (in.get<uint8_t>() != 0) {
            m.match = get_match(in);
        }
        if (in.get<uint8_t>() != 0) {
            m.city_battle = get_city_battle(in);
        }
        const uint8_t queue = in.get<uint8_t>();
        if (queue > PlayerStatus::queued) {
            throw PacketError("bad queue state");
        }
        m.you.queue = PlayerStatus::Queue(queue);
        // The side queued for: one of a hub's (up to four: the Separatists are 3).
        m.you.team = in.get<int8_t>();
        if (m.you.team < -1 || m.you.team > 3) {
            throw PacketError("bad queued side");
        }
        m.you.in_queue = in.get<uint16_t>();
        m.you.starts_in = in.get<float>();
        m.you.battlefield = in.get_string();
        m.you.notice_id = in.get<uint16_t>();
        m.you.notice = in.get_string();
        m.you.credits = in.get<int64_t>();
        m.you.faction_points = in.get<int64_t>();
        m.you.experience = in.get<int64_t>();
        m.you.active_loadout = in.get<uint8_t>();
        m.you.switching_loadout = in.get<int8_t>();
        m.you.switch_progress = in.get<float>();
        m.you.combat_level = in.get<uint8_t>();
        m.you.extract_progress = in.get<float>();
        m.you.extract_site_x = in.get<float>();
        m.you.extract_site_z = in.get<float>();
        m.you.extract_spacing = in.get<float>();
        m.you.forage_spacing = in.get<float>();
        m.you.inventory_rev = in.get<uint32_t>();
        m.you.tactical_next = in.get<uint8_t>();
        m.you.target = in.get<uint32_t>();
        m.you.missile_target = in.get<uint32_t>();
        m.you.missile_lock = in.get<float>();
        m.you.incoming_missile = in.get<float>();
        {
            const uint8_t privileges = in.get<uint8_t>();
            m.you.admin = (privileges & 1) != 0;
            m.you.gm = (privileges & 2) != 0;
            m.you.city_fighter = (privileges & 4) != 0;
        }
        m.you.pvp_side = in.get<int8_t>();
        if (m.you.pvp_side < -1 || m.you.pvp_side >= pvp_side_count) {
            throw PacketError("bad pvp side");
        }
        m.you.pvp_kind = in.get<uint8_t>();
        if (m.you.pvp_kind > uint8_t(PvpFlagKind::battle)) {
            throw PacketError("bad pvp flag");
        }
        m.you.unflag_in = in.get<uint16_t>();
        m.you.battle_flag_in = in.get<uint16_t>();
        m.you.pick_in = in.get<float>();
        m.field = get_field(in);
        m.ship_classes_sent = in.get<uint8_t>() != 0;
        if (m.ship_classes_sent) {
            const size_t count = in.get<uint8_t>();
            if (count > 128) throw PacketError("too many ship classes");
            for (size_t i = 0; i < count; ++i) {
                Snapshot::ShipClass c;
                c.index = in.get<uint8_t>();
                c.base = in.get<uint8_t>();
                for (uint16_t& v : c.mods) v = in.get<uint16_t>();
                m.ship_classes.push_back(c);
            }
        }
        m.next_city_sent = in.get<uint8_t>() != 0;
        if (m.next_city_sent) {
            m.next_city.town = in.get_string();
            m.next_city.center = get_vec3(in);
            m.next_city.area_radius = in.get<float>();
            m.next_city.starts_in = in.get<uint32_t>();
        }
        m.city_fleet_sent = in.get<uint8_t>() != 0;
        if (m.city_fleet_sent) {
            const size_t parts = in.get<uint16_t>();
            if (parts > World::max_destructibles) throw PacketError("too many city ship parts");
            m.city_fleet_health.resize(parts);
            for (size_t i = 0; i < parts; ++i) m.city_fleet_health[i] = in.get<uint8_t>();
            const size_t shields = in.get<uint8_t>();
            m.city_fleet_shields.resize(shields);
            for (size_t i = 0; i < shields; ++i) m.city_fleet_shields[i] = in.get<uint8_t>();
        }
        message = std::move(m);
        break;
    }
    case Type::goodbye:
        message = Goodbye{};
        break;
    case Type::refused:
        message = Refused{in.get_string()};
        break;
    case Type::spawn_request: {
        SpawnRequest m;
        m.loadout = in.get<uint8_t>();
        m.post = in.get<uint8_t>();
        message = m;
        break;
    }
    case Type::queue_request: {
        QueueRequest m;
        m.team = in.get<int8_t>();
        if (m.team < -1 || m.team > 3) {
            throw PacketError("bad team");
        }
        m.mode = in.get<uint8_t>();
        if (!known_game_mode(m.mode) && m.mode != QueueRequest::any_mode) {
            throw PacketError("bad game mode");
        }
        m.battlefield = in.get_string();
        if (m.battlefield.size() > 64) throw PacketError("bad battlefield");
        message = m;
        break;
    }
    case Type::transfer: {
        Transfer m;
        m.address = in.get<uint32_t>();
        m.port = in.get<uint16_t>();
        m.ticket = in.get<uint64_t>();
        m.battlefield = in.get_string();
        m.planet = in.get_string();
        message = m;
        break;
    }
    case Type::inventory_sync: {
        InventorySync m;
        m.revision = in.get<uint32_t>();
        const size_t icount = in.get<uint16_t>();
        m.items.reserve(icount);
        for (size_t i = 0; i < icount; ++i) {
            ItemInstance inst;
            inst.id = in.get<uint64_t>();
            inst.owner_id = in.get<uint64_t>();
            inst.def_id = in.get_string();
            inst.grade = clamp_grade(in.get<uint8_t>());
            inst.mark = clamp_mark(in.get<uint8_t>());
            inst.quantity = std::max<int>(1, in.get<uint16_t>());
            inst.custom_name = in.get_string();
            inst.color_json = in.get_string();
            m.items.push_back(std::move(inst));
        }
        const size_t lcount = in.get<uint8_t>();
        if (lcount > size_t(max_character_loadouts)) throw PacketError("too many loadouts");
        for (size_t i = 0; i < lcount; ++i) {
            m.loadouts.push_back(get_char_loadout(in));
        }
        const size_t rcount = in.get<uint8_t>();
        if (rcount > size_t(max_character_loadouts)) throw PacketError("too many resolved loadouts");
        for (size_t i = 0; i < rcount; ++i) {
            Loadout lo;
            lo.name = in.get_string();
            for (int s = 0; s < weapon_slots; ++s) {
                if (in.get<uint8_t>() != 0) {
                    lo.weapons[size_t(s)] = get_weapon_def(in);
                }
            }
            const size_t gcount = in.get<uint8_t>();
            for (size_t gi = 0; gi < gcount; ++gi) {
                Gear g;
                g.name = in.get_string();
                g.slot = in.get_string();
                g.modifiers = get_modifiers(in);
                lo.gear.push_back(std::move(g));
            }
            lo.armor_class = in.get_string();
            lo.triggered = get_triggered(in);
            lo.unified_standard_ammo = std::max(-1, in.get<int32_t>());
            lo.unified_heavy_ammo = std::max(-1, in.get<int32_t>());
            m.resolved_loadouts.push_back(std::move(lo));
        }
        m.bank_credits = in.get<int64_t>();
        const size_t bcount = in.get<uint16_t>();
        if (bcount > 512) throw PacketError("too many banked items");
        for (size_t i = 0; i < bcount; ++i) {
            ItemInstance inst;
            inst.id = in.get<uint64_t>();
            inst.def_id = in.get_string();
            inst.grade = clamp_grade(in.get<uint8_t>());
            inst.mark = clamp_mark(in.get<uint8_t>());
            inst.quantity = std::max<int>(1, in.get<uint16_t>());
            inst.custom_name = in.get_string();
            inst.color_json = in.get_string();
            m.bank_items.push_back(std::move(inst));
        }
        const size_t rep_count = in.get<uint8_t>();
        if (rep_count > 32) throw PacketError("too many reputation entries");
        for (size_t i = 0; i < rep_count; ++i) {
            const std::string faction = in.get_string();
            m.reputation[faction] = in.get<int64_t>();
        }
        m.slot_spin.serial = in.get<uint32_t>();
        for (uint8_t& symbol : m.slot_spin.reels) symbol = in.get<uint8_t>();
        m.slot_spin.bet = in.get<int64_t>();
        m.slot_spin.payout = in.get<int64_t>();
        m.slot_spin.lifetime_pulls = in.get<int64_t>();
        m.slot_spin.lifetime_staked = in.get<int64_t>();
        m.slot_spin.lifetime_paid = in.get<int64_t>();
        m.roulette_spin.serial = in.get<uint32_t>();
        m.roulette_spin.pocket = in.get<uint8_t>();
        m.roulette_spin.spot = in.get_string();
        m.roulette_spin.stake = in.get<int64_t>();
        m.roulette_spin.payout = in.get<int64_t>();
        m.roulette_spin.lifetime_spins = in.get<int64_t>();
        m.roulette_spin.lifetime_staked = in.get<int64_t>();
        m.roulette_spin.lifetime_paid = in.get<int64_t>();
        const size_t ships = in.get<uint8_t>();
        if (ships > size_t(ship_loadout_count)) throw PacketError("too many ship loadouts");
        for (size_t i = 0; i < ships; ++i) {
            ShipLoadout lo;
            lo.slot_index = in.get<uint8_t>();
            if (lo.slot_index >= ship_loadout_count) throw PacketError("bad ship loadout slot");
            lo.name = in.get_string();
            lo.chassis_id = in.get<uint64_t>();
            const size_t parts = in.get<uint8_t>();
            if (parts > ship_part_slots.size()) throw PacketError("too many ship parts");
            for (size_t p = 0; p < parts; ++p) {
                const std::string slot = in.get_string();
                lo.part_ids[slot] = in.get<uint64_t>();
            }
            m.ship_loadouts.push_back(std::move(lo));
        }
        m.beacon_planet = in.get_string();
        m.beacon_starport = in.get_string();
        m.beacon_here = in.get_string();
        message = std::move(m);
        break;
    }
    case Type::inventory_ack:
        message = InventoryAck{in.get<uint32_t>()};
        break;
    case Type::save_loadout:
        message = SaveLoadoutRequest{get_char_loadout(in)};
        break;
    case Type::switch_loadout: {
        SwitchLoadoutRequest m;
        m.slot = in.get<uint8_t>();
        if (m.slot >= max_character_loadouts) throw PacketError("bad loadout slot");
        message = m;
        break;
    }
    case Type::shop_buy: {
        ShopBuyRequest m;
        m.def_id = in.get_string();
        m.use_faction_points = in.get<uint8_t>() != 0;
        message = std::move(m);
        break;
    }
    case Type::destroy_item:
        message = DestroyItemRequest{in.get<uint64_t>()};
        break;
    case Type::loot_take: {
        LootTakeRequest m;
        m.corpse_entity = in.get<uint32_t>();
        m.slot = in.get<int8_t>();
        message = m;
        break;
    }
    case Type::vendor_sell: {
        VendorSellRequest m;
        m.item_id = in.get<uint64_t>();
        m.sell_all_junk = in.get<uint8_t>() != 0;
        message = m;
        break;
    }
    case Type::use_item:
        message = UseItemRequest{in.get<uint64_t>()};
        break;
    case Type::quest_sync: {
        QuestSync m;
        m.revision = in.get<uint32_t>();
        const size_t active = in.get<uint8_t>();
        for (size_t i = 0; i < active; ++i) {
            m.active.push_back(get_quest(in));
        }
        const size_t completed = in.get<uint16_t>();
        if (completed > 1024) throw PacketError("too many completed quests");
        for (size_t i = 0; i < completed; ++i) {
            m.completed.push_back(in.get_string());
            m.completed_lines.push_back(in.get_string());
        }
        const size_t offers = in.get<uint8_t>();
        for (size_t i = 0; i < offers; ++i) {
            m.offers.push_back(get_quest(in));
        }
        m.offer_source = in.get_string();
        m.offer_serial = in.get<uint16_t>();
        m.offer_note = in.get_string();
        const size_t ready = in.get<uint8_t>();
        for (size_t i = 0; i < ready; ++i) {
            m.ready_givers.push_back(in.get_string());
            m.ready_lines.push_back(in.get_string());
        }
        const size_t waiting = in.get<uint8_t>();
        for (size_t i = 0; i < waiting; ++i) {
            m.waiting_givers.push_back(in.get_string());
            m.waiting_lines.push_back(in.get_string());
        }
        const size_t easy = in.get<uint8_t>();
        for (size_t i = 0; i < easy; ++i) {
            m.easy_givers.push_back(in.get_string());
        }
        const size_t comms = in.get<uint8_t>();
        if (comms > 16) throw PacketError("too many comms");
        for (size_t i = 0; i < comms; ++i) {
            QuestComm c;
            c.id = in.get<uint32_t>();
            c.quest_id = in.get_string();
            c.from = in.get_string();
            c.text = in.get_long_string();
            m.comms.push_back(std::move(c));
        }
        const size_t collections = in.get<uint8_t>();
        if (collections > 128) throw PacketError("too many collections");
        for (size_t i = 0; i < collections; ++i) {
            CollectionInfo c;
            c.quest = get_quest(in);
            for (size_t j = 0; j < c.quest.steps.size(); ++j) {
                c.counts.push_back(in.get<uint16_t>());
                c.needs.push_back(in.get<uint16_t>());
            }
            const uint8_t flags = in.get<uint8_t>();
            c.open = (flags & 1) != 0;
            c.done = (flags & 2) != 0;
            c.badge = in.get_string();
            m.collections.push_back(std::move(c));
        }
        const size_t objects = in.get<uint8_t>();
        if (objects > 64) throw PacketError("too many collection objects");
        for (size_t i = 0; i < objects; ++i) {
            m.collection_objects.push_back(get_quest(in));
        }
        const size_t badges = in.get<uint8_t>();
        for (size_t i = 0; i < badges; ++i) {
            m.badges.push_back(in.get_string());
        }
        message = std::move(m);
        break;
    }
    case Type::quest_ack:
        message = QuestAck{in.get<uint32_t>()};
        break;
    case Type::quest_request: {
        QuestRequest m;
        const uint8_t action = in.get<uint8_t>();
        if (action > QuestRequest::open) throw PacketError("bad quest action");
        m.action = QuestRequest::Action(action);
        m.target = in.get<uint32_t>();
        m.quest_id = in.get_string();
        message = std::move(m);
        break;
    }
    case Type::profession_sync: {
        ProfessionSync m;
        m.revision = in.get<uint32_t>();
        const size_t count = in.get<uint8_t>();
        for (size_t i = 0; i < count; ++i) {
            ProfessionProgress p;
            p.id = in.get_string();
            p.xp = in.get<int64_t>();
            p.trained = in.get<uint8_t>();
            p.paid = in.get<uint8_t>();
            for (std::vector<std::string>* list : {&p.perks, &p.paid_perks}) {
                const size_t n = in.get<uint8_t>();
                if (n > 16) throw PacketError("too many perks");
                for (size_t k = 0; k < n; ++k) {
                    list->push_back(in.get_string());
                }
            }
            m.professions.push_back(std::move(p));
        }
        message = std::move(m);
        break;
    }
    case Type::profession_ack:
        message = ProfessionAck{in.get<uint32_t>()};
        break;
    case Type::crafting_sync: {
        CraftingSync m;
        m.revision = in.get<uint32_t>();
        const size_t mats = in.get<uint16_t>();
        for (size_t i = 0; i < mats; ++i) {
            MaterialStack st;
            st.resource_id = in.get_string();
            st.amount = in.get<int64_t>();
            m.materials.push_back(std::move(st));
        }
        const size_t presets = in.get<uint16_t>();
        for (size_t i = 0; i < presets; ++i) {
            RecipePreset p;
            p.name = in.get_string();
            p.schematic_id = in.get_string();
            const size_t rcount = in.get<uint8_t>();
            if (rcount > 16) throw PacketError("too many preset resources");
            for (size_t j = 0; j < rcount; ++j) p.resource_ids.push_back(in.get_string());
            const size_t ecount = in.get<uint8_t>();
            if (ecount > 8) throw PacketError("too many preset enhancements");
            for (size_t j = 0; j < ecount; ++j) p.enhancement_defs.push_back(in.get_string());
            p.exp_quality_pct = in.get<uint8_t>();
            p.mark = in.get<uint8_t>();
            m.presets.push_back(std::move(p));
        }
        const size_t blueprints = in.get<uint16_t>();
        for (size_t i = 0; i < blueprints; ++i) m.blueprints.push_back(in.get_string());
        message = std::move(m);
        break;
    }
    case Type::crafting_ack:
        message = CraftingAck{in.get<uint32_t>()};
        break;
    case Type::gather_request: {
        GatherRequest m;
        const uint8_t action = in.get<uint8_t>();
        if (action > uint8_t(GatherRequest::salvage_junk)) throw PacketError("bad gather action");
        m.action = GatherRequest::Action(action);
        m.category = in.get<uint8_t>();
        if (m.category >= resource_category_count) throw PacketError("bad resource category");
        m.target_id = in.get<uint64_t>();
        m.resource_id = in.get_string();
        const uint16_t ids = in.get<uint16_t>();
        if (ids > max_salvage_batch) throw PacketError("too many items to salvage");
        m.item_ids.reserve(ids);
        for (uint16_t i = 0; i < ids; ++i) m.item_ids.push_back(in.get<uint64_t>());
        message = std::move(m);
        break;
    }
    case Type::service_request: {
        ServiceRequest m;
        m.action = in.get<uint8_t>();
        m.id = in.get_string();
        m.amount = in.get<int64_t>();
        m.item_id = in.get<uint64_t>();
        message = std::move(m);
        break;
    }
    case Type::craft_request: {
        CraftRequest m;
        const uint8_t action = in.get<uint8_t>();
        if (action > uint8_t(CraftRequest::fit_augment) || action == 3) throw PacketError("bad craft action");
        m.action = CraftRequest::Action(action);
        m.schematic_id = in.get_string();
        const size_t rcount = in.get<uint8_t>();
        if (rcount > 16) throw PacketError("too many craft resources");
        for (size_t i = 0; i < rcount; ++i) m.resource_ids.push_back(in.get_string());
        const size_t ecount = in.get<uint8_t>();
        if (ecount > 8) throw PacketError("too many craft enhancements");
        for (size_t i = 0; i < ecount; ++i) m.enhancement_item_ids.push_back(in.get<uint64_t>());
        const size_t edcount = in.get<uint8_t>();
        if (edcount > 8) throw PacketError("too many preset enhancements");
        for (size_t i = 0; i < edcount; ++i) m.enhancement_defs.push_back(in.get_string());
        m.exp_quality_pct = in.get<uint8_t>();
        m.batch_count = in.get<uint8_t>();
        m.preset_name = in.get_string();
        m.mark = in.get<uint8_t>();
        m.item_id = in.get<uint64_t>();
        m.dye_values = in.get_string();
        message = std::move(m);
        break;
    }
    case Type::specialist_request: {
        SpecialistRequest m;
        m.action = in.get<uint8_t>();
        if (m.action > uint8_t(SpecialistRequest::pack_companion)) throw PacketError("bad specialist action");
        m.id = in.get_string();
        m.target = in.get<uint32_t>();
        m.position = get_vec3(in);
        m.amount = in.get<int64_t>();
        m.item_id = in.get<uint64_t>();
        m.text = in.get_long_string();
        message = std::move(m);
        break;
    }
    case Type::specialist_sync: {
        SpecialistSync m;
        m.revision = in.get<uint32_t>();
        const size_t an = in.get<uint8_t>();
        if (an > 64) throw PacketError("too many abilities");
        for (size_t i = 0; i < an; ++i) {
            AbilityStatus a;
            a.id = in.get_string();
            a.cooldown = in.get<float>();
            m.abilities.push_back(std::move(a));
        }
        const size_t en = in.get<uint8_t>();
        if (en > 64) throw PacketError("too many effects");
        for (size_t i = 0; i < en; ++i) {
            EffectStatus e;
            e.id = in.get_string();
            e.name = in.get_string();
            e.remaining = in.get<float>();
            e.duration = in.get<float>();
            e.flags = in.get<uint16_t>();
            const size_t mods = in.get<uint8_t>();
            if (mods > 16) throw PacketError("too many effect modifiers");
            for (size_t k = 0; k < mods; ++k) {
                const uint8_t stat = in.get<uint8_t>();
                if (stat > uint8_t(last_stat)) throw PacketError("bad effect stat");
                StatModifier mod;
                mod.stat = Stat(stat);
                mod.add = in.get<float>();
                mod.multiply = in.get<float>();
                e.modifiers.push_back(mod);
            }
            e.heal_per_second = in.get<float>();
            e.damage_per_second = in.get<float>();
            e.damage_type = in.get<uint8_t>();
            m.effects.push_back(std::move(e));
        }
        const size_t cn = in.get<uint8_t>();
        if (cn > 64) throw PacketError("too many companions");
        for (size_t i = 0; i < cn; ++i) m.companions.push_back(get_companion(in));
        m.active_companion = in.get<uint64_t>();
        m.companion_entity = in.get<uint32_t>();
        m.second_companion = in.get<uint64_t>();
        m.second_entity = in.get<uint32_t>();
        m.companion_cooldown = in.get<float>();
        m.companion_mode = in.get<uint8_t>();
        m.companion_slot = in.get<uint64_t>();
        const size_t sn = in.get<uint8_t>();
        if (sn > 128) throw PacketError("too many samples");
        for (size_t i = 0; i < sn; ++i) {
            DnaSample d;
            d.id = in.get<uint64_t>();
            d.template_id = in.get_string();
            d.quality = in.get<float>();
            m.samples.push_back(std::move(d));
        }
        const size_t bn = in.get<uint8_t>();
        if (bn > 40) throw PacketError("too many listings");
        for (size_t i = 0; i < bn; ++i) m.bazaar.push_back(get_listing(in));
        const size_t mn = in.get<uint8_t>();
        if (mn > 40) throw PacketError("too many own listings");
        for (size_t i = 0; i < mn; ++i) m.my_listings.push_back(get_listing(in));
        const size_t pn = in.get<uint8_t>();
        if (pn > 40) throw PacketError("too many prices");
        for (size_t i = 0; i < pn; ++i) {
            std::string def = in.get_string();
            PriceStats p;
            p.count = in.get<int32_t>();
            p.low = in.get<int64_t>();
            p.high = in.get<int64_t>();
            p.average = in.get<int64_t>();
            p.last = in.get<int64_t>();
            m.prices.emplace_back(std::move(def), p);
        }
        m.performing = in.get<uint8_t>() != 0;
        m.bounty_flag = in.get<uint8_t>() != 0;
        m.inspiration_choice = in.get_string();
        m.channel = in.get_string();
        m.channel_remaining = in.get<float>();
        const uint16_t jobs = in.get<uint16_t>();
        for (uint16_t i = 0; i < jobs; ++i) {
            SliceJob j;
            j.id = in.get<uint64_t>();
            j.owner = in.get<uint32_t>();
            j.owner_name = in.get_string();
            j.item_id = in.get<uint64_t>();
            j.item_name = in.get_string();
            j.slice = in.get_string();
            j.fee = in.get<int64_t>();
            j.expires = in.get<double>();
            m.slice_jobs.push_back(std::move(j));
        }
        const size_t planets = in.get<uint8_t>();
        if (planets > 32) throw PacketError("too many planets");
        for (size_t i = 0; i < planets; ++i) {
            PlanetControlStatus p;
            p.planet = in.get_string();
            p.side = in.get<int8_t>();
            p.buff = in.get_string();
            p.detail = in.get_string();
            m.planet_control.push_back(std::move(p));
        }
        message = std::move(m);
        break;
    }
    case Type::specialist_ack:
        message = SpecialistAck{in.get<uint32_t>()};
        break;
    case Type::packed_snapshot: {
        PackedSnapshot m;
        m.tick = in.get<uint32_t>();
        m.baseline = in.get<uint32_t>();
        while (!in.at_end()) {
            m.data.push_back(in.get<uint8_t>());
        }
        message = std::move(m);
        break;
    }
    case Type::chat_send: {
        ChatSend m;
        m.text = in.get_string();
        m.target = in.get<uint32_t>();
        message = std::move(m);
        break;
    }
    case Type::chat_sync: {
        ChatSync m;
        const size_t n = in.get<uint8_t>();
        for (size_t i = 0; i < n; ++i) {
            ChatLine line;
            line.id = in.get<uint32_t>();
            line.from = in.get_string();
            line.text = in.get_string();
            const uint8_t kind = in.get<uint8_t>();
            if (kind > uint8_t(ChatKind::group)) throw PacketError("bad chat kind");
            line.kind = ChatKind(kind);
            line.entity = in.get<uint32_t>();
            m.lines.push_back(std::move(line));
        }
        message = std::move(m);
        break;
    }
    case Type::chat_ack:
        message = ChatAck{in.get<uint32_t>()};
        break;
    case Type::sabacc_sync: {
        const auto get_cards = [&] {
            const size_t count = in.get<uint8_t>();
            if (count > 16) throw PacketError("too many sabacc cards");
            std::vector<SabaccCardState> cards(count);
            for (SabaccCardState& c : cards) {
                c.type = in.get<uint8_t>();
                c.value = in.get<int8_t>();
                c.counted = in.get<int8_t>();
                const uint8_t bits = in.get<uint8_t>();
                c.from_hand = (bits & 1) != 0;
                c.grade = uint8_t((bits >> 1) & 7);
                c.emblems.resize((bits >> 4) & 3);
                for (std::string& e : c.emblems) e = in.get_string();
            }
            return cards;
        };
        SabaccSync m;
        m.revision = in.get<uint32_t>();
        m.table = in.get_string();
        const size_t decks = in.get<uint8_t>();
        if (decks > 16) throw PacketError("too big a sabacc deck");
        m.deck.resize(decks);
        for (std::string& d : m.deck) d = in.get_string();
        const size_t seekers = in.get<uint8_t>();
        if (seekers > 16) throw PacketError("too many sabacc seekers");
        m.seekers.resize(seekers);
        for (SabaccSeeker& sk : m.seekers) {
            sk.entity = in.get<uint32_t>();
            sk.name = in.get_string();
            sk.stake = in.get<int64_t>();
        }
        m.seeking = in.get<int64_t>();
        m.note = in.get_string();
        m.game = in.get<uint32_t>();
        m.house = in.get<uint8_t>() != 0;
        m.practice = in.get<uint8_t>() != 0;
        m.stake = in.get<int64_t>();
        m.opponent = in.get_string();
        m.you = in.get<uint8_t>();
        m.turn = in.get<uint8_t>();
        m.phase = in.get<uint8_t>();
        m.set_number = in.get<uint8_t>();
        m.sets_to_win = in.get<uint8_t>();
        m.set_end = in.get<uint8_t>();
        m.set_winner = in.get<int8_t>();
        m.winner = in.get<int8_t>();
        m.played = in.get<uint8_t>() != 0;
        for (size_t p = 0; p < 2; ++p) {
            m.boards[p] = get_cards();
            m.standing[p] = in.get<uint8_t>() != 0;
            m.tiebreaker[p] = in.get<uint8_t>() != 0;
            m.sets[p] = in.get<uint8_t>();
        }
        m.hand = get_cards();
        m.their_hand = in.get<uint8_t>();
        m.turn_left = in.get<float>();
        m.payout = in.get<int64_t>();
        m.next_draw = in.get<uint8_t>();
        message = std::move(m);
        break;
    }
    case Type::arcade_sync: {
        ArcadeSync m;
        m.revision = in.get<uint32_t>();
        m.game = in.get<uint32_t>();
        m.seed = in.get<uint64_t>();
        m.cabinet = in.get_string();
        m.over = in.get<uint8_t>() != 0;
        m.score = in.get<int64_t>();
        m.here_place = in.get<uint8_t>();
        m.galaxy_place = in.get<uint8_t>();
        m.here = in.get_string();
        for (auto* board : {&m.here_scores, &m.galaxy_scores}) {
            const size_t count = in.get<uint8_t>();
            if (count > arcade_board_size) throw PacketError("too many arcade scores");
            for (size_t i = 0; i < count; ++i) {
                ArcadeSync::Line line;
                line.name = in.get_string();
                line.score = in.get<int64_t>();
                board->push_back(std::move(line));
            }
        }
        m.best = in.get<int64_t>();
        m.note = in.get_string();
        message = std::move(m);
        break;
    }
    case Type::arcade_ack:
        message = ArcadeAck{in.get<uint32_t>()};
        break;
    case Type::arcade_input: {
        ArcadeInput m;
        m.game = in.get<uint32_t>();
        m.first = in.get<uint32_t>();
        const size_t count = in.get<uint16_t>();
        if (count > max_arcade_input) throw PacketError("too many arcade steps");
        for (size_t i = 0; i < count; ++i) m.steps.push_back(in.get<uint16_t>());
        message = std::move(m);
        break;
    }
    case Type::arcade_progress: {
        ArcadeProgress m;
        m.game = in.get<uint32_t>();
        m.steps = in.get<uint32_t>();
        m.score = in.get<int64_t>();
        m.over = in.get<uint8_t>() != 0;
        message = m;
        break;
    }
    case Type::sabacc_ack:
        message = SabaccAck{in.get<uint32_t>()};
        break;
    case Type::career_sync: {
        CareerSync m;
        m.revision = in.get<uint32_t>();
        const size_t count = in.get<uint16_t>();
        if (count > 1024) throw PacketError("too many career entries");
        for (size_t i = 0; i < count; ++i) {
            std::string key = in.get_string();
            m.career[std::move(key)] = in.get<int64_t>();
        }
        message = std::move(m);
        break;
    }
    case Type::career_ack:
        message = CareerAck{in.get<uint32_t>()};
        break;
    case Type::structure_sync: {
        StructureSync m;
        m.revision = in.get<uint32_t>();
        const size_t type_count = in.get<uint16_t>();
        std::vector<std::string> types;
        for (size_t i = 0; i < type_count; ++i) types.push_back(in.get_string());
        const size_t owner_count = in.get<uint16_t>();
        if (owner_count > max_structures_synced) throw PacketError("too many structure owners");
        std::vector<std::string> owners;
        for (size_t i = 0; i < owner_count; ++i) owners.push_back(in.get_string());
        const size_t count = in.get<uint16_t>();
        if (count > max_structures_synced) throw PacketError("too many structures");
        m.structures.reserve(count);
        for (size_t i = 0; i < count; ++i) {
            StructureEntry e;
            e.id = in.get<uint64_t>();
            const size_t type = in.get<uint16_t>();
            if (type >= types.size()) throw PacketError("bad structure type");
            e.type = types[type];
            const size_t owner = in.get<uint16_t>();
            if (owner >= owners.size()) throw PacketError("bad structure owner");
            e.owner = owners[owner];
            e.position.x = in.get<float>();
            e.position.y = in.get<float>();
            e.position.z = in.get<float>();
            e.yaw = in.get<float>();
            if (!std::isfinite(e.yaw)) throw PacketError("bad structure yaw");
            e.name = in.get_string();
            e.state = in.get<uint8_t>();
            e.ready_in = in.get<uint16_t>();
            e.condition = in.get<uint8_t>();
            e.locked = in.get<uint8_t>() != 0;
            e.decor_rev = in.get<uint16_t>();
            m.structures.push_back(std::move(e));
        }
        const size_t services = in.get<uint8_t>();
        for (size_t i = 0; i < services; ++i) {
            Vendor v;
            v.name = in.get_string();
            v.kind = in.get_string();
            v.position = get_vec3(in);
            v.radius = in.get<double>();
            v.detail = in.get_string();
            m.services.push_back(std::move(v));
        }
        const size_t cities = in.get<uint8_t>();
        if (cities > max_city_marks) throw PacketError("too many cities");
        for (size_t i = 0; i < cities; ++i) {
            CityMark c;
            c.name = in.get_string();
            c.center = get_vec3(in);
            c.radius = in.get<float>();
            c.rank = in.get<uint8_t>();
            const uint8_t flags = in.get<uint8_t>();
            c.registered = (flags & 1) != 0;
            c.settlement = (flags & 2) != 0;
            m.cities.push_back(std::move(c));
        }
        const size_t gates = in.get<uint8_t>();
        if (gates > max_gates_synced) throw PacketError("too many gates");
        for (size_t i = 0; i < gates; ++i) {
            GateInfo g;
            g.name = in.get_string();
            g.from = get_vec3(in);
            g.to = get_vec3(in);
            g.height = in.get<float>();
            g.outside = get_vec3(in);
            g.has_panel = in.get<uint8_t>() != 0;
            g.panel = get_vec3(in);
            g.panel_look = in.get_string();
            const uint8_t flags = in.get<uint8_t>();
            g.shut = (flags & 1) != 0;
            g.keypad = (flags & 2) != 0;
            m.gates.push_back(std::move(g));
        }
        const size_t villagers = in.get<uint8_t>();
        if (villagers > max_villagers_synced) throw PacketError("too many villagers");
        for (size_t i = 0; i < villagers; ++i) {
            VillagerEntry v;
            v.structure = in.get<uint64_t>();
            v.name = in.get_string();
            v.position = get_vec3(in);
            v.yaw = in.get<float>();
            if (!std::isfinite(v.yaw)) throw PacketError("bad villager yaw");
            v.worn = in.get_long_string();
            m.villagers.push_back(std::move(v));
        }
        message = std::move(m);
        break;
    }
    case Type::structure_ack:
        message = StructureAck{in.get<uint32_t>()};
        break;
    case Type::structure_place_request: {
        StructurePlaceRequest m;
        m.item_id = in.get<uint64_t>();
        m.position.x = in.get<float>();
        m.position.y = in.get<float>();
        m.position.z = in.get<float>();
        m.yaw = in.get<float>();
        if (!std::isfinite(m.yaw)) throw PacketError("bad placement yaw");
        m.check_only = in.get<uint8_t>() != 0;
        m.serial = in.get<uint16_t>();
        m.move = in.get<uint64_t>();
        m.type = in.get_string();
        m.owner = in.get_string();
        message = std::move(m);
        break;
    }
    case Type::structure_request: {
        StructureRequest m;
        m.structure = in.get<uint64_t>();
        m.action = in.get<uint8_t>();
        m.text = in.get_string();
        m.amount = in.get<int64_t>();
        m.note = in.get_long_string();
        message = std::move(m);
        break;
    }
    case Type::structure_reply: {
        StructureReply m;
        m.serial = in.get<uint32_t>();
        m.ok = in.get<uint8_t>() != 0;
        m.message = in.get_long_string();
        m.lots_used = in.get<uint8_t>();
        const size_t count = in.get<uint8_t>();
        if (count > max_structure_details) throw PacketError("too many structures");
        const auto names = [&](std::vector<std::string>& list) {
            const size_t n = in.get<uint8_t>();
            if (n > max_structure_list) throw PacketError("too many names");
            for (size_t i = 0; i < n; ++i) list.push_back(in.get_string());
        };
        for (size_t i = 0; i < count; ++i) {
            StructureDetail d;
            d.id = in.get<uint64_t>();
            d.type = in.get_string();
            d.name = in.get_string();
            d.owner = in.get_string();
            d.planet = in.get_string();
            d.position.x = in.get<float>();
            d.position.y = in.get<float>();
            d.position.z = in.get<float>();
            d.state = in.get<uint8_t>();
            d.condition = in.get<uint8_t>();
            const uint8_t flags = in.get<uint8_t>();
            d.is_public = (flags & 1) != 0;
            d.residence = (flags & 2) != 0;
            d.can_manage = (flags & 4) != 0;
            d.is_owner = (flags & 8) != 0;
            d.can_collect = (flags & 16) != 0;
            d.can_move = (flags & 32) != 0;
            d.gm = (flags & 64) != 0;
            d.pool = in.get<float>();
            d.maintenance = in.get<float>();
            d.repair = in.get<int32_t>();
            names(d.admins);
            names(d.entry);
            names(d.bans);
            d.resource = in.get_string();
            d.status = in.get_string();
            d.running = in.get<uint8_t>() != 0;
            d.concentration = in.get<float>();
            d.rate = in.get<float>();
            d.power = in.get<float>();
            d.power_draw = in.get<float>();
            d.powered = in.get<float>();
            d.hopper_capacity = in.get<float>();
            d.spawn_ends_in = in.get<int32_t>();
            const size_t hopper = in.get<uint8_t>();
            if (hopper > max_hopper_entries) throw PacketError("too many hopper entries");
            for (size_t k = 0; k < hopper; ++k) {
                StructureDetail::Hopper h;
                h.resource = in.get_string();
                h.amount = in.get<float>();
                d.hopper.push_back(std::move(h));
            }
            names(d.hoppers);
            names(d.vendors);
            d.grid_supply = in.get<float>();
            d.grid_demand = in.get<float>();
            const size_t choices = in.get<uint8_t>();
            if (choices > max_structure_choices) throw PacketError("too many choices");
            for (size_t k = 0; k < choices; ++k) {
                d.choices.push_back(in.get_string());
                d.choice_concentration.push_back(in.get<float>());
            }
            d.factory_preset = in.get_string();
            d.factory_schematic = in.get_string();
            d.factory_item = in.get_string();
            d.factory_mark = in.get<uint8_t>();
            d.factory_count = in.get<uint16_t>();
            d.factory_made = in.get<uint16_t>();
            d.factory_supplied = in.get<uint16_t>();
            d.factory_progress = in.get<float>();
            for (float& o : d.factory_odds) o = in.get<float>();
            const size_t materials = in.get<uint8_t>();
            if (materials > max_hopper_entries) throw PacketError("too many factory materials");
            for (size_t k = 0; k < materials; ++k) {
                StructureDetail::Hopper h;
                h.resource = in.get_string();
                h.amount = in.get<float>();
                d.factory_materials.push_back(std::move(h));
            }
            const size_t modules = in.get<uint8_t>();
            if (modules > max_factory_modules) throw PacketError("too many factory modules");
            for (size_t k = 0; k < modules; ++k) {
                StructureDetail::Module mod;
                mod.item = in.get_string();
                mod.per_craft = in.get<uint8_t>();
                mod.held = in.get<uint16_t>();
                d.factory_modules.push_back(std::move(mod));
            }
            const size_t outputs = in.get<uint8_t>();
            if (outputs > max_factory_outputs) throw PacketError("too many factory outputs");
            for (size_t k = 0; k < outputs; ++k) {
                StructureDetail::Output o;
                o.item = in.get_string();
                o.grade = in.get<uint8_t>();
                o.mark = in.get<uint8_t>();
                o.quantity = in.get<uint16_t>();
                o.count = in.get<uint16_t>();
                d.output.push_back(std::move(o));
            }
            d.output_capacity = in.get<uint16_t>();
            d.city = in.get_string();
            d.civic_note = in.get_string();
            d.villager = in.get_string();
            d.villager_faction = in.get_string();
            const uint8_t settle = in.get<uint8_t>();
            d.may_settle = (settle & 1) != 0;
            d.may_house_villager = (settle & 2) != 0;
            d.appeal = in.get_long_string();
            d.appeal_cost = in.get<int64_t>();
            d.appeal_wait = in.get<uint32_t>();
            d.is_city_hall = in.get<uint8_t>() != 0;
            if (d.is_city_hall) {
                StructureDetail::CityHall& c = d.city_hall;
                c.id = in.get<uint64_t>();
                c.name = in.get_string();
                c.mayor = in.get_string();
                c.is_mayor = in.get<uint8_t>() != 0;
                c.rank = in.get<uint8_t>();
                c.rank_name = in.get_string();
                c.citizens = in.get<uint16_t>();
                c.next_citizens = in.get<uint16_t>();
                c.radius = in.get<float>();
                c.deadline_in = in.get<uint32_t>();
                c.update_in = in.get<uint32_t>();
                const size_t citizens = in.get<uint8_t>();
                if (citizens > max_city_citizen_names) throw PacketError("too many citizen names");
                for (size_t k = 0; k < citizens; ++k) c.citizen_names.push_back(in.get_string());
                const size_t civic = in.get<uint8_t>();
                if (civic > max_city_civic) throw PacketError("too many civic buildings");
                for (size_t k = 0; k < civic; ++k) {
                    StructureDetail::CityHall::Civic b;
                    b.name = in.get_string();
                    b.problem = in.get_string();
                    c.civic.push_back(std::move(b));
                }
                c.warning_in = in.get<uint32_t>();
                c.treasury = in.get<int64_t>();
                c.income_tax = in.get<uint16_t>();
                c.property_tax = in.get<uint8_t>();
                c.sales_tax = in.get<uint8_t>();
                c.travel_fee = in.get<uint16_t>();
                c.registered = in.get<uint8_t>() != 0;
                c.weekly_upkeep = in.get<int64_t>();
                const size_t ballot = in.get<uint8_t>();
                if (ballot > max_city_candidates) throw PacketError("too many candidates");
                for (size_t k = 0; k < ballot; ++k) {
                    StructureDetail::CityHall::Candidate b;
                    b.name = in.get_string();
                    b.votes = in.get<uint16_t>();
                    c.ballot.push_back(std::move(b));
                }
                c.term_in = in.get<uint32_t>();
                c.my_vote = in.get_string();
                const uint8_t hall_flags = in.get<uint8_t>();
                c.is_citizen = (hall_flags & 1) != 0;
                c.standing = (hall_flags & 2) != 0;
                c.may_stand = (hall_flags & 4) != 0;
                c.is_militia = (hall_flags & 8) != 0;
                c.zoned = (hall_flags & 16) != 0;
                c.may_build = (hall_flags & 32) != 0;
                for (std::vector<std::string>* list : {&c.militia, &c.bans, &c.permits}) {
                    const size_t n = in.get<uint8_t>();
                    if (n > max_city_people) throw PacketError("too many city people");
                    for (size_t k = 0; k < n; ++k) list->push_back(in.get_string());
                }
                c.specialization = in.get_string();
                c.specialize_in = in.get<uint32_t>();
                c.specialization_rank = in.get<uint8_t>();
                const size_t specs = in.get<uint8_t>();
                if (specs > max_city_specializations) throw PacketError("too many specializations");
                for (size_t k = 0; k < specs; ++k) {
                    StructureDetail::CityHall::Specialization s;
                    s.id = in.get_string();
                    s.name = in.get_string();
                    s.effect = in.get_string();
                    s.upkeep = in.get<int64_t>();
                    s.known = in.get<uint8_t>() != 0;
                    c.specializations.push_back(std::move(s));
                }
                const size_t lines = in.get<uint8_t>();
                if (lines > max_city_ledger_lines) throw PacketError("too many ledger lines");
                for (size_t k = 0; k < lines; ++k) {
                    StructureDetail::CityHall::LedgerLine l;
                    l.days_ago = in.get<uint16_t>();
                    l.kind = in.get_string();
                    l.who = in.get_string();
                    l.amount = in.get<int64_t>();
                    c.ledger.push_back(std::move(l));
                }
                c.settlement = in.get<uint8_t>() != 0;
                c.faction = in.get_string();
                const size_t villagers = in.get<uint8_t>();
                if (villagers > max_city_citizen_names) throw PacketError("too many villagers");
                for (size_t k = 0; k < villagers; ++k) c.villagers.push_back(in.get_string());
                c.perk_sales = in.get<uint8_t>();
                c.perk_travel = in.get<uint8_t>();
                c.perk_build = in.get<uint8_t>();
                c.my_standing = in.get<uint8_t>();
            }
            m.structures.push_back(std::move(d));
        }
        m.at_network = in.get<uint8_t>() != 0;
        const size_t resources = in.get<uint8_t>();
        if (resources > max_resource_active) throw PacketError("too many resources");
        for (size_t i = 0; i < resources; ++i) m.resources.push_back(read_resource(in));
        message = std::move(m);
        break;
    }
    case Type::structure_place_reply: {
        StructurePlaceReply m;
        m.serial = in.get<uint16_t>();
        m.ok = in.get<uint8_t>() != 0;
        m.placed = in.get<uint8_t>() != 0;
        m.reason = in.get_string();
        m.has_blocker = in.get<uint8_t>() != 0;
        if (m.has_blocker) {
            m.blocker = get_vec3(in);
            m.blocker_radius = in.get<float>();
        }
        message = std::move(m);
        break;
    }
    case Type::decor_request:
        message = DecorRequest{in.get<uint64_t>()};
        break;
    case Type::decor_sync: {
        DecorSync m;
        m.structure = in.get<uint64_t>();
        m.rev = in.get<uint16_t>();
        m.quality_total = in.get<uint32_t>();
        m.quality_pieces = in.get<uint16_t>();
        const size_t def_count = in.get<uint16_t>();
        if (def_count > max_decor_synced) throw PacketError("too many decor items");
        std::vector<std::string> defs;
        for (size_t i = 0; i < def_count; ++i) defs.push_back(in.get_string());
        const size_t count = in.get<uint16_t>();
        if (count > max_decor_synced) throw PacketError("too many decor pieces");
        m.pieces.reserve(count);
        for (size_t i = 0; i < count; ++i) {
            DecorPiece p;
            p.id = in.get<uint64_t>();
            const size_t def = in.get<uint16_t>();
            if (def >= defs.size()) throw PacketError("bad decor item");
            p.def_id = defs[def];
            p.grade = in.get<uint8_t>();
            p.quality = in.get<uint8_t>();
            p.name = in.get_string();
            p.cell = in.get<uint8_t>();
            p.position.x = in.get<float>();
            p.position.y = in.get<float>();
            p.position.z = in.get<float>();
            p.yaw = in.get<float>();
            p.pitch = in.get<float>();
            p.roll = in.get<float>();
            m.pieces.push_back(std::move(p));
        }
        message = std::move(m);
        break;
    }
    case Type::decor_edit: {
        DecorEdit m;
        m.serial = in.get<uint16_t>();
        m.structure = in.get<uint64_t>();
        m.action = in.get<uint8_t>();
        m.id = in.get<uint64_t>();
        m.position.x = in.get<float>();
        m.position.y = in.get<float>();
        m.position.z = in.get<float>();
        m.yaw = in.get<float>();
        m.pitch = in.get<float>();
        m.roll = in.get<float>();
        message = m;
        break;
    }
    case Type::decor_reply: {
        DecorReply m;
        m.serial = in.get<uint16_t>();
        m.ok = in.get<uint8_t>() != 0;
        m.piece = in.get<uint64_t>();
        m.message = in.get_string();
        message = std::move(m);
        break;
    }
    case Type::container_request: {
        ContainerRequest m;
        m.serial = in.get<uint16_t>();
        m.structure = in.get<uint64_t>();
        m.piece = in.get<uint64_t>();
        m.action = in.get<uint8_t>();
        m.item = in.get<uint64_t>();
        message = m;
        break;
    }
    case Type::container_sync: {
        ContainerSync m;
        m.serial = in.get<uint16_t>();
        m.structure = in.get<uint64_t>();
        m.piece = in.get<uint64_t>();
        m.ok = in.get<uint8_t>() != 0;
        m.message = in.get_string();
        m.capacity = in.get<uint16_t>();
        const size_t count = in.get<uint16_t>();
        if (count > max_container_items) throw PacketError("too many stored items");
        for (size_t i = 0; i < count; ++i) {
            ItemInstance inst;
            inst.id = in.get<uint64_t>();
            inst.def_id = in.get_string();
            inst.grade = clamp_grade(in.get<uint8_t>());
            inst.mark = clamp_mark(in.get<uint8_t>());
            inst.quantity = std::max<int>(1, in.get<uint16_t>());
            inst.custom_name = in.get_string();
            inst.color_json = in.get_string();
            m.items.push_back(std::move(inst));
        }
        message = std::move(m);
        break;
    }
    case Type::vendor_request: {
        VendorRequest m;
        m.serial = in.get<uint16_t>();
        m.structure = in.get<uint64_t>();
        m.piece = in.get<uint64_t>();
        m.action = in.get<uint8_t>();
        m.item = in.get<uint64_t>();
        m.amount = in.get<int64_t>();
        m.text = in.get_string();
        m.tier = in.get<uint8_t>();
        message = std::move(m);
        break;
    }
    case Type::vendor_sync: {
        VendorSync m;
        m.serial = in.get<uint16_t>();
        m.structure = in.get<uint64_t>();
        m.piece = in.get<uint64_t>();
        m.ok = in.get<uint8_t>() != 0;
        m.message = in.get_string();
        m.name = in.get_string();
        m.owner = in.get_string();
        const uint8_t flags = in.get<uint8_t>();
        m.mine = (flags & 1) != 0;
        m.selling = (flags & 2) != 0;
        m.quartermaster = (flags & 4) != 0;
        m.sales_tax = in.get<uint8_t>();
        m.pool = in.get<int32_t>();
        m.upkeep = in.get<float>();
        m.capacity = in.get<uint16_t>();
        m.look = in.get_string();
        m.city = in.get_string();
        m.my_standing = in.get<uint8_t>();
        const size_t count = in.get<uint16_t>();
        if (count > max_vendor_stock) throw PacketError("too many stocked items");
        for (size_t i = 0; i < count; ++i) {
            VendorSync::Stock s;
            s.item.id = in.get<uint64_t>();
            s.item.def_id = in.get_string();
            s.item.grade = clamp_grade(in.get<uint8_t>());
            s.item.mark = clamp_mark(in.get<uint8_t>());
            s.item.quantity = std::max<int>(1, in.get<uint16_t>());
            s.item.custom_name = in.get_string();
            s.item.color_json = in.get_string();
            s.price = in.get<int64_t>();
            s.tier = in.get<uint8_t>();
            m.stock.push_back(std::move(s));
        }
        message = std::move(m);
        break;
    }
    case Type::group_sync: {
        GroupSync m;
        m.revision = in.get<uint32_t>();
        m.leader = in.get_string();
        const size_t members = in.get<uint8_t>();
        if (members > group_max_members) throw PacketError("too many group members");
        for (size_t i = 0; i < members; ++i) {
            GroupMember g;
            g.name = in.get_string();
            g.where = in.get_string();
            g.entity = in.get<uint32_t>();
            m.members.push_back(std::move(g));
        }
        m.invite_from = in.get_string();
        const size_t rolls = in.get<uint8_t>();
        if (rolls > max_group_rolls) throw PacketError("too many loot rolls");
        for (size_t i = 0; i < rolls; ++i) {
            LootRollState r;
            r.id = in.get<uint32_t>();
            r.item.def_id = in.get_string();
            r.item.grade = clamp_grade(in.get<uint8_t>());
            r.item.mark = uint8_t(clamp_mark(in.get<uint8_t>()));
            r.item.sockets = uint8_t(std::min<int>(in.get<uint8_t>(), max_sockets));
            r.seconds_left = in.get<float>();
            r.choice = in.get<uint8_t>();
            if (r.choice > GroupRequest::pass) throw PacketError("bad roll choice");
            r.from = in.get_string();
            m.rolls.push_back(std::move(r));
        }
        m.trip_from = in.get_string();
        m.trip = in.get_string();
        message = std::move(m);
        break;
    }
    case Type::group_ack:
        message = GroupAck{in.get<uint32_t>()};
        break;
    case Type::social_sync: {
        SocialSync m;
        m.revision = in.get<uint32_t>();
        const size_t friends = in.get<uint8_t>();
        if (friends > friends_max) throw PacketError("too many friends");
        for (size_t i = 0; i < friends; ++i) {
            FriendState f;
            f.name = in.get_string();
            f.where = in.get_string();
            const uint8_t flags = in.get<uint8_t>();
            if (flags > 3) throw PacketError("bad friend flags");
            f.mutual = (flags & 1) != 0;
            f.shown = (flags & 2) != 0;
            if (f.shown) {
                f.x = in.get<float>();
                f.z = in.get<float>();
            }
            m.friends.push_back(std::move(f));
        }
        const size_t ignores = in.get<uint8_t>();
        if (ignores > ignores_max) throw PacketError("too many ignored");
        for (size_t i = 0; i < ignores; ++i) m.ignores.push_back(in.get_string());
        message = std::move(m);
        break;
    }
    case Type::social_ack:
        message = SocialAck{in.get<uint32_t>()};
        break;
    case Type::hub_edit_request: {
        HubEditRequest m;
        m.serial = in.get<uint16_t>();
        m.action = in.get<uint8_t>();
        if (m.action > HubEditRequest::move) throw PacketError("bad hub edit action");
        m.kind = in.get<uint8_t>();
        m.index = in.get<uint32_t>();
        m.position = get_vec3(in);
        m.yaw = in.get<float>();
        if (!std::isfinite(m.position.x) || !std::isfinite(m.position.y) || !std::isfinite(m.position.z) ||
            !std::isfinite(m.yaw)) {
            throw PacketError("bad hub edit place");
        }
        message = m;
        break;
    }
    case Type::hub_edit_reply: {
        HubEditReply m;
        m.serial = in.get<uint16_t>();
        m.ok = in.get<uint8_t>() != 0;
        m.message = in.get_string();
        const size_t n = in.get<uint8_t>();
        if (n > max_hub_edit_entries) throw PacketError("too many hub edit entries");
        for (size_t i = 0; i < n; ++i) {
            HubEditEntry e;
            e.kind = in.get<uint8_t>();
            e.index = in.get<uint32_t>();
            e.name = in.get_string();
            e.position = get_vec3(in);
            e.yaw = in.get<float>();
            e.has_yaw = in.get<uint8_t>() != 0;
            e.file = in.get_string();
            e.line = in.get<uint32_t>();
            m.entries.push_back(std::move(e));
        }
        message = std::move(m);
        break;
    }
    case Type::hub_place_moved: {
        HubPlaceMoved m;
        m.kind = in.get<uint8_t>();
        m.index = in.get<uint32_t>();
        m.entity = in.get<uint32_t>();
        m.position = get_vec3(in);
        message = m;
        break;
    }
    case Type::city_quest_request: {
        CityQuestRequest m;
        m.serial = in.get<uint16_t>();
        m.structure = in.get<uint64_t>();
        m.piece = in.get<uint64_t>();
        m.action = in.get<uint8_t>();
        if (m.action > CityQuestRequest::hand_in) throw PacketError("bad city quest action");
        m.quest = in.get<uint64_t>();
        m.title = in.get_string();
        m.text = in.get_string();
        const size_t steps = in.get<uint8_t>();
        if (steps > 8) throw PacketError("too many city quest steps");
        for (size_t i = 0; i < steps; ++i) m.steps.push_back(get_city_step(in));
        m.credits = in.get<int64_t>();
        m.times = in.get<uint8_t>();
        m.tier = in.get<uint8_t>();
        const size_t items = in.get<uint8_t>();
        if (items > 32) throw PacketError("too many city quest items");
        for (size_t i = 0; i < items; ++i) m.items.push_back(in.get<uint64_t>());
        message = std::move(m);
        break;
    }
    case Type::city_quest_sync: {
        CityQuestSync m;
        m.serial = in.get<uint16_t>();
        m.structure = in.get<uint64_t>();
        m.piece = in.get<uint64_t>();
        m.ok = in.get<uint8_t>() != 0;
        m.message = in.get_string();
        m.city = in.get_string();
        m.standing = in.get<int32_t>();
        m.citizen = in.get<uint8_t>() != 0;
        m.mine_posted = in.get<uint8_t>();
        m.mine_limit = in.get<uint8_t>();
        m.city_posted = in.get<uint8_t>();
        m.city_limit = in.get<uint8_t>();
        m.xp_left = in.get<uint8_t>();
        const size_t count = in.get<uint16_t>();
        if (count > max_city_quest_list) throw PacketError("too many city quests");
        for (size_t i = 0; i < count; ++i) {
            CityQuestSync::Entry e;
            e.id = in.get<uint64_t>();
            e.title = in.get_string();
            e.text = in.get_string();
            e.author = in.get_string();
            e.credits = in.get<int64_t>();
            const size_t items = in.get<uint8_t>();
            if (items > 32) throw PacketError("too many city quest items");
            for (size_t k = 0; k < items; ++k) {
                ItemInstance inst;
                inst.id = in.get<uint64_t>();
                inst.def_id = in.get_string();
                inst.grade = clamp_grade(in.get<uint8_t>());
                inst.mark = clamp_mark(in.get<uint8_t>());
                inst.quantity = std::max<int>(1, in.get<uint16_t>());
                inst.custom_name = in.get_string();
                inst.color_json = in.get_string();
                e.items.push_back(std::move(inst));
            }
            e.times = in.get<uint8_t>();
            e.open = in.get<uint8_t>();
            e.tier = in.get<uint8_t>();
            e.expires = in.get<int64_t>();
            const uint8_t flags = in.get<uint8_t>();
            e.mine = (flags & 1) != 0;
            e.taken = (flags & 2) != 0;
            e.done = (flags & 4) != 0;
            const size_t steps = in.get<uint8_t>();
            if (steps > 8) throw PacketError("too many city quest steps");
            for (size_t k = 0; k < steps; ++k) e.steps.push_back(get_city_step(in));
            m.quests.push_back(std::move(e));
        }
        for (std::vector<CityQuestSync::Choice>* list : {&m.creatures, &m.villagers}) {
            const size_t n = in.get<uint16_t>();
            if (n > max_city_quest_choices) throw PacketError("too many city quest choices");
            for (size_t i = 0; i < n; ++i) {
                CityQuestSync::Choice c;
                c.id = in.get_string();
                c.name = in.get_string();
                c.level = in.get<uint16_t>();
                c.where = get_vec3(in);
                list->push_back(std::move(c));
            }
        }
        message = std::move(m);
        break;
    }
    case Type::group_request: {
        GroupRequest m;
        const uint8_t action = in.get<uint8_t>();
        if (action > GroupRequest::trip_decline) throw PacketError("bad group action");
        m.action = GroupRequest::Action(action);
        m.roll_id = in.get<uint32_t>();
        const uint8_t choice = in.get<uint8_t>();
        if (choice > GroupRequest::pass) throw PacketError("bad roll choice");
        m.choice = GroupRequest::Choice(choice);
        message = m;
        break;
    }
    case Type::target_request: {
        TargetRequest m;
        const uint8_t action = in.get<uint8_t>();
        if (action > TargetRequest::lock) throw PacketError("bad target action");
        m.action = TargetRequest::Action(action);
        m.vehicle = in.get<uint32_t>();
        message = m;
        break;
    }
    case Type::resource_request: {
        ResourceRequest m;
        m.active_rev = in.get<uint32_t>();
        const size_t count = in.get<uint8_t>();
        if (count > max_resource_ids) throw PacketError("too many resource ids");
        for (size_t i = 0; i < count; ++i) m.ids.push_back(in.get_string());
        message = std::move(m);
        break;
    }
    case Type::resource_reply: {
        ResourceReply m;
        m.active_rev = in.get<uint32_t>();
        m.has_active = in.get<uint8_t>() != 0;
        const auto get_resource = [&] { return read_resource(in); };
        const size_t active = in.get<uint8_t>();
        if (active > max_resource_active) throw PacketError("too many active resources");
        for (size_t i = 0; i < active; ++i) m.active.push_back(get_resource());
        const size_t infos = in.get<uint8_t>();
        if (infos > max_resource_ids) throw PacketError("too many resource infos");
        for (size_t i = 0; i < infos; ++i) m.infos.push_back(get_resource());
        message = std::move(m);
        break;
    }
    case Type::bug_report: {
        BugReportSend m;
        m.text = in.get_long_string();
        m.context = in.get_long_string();
        m.shot_token = in.get<uint32_t>();
        m.shot_size = in.get<uint32_t>();
        message = std::move(m);
        break;
    }
    case Type::bug_shot_part: {
        BugShotPart m;
        m.token = in.get<uint32_t>();
        m.offset = in.get<uint32_t>();
        m.data = in.get_blob();
        message = std::move(m);
        break;
    }
    case Type::bug_shot_ack: {
        BugShotAck m;
        m.token = in.get<uint32_t>();
        m.received = in.get<uint32_t>();
        const uint8_t flags = in.get<uint8_t>();
        if (flags > 3) throw PacketError("bad screenshot ack");
        m.done = (flags & 1) != 0;
        m.refused = (flags & 2) != 0;
        message = std::move(m);
        break;
    }
    case Type::player_report: {
        PlayerReportSend m;
        m.target = in.get_string();
        m.reason = in.get<uint8_t>();
        m.text = in.get_long_string();
        message = std::move(m);
        break;
    }
    case Type::site_shot: {
        SiteShotSend m;
        m.token = in.get<uint32_t>();
        m.size = in.get<uint32_t>();
        m.context = in.get_long_string();
        message = std::move(m);
        break;
    }
    default:
        throw PacketError("unknown message type");
    }
    if (!in.at_end()) {
        throw PacketError("trailing bytes");
    }
    return message;
}

uint32_t static_key(const EntityState& entity) {
    uint32_t hash = 2166136261u;  // FNV-1a
    const auto mix = [&](std::string_view text) {
        for (const char c : text) {
            hash = (hash ^ uint8_t(c)) * 16777619u;
        }
        hash = (hash ^ 0x1Fu) * 16777619u;  // a separator, so "ab"+"c" differs from "a"+"bc"
    };
    mix(entity.name);
    mix(entity.appearance);
    mix(entity.weapon_model);
    mix(entity.anim_set);
    mix(entity.combo);
    mix(entity.saber);
    mix(entity.worn);
    return hash == 0 ? 1 : hash;
}

} // namespace swbfo::core::net
