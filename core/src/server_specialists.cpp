// Stage 12 on the server (docs/ROADMAP.md, docs/PROFESSIONS.md): the Wave 7B
// and 7C professions played out. Abilities and the timed effects they leave,
// deployables, hazards and call-ins, marks, fielded companions (hatched
// creatures, assembled droids), mounts, jobs from profession
// terminals (as quests), the bazaar and slicing. See specialist.h.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <numbers>

#include "swbfo/core/server.h"
#include "swbfo/core/nav.h"
#include "swbfo/core/performance.h"
#include "swbfo/core/wildlife.h"

namespace swbfo::core {

namespace {

constexpr double touch_range = 3.0;
constexpr double cohesion_radius = 12;
constexpr double reveal_radius = 4;     // a cloaked enemy this close shows anyway
constexpr uint32_t sync_resend_ticks = 20;
constexpr size_t max_samples = 100;  // (SpecialistSync carries up to 128)
// In full the first time only (docs/XP_BALANCE.md).
constexpr int64_t mount_training_xp = 2400;
// (x0.55 with crafting's BaseXP on 2026-12-22: 800 and 400 before.)
constexpr int64_t refit_base_xp = 440;
constexpr int64_t refit_module_xp = 220;
constexpr int64_t slice_cost = 250;

// A slice's Smuggler experience: 960 + 16 a slice level the
// first time an item is sliced; re-slicing one that already carries a slice
// teaches a tenth, the floor content never goes below (docs/XP_BALANCE.md):
// re-slicing the same piece over and over was a loop.
int64_t slice_xp(const SliceDef& slice, bool first) {
    const int64_t full = 960 + 16 * int64_t(slice.level);
    return first ? full : xp_floor(full);
}

// Companions on the move (update_companions). Surfaces a route may look at
// (NavGrid::find_path's `most`, as a hub's walkers: across Mos Eisley about
// 13000); without a way in that many, it goes as near as was found.
constexpr size_t companion_route_budget = 20000;
constexpr int companion_routes_per_tick = 2;  // searches all companions share a tick
constexpr double companion_stuck_replan = 1.5;  // s without getting anywhere: a new route
constexpr double companion_stuck_giveup = 5.0;  // s: back to its owner's side
// Whom it fights unbidden: seconds a hit on its owner (or it), or its
// owner's on someone, keeps that one its business; how far around it (or its
// guard point) it goes for an enemy player, or creatures its owner fights;
// how far from there it chases one before giving up.
constexpr double companion_grudge_seconds = 6;
constexpr double companion_pvp_reach = 30;
constexpr double companion_npc_reach = 25;
constexpr double companion_chase_reach = 45;

double flat_distance(Vec3 a, Vec3 b) {
    return std::hypot(a.x - b.x, a.z - b.z);
}

// The point a companion at `me` heads for on its way to `goal`: the next
// corner of its route over `nav`, worked out anew when the goal has moved on
// from where it led, it's old, or the companion stopped getting anywhere
// (`searches` left this tick allowing). Straight at the goal on its last leg,
// where that leads there, or with no route (off the grid).
Vec3 route_step(ActiveCompanion& c, const NavGrid& nav, Vec3 me, Vec3 goal, int& searches) {
    const double apart = flat_distance(me, goal);
    const bool moved = flat_distance(goal, c.route_goal) > std::max(2.0, apart * 0.2) && c.route_age > 0.5;
    const bool stuck = c.stuck > companion_stuck_replan && c.route_age > companion_stuck_replan;
    if ((c.route.empty() && c.route_age >= 0) || moved || stuck || c.route_age > 4.0) {
        if (searches > 0) {
            --searches;
            c.route_age = 0;
            c.route_goal = goal;
            c.corner = 0;
            if (nav.clear_line(me, goal)) {
                c.route.assign(1, goal);
            } else {
                c.route = nav.find_path(me, goal, companion_route_budget);
                if (c.route.empty()) c.route_age = -1;  // (nowhere to go from here: again in a second)
            }
        }
    }
    if (c.route.empty()) return goal;
    while (c.corner + 1 < c.route.size() && flat_distance(me, c.route[c.corner]) < 0.8) ++c.corner;
    if (c.corner + 1 >= c.route.size()) {
        return flat_distance(c.route.back(), goal) < 2.5 ? goal : c.route.back();
    }
    return c.route[c.corner];
}

int64_t epoch_seconds() {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

// A JSON string's contents, quotes and backslashes escaped.
std::string json_string(std::string_view text) {
    std::string out;
    for (const char c : text) {
        if (c == '"' || c == '\\') out += '\\';
        if (c == '\n' || c == '\r') continue;
        out += c;
    }
    return out;
}

// The string value of "key" in a flat JSON object ("" if absent).
std::string json_value(const std::string& json, std::string_view key) {
    const std::string quoted = std::format("\"{}\"", key);
    const size_t at = json.find(quoted);
    if (at == std::string::npos) return {};
    size_t i = json.find(':', at + quoted.size());
    if (i == std::string::npos) return {};
    i = json.find('"', i + 1);
    if (i == std::string::npos) return {};
    std::string out;
    for (++i; i < json.size() && json[i] != '"'; ++i) {
        if (json[i] == '\\' && i + 1 < json.size()) ++i;
        out += json[i];
    }
    return out;
}

// A companion record carried by an item (an egg, a droid).
std::string companion_payload(const CompanionRecord& record) {
    return std::format("{{\"companion\":\"{}\"}}", json_string(format_companion(record)));
}

std::string clean_name(std::string_view text) {
    std::string out;
    for (const char c : text) {
        if (c == '"' || c == '\\' || c == '|' || static_cast<unsigned char>(c) < 32) continue;
        out += c;
        if (out.size() >= 24) break;
    }
    return out;
}

double modifier_multiply(std::span<const StatModifier> mods, Stat stat) {
    double m = 1;
    for (const StatModifier& mod : mods) {
        if (mod.stat == stat) m *= mod.multiply;
    }
    return m;
}

bool is_specialist_profession(const ProfessionDef& def) {
    return def.category == ProfessionCategory::specialist || def.category == ProfessionCategory::companion;
}

} // namespace

// ---------------------------------------------------------------------------
// Looks, state, the field

void GameServer::add_companion_looks() {
    if (config_.specialists == nullptr) return;
    for (const CompanionTemplate& c : config_.specialists->companions()) {
        if (c.look.empty() || looks_.size() >= net::max_looks) continue;
        if (std::find(looks_.begin(), looks_.end(), c.look) == looks_.end()) {
            looks_.push_back(c.look);
        }
    }
}

const std::vector<Job>& GameServer::jobs_of(uint32_t entity) const {
    static const std::vector<Job> none;
    const Client* client = find(entity);
    return client ? client->jobs : none;
}

const std::vector<Job>& GameServer::job_offers_of(uint32_t entity) const {
    static const std::vector<Job> none;
    const Client* client = find(entity);
    return client ? client->job_offers : none;
}

const SpecialistState* GameServer::specialist_state(uint32_t entity) const {
    const Client* client = find(entity);
    return client ? &client->spec : nullptr;
}

std::optional<ActiveCompanion> GameServer::companion_of(uint32_t owner) const {
    for (const ActiveCompanion& c : companions_) {
        if (c.owner == owner) return c;
    }
    return std::nullopt;
}

int GameServer::field_team(const Client& client) const {
    return conquest_ ? client.team : -1;
}

bool GameServer::is_enemy(const Client& a, uint32_t entity) const {
    if (entity == a.entity) return false;
    if (const Client* c = find(entity)) {
        if (conquest_) return !allied(a.team, c->team);
        return pvp_allowed(a.entity, entity);
    }
    if (const Npc* n = find_npc(entity)) {
        if (n->hidden || n->life != Life::alive || n->actor_kind < 2) return false;
        if (n->gate && !gate_open(n->gate.get(), a.entity)) return false;  // (not theirs: admin report 348)
        for (const ActiveCompanion& comp : companions_) {
            if (comp.entity == entity) return comp.owner != a.entity && is_enemy(a, comp.owner);
        }
        return true;  // a creature or an outlaw
    }
    return false;
}

bool GameServer::hidden_from(uint32_t viewer, uint32_t entity) const {
    const Client* target = find(entity);
    const Client* who = find(viewer);
    if (target == nullptr || who == nullptr || viewer == entity) return false;
    // A city battle's spectator (bug report 43): unseen by its fighters.
    if (target->spectating && who->battle_side >= 0) return true;
    // An out side's bot (bug report 48): off the field, unseen by all.
    if (city_benched(*target)) return true;
    if (conquest_ ? allied(who->team, target->team) : true) {
        // Outside a match players aren't enemies, unless one hunts the other.
        if (conquest_ || !pvp_allowed(viewer, entity)) return false;
    }
    bool hidden = has_effect_flag(target->spec.effects, effect_flag::cloaked);
    if (!hidden) {
        for (const Hazard& h : hazards_) {
            if (h.kind == "smoke" && (conquest_ ? allied(h.team, target->team) : h.owner == entity) &&
                flat_distance(h.position, target->state.position) <= h.radius) {
                hidden = true;
                break;
            }
        }
    }
    const double apart = flat_distance(who->state.position, target->state.position);
    // Keen Senses (a Ranger's 45): within 15 m nothing hides from them.
    if (hidden && apart <= 15.0 && granted(*who, "ranger", "keen_senses")) return false;
    // A companion's Sniff (docs/COMPANIONS.md, 3): within 10 m of it.
    if (hidden && sniffed(*who, *target)) return false;
    return hidden && apart > reveal_radius;
}

bool GameServer::cloaked(uint32_t entity) const {
    const Client* client = find(entity);
    // (A city battle's spectator too: nothing picks them as a target, bug report 43.)
    return client != nullptr && (has_effect_flag(client->spec.effects, effect_flag::cloaked) || client->spectating);
}

void GameServer::show_action(Client& client, std::string action, uint32_t target, Vec3 at) {
    client.action = std::move(action);
    client.action_target = target;
    client.action_at = at;
    client.action_until = now_ + action_show_seconds;
    ++client.action_serial;
}

std::optional<net::FieldAction> GameServer::field_action(const Client& client) const {
    if (client.action.empty() || client.life != Life::alive) return std::nullopt;
    // Under way: its channel (sampling, a wreck's salvage) or surveying.
    bool ongoing = false;
    if (!client.spec.channel.empty()) {
        ongoing = client.action == client.spec.channel ||
                  (client.spec.channel == wreck_channel && client.action == "salvage_wreck");
    } else if (client.extract_started >= 0.0) {
        ongoing = client.action.starts_with("survey_") || client.action == "forage";
    } else if (!client.spec.held.empty()) {
        ongoing = client.action == client.spec.held;  // (a held Force power)
    }
    if (!ongoing && now_ > client.action_until) return std::nullopt;
    return net::FieldAction{client.entity, client.action, client.action_target, client.action_at,
                            client.action_serial, ongoing};
}

net::FieldState GameServer::field_state_for(uint32_t entity) const {
    net::FieldState field;
    const Client* client = find(entity);
    if (client == nullptr) return field;
    const int team = field_team(*client);
    const auto sees = [&](int mark_team, uint32_t owner) {
        if (mark_team == -2) return owner == entity;
        if (!conquest_) return true;
        return allied(mark_team, client->team);
    };
    for (const Mark& m : marks_) {
        if (sees(m.team, m.owner) && !hidden_from(entity, m.entity)) {
            field.marks.push_back({m.entity, float(m.remaining), m.kind});
        }
    }
    for (const Client& c : clients_) {
        if (c.spectating) field.spectators.push_back(c.entity);  // (bug report 56: ghosts, to everyone)
        if (c.life != Life::alive) continue;
        if (has_effect_flag(c.spec.effects, effect_flag::cloaked) && !hidden_from(entity, c.entity)) {
            field.cloaked.push_back(c.entity);
        }
        if (c.spec.performing) {
            // (The radius as the performance pulse reckons it.)
            const bool musician = granted(c, "entertainer", "musician");
            const ItemDef* instrument = musician ? played_instrument(c) : nullptr;
            std::string choice = musician ? c.spec.song_choice : c.spec.dance_choice;
            if (choice.empty()) choice = std::string(musician ? default_song : default_dance);
            field.performers.push_back({c.entity,
                                        uint8_t(musician ? net::FieldPerformer::music : net::FieldPerformer::dance),
                                        float(performer_radius(c)), instrument ? instrument->id : std::string(),
                                        std::move(choice)});
        }
        if (auto action = field_action(c);
            action && flat_distance(c.state.position, client->state.position) <= action_view_radius &&
            !hidden_from(entity, c.entity)) {
            field.actions.push_back(std::move(*action));
        }
        uint16_t flags = state_looks(c.entity);  // (an NPC special's states, an ammo's burns: state_look)
        if (has_effect_flag(c.spec.effects, effect_flag::holo_flair)) flags |= 1;
        if (has_effect_flag(c.spec.effects, effect_flag::inspired)) flags |= 2;
        if (flags) field.flair.emplace_back(c.entity, flags);
    }
    // NPCs' special attacks winding up (npc_special_tell), and NPCs in a
    // state (a poisoned companion, a creature on fire).
    for (const NpcAction& a : npc_actions_) {
        if (flat_distance(a.action.position, client->state.position) <= action_view_radius) {
            field.actions.push_back(a.action);
        }
    }
    {
        std::vector<uint32_t> seen;
        for (const NpcEffect& e : npc_effects_) {
            if (state_look_bits(e.id) == 0 || std::find(seen.begin(), seen.end(), e.entity) != seen.end()) continue;
            seen.push_back(e.entity);
            const Npc* n = find_npc(e.entity);
            if (n == nullptr || n->hidden || flat_distance(n->state.position, client->state.position) > action_view_radius) continue;
            if (const uint16_t bits = state_looks(e.entity)) field.flair.emplace_back(e.entity, bits);
        }
    }
    for (const ActiveCompanion& c : companions_) {
        field.companions.emplace_back(c.entity, c.owner);
        // Another player's who may fight us: an enemy team's in a battle, a
        // bounty hunt's hunter or mark in the world.
        if (c.owner == entity) continue;
        const Client* owner = find(c.owner);
        if (owner != nullptr && (conquest_ ? !allied(owner->team, client->team) : pvp_allowed(entity, c.owner))) {
            field.hostile_companions.push_back(c.entity);
        }
    }
    for (const Deployable& d : deployables_) {
        const bool friendly = conquest_ ? allied(d.team, team) : true;
        // Enemies don't see traps or sensors (they're hidden); everything else shows.
        if (!friendly && (d.kind == DeployKind::trap || d.kind == DeployKind::sensor)) continue;
        field.deployables.push_back({d.id, uint8_t(d.kind), d.owner, friendly, d.position, float(d.radius),
                                     float(d.remaining)});
    }
    for (const Hazard& h : hazards_) {
        field.hazards.push_back({h.id, h.kind, h.position, float(h.radius), float(h.remaining)});
    }
    field.quest_prey = quest_prey_near(*client);
    for (const PendingStrike& s : strikes_) {
        field.hazards.push_back({0, "strike", s.position, float(s.radius), float(s.remaining)});
    }
    // Bosses' circles (docs/DUNGEONS.md, E3): a marker's till it bursts, a field's while it burns.
    for (const BossHazard& h : boss_hazards_) {
        field.hazards.push_back({h.id, h.special->look, h.position, float(h.special->radius),
                                 float(h.delay > 0 ? h.delay : h.remaining)});
    }
    return field;
}

// ---------------------------------------------------------------------------
// Saving

void GameServer::load_specialist_data(Client& client) {
    SpecialistState& spec = client.spec;
    spec.loaded = true;
    if (store_ == nullptr || client.character == 0) return;
    spec.companions.clear();
    const std::string datapad = store_->get_extra(client.character, "datapad");
    size_t start = 0;
    while (start < datapad.size()) {
        const size_t end = std::min(datapad.find('\n', start), datapad.size());
        if (auto record = parse_companion(std::string_view(datapad).substr(start, end - start))) {
            spec.next_companion_id = std::max(spec.next_companion_id, record->id + 1);
            spec.companions.push_back(std::move(*record));
        }
        start = end + 1;
    }
    // Saved before Mks (docs/COMPANIONS.md, 10): its Mk from its owner's
    // Creature Handler or Droid Operations level, once.
    for (CompanionRecord& r : spec.companions) {
        if (r.mark >= 0) continue;
        r.mark = companion_mark_for_level(handling_level(client, r.template_id));
        spec.dirty = true;
    }
    spec.samples = parse_samples(store_->get_extra(client.character, "dna"));
    for (const DnaSample& s : spec.samples) spec.next_sample_id = std::max(spec.next_sample_id, s.id + 1);
    spec.bounty_flag = store_->get_extra(client.character, "bounty_flag") == "1";
    client.bounty_flag_since = std::atoll(store_->get_extra(client.character, "bounty_flag_since").c_str());
    // When they last joined: a city's citizens seen in its week (pay_civic_week).
    if (!client.bot) store_->set_extra(client.character, "seen", std::to_string(unix_now()));
    spec.inspiration = parse_inspiration(store_->get_extra(client.character, "inspiration")).value_or(Inspiration{});
    spec.saved_inspiration = format_inspiration(spec.inspiration);
}

void GameServer::save_specialist_data(const Client& client) const {
    if (store_ == nullptr || client.character == 0) return;
    // Inspiration, as it stands (it counts down only while its character plays).
    if (const std::string insp = format_inspiration(client.spec.inspiration); insp != client.spec.saved_inspiration) {
        try {
            store_->set_extra(client.character, "inspiration", insp);
            client.spec.saved_inspiration = insp;
        } catch (const std::exception& error) {
            say(std::format("inspiration save error for {}: {}", client.name, error.what()));
        }
    }
    save_jobs(client);
    if (!client.spec.dirty) return;
    try {
        std::string datapad;
        for (const CompanionRecord& r : client.spec.companions) datapad += format_companion(r) + "\n";
        store_->set_extra(client.character, "datapad", datapad);
        store_->set_extra(client.character, "dna", format_samples(client.spec.samples));
        store_->set_extra(client.character, "bounty_flag", client.spec.bounty_flag ? "1" : "0");
        client.spec.dirty = false;
    } catch (const std::exception& error) {
        say(std::format("specialist save error for {}: {}", client.name, error.what()));
    }
}

// ---------------------------------------------------------------------------
// Loadouts: abilities, levels, the Companion Slot, slices

void GameServer::fill_specialist_loadout(const Client& client, const CharacterLoadout& cl, Loadout& loadout) const {
    const SpecialistBook* book = config_.specialists;
    const ProfessionBook* professions = config_.professions;
    if (book == nullptr || professions == nullptr) return;
    loadout.abilities = unlocked_abilities(*book, *professions, client.professions, false);
    for (std::string& id : unlocked_abilities(*book, *professions, client.professions, true)) {
        if (std::find(loadout.abilities.begin(), loadout.abilities.end(), id) == loadout.abilities.end()) {
            loadout.abilities.push_back(std::move(id));
        }
    }
    // The specialists it's licensed in (docs/PERKS.md), at their levels.
    for (const ProfessionDef& def : professions->all()) {
        if (!def.available || !is_specialist_profession(def)) continue;
        const ProfessionStanding st = profession_standing(*professions, client.professions, def.id);
        if (st.trained < 1) continue;
        loadout.specialist_levels[def.id] = st.level;
    }
    // Its perks' switches, for a match to know them by.
    loadout.grants.clear();
    for (const ProfessionProgress& p : client.professions) {
        for (const std::string& id : p.perks) {
            if (const ProfessionPerkDef* perk = professions->find_perk(id)) {
                for (const std::string& g : perk->grants) loadout.grants.push_back(p.id + ":" + g);
            }
        }
    }
    loadout.companion.clear();
    if (!cl.companion.empty()) {
        const uint64_t id = std::strtoull(cl.companion.c_str(), nullptr, 10);
        for (const CompanionRecord& r : client.spec.companions) {
            if (r.id == id) loadout.companion = format_companion(r);
        }
    }
    apply_slices(client, cl, loadout);
    loadout.inspiration = format_inspiration(client.spec.inspiration);
}

void GameServer::apply_slices(const Client& client, const CharacterLoadout& cl, Loadout& loadout) const {
    const SpecialistBook* book = config_.specialists;
    if (book == nullptr) return;
    const auto item = [&](uint64_t id) -> const ItemInstance* {
        if (id == 0) return nullptr;
        for (const ItemInstance& i : client.items) {
            if (i.id == id) return &i;
        }
        return nullptr;
    };
    const std::array<uint64_t, weapon_slots> weapon_ids{cl.primary_id, cl.sidearm_id, cl.secondary_id};
    for (int s = 0; s < weapon_slots; ++s) {
        const ItemInstance* inst = item(weapon_ids[size_t(s)]);
        if (inst == nullptr || !loadout.weapons[size_t(s)]) continue;
        if (const SliceDef* slice = book->slice(item_slice(*inst)); slice && slice->applies == "weapon") {
            apply_slice(*loadout.weapons[size_t(s)], scaled_slice(*slice, item_slice_power(*inst)));
        }
    }
    Gear sliced{"slices", "slices", {}};
    for (const auto& [slot, id] : cl.gear_ids) {
        const ItemInstance* inst = item(id);
        if (inst == nullptr) continue;
        if (const SliceDef* slice = book->slice(item_slice(*inst)); slice && slice->applies == "armor") {
            apply_slice(sliced, scaled_slice(*slice, item_slice_power(*inst)));
        }
    }
    if (!sliced.modifiers.empty()) loadout.gear.push_back(std::move(sliced));
}

int GameServer::specialist_level(const Client& client, const std::string& profession) const {
    const Loadout& lo = loadout_of(client);
    if (const auto it = lo.specialist_levels.find(profession); it != lo.specialist_levels.end()) return it->second;
    if (config_.professions != nullptr && !client.professions.empty()) {
        if (licensed(*config_.professions, client.professions, profession)) {
            return profession_standing(*config_.professions, client.professions, profession).level;
        }
    }
    return 0;
}

int GameServer::handling_level(const Client& client, std::string_view template_id) const {
    // From what's learned, not a loadout's levels (loadouts aren't built yet
    // when the datapad loads).
    const SpecialistBook* book = config_.specialists;
    const CompanionTemplate* tpl = book ? book->companion(template_id) : nullptr;
    const std::string profession = tpl && tpl->kind == CompanionKind::droid ? "droid_operations" : "creature_handler";
    if (config_.professions == nullptr || client.professions.empty()) return specialist_level(client, profession);
    if (!licensed(*config_.professions, client.professions, profession)) return 0;
    return profession_standing(*config_.professions, client.professions, profession).level;
}

void GameServer::companion_progress(Client& client, CompanionRecord& record, double units) {
    // A Creature Handler's Imprinting (admin request 241, pending the owner's
    // OK): their creatures earn their Mks half again as fast.
    const CompanionTemplate* tpl = config_.specialists ? config_.specialists->companion(record.template_id) : nullptr;
    if (tpl != nullptr && tpl->kind == CompanionKind::creature && granted(client, "creature_handler", "imprinting")) {
        units *= imprinting_mk_mult;
    }
    const int gained = add_companion_progress(record, units, handling_level(client, record.template_id));
    client.spec.dirty = true;
    ++client.spec.revision;
    client.spec.sync_tick = 0;
    if (gained > 0) {
        refresh_fielded_companion(client, record);  // (out now: stronger at once)
        notify(client.entity, std::format("{} is {} now", record.name, mark_name(record.mark)));
    }
}

void GameServer::refresh_fielded_companion(const Client& client, const CompanionRecord& record) {
    const CompanionTemplate* tpl = config_.specialists ? config_.specialists->companion(record.template_id) : nullptr;
    if (tpl == nullptr) return;
    for (ActiveCompanion& c : companions_) {
        if (c.owner != client.entity || c.record != record.id) continue;
        c.stats = fielded_companion_stats(client, *tpl, record);
        if (Npc* npc = find_npc(c.entity)) {
            // Its health kept in proportion.
            const double share = npc->max_health > 0 ? npc->health / npc->max_health : 1;
            npc->max_health = c.stats.max_health;
            npc->health = npc->max_health * share;
            npc->mitigation = c.stats.mitigation;
            npc->walk_speed = c.stats.speed * 0.5;
            npc->run_speed = c.stats.speed;
            npc->sprint_drain = c.stats.sprint_drain;
        }
    }
}

void GameServer::award_companion_kill(uint32_t entity, int enemy_level, double weight) {
    Client* client = find(entity);
    if (client == nullptr || !client->spec.loaded) return;
    const double units = companion_kill_units(combat_level_of(*client), enemy_level, weight);
    if (units <= 0) return;
    for (const ActiveCompanion& c : companions_) {
        if (c.owner != entity) continue;
        for (CompanionRecord& r : client->spec.companions) {
            if (r.id == c.record) companion_progress(*client, r, units);
        }
    }
}

void GameServer::award_companion_battle(const std::string& name, uint64_t record, double units) {
    if (record == 0 || units <= 0) return;
    for (Client& c : clients_) {
        if (c.name != name || !c.spec.loaded) continue;
        for (CompanionRecord& r : c.spec.companions) {
            if (r.id == record) companion_progress(c, r, units);
        }
        return;
    }
    // Not here (still in the battle, or gone): its saved datapad.
    if (store_ == nullptr || config_.professions == nullptr) return;
    try {
        const auto saved = store_->find_by_name(name);
        if (!saved) return;
        const std::vector<ProfessionProgress> progress = stored_professions(saved->id);
        const bool imprinting = has_grant(*config_.professions, progress, "creature_handler", "imprinting");
        std::string datapad;
        bool changed = false;
        const std::string text = store_->get_extra(saved->id, "datapad");
        for (size_t start = 0; start < text.size();) {
            const size_t end = std::min(text.find('\n', start), text.size());
            const std::string line = text.substr(start, end - start);
            start = end + 1;
            std::optional<CompanionRecord> r = parse_companion(line);
            if (r && r->id == record && r->mark >= 0) {
                const CompanionTemplate* tpl = config_.specialists ? config_.specialists->companion(r->template_id) : nullptr;
                const std::string profession =
                    tpl && tpl->kind == CompanionKind::droid ? "droid_operations" : "creature_handler";
                const int level = licensed(*config_.professions, progress, profession)
                                      ? profession_standing(*config_.professions, progress, profession).level
                                      : 0;
                const bool creature = tpl != nullptr && tpl->kind == CompanionKind::creature;
                add_companion_progress(*r, creature && imprinting ? units * imprinting_mk_mult : units, level);
                changed = true;
            }
            if (r) datapad += format_companion(*r) + "\n";
            else if (!line.empty()) datapad += line + "\n";
        }
        if (changed) store_->set_extra(saved->id, "datapad", datapad);
    } catch (const std::exception& error) {
        say(std::format("companion battle progress for {}: {}", name, error.what()));
    }
}

int64_t GameServer::earn_specialist_xp(Client& client, const std::string& profession, int64_t xp, int content_level) {
    // (A queued battle has no content level: docs/XP_BALANCE.md 4.2.)
    return xp > 0 ? earn_profession_xp(client, profession, xp, false, conquest_ ? 0 : content_level) : 0;
}

// Effective use (docs/XP_BALANCE.md 4.5): `units` level-appropriate kills (u)
// at `level` (its target's: use_level), the level gap at that level; the
// Force's half, its powers' cooldowns being under a second (its heals:
// pay_heal, in full).
int64_t GameServer::pay_use(Client& client, const std::string& profession, double units, int level) {
    const XpSource xp_from(*this, "ability");
    if (units <= 0) return 0;
    const auto [at, content] = use_pay_level(client, profession, level);
    const double power = profession == "force" ? use_force_share : 1.0;
    const auto xp = int64_t(std::llround(units * power * double(level_unit_xp(at))));
    earn_specialist_xp(client, profession, xp, content);
    return xp;
}

// A queued battle has no content level (4.2), and a bot's combat level is no
// level (it has no professions: 1, whatever it fights like). Until admin
// report 285 (2026-12-25) a battle's heals and orders on its bots paid u at
// level 1 cut to the gap's tenth: a Doctor of 30 got 3 for a dart.
int GameServer::use_level(uint32_t entity) const {
    if (conquest_) return own_use_level;
    const Client* c = find(entity);
    return c != nullptr && (c->bot || c->bot_ticketed) ? own_use_level : fight_level(entity);
}

std::pair<int, int> GameServer::use_pay_level(const Client& user, const std::string& profession, int level) const {
    if (!conquest_ && level != own_use_level) return {std::max(1, level), std::max(1, level)};
    // The user's own (a battle's kit carries it: specialist_levels), else what's learned.
    int own = specialist_level(user, profession);
    if (own <= 0 && config_.professions != nullptr) {
        own = config_.professions->level_for(profession_xp(user.professions, profession));
    }
    return {std::max(1, own), 0};
}

// Healing (4.5): 4 u for each full health bar given back (a Doctor's 8:
// request 335), whatever took it (a fall, a hazard, your own grenade,
// friendly fire or an enemy: the owner's call, bug report 246, 2026-12-23),
// half on yourself (the owner's call, 2026-12-21: a quarter; eased to half
// 2026-12-23).
double GameServer::heal_units(const Client& healer, const std::string& profession, const Client& healed,
                              double counted) const {
    if (counted <= 0 || healed.stats.max_health <= 0) return 0;
    return heal_bar_units(profession) * (&healed == &healer ? use_self_heal_share : 1.0) * counted /
           healed.stats.max_health;
}

// ...paid at the healer's own level in the profession, ungapped, whoever's
// healed (own_use_level): the owner, 2026-12-25, after admin report 288, "i
// never intended combat level differential to effect healing exp". Until then
// it was u at the healed one's combat level cut by the gap to the healer's
// Doctor level: a Doctor of 30 healing a combat level 14 ally got a tenth of
// u at 14, and on themselves the same, halved (5 for a self-heal).
void GameServer::pay_heal(Client& healer, const std::string& profession, const Client& healed, double counted) {
    const XpSource xp_from(*this, "ability");
    const double units = heal_units(healer, profession, healed, counted);
    if (units <= 0) return;
    const auto [at, content] = use_pay_level(healer, profession, own_use_level);
    earn_specialist_xp(healer, profession, int64_t(std::llround(units * double(level_unit_xp(at)))), content);
}

// A given ability pays for a given target once in use_repeat_seconds (4.5: an
// enemy darted again, an ally ordered again, pay nothing more within it).
bool GameServer::fresh_use(Client& client, const std::string& ability, uint32_t whom) {
    const double now = perk_clock();
    if (client.use_paid.size() > 64) {
        std::erase_if(client.use_paid, [&](const auto& e) { return now - e.second >= use_repeat_seconds; });
    }
    const auto [it, fresh] = client.use_paid.try_emplace({ability, whom}, now);
    if (fresh) return true;
    if (now - it->second < use_repeat_seconds) return false;
    it->second = now;
    return true;
}

// An enemy in a fight (4.5): a player (who fights back), anything while
// you're in one (in_combat), or one hurt within out_of_combat_delay.
bool GameServer::in_fight(const Client& client, uint32_t enemy) const {
    if (find(enemy) != nullptr || in_combat(client)) return true;
    const Npc* n = find_npc(enemy);
    return n != nullptr && n->last_damaged_tick != 0 &&
           double(tick_ - n->last_damaged_tick) <= out_of_combat_delay * config_.tick_rate;
}

// The nearest enemy of `client` within `radius` of `at` (0: none).
uint32_t GameServer::enemy_within(const Client& client, Vec3 at, double radius) const {
    uint32_t best = 0;
    double nearest = radius;
    for (const Client& c : clients_) {
        const double d = flat_distance(c.state.position, at);
        if (c.life == Life::alive && d <= nearest && is_enemy(client, c.entity)) {
            nearest = d;
            best = c.entity;
        }
    }
    for (const Npc& n : npcs_) {
        const double d = flat_distance(n.state.position, at);
        if (n.actor_kind >= 2 && !n.hidden && n.life == Life::alive && d <= nearest && is_enemy(client, n.entity)) {
            nearest = d;
            best = n.entity;
        }
    }
    return best;
}

// Detection (4.5): 0.25 u for each one found that `a`'s last use didn't,
// at its level, up to use_most_enemies; what it found kept for the next.
void GameServer::pay_found(Client& client, const AbilityDef& a, const std::vector<uint32_t>& found) {
    std::vector<uint32_t>& last = client.found_last[a.id];
    int fresh = 0;
    for (const uint32_t e : found) {
        if (fresh >= use_most_enemies) break;
        if (std::ranges::find(last, e) != last.end()) continue;
        ++fresh;
        pay_use(client, a.profession, use_found_units, use_level(e));
    }
    last = found;
}

// An escape or defence (4.5): 1 u once in use_repeat_seconds, at the level of
// the nearest enemy within `radius`, if there's one and it was `needed`.
void GameServer::pay_escape(Client& client, const AbilityDef& a, double radius, bool needed) {
    if (!needed) return;
    const uint32_t e = enemy_within(client, client.state.position, radius);
    if (e != 0 && fresh_use(client, a.id, 0)) pay_use(client, a.profession, use_escape_units, use_level(e));
}

// A damaging, slowing or debuffing use (4.5): 1 u for each enemy in a fight it
// landed on, at its level, up to use_most_enemies, each once in use_repeat_seconds.
// `hurts`: it does harm over time, which is a fight of its own.
void GameServer::pay_enemies(Client& client, const AbilityDef& a, const std::vector<uint32_t>& enemies, bool hurts) {
    int paid = 0;
    for (const uint32_t e : enemies) {
        if (paid >= use_most_enemies) break;
        if (e == 0 || !(hurts || in_fight(client, e)) || !fresh_use(client, a.id, e)) continue;
        ++paid;
        pay_use(client, a.profession, use_enemy_units, use_level(e));
    }
}

void GameServer::pay_sample(Client& client, const Npc& creature, const CompanionTemplate& tpl) {
    const XpSource xp_from(*this, "sample");
    const int level = std::max(1, creature.level > 0 ? creature.level : tpl.level);
    int64_t kill = npc_kill_xp ? npc_kill_xp(creature.entity) : 0;
    if (kill <= 0) kill = level_unit_xp(level);
    earn_specialist_xp(client, "bio_engineer", std::max<int64_t>(1, kill * 3 / 4), level);
}

// An order or buff (4.5): 0.5 u for each ally in a fight it reached, at your
// own level (pay_heal's rule), up to use_most_allies; and, if it reached you in a fight too (a
// buff meant for others: not a self-buff alone, like a Flourish), use_self_buff_share
// of that, by the same once-in-use_repeat_seconds rule (bug report 249: a solo
// Squad Leader could earn nothing).
void GameServer::pay_allies(Client& client, const AbilityDef& a, const std::vector<Client*>& allies) {
    int paid = 0;
    for (Client* t : allies) {
        if (paid >= use_most_allies) break;
        if (t == &client || !in_combat(*t) || !fresh_use(client, a.id, t->entity)) continue;
        ++paid;
        pay_use(client, a.profession, use_ally_units, own_use_level);
    }
    const bool for_others = a.radius > 0 || a.target == AbilityTarget::ally;
    if (for_others && std::ranges::find(allies, &client) != allies.end() && in_combat(client) &&
        fresh_use(client, a.id, client.entity)) {
        pay_use(client, a.profession, use_ally_units * use_self_buff_share, own_use_level);
    }
}

void GameServer::refresh_abilities(Client& client) {
    std::vector<std::string> list;
    if (config_.specialists != nullptr) {
        for (const std::string& id : loadout_of(client).abilities) {
            const AbilityDef* a = config_.specialists->ability(id);
            if (a != nullptr && (conquest_ ? !a->world_only : !a->match_only)) list.push_back(id);
        }
    }
    if (list != client.spec.abilities) {
        client.spec.abilities = std::move(list);
        ++client.spec.revision;
        client.spec.sync_tick = 0;
    }
}

// The active effects' modifiers as gear on each of the client's loadouts, so
// its own client predicts with them (they're sent with its resolved loadouts).
void GameServer::refresh_effect_gear(Client& client) {
    if (client.custom_loadouts.empty()) return;
    const std::optional<Gear> gear = effects_gear(client.spec.effects);
    for (Loadout& lo : client.custom_loadouts) {
        std::erase_if(lo.gear, [](const Gear& g) { return g.slot == "effects"; });
        if (gear) lo.gear.push_back(*gear);
    }
    const double share = client.stats.max_health > 0 ? client.health / client.stats.max_health : 1;
    client.stats = stats_for(loadout_of(client), client.species, config_.base_stats);
    if (client.life == Life::alive) client.health = std::clamp(share * client.stats.max_health, 1.0, client.stats.max_health);
    client.shield = std::min(client.shield, client.stats.shield_capacity);
    ++client.inventory_rev;
    client.last_sync_tick = 0;
}

void GameServer::give_effect(Client& client, TimedEffect effect) {
    if (client.life != Life::alive) return;
    if (effect.flags & effect_flag::debuff) {  // shrugged off in part (effect_resistance)
        const double kept = 1.0 - std::clamp(client.stats.effect_resistance, 0.0, max_mitigation);
        effect.remaining *= kept;
        effect.duration *= kept;
        if (effect.remaining <= 0) return;
        // Its slows, weaker (a perk's slow_resist: Juggernaut shrugs them off).
        if (const double resist = std::clamp(client.stats.slow_resist, 0.0, 1.0); resist > 0) {
            for (StatModifier& m : effect.modifiers) {
                const bool speed = m.stat == Stat::run_speed || m.stat == Stat::strafe_speed ||
                                   m.stat == Stat::sprint_factor || m.stat == Stat::sprint_strafe ||
                                   m.stat == Stat::acceleration || m.stat == Stat::jump_height;
                if (speed && m.multiply < 1) m.multiply = 1 - (1 - m.multiply) * (1 - resist);
                if (speed && m.add < 0) m.add *= 1 - resist;
            }
            std::erase_if(effect.modifiers, [](const StatModifier& m) { return m.add == 0 && m.multiply == 1; });
            if (effect.modifiers.empty() && effect.damage_per_second <= 0 && effect.flags == effect_flag::debuff) return;
        }
    }
    if (add_effect(client.spec.effects, std::move(effect))) refresh_effect_gear(client);
    ++client.spec.revision;
    client.spec.sync_tick = 0;
}

bool GameServer::granted(const Client& client, std::string_view profession, std::string_view grant) const {
    if (config_.professions != nullptr && !client.professions.empty()) {
        return has_grant(*config_.professions, client.professions, profession, grant);
    }
    // A match: what its loadout brought (fill_specialist_loadout).
    const std::string key = std::format("{}:{}", profession, grant);
    const std::vector<std::string>& g = loadout_of(client).grants;
    return std::find(g.begin(), g.end(), key) != g.end();
}

ProfessionStanding GameServer::entertainer_standing(const Client& client) const {
    if (config_.professions == nullptr) return {};
    return profession_standing(*config_.professions, client.professions, "entertainer");
}

const ItemDef* GameServer::played_instrument(const Client& client) const {
    if (config_.catalog == nullptr || !granted(client, "entertainer", "musician")) return nullptr;
    const auto instrument_of = [&](uint64_t item_id) -> const ItemDef* {
        for (const ItemInstance& inst : client.items) {
            if (inst.id != item_id) continue;
            const ItemDef* def = config_.catalog->find(inst.def_id);
            return def != nullptr && def->kind == ItemKind::instrument ? def : nullptr;
        }
        return nullptr;
    };
    if (!client.char_loadouts.empty()) {
        const CharacterLoadout& cl = client.char_loadouts[std::min(client.loadout, client.char_loadouts.size() - 1)];
        if (const auto it = cl.gear_ids.find(std::string(instrument_slot)); it != cl.gear_ids.end()) {
            if (const ItemDef* def = instrument_of(it->second)) return def;
        }
    }
    for (const ItemInstance& inst : client.items) {
        if (const ItemDef* def = instrument_of(inst.id)) return def;
    }
    return nullptr;
}

double GameServer::performer_radius(const Client& client) const {
    if (!granted(client, "entertainer", "musician")) return performance_radius;
    const ItemDef* instrument = played_instrument(client);
    return 20.0 + (instrument ? instrument->audience_radius : 0.0);
}

bool GameServer::inspire(Client& listener, const Client& performer_client, double gain, double* added) {
    const SpecialistBook* book = config_.specialists;
    const ProfessionStanding performer = entertainer_standing(performer_client);
    if (book == nullptr || performer.trained < 1 || gain <= 0 || listener.life != Life::alive) return false;
    SpecialistState& spec = listener.spec;
    // The menu grows with the performer's level (docs/PROFESSIONS.md).
    const auto offered = [&](const std::string& id) -> const InspirationDef* {
        const InspirationDef* d = book->inspiration(id);
        return d != nullptr && d->level <= performer.level ? d : nullptr;
    };
    // The listener's choice, if this performer offers it; else more of what
    // it has; else (having none) the first this performer offers. One it
    // doesn't offer is never written over.
    const InspirationDef* def = offered(spec.inspiration_choice);
    if (def == nullptr) def = offered(spec.inspiration.id);
    if (def == nullptr && !spec.inspiration.id.empty()) return false;
    for (const InspirationDef& d : book->inspirations()) {
        if (def == nullptr && d.level <= performer.level) def = &d;
    }
    if (def == nullptr) return false;
    Inspiration& insp = spec.inspiration;
    const bool virtuoso = granted(performer_client, "entertainer", "virtuoso");
    double strength = (virtuoso ? 1.0 : inspiration_strength(performer.level)) *
                      (granted(performer_client, "entertainer", "crowd_pleaser") ? 1.1 : 1.0);
    // (An Entertainment District's limits, H8f.)
    if (const CitySpecialization* spec = specialization_at(performer_client.state.position, "entertainment_district")) {
        strength *= 1.0 + spec->value;
    }
    if (insp.id != def->id) {
        insp = Inspiration{def->id, 0, strength};
    } else {
        insp.strength = std::max(insp.strength, strength);
    }
    const double cap = virtuoso ? virtuoso_inspiration_cap : inspiration_cap;
    const double before = insp.remaining;
    insp.remaining = std::max(insp.remaining, std::min(cap, insp.remaining + gain));
    if (added != nullptr) *added = std::max(0.0, insp.remaining - before);
    std::erase_if(spec.effects, [](const TimedEffect& e) { return e.id == "inspiration"; });
    sync_inspiration(listener);
    return true;
}

void GameServer::sync_inspiration(Client& client) {
    SpecialistState& spec = client.spec;
    if (store_ == nullptr && !spec.inspiration_carried && client.life == Life::alive) {
        spec.inspiration_carried = true;  // a match: what the hub's loadout brought
        spec.inspiration = parse_inspiration(loadout_of(client).inspiration).value_or(Inspiration{});
    }
    const auto it = std::find_if(spec.effects.begin(), spec.effects.end(),
                                 [](const TimedEffect& e) { return e.id == "inspiration"; });
    const InspirationDef* def = config_.specialists ? config_.specialists->inspiration(spec.inspiration.id) : nullptr;
    if (def == nullptr || spec.inspiration.remaining <= 0) {
        if (it != spec.effects.end()) {
            spec.effects.erase(it);
            refresh_effect_gear(client);
            ++spec.revision;
            spec.sync_tick = 0;
        }
        return;
    }
    if (client.life != Life::alive) return;
    if (it != spec.effects.end() && std::abs(it->remaining - spec.inspiration.remaining) < 2) return;
    if (it != spec.effects.end()) spec.effects.erase(it);
    give_effect(client, inspiration_effect(*def, spec.inspiration));
}

void GameServer::give_hit_effect(const WeaponDef& weapon, uint32_t attacker, Client& victim) {
    if (!hit_effect_lands(weapon, random_unit())) return;
    const HitEffect& h = *weapon.hit_effect;
    TimedEffect e;
    e.id = "hit:" + h.id;
    e.name = h.name;
    e.source = attacker;
    e.remaining = h.duration;
    e.duration = h.duration;
    e.modifiers = h.modifiers;
    e.damage_per_second = h.damage_per_second;
    e.damage_type = h.damage_type;
    e.flags = effect_flag::debuff;
    if (tactical_archetype(weapon.archetype)) e.credit_archetype = weapon.archetype;
    give_effect(victim, std::move(e));
}

void GameServer::give_hit_effect(const WeaponDef& weapon, uint32_t attacker, Npc& victim) {
    if (victim.life != Life::alive || !hit_effect_lands(weapon, random_unit())) return;
    const HitEffect& h = *weapon.hit_effect;
    const std::string id = "hit:" + h.id;
    const std::string credit = tactical_archetype(weapon.archetype) ? weapon.archetype : std::string();
    npc_base_speed_.try_emplace(victim.entity, victim.walk_speed, victim.run_speed);
    for (NpcEffect& e : npc_effects_) {
        if (e.entity == victim.entity && e.id == id) {  // refreshed, never stacked
            e.remaining = std::max(e.remaining, h.duration);
            e.source = attacker;
            e.credit_archetype = credit;
            return;
        }
    }
    npc_effects_.push_back({victim.entity, id, h.duration, modifier_multiply(h.modifiers, Stat::run_speed),
                            h.damage_per_second, h.damage_type, attacker, false, 1, 0, credit});
}

void GameServer::mark_entity(uint32_t entity, int team, uint32_t owner, double seconds, uint8_t kind) {
    for (Mark& m : marks_) {
        if (m.entity == entity && m.team == team && m.kind == kind && (team != -2 || m.owner == owner)) {
            m.remaining = std::max(m.remaining, seconds);
            return;
        }
    }
    marks_.push_back({entity, team, owner, seconds, kind});
}

void GameServer::break_cloak(Client& client) {
    if (has_effect_flag(client.spec.effects, effect_flag::cloaked)) {
        if (remove_effects(client.spec.effects, effect_flag::cloaked)) refresh_effect_gear(client);
        ++client.spec.revision;
        client.spec.sync_tick = 0;
    }
    if (client.spec.performing) {
        client.spec.performing = false;
        ++client.spec.revision;
        client.spec.sync_tick = 0;
    }
}

bool GameServer::bounty_pvp_allowed(uint32_t shooter, uint32_t victim) const {
    if (conquest_) return false;
    const Client* a = find(shooter);
    const Client* b = find(victim);
    if (a == nullptr || b == nullptr || a == b) return false;
    const auto hunts = [](const Client& hunter, const Client& mark) {
        if (!mark.spec.bounty_flag) return false;
        return std::any_of(hunter.jobs.begin(), hunter.jobs.end(), [&](const Job& j) {
            return j.kind == JobKind::pvp_mark && j.target_entity == mark.entity;
        });
    };
    // The hunter may strike their mark, and the mark may fight back.
    return hunts(*a, *b) || hunts(*b, *a);
}

double GameServer::vehicle_damage_factor(uint32_t driver) const {
    const Client* client = find(driver);
    if (client == nullptr) return 1;
    double factor = 1;
    for (const TimedEffect& e : client->spec.effects) {
        if (e.flags & effect_flag::vehicle_guard) factor = std::min(factor, std::clamp(e.heal_per_second, 0.1, 1.0));
    }
    // A Pilot's Reactor Tuning (45) and Armored Hull (85).
    if (granted(*client, "pilot", "reactor_tuning")) factor *= 0.9;
    if (granted(*client, "pilot", "armored_hull")) factor *= 0.85;
    return factor;
}

double GameServer::sample_quality(Client& client, bool harvested) {
    // A Field Harvester's (from a kill): the worse of two rolls. Its best is
    // as good as a sample taken by hand, only rarer (bug report 128: a flat
    // 10% off put the top tenth out of reach).
    double luck = random_unit();
    if (harvested) luck = std::min(luck, random_unit());
    double q = dna_quality(specialist_level(client, "bio_engineer"), luck);
    if (granted(client, "bio_engineer", "master_geneticist")) q += 0.05;
    return std::clamp(q, 0.05, 1.0);
}

double GameServer::gunnery(uint32_t attacker) const {
    const Client* c = attacker != 0 ? find(attacker) : nullptr;
    return c != nullptr && c->state.vehicle >= 0 && granted(*c, "pilot", "gunnery") ? 1.1 : 1.0;
}

void GameServer::ride_xp(Client& client, double dt) {
    const XpSource xp_from(*this, "riding");
    // Riding (driving, or in a gunner's seat) pays Pilot for net travel: how
    // far it got in each 30 s, so circling earns nothing, counted to a
    // speeder's 25 m/s (a starfighter's no more), 0.1 u at the Pilot's level
    // a kilometre. Riding alone is a trickle, about 2,000 hours to 100
    // (docs/XP_BALANCE.md, Pilot); 96 a minute on the move until 2026-12-22.
    constexpr double ride_window = 30;
    constexpr double ride_most_speed = 25;
    constexpr double ride_km_units = 0.1;
    SpecialistState& spec = client.spec;
    if (client.life != Life::alive || client.state.vehicle < 0) {
        spec.ride_time = 0;
        return;
    }
    // (A driver's state is the vehicle's; a gunner rides on its.)
    const Vehicle* gunned = client.state.seat > 0 ? vehicle_gunned_by(client.entity) : nullptr;
    const Vec3 at = client.state.seat > 0 && gunned != nullptr ? gunned->state.position : client.state.position;
    if (spec.ride_time <= 0) spec.ride_from = at;
    spec.ride_time += dt;
    if (spec.ride_time < ride_window) return;
    const double metres = std::min(flat_distance(at, spec.ride_from), ride_most_speed * spec.ride_time);
    spec.ride_time = 0;
    const int level = std::max(1, specialist_level(client, "pilot"));
    const auto xp = int64_t(std::llround(metres / 1000.0 * ride_km_units * double(level_unit_xp(level))));
    if (xp > 0) earn_profession_xp(client, "pilot", xp);
}

// ---------------------------------------------------------------------------
// Requests

void GameServer::handle_specialist_request(Client& client, const net::SpecialistRequest& request) {
    using R = net::SpecialistRequest;
    const SpecialistBook* book = config_.specialists;
    if (book == nullptr) return;
    switch (request.action) {
    case R::use_ability: {
        const AbilityDef* ability = book->ability(request.id);
        if (ability == nullptr) return;
        if (std::find(client.spec.abilities.begin(), client.spec.abilities.end(), ability->id) ==
            client.spec.abilities.end()) {
            notify(client.entity, std::format("{} isn't in this loadout's kit", ability->name));
            return;
        }
        if (client.life != Life::alive) return;
        if (client.switching_to >= 0) {
            notify(client.entity, "Busy: changing loadouts");
            return;
        }
        // With charges (Twin Charges), it's ready while a charge is: the
        // cooldown left is short of the time to refill all but one.
        const double cooldown = ability_cooldown_for(*ability, client.stats);
        const int charges = ability_charges(client, *ability);
        if (const auto it = client.spec.cooldowns.find(ability->id);
            it != client.spec.cooldowns.end() && it->second > cooldown * (charges - 1) + 1e-9) {
            return;
        }
        if (!client.spec.channel.empty()) {
            notify(client.entity, "Busy: finish or cancel what you're doing first");
            return;
        }
        // A Force power's cost (docs/JEDI.md, J5): refused, no cooldown, without it.
        if (ability->force > 0 && client.state.force + 1e-9 < ability->force) {
            notify(client.entity, std::format("{}: not enough Force", ability->name));
            return;
        }
        // What it heals or deals, as its user's garb makes it (docs/TAILORING.md).
        AbilityDef used = *ability;
        const double potency = ability_potency(used, client.stats);
        used.amount *= potency;
        used.amount_far *= potency;
        if (use_ability(client, used, request.target, request.position)) {
            if (ability->force > 0) {
                client.state.force = std::max(0.0, client.state.force - ability->force);
                if (const auto power = force_power_of(*ability)) {
                    events_.push_back({net::CombatEvent::force, client.entity, 0, float(*power)});
                }
            }
            show_action(client, ability->id, request.target,
                        ability->target == AbilityTarget::ground ? request.position : client.state.position);
            double& left = client.spec.cooldowns[ability->id];
            left = charges > 1 ? left + cooldown : cooldown;
            ++client.spec.revision;
            client.spec.sync_tick = 0;
            // (A channel begun counts when its bar fills: finish_channel.)
            if (client.spec.channel != ability->id) quest_event(client, "ability", ability->profession + "," + ability->id);
        }
        return;
    }
    case R::cancel_action:  // the Cancel Action key: a channel under way, or a performance
        // (A held Force power: its key let go, docs/JEDI.md J5b.)
        if (!client.spec.held.empty()) {
            end_held_power(client, "");
            return;
        }
        if (!client.spec.channel.empty() || client.spec.performing) {
            if (client.spec.performing) notify(client.entity, "You stop performing");
            client.spec.performing = false;
            drop_channel(client);
        }
        return;
    case R::companion_summon:
        summon_companion(client, uint64_t(std::max<int64_t>(0, request.amount)));
        return;
    case R::companion_dismiss:
        // (A record: just that one; else every one fielded.)
        if (request.amount > 0 && (uint64_t(request.amount) == client.spec.active_companion ||
                                   uint64_t(request.amount) == client.spec.second_companion)) {
            dismiss_one(client, uint64_t(request.amount));
            notify(client.entity, "Companion stored");
        } else if (client.spec.active_companion != 0 || client.spec.second_companion != 0) {
            dismiss_companion(client, false);
            notify(client.entity, "Companion stored");
        }
        return;
    case R::companion_command:
        for (ActiveCompanion& c : companions_) {
            if (c.owner != client.entity) continue;
            const auto mode = CompanionMode(std::clamp<int64_t>(request.amount, 0, 2));
            if (mode == CompanionMode::attack) {
                if (!is_enemy(client, request.target)) return;
                c.target = request.target;
            } else {
                c.target = 0;
            }
            if (mode == CompanionMode::guard) c.guard_at = request.position;
            c.mode = mode;
            c.route.clear();  // (somewhere new to go)
            c.route_age = 0;
            ++client.spec.revision;
            client.spec.sync_tick = 0;
        }
        return;
    case R::bazaar_browse:
    case R::bazaar_list:
    case R::bazaar_buy:
    case R::bazaar_cancel:
        bazaar_action(client, request);
        return;
    case R::post_bounty:
        post_bounty(client, request.id, request.amount);
        return;
    case R::slice_request:
        request_slice(client, request.item_id, request.id, request.text);
        return;
    case R::slice_answer:
        answer_slice(client, uint64_t(std::max<int64_t>(0, request.amount)), request.target == 1);
        return;
    default:
        datapad_action(client, request);
        return;
    }
}

// ---------------------------------------------------------------------------
// Abilities

bool GameServer::use_ability(Client& client, const AbilityDef& a, uint32_t target, Vec3 at) {
    if (client.spectating) {  // (a city battle's spectator affects nothing in it: bug report 43)
        notify(client.entity, "Spectators can't use abilities in the battle");
        return false;
    }
    const Vec3 from = client.state.position;
    const bool driving = client.state.vehicle >= 0;
    const bool vehicle_ability = a.effect == AbilityEffect::vehicle_repair || a.effect == AbilityEffect::vehicle_guard ||
                                 a.effect == AbilityEffect::vehicle_boost || a.effect == AbilityEffect::vehicle_flare;
    if (driving != vehicle_ability) {
        notify(client.entity, vehicle_ability ? "You need to be driving or flying" : "Not from a vehicle");
        return false;
    }
    const double reach = a.range > 0 ? a.range : touch_range;
    const auto in_reach = [&](Vec3 p) { return flat_distance(from, p) <= reach + 0.5 && std::abs(p.y - from.y) < reach + 4; };
    const auto position_of = [&](uint32_t e) -> std::optional<Vec3> {
        if (const Client* c = find(e)) return c->state.position;
        if (const Npc* n = find_npc(e)) return n->state.position;
        return std::nullopt;
    };
    // Where it lands: the point aimed at, within range (else as far as it reaches that way).
    Vec3 point = at;
    if (a.target == AbilityTarget::ground) {
        Vec3 d{at.x - from.x, 0, at.z - from.z};
        const double len = std::hypot(d.x, d.z);
        if (len > reach && len > 1e-6) {
            point = from + d * (reach / len);
        }
        point.y = world_.ground_at(point.x, point.z, std::max(point.y, from.y) + 2, 0.5).height;
        if (point.y < -1e8) point.y = from.y;
    } else if (a.target == AbilityTarget::self) {
        point = from;
    }
    const int team = field_team(client);
    const uint32_t me = client.entity;
    const std::string& profession = a.profession;
    // What it kills or hurts at once is its profession's (docs/XP_BALANCE.md
    // 4.5), whatever's in hand. (What it leaves in the field keeps its own.)
    const CreditScope credit(credit_, {me, {}, false, a.profession});
    // A task done standing still (admin request 259: Track, a Seeker Probe):
    // it begins a channel, held still under a progress bar as a harvest is
    // (held_channel), and its effect comes when the bar fills (finish_channel
    // uses it again with no Channel). Sample DNA begins its own, below, once
    // its creature's checked.
    const auto begin_task_channel = [&]() {
        client.spec.channel = a.id;
        client.spec.channel_target = 0;
        client.spec.channel_remaining = std::max(0.5, a.channel);
        client.spec.channel_from = from;
        ++client.spec.revision;
        client.spec.sync_tick = 0;
        return true;
    };

    // Allies within `radius` of `center` (the user too).
    const auto allies_near = [&](Vec3 center, double radius) {
        std::vector<Client*> out;
        for (Client& c : clients_) {
            if (c.life != Life::alive || flat_distance(c.state.position, center) > radius) continue;
            if (&c == &client || (conquest_ ? allied(c.team, client.team) : !pvp_allowed(me, c.entity))) {
                out.push_back(&c);
            }
        }
        return out;
    };
    const auto hurt = [&](uint32_t e, double amount, DamageType type) {
        if (Client* c = find(e)) {
            damage(*c, amount, type, me);
        } else if (Npc* n = find_npc(e)) {
            damage_npc(*n, amount, type, me);
        }
    };
    const auto enemies_near = [&](Vec3 center, double radius) {
        std::vector<uint32_t> out;
        for (const Client& c : clients_) {
            if (c.life == Life::alive && flat_distance(c.state.position, center) <= radius && is_enemy(client, c.entity)) {
                out.push_back(c.entity);
            }
        }
        for (const Npc& n : npcs_) {
            if (n.actor_kind >= 2 && !n.hidden && n.life == Life::alive &&
                flat_distance(n.state.position, center) <= radius && is_enemy(client, n.entity)) {
                out.push_back(n.entity);
            }
        }
        return out;
    };
    const auto snare_npc = [&](uint32_t e, double seconds, double speed, double dps, bool tranq) {
        Npc* n = find_npc(e);
        if (n == nullptr) return;
        npc_base_speed_.try_emplace(e, n->walk_speed, n->run_speed);
        npc_effects_.push_back({e, a.id, seconds, speed, dps, a.damage_type, me, tranq, 1, 0, {}, a.profession});
    };
    // A Squad Leader's orders: a Field Commander's last and reach half again.
    const bool order = a.profession == "squad_leader" && a.effect == AbilityEffect::buff;
    const double order_scale = order && granted(client, "squad_leader", "field_commander") ? 1.5 : 1.0;
    const auto buff_effect = [&]() {
        TimedEffect e;
        e.id = a.id;
        e.name = a.name;
        e.source = me;
        e.remaining = e.duration = std::max(1.0, a.duration * order_scale);
        e.modifiers = a.modifiers;
        if (a.flair) e.flags |= effect_flag::holo_flair;
        return e;
    };

    // Under fire (4.5's escapes): hurt or hitting lately, or a missile locking on.
    const auto under_fire = [&] {
        return in_combat(client) || std::any_of(clients_.begin(), clients_.end(), [&](const Client& c) {
                   return c.missile_target == me && c.missile_lock > 0;
               });
    };
    switch (a.effect) {
    case AbilityEffect::buff: {
        std::vector<Client*> targets;
        if (a.target == AbilityTarget::ally) {
            Client* t = target != 0 ? find(target) : &client;
            if (t == nullptr || t->life != Life::alive || !in_reach(t->state.position)) t = &client;
            if (t != &client && (conquest_ ? !allied(t->team, client.team) : pvp_allowed(me, t->entity))) t = &client;
            targets.push_back(t);
        } else if (a.radius > 0) {
            targets = allies_near(from, a.radius * order_scale);
        } else {
            targets.push_back(&client);
        }
        for (Client* t : targets) give_effect(*t, buff_effect());
        const bool was_marked = std::any_of(marks_.begin(), marks_.end(), [&](const Mark& m) { return m.entity == me; });
        if (a.unmark) {  // (a Smuggler's Getaway: whatever showed them is gone)
            std::erase_if(marks_, [&](const Mark& m) { return m.entity == me; });
        }
        // Shields Up and Press On (a Squad Leader's 25): what an order carries besides.
        if (order) {
            const double seconds = std::max(1.0, a.duration * order_scale);
            const auto rider = [&](const char* id, const char* name, std::vector<StatModifier> mods) {
                for (Client* t : targets) give_effect(*t, {id, name, me, seconds, seconds, mods});
            };
            if (granted(client, "squad_leader", "shields_up")) {
                rider("sl_shields_up", "Shields Up", {{Stat::shield_recharge, 0, 1.5}, {Stat::shield_delay, -1, 1}});
            }
            if (granted(client, "squad_leader", "press_on")) {
                rider("sl_press_on", "Press On", {{Stat::ability_cooldown, 0, 0.8}, {Stat::slow_resist, 0.5, 1}});
            }
        }
        // Second Wind: once a life, an order fills its side's stamina too.
        if (order && !client.spec.second_wind_used && granted(client, "squad_leader", "second_wind")) {
            client.spec.second_wind_used = true;
            for (Client* t : targets) {
                MoveState s = t->state;
                s.energy = t->stats.move.max_energy;
                set_state(t->entity, s);
            }
        }
        // (4.5: an order, 0.5 u for each ally in a fight it reached; Getaway,
        // an escape while marked or under fire.)
        if (a.unmark) {
            pay_escape(client, a, 30.0, was_marked || under_fire());
        } else {
            pay_allies(client, a, targets);
        }
        return true;
    }
    case AbilityEffect::heal: {
        Client* t = target != 0 ? find(target) : &client;
        const bool doctor = a.profession == "doctor";
        // Defibrillator (a Doctor's 65): a heal on an ally fallen in the last 10 s brings them back.
        if (t != nullptr && t != &client && t->life == Life::dead && doctor && in_reach(t->state.position) &&
            (conquest_ ? allied(t->team, client.team) : !pvp_allowed(me, t->entity)) &&
            granted(client, "doctor", "defibrillator")) {
            const uint32_t delay = uint32_t(std::lround(config_.respawn_delay * config_.tick_rate));
            const uint32_t fell = t->respawn_tick > delay ? t->respawn_tick - delay : 0;
            if (tick_ - fell <= uint32_t(10 * config_.tick_rate)) {
                t->life = Life::alive;
                t->health = std::max(1.0, t->stats.max_health / 3);
                t->shield = 0;
                t->state.velocity = {};
                t->wants_spawn.reset();
                notify(t->entity, std::format("{} brought you back!", client.name));
                // (4.5: a full bar's healing, a third given back three times
                // over, only for one whose wounds were enemies'.)
                if (t->enemy_hurt > 0) pay_use(client, profession, heal_bar_units(profession), own_use_level);
                return true;
            }
        }
        if (t == nullptr || t->life != Life::alive || !in_reach(t->state.position) ||
            // (the open world: not one you may fight, as a city battle's other sides)
            (t != &client && (conquest_ ? !allied(t->team, client.team) : pvp_allowed(me, t->entity)))) {
            notify(client.entity, "No ally in reach");
            return false;
        }
        // Who it reaches and how much: Field Triage (85) all of the side
        // within 8 m in full; else Splash (45) those within 5 m at half. (A
        // Medical Center's or Entertainment District's limits: more, H8f.)
        double amount = a.amount;
        if (const CitySpecialization* spec = specialization_at(
                client.state.position, doctor ? "medical_center"
                                              : a.profession == "entertainer" ? "entertainment_district" : "")) {
            amount *= 1.0 + spec->value;
        }
        std::vector<std::pair<Client*, double>> healed_who{{t, amount}};
        if (doctor && granted(client, "doctor", "triage")) {
            for (Client* o : allies_near(t->state.position, 8.0)) {
                if (o != t) healed_who.emplace_back(o, amount);
            }
        } else if (doctor && granted(client, "doctor", "splash")) {
            for (Client* o : allies_near(t->state.position, 5.0)) {
                if (o != t) healed_who.emplace_back(o, amount * 0.5);
            }
        }
        // Nobody it reaches hurt: refused, so no cooldown is spent on it.
        if (std::none_of(healed_who.begin(), healed_who.end(),
                         [](const auto& w) { return w.first->health < w.first->stats.max_health; })) {
            notify(client.entity, t == &client ? "You're at full health" : std::format("{} is at full health", t->name));
            return false;
        }
        // Lingering Bacta (45): 12 health a second for 10 s after.
        const bool lingering = doctor && granted(client, "doctor", "lingering_bacta");
        // Paid for what it gives back, whatever took it, at the Doctor's
        // own level (pay_heal: 4.5; half on yourself, the owner's call,
        // 2026-12-23; falls and your own hurt pay too, bug report 246).
        for (const auto& [who, amount] : healed_who) {
            double counted = 0;
            const double h = heal(*who, amount, &counted);
            pay_heal(client, profession, *who, counted);
            if (conquest_ && who != &client) client.match_damage += h;  // (healing takes part: took_part)
            if (lingering) {
                TimedEffect e{"doc_lingering_bacta", "Lingering Bacta", me, 10, 10, {}};
                e.heal_per_second = 12;
                give_effect(*who, std::move(e));
            }
            if (h > 0 && who != &client) notify(who->entity, std::format("{} healed you (+{})", client.name, int(h)));
        }
        return true;
    }
    case AbilityEffect::blind: {
        // A flashbang (a Smuggler's): every enemy near with a clear line to
        // its burst is blinded. A player sees white, no HUD; a bot, an NPC,
        // a companion or a creature can't see to pick anyone out or aim
        // (impairment; bug report 260: before, it touched players alone,
        // and a bot only had its screen whited out, which it never looks
        // at). Not through a wall, nor at someone well over or under it (a
        // flyer overhead). No slow.
        const double radius = std::max(0.5, a.radius);
        const Vec3 burst = point + Vec3{0, 0.6, 0};
        std::vector<uint32_t> blinded;
        for (const uint32_t e : enemies_near(point, radius)) {
            const std::optional<Vec3> spot = position_of(e);
            if (!spot || std::abs(spot->y - point.y) > radius + 2.0) continue;
            if (world_.raycast(burst, *spot + Vec3{0, height_on(e, 1.0), 0})) continue;
            if (blind(e, a.duration, me, a.id, a.name)) blinded.push_back(e);
        }
        explosions_.push_back({me, net::droid_explosion_weapon, point, {0, 1, 0}, float(std::max(1.0, a.radius))});
        pay_enemies(client, a, blinded);
        return true;
    }
    case AbilityEffect::heal_area: {
        const std::vector<Client*> near = allies_near(point, std::max(1.0, a.radius));
        if (std::none_of(near.begin(), near.end(), [](const Client* t) { return t->health < t->stats.max_health; })) {
            notify(client.entity, "No one there is hurt");
            return false;
        }
        for (Client* t : near) {
            double counted = 0;
            const double h = heal(*t, a.amount, &counted);
            pay_heal(client, profession, *t, counted);  // (what it gives back teaches: 4.5)
            if (conquest_ && t != &client) client.match_damage += h;  // (healing takes part: took_part)
        }
        return true;
    }
    case AbilityEffect::damage_area: {
        const std::vector<uint32_t> hit = enemies_near(point, std::max(0.5, a.radius));
        for (const uint32_t e : hit) {
            hurt(e, a.amount, a.damage_type);
            if (!a.modifiers.empty() && a.duration > 0) {
                if (Client* c = find(e)) {
                    TimedEffect daze = buff_effect();
                    daze.flags |= effect_flag::debuff;
                    give_effect(*c, std::move(daze));
                } else {
                    snare_npc(e, a.duration, modifier_multiply(a.modifiers, Stat::run_speed), 0, false);
                }
            }
        }
        explosions_.push_back({me, net::droid_explosion_weapon, point, {0, 1, 0}, float(std::max(1.0, a.radius))});
        pay_enemies(client, a, hit);
        return true;
    }
    case AbilityEffect::hazard: {
        Hazard h;
        h.id = next_field_id_++;
        h.owner = me;
        h.team = team;
        h.position = point;
        h.radius = std::max(1.0, a.radius);
        h.remaining = std::max(1.0, a.duration);
        h.damage_per_second = a.amount;
        h.damage_type = a.damage_type;
        h.kind = a.amount > 0 ? std::string(damage_type_name(a.damage_type)) : "smoke";
        h.profession = a.profession;
        hazards_.push_back(h);
        // (4.5: a cloud that hurts, 1 u for each enemy in it in a fight;
        // smoke, an escape: an enemy within 30 m, and you under fire.)
        if (a.amount > 0) {
            pay_enemies(client, a, enemies_near(point, h.radius));
        } else {
            pay_escape(client, a, 30.0, under_fire());
        }
        return true;
    }
    case AbilityEffect::cleanse: {
        // One ally, or (with a Radius: Purge) everyone of its side near.
        std::vector<Client*> targets;
        if (a.radius > 0) {
            targets = allies_near(from, a.radius);
        } else {
            Client* t = target != 0 ? find(target) : &client;
            if (t == nullptr || t->life != Life::alive || !in_reach(t->state.position)) t = &client;
            targets.push_back(t);
        }
        std::vector<Client*> freed;
        for (Client* t : targets) {
            if (has_effect_flag(t->spec.effects, effect_flag::debuff)) freed.push_back(t);
            if (remove_effects(t->spec.effects, effect_flag::debuff)) refresh_effect_gear(*t);
            ++t->spec.revision;
            t->spec.sync_tick = 0;
        }
        // (4.5: only with something to remove, 2 u for each one freed, at
        // your own level, a quarter yourself, up to use_most_enemies; 1 u
        // until request 335.)
        int paid = 0;
        for (Client* t : freed) {
            if (paid >= use_most_enemies || !fresh_use(client, a.id, t->entity)) continue;
            ++paid;
            pay_use(client, profession, use_cleanse_units * (t == &client ? use_self_cleanse_share : 1.0), own_use_level);
        }
        return true;
    }
    case AbilityEffect::revive: {
        Client* t = target != 0 ? find(target) : nullptr;
        if (t == nullptr) {
            // The nearest fallen ally in reach.
            double best = reach + 0.5;
            for (Client& c : clients_) {
                if (&c != &client && c.life == Life::dead && (!conquest_ || allied(c.team, client.team))) {
                    const double d = flat_distance(c.state.position, from);
                    if (d <= best) {
                        best = d;
                        t = &c;
                    }
                }
            }
        }
        if (t == nullptr || t == &client || t->life != Life::dead || !in_reach(t->state.position) ||
            (conquest_ && !allied(t->team, client.team))) {
            notify(client.entity, "No fallen ally in reach");
            return false;
        }
        t->life = Life::alive;
        t->health = std::max(1.0, t->stats.max_health * std::clamp(a.amount, 0.05, 1.0));
        t->shield = 0;
        t->state.velocity = {};
        t->wants_spawn.reset();
        notify(t->entity, std::format("{} brought you back!", client.name));
        // (4.5: a full bar's healing, for one whose wounds were enemies'.)
        if (t->enemy_hurt > 0) pay_use(client, profession, heal_bar_units(profession), own_use_level);
        return true;
    }
    case AbilityEffect::cloak: {
        TimedEffect e = buff_effect();
        e.flags |= effect_flag::cloaked;
        give_effect(client, std::move(e));
        std::erase_if(marks_, [&](const Mark& m) { return m.entity == me; });
        pay_escape(client, a, 30.0, true);  // (4.5: an enemy within 30 m)
        return true;
    }
    case AbilityEffect::mark: {
        const auto p = position_of(target);
        if (!p || !is_enemy(client, target) || !in_reach(*p) || hidden_from(me, target)) {
            notify(client.entity, "No enemy in sight to mark");
            return false;
        }
        mark_entity(target, conquest_ ? team : -1, me, a.duration, net::FieldMark::marked);
        // Marked for Death (a Bounty Hunter's): its modifiers on the one marked
        // too, a debuff a cleanse ends; on an NPC, the damage it takes.
        if (!a.modifiers.empty()) {
            if (Client* c = find(target)) {
                TimedEffect e = buff_effect();
                e.flags |= effect_flag::debuff;
                give_effect(*c, std::move(e));
            } else if (const double taken = modifier_multiply(a.modifiers, Stat::damage_taken); taken != 1) {
                std::erase_if(npc_effects_, [&](const NpcEffect& e) { return e.entity == target && e.id == a.id; });
                npc_effects_.push_back({target, a.id, std::max(0.5, a.duration), 1, 0, a.damage_type, me, false, taken});
            }
        }
        pay_enemies(client, a, {target});
        return true;
    }
    case AbilityEffect::snare: {
        const auto p = position_of(target);
        if (!p || !is_enemy(client, target) || !in_reach(*p) || hidden_from(me, target)) {
            notify(client.entity, "No enemy in reach");
            return false;
        }
        if (Client* c = find(target)) {
            TimedEffect e = buff_effect();
            e.flags |= effect_flag::debuff;
            e.damage_per_second = std::max(0.0, a.amount);
            e.damage_type = a.damage_type;
            e.credit_profession = a.profession;
            give_effect(*c, std::move(e));
        } else {
            snare_npc(target, std::max(0.5, a.duration), modifier_multiply(a.modifiers, Stat::run_speed),
                      std::max(0.0, a.amount), false);
        }
        pay_enemies(client, a, {target}, a.amount > 0);  // (a toxin's harm)
        return true;
    }
    case AbilityEffect::jump: {
        MoveState s = client.state;
        const double yaw = s.yaw;
        const Vec3 forward{-std::sin(yaw), 0, -std::cos(yaw)};
        s.velocity = s.velocity * 0.5 + forward * (a.amount * 0.6);
        s.velocity.y = a.amount;
        s.grounded = false;
        set_state(me, s);
        pay_escape(client, a, 30.0, under_fire());
        return true;
    }
    case AbilityEffect::deploy: {
        if (a.deploy == DeployKind::spawn_beacon && !conquest_) return false;
        // One of each kind per owner: a new one replaces the old (a Trapper keeps two traps).
        const bool two = a.deploy == DeployKind::trap && granted(client, "ranger", "trapper");
        if (two) {
            int kept = 0;
            for (auto it = deployables_.rbegin(); it != deployables_.rend(); ++it) {
                if (it->owner == me && it->ability == a.id && ++kept > 1) it->remaining = 0;
            }
            std::erase_if(deployables_, [&](const Deployable& d) { return d.owner == me && d.ability == a.id && d.remaining <= 0; });
        } else {
            std::erase_if(deployables_, [&](const Deployable& d) { return d.owner == me && d.ability == a.id; });
        }
        Deployable d;
        d.id = next_field_id_++;
        d.kind = a.deploy;
        d.ability = a.id;
        d.owner = me;
        d.team = team;
        d.position = point;
        d.radius = std::max(0.5, a.radius);
        d.remaining = std::max(1.0, a.duration);
        if (a.deploy == DeployKind::sensor && granted(client, "ranger", "scout_leader")) d.remaining *= 2;  // (a Ranger's 85)
        d.amount = a.amount;
        deployables_.push_back(d);  // (paid for what it does: 4.5, update_specialists)
        return true;
    }
    case AbilityEffect::strike:
        strikes_.push_back(
            {me, team, point, std::max(1.0, a.radius), a.amount, a.damage_type, std::max(0.5, a.delay), a.id});
        return true;
    case AbilityEffect::supply:
        // (Paid as allies take them: 4.5, advance_pickups.)
        spawn_pickup(PickupKind::health_large, point + Vec3{0.8, 0.3, 0}, me, profession);
        spawn_pickup(PickupKind::ammo, point + Vec3{-0.8, 0.3, 0}, me, profession);
        spawn_pickup(PickupKind::ammo, point + Vec3{0, 0.3, 0.8}, me, profession);
        return true;
    case AbilityEffect::vehicle_repair: {
        // (The one it drives: state.vehicle is its class.)
        const auto classes = vehicle_classes();
        Vehicle* driven = vehicle_of(client.entity);
        if (driven == nullptr || size_t(driven->cls) >= classes.size()) {
            notify(client.entity, "You need to be driving or flying");
            return false;
        }
        Vehicle& v = *driven;
        const double top = classes[size_t(v.cls)].max_health;
        if (v.health >= top) {
            notify(client.entity, "Your vehicle isn't damaged");
            return false;
        }
        const double was = v.health;
        v.health = std::min(top, v.health + top * std::clamp(a.amount, 0.0, 1.0));
        // (4.5: 2 u for each full hull bar restored under fire, at the Pilot's level.)
        if (under_fire() || enemy_within(client, from, 150.0) != 0) {
            pay_use(client, profession, 2.0 * (v.health - was) / top, specialist_level(client, profession));
        }
        return true;
    }
    case AbilityEffect::vehicle_guard: {
        TimedEffect e = buff_effect();
        e.flags |= effect_flag::vehicle_guard;
        e.heal_per_second = 0;
        // (Carried in heal_per_second: the share of damage the vehicle still takes.)
        e.heal_per_second = std::clamp(a.amount > 0 ? a.amount : 0.5, 0.1, 1.0);
        give_effect(client, std::move(e));
        pay_escape(client, a, 150.0, under_fire());  // (4.5: Evasive, under fire)
        return true;
    }
    case AbilityEffect::vehicle_boost: {
        // (Its modifiers reach the client's own prediction as the effects' gear.)
        give_effect(client, buff_effect());
        pay_escape(client, a, 150.0, under_fire());
        return true;
    }
    case AbilityEffect::vehicle_flare: {
        TimedEffect e = buff_effect();
        e.flags |= effect_flag::vehicle_flare;
        give_effect(client, std::move(e));
        pay_escape(client, a, 150.0, under_fire());  // (4.5: Flares, under fire or locked)
        return true;
    }
    case AbilityEffect::companion_repair:
    case AbilityEffect::companion_overcharge: {
        // Every one fielded of its kind (two with a Creature Handler's The Pack).
        const bool for_droids = profession == "droid_operations";
        bool any = false, other_kind = false, reached = false, mended = false;
        std::vector<std::pair<int, double>> paid;  // (each one's level, and its units: 4.5; paid at your own: pay_heal's rule)
        for (ActiveCompanion& c : companions_) {
            Npc* npc = c.owner == me ? find_npc(c.entity) : nullptr;
            if (npc == nullptr || npc->life != Life::alive) continue;
            const CompanionTemplate* tpl = config_.specialists->companion(c.template_id);
            if ((tpl && tpl->kind == CompanionKind::droid) != for_droids) {
                other_kind = true;
                continue;
            }
            any = true;
            const bool fighting = in_combat(client) || (npc->last_damaged_tick != 0 && double(tick_ - npc->last_damaged_tick) <=
                                                                                         out_of_combat_delay * config_.tick_rate);
            if (a.effect == AbilityEffect::companion_repair) {
                if (!in_reach(npc->state.position)) continue;
                reached = true;
                mended |= npc->health < npc->max_health;
                const double was = npc->health;
                npc->health = std::min(npc->max_health, npc->health + npc->max_health * std::clamp(a.amount, 0.0, 1.0));
                // (4.5: 2 u for each full bar restored in a fight.)
                if (fighting && npc->max_health > 0) paid.emplace_back(npc->level, 2.0 * (npc->health - was) / npc->max_health);
            } else {
                reached = true;
                if (fighting) paid.emplace_back(npc->level, 0.5);  // (4.5: as an order reaching an ally in a fight)
                // (A Droid Operator's Combat Programming: twice as long.)
                const bool programmed = for_droids && granted(client, "droid_operations", "combat_programming");
                c.overcharge = std::max(1.0, a.duration) * (programmed ? 2.0 : 1.0);
                c.overcharge_factor = std::max(1.0, a.amount);
            }
        }
        if (!any) {
            notify(client.entity, other_kind ? (for_droids ? "That's for droids" : "That's for creatures") : "No companion fielded");
            return false;
        }
        if (!reached) {
            notify(client.entity, "Your companion is out of reach");
            return false;
        }
        if (a.effect == AbilityEffect::companion_repair && !mended) {
            notify(client.entity, "Your companion isn't hurt");
            return false;
        }
        for (const auto& [level, units] : paid) pay_use(client, profession, units, own_use_level);
        return true;
    }
    case AbilityEffect::companion_self_destruct: {
        // A Droid Operator's droids blow up where they stand, then go back to
        // the datapad with the wait of one destroyed.
        std::vector<uint64_t> gone;
        std::vector<uint32_t> hits;
        for (const ActiveCompanion& c : companions_) {
            const Npc* npc = c.owner == me ? find_npc(c.entity) : nullptr;
            if (npc == nullptr || npc->life != Life::alive || !c.template_id.starts_with("droid_")) continue;
            const Vec3 at = npc->state.position;
            const std::vector<uint32_t> hit = enemies_near(at, std::max(0.5, a.radius));
            for (const uint32_t e : hit) hurt(e, a.amount, a.damage_type);
            hits.insert(hits.end(), hit.begin(), hit.end());
            explosions_.push_back({me, net::droid_explosion_weapon, at, {0, 1, 0}, float(std::max(1.0, a.radius))});
            gone.push_back(c.record);
        }
        if (gone.empty()) {
            notify(client.entity, "No droid fielded");
            return false;
        }
        for (const uint64_t record : gone) dismiss_one(client, record);
        client.spec.companion_cooldown = std::max(client.spec.companion_cooldown, companion_death_wait(client, true));
        pay_enemies(client, a, hits);
        return true;
    }
    case AbilityEffect::perform:
        // Performing already: it carries on (no fresh start to the dance),
        // only its taper's clock starts over. Moving stops it, or Cancel Action.
        if (client.spec.performing) {
            client.spec.perform_elapsed = 0;
            notify(client.entity, "You play on to a fresh crowd");
            return true;
        }
        if (in_combat(client)) {
            notify(client.entity, "Not in a fight: performances are for when it's over");
            return false;
        }
        // A Musician plays an instrument (a Dancer needs none).
        if (granted(client, "entertainer", "musician") && played_instrument(client) == nullptr) {
            notify(client.entity, "You need an instrument to play: carry one, or put one in your gear's Instrument slot");
            return false;
        }
        client.spec.performing = true;
        client.spec.perform_pulse = 1.0;
        client.spec.perform_elapsed = 0;
        notify(client.entity, "You begin to perform");
        return true;
    case AbilityEffect::track: {
        if (a.channel > 0) return begin_task_channel();  // (scouting: the trails when it's done)
        int found = 0;
        std::vector<uint32_t> trails;
        for (const Npc& n : npcs_) {
            if (n.actor_kind == 2 && !n.hidden && n.life == Life::alive &&
                flat_distance(n.state.position, from) <= a.radius) {
                bool companion = false;
                for (const ActiveCompanion& c : companions_) companion = companion || c.entity == n.entity;
                if (companion) continue;
                // Scout Leader (a Ranger's 85): for their whole side, twice as long.
                if (granted(client, "ranger", "scout_leader")) {
                    mark_entity(n.entity, team, me, a.duration * 2, net::FieldMark::tracked);
                } else {
                    mark_entity(n.entity, -2, me, a.duration, net::FieldMark::tracked);
                }
                ++found;
                trails.push_back(n.entity);
            }
        }
        notify(client.entity, found ? std::format("You pick up {} trail(s)", found) : "No tracks here");
        pay_found(client, a, trails);
        return true;
    }
    case AbilityEffect::seeker: {
        if (a.channel > 0) {
            // (Nothing to seek: refused now, not when the bar fills.)
            const bool any = std::any_of(client.jobs.begin(), client.jobs.end(), [&](const Job& j) {
                return j.target_entity != 0 && position_of(j.target_entity).has_value();
            });
            if (!any) {
                notify(client.entity, "No marks to seek");
                return false;
            }
            return begin_task_channel();
        }
        int found = 0;
        std::vector<uint32_t> sought;
        for (Job& j : client.jobs) {
            if (j.target_entity == 0) continue;
            if (const auto p = position_of(j.target_entity)) {
                if (j.kind == JobKind::npc_mark || j.kind == JobKind::pvp_mark) {
                    j.waypoint = *p;  // a mark's last known whereabouts: the quest's waypoint
                    for (QuestStep& step : j.quest.steps) {
                        if (step.kind == QuestStepKind::kill) step.where = *p;
                    }
                }
                mark_entity(j.target_entity, -2, me, a.duration, net::FieldMark::bounty);
                ++found;
                sought.push_back(j.target_entity);
            }
        }
        if (found == 0) {
            notify(client.entity, "No marks to seek");
            return false;
        }
        ++client.quest_rev;
        client.quest_sync_tick = 0;
        pay_found(client, a, sought);
        return true;
    }
    case AbilityEffect::hvt: {
        const Client* best = nullptr;
        for (const Client& c : clients_) {
            if (c.life == Life::alive && is_enemy(client, c.entity) && (!best || c.kills > best->kills)) best = &c;
        }
        if (best == nullptr) {
            notify(client.entity, "No enemies to spot");
            return false;
        }
        mark_entity(best->entity, team, me, a.duration, net::FieldMark::marked);
        notify(client.entity, std::format("HVT spotted: {}", best->name));
        pay_found(client, a, {best->entity});
        return true;
    }
    case AbilityEffect::force_push:
    case AbilityEffect::force_pull: {
        // Battlefront II's push and pull (docs/JEDI.md, J5): its cone, from
        // where the user looks; spent though it touches no one, as there.
        const bool pull = a.effect == AbilityEffect::force_pull;
        const std::vector<uint32_t> touched = force_cone(client, at, a.range, a.arc, a.targets);
        for (const uint32_t e : touched) {
            if (a.amount > 0) hurt(e, a.amount, a.damage_type);
            force_shove(client, e, a.knockback, a.stagger, pull);
            events_.push_back({net::CombatEvent::force, me, e,
                               float(pull ? net::ForcePower::pull : net::ForcePower::push)});
        }
        pay_enemies(client, a, touched);  // (at the Force's half: pay_use)
        return true;
    }
    case AbilityEffect::saber_throw: {
        // The lit saber in hand, thrown (docs/JEDI.md, J5c): flown in
        // update_saber_throw, drawn as a bolt the server moves.
        const WeaponDef* held = weapon_in_slot(loadout_of(client), client.state.combat.weapon);
        if (held == nullptr || held->saber_color.empty() || held->projectile != Projectile::melee) {
            notify(client.entity, std::format("{}: needs a lightsaber in hand", a.name));
            return false;
        }
        if (client.spec.thrown_bolt != 0) return false;
        const Vec3 hand = client.state.position + Vec3{0, client.body.at(1.3), 0};
        Vec3 dir = at - hand;
        if (std::hypot(at.x - hand.x, at.z - hand.z) < 1.0) {
            dir = {-std::sin(double(client.state.yaw)), 0, -std::cos(double(client.state.yaw))};
        }
        dir = dir * (1.0 / std::max(1e-6, dir.length()));
        Bolt bolt;
        bolt.id = next_bolt_++;
        bolt.owner = client.entity;
        bolt.team = client.team;
        bolt.weapon = uint8_t(client.state.combat.weapon);
        bolt.def = *held;
        bolt.def.projectile = Projectile::saber;
        bolt.position = hand;
        bolt.velocity = dir * a.speed;
        bolt.life = a.range / a.speed + a.return_time + 2.0;  // (a backstop: it's ended when caught)
        bolt.visual = true;
        bolts_.push_back(bolt);
        SpecialistState& spec = client.spec;
        spec.thrown_bolt = bolt.id;
        spec.thrown = a.id;
        spec.thrown_dir = dir;
        spec.thrown_out = a.range / a.speed;
        spec.thrown_back = -1;
        spec.thrown_hit.clear();
        return true;
    }
    case AbilityEffect::choke:
    case AbilityEffect::lightning: {
        // Held (docs/JEDI.md, J5b): it starts here, and goes on in
        // update_held_power while its key is down and the Force lasts.
        if (!client.spec.held.empty()) return false;
        if (client.state.force < 1) {
            notify(client.entity, std::format("{}: not enough Force", a.name));
            return false;
        }
        uint32_t whom = 0;
        if (a.effect == AbilityEffect::choke) {
            const std::vector<uint32_t> found = force_cone(client, at, a.range, a.arc, 1);
            if (found.empty()) {
                notify(client.entity, std::format("{}: no enemy in reach", a.name));
                return false;
            }
            whom = found.front();
        }
        client.spec.held = a.id;
        client.spec.held_target = whom;
        client.spec.held_time = 0;
        client.spec.held_pulse = 0;
        client.spec.held_touched = false;
        return true;
    }
    case AbilityEffect::sample_dna: {
        Npc* n = find_npc(target);
        const bool usable = n != nullptr && n->actor_kind == 2 && !n->hidden && in_reach(n->state.position);
        const CompanionTemplate* tpl = usable && n->look >= 1 && size_t(n->look) <= looks_.size()
                                           ? config_.specialists->companion_for_look(looks_[size_t(n->look) - 1])
                                           : nullptr;
        bool companion = false;
        for (const ActiveCompanion& c : companions_) companion = companion || (n && c.entity == n->entity);
        if (!usable || tpl == nullptr || companion) {
            notify(client.entity, "No creature to sample in reach");
            return false;
        }
        // One sample per creature: once it respawns it's a new one (docs/XP_BALANCE.md).
        if (client.spec.has_sampled(n->entity, n->spawn_count)) {
            notify(client.entity, std::format("You've already taken a sample from this {}", tpl->name));
            return false;
        }
        if (client.spec.samples.size() >= max_samples) {
            notify(client.entity, "Your sample case is full");
            return false;
        }
        client.spec.channel = a.id;
        client.spec.channel_target = target;
        client.spec.channel_remaining = std::max(0.5, a.channel);
        client.spec.channel_from = from;
        notify(client.entity, "Sampling... hold still");
        return true;
    }
    }
    return false;
}

std::optional<net::ForcePower> GameServer::force_power_of(const AbilityDef& a) {
    switch (a.effect) {
    case AbilityEffect::force_push: return net::ForcePower::push;
    case AbilityEffect::force_pull: return net::ForcePower::pull;
    case AbilityEffect::choke: return net::ForcePower::choke;
    case AbilityEffect::lightning: return net::ForcePower::lightning;
    case AbilityEffect::saber_throw: return net::ForcePower::saber_throw;
    case AbilityEffect::heal:
    case AbilityEffect::heal_area: return a.force > 0 ? std::optional(net::ForcePower::heal) : std::nullopt;
    default: return std::nullopt;
    }
}

std::vector<uint32_t> GameServer::force_cone(const Client& user, Vec3 aim, double range, double arc, int most) const {
    const Vec3 eye = user.state.position + Vec3{0, user.body.at(1.4), 0};  // (its own body's: body.h)
    // Toward what the user looks at (the crosshair's point); none: ahead.
    Vec3 dir = aim - eye;
    if (std::hypot(aim.x - eye.x, aim.z - eye.z) < 1.0) {
        dir = {-std::sin(double(user.state.yaw)), 0, -std::cos(double(user.state.yaw))};
    }
    dir = dir * (1.0 / std::max(1e-6, dir.length()));
    const double cos_half = std::cos(std::clamp(arc, 1.0, 360.0) * 0.5 * std::numbers::pi / 180.0);
    std::vector<std::pair<double, uint32_t>> found;
    const auto consider = [&](uint32_t entity, Vec3 feet) {
        const Vec3 chest = feet + Vec3{0, height_on(entity, 1.0), 0};
        const Vec3 to = chest - eye;
        const double distance = to.length();
        if (distance > range + 0.5 || distance < 1e-4) return;
        // (One close enough to touch is always in it.)
        if (distance > 1.5 && to.dot(dir) / distance < cos_half) return;
        if (const auto blocked = world_.raycast(eye, chest); blocked && *blocked < 0.98) return;
        found.emplace_back(distance, entity);
    };
    for (const Client& c : clients_) {
        // (Not one driving or flying: Battlefront's powers don't touch vehicles.)
        if (c.life == Life::alive && c.state.vehicle < 0 && is_enemy(user, c.entity)) consider(c.entity, c.state.position);
    }
    for (const Npc& n : npcs_) {
        if (n.actor_kind >= 2 && !n.hidden && n.life == Life::alive && is_enemy(user, n.entity)) {
            consider(n.entity, n.state.position);
        }
    }
    std::sort(found.begin(), found.end());
    if (most > 0 && found.size() > size_t(most)) found.resize(size_t(most));
    std::vector<uint32_t> out;
    for (const auto& [distance, entity] : found) out.push_back(entity);
    return out;
}

// How often a held power strikes (s): its damage comes in these steps.
constexpr double held_pulse_seconds = 0.25;

void GameServer::update_held_power(Client& client, double dt) {
    SpecialistState& spec = client.spec;
    if (spec.held.empty()) return;
    const AbilityDef* a = config_.specialists != nullptr ? config_.specialists->ability(spec.held) : nullptr;
    if (a == nullptr || client.life != Life::alive || client.state.vehicle >= 0 || client.state.stagger > 0.05) {
        end_held_power(client, "");
        return;
    }
    // Its drain, and none of the pool's refill while it's held (Battlefront's
    // energy doesn't come back while a power uses it).
    client.state.force -= (a->force_rate + client.stats.move.force_regen) * dt;
    if (client.state.force <= 0) {
        client.state.force = 0;
        end_held_power(client, "Out of Force");
        return;
    }
    spec.held_time += dt;
    if (a->duration > 0 && spec.held_time >= a->duration) {
        end_held_power(client, "");
        return;
    }
    client.action_until = std::max(client.action_until, now_ + 0.3);  // (still shown: ongoing)
    const uint32_t me = client.entity;
    const CreditScope credit(credit_, {me, {}, false, a->profession});
    const auto hurt = [&](uint32_t e, double amount) {
        if (Client* c = find(e)) {
            damage(*c, amount, a->damage_type, me);
        } else if (Npc* n = find_npc(e)) {
            damage_npc(*n, amount, a->damage_type, me);
        }
    };
    const Vec3 eye = client.state.position + Vec3{0, client.body.at(1.4), 0};
    const Vec3 ahead{-std::sin(double(client.state.yaw)), 0, -std::cos(double(client.state.yaw))};
    spec.held_pulse -= dt;
    const bool strike = spec.held_pulse <= 0;
    if (strike) spec.held_pulse += held_pulse_seconds;

    if (a->effect == AbilityEffect::choke) {
        // Held up by the throat: lifted toward a body's height off the
        // ground, held still and helpless, hurt while it lasts; let go if
        // they get away (out of reach or sight) or die.
        MoveState* held = nullptr;
        if (Client* c = find(spec.held_target); c != nullptr && c->life == Life::alive && c->state.vehicle < 0) {
            held = &c->state;
            stagger(*c, 0.3);
        } else if (Npc* n = find_npc(spec.held_target); n != nullptr && n->life == Life::alive && !n->hidden) {
            held = &n->state;
            n->state.stagger = std::max(n->state.stagger, 0.3f);
        }
        const Vec3 chest = held != nullptr ? held->position + Vec3{0, height_on(spec.held_target, 1.0), 0} : Vec3{};
        const auto blocked = held != nullptr ? world_.raycast(eye, chest) : std::nullopt;
        if (held == nullptr || (chest - eye).length() > a->range + 3 || (blocked && *blocked < 0.98)) {
            end_held_power(client, "");
            return;
        }
        const double floor = world_.ground_at(held->position.x, held->position.z, held->position.y + 1, 0.5).height;
        const double lift = (floor < -1e8 ? held->position.y : floor) + 1.2;
        held->position.y = std::min(lift, held->position.y + 2.0 * dt);
        held->velocity = {};
        held->grounded = false;
        if (strike) {
            hurt(spec.held_target, a->amount * ability_potency(*a, client.stats) * held_pulse_seconds);
            events_.push_back({net::CombatEvent::force, me, spec.held_target, float(net::ForcePower::choke)});
            spec.held_touched = true;
        }
        return;
    }
    if (a->effect == AbilityEffect::lightning && strike) {
        // Every enemy in the cone it's turned to, more up close.
        const double potency = ability_potency(*a, client.stats);  // (Force garb's)
        const double near = a->amount * potency;
        const double far = (a->amount_far > 0 ? a->amount_far : a->amount) * potency;
        for (const uint32_t e : force_cone(client, eye + ahead * 10.0, a->range, a->arc, a->targets)) {
            const Client* c = find(e);
            const Npc* n = c == nullptr ? find_npc(e) : nullptr;
            const Vec3 at = c != nullptr ? c->state.position : n != nullptr ? n->state.position : client.state.position;
            const double t = std::clamp((at - client.state.position).length() / std::max(1.0, a->range), 0.0, 1.0);
            hurt(e, (near + (far - near) * t) * held_pulse_seconds);
            events_.push_back({net::CombatEvent::force, me, e, float(net::ForcePower::lightning)});
            spec.held_touched = true;
        }
    }
}

void GameServer::end_held_power(Client& client, std::string_view why) {
    SpecialistState& spec = client.spec;
    if (spec.held.empty()) return;
    const AbilityDef* a = config_.specialists != nullptr ? config_.specialists->ability(spec.held) : nullptr;
    // Choke's victim falls, a moment off balance.
    if (a != nullptr && a->effect == AbilityEffect::choke) {
        if (Client* c = find(spec.held_target)) {
            if (c->life == Life::alive) stagger(*c, 0.5);
        } else if (Npc* n = find_npc(spec.held_target)) {
            if (n->life == Life::alive) n->state.stagger = std::max(n->state.stagger, 0.5f);
        }
    }
    // (4.5, at the Force's half: the one it held, or the nearest enemy
    // lightning reached, in a fight, once in use_repeat_seconds.)
    if (a != nullptr && spec.held_touched) {
        const uint32_t whom = spec.held_target != 0 ? spec.held_target : enemy_within(client, client.state.position, a->range);
        pay_enemies(client, *a, {whom});
    }
    spec.held.clear();
    spec.held_target = 0;
    client.action_until = std::min(client.action_until, now_);
    if (!why.empty()) notify(client.entity, std::string(why));
}

void GameServer::update_saber_throw(Client& client, double dt) {
    SpecialistState& spec = client.spec;
    if (spec.thrown_bolt == 0) return;
    const AbilityDef* a = config_.specialists != nullptr ? config_.specialists->ability(spec.thrown) : nullptr;
    const auto bolt = std::ranges::find_if(bolts_, [&](const Bolt& b) { return b.id == spec.thrown_bolt; });
    if (a == nullptr || bolt == bolts_.end() || client.life != Life::alive) {
        end_saber_throw(client);
        return;
    }
    const Vec3 from = bolt->position;
    Vec3 to;
    if (spec.thrown_back < 0) {
        // Out toward the crosshair; a wall turns it back.
        to = from + spec.thrown_dir * (a->speed * dt);
        spec.thrown_out -= dt;
        if (const auto wall = shot_hit(from, to)) {
            to = from + (to - from) * std::max(0.0, wall->t - 0.05);
            spec.thrown_out = 0;
        }
        if (spec.thrown_out <= 0) spec.thrown_back = a->return_time;
    } else {
        // Back to the hand, through anything (the Force brings it), in
        // Battlefront's ReturnDuration wherever it turned; caught there.
        const Vec3 hand = client.state.position + Vec3{0, client.body.at(1.3), 0};
        const Vec3 gap = hand - from;
        const double left = std::max(dt, spec.thrown_back);
        spec.thrown_back -= dt;
        if (gap.length() < 0.6 || spec.thrown_back <= 0) {
            end_saber_throw(client);
            return;
        }
        to = from + gap * std::min(1.0, dt / left);
    }
    bolt->position = to;
    bolt->velocity = (to - from) * (1.0 / std::max(1e-6, dt));
    // Whom it passes through (each once a throw).
    const Vec3 path = to - from;
    const double path_len2 = std::max(1e-9, path.dot(path));
    const auto passes = [&](Vec3 feet, double middle = 1.0) {
        const Vec3 chest = feet + Vec3{0, middle, 0};
        const double t = std::clamp((chest - from).dot(path) / path_len2, 0.0, 1.0);
        return (from + path * t - chest).length() <= std::max(0.5, a->radius);
    };
    const uint32_t me = client.entity;
    const CreditScope credit(credit_, {me, {}, false, a->profession});
    std::vector<uint32_t> struck;
    for (const Client& c : clients_) {
        if (c.entity != me && c.life == Life::alive && c.state.vehicle < 0 && is_enemy(client, c.entity) &&
            passes(c.state.position, c.body.at(1.0))) {
            struck.push_back(c.entity);
        }
    }
    for (const Npc& n : npcs_) {
        if (n.actor_kind >= 2 && !n.hidden && n.life == Life::alive && is_enemy(client, n.entity) && passes(n.state.position)) {
            struck.push_back(n.entity);
        }
    }
    for (const uint32_t e : struck) {
        if (std::ranges::find(spec.thrown_hit, e) != spec.thrown_hit.end()) continue;
        spec.thrown_hit.push_back(e);
        if (Client* c = find(e)) {
            damage(*c, a->amount, a->damage_type, me);
        } else if (Npc* n = find_npc(e)) {
            damage_npc(*n, a->amount, a->damage_type, me);
        }
        events_.push_back({net::CombatEvent::force, me, e, float(net::ForcePower::saber_throw)});
    }
}

void GameServer::end_saber_throw(Client& client) {
    SpecialistState& spec = client.spec;
    if (spec.thrown_bolt == 0) return;
    std::erase_if(bolts_, [&](const Bolt& b) { return b.id == spec.thrown_bolt; });
    if (const AbilityDef* a = config_.specialists != nullptr ? config_.specialists->ability(spec.thrown) : nullptr) {
        pay_enemies(client, *a, spec.thrown_hit);  // (4.5, at the Force's half)
    }
    spec.thrown_bolt = 0;
    spec.thrown.clear();
    spec.thrown_hit.clear();
}

void GameServer::force_shove(const Client& user, uint32_t victim, double speed, double down, bool pull) {
    const Vec3 from = user.state.position;
    // A pull brings them to the user's feet: thrown toward them as far as
    // that is (less a body's length), over the same arc a push takes.
    const auto toward_user = [&](Vec3 at) {
        const double gap = std::max(0.0, std::hypot(at.x - from.x, at.z - from.z) - 1.5);
        const double gravity = MoveParams{}.gravity;
        return std::min(speed, std::sqrt(gap * gravity / (2 * 0.35)));
    };
    const auto mirrored = [&](Vec3 at) { return Vec3{2 * at.x - from.x, at.y, 2 * at.z - from.z}; };
    // (Killed by its harm: the body thrown all the same, bug report 80.)
    if (Client* c = find(victim)) {
        if (c->life == Life::waiting) return;
        knock_back(*c, pull ? mirrored(c->state.position) : from, pull ? toward_user(c->state.position) : speed);
        if (down > 0 && c->life == Life::alive) {
            stagger(*c, down);
            TimedEffect e;
            e.id = "npc:knockdown";
            e.name = "Knocked Down";
            e.source = user.entity;
            e.remaining = e.duration = down;
            e.flags = uint16_t(effect_flag::debuff);
            give_effect(*c, std::move(e));
        }
    } else if (Npc* n = find_npc(victim)) {
        if (n->hidden || (n->life != Life::alive && n->pose == surrendered_pose)) return;
        const Vec3 at = n->state.position;
        const Vec3 origin = pull ? mirrored(at) : from;
        const double v = pull ? toward_user(at) : speed;
        Vec3 away{at.x - origin.x, 0, at.z - origin.z};
        const double l = std::hypot(away.x, away.z);
        away = l > 1e-4 ? away * (1 / l) : Vec3{0, 0, 1};
        away.y = 0.35;  // (off its feet, as knock_back throws)
        n->state.velocity += away * v;
        n->state.grounded = false;
        if (down > 0) n->state.stagger = std::max(n->state.stagger, float(down));
    }
}

void GameServer::finish_channel(Client& client) {
    if (client.spec.channel == wreck_channel) {
        const uint64_t job = client.spec.channel_target;
        client.spec.channel.clear();
        ++client.spec.revision;
        client.spec.sync_tick = 0;
        finish_wreck(client, job);
        return;
    }
    if (corpse_channel(client.spec.channel)) {
        const uint32_t corpse = client.spec.channel_target;
        const bool salvage = client.spec.channel == droid_channel;
        client.spec.channel.clear();
        ++client.spec.revision;
        client.spec.sync_tick = 0;
        finish_corpse_harvest(client, corpse, salvage);
        return;
    }
    const SpecialistBook* book = config_.specialists;
    const AbilityDef* a = book ? book->ability(client.spec.channel) : nullptr;
    const uint32_t target = client.spec.channel_target;
    client.spec.channel.clear();
    ++client.spec.revision;
    client.spec.sync_tick = 0;
    // A task's channel (Track, a Seeker Probe: admin request 259): its
    // effect and its experience now the bar's full, as at once before;
    // its quest step with them. (Still in the kit, and alive.)
    if (a != nullptr && a->target != AbilityTarget::creature) {
        if (client.life != Life::alive ||
            std::find(client.spec.abilities.begin(), client.spec.abilities.end(), a->id) == client.spec.abilities.end()) {
            return;
        }
        AbilityDef used = *a;
        used.channel = 0;
        const double potency = ability_potency(used, client.stats);
        used.amount *= potency;
        used.amount_far *= potency;
        if (use_ability(client, used, target, client.state.position)) {
            quest_event(client, "ability", a->profession + "," + a->id);
        }
        return;
    }
    Npc* n = find_npc(target);
    if (a == nullptr || n == nullptr || n->hidden || n->look < 1 || size_t(n->look) > looks_.size()) {
        notify(client.entity, "It got away");
        return;
    }
    const CompanionTemplate* tpl = book->companion_for_look(looks_[size_t(n->look) - 1]);
    if (tpl == nullptr || flat_distance(n->state.position, client.state.position) > a->range * 1.5 + 2) {
        notify(client.entity, "It got away");
        return;
    }
    if (a->effect == AbilityEffect::sample_dna) {
        if (client.spec.has_sampled(n->entity, n->spawn_count)) {  // (sampled some other way meanwhile)
            notify(client.entity, std::format("You've already taken a sample from this {}", tpl->name));
            return;
        }
        client.spec.mark_sampled(n->entity, n->spawn_count);
        DnaSample s{client.spec.next_sample_id++, tpl->id, sample_quality(client, false)};
        client.spec.samples.push_back(s);
        client.spec.dirty = true;
        notify(client.entity, std::format("DNA sample: {} (quality {})", tpl->name, int(std::round(s.quality * 100))));
        pay_sample(client, *n, *tpl);  // ((60 + 20 a tier) x 8 until 2026-12-22)
        quest_event(client, "ability", a->profession + "," + a->id);  // (its quest step now: admin request 259)
        return;
    }
    // (Taming went, admin request 241: creatures come from eggs only.)
}

// ---------------------------------------------------------------------------
// Companions

void GameServer::fit_companion_augment_request(Client& client, uint64_t record_id, uint64_t item_id, int socket) {
    const SpecialistBook* book = config_.specialists;
    if (book == nullptr || store_ == nullptr || config_.catalog == nullptr || client.character == 0) return;
    const auto rec = std::find_if(client.spec.companions.begin(), client.spec.companions.end(),
                                  [&](const CompanionRecord& r) { return r.id == record_id; });
    const auto item = std::find_if(client.items.begin(), client.items.end(),
                                   [&](const ItemInstance& i) { return i.id == item_id; });
    if (rec == client.spec.companions.end() || item == client.items.end()) return;
    const CompanionTemplate* tpl = book->companion(rec->template_id);
    const CompanionAugment* augment = book->augment(item->def_id);
    if (tpl == nullptr) return;
    if (augment == nullptr) {
        const ItemDef* def = config_.catalog->find(item->def_id);
        notify(client.entity, std::format("{} isn't a companion enhancement.", def ? def->display_name : item->def_id));
        return;
    }
    if (const std::string why = companion_augment_fit_problem(*augment, *tpl, *rec, socket); !why.empty()) {
        notify(client.entity, why);
        return;
    }
    // Anyone, anywhere, as gear's (docs/AUGMENTS.md), out of a fight.
    if (in_combat(client)) {
        notify(client.entity, "Not in a fight: fitting an enhancement takes a steady hand.");
        return;
    }
    const std::string destroyed = fit_companion_augment(*rec, augment->id, socket);
    // The augment is spent (one of a stack).
    if (item->quantity > 1) {
        --item->quantity;
        store_->update_item_quantity(item->id, item->quantity);
    } else {
        store_->remove_item(item->id);
        client.items.erase(item);
    }
    ++client.inventory_rev;
    client.last_sync_tick = 0;
    // Out now: it fights as fitted at once.
    refresh_fielded_companion(client, *rec);
    client.spec.dirty = true;
    ++client.spec.revision;
    client.spec.sync_tick = 0;
    const CompanionAugment* old = destroyed.empty() ? nullptr : book->augment(destroyed);
    notify(client.entity, old == nullptr ? std::format("Fitted {} into {}.", augment->name, rec->name)
                                         : std::format("Fitted {} into {}; the {} in that slot is destroyed.",
                                                       augment->name, rec->name, old->name));
}

// ---------------------------------------------------------------------------
// Companion perks (docs/COMPANIONS.md, 3): picks, switches and behaviors

namespace {

// Its behaviors' numbers (docs/COMPANIONS.md, 3: a starting point, Phase 6's to tune).
constexpr double taunt_every = 15, taunt_reach = 10, taunt_time = 4;
constexpr double bodyguard_reach = 6, bodyguard_share = 0.15;
constexpr double fetch_reach = 20, fetch_every = 1.5;
constexpr double intercept_reach = 15, intercept_every = 20, intercept_stagger = 0.75;
constexpr double rally_reach = 8, rally_taken = 0.95;
constexpr double distract_time = 3, distract_dealt = 0.9;
constexpr double bloodlust_time = 6;
constexpr double last_stand_at = 0.2, last_stand_time = 6;
constexpr double second_wind_at = 0.25, second_wind_heal = 0.15;
constexpr double sniff_reach = 10;
constexpr double flank_bonus = 1.15, throat_bonus = 1.25, throat_below = 0.25;
constexpr double rend_share = 0.2, rend_time = 4;
constexpr double mark_bonus = 1.05;
constexpr double first_heal_bonus = 1.5, first_heal_gap = 15;
constexpr double burst_share = 0.5;  // each of a droid's three burst shots, of a hit
constexpr double support_burst = 2;  // a support's burst heal, of a heal

// A special made for a companion's own blow: a stagger (a lunge, an
// opening, a stun burst).
NpcSpecial companion_blow(std::string id, std::string name, double stagger) {
    NpcSpecial s;
    s.id = std::move(id);
    s.name = std::move(name);
    s.delivery = SpecialDelivery::melee;
    s.clip = pose_special_1;
    s.windup = 0.4;
    s.stagger = stagger;
    return s;
}

// Whether `from` is beside or behind someone facing `yaw` at `at` (out of
// the 120 degrees before them).
bool beside_or_behind(Vec3 at, float yaw, Vec3 from) {
    const Vec3 facing{-std::sin(double(yaw)), 0, -std::cos(double(yaw))};
    const Vec3 d{from.x - at.x, 0, from.z - at.z};
    const double l = std::hypot(d.x, d.z);
    return l > 1e-3 && (facing.x * d.x + facing.z * d.z) / l <= 0.5;
}

}  // namespace

void GameServer::pick_companion_perk_request(Client& client, uint64_t record_id, int mark, int choice) {
    const SpecialistBook* book = config_.specialists;
    if (book == nullptr) return;
    const auto rec = std::find_if(client.spec.companions.begin(), client.spec.companions.end(),
                                  [&](const CompanionRecord& r) { return r.id == record_id; });
    if (rec == client.spec.companions.end()) return;
    if (const std::string why = companion_perk_pick_problem(*rec, mark, choice); !why.empty()) {
        notify(client.entity, why);
        return;
    }
    if (rec->perks[size_t(mark - 1)] == choice) return;
    // Free to change, as a profession's perks, but out of a fight.
    if (in_combat(client)) {
        notify(client.entity, "Not in a fight: a companion learns a new way of fighting out of one.");
        return;
    }
    rec->perks[size_t(mark - 1)] = uint8_t(choice);
    rec->behaviors_off = uint16_t(rec->behaviors_off & ~(1u << (mark - 1)));  // (a new pick starts switched on)
    refresh_fielded_companion(client, *rec);
    client.spec.dirty = true;
    ++client.spec.revision;
    client.spec.sync_tick = 0;
    const CompanionPerk* p = choice > 0 ? book->companion_perk(mark, choice - 1) : nullptr;
    notify(client.entity, p != nullptr ? std::format("{} knows {} ({}).", rec->name, p->name, mark_name(mark))
                                       : std::format("{} has no {} companion perk now.", rec->name, mark_name(mark)));
}

void GameServer::switch_companion_behavior_request(Client& client, uint64_t record_id, int mark, bool on) {
    const SpecialistBook* book = config_.specialists;
    if (book == nullptr || mark < 1 || mark > companion_perk_tiers) return;
    const auto rec = std::find_if(client.spec.companions.begin(), client.spec.companions.end(),
                                  [&](const CompanionRecord& r) { return r.id == record_id; });
    if (rec == client.spec.companions.end()) return;
    if (companion_pick_behavior(*book, *rec, mark) == CompanionBehavior::none) {
        notify(client.entity, "That pick isn't something it does itself: nothing to switch.");
        return;
    }
    const auto bit = uint16_t(1u << (mark - 1));
    const bool was_on = (rec->behaviors_off & bit) == 0;
    if (was_on == on) return;
    rec->behaviors_off = uint16_t(on ? rec->behaviors_off & ~bit : rec->behaviors_off | bit);
    refresh_fielded_companion(client, *rec);
    client.spec.dirty = true;
    ++client.spec.revision;
    client.spec.sync_tick = 0;
    const CompanionPerk* p = book->companion_perk(mark, rec->perks[size_t(mark - 1)] - 1);
    notify(client.entity, std::format("{}: {} {}.", rec->name, p != nullptr ? p->name : "that", on ? "on" : "off"));
}

bool GameServer::companion_signature(ActiveCompanion& c, Client& owner, Npc& npc, double dt) {
    const SpecialistBook* book = config_.specialists;
    const CompanionTemplate* tpl = book != nullptr ? book->companion(c.template_id) : nullptr;
    if (tpl == nullptr) return false;
    const Vec3 me = npc.state.position;
    const auto interval = [&] { return special_interval * (1.0 + 0.5 * random_unit()); };
    // A support's: a burst heal, when someone in its reach is hurt.
    if (c.stats.role == CompanionRole::support) {
        if (c.signature_ready > 0) return false;
        const double reach = 8 + c.stats.reach;
        const auto patient = [&](const Client& t) {
            return t.life == Life::alive && flat_distance(t.state.position, me) <= reach &&
                   (&t == &owner || (conquest_ ? allied(t.team, owner.team) : true));
        };
        if (std::none_of(clients_.begin(), clients_.end(), [&](const Client& t) {
                return patient(t) && t.health < t.stats.max_health * 0.6;
            })) {
            return false;
        }
        c.signature_ready = interval();
        for (Client& t : clients_) {
            if (patient(t)) heal(t, c.stats.healing * support_burst);
        }
        return false;
    }
    const MoveState* ts = state_of(c.target);
    // A droid's burst: its three shots, a little apart.
    if (c.burst_left > 0) {
        c.burst_next -= dt;
        if (ts == nullptr) {
            c.burst_left = 0;
            return false;
        }
        if (c.burst_next <= 0) {
            --c.burst_left;
            c.burst_next = 0.15;
            const Vec3 aim = ts->position + Vec3{0, height_on(c.target, 1.0), 0};
            if (flat_distance(ts->position, me) <= c.stats.attack_range + 0.5 && !shot_hit(me + Vec3{0, 1.0, 0}, aim)) {
                companion_strike(c, owner, npc, c.target, c.stats.damage * burst_share, c.stats.damage_type);
                impacts_.push_back({c.entity, 0, aim, {0, 1, 0}, true});
            }
        }
        return false;
    }
    static const NpcSpecial lunge = companion_blow("lunge", "Lunge", 0.5);
    static const NpcSpecial stun = companion_blow("stunattack", "Stun Burst", 1.0);
    const CompanionSignature* sig = tpl->kind == CompanionKind::creature ? book->signature(tpl->look) : nullptr;
    const auto special_of = [&](int pick) -> const NpcSpecial& {
        return pick >= 0 ? book->npc_specials().specials()[sig->uses[size_t(pick)].special] : lunge;
    };
    if (c.signature_pending == -3) {
        if (ts == nullptr || c.signature_ready > 0) return false;
        const double dist = flat_distance(ts->position, me);
        const double middle = height_on(c.target, 1.0);  // (a player's body's middle: body.h)
        const bool sees = !shot_hit(me + Vec3{0, 1.0, 0}, ts->position + Vec3{0, middle, 0});
        if (tpl->kind == CompanionKind::droid) {
            // Its primary function's: a stun emitter's stagger, else a blaster's burst.
            if (dist > c.stats.attack_range + 0.5 || !sees) return false;
            c.signature_ready = interval();
            if (c.primary == "dmod_stun_emitter") {
                companion_strike(c, owner, npc, c.target, c.stats.damage, c.stats.damage_type, &stun);
                impacts_.push_back({c.entity, 0, ts->position + Vec3{0, middle, 0}, {0, 1, 0}, true});
            } else {
                c.burst_left = 3;
                c.burst_next = 0;
            }
            return false;
        }
        int pick = -3;
        if (sig != nullptr && !sig->uses.empty()) {
            if (c.special_ready.size() != sig->uses.size()) c.special_ready.assign(sig->uses.size(), 0.0);
            std::vector<int> usable;
            for (size_t i = 0; i < sig->uses.size(); ++i) {
                if (c.special_ready[i] > 0) continue;
                const NpcSpecial& s = book->npc_specials().specials()[sig->uses[i].special];
                bool in_reach = false;
                switch (s.delivery) {
                case SpecialDelivery::melee:
                case SpecialDelivery::shot: in_reach = dist <= c.stats.attack_range + s.reach; break;
                case SpecialDelivery::area: in_reach = dist <= s.radius + tpl->radius; break;
                case SpecialDelivery::ranged:
                    in_reach = sig->spit.has_value() && dist <= (s.reach > 0 ? s.reach : 30.0) && sees;
                    break;
                default: break;  // (a boss's circles, heals and the rest: not a companion's)
                }
                if (in_reach) usable.push_back(int(i));
            }
            if (!usable.empty()) pick = usable[std::min(usable.size() - 1, size_t(random_unit() * double(usable.size())))];
        } else if (dist <= c.stats.attack_range + 0.5) {
            pick = -2;  // a kind with none lunges
        }
        if (pick == -3) return false;
        const NpcSpecial& s = special_of(pick);
        c.signature_pending = pick;
        c.signature_at = s.windup;
        c.signature_ready = interval();
        if (pick >= 0) c.special_ready[size_t(pick)] = s.cooldown;
        npc.pose = s.clip;
        npc_special_tell(c.entity, s, c.target, s.windup);
        return true;
    }
    // Winding up, it stands; then it strikes.
    c.signature_at -= dt;
    if (ts == nullptr || (c.signature_pending >= 0 && (sig == nullptr || size_t(c.signature_pending) >= sig->uses.size()))) {
        c.signature_pending = -3;
        npc.pose = 0;
        return false;
    }
    if (c.signature_at > 0) return true;
    const int pick = c.signature_pending;
    c.signature_pending = -3;
    const NpcSpecial& s = special_of(pick);
    const int rank = pick >= 0 ? sig->uses[size_t(pick)].rank : 1;
    const double dist = flat_distance(ts->position, me);
    const DamageType type = s.damage_type.value_or(c.stats.damage_type);
    const double amount = c.stats.damage * special_damage(s, rank);
    npc.pose = pose_attack;
    switch (s.delivery) {
    case SpecialDelivery::melee:
    case SpecialDelivery::shot:
        // (Stepped out of its reach meanwhile: a miss.)
        if (dist <= c.stats.attack_range + s.reach + 0.6) companion_strike(c, owner, npc, c.target, amount, type, &s, rank);
        break;
    case SpecialDelivery::area: {
        const double r = s.radius + tpl->radius;
        std::vector<uint32_t> foes;
        for (const Client& t : clients_) {
            if (t.life == Life::alive && flat_distance(t.state.position, me) <= r &&
                std::abs(t.state.position.y - me.y) <= r + 2 && is_enemy(owner, t.entity) &&
                !hidden_from(owner.entity, t.entity)) {
                foes.push_back(t.entity);
            }
        }
        for (const Npc& n : npcs_) {
            if (n.actor_kind >= 2 && !n.hidden && n.life == Life::alive && n.entity != c.entity &&
                flat_distance(n.state.position, me) <= r && std::abs(n.state.position.y - me.y) <= r + 2 &&
                is_enemy(owner, n.entity)) {
                foes.push_back(n.entity);
            }
        }
        for (const uint32_t v : foes) companion_strike(c, owner, npc, v, amount, type, &s, rank);
        break;
    }
    case SpecialDelivery::ranged:
        if (sig != nullptr && sig->spit && *sig->spit < max_spits) {
            // Its spit as drawn (harming nothing: the hit lands as it's thrown).
            const Vec3 mouth = me + Vec3{0, tpl->height * 0.7, 0};
            const Vec3 chest = ts->position + Vec3{0, height_on(c.target, 1.0), 0};
            Vec3 d = chest - mouth;
            const double length = d.length();
            if (length > 1e-3 && !shot_hit(mouth, chest)) {
                d = d * (1.0 / length);
                Bolt bolt;
                bolt.id = next_bolt_++;
                bolt.owner = c.entity;
                bolt.team = field_team(owner);
                bolt.weapon = uint8_t(spit_weapon_base + *sig->spit);
                bolt.position = mouth;
                bolt.def.name = "creature_spit";
                bolt.def.projectile = Projectile::bolt;
                bolt.def.bolt_speed = s.speed;
                bolt.def.bolt_gravity = 0;
                bolt.def.bolt_life = length / std::max(1.0, s.speed);
                bolt.velocity = d * s.speed;
                bolt.life = bolt.def.bolt_life;
                bolt.visual = true;
                bolts_.push_back(std::move(bolt));
                companion_strike(c, owner, npc, c.target, amount, type, &s, rank);
            }
        }
        break;
    default: break;
    }
    return true;
}

void GameServer::companion_support_pulse(ActiveCompanion& c, Client& owner, const Npc& npc) {
    const bool linked = c.template_id.starts_with("droid_") && granted(owner, "droid_operations", "sensor_link");
    const double reach = (linked ? 12.0 : 8.0) + c.stats.reach;
    for (Client& t : clients_) {
        if (t.life != Life::alive || flat_distance(t.state.position, npc.state.position) > reach) continue;
        if (&t != &owner && !(conquest_ ? allied(t.team, owner.team) : true)) continue;
        double amount = c.stats.healing * (c.overcharge > 0 ? c.overcharge_factor : 1);
        const double max = std::max(1.0, t.stats.max_health);
        const double share = t.health / max;
        // A support's reading of its perks (docs/COMPANIONS.md, 3).
        if (c.stats.has(CompanionBehavior::flank) && share < 0.5) amount *= flank_bonus;
        if (c.stats.has(CompanionBehavior::throat) && share < throat_below) amount *= throat_bonus;
        if (c.stats.has(CompanionBehavior::pounce)) {
            const auto it = std::find_if(c.healed.begin(), c.healed.end(), [&](const auto& h) { return h.first == t.entity; });
            if (it == c.healed.end()) {
                amount *= first_heal_bonus;
                c.healed.emplace_back(t.entity, 0.0);
            } else {
                it->second = 0;
            }
        }
        heal(t, amount);
        if (c.stats.has(CompanionBehavior::rend)) {
            TimedEffect e;
            e.id = "companion:rend";
            e.name = "Mending";
            e.source = owner.entity;
            e.remaining = e.duration = rend_time;
            e.heal_per_second = amount * rend_share / rend_time;
            give_effect(t, std::move(e));
        }
        if (c.stats.has(CompanionBehavior::bloodlust) && share < 0.25 && t.health / max >= 0.25) c.bloodlust = bloodlust_time;
    }
}

void GameServer::companion_strike(ActiveCompanion& c, Client& owner, const Npc& npc, uint32_t victim, double amount,
                                  DamageType type, const NpcSpecial* special, int rank) {
    (void)rank;  // (its damage is in `amount`)
    Client* tc = find(victim);
    Npc* tn = tc == nullptr ? find_npc(victim) : nullptr;
    if ((tc == nullptr || tc->life != Life::alive) && (tn == nullptr || tn->life != Life::alive)) return;
    const MoveState& ts = tc != nullptr ? tc->state : tn->state;
    const double share = tc != nullptr ? tc->health / std::max(1.0, tc->stats.max_health)
                                       : tn->health / std::max(1.0, tn->max_health);
    const Vec3 me = npc.state.position;
    if (c.stats.has(CompanionBehavior::throat) && share < throat_below) amount *= throat_bonus;
    if (c.stats.has(CompanionBehavior::flank) && beside_or_behind(ts.position, ts.yaw, me)) amount *= flank_bonus;
    const bool opening = victim == c.pounced && (c.opening_stagger > 0 || c.opening_mult != 1);
    if (opening) amount *= c.opening_mult;
    companion_striking_ = true;
    if (tc != nullptr) {
        damage(*tc, amount, type, owner.entity);
    } else {
        damage_npc(*tn, amount, type, owner.entity);
    }
    companion_striking_ = false;
    // (Found again: a kill may have changed who's where.)
    tc = find(victim);
    tn = tc == nullptr ? find_npc(victim) : nullptr;
    const bool alive_now = (tc != nullptr && tc->life == Life::alive) || (tn != nullptr && tn->life == Life::alive);
    const double base = c.stats.damage;
    const auto states = [&](const NpcSpecial& s) {
        if (tc != nullptr) {
            special_states(*tc, s, base, owner.entity, me);
        } else if (tn != nullptr) {
            special_states(*tn, s, base, owner.entity, me);
        }
    };
    if (special != nullptr) states(*special);
    if (opening) {
        if (c.opening_stagger > 0 && alive_now) states(companion_blow("posturedownattack", "Off Balance", c.opening_stagger));
        c.opening_stagger = 0;
        c.opening_mult = 1;
    }
    if (alive_now && c.stats.has(CompanionBehavior::rend) && base > 0) {
        NpcSpecial bleed;
        bleed.id = "rend";
        bleed.name = "Rend";
        bleed.damage = 0;
        bleed.dot = "bleed";
        bleed.dot_time = rend_time;
        bleed.dot_damage = amount * rend_share / rend_time / base;  // (a share of `base` a second)
        bleed.dot_type = type;
        states(bleed);
    }
    if (alive_now && c.stats.has(CompanionBehavior::distract)) {
        const auto it = std::find_if(c.distracted.begin(), c.distracted.end(), [&](const auto& d) { return d.first == victim; });
        if (it == c.distracted.end()) {
            c.distracted.emplace_back(victim, distract_time);
        } else {
            it->second = distract_time;
        }
    }
    if (!alive_now && c.stats.has(CompanionBehavior::bloodlust)) c.bloodlust = bloodlust_time;
}

void GameServer::companion_behaviors(ActiveCompanion& c, Client& owner, Npc& npc, double dt) {
    for (double* t : {&c.signature_ready, &c.taunt_ready, &c.intercept_ready, &c.fetch_ready, &c.bloodlust,
                      &c.last_stand, &c.evade}) {
        *t = std::max(0.0, *t - dt);
    }
    for (double& r : c.special_ready) r = std::max(0.0, r - dt);
    const auto recent = uint32_t(3 * config_.tick_rate);
    std::erase_if(c.hitters, [&](const ActiveCompanion::Hitter& h) { return tick_ - h.tick > recent; });
    for (auto& d : c.distracted) d.second -= dt;
    std::erase_if(c.distracted, [](const auto& d) { return d.second <= 0; });
    for (auto& h : c.healed) h.second += dt;
    std::erase_if(c.healed, [](const auto& h) { return h.second > first_heal_gap; });
    if (c.stats.behaviors == 0) return;
    companion_hurt(npc);
    const Vec3 me = npc.state.position;
    const bool support = c.stats.role == CompanionRole::support;
    // Taunt: NPCs near it hitting its owner turn on it a while.
    if (c.stats.has(CompanionBehavior::taunt) && c.taunt_ready <= 0) {
        bool any = false;
        for (const ActiveCompanion::Hitter& h : c.hitters) {
            const Npc* n = find_npc(h.entity);
            if (n == nullptr || n->actor_kind < 2 || n->actor_kind == 4 || n->life != Life::alive || n->hidden) continue;
            if (flat_distance(n->state.position, me) > taunt_reach) continue;
            const auto it = std::find_if(taunts_.begin(), taunts_.end(), [&](const Taunt& t) { return t.npc == n->entity; });
            if (it == taunts_.end()) {
                taunts_.push_back({n->entity, c.entity, taunt_time});
            } else {
                *it = {n->entity, c.entity, taunt_time};
            }
            any = true;
        }
        if (any) c.taunt_ready = taunt_every;
    }
    // Intercept: it charges whoever just hit its owner, its first hit staggering.
    if (c.stats.has(CompanionBehavior::intercept) && !support && c.intercept_ready <= 0 &&
        c.mode != CompanionMode::attack && !c.hitters.empty()) {
        const ActiveCompanion::Hitter h = c.hitters.back();
        const MoveState* hs = state_of(h.entity);
        if (hs != nullptr && tick_ - h.tick <= uint32_t(config_.tick_rate) && alive(h.entity) &&
            is_enemy(owner, h.entity) && !hidden_from(owner.entity, h.entity) &&
            flat_distance(hs->position, owner.state.position) <= intercept_reach) {
            c.intercept_ready = intercept_every;
            if (c.target != h.entity) {
                c.target = h.entity;
                c.route.clear();
                c.route_age = 0;
                c.flank_time = 0;
            }
            c.pounced = h.entity;
            c.opening_stagger = intercept_stagger;
            c.opening_mult = 1;
            c.rethink = 1.0;  // (on it a moment before it looks around again)
            const Vec3 to{hs->position.x - me.x, 0, hs->position.z - me.z};
            const double apart = std::hypot(to.x, to.z);
            if (!c.template_id.starts_with("droid_") && npc.state.grounded && apart > c.stats.attack_range + 1.0 &&
                apart <= intercept_reach) {
                const double pace = std::min(apart / 0.55, 18.0);
                npc.state.velocity = Vec3{to.x / apart * pace, 4.5, to.z / apart * pace};
                npc.state.grounded = false;
            }
        }
    }
    // Fetch: out of a fight, its owner's own loot in (theirs alone; a
    // group's rolls never: they're the roll's).
    if (c.stats.has(CompanionBehavior::fetch) && c.fetch_ready <= 0 && !conquest_ && c.target == 0 && !in_combat(owner)) {
        c.fetch_ready = fetch_every;
        for (auto it = corpse_loots_.begin(); it != corpse_loots_.end(); ++it) {
            if (it->owner_entity != owner.entity || it->items.empty()) continue;
            if (flat_distance(it->position, owner.state.position) > fetch_reach) continue;
            const std::vector<net::LootItemEntry> taken = std::move(it->items);
            it->items.clear();
            for (const net::LootItemEntry& entry : taken) give_loot_item(owner, entry);
            const ItemDef* def = taken.size() == 1 && config_.catalog != nullptr ? config_.catalog->find(taken[0].def_id) : nullptr;
            notify(owner.entity, def != nullptr ? std::format("{} fetches {}", c.name, item_display_name(*def, taken[0].mark))
                                                : std::format("{} fetches {} items", c.name, taken.size()));
            quest_event(owner, "loot");
            if (it->harvested || config_.crafting == nullptr) corpse_loots_.erase(it);
            break;
        }
    }
}

void GameServer::companion_hurt(Npc& npc) {
    if (npc.actor_kind != 4 || npc.life != Life::alive || npc.health <= 0) return;
    for (ActiveCompanion& c : companions_) {
        if (c.entity != npc.entity) continue;
        if (c.stats.has(CompanionBehavior::last_stand) && !c.last_stand_used &&
            npc.health <= npc.max_health * last_stand_at) {
            c.last_stand_used = true;
            c.last_stand = last_stand_time;
            if (const Client* o = find(c.owner)) notify(o->entity, std::format("{} makes its last stand", c.name));
        }
        return;
    }
}

double GameServer::companion_guard_owner(Client& victim, double raw, DamageType type, uint32_t attacker) {
    if (attacker == 0 || attacker == victim.entity || raw <= 0 || companions_.empty()) return raw;
    for (size_t i = 0; i < companions_.size(); ++i) {
        ActiveCompanion& c = companions_[i];
        if (c.owner != victim.entity || c.stats.behaviors == 0 || c.entity == attacker) continue;
        Npc* npc = find_npc(c.entity);
        if (npc == nullptr || npc->life != Life::alive) continue;
        const double apart = flat_distance(npc->state.position, victim.state.position);
        if (c.stats.has(CompanionBehavior::rally) && apart <= rally_reach) raw *= rally_taken;
        if (c.stats.has(CompanionBehavior::distract) &&
            std::any_of(c.distracted.begin(), c.distracted.end(), [&](const auto& d) { return d.first == attacker; })) {
            raw *= distract_dealt;
        }
        if (c.stats.has(CompanionBehavior::bodyguard) && apart <= bodyguard_reach) {
            const double share = raw * bodyguard_share;
            raw -= share;
            damage_npc(*npc, share, type, attacker);  // (it may fall to it)
        }
    }
    return raw;
}

void GameServer::companion_owner_hurt(Client& victim) {
    if (victim.life != Life::alive || victim.health <= 0 || victim.health >= victim.stats.max_health * second_wind_at) return;
    for (ActiveCompanion& c : companions_) {
        if (c.owner != victim.entity || c.second_wind_used || !c.stats.has(CompanionBehavior::second_wind)) continue;
        const Npc* npc = find_npc(c.entity);
        if (npc == nullptr || npc->life != Life::alive) continue;
        c.second_wind_used = true;
        heal(victim, victim.stats.max_health * second_wind_heal);
        notify(victim.entity, std::format("{} gives you a second wind", c.name));
        return;
    }
}

double GameServer::hunters_mark_factor(uint32_t attacker, uint32_t victim) const {
    if (companion_striking_ || attacker == 0 || companions_.empty()) return 1;
    for (const ActiveCompanion& c : companions_) {
        if (c.owner == attacker && c.target == victim && c.stats.has(CompanionBehavior::hunters_mark)) return mark_bonus;
    }
    return 1;
}

double GameServer::companion_out_factor(uint32_t attacker) const {
    if (companion_striking_ || attacker == 0 || companions_.empty()) return 1;
    for (const ActiveCompanion& c : companions_) {
        if (c.owner == attacker) return companion_owner_damage;
    }
    return 1;
}

bool GameServer::sniffed(const Client& viewer, const Client& target) const {
    for (const ActiveCompanion& c : companions_) {
        if (!c.stats.has(CompanionBehavior::sniff)) continue;
        if (c.owner != viewer.entity) {
            const Client* owner = conquest_ ? find(c.owner) : nullptr;
            if (owner == nullptr || !allied(owner->team, viewer.team)) continue;
        }
        const Npc* npc = find_npc(c.entity);
        if (npc != nullptr && npc->life == Life::alive && flat_distance(npc->state.position, target.state.position) <= sniff_reach) {
            return true;
        }
    }
    return false;
}

bool GameServer::companion_evading(uint32_t entity) const {
    for (const ActiveCompanion& c : companions_) {
        if (c.entity == entity) return c.evade > 0;
    }
    return false;
}

uint32_t GameServer::taunted_by(uint32_t npc_entity) const {
    for (const Taunt& t : taunts_) {
        if (t.npc == npc_entity && t.remaining > 0) return t.companion;
    }
    return 0;
}

CompanionStats GameServer::fielded_companion_stats(const Client& client, const CompanionTemplate& tpl,
                                                   const CompanionRecord& record) const {
    CompanionStats stats = companion_stats(*config_.specialists, tpl, record);
    const bool droid = tpl.kind == CompanionKind::droid;
    // A Creature Handler's Pack Leader and Fierce Bond: their creatures tougher, fiercer.
    if (!droid && granted(client, "creature_handler", "pack_leader")) stats.max_health *= 1.15;
    if (!droid && granted(client, "creature_handler", "fierce_bond")) stats.damage *= 1.15;
    // A Droid Operator's Reinforced Frame, Targeting Uplink and Combat Programming.
    if (droid && granted(client, "droid_operations", "reinforced_frame")) stats.max_health *= 1.15;
    if (droid && granted(client, "droid_operations", "targeting_uplink")) stats.damage *= 1.15;
    if (droid && granted(client, "droid_operations", "combat_programming")) stats.attack_cooldown /= 1.25;
    return stats;
}

void GameServer::summon_companion(Client& client, uint64_t record_id) {
    const SpecialistBook* book = config_.specialists;
    if (book == nullptr || client.life != Life::alive) return;
    if (client.spec.companion_cooldown > 0) {
        notify(client.entity, std::format("Your companion is recovering ({}s)", int(std::ceil(client.spec.companion_cooldown))));
        return;
    }
    // Which: the one asked for (outside a match), else the Companion Slot's.
    std::optional<CompanionRecord> record;
    if (record_id != 0 && !conquest_) {
        for (const CompanionRecord& r : client.spec.companions) {
            if (r.id == record_id) record = r;
        }
    }
    if (!record && !loadout_of(client).companion.empty()) record = parse_companion(loadout_of(client).companion);
    if (!record) {
        notify(client.entity, conquest_ ? "No companion in this loadout's Companion Slot" : "No such companion");
        return;
    }
    const CompanionTemplate* tpl = book->companion(record->template_id);
    if (tpl == nullptr) return;
    const bool droid = tpl->kind == CompanionKind::droid;
    const int level = specialist_level(client, droid ? "droid_operations" : "creature_handler");
    if (level < tpl->level) {
        notify(client.entity, std::format("Fielding a {} needs {} {}", tpl->name, droid ? "Droid Operations" : "Creature Handler",
                                          tpl->level));
        return;
    }
    // docs/COMPANIONS.md, 1: a Mk N companion needs level 10 N, as gear does.
    if (level < companion_mark_level(record->mark)) {
        notify(client.entity, std::format("{} is {}: fielding it needs {} {}", record->name, mark_name(record->mark),
                                          droid ? "Droid Operations" : "Creature Handler", companion_mark_level(record->mark)));
        return;
    }
    // (Bred small by a Bio-Engineer's Tactical Strain: tactical-sized, anywhere.)
    const bool strain = record->tactical && !tpl->tactical();
    if (conquest_ && !tpl->tactical() && !strain) {
        notify(client.entity, std::format("A {} is too big for a battle", tpl->name));
        return;
    }
    const double shrink = strain ? std::min({1.0, 2.0 / std::max(0.1, tpl->height), 0.9 / std::max(0.1, tpl->radius)}) : 1.0;
    // One out at a time; a Creature Handler's The Pack fields two in the open world
    // (a third sends the longest out back to the datapad).
    if (record->id == client.spec.active_companion || record->id == client.spec.second_companion) {
        notify(client.entity, std::format("{} is already at your side", record->name));
        return;
    }
    // Beside the newer one out: The Pack's two creatures, a Droid Commander's
    // two droids, and one of each with either (none in a battle).
    const bool pack = !conquest_ && granted(client, "creature_handler", "two_companions");
    const bool commander = !conquest_ && granted(client, "droid_operations", "two_droids");
    const uint64_t keep = client.spec.second_companion != 0 ? client.spec.second_companion : client.spec.active_companion;
    bool pair = false;
    for (const ActiveCompanion& c : companions_) {
        if (keep == 0 || c.owner != client.entity || c.record != keep) continue;
        const bool kept_droid = c.template_id.starts_with("droid_");
        pair = kept_droid == droid ? (droid ? commander : pack) : (pack || commander);
    }
    if (!pair) {
        if (client.spec.active_companion != 0 || client.spec.second_companion != 0) dismiss_companion(client, false);
    } else if (client.spec.active_companion != 0 && client.spec.second_companion != 0) {
        dismiss_one(client, client.spec.active_companion);
    }
    uint16_t look = 0;
    if (const auto it = std::find(looks_.begin(), looks_.end(), tpl->look); it != looks_.end()) {
        look = uint16_t(it - looks_.begin() + 1);
    }
    const CompanionStats stats = fielded_companion_stats(client, *tpl, *record);
    NpcCombatSpec spec;
    spec.actor_kind = 4;
    spec.max_health = stats.max_health;
    spec.hit_radius = tpl->radius * shrink;
    spec.hit_height = tpl->height * shrink;
    // (A flier's body hovers over its feet: admin report 293.)
    spec.hit_lift = creature_hover_lift(creature_hover(tpl->look), tpl->height) * shrink;
    spec.mitigation = stats.mitigation;
    spec.walk_speed = stats.speed * 0.5;
    spec.run_speed = stats.speed;
    // Beside its owner, clear of them: a bantha's flank is 1.7 m from its middle.
    const double yaw = client.state.yaw;
    // (A second on the other side.)
    const double side = (1.2 + tpl->radius * shrink) * (client.spec.active_companion != 0 ? -1.0 : 1.0);
    const Vec3 beside = client.state.position + Vec3{std::cos(yaw) * side, 0, -std::sin(yaw) * side};
    const uint32_t entity = add_combat_npc(record->name, beside, yaw, look, spec, record->colors);
    if (Npc* n = strain ? find_npc(entity) : nullptr) n->scale = uint8_t(std::clamp<long>(std::lround(shrink * 100), 10, 100));
    if (Npc* n = find_npc(entity)) n->sprint_drain = stats.sprint_drain;  // (Fleet)
    ActiveCompanion active;
    active.entity = entity;
    active.owner = client.entity;
    active.record = record->id;
    active.template_id = tpl->id;
    active.name = record->name;
    active.stats = stats;
    active.hardened = record->hardened;
    if (!record->modules.empty()) active.primary = record->modules.front();
    companions_.push_back(active);
    if (client.spec.active_companion == 0) {
        client.spec.active_companion = record->id;
        client.spec.companion_entity = entity;
    } else {
        client.spec.second_companion = record->id;
        client.spec.second_entity = entity;
    }
    ++client.spec.revision;
    client.spec.sync_tick = 0;
    notify(client.entity, std::format("{} is at your side", record->name));
}

void GameServer::dismiss_companion(Client& client, bool destroyed) {
    bool droid = false;
    for (const ActiveCompanion& c : companions_) {
        if (c.owner != client.entity) continue;
        remove_npc(c.entity);
        droid = droid || c.template_id.starts_with("droid_");
    }
    std::erase_if(companions_, [&](const ActiveCompanion& c) { return c.owner == client.entity; });
    client.spec.active_companion = 0;
    client.spec.companion_entity = 0;
    client.spec.second_companion = 0;
    client.spec.second_entity = 0;
    if (destroyed) {
        client.spec.companion_cooldown = companion_death_wait(client, droid);
    }
    ++client.spec.revision;
    client.spec.sync_tick = 0;
}

void GameServer::dismiss_one(Client& client, uint64_t record) {
    for (const ActiveCompanion& c : companions_) {
        if (c.owner == client.entity && c.record == record) remove_npc(c.entity);
    }
    std::erase_if(companions_, [&](const ActiveCompanion& c) { return c.owner == client.entity && c.record == record; });
    SpecialistState& spec = client.spec;
    if (spec.active_companion == record) {
        // The second moves up.
        spec.active_companion = spec.second_companion;
        spec.companion_entity = spec.second_entity;
        spec.second_companion = 0;
        spec.second_entity = 0;
    } else if (spec.second_companion == record) {
        spec.second_companion = 0;
        spec.second_entity = 0;
    }
    ++spec.revision;
    spec.sync_tick = 0;
}

double GameServer::companion_death_wait(const Client& client, bool droid) const {
    const double wait = conquest_ ? companion_match_death_cooldown : companion_death_cooldown;
    const bool quick = droid ? granted(client, "droid_operations", "quick_reboot")
                             : granted(client, "creature_handler", "quick_recovery");
    return quick ? wait * 0.5 : wait;
}

void GameServer::companion_died(uint32_t npc_entity) {
    for (const ActiveCompanion& c : companions_) {
        if (c.entity != npc_entity) continue;
        if (Client* owner = find(c.owner)) {
            notify(owner->entity, std::format("{} has fallen", c.name));
            // Taken out of the world once its fall has shown (next tick).
            owner->spec.companion_cooldown = companion_death_wait(*owner, c.template_id.starts_with("droid_"));
        }
        return;
    }
}

double GameServer::companion_hit(uint32_t npc_entity, uint32_t attacker, double raw, DamageType type) const {
    for (const ActiveCompanion& c : companions_) {
        if (c.entity != npc_entity) continue;
        if (attacker == c.owner) return 0;
        if (const Client* owner = find(c.owner); owner && attacker != 0) {
            if (const Client* shooter = find(attacker)) {
                if (!is_enemy(*shooter, c.owner)) return 0;
            } else if (!conquest_ && !config_.pvp_enabled && find_npc(attacker) == nullptr &&
                       !pvp_allowed(attacker, c.owner)) {
                // Outside a match, neither a player here nor an NPC: a
                // capital ship's guns (at the other sides' only), or a player
                // gone, whose auto-turret or mine was left behind (no one's).
                return 0;
            }
        }
        const CompanionTemplate* tpl = config_.specialists ? config_.specialists->companion(c.template_id) : nullptr;
        // Droids take bonus electro (ion) damage (docs/PROFESSIONS.md); a
        // Droid Engineer's Hardened Circuits halve the extra.
        // (Ion Baffles: less of the extra, docs/COMPANIONS.md, 4.)
        // Last Stand (docs/COMPANIONS.md, 3): half, while it lasts.
        const double stand = c.last_stand > 0 ? 0.5 : 1.0;
        if (tpl && tpl->kind == CompanionKind::droid && type == DamageType::electro) {
            return raw * (1 + (c.hardened ? 0.25 : 0.5) * c.stats.ion_taken) * stand;
        }
        // A Creature Handler's Hardy Stock (admin request 241, pending the
        // owner's OK): their creatures take 10% less.
        const Client* keeper = find(c.owner);
        if (keeper != nullptr && tpl && tpl->kind == CompanionKind::creature &&
            granted(*keeper, "creature_handler", "hardy_stock")) {
            return raw * stand * hardy_stock_taken;
        }
        return raw * stand;
    }
    return raw;
}

double GameServer::npc_damage_taken(uint32_t npc_entity) const {
    double taken = 1;
    for (const NpcEffect& e : npc_effects_) {
        if (e.entity == npc_entity) taken = std::max(taken, e.taken);
    }
    return taken;
}

const NavGrid* GameServer::companion_navigation() {
    if (companion_nav_ != nullptr) return companion_nav_;
    // A match's: worked out over its battlefield where companions go (tiles
    // as they're needed), anew when something is destroyed or stands again.
    if (!conquest_ || !config_.battlefield) return nullptr;
    if (!match_nav_) match_nav_ = std::make_shared<NavGrid>(world_, *config_.battlefield);
    uint64_t standing = 1469598103934665603ull;
    for (size_t d = 0; d < config_.battlefield->destructibles.size(); ++d) {
        standing = (standing ^ (world_.destroyed(d) ? d + 1 : 0)) * 1099511628211ull;
    }
    if (standing != match_nav_destroyed_) {
        // (All of it: what a destruction moves, a gate, a bridge, may be far from it.)
        match_nav_destroyed_ = standing;
        match_nav_->forget(-1e9, 1e9, -1e9, 1e9);
        for (ActiveCompanion& c : companions_) c.route.clear();
    }
    return match_nav_.get();
}

void GameServer::update_companions(double dt) {
    // Taunts run out (docs/COMPANIONS.md, 3), or go with their companion.
    for (Taunt& t : taunts_) t.remaining -= dt;
    std::erase_if(taunts_, [&](const Taunt& t) {
        const Npc* n = find_npc(t.companion);
        return t.remaining <= 0 || n == nullptr || n->life != Life::alive;
    });
    int searches = companion_routes_per_tick;
    const NavGrid* nav = companions_.empty() ? nullptr : companion_navigation();
    const auto grudge = uint32_t(companion_grudge_seconds * config_.tick_rate);
    for (size_t i = 0; i < companions_.size();) {
        ActiveCompanion& c = companions_[i];
        Client* owner = find(c.owner);
        Npc* npc = find_npc(c.entity);
        if (owner == nullptr || npc == nullptr || npc->life != Life::alive ||
            (owner->life == Life::waiting && conquest_)) {
            const bool destroyed = npc != nullptr && npc->life != Life::alive;
            if (npc != nullptr) remove_npc(c.entity);
            if (owner != nullptr) {
                // (Its slot: the second moves up if it was the first.)
                SpecialistState& os = owner->spec;
                if (os.active_companion == c.record) {
                    os.active_companion = os.second_companion;
                    os.companion_entity = os.second_entity;
                    os.second_companion = 0;
                    os.second_entity = 0;
                } else if (os.second_companion == c.record) {
                    os.second_companion = 0;
                    os.second_entity = 0;
                }
                if (destroyed) {
                    os.companion_cooldown =
                        std::max(os.companion_cooldown, companion_death_wait(*owner, c.template_id.starts_with("droid_")));
                }
                ++owner->spec.revision;
                owner->spec.sync_tick = 0;
            }
            companions_.erase(companions_.begin() + std::ptrdiff_t(i));
            continue;
        }
        ++i;
        c.next_attack = std::max(0.0, c.next_attack - dt);
        c.overcharge = std::max(0.0, c.overcharge - dt);
        c.recall_cooldown = std::max(0.0, c.recall_cooldown - dt);
        c.pulse -= dt;
        companion_behaviors(c, *owner, *npc, dt);  // (docs/COMPANIONS.md, 3)
        // A Droid Operator's Self-Repair Routines, and a Regenerative Gland
        // (docs/COMPANIONS.md, 4): 2% a second, 5 s clear of a fight.
        const double mend = std::max(c.stats.mend, c.template_id.starts_with("droid_") &&
                                                           granted(*owner, "droid_operations", "self_repair")
                                                       ? 0.02
                                                       : 0.0);
        if (mend > 0 && c.target == 0 && npc->health < npc->max_health &&
            tick_ - npc->last_damaged_tick > uint32_t(5 * config_.tick_rate)) {
            npc->health = std::min(npc->max_health, npc->health + npc->max_health * mend * dt);
        }
        const Vec3 me = npc->state.position;
        const Vec3 home = owner->state.position;
        // How big it is: it keeps its flank, not its middle, near its owner.
        const CompanionTemplate* tpl = config_.specialists ? config_.specialists->companion(c.template_id) : nullptr;
        const double size = tpl ? tpl->radius : 0.5;
        // Brought back to its owner's side: too far from them, or stuck
        // where it was going.
        const auto bring_back = [&] {
            MoveState s = npc->state;
            s.position = world_.clamp(home + Vec3{0.9 + size * 0.71, 0, 0.9 + size * 0.71});
            s.position.y = world_.ground_at(s.position.x, s.position.z, home.y + 1, 0.5).height;
            if (s.position.y < -1e8) s.position.y = home.y;
            s.velocity = {};
            npc->state = s;
            npc->input = MoveInput{.yaw = npc->state.yaw};
            c.recall_cooldown = 2;
            if (c.mode == CompanionMode::attack) c.mode = CompanionMode::follow;
            c.target = 0;
            c.route.clear();
            c.stuck = 0;
            c.progress_at = s.position;
        };
        if (flat_distance(me, home) > companion_leash && c.recall_cooldown <= 0) {
            bring_back();
            continue;
        }
        // Crowd control (bug report 260: before, a companion read none of
        // it): blinded (a flashbang's, an NPC's Blind) it can't see to
        // strike or heal and reels where it stands; staggered (stunned,
        // knocked down) it can't strike. Its target is kept for after.
        if (const Impairment held = impairment(c.entity); held.blind > 0 || held.stunned > 0) {
            MoveInput reel;
            reel.yaw = npc->state.yaw;
            if (held.blind > 0) {
                reel.yaw = float(npc->state.yaw + 1.5 * dt * std::sin(now_ * 2.5 + double(c.entity)));
                reel.forward = 40;
            }
            npc->input = reel;
            npc->pose = 0;
            continue;
        }
        c.route_age += dt;
        // Its target: the one it was told to attack; else (following or
        // guarding) whom its owner is fighting, whoever is hurting its owner
        // or it, the one it's after already, or the nearest enemy: where
        // players fight (a match, a PvP flag, a bounty) a player or their
        // companion in its sight or its owner's, or a creature its owner fights.
        const auto target_alive = [&](uint32_t e) {
            if (e == 0) return false;
            if (const Client* t = find(e)) return t->life == Life::alive && is_enemy(*owner, e) && !hidden_from(owner->entity, e);
            if (const Npc* t = find_npc(e)) return t->life == Life::alive && !t->hidden && is_enemy(*owner, e);
            return false;
        };
        const auto state_of = [&](uint32_t e) -> const MoveState* {
            if (const Client* t = find(e)) return &t->state;
            if (const Npc* t = find_npc(e)) return &t->state;
            return nullptr;
        };
        if (!target_alive(c.target)) {
            c.target = 0;
            if (c.mode == CompanionMode::attack) c.mode = CompanionMode::follow;
        }
        const Vec3 anchor = c.mode == CompanionMode::guard ? c.guard_at : home;
        c.rethink -= dt;
        if (c.mode != CompanionMode::attack && c.stats.role != CompanionRole::support && c.rethink <= 0) {
            c.rethink = 0.25;
            // (Not after one off over the horizon, or up in the air.)
            const auto within = [&](uint32_t e, double reach) {
                const MoveState* s = state_of(e);
                return s != nullptr && flat_distance(s->position, anchor) <= reach &&
                       std::abs(s->position.y - me.y) < 8.0;
            };
            const auto fresh = [&](uint32_t e, uint32_t at) {
                return e != 0 && tick_ - at < grudge && target_alive(e) && within(e, companion_chase_reach);
            };
            uint32_t pick = 0;
            if (fresh(c.focus, c.focus_tick)) {
                pick = c.focus;
            } else if (fresh(c.threat, c.threat_tick)) {
                pick = c.threat;
            } else if (c.target != 0 && within(c.target, companion_chase_reach)) {
                pick = c.target;
            } else {
                const Vec3 eye = me + Vec3{0, 1.0, 0};
                // (Its owner's eyes, and a player's middle, their own bodies':
                // body.h.)
                const Vec3 owner_eye = home + Vec3{0, owner->body.eye, 0};
                const auto seen = [&](Vec3 at, double middle = 1.0) {
                    const Vec3 aim = at + Vec3{0, middle, 0};
                    return !shot_hit(eye, aim) || !shot_hit(owner_eye, aim);
                };
                double best = 1e30;
                // (Keen Senses: further.)
                const double pvp_reach = companion_pvp_reach + c.stats.notice;
                for (const Client& t : clients_) {
                    if (t.life != Life::alive || t.entity == owner->entity) continue;
                    const double d = flat_distance(t.state.position, anchor);
                    if (d < pvp_reach && d < best && within(t.entity, pvp_reach) &&
                        is_enemy(*owner, t.entity) && !hidden_from(owner->entity, t.entity) &&
                        seen(t.state.position, t.body.at(1.0))) {
                        best = d;
                        pick = t.entity;
                    }
                }
                for (const Npc& n : npcs_) {
                    if (n.actor_kind < 2 || n.hidden || n.life != Life::alive || n.entity == c.entity) continue;
                    const double d = flat_distance(n.state.position, anchor);
                    if (n.actor_kind == 4) {
                        // An enemy's companion: weighed a little further off (its owner first).
                        if (d < pvp_reach && d + 8 < best && within(n.entity, pvp_reach) &&
                            is_enemy(*owner, n.entity) && seen(n.state.position)) {
                            best = d + 8;
                            pick = n.entity;
                        }
                    } else if (n.last_attacker == owner->entity && tick_ - n.last_damaged_tick < grudge &&
                               d < companion_npc_reach + c.stats.notice && d < best) {
                        best = d;
                        pick = n.entity;
                    }
                }
            }
            if (pick != c.target) {
                c.target = pick;
                c.route.clear();
                c.route_age = 0;
                c.flank_time = 0;
            }
        }
        // Support: heal its owner and their side nearby. Recon: spot enemies.
        if (c.pulse <= 0) {
            // (Bloodlust, a support's: 20% more often a while.)
            c.pulse = c.stats.role == CompanionRole::support
                          ? 3.0 / (c.bloodlust > 0 && c.stats.has(CompanionBehavior::bloodlust) ? 1.2 : 1.0)
                          : 2.0;
            // (A Droid Operator's Sensor Link: further.)
            const bool linked = c.template_id.starts_with("droid_") && granted(*owner, "droid_operations", "sensor_link");
            if (c.stats.role == CompanionRole::support) companion_support_pulse(c, *owner, *npc);
            // A recon one's, or a Scanner / Jammer's (docs/COMPANIONS.md, 4);
            // Keen Senses and Fleet III reach further.
            if (c.stats.spot > 0) {
                const int team = field_team(*owner);
                for (const Client& t : clients_) {
                    if (t.life == Life::alive &&
                        flat_distance(t.state.position, me) <= c.stats.spot * (linked ? 1.6 : 1.0) + c.stats.reach &&
                        is_enemy(*owner, t.entity) &&
                        !hidden_from(owner->entity, t.entity)) {
                        mark_entity(t.entity, team, owner->entity, 3, net::FieldMark::marked);
                    }
                }
            }
        }
        // Its Signature (docs/COMPANIONS.md, 3): winding one up, it stands
        // facing its target.
        if (c.stats.has(CompanionBehavior::signature) && companion_signature(c, *owner, *npc, dt)) {
            MoveInput still;
            still.yaw = npc->state.yaw;
            if (const MoveState* ts = state_of(c.target)) {
                still.yaw = float(std::atan2(-(ts->position.x - me.x), -(ts->position.z - me.z)));
            }
            npc->input = still;
            continue;
        }
        // Pounce: a new target, an opening (a leap from up to 12 m for a
        // creature, staggering on its first hit; a droid's opening shot x1.5).
        const bool droid_kind = tpl != nullptr && tpl->kind == CompanionKind::droid;
        if (c.target != 0 && c.target != c.pounced && c.stats.has(CompanionBehavior::pounce) &&
            c.stats.role != CompanionRole::support) {
            c.pounced = c.target;
            c.opening_stagger = droid_kind ? 0.0 : 0.5;
            c.opening_mult = droid_kind ? 1.5 : 1.0;
            if (const MoveState* ts = state_of(c.target); ts != nullptr && !droid_kind && npc->state.grounded) {
                const Vec3 to{ts->position.x - me.x, 0, ts->position.z - me.z};
                const double apart = std::hypot(to.x, to.z);
                if (apart > c.stats.attack_range + 1.0 && apart <= 12.0) {
                    const double pace = std::min(apart / 0.55, 18.0);
                    npc->state.velocity = Vec3{to.x / apart * pace, 4.5, to.z / apart * pace};
                    npc->state.grounded = false;
                }
            }
        }
        // Steering: toward the target, the guard point, or its owner's side,
        // by its route over the ground where there's a grid to find one on.
        MoveInput input;
        input.yaw = npc->state.yaw;
        Vec3 goal = anchor;
        double stop = c.mode == CompanionMode::guard ? 1.0 : 2.5 + size;
        Vec3 target_at = me;
        const bool melee = c.stats.attack_range < 4;
        bool in_reach = false;  // its hit can land: near enough, a clear line for a shot
        if (c.target != 0) {
            if (const MoveState* ts = state_of(c.target)) {
                target_at = ts->position;
                const double apart = flat_distance(target_at, me);
                goal = target_at;
                // A biter runs at where its quarry is going, not where it was.
                if (melee && apart > c.stats.attack_range) {
                    const double lead = std::min(0.6, apart / std::max(1.0, c.stats.speed));
                    goal = target_at + Vec3{ts->velocity.x * lead, 0, ts->velocity.z * lead};
                }
                if (apart <= c.stats.attack_range + 0.5) {
                    in_reach = melee || !shot_hit(me + Vec3{0, 1.0, 0}, target_at + Vec3{0, height_on(c.target, 1.0), 0});
                }
                // Flank (docs/COMPANIONS.md, 3): a biter in front of its
                // target circles to its side or back first (2 s at most a target).
                if (melee && c.stats.has(CompanionBehavior::flank) && c.flank_time < 2.0 && apart < 6.0) {
                    const Vec3 facing{-std::sin(double(ts->yaw)), 0, -std::cos(double(ts->yaw))};
                    const Vec3 from_it{me.x - target_at.x, 0, me.z - target_at.z};
                    const double l = std::hypot(from_it.x, from_it.z);
                    if (l > 1e-3 && (facing.x * from_it.x + facing.z * from_it.z) / l > 0.5) {
                        c.flank_time += dt;
                        // Round the nearer side, to beside and behind it.
                        const double side = facing.x * from_it.z - facing.z * from_it.x >= 0 ? 1.0 : -1.0;
                        const double turn = side * 2.1;  // (about 120 degrees off its facing)
                        const double cs = std::cos(turn), sn = std::sin(turn);
                        const Vec3 spot{facing.x * cs - facing.z * sn, 0, facing.x * sn + facing.z * cs};
                        goal = target_at + spot * std::max(1.0, c.stats.attack_range * 0.8);
                        in_reach = false;
                    }
                }
                // It stands to hit once it can; till then it closes in.
                stop = in_reach ? c.stats.attack_range * (melee ? 0.6 : 0.8) : 0.5;
            }
        }
        const double dist = flat_distance(goal, me);
        if (dist > stop) {
            const Vec3 step = nav != nullptr ? route_step(c, *nav, me, goal, searches) : goal;
            const Vec3 d{step.x - me.x, 0, step.z - me.z};
            if (std::hypot(d.x, d.z) > 0.05) input.yaw = float(std::atan2(-d.x, -d.z));
            input.forward = 127;
            // At a run after a target (a sprint while its legs last), or to
            // keep up with its owner; a walk only the last few meters to
            // their side or its post.
            const double owner_pace = std::hypot(owner->state.velocity.x, owner->state.velocity.z);
            if (c.target != 0 || dist > stop + 3 || (c.mode != CompanionMode::guard && owner_pace > 3.5)) {
                input.buttons = MoveInput::sprint;
            }
        }
        // Getting nowhere: a new route (route_step), a hop over a lip if it's
        // small enough, and at last back to its owner's side.
        if (input.forward == 0 || flat_distance(me, c.progress_at) > 1.0) {
            c.progress_at = me;
            c.stuck = 0;
        } else {
            c.stuck += dt;
            if (c.stuck > 0.75 && c.stuck < 1.0 && size < 1.0) input.buttons |= MoveInput::jump;
            if (c.stuck > companion_stuck_giveup) {
                c.stuck = 0;
                c.route.clear();
                if (flat_distance(me, home) > 6 + size && c.recall_cooldown <= 0) {
                    bring_back();
                    continue;
                }
                if (c.mode != CompanionMode::attack) {
                    c.target = 0;
                    c.rethink = 2;
                }
            }
        }
        npc->input = input;
        npc->pose = 0;
        // Attacking: within reach, its hit lands (a droid's needs a clear line).
        if (c.target != 0 && c.next_attack <= 0 && c.stats.damage > 0 && in_reach) {
            const Vec3 aim = target_at + Vec3{0, height_on(c.target, 1.0), 0};
            // (Bloodlust: 20% more often a while after a kill.)
            c.next_attack = c.stats.attack_cooldown / (c.bloodlust > 0 && c.stats.has(CompanionBehavior::bloodlust) ? 1.2 : 1.0);
            const double amount = c.stats.damage * (c.overcharge > 0 ? c.overcharge_factor : 1);
            // Its owner gets the credit (and the creature's attention).
            companion_strike(c, *owner, *npc, c.target, amount, c.stats.damage_type);
            if (!melee) {
                impacts_.push_back({c.entity, 0, aim, {0, 1, 0}, true});
            }
            npc->pose = 2;
            npc->input.yaw = float(std::atan2(-(target_at.x - me.x), -(target_at.z - me.z)));
            // (Its hits pay nothing since 2026-12-22: its kills' share does,
            // companion_share_xp; docs/XP_BALANCE.md, Creature Handler.)
        }
    }
}

// ---------------------------------------------------------------------------
// Kills: bounties, pilots, companions

void GameServer::specialist_kill(uint32_t victim, uint32_t killer, bool npc) {
    const XpSource xp_from(*this, "kill");
    if (npc) companion_died(victim);
    Client* hunter = find(killer);
    if (hunter == nullptr) return;
    // A Bio-Engineer's Field Harvester: half the creatures they kill give a sample.
    if (npc && !conquest_ && config_.specialists != nullptr && granted(*hunter, "bio_engineer", "field_harvester")) {
        const Npc* n = find_npc(victim);
        const CompanionTemplate* tpl = n != nullptr && n->actor_kind == 2 && n->look >= 1 && size_t(n->look) <= looks_.size()
                                           ? config_.specialists->companion_for_look(looks_[size_t(n->look) - 1])
                                           : nullptr;
        if (tpl != nullptr && tpl->kind == CompanionKind::creature && hunter->spec.samples.size() < max_samples &&
            !hunter->spec.has_sampled(n->entity, n->spawn_count) && random_unit() < 0.5) {
            hunter->spec.mark_sampled(n->entity, n->spawn_count);
            const DnaSample s{hunter->spec.next_sample_id++, tpl->id, sample_quality(*hunter, true)};
            hunter->spec.samples.push_back(s);
            hunter->spec.dirty = true;
            ++hunter->spec.revision;
            hunter->spec.sync_tick = 0;
            notify(hunter->entity, std::format("DNA sample: {} (quality {})", tpl->name, int(std::round(s.quality * 100))));
            pay_sample(*hunter, *n, *tpl);
        }
    }
    // A Forager's Field Dresser: a creature they kill harvested where it falls.
    if (npc && !conquest_ && config_.professions != nullptr && licensed(*config_.professions, hunter->professions, "foraging") &&
        granted(*hunter, "foraging", "field_dresser")) {
        if (const Npc* n = find_npc(victim); n != nullptr && remains_of(victim) == net::Remains::organic) {
            const std::string name = n->name;
            harvest_remains(*hunter, victim, name, false);
            bool corpse = false;
            for (CorpseLoot& c : corpse_loots_) {
                if (c.npc_entity == victim) c.harvested = corpse = true;
            }
            if (!corpse) {
                dressed_corpses_.push_back(victim);  // (its body's loot comes after)
                if (dressed_corpses_.size() > 256) dressed_corpses_.erase(dressed_corpses_.begin());
            }
        }
    }
    // A Salvager's Battlefield Scavenger: a droid they kill salvaged where it falls (no channel).
    if (npc && !conquest_ && config_.professions != nullptr && licensed(*config_.professions, hunter->professions, "salvaging") &&
        granted(*hunter, "salvaging", "battlefield_scavenger")) {
        if (const Npc* n = find_npc(victim); n != nullptr && remains_of(victim) == net::Remains::salvage) {
            const std::string name = n->name;
            harvest_remains(*hunter, victim, name, true);
            bool corpse = false;
            for (CorpseLoot& c : corpse_loots_) {
                if (c.npc_entity == victim) c.harvested = corpse = true;
            }
            if (!corpse) {
                dressed_corpses_.push_back(victim);
                if (dressed_corpses_.size() > 256) dressed_corpses_.erase(dressed_corpses_.begin());
            }
        }
    }
    // Clean Getaway (a Bounty Hunter's 85): away fast after a kill, the shield already coming back.
    if (hunter->life == Life::alive && granted(*hunter, "bounty_hunter", "clean_getaway")) {
        give_effect(*hunter, {"bh_clean_getaway", "Clean Getaway", hunter->entity, 4, 4, {{Stat::run_speed, 0, 1.2}}});
        hunter->shield_recharge_timer = 0;
    }
    // A kill from a vehicle is Pilot's (credit_profession: 3 u in a battle, as
    // anyone's; until 2026-12-22 a player's paid Pilot 1,000 more here), and a
    // Pilot's Ace patches the hull.
    if (hunter->state.vehicle >= 0) {
        if (granted(*hunter, "pilot", "ace")) {
            const auto classes = vehicle_classes();
            if (Vehicle* v = vehicle_of(hunter->entity); v != nullptr && size_t(v->cls) < classes.size()) {
                const double top = classes[size_t(v->cls)].max_health;
                v->health = std::min(top, v->health + top * 0.1);
            }
        }
    }
    // A kill on a marked enemy: a quarter of its experience to whoever marked
    // it (docs/XP_BALANCE.md 4.5, Squad Leader's spotter marks), once each: an
    // NPC's kill experience, a player's a battle's 3 u at their level.
    std::vector<uint32_t> spotters;
    for (const Mark& m : marks_) {
        if (m.entity != victim || m.owner == killer || m.kind != net::FieldMark::marked) continue;
        if (std::ranges::find(spotters, m.owner) != spotters.end()) continue;
        spotters.push_back(m.owner);
        if (Client* marker = find(m.owner)) {
            const char* profession = specialist_level(*marker, "squad_leader") > 0 ? "squad_leader" : "bounty_hunter";
            const int level = std::max(1, fight_level(victim));
            const int64_t kill = npc ? (npc_kill_xp ? npc_kill_xp(victim) : level_unit_xp(level)) : 3 * level_unit_xp(level);
            earn_specialist_xp(*marker, profession, std::max<int64_t>(1, kill / 4), level);
        }
    }
    // A mark or a hunt's quarry: the job done, paid.
    for (Job& j : hunter->jobs) {
        if ((j.kind == JobKind::npc_mark || j.kind == JobKind::pvp_mark || j.kind == JobKind::track) &&
            j.target_entity == victim) {
            const uint64_t id = j.id;
            pay_job(*hunter, j);
            end_job(*hunter, id);
            break;
        }
    }
}

// ---------------------------------------------------------------------------
// The tick

// A character's timed effects: damage over time, then time running out. A
// dead character's are gone.
void GameServer::update_effects(Client& client, double dt) {
    update_perks(client);   // (triggered perks' held conditions)
    update_charge(client);  // (a perk's shoulder charge)
    ride_xp(client, dt);    // (time riding: Pilot experience)
    SpecialistState& spec = client.spec;
    // Inspiration counts down while its character plays; a death in the open
    // world ends it, one in a match doesn't (docs/PROFESSIONS.md).
    // Survivalist (a Ranger's 85): out of a fight, 3% of their health back a second.
    if (client.life == Life::alive && client.health < client.stats.max_health && !in_combat(client) &&
        granted(client, "ranger", "survivalist")) {
        heal(client, client.stats.max_health * 0.03 * dt);
    }
    if (client.life != Life::alive) {
        spec.second_wind_used = false;  // (each life its own)
        spec.lucky_used = false;
        // A contraband run's package is lost with its runner.
        std::vector<uint64_t> lost;
        for (const Job& j : client.jobs) {
            if (j.kind == JobKind::contraband) lost.push_back(j.id);
        }
        for (const uint64_t id : lost) fail_job(client, id, "the package was lost when you fell");
    }
    if (!spec.inspiration.id.empty()) {
        spec.inspiration.remaining -= dt;
        if (spec.inspiration.remaining <= 0 || (!conquest_ && client.life == Life::dead)) spec.inspiration = {};
    }
    sync_inspiration(client);
    if (client.life != Life::alive) {
        if (!spec.effects.empty()) {
            const bool had_stats = effects_gear(spec.effects).has_value();
            spec.effects.clear();
            if (had_stats) refresh_effect_gear(client);
            ++spec.revision;
            spec.sync_tick = 0;
        }
        return;
    }
    for (const TimedEffect& e : spec.effects) {
        if (e.damage_per_second > 0) {
            const CreditScope credit(
                credit_, {e.source, e.credit_archetype, !e.credit_archetype.empty(), e.credit_profession});
            damage(client, e.damage_per_second * dt, e.damage_type, e.source);
        }
        // A heal over time (a medpack's; a vehicle guard's heal_per_second is its share of damage).
        // (A shown_only effect's is given elsewhere: a camp's, by the camp.)
        if (e.heal_per_second > 0 && (e.flags & (effect_flag::vehicle_guard | effect_flag::shown_only)) == 0) {
            heal(client, e.heal_per_second * dt);
        }
    }
    // A boss's burn that spreads (docs/DUNGEONS.md, E3: Green Fire): about
    // once a second, to a player near who hasn't it, for the time it has left.
    std::vector<TimedEffect> spreading;
    for (const TimedEffect& e : spec.effects) {
        if (e.spread > 0 && e.remaining > 0.5 && random_unit() < dt) spreading.push_back(e);
    }
    for (const TimedEffect& e : spreading) {
        for (Client& other : clients_) {
            if (other.entity == client.entity || other.life != Life::alive) continue;
            if (std::hypot(other.state.position.x - client.state.position.x,
                           other.state.position.z - client.state.position.z) > e.spread) continue;
            const bool has = std::any_of(other.spec.effects.begin(), other.spec.effects.end(),
                                         [&](const TimedEffect& o) { return o.id == e.id; });
            if (!has) give_effect(other, e);
        }
    }
    if (client.life != Life::alive) return;
    update_dizzy(client);  // (an NPC special's: dizzy, sprinting or rolling stumbles)
    const size_t before = spec.effects.size();
    if (tick_effects(spec.effects, dt)) refresh_effect_gear(client);
    if (spec.effects.size() != before) {
        ++spec.revision;
        spec.sync_tick = 0;
    }
    // A loadout rebuilt elsewhere (a level, a save) lost its effects' gear: put it back.
    if (!client.custom_loadouts.empty() && effects_gear(spec.effects).has_value()) {
        const Loadout& lo = loadout_of(client);
        if (std::none_of(lo.gear.begin(), lo.gear.end(), [](const Gear& g) { return g.slot == "effects"; })) {
            refresh_effect_gear(client);
        }
    }
}

// Snares, toxins and hits' effects on NPCs.
void GameServer::update_npc_effects(double dt) {
    for (NpcEffect& e : npc_effects_) {
        e.remaining -= dt;
        if (e.dps > 0) {
            const CreditScope credit(
                credit_, {e.source, e.credit_archetype, !e.credit_archetype.empty(), e.credit_profession});
            if (Npc* n = find_npc(e.entity)) damage_npc(*n, e.dps * dt, e.type, e.source);
        }
    }
    std::erase_if(npc_effects_, [&](const NpcEffect& e) { return e.remaining <= 0 || find_npc(e.entity) == nullptr; });
    for (auto it = npc_base_speed_.begin(); it != npc_base_speed_.end();) {
        Npc* n = find_npc(it->first);
        if (n == nullptr) {
            it = npc_base_speed_.erase(it);
            continue;
        }
        double factor = 1;
        bool any = false;
        for (const NpcEffect& e : npc_effects_) {
            if (e.entity == it->first) {
                factor = std::min(factor, std::clamp(e.speed, 0.05, 1.0));
                any = true;
            }
        }
        n->walk_speed = it->second.first * factor;
        n->run_speed = it->second.second * factor;
        it = any ? std::next(it) : npc_base_speed_.erase(it);
    }
}

void GameServer::update_specialists(double dt) {
    const SpecialistBook* book = config_.specialists;
    if (book == nullptr) {
        // No abilities or companions here, but hits still leave their effects (an ammo's).
        for (Client& client : clients_) update_effects(client, dt);
        update_npc_effects(dt);
        update_npc_actions(dt);
        return;
    }
    specialist_clock_ += dt;
    update_bounties(dt);
    update_spawn_points();

    // Characters: their effects, channels and cooldowns.
    for (Client& client : clients_) {
        SpecialistState& spec = client.spec;
        if (tick_ % 15 == client.entity % 15) refresh_abilities(client);
        for (auto& [id, left] : spec.cooldowns) left = std::max(0.0, left - dt);
        spec.companion_cooldown = std::max(0.0, spec.companion_cooldown - dt);
        update_effects(client, dt);
        update_held_power(client, dt);
        update_saber_throw(client, dt);
        if (client.life != Life::alive) {
            if (!spec.channel.empty()) drop_channel(client);
            spec.performing = false;
        } else {
            if (!spec.channel.empty()) {
                spec.channel_remaining -= dt;
                // A creature channel (sampling) fails the moment its creature
                // wanders out of reach (the same reach finish_channel allows), not at the end.
                bool lost = false;
                if (!salvage_channel(spec.channel)) {
                    const AbilityDef* a = config_.specialists ? config_.specialists->ability(spec.channel) : nullptr;
                    const Npc* n = find_npc(uint32_t(spec.channel_target));
                    // (A task's channel, Track's, has no creature to lose: admin request 259.)
                    lost = a == nullptr || (a->target == AbilityTarget::creature &&
                                            (n == nullptr || n->hidden ||
                                             flat_distance(n->state.position, client.state.position) > a->range * 1.5 + 2));
                }
                // (A salvage holds them still: only a blow that throws them off it, or a vehicle.)
                if (flat_distance(client.state.position, spec.channel_from) > 1.0 || client.state.vehicle >= 0) {
                    drop_channel(client);
                    notify(client.entity, "Interrupted");
                } else if (lost) {
                    spec.channel.clear();
                    notify(client.entity, "It got away");
                    ++spec.revision;
                    spec.sync_tick = 0;
                } else if (spec.channel_remaining <= 0) {
                    finish_channel(client);
                }
            }
            // (Parade: moving doesn't stop it, sprinting does: docs/TAILORING.md.)
            const double moving = std::hypot(client.state.velocity.x, client.state.velocity.z);
            const double keeps_up_to = wears_garb(client, "parade") ? client.stats.move.run_speed + 0.5 : 1.5;
            if (spec.performing && (client.state.vehicle >= 0 || moving > keeps_up_to)) {
                spec.performing = false;
                notify(client.entity, "You stop performing");
                ++spec.revision;
                spec.sync_tick = 0;
            }
        }
        if (!client.jobs.empty() && tick_ % 10 == client.entity % 10) update_jobs(client);
        if (spec.acked != spec.revision && (spec.sync_tick == 0 || tick_ - spec.sync_tick >= sync_resend_ticks)) {
            send_specialist_sync(client);
        }
        if (spec.dirty && tick_ % 150 == client.entity % 150) save_specialist_data(client);
    }

    // Performances: every pulse, the audience builds Inspiration (a band of
    // performers, and a flourish, faster); a gig counts, an audience or not.
    for (Client& performer : clients_) {
        if (!performer.spec.performing || performer.life != Life::alive) continue;
        performer.spec.perform_elapsed += dt;
        performer.spec.perform_pulse -= dt;
        if (performer.spec.perform_pulse > 0) continue;
        performer.spec.perform_pulse = performance_pulse;
        int band = 0;
        for (const Client& other : clients_) {
            if (other.spec.performing && flat_distance(other.state.position, performer.state.position) <= band_radius) ++band;
        }
        const ProfessionStanding st = entertainer_standing(performer);
        const auto has = [&](std::string_view flag) { return granted(performer, "entertainer", flag); };
        const bool flourish = std::any_of(performer.spec.effects.begin(), performer.spec.effects.end(),
                                          [](const TimedEffect& e) { return e.id == "ent_flourish"; });
        if (band == 1 && has("soloist")) band = 2;  // alone, as fast as a band of two
        // A Musician's instrument: put away (or sold) mid-song, the song ends.
        const ItemDef* instrument = has("musician") ? played_instrument(performer) : nullptr;
        if (has("musician") && instrument == nullptr) {
            performer.spec.performing = false;
            notify(performer.entity, "You stop performing: you've no instrument to play");
            ++performer.spec.revision;
            performer.spec.sync_tick = 0;
            continue;
        }
        const double gain = inspiration_gain(performance_pulse, band, has("band_leader"), flourish) *
                            (has("dancer") ? 1.25 : 1.0) * (instrument ? instrument->inspire_mult : 1.0);
        const double radius = performer_radius(performer);  // (the field's performers say so too)
        int audience = 0, building = 0;
        double delivered = 0;  // seconds of Inspiration given
        for (Client& listener : clients_) {
            if (&listener == &performer || listener.spec.performing || listener.life != Life::alive ||
                flat_distance(listener.state.position, performer.state.position) > radius) {
                continue;
            }
            double added = 0;
            if (inspire(listener, performer, gain, &added)) ++audience;
            if (added > 0) {
                ++building;
                delivered += added;
            }
        }
        // Paid for the Inspiration delivered (docs/XP_BALANCE.md, Entertainer):
        // a full room pays the base till someone new comes or a buff runs down.
        performer.spec.perform_xp_carry += performance_base_xp + performance_minute_xp * delivered / 60.0 +
                                           (building > 0 ? performance_band_xp * double(band - 1) : 0.0);
        const double whole = std::floor(performer.spec.perform_xp_carry);
        performer.spec.perform_xp_carry -= whole;
        const XpSource xp_from(*this, "performance");
        if (whole >= 1) earn_specialist_xp(performer, "entertainer", int64_t(whole));
        // Tips, even to an empty room, for an hour since Perform was last pressed.
        if (st.trained >= 1 && (audience > 0 || performer.spec.perform_elapsed < performance_taper)) {
            const int64_t tips = performance_tips(st.level, audience) * (has("showstopper") ? 3 : has("encore") ? 2 : 1);
            performer.credits += instrument ? int64_t(std::lround(double(tips) * instrument->tips_mult)) : tips;
            save_economy(performer);
        }
        for (Job& j : performer.jobs) {
            // A gig counts by its venue, an audience or not; its listeners
            // pay more (bug report 329: it waited on 2 or more building
            // Inspiration, and at the Mos Entha starport, alone, never began).
            if (j.kind == JobKind::gig && job_here(j) && flat_distance(performer.state.position, j.waypoint) <= j.radius) {
                j.progress += performance_pulse;
                j.listeners = std::max(j.listeners, building);
                ++performer.quest_rev;  // (its count in the log)
                performer.quest_sync_tick = 0;
            }
        }
    }

    // Squad Cohesion: allies near a Squad Leader with Rally recover stamina faster.
    cohesion_pulse_ -= dt;
    if (cohesion_pulse_ <= 0) {
        cohesion_pulse_ = 1.0;
        for (const Client& leader : clients_) {
            if (leader.life != Life::alive || specialist_level(leader, "squad_leader") <= 0) continue;
            const Loadout& lo = loadout_of(leader);
            const auto rallies = [&](const char* id) {
                return std::find(lo.abilities.begin(), lo.abilities.end(), id) != lo.abilities.end();
            };
            if (!rallies("sl_rally") && !rallies("sl_steady_rally")) continue;
            for (Client& ally : clients_) {
                if (&ally == &leader || ally.life != Life::alive) continue;
                if (flat_distance(ally.state.position, leader.state.position) > cohesion_radius) continue;
                if (conquest_ && !allied(ally.team, leader.team)) continue;
                TimedEffect e;
                e.id = "squad_cohesion";
                e.name = "Squad Cohesion";
                e.source = leader.entity;
                e.remaining = e.duration = 2.5;
                e.modifiers.push_back({Stat::energy_restore, 0, 1.08});
                give_effect(ally, std::move(e));
            }
        }
    }

    // Deployables.
    // Who's in a rest spot's or field camp's reach this tick, by entity: the
    // strongest heal's effect (admin requests 247 and 248: the HUD's strip
    // shows it from the moment they step in, structure_rest_status).
    std::unordered_map<uint32_t, TimedEffect> resting;
    for (Deployable& d : deployables_) {
        d.remaining -= dt;
        d.pulse -= dt;
        const Client* owner = find(d.owner);
        if (owner == nullptr) {
            d.remaining = 0;
            continue;
        }
        const auto friendly = [&](const Client& c) { return conquest_ ? allied(c.team, d.team) : !pvp_allowed(d.owner, c.entity); };
        switch (d.kind) {
        case DeployKind::heal_aura:
        case DeployKind::camp:
        case DeployKind::rest:
        case DeployKind::barricade: {
            // Its healing paid at 4.5's rate, owed till whole: at the owner's
            // own level, ungapped (pay_heal's rule).
            const AbilityDef* aura = book->ability(d.ability);
            const std::string aura_profession =
                aura ? aura->profession : d.ability.starts_with("arch_") ? "architect" : "doctor";
            const int aura_level = specialist_level(*owner, aura_profession);
            // A barricade's (or a Fortified camp's) cover, kept on your side there.
            const bool cover_pulse = d.cover > 0 && d.pulse <= 0;
            if (cover_pulse) d.pulse = 1.0;
            for (Client& c : clients_) {
                if (c.life == Life::alive && friendly(c) && flat_distance(c.state.position, d.position) <= d.radius) {
                    if (d.amount > 0) {
                        double counted = 0;
                        heal(c, d.amount * dt, &counted);  // (what it gives back: what teaches)
                        const auto [at, content] = use_pay_level(*owner, aura_profession, own_use_level);
                        d.owed += heal_units(*owner, aura_profession, c, counted) * double(level_unit_xp(at)) *
                                  (content > 0 ? level_gap_share(aura_level, content) : 1.0);
                    }
                    if (cover_pulse) {
                        TimedEffect e;
                        e.id = std::string(structure_cover_effect);
                        e.name = "Behind Cover";
                        e.source = d.owner;
                        e.remaining = e.duration = 2.5;
                        e.modifiers.push_back({Stat::mitigation, d.cover, 1.0});
                        give_effect(c, std::move(e));
                    }
                    // A camp: loadout swaps there are quick.
                    if (d.kind == DeployKind::camp && c.switching_to >= 0) c.switch_remaining = std::min(c.switch_remaining, 0.5);
                    // A rest spot or camp: shown on them while they're in it.
                    if ((d.kind == DeployKind::camp || d.kind == DeployKind::rest) && d.amount > 0 && d.remaining > 0) {
                        TimedEffect shown = structure_rest_status(d);
                        const auto [at, fresh] = resting.try_emplace(c.entity, shown);
                        if (!fresh && shown.heal_per_second > at->second.heal_per_second) at->second = std::move(shown);
                    }
                }
            }
            if (d.owed >= 1 && tick_ % 30 == 0) {
                if (Client* o = find(d.owner)) {
                    const auto xp = int64_t(d.owed);
                    d.owed -= double(xp);
                    const XpSource xp_from(*this, "ability");
                    earn_specialist_xp(*o, aura_profession, xp);  // (the gap's in already)
                }
            }
            break;
        }
        case DeployKind::buff_aura:
            // A holo-emitter: its owner's performance, recorded: anyone near
            // builds Inspiration from it at half speed (full while its owner
            // wears a Holo-Star's garb: docs/TAILORING.md).
            if (d.pulse <= 0) {
                d.pulse = performance_pulse;
                const double gain =
                    inspiration_gain(performance_pulse, 1, false, false) * (wears_garb(*owner, "holo_star") ? 1.0 : 0.5);
                int audience = 0;
                for (Client& c : clients_) {
                    if (c.life == Life::alive && !c.spec.performing && friendly(c) &&
                        flat_distance(c.state.position, d.position) <= d.radius && inspire(c, *owner, gain)) {
                        ++audience;
                    }
                }
                // (Half a performance's base while it reaches anyone, no
                // listener share: docs/XP_BALANCE.md, Entertainer.)
                if (Client* o = find(d.owner); o != nullptr && audience > 0) {
                    const XpSource xp_from(*this, "performance");
                    earn_specialist_xp(*o, "entertainer", int64_t(performance_base_xp / 2));
                }
            }
            break;
        case DeployKind::sensor:
            if (d.pulse <= 0) {
                d.pulse = 1.0;
                Client* o = find(d.owner);
                // (4.5: 0.25 u for each enemy it finds, at its level, up to
                // use_most_enemies a sensor.)
                const AbilityDef* a = book->ability(d.ability);
                const auto spotted = [&](uint32_t e) {
                    if (o == nullptr || a == nullptr || d.found.size() >= size_t(use_most_enemies) ||
                        std::ranges::find(d.found, e) != d.found.end()) {
                        return;
                    }
                    d.found.push_back(e);
                    pay_use(*o, a->profession, 0.25, use_level(e));
                };
                for (const Client& c : clients_) {
                    if (c.life == Life::alive && flat_distance(c.state.position, d.position) <= d.radius && o &&
                        is_enemy(*o, c.entity)) {
                        mark_entity(c.entity, d.team, d.owner, 1.5, net::FieldMark::marked);
                        spotted(c.entity);
                    }
                }
                if (!conquest_) {
                    for (const Npc& n : npcs_) {
                        if (n.actor_kind == 3 && !n.hidden && n.life == Life::alive &&
                            flat_distance(n.state.position, d.position) <= d.radius) {
                            mark_entity(n.entity, d.team, d.owner, 1.5, net::FieldMark::marked);
                            spotted(n.entity);
                        }
                    }
                }
            }
            break;
        case DeployKind::trap: {
            if (d.spent) break;
            Client* o = find(d.owner);
            if (o == nullptr) break;
            const AbilityDef* a = book->ability(d.ability);
            uint32_t caught = 0;
            for (const Client& c : clients_) {
                if (c.life == Life::alive && flat_distance(c.state.position, d.position) <= d.radius && is_enemy(*o, c.entity)) {
                    caught = c.entity;
                    break;
                }
            }
            if (caught == 0) {
                for (const Npc& n : npcs_) {
                    if (n.actor_kind >= 2 && n.actor_kind != 4 && !n.hidden && n.life == Life::alive &&
                        flat_distance(n.state.position, d.position) <= d.radius) {
                        caught = n.entity;
                        break;
                    }
                }
            }
            if (caught == 0) break;
            const double hold = granted(*o, "ranger", "trapper") ? 5.0 : 3.0;  // Trapper (a Ranger's 65)
            d.spent = true;
            d.remaining = std::min(d.remaining, 0.5);
            const CreditScope credit(credit_, {d.owner, {}, false, a ? a->profession : std::string()});
            if (Client* c = find(caught)) {
                damage(*c, d.amount, DamageType::ballistic, d.owner);
                if (a) {
                    TimedEffect e;
                    e.id = a->id;
                    e.name = a->name;
                    e.source = d.owner;
                    e.remaining = e.duration = hold;
                    e.modifiers = a->modifiers;
                    e.flags = effect_flag::debuff;
                    give_effect(*c, std::move(e));
                }
            } else if (Npc* n = find_npc(caught)) {
                damage_npc(*n, d.amount, DamageType::ballistic, d.owner);
                npc_base_speed_.try_emplace(caught, n->walk_speed, n->run_speed);
                npc_effects_.push_back({caught, d.ability, hold, a ? modifier_multiply(a->modifiers, Stat::run_speed) : 0.3, 0,
                                        DamageType::ballistic, d.owner, false});
            }
            mark_entity(caught, d.team, d.owner, 5, net::FieldMark::marked);
            // (4.5: 1 u for the enemy it caught, at its level.)
            if (o && a && fresh_use(*o, a->id, caught)) pay_use(*o, a->profession, 1.0, use_level(caught));
            break;
        }
        case DeployKind::spawn_beacon:
        case DeployKind::none:
            break;
        }
    }
    // The rest spot's effect: on those in one (given only when it's new or
    // another camp's, so no resync each tick: its time counts down on the
    // client), off those who've left one or whose camp is gone.
    for (Client& c : clients_) {
        const auto want = resting.find(c.entity);
        const auto had = std::find_if(c.spec.effects.begin(), c.spec.effects.end(),
                                      [](const TimedEffect& e) { return e.id == structure_rest_effect; });
        if (want == resting.end()) {
            if (had != c.spec.effects.end()) {
                c.spec.effects.erase(had);
                ++c.spec.revision;
                c.spec.sync_tick = 0;
            }
            continue;
        }
        const TimedEffect& shown = want->second;
        if (had != c.spec.effects.end() && had->name == shown.name && had->heal_per_second == shown.heal_per_second &&
            std::abs(had->remaining - shown.remaining) < 1.0) {
            continue;
        }
        if (had != c.spec.effects.end()) c.spec.effects.erase(had);  // (another camp's: its own time, not the longer)
        give_effect(c, shown);
    }
    std::erase_if(deployables_, [](const Deployable& d) { return d.remaining <= 0; });

    // Hazards: clouds that hurt the other side.
    for (Hazard& h : hazards_) {
        h.remaining -= dt;
        if (h.damage_per_second <= 0) continue;
        Client* owner = find(h.owner);
        if (owner == nullptr) continue;
        const CreditScope credit(credit_, {h.owner, {}, false, h.profession});
        for (Client& c : clients_) {
            if (c.life == Life::alive && flat_distance(c.state.position, h.position) <= h.radius && is_enemy(*owner, c.entity)) {
                damage(c, h.damage_per_second * dt, h.damage_type, h.owner);
            }
        }
        for (Npc& n : npcs_) {
            if (n.actor_kind >= 2 && !n.hidden && n.life == Life::alive &&
                flat_distance(n.state.position, h.position) <= h.radius && is_enemy(*owner, n.entity)) {
                damage_npc(n, h.damage_per_second * dt, h.damage_type, h.owner);
            }
        }
    }
    std::erase_if(hazards_, [](const Hazard& h) { return h.remaining <= 0; });

    // Call-ins landing.
    for (PendingStrike& s : strikes_) {
        s.remaining -= dt;
        if (s.remaining > 0) continue;
        Client* owner = find(s.owner);
        explosions_.push_back({s.owner, net::droid_explosion_weapon, s.position, {0, 1, 0}, float(s.radius)});
        if (owner == nullptr) continue;
        const AbilityDef* called = book->ability(s.ability);
        const CreditScope credit(credit_, {s.owner, {}, false, called ? called->profession : std::string()});
        std::vector<uint32_t> hit;
        for (Client& c : clients_) {
            const double d = flat_distance(c.state.position, s.position);
            if (c.life == Life::alive && d <= s.radius && is_enemy(*owner, c.entity)) {
                damage(c, s.damage * (1 - 0.5 * d / s.radius), s.damage_type, s.owner);
                hit.push_back(c.entity);
            }
        }
        for (Npc& n : npcs_) {
            const double d = flat_distance(n.state.position, s.position);
            if (n.actor_kind >= 2 && !n.hidden && n.life == Life::alive && d <= s.radius && is_enemy(*owner, n.entity)) {
                damage_npc(n, s.damage * (1 - 0.5 * d / s.radius), s.damage_type, s.owner);
                hit.push_back(n.entity);
            }
        }
        // (4.5: 1 u for each enemy it hit, up to use_most_enemies.)
        if (called) pay_enemies(*owner, *called, hit);
    }
    std::erase_if(strikes_, [](const PendingStrike& s) { return s.remaining <= 0; });

    // Marks fade.
    for (Mark& m : marks_) m.remaining -= dt;
    std::erase_if(marks_, [&](const Mark& m) {
        if (m.remaining <= 0) return true;
        if (const Client* c = find(m.entity)) return c->life != Life::alive;
        if (const Npc* n = find_npc(m.entity)) return n->life != Life::alive || n->hidden;
        return true;
    });

    update_npc_effects(dt);
    update_npc_actions(dt);

    update_companions(dt);
}

// ---------------------------------------------------------------------------
// Terminal jobs: a profession terminal's missions, kept in the quest journal

void GameServer::offer_jobs(Client& client, const net::MissionTerminal& t) {
    const Vec3 at = client.state.position;
    const TownArea* offered_in = town_at(t.position);
    const int level = combat_level_of(client);
    const size_t before = client.job_offers.size();
    // Each one as the quest log shows it: its terminal, a mission, what it
    // pays (its profession's experience, or a faction's standing).
    // (`at_level`: the mission's own, a hunt's the Ranger's; 0: the taker's combat level.)
    const auto offer = [&](Job j, int at_level = 0) {
        j.id = next_job_++;
        j.planet = job_planet();
        if (offered_in != nullptr) j.town = offered_in->id;
        QuestDef& q = j.quest;
        q.id = job_quest_id(j.id);
        q.giver = t.name;
        q.mission = true;
        q.level = at_level > 0 ? at_level : level;
        if (!j.profession.empty()) {
            const ProfessionDef* def = config_.professions ? config_.professions->find(j.profession) : nullptr;
            const std::string name = def ? def->name : j.profession;
            q.summary += std::format(" It pays {} experience, and takes a trained {}.", name, name);
        } else if (!j.item.empty()) {
            const FactionTerminalSide* side = faction_terminal_side(j.item);
            q.summary += std::format(" Orders: they pay in standing with the {}.", side ? side->name : std::string_view(j.item));
        }
        client.offers.push_back(q.id);
        client.job_offers.push_back(std::move(j));
    };
    // Experience in level-appropriate kills (u) at a mission's level, and a
    // distance's share by mount time: 1.25 u a minute at 25 m/s (two minutes
    // of typical grinding are 2.5 u; docs/XP_BALANCE.md 4.4).
    const auto units_xp = [](double units, int at) { return int64_t(std::llround(units * double(level_unit_xp(at)))); };
    const auto travel_xp = [&](double metres, int at) { return units_xp(1.25 * metres / (25.0 * 60.0), at); };
    const auto mission_at = [&](const char* profession) { return mission_level(std::max(1, specialist_level(client, profession))); };
    const auto step = [](QuestStepKind kind, std::string text, std::optional<Vec3> where, double radius, int count = 1) {
        QuestStep s;
        s.kind = kind;
        s.text = std::move(text);
        s.where = where;
        s.radius = radius;
        s.count = std::max(1, count);
        return s;
    };
    // An order's first step: the items made ("Craft 3 Stimpack A"), no place
    // of its own (the waypoint's the nearest station that makes them).
    const auto craft_step = [&](const std::string& what, const std::string& profession, int count) {
        QuestStep s = step(QuestStepKind::event, "Craft " + what, std::nullopt, 0, count);
        s.target = "craft";
        s.detail = profession;
        return s;
    };
    if (t.kind == "bounty") {
        // Marks of their own, out in the wilds, as tough as the hunter is
        // seasoned (a tier every 25 levels); they spawn when one is taken.
        const int tier = std::clamp(1 + specialist_level(client, "bounty_hunter") / 25, 1, 5);
        const int mark_level = mission_at("bounty_hunter");
        const auto mark = [&](int mark_tier, int guards, int64_t pay_times) {
            const bool big = pay_times > 1;
            const int lv = big ? std::min(mark_level + 1, profession_max_level) : mark_level;
            const auto spot = bounty_spot(at);
            if (!spot) return;
            Job j;
            j.kind = JobKind::npc_mark;
            j.profession = "bounty_hunter";
            j.target_name = bounty_mark_name(random_unit(), random_unit());
            j.waypoint = *spot;
            j.tier = mark_tier;
            j.guards = guards;
            j.quest.title = std::format("Bounty: {}", j.target_name);
            j.quest.summary = std::format("Bring in {}: a tier {} mark, {} guards with them. Their last known "
                                          "whereabouts are at the waypoint.",
                                          j.target_name, mark_tier, guards);
            j.quest.steps = {step(QuestStepKind::kill, "Bring in " + j.target_name, *spot, 0)};
            j.quest.steps[0].target = j.target_name;
            j.quest.reward.credits = job_reward(j.kind, mark_tier, flat_distance(*spot, at)) * pay_times;
            // 1.25x what it takes to collect: the mark (an elite: 3 kills) and
            // its gang; Big Game's 1.5x that, a level higher (Part 8).
            j.quest.reward.experience = units_xp(1.25 * double(3 + guards) * (big ? 1.5 : 1.0), lv);
            offer(std::move(j), lv);
        };
        for (int i = 0; i < 3; ++i) mark(tier, 2, 1);
        if (granted(client, "bounty_hunter", "big_game")) mark(tier + 1, 3, 2);  // Big Game: harder, double pay
        size_t players = 0;
        for (const Client& other : clients_) {
            if (&other == &client || !other.spec.bounty_flag || other.life == Life::waiting) continue;
            Job j;
            j.kind = JobKind::pvp_mark;
            j.profession = "bounty_hunter";
            j.target_name = other.name;
            j.target_entity = other.entity;
            j.waypoint = other.state.position;
            const int64_t posted = posted_on(other.name);
            j.quest.title = std::format("Bounty: {}", other.name);
            j.quest.summary = posted > 0 ? std::format("A player who has opted in to being hunted. {} cr has been "
                                                       "posted on their head.",
                                                       posted)
                                         : std::string("A player who has opted in to being hunted.");
            j.quest.steps = {step(QuestStepKind::kill, "Defeat " + other.name + " (last seen at the waypoint)",
                                  other.state.position, 0)};
            j.quest.steps[0].target = other.name;
            j.quest.reward.credits = pvp_bounty_base + posted;
            j.quest.reward.experience = units_xp(3.0, combat_level_of(other));  // (3 u at the mark's level)
            offer(std::move(j), combat_level_of(other));
            if (++players >= 4) break;
        }
        // Contraband: the underworld's work, at bounty terminals (not the
        // general one everyone uses).
        static constexpr std::array<std::string_view, 10> goods{
            "Deathsticks", "Spice", "Glitterstim", "Ryll", "Blaster Parts", "Stolen Datapads", "Slicing Kits",
            "Black-Market Bacta", "Imperial Rations", "Unlicensed Droid Parts"};
        for (int i = 0; i < 2; ++i) {
            // A drop point out in the dunes, 300 to 900 m off.
            const double angle = random_unit() * 2 * std::numbers::pi;
            const double dist = 300 + random_unit() * 600;
            Vec3 p = world_.clamp(at + Vec3{std::cos(angle) * dist, 0, std::sin(angle) * dist});
            p.y = world_.terrain().height_at(p.x, p.z);
            Job j;
            j.kind = JobKind::contraband;
            j.profession = "smuggler";
            j.target_name = "a drop point";
            j.waypoint = p;
            j.radius = 10;
            const std::string_view cargo = goods[size_t(random_unit() * double(goods.size())) % goods.size()];
            j.quest.title = std::format("Contraband Run: {}", cargo);
            j.quest.summary = std::format("Carry a crate of {} to the drop point at the waypoint, {} m off. "
                                          "Someone may come looking for it on the way, and it's lost if you fall.",
                                          cargo, int(std::lround(flat_distance(p, at) / 10) * 10));
            j.quest.steps = {step(QuestStepKind::go_to, std::format("Carry the {} to the drop point", cargo), p, j.radius)};
            j.quest.reward.credits = job_reward(j.kind, 1, flat_distance(p, at));
            const int run_level = mission_at("smuggler");
            const bool no_ambush = granted(client, "smuggler", "hidden_compartments");
            j.quest.reward.experience = (no_ambush ? 0 : units_xp(1.5 * 5.0, run_level)) + travel_xp(flat_distance(p, at), run_level);
            offer(std::move(j), run_level);
        }
    } else if (t.kind == "scout") {
        // Hunts: a named beast out in the wilds (it's somewhere within 100 m
        // of the waypoint; tracking finds it), as tough as the Ranger is
        // seasoned: an elite of their Ranger level, not their combat level
        // (bug report 170; spawn_quarry, quarry_elite_health). The pay's tier
        // is a tier every 25 Ranger levels, as before.
        const int ranger = mission_at("ranger");
        const int tier = std::clamp(1 + std::max(1, specialist_level(client, "ranger")) / 25, 1, 5);
        for (int i = 0; i < 2; ++i) {
            const auto spot = bounty_spot(at);
            if (!spot) continue;
            Job j;
            j.kind = JobKind::track;
            j.profession = "ranger";
            j.target_name = quarry_name(random_unit());
            j.waypoint = *spot;
            j.radius = 100;
            j.tier = tier;
            j.quest.title = std::format("Hunt: {}", j.target_name);
            j.quest.summary = std::format("A level {} elite beast (tier {}), somewhere within 100 m of the "
                                          "waypoint: track it down and kill it.",
                                          ranger, tier);
            j.quest.steps = {step(QuestStepKind::kill, "Track down and kill " + j.target_name, *spot, j.radius)};
            j.quest.steps[0].target = j.target_name;
            j.quest.reward.credits = job_reward(JobKind::npc_mark, tier, flat_distance(*spot, at));
            j.quest.reward.experience = units_xp(2.0 * 3.0, ranger);  // (2x the quarry's 3 kills' worth)
            offer(std::move(j), ranger);
        }
    } else if (t.kind == "entertainer") {
        // Gigs at the town's busy places: by its quest people and service
        // points, within gig_reach of the terminal (else the nearest ones:
        // the whole planet's made most gigs a long trip out of town).
        //
        // Only where an audience is safe (bug report 182: a gig for Feinu, a
        // quest escort held by a camp of Valarian swoopers out on the palace
        // road): never a person a quest escorts, never a quest person
        // outside a town's bounds, and never a spot within gig_hostile_clear
        // of any lair's or camp's edge (the hub's hostile groups).
        constexpr double gig_reach = 600.0;
        constexpr size_t gig_offers = 5;
        constexpr double gig_hostile_clear = 40.0;
        const auto guarded = [&](Vec3 p) {
            return std::any_of(hostile_groups_.begin(), hostile_groups_.end(), [&](const PlacementKeepout& g) {
                return flat_distance(p, g.center) - g.radius < gig_hostile_clear;
            });
        };
        const auto escorted = [&](const std::string& name) {
            if (quest_book_ == nullptr) return false;
            for (const QuestDef& q : quest_book_->quests()) {
                for (const QuestStep& s : q.steps) {
                    if (s.kind == QuestStepKind::escort && s.npc == name) return true;
                }
            }
            return false;
        };
        // (With no towns known, a quest person's place isn't judged.)
        const auto in_town = [&](Vec3 p) {
            if (towns_.empty()) return true;
            const TownArea* town = town_at(p);
            return town != nullptr && flat_distance(p, town->center) <= town->radius;
        };
        std::vector<std::pair<std::string, Vec3>> venues;
        for (const net::Vendor& v : vendors_) {
            if (!guarded(v.position)) venues.emplace_back(v.name, v.position);
        }
        for (const net::QuestNpc& q : quest_npcs_) {
            if (!guarded(q.position) && in_town(q.position) && !escorted(q.name)) venues.emplace_back(q.name, q.position);
        }
        for (const auto& v : civic_venues_) {  // (cities' cantinas, theaters: H8b)
            if (!guarded(v.second)) venues.push_back(v);
        }
        std::sort(venues.begin(), venues.end(), [&](const auto& a, const auto& b) {
            return flat_distance(a.second, at) < flat_distance(b.second, at);
        });
        size_t near = 0;
        while (near < venues.size() && flat_distance(venues[near].second, at) <= gig_reach) ++near;
        venues.resize(std::min(venues.size(), std::max(near, gig_offers * 2)));
        const auto gig = [&](const std::string& place, Vec3 where) {
            Job j;
            j.kind = JobKind::gig;
            j.profession = "entertainer";
            j.target_name = place;
            j.waypoint = where;
            j.radius = 15;
            j.needed = 180;  // (counted by the venue, an audience or not)
            j.quest.title = std::format("Gig: {}", place);
            j.quest.summary = std::format("Perform by {} for three minutes. {}", place, gig_audience_text);
            j.quest.steps = {step(QuestStepKind::event, std::format("Perform by {} (seconds)", place), j.waypoint,
                                  j.radius, int(j.needed))};
            j.quest.reward.credits = job_reward(j.kind, 1, 0);
            j.quest.reward.experience = gig_xp;  // (x its audience when paid: pay_job)
            offer(std::move(j));
        };
        for (size_t i = 0; i < gig_offers && !venues.empty(); ++i) {
            const size_t k = size_t(random_unit() * double(venues.size())) % venues.size();
            gig(venues[k].first, venues[k].second);
            venues.erase(venues.begin() + std::ptrdiff_t(k));
        }
        // No safe audience about (every one guarded or off in the wilds): the
        // terminal's own square, where the town's people pass by.
        if (client.job_offers.size() == before) {
            gig(offered_in != nullptr ? offered_in->name : t.name, t.position);
        }
    } else if (t.kind == "artisan" && config_.crafting != nullptr && config_.catalog != nullptr) {
        // Crafting orders: a few of what the professions it takes orders for
        // make, brought back here. Fewer of the harder ones, paid more each;
        // a weapon or armor sometimes at a Mk (up to the crafter's), and it or
        // clothing at a grade or better, paid more for it. A stack's counted in units (300 cells).
        std::vector<const SchematicDef*> made;
        for (const SchematicDef& s : config_.crafting->schematics()) {
            const bool taken = std::find(artisan_order_professions.begin(), artisan_order_professions.end(),
                                         s.profession) != artisan_order_professions.end();
            if (taken && !s.blueprint && config_.catalog->find(s.output_item) != nullptr) made.push_back(&s);
        }
        // (The ones of a profession it can pay you in, if you're trained in any.)
        if (config_.professions != nullptr) {
            const auto trained = [&](const SchematicDef* s) {
                return profession_standing(*config_.professions, client.professions, s->profession).trained >= 1;
            };
            if (std::any_of(made.begin(), made.end(), trained)) {
                std::erase_if(made, [&](const SchematicDef* s) { return !trained(s); });
            }
        }
        const std::vector<const SchematicDef*> makeable = made;
        // (A deed's order is for one, paid for what goes into it: a tenth a
        // unit of its materials, docs/HOUSING.md, Part 5.)
        const auto deed_units = [&](const SchematicDef& s) {
            const ItemDef* def = config_.catalog->find(s.output_item);
            if (def == nullptr || def->kind != ItemKind::deed) return 0;
            int units = 0;
            for (const SchematicSlot& sl : s.slots) units += sl.amount;
            return units;
        };
        struct Order {
            Job j;
            double pay = 1.0;
            std::string what;  // "2 E-11 Blaster Rifle (Mk III or better)"
            std::string name;  // "E-11 Blaster Rifle"
        };
        const auto order_of = [&](const SchematicDef& s, int count, bool terms) {
            Order o;
            o.j.profession = s.profession;
            o.j.item = s.output_item;
            const int per = std::max(1, s.output_count);
            o.j.needed = count * per;
            o.name = item_name(s.output_item);
            o.what = std::format("{} {}", count * per, o.name);
            const ItemDef* def = config_.catalog->find(s.output_item);
            if (terms && def != nullptr && (item_takes_marks(*def) || item_takes_grade(*def))) {
                const int lv = config_.professions
                                   ? profession_standing(*config_.professions, client.professions, s.profession).level
                                   : 1;
                const int top = item_takes_marks(*def) ? craft_max_mark(lv) : 0;
                if (top > 0 && random_unit() < 0.5) {
                    o.j.min_mark = 1 + int(random_unit() * double(top)) % top;
                    o.pay *= 1.0 + 0.25 * o.j.min_mark;
                }
                if (item_takes_grade(*def) && !def->grade && random_unit() < 0.35) {
                    o.j.min_grade = int(ItemGrade::fine);
                    o.pay *= 1.5;
                }
                if (o.j.min_mark > 0 || o.j.min_grade > 0) {
                    o.what += std::format(" ({}{}{})", o.j.min_mark > 0 ? mark_name(o.j.min_mark) + " or better" : "",
                                          o.j.min_mark > 0 && o.j.min_grade > 0 ? ", " : "",
                                          o.j.min_grade > 0 ? "Fine or better" : "");
                }
            }
            return o;
        };
        for (size_t i = 0; i < 3 && !made.empty(); ++i) {
            const size_t k = size_t(random_unit() * double(made.size())) % made.size();
            const SchematicDef& s = *made[k];
            const int tier = std::clamp(s.required_level / 25 + 1, 1, 5);
            const int units = deed_units(s);
            const int count = units > 0 ? 1 : std::max(1, 4 - tier);
            Order o = order_of(s, count, true);
            if (units > 0) o.pay *= std::max(1.0, double(units) / 10.0);
            Job& j = o.j;
            j.kind = JobKind::craft_order;
            j.target_name = t.name;
            j.waypoint = t.position;
            j.radius = t.radius + 2;
            j.quest.title = std::format("Crafting Order: {}", o.name);
            j.quest.summary = std::format("Make {} and bring them to {}.", o.what, t.name);
            // Made first (at the nearest station that makes them: describe_job),
            // then brought here (admin request 315; one step, the bringing, before).
            j.quest.steps = {craft_step(o.what, s.profession, int(j.needed)),
                             step(QuestStepKind::event, std::format("Bring {} to {}", o.what, t.name), j.waypoint,
                                  j.radius, int(j.needed))};
            j.quest.reward.credits = int64_t(double(job_reward(j.kind, tier, 0) * count) * o.pay);
            j.quest.reward.experience = s.base_xp * count;
            offer(std::move(j));
            made.erase(made.begin() + std::ptrdiff_t(k));
        }
        // A supply run: a few of what one of them makes, carried to another
        // town's artisan terminal on this planet (weapons, armor and shields
        // perhaps to a faction's terminal, one whose side doesn't hate you),
        // paid by the distance.
        const auto military_item = [&](const SchematicDef& s) {
            const ItemDef* def = config_.catalog->find(s.output_item);
            return def != nullptr && (def->kind == ItemKind::weapon || def->kind == ItemKind::armor ||
                                      def->kind == ItemKind::deflector_shield);
        };
        const TownArea* here = town_at(t.position);
        const auto dests_for = [&](bool military) {
            std::vector<const net::MissionTerminal*> dests;
            for (const net::MissionTerminal& o : mission_terminals_) {
                const bool garrison = faction_terminal_side(o.kind) != nullptr;
                if (&o == &t || (o.kind != "artisan" && !(garrison && military))) continue;
                if (flat_distance(o.position, t.position) < supply_run_distance || (here && town_at(o.position) == here)) {
                    continue;
                }
                if (garrison) {
                    const auto standing = client.reputation.find(normalize_faction(o.kind));
                    if (reputation_tier(standing == client.reputation.end() ? 0 : standing->second) == RepTier::hated) continue;
                }
                dests.push_back(&o);
            }
            return dests;
        };
        // (Only what has somewhere to go: an Armorsmith's Beast Barding isn't
        // for a garrison, docs/COMPANIONS.md, 4.)
        const bool any_artisan = !dests_for(false).empty();
        std::vector<const SchematicDef*> carried;
        for (const SchematicDef* s : makeable) {
            if (any_artisan || military_item(*s)) carried.push_back(s);
        }
        if (!carried.empty()) {
            const SchematicDef& s = *carried[size_t(random_unit() * double(carried.size())) % carried.size()];
            const std::vector<const net::MissionTerminal*> dests = dests_for(military_item(s));
            if (!dests.empty()) {
                const net::MissionTerminal& to = *dests[size_t(random_unit() * double(dests.size())) % dests.size()];
                const int tier = std::clamp(s.required_level / 25 + 1, 1, 5);
                const int units = deed_units(s);
                const int count = units > 0 ? 1 : std::max(1, 3 - tier);
                const double d = flat_distance(to.position, t.position);
                Order o = order_of(s, count, false);
                Job& j = o.j;
                j.kind = JobKind::supply_run;
                j.target_name = to.name;
                j.waypoint = to.position;
                j.radius = to.radius + 2;
                j.tier = tier;
                const TownArea* there = town_at(to.position);
                const std::string where = to.name + (there ? " in " + there->name : std::string());
                j.quest.title = std::format("Supply Run: {}", o.name);
                j.quest.summary = std::format("Make {} and carry them to {}.", o.what, where);
                j.quest.steps = {craft_step(o.what, s.profession, int(j.needed)),
                                 step(QuestStepKind::event, std::format("Carry {} to {}", o.what, where), j.waypoint,
                                      j.radius, int(j.needed))};
                j.quest.reward.credits = job_reward(j.kind, tier, d) * count;
                // (The distance's share by mount time, at the crafter's level in
                // the planet's band: docs/XP_BALANCE.md 4.4. Until 2026-12-22, 8
                // for every 20 metres.)
                j.quest.reward.experience = s.base_xp * count + travel_xp(d, mission_at(s.profession.c_str()));
                offer(std::move(j));
            }
        }
        // Survey missions (Surveying, and Foraging's flora): a resource kind,
        // at a concentration that climbs with the gatherer's level, out past the town.
        const auto tier_in = [&](const char* profession) {
            return std::clamp(
                1 + (config_.professions ? profession_standing(*config_.professions, client.professions, profession).level : 1) / 25,
                1, 5);
        };
        static constexpr std::array<ResourceCategory, 4> kinds{ResourceCategory::mineral, ResourceCategory::chemical,
                                                               ResourceCategory::gas, ResourceCategory::water};
        size_t first = size_t(random_unit() * double(kinds.size())) % kinds.size();
        for (size_t i = 0; i < 3; ++i) {
            const bool flora = i == 2;
            const ResourceCategory cat = flora ? ResourceCategory::flora : kinds[(first + i * 2) % kinds.size()];
            const int tier = tier_in(flora ? "foraging" : "surveying");
            Job j;
            j.kind = JobKind::survey;
            j.profession = flora ? "foraging" : "surveying";
            j.item = std::string(resource_category_name(cat));
            j.needed = std::min(0.9, 0.35 + 0.1 * tier);
            // (No richer than the kind's richest peak: a whole percent under it.)
            double richest = 0.0;
            for (const ResourceDef* r : planet_resources()) {
                if (r->category == cat && !r->generator) richest = std::max(richest, resource_richest(*r));
            }
            if (richest > 0.0) j.needed = std::max(0.2, std::min(j.needed, std::floor(richest * 100.0 - 1.0) / 100.0));
            j.waypoint = t.position;
            j.radius = survey_mission_distance;
            j.target_name = t.name;
            j.tier = tier;
            j.quest.title = std::format("Survey: {}", resource_category_label(cat));
            j.quest.summary = std::format("Find {} at {}% concentration or richer, {} m or more from {}, and "
                                          "extract some there.",
                                          resource_category_label(cat), int(std::lround(j.needed * 100)),
                                          int(j.radius), t.name);
            // (No waypoint: anywhere far enough out that's rich enough.)
            j.quest.steps = {step(QuestStepKind::event,
                                  std::format("Extract {} at {}%+, {} m or more from {}", resource_category_label(cat),
                                              int(std::lround(j.needed * 100)), int(j.radius), t.name),
                                  std::nullopt, 0)};
            j.quest.reward.credits = job_reward(j.kind, tier, 0);
            // (15 extractions' worth at its concentration: docs/XP_BALANCE.md,
            // Surveying; 1,600 + 640 a tier until 2026-12-22.)
            j.quest.reward.experience = int64_t(std::llround(15.0 * (78.0 + 130.0 * j.needed)));
            offer(std::move(j));
        }
        // A wreck mission (Salvaging): a wreck out in the wilds, a gang
        // guarding it, salvaged once they're down.
        if (const auto spot = bounty_spot(at)) {
            const int tier = tier_in("salvaging");
            Job j;
            j.kind = JobKind::salvage_site;
            j.profession = "salvaging";
            j.target_name = bounty_mark_name(random_unit(), random_unit());
            j.waypoint = *spot;
            j.radius = wreck_reach;
            j.tier = tier;
            j.guards = 2 + tier / 2;
            j.quest.title = std::format("Salvage: {}'s Wreck", j.target_name);
            j.quest.summary = std::format("A wreck out in the wilds, guarded by {}'s gang (tier {}). Deal with them, "
                                          "then salvage it (a Salvaging licence's work).",
                                          j.target_name, tier);
            QuestStep guards = step(QuestStepKind::kill, std::format("Deal with {}'s gang", j.target_name), *spot, 30,
                                    j.guards + 1);
            guards.target = j.target_name;
            QuestStep salvage = step(QuestStepKind::use, "Salvage the wreck", std::nullopt, j.radius);
            salvage.target = "wreck";
            salvage.look = std::string(wreck_looks);
            salvage.spots = {*spot};
            j.quest.steps = {guards, salvage};
            j.quest.reward.credits = job_reward(j.kind, tier, flat_distance(*spot, at));
            const int wreck_level = mission_at("salvaging");
            j.quest.reward.experience = units_xp(1.5 * double(3 + j.guards), wreck_level) + 10 * (78 + 65);
            offer(std::move(j), wreck_level);
        }
        // A harvest mission (Foraging): so much meat, hide or bone (any
        // creature's: docs/MATERIALS.md), harvested from here on, brought
        // back here.
        std::vector<std::string> organics;
        for (const char* type : {"meat", "hide", "bone"}) {
            if (config_.crafting->known_type(type)) organics.emplace_back(type);
        }
        if (organics.empty()) {  // (a book without creature classes: a test's)
            for (const ResourceDef& r : config_.crafting->resources()) {
                if (r.category == ResourceCategory::organic) organics.push_back(r.id);
            }
        }
        if (!organics.empty()) {
            const std::string& type = organics[size_t(random_unit() * double(organics.size())) % organics.size()];
            const struct { std::string name; } r{config_.crafting->type_label(type)};
            const int tier = tier_in("foraging");
            Job j;
            j.kind = JobKind::harvest;
            j.profession = "foraging";
            j.item = type;
            j.needed = double(15 + 10 * tier);
            j.target_name = t.name;
            j.waypoint = t.position;
            j.radius = t.radius + 2;
            j.tier = tier;
            j.quest.title = std::format("Harvest: {}", r.name);
            j.quest.summary = std::format("Harvest {} {} (what you harvest from now on counts) and bring it to {}.",
                                          int(j.needed), r.name, t.name);
            j.quest.steps = {step(QuestStepKind::event, std::format("Harvest {} {}", int(j.needed), r.name), std::nullopt, 0,
                                  int(j.needed)),
                             step(QuestStepKind::go_to, std::format("Bring the {} to {}", r.name, t.name), j.waypoint, j.radius)};
            j.quest.reward.credits = job_reward(j.kind, tier, 0);
            // (3x what harvesting that many bodies pays: bodies of the
            // Forager's level in the band, at their yield (harvest_remains);
            // docs/XP_BALANCE.md, Foraging. 1,440 + 640 a tier until 2026-12-22.)
            const int body_level = mission_at("foraging");
            const double per_body = double(std::max(3, 4 + std::max(1, specialist_level(client, "foraging")) / 12));
            const double bodies = std::ceil(j.needed / per_body);
            j.quest.reward.experience =
                int64_t(std::llround(3.0 * bodies * (60.0 + 0.15 * double(level_unit_xp(body_level)))));
            offer(std::move(j), body_level);
        }
    } else if (const FactionTerminalSide* fside = faction_terminal_side(t.kind)) {
        // Faction missions (docs/PROFESSIONS.md): for anyone the side isn't
        // hostile to (Hated), as hard as they fight. Each of the war's four
        // sides has terminals, with the same missions and pay (admin request
        // 267: the Republic's and the Separatists' too).
        const auto standing = client.reputation.find(std::string(fside->side));
        if (reputation_tier(standing == client.reputation.end() ? 0 : standing->second) == RepTier::hated) {
            client.offer_note = std::format("The {} won't deal with you.", fside->name);
            return;
        }
        const int tier = std::clamp(1 + level / 25, 1, 5);
        const int orders_level = mission_level(level);
        if (const auto spot = bounty_spot(at)) {
            Job j;
            j.kind = JobKind::faction_destroy;
            j.item = t.kind;
            j.target_name = std::string(fside->target);
            j.waypoint = *spot;
            j.tier = tier;
            j.guards = 2 + tier / 2;
            j.quest.title = std::format("{} Orders: {}", fside->adjective, fside->destroy);
            j.quest.summary = std::format("Destroy {} at the waypoint: {} troopers, tier {}.", j.target_name,
                                          j.guards + 1, tier);
            j.quest.steps = {step(QuestStepKind::kill, "Destroy " + j.target_name, *spot, 30, j.guards + 1)};
            j.quest.steps[0].target = j.target_name;
            j.quest.reward.credits = job_reward(j.kind, tier, flat_distance(*spot, at));
            j.quest.reward.experience = units_xp(0.25 * double(j.guards + 1), orders_level);  // (a quarter of the squad's)
            offer(std::move(j), orders_level);
        }
        if (const auto spot = bounty_spot(at)) {
            Job j;
            j.kind = JobKind::faction_recon;
            j.item = t.kind;
            j.target_name = "the site";
            j.waypoint = *spot;
            j.radius = 15;
            j.needed = 10;
            j.tier = tier;
            j.quest.title = std::format("{} Orders: Recon", fside->adjective);
            j.quest.summary = "Reach the site at the waypoint and hold it for 10 seconds.";
            j.quest.steps = {step(QuestStepKind::event, "Hold the site (seconds)", *spot, j.radius, int(j.needed))};
            j.quest.reward.credits = job_reward(j.kind, tier, flat_distance(*spot, at));
            j.quest.reward.experience = units_xp(2.5, orders_level);  // (two minutes' grinding)
            offer(std::move(j), orders_level);
        }
        // Orders to the same side's terminal in another town.
        std::vector<const net::MissionTerminal*> others;
        for (const net::MissionTerminal& o : mission_terminals_) {
            // (Another town: Bestine's two were a dispatch within one, docs/XP_BALANCE.md.)
            if (&o != &t && o.kind == t.kind && flat_distance(o.position, t.position) >= faction_dispatch_distance &&
                (offered_in == nullptr || town_at(o.position) != offered_in)) {
                others.push_back(&o);
            }
        }
        if (!others.empty()) {
            const net::MissionTerminal& o = *others[size_t(random_unit() * double(others.size())) % others.size()];
            Job j;
            j.kind = JobKind::faction_dispatch;
            j.item = t.kind;
            j.target_name = o.name;
            j.waypoint = o.position;
            j.radius = o.radius + 2;
            j.tier = tier;
            const TownArea* there = town_at(o.position);
            const std::string where = o.name + (there ? " in " + there->name : std::string());
            j.quest.title = std::format("{} Orders: Dispatch", fside->adjective);
            j.quest.summary = std::format("Carry a dispatch to {}.", where);
            j.quest.steps = {step(QuestStepKind::go_to, "Carry the dispatch to " + where, j.waypoint, j.radius)};
            j.quest.reward.credits = job_reward(j.kind, tier, flat_distance(o.position, t.position));
            j.quest.reward.experience = units_xp(2.5, orders_level);  // (two minutes' grinding)
            offer(std::move(j), orders_level);
        }
    }
    if (client.job_offers.size() == before) client.offer_note = std::format("{} has no work for you right now.", t.name);
}

Job* GameServer::find_job(Client& client, std::string_view quest_id) {
    const uint64_t id = job_of_quest(quest_id);
    for (Job& j : client.jobs) {
        if (id != 0 && j.id == id) return &j;
    }
    return nullptr;
}

void GameServer::accept_job(Client& client, const std::string& quest_id) {
    const auto it = std::find_if(client.job_offers.begin(), client.job_offers.end(),
                                 [&](const Job& j) { return j.quest.id == quest_id; });
    if (it == client.job_offers.end()) return;
    const int more = wears_garb(client, "courier") ? courier_missions : 0;  // (a Courier's: docs/TAILORING.md)
    if (quest_book_ != nullptr && !quest_book_->can_accept(it->quest, client.quests, nullptr, 0, more)) {
        notify(client.entity, std::format("You can take at most {} missions at a time", max_active_missions + more));
        return;
    }
    // Only those who have the profession may take its work (it must be learned, level 1).
    if (config_.professions != nullptr && !it->profession.empty() &&
        profession_standing(*config_.professions, client.professions, it->profession).trained < 1) {
        const ProfessionDef* def = config_.professions->find(it->profession);
        notify(client.entity, std::format("That's work for a trained {}", def ? def->name : it->profession));
        return;
    }
    Job taken = *it;
    if (taken.kind == JobKind::contraband) {
        const int runs = int(std::count_if(client.jobs.begin(), client.jobs.end(),
                                           [](const Job& j) { return j.kind == JobKind::contraband; }));
        const int most = granted(client, "smuggler", "hidden_compartments") ? 2 : 1;
        if (runs >= most) {
            notify(client.entity, most == 1 ? "One package at a time (Hidden Compartments carries two)"
                                            : "Two packages at a time");
            return;
        }
    }
    if (taken.kind == JobKind::pvp_mark) {
        const Client* mark = find(taken.target_entity);
        if (mark == nullptr || !mark->spec.bounty_flag) {
            notify(client.entity, std::format("{} isn't open to bounty hunters any more", taken.target_name));
            return;
        }
    }
    // No stacking the same work (docs/XP_BALANCE.md, 4.4).
    if (taken.kind == JobKind::faction_dispatch || taken.kind == JobKind::supply_run ||
        taken.kind == JobKind::faction_recon) {
        const bool stacked = std::any_of(client.jobs.begin(), client.jobs.end(), [&](const Job& j) {
            return j.kind == taken.kind && j.planet == taken.planet &&
                   flat_distance(j.waypoint, taken.waypoint) < job_same_place;
        });
        if (stacked) {
            notify(client.entity, taken.kind == JobKind::faction_recon ? std::string("You already have a recon of that site")
                                  : taken.kind == JobKind::supply_run
                                      ? std::format("You already have a supply run to {}", taken.target_name)
                                      : std::format("You already carry a dispatch to {}", taken.target_name));
            return;
        }
    }
    // Taken at a player city's terminal, its city an Improved Job Market:
    // that much more (docs/HOUSING.md, Specializations), saved with it.
    if (client.offer_bonus > 0) {
        taken.quest.reward.credits = int64_t(std::llround(double(taken.quest.reward.credits) * (1.0 + client.offer_bonus)));
    }
    spawn_job_targets(client, taken);
    client.job_offers.erase(it);
    for (Client::JobWindow& w : client.job_windows) {
        std::erase_if(w.jobs, [&](const Job& j) { return j.quest.id == quest_id; });
    }
    std::erase(client.offers, quest_id);
    client.quests.push_back({taken.quest.id, 0, 0, false, 0});
    notify(client.entity, std::format("{}: {}", taken.quest.title, taken.quest.steps.front().text));
    client.jobs.push_back(std::move(taken));
    ++client.quest_rev;
    client.quest_sync_tick = 0;
    quest_event(client, "mission", terminal_kind_of(client.offer_source));
}

void GameServer::spawn_job_targets(Client& client, Job& job) {
    // (Restored, bug report 199: of a squad or a wreck's guards, only those
    // not down yet; a mark's gang and a quarry come back whole.)
    const int before = job.fallen_before;
    std::vector<uint32_t> spawned;
    if (job.kind == JobKind::track) {
        // The quarry, somewhere within 100 m of the waypoint.
        const double angle = random_unit() * 2 * std::numbers::pi;
        const double dist = random_unit() * 80.0;
        Vec3 at = world_.clamp(job.waypoint + Vec3{std::cos(angle) * dist, 0, std::sin(angle) * dist});
        at.y = world_.terrain().height_at(at.x, at.z);
        // Of its bare name ("Nightstalker"), which the job keeps; only its
        // step names the kind it spawned as (bug report 325: the job kept the
        // spawned name, so each respawn, at every relog or restart, added
        // another " the <kind>" to it).
        job.target_name = quarry_base_name(job.target_name);
        uint32_t quarry = on_spawn_quarry ? on_spawn_quarry(job.target_name, at, job.quest.level) : 0;
        if (quarry == 0) {
            NpcCombatSpec spec;
            spec.actor_kind = 2;
            spec.max_health = 150 * (2.0 + 0.5 * job.tier);
            quarry = add_combat_npc(job.target_name, at, 0, 0, spec);
        }
        if (const Npc* n = find_npc(quarry)) {
            job.quest.steps[0].target = n->name;
            job.quest.steps[0].text = "Track down and kill " + n->name;
        }
        job.target_entity = quarry;
        spawned = {quarry};
    } else if (job.kind == JobKind::salvage_site && job.step == 0) {
        // The wreck's guards, about it (a bounty gang's wits).
        const Vec3 camp = job.waypoint + Vec3{5, 0, 3};
        const int guards = std::max(0, job.guards - before);
        if (on_spawn_mark) spawned = on_spawn_mark(job.target_name, camp, job.tier, guards);
        if (spawned.empty()) {
            NpcCombatSpec spec;
            spec.actor_kind = 3;
            for (int g = 0; g <= guards; ++g) {
                spec.max_health = 220 + 30 * job.tier;
                const Vec3 at = camp + Vec3{4.0 * std::cos(g * 2.1), 0, 4.0 * std::sin(g * 2.1)};
                spawned.push_back(add_combat_npc(g == 0 ? job.target_name : "Scavenger", at, 0, 0, spec));
            }
        }
        job.target_entity = spawned.front();
        job.quest.steps[0].count = before + int(spawned.size());
    } else if (job.kind == JobKind::faction_destroy) {
        // The other side's troopers (of its war: Republic and Separatists,
        // Empire and Rebellion), where it said.
        const FactionTerminalSide* fside = faction_terminal_side(job.item);
        if (fside == nullptr) fside = &faction_terminal_sides[1];  // (as a Rebel terminal's)
        const std::string enemy(fside->enemy);
        const int guards = std::max(0, job.guards - before);
        if (on_spawn_squad) spawned = on_spawn_squad(enemy, job.waypoint, job.tier, guards);
        if (spawned.empty()) {
            NpcCombatSpec spec;
            spec.actor_kind = 3;
            for (int g = 0; g <= guards; ++g) {
                spec.max_health = 240 + 40 * job.tier;
                const Vec3 at = job.waypoint + Vec3{4.0 * std::cos(g * 2.1), 0, 4.0 * std::sin(g * 2.1)};
                spawned.push_back(add_combat_npc(std::string(fside->trooper), at, 0, 0, spec));
            }
        }
        job.target_entity = spawned.front();
        job.quest.steps[0].count = before + int(spawned.size());
    } else if (job.kind == JobKind::npc_mark) {
        // Its outlaw and gang, where it said (the hub's population gives them wits).
        if (on_spawn_mark) spawned = on_spawn_mark(job.target_name, job.waypoint, job.tier, job.guards);
        if (spawned.empty()) {
            NpcCombatSpec spec;
            spec.actor_kind = 3;
            for (int g = 0; g <= job.guards; ++g) {
                spec.max_health = g == 0 ? 220 * (1.5 + 0.25 * job.tier) : 220;
                const Vec3 at = g == 0 ? job.waypoint : job.waypoint + Vec3{4.0 * std::cos(g * 2.1), 0, 4.0 * std::sin(g * 2.1)};
                spawned.push_back(add_combat_npc(g == 0 ? job.target_name : "Outlaw", at, 0, 0, spec));
            }
        }
        job.target_entity = spawned.front();
    }
    if (spawned.empty()) return;
    // What it spawned fights at the mission's level, the taker's combat level when offered.
    for (const uint32_t e : spawned) set_npc_level(e, job.quest.level);
    bounty_marks_.push_back({client.entity, job.id, std::move(spawned)});
}

std::string GameServer::job_planet() const {
    return normalize_planet(config_.planet);
}

bool GameServer::job_here(const Job& job) const {
    if (config_.instance) return false;  // (an instance's: no terminal's places)
    if (job.planet.empty()) return true;
    const std::string here = job_planet();
    return here.empty() || here == job.planet;
}

// Bug report 199: a profession terminal's jobs were kept only while their
// taker stayed on the server, so going to a queued battle (the player leaves
// the hub, and joins it again after), relogging or a restart dropped every
// one without a word. They're saved with the character now, and taken up
// again here: each with a new id, its progress as it was, and what it put
// in the world spawned again (a mark's gang, a quarry, a squad's or a
// wreck's guards still standing). A player's bounty whose mark isn't here
// any more fails, as it would have had they stayed, and says so. Jobs from
// another planet's terminal wait in the journal until their taker's there.
void GameServer::restore_jobs(Client& client) {
    if (store_ == nullptr || client.character == 0 || conquest_ || client.jobs_loaded) return;
    // (One being sent on to the planet they're saved on: taken up there.)
    if (!config_.planet.empty() && client.location != config_.planet) return;
    std::string text;
    try {
        text = store_->get_extra(client.character, std::string(job_extra));
    } catch (const std::exception& error) {
        // (Not loaded: not saved either, so what's stored stays.)
        say(std::format("job load error for {}: {}", client.name, error.what()));
        return;
    }
    client.jobs_loaded = true;
    client.saved_jobs = text;
    if (text.empty()) return;
    std::vector<Job> saved = parse_jobs(text);
    std::vector<std::pair<uint64_t, std::string>> lost;  // (job, why)
    for (Job& j : saved) {
        j.id = next_job_++;
        j.quest.id = job_quest_id(j.id);
        j.target_entity = 0;
        j.fallen_before = 0;
        if (j.kind == JobKind::track) {
            // Its quarry's bare name again, one saved grown by respawns
            // included (bug report 325: "Nightstalker the Bull Ronto the Canyon
            // Krayt Dragon ..."); its step names its kind once it's spawned.
            j.target_name = quarry_base_name(j.target_name);
            j.quest.title = std::format("Hunt: {}", j.target_name);
            if (!j.quest.steps.empty()) {
                j.quest.steps[0].target = j.target_name;
                j.quest.steps[0].text = "Track down and kill " + j.target_name;
            }
        }
        if (j.kind == JobKind::gig) {
            // One saved before bug report 329 asks for the audience it no longer needs.
            constexpr std::string_view asked = "for three minutes to two or more listeners still building their "
                                               "Inspiration (more pay more).";
            if (const size_t at = j.quest.summary.find(asked); at != std::string::npos) {
                j.quest.summary.replace(at, asked.size(), std::format("for three minutes. {}", gig_audience_text));
            }
        }
        if (job_here(j)) {
            switch (j.kind) {
            case JobKind::pvp_mark:
                // The mark, if they're here and still open to it.
                for (const Client& other : clients_) {
                    if (&other != &client && other.name == j.target_name && other.spec.bounty_flag) j.target_entity = other.entity;
                }
                if (j.target_entity == 0) lost.emplace_back(j.id, "the mark is gone");
                break;
            case JobKind::salvage_site:
            case JobKind::faction_destroy:
                if (j.step == 0 && !j.quest.steps.empty()) {
                    j.fallen_before = std::clamp(int(j.progress), 0, std::max(0, j.quest.steps[0].count - 1));
                }
                spawn_job_targets(client, j);
                break;
            case JobKind::npc_mark:
            case JobKind::track:
                spawn_job_targets(client, j);
                break;
            case JobKind::contraband:
                j.ambushed = false;  // (its pirates were gone with their runner: they wait again)
                break;
            default:
                break;
            }
        }
        client.quests.push_back({j.quest.id, 0, 0, false, 0});
        client.jobs.push_back(std::move(j));
    }
    for (const auto& [id, why] : lost) fail_job(client, id, why);
    ++client.quest_rev;
    client.quest_sync_tick = 0;
    say(std::format("{}'s {} terminal job(s) restored", client.name, client.jobs.size()));
}

void GameServer::save_jobs(const Client& client) const {
    if (store_ == nullptr || client.character == 0 || conquest_ || !client.jobs_loaded) return;
    const std::string text = format_jobs(client.jobs);
    if (text == client.saved_jobs) return;
    try {
        store_->set_extra(client.character, std::string(job_extra), text);
        client.saved_jobs = text;
    } catch (const std::exception& error) {
        say(std::format("job save error for {}: {}", client.name, error.what()));
    }
}

void GameServer::end_job(Client& client, uint64_t id) {
    std::erase_if(client.jobs, [&](const Job& j) { return j.id == id; });
    const std::string quest_id = job_quest_id(id);
    std::erase_if(client.quests, [&](const QuestProgress& p) { return p.id == quest_id; });
    ++client.quest_rev;
    client.quest_sync_tick = 0;
}

void GameServer::fail_job(Client& client, uint64_t id, std::string_view why) {
    for (const Job& j : client.jobs) {
        if (j.id == id) notify(client.entity, std::format("Mission failed: {} ({})", j.quest.title, why));
    }
    end_job(client, id);
}

void GameServer::abandon_job(Client& client, uint64_t id) {
    for (const Job& j : client.jobs) {
        if (j.id == id) notify(client.entity, "Mission abandoned: " + j.quest.title);
    }
    end_job(client, id);
}

void GameServer::use_job_object(Client& client, Job& job, int index) {
    // A wreck mission's wreck: at it, its guards down, a licensed salvager.
    if (job.kind != JobKind::salvage_site || index != 0 || client.life != Life::alive || conquest_ || !job_here(job)) return;
    if (job.step < 1) {
        notify(client.entity, "Deal with the wreck's guards first");
        return;
    }
    if (flat_distance(client.state.position, job.waypoint) > job.radius) {
        notify(client.entity, "Get to the wreck first");
        return;
    }
    if (config_.professions == nullptr || !licensed(*config_.professions, client.professions, "salvaging")) {
        notify(client.entity, "Salvaging a wreck takes a Salvaging licence");
        return;
    }
    if (!client.spec.channel.empty()) {
        // (Said, not silent: bug report 193.)
        notify(client.entity, client.spec.channel == wreck_channel ? "Salvaging the wreck: hold still"
                                                                   : "Finish what you're doing first");
        return;
    }
    client.spec.channel = std::string(wreck_channel);
    show_action(client, "salvage_wreck", 0, client.state.position);
    client.spec.channel_target = uint32_t(job.id);
    client.spec.channel_remaining = granted(client, "salvaging", "wreck_diver") ? wreck_salvage_time / 2 : wreck_salvage_time;
    client.spec.channel_from = client.state.position;
    notify(client.entity, "Salvaging the wreck: hold still");
    ++client.spec.revision;
    client.spec.sync_tick = 0;
}

void GameServer::finish_wreck(Client& client, uint64_t job_id) {
    Job* j = nullptr;
    for (Job& k : client.jobs) {
        if (k.kind == JobKind::salvage_site && uint32_t(k.id) == uint32_t(job_id)) j = &k;
    }
    if (j == nullptr || config_.crafting == nullptr) return;
    // Fasteners, electronics and plates, a lot of them (docs/MATERIALS.md):
    // more and better the harder the wreck (a Wreck Diver's 30% more).
    double amount = double(gathered_amount(client, "salvaging", 14 + 8 * j->tier));
    if (granted(client, "salvaging", "wreck_diver")) amount *= 1.3;
    std::string summary;
    const CraftingBook& book = *config_.crafting;
    const int quality = std::clamp(300 + 100 * j->tier, 300, 800);
    const auto give = [&](const ResourceDef* r, double n) {
        if (r == nullptr) return;
        const int64_t got = std::max<int64_t>(1, int64_t(std::llround(n)));
        add_material(client.materials, r->id, got);
        summary += std::format("{}{}x {}", summary.empty() ? "" : ", ", got, r->name);
    };
    if (book.find_component("metal_fasteners") != nullptr) {
        give(book.find_resource(component_batch_id("metal_fasteners", quality)), amount / 2);
        give(book.find_resource(component_batch_id("electronics_module", quality)), amount / 4);
        give(book.find_resource(component_batch_id("armor_plate", quality)), amount / 8);
    } else {
        bool first = true;  // (a book without components: the old salvage resources)
        for (const ResourceDef& r : book.resources()) {
            if (r.category != ResourceCategory::component) continue;
            give(&r, first ? amount : amount / 2);
            first = false;
        }
    }
    save_materials(client);
    ++client.crafting_rev;
    client.crafting_sync_tick = 0;
    notify(client.entity, "Salvaged the wreck: " + summary);
    salvage_treasure(client);
    j->progress = 1;  // (update_jobs pays it)
}

void GameServer::earn_faction_standing(Client& client, const std::string& faction, int64_t points, int64_t reputation) {
    const std::string side = normalize_faction(faction);
    if (side.empty() || side == "neutral" || points <= 0) return;
    client.faction_points += int64_t(std::llround(double(points) * client.stats.faction_gain));
    const int64_t rep = reputation >= 0 ? reputation : points;
    client.reputation[side] = clamp_reputation(client.reputation[side] + rep);
    if (const std::string enemy = opposing_faction(side); !enemy.empty()) {
        client.reputation[enemy] = clamp_reputation(client.reputation[enemy] - rep / 2);
    }
    save_economy(client);
    if (store_ != nullptr && client.character != 0) store_->save_reputation(client.character, client.reputation);
    ++client.inventory_rev;
    client.last_sync_tick = 0;
}

// Whether an item counts toward a crafting order or a supply run: its item,
// held (not in a loadout), at the order's Mk and grade or better, and made by
// whoever's doing it, with their character's stamp ("crafter"), not bought,
// looted or another's (docs/XP_BALANCE.md, Part 6). Ammunition carries no
// stamp (a stack takes any of its item), so any counts.
bool GameServer::order_counts(const Client& client, const Job& j, const ItemInstance& inst) const {
    if (inst.def_id != j.item || clamp_mark(inst.mark) < j.min_mark || int(inst.grade) < j.min_grade ||
        item_in_any_loadout(client, inst.id)) {
        return false;
    }
    const std::string crafter = item_json_field(inst.color_json, "crafter");
    if (!crafter.empty()) return crafter == std::to_string(client.character);
    const ItemDef* def = config_.catalog != nullptr ? config_.catalog->find(inst.def_id) : nullptr;
    return def != nullptr && def->kind == ItemKind::ammo;
}

// The nearest of a planet's crafting stations that makes a profession's
// schematics (station_makes), one `closed` (a city battle's) passed over: its
// index, or -1 for none (admin request 315: an order's making leads there).
static int nearest_station(const std::vector<net::Workbench>& benches, std::string_view profession, Vec3 from,
                           const std::function<bool(Vec3)>& closed) {
    int best = -1;
    double nearest = 1e300;
    for (size_t i = 0; i < benches.size(); ++i) {
        const net::Workbench& w = benches[i];
        if (!station_makes(w.kind, profession) || closed(w.position)) continue;
        if (const double d = flat_distance(w.position, from); d < nearest) {
            nearest = d;
            best = int(i);
        }
    }
    return best;
}

// A finished job's pay: its credits (with the perks that add to them), its
// profession's experience (a faction's orders: standing and the loadout's),
// and its town's reputation. What it asked for is handed over.
// A job's source in the experience ledger: its kind.
static const char* job_ledger_source(JobKind kind) {
    switch (kind) {
    case JobKind::npc_mark: return "mission_bounty";
    case JobKind::pvp_mark: return "mission_player_mark";
    case JobKind::contraband: return "mission_contraband";
    case JobKind::track: return "mission_track";
    case JobKind::gig: return "mission_gig";
    case JobKind::craft_order: return "mission_craft_order";
    case JobKind::survey: return "mission_survey";
    case JobKind::faction_destroy: return "mission_faction_destroy";
    case JobKind::faction_recon: return "mission_faction_recon";
    case JobKind::faction_dispatch: return "mission_faction_dispatch";
    case JobKind::harvest: return "mission_harvest";
    case JobKind::salvage_site: return "mission_salvage_site";
    case JobKind::supply_run: return "mission_supply_run";
    }
    return "mission";
}

void GameServer::pay_job(Client& client, Job& j) {
    const XpSource xp_from(*this, job_ledger_source(j.kind));
    int64_t reward = j.quest.reward.credits;
    int64_t xp = j.quest.reward.experience;
    // A gig by its audience (docs/XP_BALANCE.md, Entertainer).
    if (j.kind == JobKind::gig) {
        xp = int64_t(std::llround(double(xp) * (j.listeners > 0 ? std::min(gig_most_x, 1.0 + gig_listener_share * double(j.listeners))
                                                                 : gig_alone_share)));
    }
    bool floored = false;  // (a repeat's floor, which the level gap doesn't cut again: 4.2)
    switch (j.kind) {
    case JobKind::contraband:
        if (granted(client, "smuggler", "smooth_talker")) reward += reward / 2;
        break;
    case JobKind::gig:
        if (granted(client, "entertainer", "encore")) reward += reward / 2;
        break;
    case JobKind::craft_order:
    case JobKind::supply_run:
    case JobKind::survey:
    case JobKind::harvest:
    case JobKind::salvage_site:
        reward = order_pay(client, j.profession, reward);  // an artisan's order_pay perks
        break;
    case JobKind::pvp_mark: {
        // The base and the full experience once a day for the same mark, once
        // they've been open to hunters a while (pvp_mark_repeat); what players
        // put up on them, as it stands now, always: paid out, and gone.
        const Client* marked = find(j.target_entity);
        const uint64_t mark_id = marked != nullptr ? marked->character : 0;
        const int64_t wall = wall_now();
        std::map<std::pair<uint64_t, uint64_t>, int64_t>& collected = bazaar_home().pvp_collected_;
        const auto last = collected.find({client.character, mark_id});
        const bool again = last != collected.end() && wall - last->second < pvp_mark_repeat;
        const bool lately = marked != nullptr && wall - marked->bounty_flag_since < config_.bounty_opt_in_seconds;
        if (!again && !lately) {
            collected[{client.character, mark_id}] = wall;
        } else {
            xp = xp_floor(xp);
            floored = true;
            notify(client.entity, again ? std::format("You collected on {} less than a day ago: only what was posted", j.target_name)
                                        : std::format("{} opened to hunters too lately: only what was posted", j.target_name));
        }
        reward = (again || lately ? 0 : pvp_bounty_base) + posted_on(j.target_name);
        std::vector<PostedBounty> paid;
        std::erase_if(posted_, [&](const PostedBounty& b) {
            if (b.target != j.target_name) return false;
            paid.push_back(b);
            return true;
        });
        if (!paid.empty()) save_posted_bounties();
        for (const PostedBounty& b : paid) {
            for (Client& c : clients_) {
                if (c.character == b.poster) notify(c.entity, std::format("{} collected your bounty on {}", client.name, b.target));
            }
        }
        if (Client* mark = find(j.target_entity)) notify(mark->entity, std::format("{} collected the bounty on you", client.name));
        break;
    }
    default:
        break;
    }
    if ((j.kind == JobKind::npc_mark || j.kind == JobKind::pvp_mark || j.kind == JobKind::track) &&
        granted(client, "bounty_hunter", "collector")) {  // Collector: half again
        reward += reward / 2;
        xp += xp / 2;
    }
    if ((j.kind == JobKind::craft_order || j.kind == JobKind::supply_run) && store_ != nullptr) {
        // The order's items handed over (a stack only in part, if that's enough).
        int left = int(j.needed);
        for (const ItemInstance& inst : std::vector<ItemInstance>(client.items)) {
            if (left <= 0) break;
            if (!order_counts(client, j, inst)) continue;
            const int q = std::max(1, inst.quantity);
            if (q > left) {
                store_->update_item_quantity(inst.id, q - left);
                left = 0;
            } else {
                store_->remove_item(inst.id);
                left -= q;
            }
        }
        client.items = store_->list_items(client.character);
        ++client.inventory_rev;
        client.last_sync_tick = 0;
    }
    if (j.kind == JobKind::harvest) {
        take_of_type(client, j.item, int64_t(j.needed));  // handed over
        save_materials(client);
        ++client.crafting_rev;
        client.crafting_sync_tick = 0;
    }
    client.credits += reward;
    save_economy(client);
    // The level gap at the mission's level (docs/XP_BALANCE.md 4.2), for the
    // jobs sized by what they send you to defeat; gigs, orders, supply runs,
    // surveys and harvests by their own (none yet).
    const bool fights = j.kind == JobKind::npc_mark || j.kind == JobKind::pvp_mark || j.kind == JobKind::contraband ||
                        j.kind == JobKind::track || j.kind == JobKind::salvage_site;
    const int gap_level = fights && !floored ? j.quest.level : 0;
    std::string paid = std::format("+{} Cr", reward);
    if (j.profession.empty()) {
        // A faction mission's: standing with its side, and experience to the
        // loadout's professions (a quest's way).
        earn_faction_standing(client, j.item, faction_mission_points * std::max(1, j.tier));
        client.experience += xp;
        // (Half each to weapon and armor, 4.4; the line quotes what they got: bug report 226.)
        const int64_t got = route_xp(client, xp, false, j.quest.level);
        save_economy(client);
        if (got > 0) paid += std::format(", +{} XP", got);
        const FactionTerminalSide* side = faction_terminal_side(j.item);
        paid += std::format(", {} standing", side ? side->adjective : std::string_view(j.item));
    } else {
        const int64_t got = earn_specialist_xp(client, j.profession, xp, gap_level);
        const ProfessionDef* def = config_.professions ? config_.professions->find(j.profession) : nullptr;
        if (got > 0) paid += std::format(", +{} {} XP", got, def ? def->name : j.profession);
    }
    for (const TownArea& town : towns_) {
        if (town.id == j.town) earn_town_reputation(client, town, job_town_reputation);
    }
    notify(client.entity, std::format("Mission complete: {} ({})", j.quest.title, paid));
    say(std::format("{} completed {}", client.name, j.quest.title));
}

void GameServer::update_jobs(Client& client) {
    const ProfessionBook* professions = config_.professions;
    bool changed = false;
    // How many of a job's spawned NPCs are down (by anyone's hand), of how
    // many (with those already down when it was restored: Job::fallen_before).
    const auto down = [&](const Job& j) {
        int fallen = 0, all = 0;
        for (const BountyMark& m : bounty_marks_) {
            if (m.job != j.id || m.hunter != client.entity) continue;
            for (const uint32_t e : m.entities) {
                const Npc* n = find_npc(e);
                ++all;
                fallen += n == nullptr || n->life != Life::alive ? 1 : 0;
            }
        }
        if (all == 0) return std::pair{j.fallen_before, 0};  // (none out: never done by it)
        return std::pair{fallen + j.fallen_before, all + j.fallen_before};
    };
    const auto set = [&](Job& j, int step, double progress) {
        if (step != j.step) {
            j.step = step;
            changed = true;
            if (size_t(step) < j.quest.steps.size()) notify(client.entity, j.quest.title + ": " + j.quest.steps[size_t(step)].text);
        }
        if (int(progress) != int(j.progress)) changed = true;
        j.progress = progress;
    };
    std::vector<std::pair<uint64_t, std::string>> failed;  // (job, why)
    std::vector<uint64_t> done_ids;
    for (Job& j : client.jobs) {
        if (!job_here(j)) continue;  // (another planet's: it waits for them there)
        bool done = false;
        std::string why;
        const bool alive = client.life == Life::alive;
        const bool there = flat_distance(client.state.position, j.waypoint) <= j.radius;
        switch (j.kind) {
        case JobKind::contraband: {
            const double near = flat_distance(client.state.position, j.waypoint);
            // Near the drop, pirates lie in wait (not for Hidden Compartments).
            if (!j.ambushed && near <= 120 && alive) {
                j.ambushed = true;
                if (!granted(client, "smuggler", "hidden_compartments")) {
                    const int tier = std::clamp(1 + specialist_level(client, "smuggler") / 25, 1, 5);
                    const std::string boss = "Pirate " + bounty_mark_name(random_unit(), random_unit());
                    std::vector<uint32_t> gang;
                    if (on_spawn_mark) gang = on_spawn_mark(boss, j.waypoint, tier, 2);
                    if (gang.empty()) {
                        NpcCombatSpec spec_npc;
                        spec_npc.actor_kind = 3;
                        spec_npc.max_health = 220;
                        for (int g = 0; g < 3; ++g) {
                            gang.push_back(add_combat_npc(g == 0 ? boss : "Pirate",
                                                          j.waypoint + Vec3{4.0 * std::cos(g * 2.1), 0, 4.0 * std::sin(g * 2.1)},
                                                          0, 0, spec_npc));
                        }
                    }
                    for (const uint32_t e : gang) set_npc_level(e, j.quest.level);  // (the run's level)
                    bounty_marks_.push_back({client.entity, j.id, std::move(gang)});
                    notify(client.entity, "Pirates wait at the drop");
                }
            }
            done = near <= j.radius && alive;
            break;
        }
        case JobKind::gig:
            done = j.progress >= j.needed;  // (counted by the performance pulse)
            break;
        case JobKind::survey:
            done = j.progress >= j.needed - 1e-9 && alive;  // (finish_extraction's)
            break;
        case JobKind::salvage_site:
            if (j.step == 0) {
                const auto [fallen, all] = down(j);
                if (all > 0 && fallen >= all) {
                    set(j, 1, 0);
                } else {
                    set(j, 0, fallen);
                }
            } else {
                done = j.progress >= 1;  // (finish_wreck's)
            }
            break;
        case JobKind::harvest:
            // Harvested since (harvest_remains counts it), then brought here, still held.
            if (j.step == 0) {
                if (j.progress >= j.needed - 1e-9) set(j, 1, j.progress);
            } else {
                const int64_t held = held_of_type(client, j.item);
                done = held >= int64_t(j.needed) && alive && there;
                if (there && alive && held < int64_t(j.needed) && tick_ % 150 == client.entity % 150) {
                    notify(client.entity, std::format("{}: you need {} on you", j.quest.title, int(j.needed)));
                }
            }
            break;
        case JobKind::faction_destroy: {
            // Every trooper of its squad down (by anyone's hand).
            const auto [fallen, all] = down(j);
            set(j, 0, fallen);
            done = all > 0 && fallen >= all;
            break;
        }
        case JobKind::faction_recon:
            // Held: ten seconds within its radius, alive (this runs every tenth tick).
            if (alive && there) set(j, 0, std::min(j.needed, j.progress + 10.0 / std::max(1.0, config_.tick_rate)));
            done = j.progress >= j.needed - 1e-9;
            break;
        case JobKind::faction_dispatch:
            done = alive && there;
            break;
        case JobKind::craft_order:
        case JobKind::supply_run: {
            // How many of its item are held (not in a loadout; its Mk and grade
            // or better; made by them: order_counts); handed in at the terminal
            // (a supply run's: the far one). Made first, then brought (admin
            // request 315): once they hold them all, made ones already on them
            // included, the last step's the bringing. One saved before then
            // has the bringing alone.
            int have = 0;
            for (const ItemInstance& inst : client.items) {
                if (order_counts(client, j, inst)) have += std::max(1, inst.quantity);
            }
            const int bring = std::max(0, int(j.quest.steps.size()) - 1);
            const int on = j.step >= bring || have >= int(j.needed) ? bring : j.step;
            set(j, on, std::min(double(have), j.needed));
            if (on < bring) {
                // (Its waypoint, the nearest station that makes it, follows them.)
                const int at = nearest_station(workbenches_, j.profession, client.state.position,
                                               [&](Vec3 p) { return war_zone(p); });
                if (at != j.station) {
                    j.station = at;
                    changed = true;
                }
            }
            done = on == bring && have >= int(j.needed) && alive && there;
            break;
        }
        case JobKind::track: {
            // Done by the kill (specialist_kill); asleep out of sight it's still there.
            const Npc* n = find_npc(j.target_entity);
            if (n == nullptr || n->life != Life::alive) why = "someone else got to it";
            break;
        }
        case JobKind::npc_mark:
        case JobKind::pvp_mark: {
            const bool gone = j.kind == JobKind::pvp_mark
                                  ? find(j.target_entity) == nullptr
                                  : (find_npc(j.target_entity) == nullptr || find_npc(j.target_entity)->life != Life::alive);
            if (gone) why = "the mark is gone";
            break;
        }
        }
        // Only those who have the profession may profit (it must be learned, level 1).
        if (done && professions != nullptr && !j.profession.empty() &&
            profession_standing(*professions, client.professions, j.profession).trained < 1) {
            done = false;
            const ProfessionDef* def = professions->find(j.profession);
            why = std::format("you aren't a trained {}", def ? def->name : j.profession);
        }
        if (done) {
            done_ids.push_back(j.id);
        } else if (!why.empty()) {
            failed.emplace_back(j.id, why);
        }
    }
    for (const uint64_t id : done_ids) {
        const auto it = std::find_if(client.jobs.begin(), client.jobs.end(), [&](const Job& j) { return j.id == id; });
        if (it == client.jobs.end()) continue;
        pay_job(client, *it);
        end_job(client, id);
    }
    for (const auto& [id, why] : failed) fail_job(client, id, why);
    if (changed) {
        ++client.quest_rev;
        client.quest_sync_tick = 0;
    }
}

// A job as the quest log shows it (`taken`: from the journal, on its step;
// else as offered). Its kill step's targets are the very NPCs it spawned.
net::QuestInfo GameServer::describe_job(const Client& client, const Job& j, bool taken) const {
    QuestProgress p{j.quest.id, j.step, 0, false, 0};
    const QuestStep* step = size_t(j.step) < j.quest.steps.size() ? &j.quest.steps[size_t(j.step)] : nullptr;
    if (step != nullptr && step->kind != QuestStepKind::use) {
        p.count = j.kind == JobKind::survey ? (j.progress >= j.needed - 1e-9 ? 1 : 0) : int(j.progress);
    }
    net::QuestInfo info = describe_quest(client, j.quest, taken ? &p : nullptr);
    if (!job_here(j)) {
        // Another planet's (or out of an instance): it says where, and has
        // no waypoint, objects or targets here.
        const std::string where = j.planet.empty() ? std::string()
                                  : quest_book_ != nullptr ? quest_book_->place_name(j.planet)
                                                           : j.planet;
        if (!info.steps.empty() && !where.empty()) info.steps.back() += " (" + where + ")";
        info.has_waypoint = false;
        info.objects.clear();
        info.targets.clear();
        info.area_radius = 0;
        info.course.clear();
        return info;
    }
    if (j.kind == JobKind::pvp_mark) info.bounty_target = j.target_name;
    // An order's making: the nearest crafting station that makes its
    // profession's (admin request 315; one shut for a city battle passed over).
    if ((j.kind == JobKind::craft_order || j.kind == JobKind::supply_run) && step != nullptr &&
        size_t(j.step) + 1 < j.quest.steps.size() && !step->where) {
        const int at = nearest_station(workbenches_, j.profession, client.state.position,
                                       [&](Vec3 p) { return war_zone(p); });
        if (at >= 0) {
            info.has_waypoint = true;
            info.waypoint = workbenches_[size_t(at)].position;
        }
    }
    // A gig's: who it's played for (bug reports 114 and 115: a person there
    // turns to watch and applauds while the player performs).
    if (j.kind == JobKind::gig && !j.target_name.empty()) {
        info.targets = {j.target_name};
        info.area_radius = float(j.radius);
    }
    if (step == nullptr || step->kind != QuestStepKind::kill) return info;
    info.targets.clear();
    if (taken) {
        for (const BountyMark& m : bounty_marks_) {
            if (m.job != j.id || m.hunter != client.entity) continue;
            for (const uint32_t e : m.entities) {
                const Npc* n = find_npc(e);
                if (n != nullptr && n->life == Life::alive &&
                    std::find(info.targets.begin(), info.targets.end(), n->name) == info.targets.end()) {
                    info.targets.push_back(n->name);
                }
            }
        }
    }
    if (info.targets.empty() && !j.target_name.empty()) info.targets.push_back(j.target_name);
    return info;
}

// ---------------------------------------------------------------------------
// The bazaar

// The galaxy's one bazaar, kept by its first planet's server: every planet's
// reads and writes it there (each holding its own copy of the store's one
// record, the last to save would undo the others' sales and listings).
int64_t GameServer::player_sale_xp(uint64_t seller, uint64_t buyer, const ItemInstance& item, int64_t price) {
    const ItemDef* def = config_.catalog != nullptr ? config_.catalog->find(item.def_id) : nullptr;
    const int64_t counted = def != nullptr ? trade_counted_price(*def, item, price) : price;
    // (1 a credit counted since 2026-12-22, docs/XP_BALANCE.md, Merchant: 0.8 before.)
    const int64_t full = std::max<int64_t>(80, counted);
    const bool paid = bazaar_home().trade_ledger_.record(seller, buyer, item.def_id, epoch_seconds());
    return paid ? full : xp_floor(full);
}

bool GameServer::first_time(uint64_t character, const std::string& key, bool mark) {
    if (store_ == nullptr || character == 0 || key.empty()) return true;
    try {
        const std::string saved = store_->get_extra(character, "xp_firsts");
        for (size_t a = 0; a <= saved.size();) {
            const size_t b = std::min(saved.find('\n', a), saved.size());
            if (std::string_view(saved).substr(a, b - a) == key) return false;
            a = b + 1;
        }
        if (mark) store_->set_extra(character, "xp_firsts", saved.empty() ? key : saved + "\n" + key);
    } catch (const std::exception& error) {
        say(std::format("xp_firsts error: {}", error.what()));
    }
    return true;
}

GameServer& GameServer::bazaar_home() {
    if (galaxy_servers) {
        const std::vector<GameServer*> all = galaxy_servers();
        if (!all.empty() && all.front() != nullptr) return *all.front();
    }
    return *this;
}

const std::vector<BazaarListing>& GameServer::bazaar_listings() {
    GameServer& home = bazaar_home();
    home.load_bazaar();
    return home.bazaar_;
}

void GameServer::load_bazaar() {
    if (GameServer& home = bazaar_home(); &home != this) return home.load_bazaar();
    if (bazaar_loaded_) return;
    bazaar_loaded_ = true;
    if (store_ == nullptr) return;
    try {
        bazaar_ = parse_listings(store_->get_extra(0, "bazaar_listings"));
        bazaar_sales_ = parse_sales(store_->get_extra(0, "bazaar_sales"));
    } catch (const std::exception& error) {
        say(std::format("bazaar load error: {}", error.what()));
    }
    for (const BazaarListing& l : bazaar_) next_listing_ = std::max(next_listing_, l.id + 1);
    // Listings past their time go back to their sellers, as do those of a
    // retired id that's refunded (refunded at the seller's next login);
    // one that's replaced is relisted as its replacement (report 349).
    const int64_t now = epoch_seconds();
    bool expired = false;
    RetiredMigration retired;
    std::set<uint64_t> refunded;
    for (BazaarListing& l : bazaar_) {
        if (config_.catalog == nullptr) break;
        bool refund = false;
        const std::string to = retired_replacement(*config_.catalog, l.item.def_id, l.item.quantity, retired, &refund);
        if (!to.empty()) {
            l.item.def_id = to;
            expired = true;
        }
        if (refund) refunded.insert(l.id);
    }
    std::erase_if(bazaar_, [&](const BazaarListing& l) {
        if (!refunded.contains(l.id) && (now - l.listed_at < bazaar_listing_days * 86400 || posted_as_store(l))) {
            return false;
        }
        ItemInstance back = l.item;
        back.id = 0;
        back.owner_id = l.seller;
        try {
            store_->grant_item(back);
        } catch (const std::exception&) {
        }
        expired = true;
        return true;
    });
    warn_unknown_items(retired, "the Bazaar");
    if (expired) save_bazaar();
}

void GameServer::save_bazaar() {
    if (GameServer& home = bazaar_home(); &home != this) return home.save_bazaar();
    if (store_ == nullptr) return;
    try {
        store_->set_extra(0, "bazaar_listings", format_listings(bazaar_));
        store_->set_extra(0, "bazaar_sales", format_sales(bazaar_sales_));
    } catch (const std::exception& error) {
        say(std::format("bazaar save error: {}", error.what()));
    }
}

void GameServer::bazaar_action(Client& client, const net::SpecialistRequest& request) {
    const XpSource xp_from(*this, "trade");
    using R = net::SpecialistRequest;
    if (conquest_ || store_ == nullptr || client.character == 0) return;
    // (A Merchant's Bazaar Network reaches it from anywhere.)
    const net::Vendor* terminal = service_near(client, "bazaar");
    const bool network = granted(client, "merchant", "bazaar_network");
    if (terminal == nullptr && !network) {
        notify(client.entity, "You need to be at a bazaar terminal");
        return;
    }
    // A city battle's town has put its terminals away (docs/CITY_BATTLES.md).
    if (!network && war_zone(terminal->position)) {
        notify(client.entity, "The town's services are closed during the battle.");
        return;
    }
    GameServer& home = bazaar_home();
    home.load_bazaar();
    SpecialistState& spec = client.spec;
    const ProfessionBook* professions = config_.professions;
    const ProfessionStanding merchant = professions ? profession_standing(*professions, client.professions, "merchant")
                                                    : ProfessionStanding{};
    const auto item_name = [&](const ItemInstance& item) {
        if (!item.custom_name.empty()) return item.custom_name;
        const ItemDef* def = config_.catalog ? config_.catalog->find(item.def_id) : nullptr;
        return def ? def->display_name : item.def_id;
    };
    // An admin's character (docs/GM.md) asks to act as the general store
    // (its request's text has "as_store" among its comma-separated words):
    // listing in Galactic Supply's name, buying with the server's credits.
    const auto asked = [&](std::string_view word) {
        for (size_t a = 0; a <= request.text.size();) {
            const size_t b = std::min(request.text.find(',', a), request.text.size());
            if (std::string_view(request.text).substr(a, b - a) == word) return true;
            a = b + 1;
        }
        return false;
    };
    const bool as_store = client.admin && asked("as_store");
    // The general store's standing listings (the basics), with the players'.
    const std::vector<BazaarListing> store_listings =
        config_.catalog ? general_store_listings(*config_.catalog) : std::vector<BazaarListing>{};
    const auto refresh_view = [&]() {
        spec.bazaar_view.clear();
        for (const BazaarListing& l : home.bazaar_) {
            if (listing_matches(l, item_name(l.item), spec.bazaar_query)) spec.bazaar_view.push_back(l);
        }
        for (const BazaarListing& l : store_listings) {
            if (listing_matches(l, item_name(l.item), spec.bazaar_query)) spec.bazaar_view.push_back(l);
        }
        // Vendors' stock (H9), every planet's: found here, bought at the vendor.
        if (galaxy_servers) {
            for (const GameServer* g : galaxy_servers()) {
                for (BazaarListing& l : g->vendor_listings(spec.bazaar_query)) {
                    l.other_planet = g != this;
                    spec.bazaar_view.push_back(std::move(l));
                }
            }
        } else {
            for (BazaarListing& l : vendor_listings(spec.bazaar_query)) spec.bazaar_view.push_back(std::move(l));
        }
        // Cheapest first; at a price, a player's before the store's.
        std::stable_sort(spec.bazaar_view.begin(), spec.bazaar_view.end(),
                         [](const BazaarListing& a, const BazaarListing& b) { return a.price < b.price; });
        if (spec.bazaar_view.size() > 40) spec.bazaar_view.resize(40);  // (a page; SpecialistSync's)
        spec.bazaar_prices.clear();
        // A Merchant's Shop Sign: theirs first among the page's at an equal price.
        std::stable_sort(spec.bazaar_view.begin(), spec.bazaar_view.end(), [](const BazaarListing& x, const BazaarListing& y) {
            const bool xs = x.seller != 0 && !x.shop.empty(), ys = y.seller != 0 && !y.shop.empty();
            return x.price != y.price ? x.price < y.price : (xs && !ys);
        });
        // Market Analytics (a Merchant's 45): price trends for what's shown.
        if (granted(client, "merchant", "market_analytics")) {
            for (const BazaarListing& l : spec.bazaar_view) {
                if (std::none_of(spec.bazaar_prices.begin(), spec.bazaar_prices.end(),
                                 [&](const auto& p) { return p.first == l.item.def_id; })) {
                    spec.bazaar_prices.emplace_back(l.item.def_id, price_stats(home.bazaar_sales_, l.item.def_id));
                }
            }
        }
        ++spec.revision;
        spec.sync_tick = 0;
    };
    switch (request.action) {
    case R::bazaar_browse:
        spec.bazaar_query = request.text.substr(0, 64);
        refresh_view();
        return;
    case R::bazaar_list: {
        const auto it = std::find_if(client.items.begin(), client.items.end(),
                                     [&](const ItemInstance& i) { return i.id == request.item_id; });
        if (it == client.items.end()) return;
        const auto equipped = [&](uint64_t id) {
            for (const CharacterLoadout& cl : client.char_loadouts) {
                if (cl.primary_id == id || cl.sidearm_id == id || cl.secondary_id == id) return true;
                for (const auto& [slot, gid] : cl.gear_ids) if (gid == id) return true;
                for (const auto& [slot, gid] : cl.appearance_ids) if (gid == id) return true;
            }
            return item_in_ship_loadouts(client.ship_loadouts, id);
        };
        // In a loadout: listed only once the seller's confirmed it (the
        // client asks; its text "from_loadout"), and it leaves the loadouts.
        const bool in_loadout = equipped(it->id);
        if (in_loadout && !asked("from_loadout")) {
            notify(client.entity, "It's in a loadout: confirm to list it anyway");
            return;
        }
        if (it->def_id == rescue_beacon_item) {
            notify(client.entity, "Your rescue beacon isn't for sale");
            return;
        }
        if (const ItemDef* def = config_.catalog ? config_.catalog->find(it->def_id) : nullptr;
            def != nullptr && item_no_trade(*def)) {
            notify(client.entity, item_name(*it) + " is No Trade");
            return;
        }
        const int64_t price = std::clamp<int64_t>(request.amount, 1, bazaar_max_price);
        const auto mine = std::count_if(home.bazaar_.begin(), home.bazaar_.end(),
                                        [&](const BazaarListing& l) { return l.seller == client.character; });
        const int limit = bazaar_listing_limit(merchant.level) +
                          int(professions ? perk_bonus(*professions, client.professions, "merchant", "listings") : 0.0);
        if (mine >= limit && !client.admin) {  // (an admin's characters have no limit: docs/GM.md)
            notify(client.entity, std::format("You have {} listings up, all your shop slots", mine));
            return;
        }
        BazaarListing l;
        l.id = home.next_listing_++;
        l.seller = client.character;
        l.seller_name = as_store ? std::string(general_store_seller) : client.name;
        l.shop = as_store ? std::string(general_store_shop)
                          : granted(client, "merchant", "shop_sign") ? client.name + "'s Shop" : std::string();
        l.item = *it;
        l.price = price;
        l.listed_at = epoch_seconds();
        const uint64_t listed_id = it->id;
        if (!store_->remove_item(listed_id)) return;
        client.items = store_->list_items(client.character);
        if (in_loadout) {
            scrub_item_from_loadouts(client, listed_id);
            client.char_loadouts = loadout_slots(*store_, client.character);
            rebuild_client_loadouts(client);
            client.stats = stats_for(loadout_of(client), client.species, config_.base_stats);
            client.health = std::min(client.health, client.stats.max_health);
            reset_soldier_weapons(client);
        }
        ++client.inventory_rev;
        client.last_sync_tick = 0;
        home.bazaar_.push_back(std::move(l));
        home.save_bazaar();
        if (as_store) {
            say(std::format("admin {} listed {} for {} as {}", client.name, home.bazaar_.back().item.def_id, price,
                            general_store_seller));
            notify(client.entity, std::format("Listed {} for {} credits as {} (no fee, paid to you)",
                                              item_name(home.bazaar_.back().item), price, general_store_seller));
        } else {
            notify(client.entity, std::format("Listed {} for {} credits (fee on sale: {}%)", item_name(home.bazaar_.back().item),
                                              price, int(std::round(bazaar_fee_rate(merchant.level) * 100))));
        }
        refresh_view();
        quest_event(client, "bazaar", "list");
        return;
    }
    case R::bazaar_buy: {
        if (uint64_t(request.amount) >= general_store_listing_base) {
            // The general store's: never sold out, nobody paid.
            const auto sit = std::find_if(store_listings.begin(), store_listings.end(), [&](const BazaarListing& l) {
                return int64_t(l.id) == request.amount;
            });
            const ItemDef* def = sit != store_listings.end() && config_.catalog ? config_.catalog->find(sit->item.def_id)
                                                                                : nullptr;
            if (def == nullptr) {
                notify(client.entity, "That listing is gone");
                refresh_view();
                return;
            }
            // The store buying from itself, or a Game Master (an NPC vendor's
            // goods): for nothing (docs/GM.md).
            const int64_t price = as_store || client.gm ? 0 : sit->price;
            if (client.credits < price) {
                notify(client.entity, "Not enough credits");
                return;
            }
            client.credits -= price;
            save_economy(client);
            if (def->kind == ItemKind::ammo) {
                // A batch of rounds onto the stack (bug report 189), as at a
                // gear vendor: its guns firing them at once.
                sync_client_ammo(client, true);
                grant_stacked_item(client, *def, def->ammo_batch);
            } else {
                store_->grant_item({0, client.character, def->id, ItemGrade::standard, "", "{}", 1});
            }
            client.items = store_->list_items(client.character);
            ++client.inventory_rev;
            client.last_sync_tick = 0;
            const std::string bought =
                def->kind == ItemKind::ammo ? std::format("{} x{}", def->display_name, def->ammo_batch) : def->display_name;
            notify(client.entity, price > 0 ? std::format("Bought {} from {} (-{} credits)", bought,
                                                          general_store_seller, price)
                                            : std::format("Took {} from {}'s stock", bought, general_store_seller));
            quest_event(client, "bazaar", "buy,store," + def->id);
            // A vendor's buy, as at a gear vendor: Merchant experience. (A
            // player's listing pays its seller's instead: credits passed
            // between two characters for little more than the fee aren't
            // a trade to learn from.)
            if (price > 0) vendor_trade_xp(client, price);
            return;
        }
        const auto it = std::find_if(home.bazaar_.begin(), home.bazaar_.end(),
                                     [&](const BazaarListing& l) { return int64_t(l.id) == request.amount; });
        if (it == home.bazaar_.end()) {
            notify(client.entity, "That listing is gone");
            refresh_view();
            return;
        }
        if (it->seller == client.character) {
            notify(client.entity, "That's your own listing");
            return;
        }
        if (const ItemDef* def = config_.catalog ? config_.catalog->find(it->item.def_id) : nullptr;
            def != nullptr && item_no_trade(*def)) {
            notify(client.entity, item_name(it->item) + " is No Trade");
            return;
        }
        // Bought as the general store (an admin's, docs/GM.md): the server
        // pays the seller, not the buyer.
        if (!as_store && client.credits < it->price) {
            notify(client.entity, "Not enough credits");
            return;
        }
        const BazaarListing sold = *it;
        home.bazaar_.erase(it);
        if (as_store) {
            say(std::format("admin {} bought listing {} ({}, {} credits) as {}", client.name, sold.id, sold.item.def_id,
                            sold.price, general_store_seller));
        } else {
            client.credits -= sold.price;
        }
        quest_event(client, "bazaar", "buy,player," + sold.item.def_id);
        save_economy(client);
        ItemInstance bought = sold.item;
        bought.id = 0;
        bought.owner_id = client.character;
        const ItemInstance got = store_->grant_item(bought);
        client.items = store_->list_items(client.character);
        // Standard rounds into an empty Std Ammo slot (bug report 189).
        if (got.def_id == standard_ammo_item) equip_standard_ammo(client, got.id);
        ++client.inventory_rev;
        client.last_sync_tick = 0;
        // The seller's share: here, or saved for when they're back.
        Client* seller = nullptr;
        for (Client& c : clients_) {
            if (c.character == sold.seller) seller = &c;
        }
        int seller_level = 0;
        double fee_cut = 0;
        bool fee_halved = false;
        if (seller != nullptr && professions) {
            seller_level = profession_standing(*professions, seller->professions, "merchant").level;
            fee_cut = perk_bonus(*professions, seller->professions, "merchant", "fee_cut");
            fee_halved = perk_bonus(*professions, seller->professions, "merchant", "fee_halved") > 0;
        } else if (professions) {
            try {
                seller_level = professions->level_for(profession_xp(store_->list_professions(sold.seller), "merchant"));
                // (Away: their Merchant perks as saved.)
                std::vector<std::string> known;
                const std::string saved = store_->get_extra(sold.seller, "perks:merchant");
                for (size_t a = 0; a < saved.size();) {
                    const size_t b = std::min(saved.find(',', a), saved.size());
                    if (b > a) known.push_back(saved.substr(a, b - a));
                    a = b + 1;
                }
                fee_cut = perk_bonus(*professions, std::span<const std::string>(known), "fee_cut");
                fee_halved = perk_bonus(*professions, std::span<const std::string>(known), "fee_halved") > 0;
            } catch (const std::exception&) {
            }
        }
        // Posted as the general store: all of it, and no Merchant experience.
        const bool store_post = posted_as_store(sold);
        const int64_t share = store_post ? sold.price : sold.price - bazaar_fee(sold.price, seller_level, fee_cut, fee_halved);
        const int64_t xp = store_post ? 0 : player_sale_xp(sold.seller, client.character, sold.item, sold.price);
        if (seller != nullptr) {
            seller->credits += share;
            save_economy(*seller);
            notify(seller->entity, std::format("Sold {} to {} (+{} credits)", item_name(sold.item), client.name, share));
            if (xp > 0) earn_specialist_xp(*seller, "merchant", xp);
        } else {
            try {
                if (auto record = store_->find(sold.seller)) {
                    store_->update_economy(record->id, record->credits + share, record->faction_points, record->experience,
                                           record->active_loadout);
                    if (xp > 0) award_profession_xp(record->name, {{"merchant", xp}}, 0);
                }
            } catch (const std::exception& error) {
                say(std::format("bazaar payout error: {}", error.what()));
            }
        }
        home.bazaar_sales_.push_back({sold.item.def_id, sold.price, epoch_seconds()});
        if (home.bazaar_sales_.size() > bazaar_history) {
            home.bazaar_sales_.erase(home.bazaar_sales_.begin(), home.bazaar_sales_.begin() + std::ptrdiff_t(home.bazaar_sales_.size() - bazaar_history));
        }
        home.save_bazaar();
        notify(client.entity, as_store ? std::format("Bought {} as {} (the server paid {} credits)", item_name(sold.item),
                                                     general_store_seller, sold.price)
                                       : std::format("Bought {} for {} credits", item_name(sold.item), sold.price));
        refresh_view();
        return;
    }
    case R::bazaar_cancel: {
        const auto it = std::find_if(home.bazaar_.begin(), home.bazaar_.end(), [&](const BazaarListing& l) {
            return int64_t(l.id) == request.amount && l.seller == client.character;
        });
        if (it == home.bazaar_.end()) return;
        ItemInstance back = it->item;
        back.id = 0;
        back.owner_id = client.character;
        home.bazaar_.erase(it);
        store_->grant_item(back);
        client.items = store_->list_items(client.character);
        ++client.inventory_rev;
        client.last_sync_tick = 0;
        home.save_bazaar();
        refresh_view();
        return;
    }
    default:
        return;
    }
}

// ---------------------------------------------------------------------------
// The datapad: companions, the lab, droids, slicing, flags

void GameServer::datapad_action(Client& client, const net::SpecialistRequest& request) {
    const XpSource xp_from(*this, "companion");
    using R = net::SpecialistRequest;
    const SpecialistBook* book = config_.specialists;
    const ProfessionBook* professions = config_.professions;
    SpecialistState& spec = client.spec;
    const auto standing = [&](const char* id) {
        return professions ? profession_standing(*professions, client.professions, id) : ProfessionStanding{};
    };
    const auto changed = [&]() {
        spec.dirty = true;
        ++spec.revision;
        spec.sync_tick = 0;
    };
    const auto record = [&](int64_t id) -> CompanionRecord* {
        for (CompanionRecord& r : spec.companions) {
            if (int64_t(r.id) == id) return &r;
        }
        return nullptr;
    };
    const auto owned = [&](uint64_t id) -> ItemInstance* {
        for (ItemInstance& i : client.items) {
            if (i.id == id) return &i;
        }
        return nullptr;
    };
    // Mounts, eggs, tissue and droids aren't graded (their quality is the
    // companion's own, in its payload).
    const auto grant = [&](const std::string& def_id, const std::string& name, const std::string& colors) {
        if (store_ == nullptr || client.character == 0) return;
        store_->grant_item({0, client.character, def_id, ItemGrade::standard, name, colors});
        client.items = store_->list_items(client.character);
        ++client.inventory_rev;
        client.last_sync_tick = 0;
    };
    const auto consume = [&](uint64_t item_id) {
        if (store_ == nullptr || !store_->remove_item(item_id)) return false;
        scrub_item_from_loadouts(client, item_id);
        client.items = store_->list_items(client.character);
        ++client.inventory_rev;
        client.last_sync_tick = 0;
        return true;
    };
    const bool world = !conquest_ && store_ != nullptr && client.character != 0;
    switch (request.action) {
    case R::companion_rename:
        if (CompanionRecord* r = record(request.amount)) {
            const std::string name = clean_name(request.text);
            if (!name.empty()) {
                r->name = name;
                // Out at their side: the creature or droid in the world takes it too
                // (its name is what pointing at it shows).
                for (ActiveCompanion& c : companions_) {
                    if (c.owner != client.entity || c.record != r->id) continue;
                    c.name = name;
                    if (Npc* n = find_npc(c.entity)) n->name = name;
                }
                changed();
            }
        }
        return;
    case R::companion_release:
        if (!world) return;
        if (CompanionRecord* r = record(request.amount)) {
            if (spec.active_companion == r->id || spec.second_companion == r->id) dismiss_one(client, r->id);
            notify(client.entity, std::format("You release {}", r->name));
            std::erase_if(spec.companions, [&](const CompanionRecord& c) { return int64_t(c.id) == request.amount; });
            for (CharacterLoadout& cl : client.char_loadouts) {
                if (cl.companion == std::to_string(request.amount)) {
                    cl.companion.clear();
                    store_->save_loadout(client.character, cl);
                }
            }
            changed();
        }
        return;
    case R::companion_mount: {
        if (!world || book == nullptr) return;
        CompanionRecord* r = record(request.amount);
        const CompanionTemplate* tpl = r ? book->companion(r->template_id) : nullptr;
        if (tpl == nullptr || !tpl->mountable || r->mount) {
            notify(client.entity, "That companion can't be trained as a mount");
            return;
        }
        const ProfessionStanding ch = standing("creature_handler");
        if (ch.trained < 1 || ch.level < 50) {
            notify(client.entity, "Training mounts takes Creature Handler 50");
            return;
        }
        r->mount = true;
        grant(tpl->mount_item, r->name, "{}");
        notify(client.entity, std::format("{} is trained to ride: equip it in your Mount slot", r->name));
        // The first of each kind pays in full; another, the floor (docs/XP_BALANCE.md).
        earn_specialist_xp(client, "creature_handler",
                           first_time(client.character, "mount:" + tpl->id) ? mount_training_xp
                                                                            : xp_floor(mount_training_xp));
        changed();
        return;
    }
    case R::engineer_egg: {
        if (!world) return;
        const ProfessionStanding bio = standing("bio_engineer");
        if (professions == nullptr || !licensed(*professions, client.professions, "bio_engineer")) {
            notify(client.entity, "Engineering eggs takes the Bio-Engineer licence");
            return;
        }
        // At a Food & Chemical station, as the Bio-Engineer's other work.
        if (!at_crafting_station(client, "bio_engineer", "Engineering an egg")) return;
        const auto sample = [&](int64_t id) -> const DnaSample* {
            for (const DnaSample& s : spec.samples) if (int64_t(s.id) == id) return &s;
            return nullptr;
        };
        const DnaSample* a = sample(request.amount);
        const DnaSample* b = request.item_id != 0 && int64_t(request.item_id) != request.amount ? sample(int64_t(request.item_id)) : nullptr;
        const CompanionTemplate* tpl = a && book ? book->companion(a->template_id) : nullptr;
        if (tpl == nullptr) return;
        // A Bio-Engineer's perks: Gene Splicer takes the better sample's quality.
        DnaSample first = *a;
        std::optional<DnaSample> second;
        if (b) second = *b;
        if (second && granted(client, "bio_engineer", "gene_splicer")) {
            first.quality = second->quality = std::max(first.quality, second->quality);
        }
        // (Master Geneticist: Exceptional twice as likely, as gear's Masterwork.)
        const double exceptional_mult = granted(client, "bio_engineer", "master_geneticist") ? 2.0 : 1.0;
        const double hybrid_bonus = granted(client, "bio_engineer", "hybrid_vigor") ? 0.1 : 0.0;
        const bool twins = granted(client, "bio_engineer", "twin_clutch") && random_unit() < 0.2;
        const bool mutation = granted(client, "bio_engineer", "mutation");
        const bool strain = granted(client, "bio_engineer", "tactical_strain");
        const uint64_t a_id = a->id, b_id = b ? b->id : 0;
        std::erase_if(spec.samples, [&](const DnaSample& s) { return s.id == a_id || (b_id && s.id == b_id); });
        for (int n = 0; n < (twins ? 2 : 1); ++n) {
            const CompanionRolls rolls{random_unit(), random_unit(), random_unit()};
            CompanionRecord egg = engineer_egg(first, second ? &*second : nullptr, bio.level,
                                               uint16_t(1 + random_unit() * 65534), rolls, exceptional_mult, hybrid_bonus);
            egg.name = tpl->name;
            egg.tactical = strain;
            // Spliced, it leans toward the second creature (docs/COMPANIONS.md, 2).
            if (second && second->template_id != first.template_id) {
                if (const CompanionTemplate* other = book->companion(second->template_id)) {
                    egg.lean = spliced_lean(*tpl, *other, rolls.lean);
                }
            }
            // Mutation: one egg in seven rolls one more socket, up to 3.
            std::string mutated;
            if (mutation && random_unit() < 1.0 / 7.0 && egg.sockets < companion_max_sockets) {
                ++egg.sockets;
                mutated = ", mutated: an enhancement slot more";
            }
            grant("bio_creature_egg", std::format("{} Egg", tpl->name), companion_payload(egg));
            notify(client.entity, std::format("Engineered a {} egg ({}{}{}{})", tpl->name, item_grade_name(egg.grade),
                                              companion_sockets_note(egg.sockets), mutated, n == 1 ? ", a twin" : ""));
        }
        // (4 u at the egg's level: docs/XP_BALANCE.md, Bio-Engineer; (240 + 40
        // a tier) x 8 until 2026-12-22.)
        const XpSource xp_from(*this, "craft");
        earn_specialist_xp(client, "bio_engineer", 4 * level_unit_xp(std::max(1, tpl->level)), std::max(1, tpl->level));
        changed();
        return;
    }
    case R::fit_companion_augment:
        fit_companion_augment_request(client, uint64_t(request.amount), request.item_id, int(request.target));
        return;
    case R::pick_companion_perk:
        pick_companion_perk_request(client, uint64_t(request.amount), int(request.target / 4), int(request.target % 4));
        return;
    case R::switch_companion_behavior:
        switch_companion_behavior_request(client, uint64_t(request.amount), int(request.target), request.id == "on");
        return;
    case R::discard_sample: {
        // Anywhere, no licence: samples aren't items (nothing to drop or sell),
        // and a full case otherwise refuses the next Sample DNA.
        if (!world) return;
        const auto it = std::find_if(spec.samples.begin(), spec.samples.end(),
                                     [&](const DnaSample& s) { return int64_t(s.id) == request.amount; });
        if (it == spec.samples.end()) return;
        const CompanionTemplate* tpl = book ? book->companion(it->template_id) : nullptr;
        notify(client.entity, std::format("Destroyed the {} DNA sample", tpl ? tpl->name : it->template_id));
        spec.samples.erase(it);
        changed();
        return;
    }
    case R::grow_tissue:
        return;  // (the Lab's tissues and additives are gone: a workbench crafts them)
    case R::hatch_egg:
    case R::register_droid: {
        // An egg, a droid, a Creature Carrier or a dungeon familiar
        // (docs/COMPANIONS.md, 7): into the datapad.
        if (!world || book == nullptr || config_.catalog == nullptr) return;
        ItemInstance* item = owned(request.item_id);
        const ItemDef* def = item ? config_.catalog->find(item->def_id) : nullptr;
        if (def == nullptr || !is_companion_item(*def)) return;
        auto r = carried_companion(*def, *item);
        const CompanionTemplate* tpl = r ? book->companion(r->template_id) : nullptr;
        if (tpl == nullptr) return;
        const bool droid = tpl->kind == CompanionKind::droid;
        const bool egg = def->id == creature_egg_item;
        const bool carrier = def->id == creature_carrier_item;
        const bool familiar = !def->companion.empty();
        // (A starter egg, Yarsa's, is a catalog egg: it hatches as one.)
        const bool hatched = egg || (familiar && r->origin == "hatched");
        // (Been in a datapad before: no experience, no Breeder, again.)
        const bool packed = carrier || item_json_field(item->color_json, "packed") == "1";
        const ProfessionStanding st = standing(droid ? "droid_operations" : "creature_handler");
        if (st.trained < 1) {
            notify(client.entity, droid ? "Registering droids takes Droid Operations training"
                                  : egg ? "Hatching eggs takes Creature Handler training"
                                        : "Keeping creatures takes Creature Handler training");
            return;
        }
        if (spec.companions.size() >= max_companions) {
            notify(client.entity, "Your datapad is full");
            return;
        }
        if (!consume(item->id)) return;
        r->id = spec.next_companion_id++;
        if (!carrier) r->mount = false;  // (a carrier's keeps it: no second mount item from one creature)
        if (r->mark < 0) r->mark = companion_mark_for_level(st.level);  // (made before Mks)
        if (familiar) r->lean = roll_companion_lean(random_unit());
        // A Creature Handler's Breeder: what they hatch, 10% stronger.
        if (hatched && !packed && granted(client, "creature_handler", "breeder")) {
            r->health *= 1.1;
            r->damage *= 1.1;
        }
        // Beast Master (admin request 241, pending the owner's OK): what they
        // hatch may come out a grade better (Exceptional at most) and with a
        // socket more (3 at most).
        if (hatched && !packed && granted(client, "creature_handler", "beast_master")) {
            if (r->grade < ItemGrade::exceptional && random_unit() < beast_master_grade_chance) {
                r->grade = ItemGrade(uint8_t(r->grade) + 1);
            }
            if (r->sockets < companion_max_sockets && random_unit() < beast_master_socket_chance) ++r->sockets;
        }
        if (r->name.empty()) r->name = tpl->name;
        spec.companions.push_back(*r);
        notify(client.entity, std::format("{} joins your datapad", r->name));
        // (A droid registered 5 u at its level, an egg hatched 2 u: docs/XP_BALANCE.md,
        // Droid Operations and Creature Handler; 800 either until 2026-12-22.
        // A familiar pays as they do; anything packed before, nothing.)
        const int companion_level = std::max(1, tpl->level);
        if (!packed) {
            earn_specialist_xp(client, droid ? "droid_operations" : "creature_handler",
                               (droid ? 5 : 2) * level_unit_xp(companion_level), companion_level);
        }
        changed();
        return;
    }
    case R::pack_companion: {
        // docs/COMPANIONS.md, 7 (the owner's decision F, "let tamed creatures
        // be traded"): a creature into a Creature Carrier, an Empty one used;
        // a droid back into its droid item. Its whole record goes with it.
        if (!world || book == nullptr) return;
        CompanionRecord* r = record(request.amount);
        const CompanionTemplate* tpl = r ? book->companion(r->template_id) : nullptr;
        if (tpl == nullptr) return;
        if (spec.active_companion == r->id || spec.second_companion == r->id) {
            notify(client.entity, std::format("Store {} first: a companion at your side can't be packed", r->name));
            return;
        }
        if (in_combat(client)) {
            notify(client.entity, "Not in a fight: pack a companion once it's over");
            return;
        }
        const bool droid = tpl->kind == CompanionKind::droid;
        if (!droid) {
            const auto empty = std::find_if(client.items.begin(), client.items.end(), [&](const ItemInstance& i) {
                return i.def_id == empty_creature_carrier_item && !item_in_any_loadout(client, i.id);
            });
            if (empty == client.items.end()) {
                notify(client.entity, "Packing a creature takes an Empty Creature Carrier (gear vendors sell them)");
                return;
            }
            if (!consume(empty->id)) return;
        }
        const CompanionRecord packed = *r;
        const uint64_t packed_id = packed.id;
        grant(std::string(droid ? companion_droid_item : creature_carrier_item),
              droid ? packed.name : std::format("Creature Carrier: {}", packed.name),
              with_item_json_field(companion_payload(packed), "packed", "1"));
        std::erase_if(spec.companions, [&](const CompanionRecord& c) { return c.id == packed_id; });
        for (CharacterLoadout& cl : client.char_loadouts) {
            if (cl.companion == std::to_string(packed_id)) {
                cl.companion.clear();
                store_->save_loadout(client.character, cl);
            }
        }
        notify(client.entity, droid ? std::format("{} is packed: its droid item is in your inventory", packed.name)
                                    : std::format("{} is packed into a Creature Carrier in your inventory", packed.name));
        changed();
        return;
    }
    case R::refit_droid: {
        // A Droid Engineer's Refit (docs/CRAFTING.md, Droids): a carried
        // droid's modules changed at a Weapon & Droid station, each new one a
        // droid module item fitted, each pulled one given back as an item.
        // (Assembling one is its schematic's craft: craft_droid.)
        if (!world || book == nullptr || config_.catalog == nullptr) return;
        const ItemInstance* carried = owned(request.item_id);
        if (carried == nullptr || carried->def_id != "companion_droid") return;
        const uint64_t droid_id = carried->id;
        const std::optional<CompanionRecord> old = parse_companion(json_value(carried->color_json, "companion"));
        if (!old) return;
        const CompanionTemplate* chassis = book->companion(old->template_id);
        if (chassis == nullptr || chassis->kind != CompanionKind::droid) return;
        const ProfessionStanding de = standing("droid_engineer");
        if (de.level < chassis->build_level || de.trained < 1) {
            notify(client.entity, std::format("Refitting a {} needs Droid Engineer {}", chassis->name, chassis->build_level));
            return;
        }
        if (!granted(client, "droid_engineer", "refit")) {
            notify(client.entity, "Refitting droids takes the Droid Engineer's Refit");
            return;
        }
        // At a Weapon & Droid station, as the droids are made.
        if (!at_crafting_station(client, "droid_engineer", "Refitting a droid")) return;
        std::vector<std::string> modules;
        std::string item;
        for (const char c : request.text + ",") {
            if (c == ',') {
                if (!item.empty()) modules.push_back(item);
                item.clear();
            } else if (c != ' ') {
                item += c;
            }
        }
        if (const std::string why = check_droid_modules(*book, *chassis, modules, de.level);
            !why.empty()) {
            notify(client.entity, why);
            return;
        }
        // The new ones, from the droid modules carried (not in a loadout).
        std::vector<uint64_t> fitting;
        for (const std::string& m : modules) {
            if (std::find(old->modules.begin(), old->modules.end(), m) != old->modules.end()) continue;
            const auto it = std::find_if(client.items.begin(), client.items.end(), [&](const ItemInstance& i) {
                return i.def_id == m && std::find(fitting.begin(), fitting.end(), i.id) == fitting.end() &&
                       !item_in_any_loadout(client, i.id);
            });
            if (it == client.items.end()) {
                const ItemDef* def = config_.catalog->find(m);
                notify(client.entity, std::format("Fitting {} takes the module: craft one first",
                                                  def ? def->display_name : m));
                return;
            }
            fitting.push_back(it->id);
        }
        std::vector<std::string> pulled;
        for (const std::string& m : old->modules) {
            if (std::find(modules.begin(), modules.end(), m) == modules.end()) pulled.push_back(m);
        }
        if (fitting.empty() && pulled.empty()) {
            notify(client.entity, std::format("{} already has those modules", old->name));
            return;
        }
        // The same droid, its modules changed (its quality is its own).
        CompanionRecord r = *old;
        r.modules = modules;
        const std::string colors = companion_payload(r);
        if (store_ == nullptr || !store_->update_item_colors(droid_id, colors)) return;
        for (const uint64_t id : fitting) store_->remove_item(id);
        for (const std::string& m : pulled) {
            if (config_.catalog->find(m) != nullptr) store_->grant_item({0, client.character, m, ItemGrade::standard, "", ""});
        }
        client.items = store_->list_items(client.character);
        ++client.inventory_rev;
        client.last_sync_tick = 0;
        notify(client.entity, pulled.empty() ? std::format("Refitted {}", r.name)
                                             : std::format("Refitted {}: {} module{} back in your inventory", r.name,
                                                           pulled.size(), pulled.size() == 1 ? "" : "s"));
        // A module this droid hasn't had pays in full, one it has the floor,
        // so refitting back and forth isn't a loop (docs/XP_BALANCE.md). What
        // it was built with counts as had.
        const auto had_key = [&](const std::string& m) { return std::format("refit:{}:{}", droid_id, m); };
        for (const std::string& m : old->modules) first_time(client.character, had_key(m));
        int64_t refit_xp = 0;
        bool any_new = false;
        for (const std::string& m : modules) {
            if (std::find(old->modules.begin(), old->modules.end(), m) != old->modules.end()) continue;
            const bool fresh = first_time(client.character, had_key(m));
            any_new = any_new || fresh;
            refit_xp += fresh ? refit_module_xp : xp_floor(refit_module_xp);
        }
        refit_xp += any_new ? refit_base_xp : xp_floor(refit_base_xp);
        const XpSource xp_from(*this, "craft");
        earn_specialist_xp(client, "droid_engineer", refit_xp);
        return;
    }
    case R::slice_item: {
        if (!world || book == nullptr) return;
        const SliceDef* slice = book->slice(request.id);
        ItemInstance* item = owned(request.item_id);
        const ItemDef* def = item && config_.catalog ? config_.catalog->find(item->def_id) : nullptr;
        if (slice == nullptr || def == nullptr) return;
        const ProfessionStanding smg = standing("smuggler");
        if (smg.level < std::max(50, slice->level) || smg.trained < 1) {
            notify(client.entity, std::format("{} needs a licensed Smuggler {}", slice->name, std::max(50, slice->level)));
            return;
        }
        const bool weapon = def->kind == ItemKind::weapon;
        const bool armor = def->kind == ItemKind::armor;
        if ((slice->applies == "weapon" && !weapon) || (slice->applies == "armor" && !armor)) {
            notify(client.entity, std::format("{} is for {}", slice->name, slice->applies));
            return;
        }
        if (client.credits < slice_cost) {
            notify(client.entity, std::format("Slicing takes {} credits of parts", slice_cost));
            return;
        }
        ItemInstance sliced = *item;
        const bool first_slice = item_slice(*item).empty();  // (a slice never comes out)
        set_item_slice(sliced, slice->id, granted(client, "smuggler", "master_slicer") ? 1.5 : 1.0);
        if (!store_->update_item_colors(item->id, sliced.color_json)) return;
        client.credits -= slice_cost;
        save_economy(client);
        item->color_json = sliced.color_json;
        rebuild_client_loadouts(client);
        client.stats = stats_for(loadout_of(client), client.species, config_.base_stats);
        ++client.inventory_rev;
        client.last_sync_tick = 0;
        notify(client.entity, std::format("Sliced {} into {}", slice->name, def->display_name));
        const XpSource xp_from(*this, "slice");
        earn_specialist_xp(client, "smuggler", slice_xp(*slice, first_slice));
        return;
    }
    case R::choose_inspiration:
        // What to build in a performer's audience ("" whatever they offer).
        if (!request.id.empty() && (config_.specialists == nullptr || !config_.specialists->inspiration(request.id))) return;
        spec.inspiration_choice = request.id;
        changed();
        return;
    case R::bounty_flag:
        if (conquest_) return;
        if (request.amount == 1 && !spec.bounty_flag && store_ != nullptr && client.character != 0) {
            client.bounty_flag_since = wall_now();  // (collecting pays in full once it's been a while)
            try {
                store_->set_extra(client.character, "bounty_flag_since", std::to_string(client.bounty_flag_since));
            } catch (const std::exception& error) {
                say(std::format("bounty_flag_since save error for {}: {}", client.name, error.what()));
            }
        }
        spec.bounty_flag = request.amount == 1;
        notify(client.entity, spec.bounty_flag ? "You're open to bounty hunters: they can hunt you, and you can fight back"
                                               : "You're no longer open to bounty hunters");
        if (!spec.bounty_flag && store_ != nullptr) {
            load_posted_bounties();
            std::vector<PostedBounty> back;
            std::erase_if(posted_, [&](const PostedBounty& b) {
                if (b.target != client.name) return false;
                back.push_back(b);
                return true;
            });
            if (!back.empty()) save_posted_bounties();
            for (const PostedBounty& b : back) refund_bounty(b, std::format("{} is no longer open to bounty hunters", b.target));
        }
        changed();
        return;
    case R::set_companion_slot: {
        if (!world || client.loadout >= client.char_loadouts.size()) return;
        CharacterLoadout& cl = client.char_loadouts[client.loadout];
        if (request.amount == 0) {
            cl.companion.clear();
        } else if (record(request.amount)) {
            cl.companion = std::to_string(request.amount);
        } else {
            return;
        }
        store_->save_loadout(client.character, cl);
        rebuild_client_loadouts(client);
        ++client.inventory_rev;
        client.last_sync_tick = 0;
        changed();
        return;
    }
    default:
        return;
    }
}

// Pharmaceuticals and droid repair kits used from the inventory.
bool GameServer::use_specialist_item(Client& client, const ItemDef& def, uint64_t item_id) {
    // An egg, a droid, a Creature Carrier or a familiar, used: into the
    // datapad, as its Hatch / Register / Unpack (docs/COMPANIONS.md, 7).
    if (is_companion_item(def)) {
        net::SpecialistRequest unpack;
        unpack.action = net::SpecialistRequest::hatch_egg;
        unpack.item_id = item_id;
        datapad_action(client, unpack);
        return true;
    }
    if (def.id == empty_creature_carrier_item) {
        notify(client.entity, "Pack a creature into it from your datapad (Companions, More)");
        return true;
    }
    // (A remedy's grade, docs/CRAFTING.md, Grades: read before it's used up.)
    const auto remedy_grade = [&] {
        const auto it = std::find_if(client.items.begin(), client.items.end(),
                                     [&](const ItemInstance& inst) { return inst.id == item_id; });
        return it == client.items.end() ? ItemGrade::standard : it->grade;
    };
    if (def.id == "droid_repair_kit" || def.id == "droid_repair_kit_advanced") {
        ActiveCompanion* comp = nullptr;
        for (ActiveCompanion& c : companions_) {
            if (c.owner == client.entity && c.template_id.starts_with("droid_")) comp = &c;
        }
        Npc* npc = comp ? find_npc(comp->entity) : nullptr;
        if (npc == nullptr || npc->health >= npc->max_health) {
            notify(client.entity, "No damaged droid fielded");
            return true;
        }
        const ItemGrade grade = remedy_grade();
        if (store_ == nullptr || !store_->remove_item(item_id)) return true;
        // (A Repair Bay's advanced kit: 60%. Each more or less by its grade.)
        const double share = (def.id == "droid_repair_kit_advanced" ? 0.6 : 0.4) * remedy_grade_mult(grade);
        npc->health = std::min(npc->max_health, npc->health + npc->max_health * share);
    } else if (is_structure_kit(def)) {
        // An Architect's structure (docs/PERKS.md, Architect): a rest spot,
        // a field barricade or a field camp where you stand, its reach and
        // time and heal from its kit (its grade, its builder's marks). One
        // of each kind per owner.
        const auto it = std::find_if(client.items.begin(), client.items.end(),
                                     [&](const ItemInstance& inst) { return inst.id == item_id; });
        if (it == client.items.end()) return true;
        const ItemInstance kit = *it;
        if (store_ == nullptr || !store_->remove_item(item_id)) return true;
        std::erase_if(deployables_, [&](const Deployable& d) { return d.owner == client.entity && d.ability == def.id; });
        Deployable d = structure_of(def, kit);
        d.id = next_field_id_++;
        d.owner = client.entity;
        d.team = field_team(client);
        d.position = client.state.position;
        deployables_.push_back(d);
        notify(client.entity, std::format("{} placed: {} minutes for your side within {} m", def.display_name,
                                          int(std::lround(d.remaining / 60.0)), int(std::lround(d.radius))));
        quest_event(client, "place", def.id);
    } else if (def.id == "doc_antidote" || def.id == "doc_performance_stim") {
        const ItemGrade grade = remedy_grade();
        if (store_ == nullptr || !store_->remove_item(item_id)) return true;
        if (def.id == "doc_antidote") {
            if (remove_effects(client.spec.effects, effect_flag::debuff)) refresh_effect_gear(client);
            if (const double seconds = antidote_resistance_seconds(grade); seconds > 0) {
                TimedEffect e;
                e.id = "doc_antidote";
                e.name = "Bio Antidote";
                e.remaining = e.duration = seconds;
                e.modifiers = {{Stat::effect_resistance, antidote_resistance, 1}};
                give_effect(client, std::move(e));
            }
        } else {
            TimedEffect e;
            e.id = "doc_stim";
            e.name = "Performance Stim";
            e.remaining = e.duration = 60 * remedy_grade_mult(grade);
            e.modifiers = {{Stat::energy_restore, 0, 1.15}, {Stat::max_energy, 0, 1.08}};
            give_effect(client, std::move(e));
        }
        ++client.spec.revision;
        client.spec.sync_tick = 0;
    } else {
        return false;
    }
    client.items = store_->list_items(client.character);
    ++client.inventory_rev;
    client.last_sync_tick = 0;
    notify(client.entity, "Used " + def.display_name);
    return true;
}

bool GameServer::spawn_at_beacon(Client& client, size_t loadout) {
    if (!conquest_) return false;
    const Deployable* beacon = nullptr;
    for (const Deployable& d : deployables_) {
        if (d.kind == DeployKind::spawn_beacon && allied(d.team, client.team)) beacon = &d;
    }
    if (beacon == nullptr || conquest_->battlefield().posts.empty()) return false;
    const Vec3 at = beacon->position;
    spawn_at_post(client, loadout, 0);
    if (client.life != Life::alive) return false;
    const double angle = random_unit() * 2 * std::numbers::pi;
    MoveState s = client.state;
    s.position = world_.clamp(at + Vec3{std::cos(angle) * 1.5, 0, std::sin(angle) * 1.5});
    s.position.y = world_.ground_at(s.position.x, s.position.z, at.y + 1.5, client.stats.move.step_up).height;
    if (s.position.y < -1e8) s.position.y = at.y;
    client.state = s;
    client.history.clear();
    return true;
}

// ---------------------------------------------------------------------------
// The sync

void GameServer::send_specialist_sync(Client& client) {
    const SpecialistState& spec = client.spec;
    net::SpecialistSync sync;
    sync.revision = spec.revision;
    for (const std::string& id : spec.abilities) {
        const auto it = spec.cooldowns.find(id);
        double left = it != spec.cooldowns.end() ? it->second : 0;
        if (const AbilityDef* a = config_.specialists ? config_.specialists->ability(id) : nullptr; a && left > 0) {
            // With a spare charge, ready until the last is spent.
            left = std::max(0.0, left - ability_cooldown_for(*a, client.stats) * (ability_charges(client, *a) - 1));
        }
        sync.abilities.push_back({id, float(left)});
    }
    for (const TimedEffect& e : spec.effects) {
        sync.effects.push_back({e.id, e.name, float(e.remaining), float(e.duration), e.flags, e.modifiers,
                                float(e.heal_per_second), float(e.damage_per_second), uint8_t(e.damage_type)});
    }
    for (const PlanetHold& h : galaxy_holds_) {  // (bug report 127: the maps show them)
        const PlanetBuff* buff = planet_buff(h.planet);
        sync.planet_control.push_back(
            {h.planet, int8_t(h.side), buff ? buff->name : std::string(), buff ? buff->detail : std::string()});
    }
    sync.companions = spec.companions;
    if (conquest_ && !loadout_of(client).companion.empty()) {
        if (auto r = parse_companion(loadout_of(client).companion)) sync.companions = {*r};
    }
    sync.active_companion = spec.active_companion;
    sync.companion_entity = spec.companion_entity;
    sync.second_companion = spec.second_companion;
    sync.second_entity = spec.second_entity;
    sync.companion_cooldown = float(spec.companion_cooldown);
    for (const ActiveCompanion& c : companions_) {
        if (c.owner == client.entity) sync.companion_mode = uint8_t(c.mode);
    }
    if (client.loadout < client.char_loadouts.size()) {
        sync.companion_slot = std::strtoull(client.char_loadouts[client.loadout].companion.c_str(), nullptr, 10);
    }
    sync.samples = spec.samples;
    sync.slice_jobs = spec.slice_jobs;
    for (SliceJob& j : sync.slice_jobs) j.expires = std::max(0.0, j.expires - specialist_clock_);
    sync.bazaar = spec.bazaar_view;
    for (const BazaarListing& l : bazaar_home().bazaar_) {
        if (l.seller == client.character && client.character != 0) sync.my_listings.push_back(l);
    }
    sync.prices = spec.bazaar_prices;
    sync.performing = spec.performing;
    sync.inspiration_choice = spec.inspiration_choice;
    sync.bounty_flag = spec.bounty_flag;
    sync.channel = spec.channel;
    sync.channel_remaining = float(spec.channel_remaining);
    link_.send(client.endpoint, net::encode(sync));
    client.spec.sync_tick = std::max<uint32_t>(1, tick_);
}

// ---------------------------------------------------------------------------
// Bounty Hunter: charges, marks, posted bounties, Bloodhound

int GameServer::ability_charges(const Client& client, const AbilityDef& a) const {
    // Twin Charges: the profession's level-25 button holds two.
    return a.level == 25 && granted(client, a.profession, "twin_charges") ? 2 : 1;
}

int64_t GameServer::wall_now() const {
    if (config_.wall_clock) return config_.wall_clock();
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

// Somewhere out in the wilds for a mark: 300 to 1,500 m off, clear of towns.
std::optional<Vec3> GameServer::bounty_spot(Vec3 from) {
    for (int attempt = 0; attempt < 40; ++attempt) {
        const double angle = random_unit() * 2.0 * std::numbers::pi;
        const double dist = 300.0 + random_unit() * 1200.0;
        Vec3 p = world_.clamp({from.x + dist * std::cos(angle), 0, from.z + dist * std::sin(angle)});
        p.y = world_.terrain().height_at(p.x, p.z);
        if (world_.near_structure(p, 60.0)) continue;
        return p;
    }
    return std::nullopt;
}

void GameServer::load_posted_bounties() {
    if (posted_loaded_) return;
    posted_loaded_ = true;
    if (store_ != nullptr) posted_ = parse_posted_bounties(store_->get_extra(0, "posted_bounties"));
}

void GameServer::save_posted_bounties() {
    if (store_ != nullptr) store_->set_extra(0, "posted_bounties", format_posted_bounties(posted_));
}

int64_t GameServer::posted_on(std::string_view target) {
    load_posted_bounties();
    int64_t sum = 0;
    for (const PostedBounty& b : posted_) {
        if (b.target == target) sum += b.amount;
    }
    return sum;
}

// A posted bounty's credits back to who put them up, here or not.
void GameServer::refund_bounty(const PostedBounty& bounty, std::string_view why) {
    for (Client& c : clients_) {
        if (c.character != 0 && c.character == bounty.poster) {
            c.credits += bounty.amount;
            save_economy(c);
            notify(c.entity, std::format("Your {} cr bounty on {} came back: {}", bounty.amount, bounty.target, why));
            return;
        }
    }
    if (store_ == nullptr) return;
    if (const auto record = store_->find(bounty.poster)) {
        store_->update_economy(bounty.poster, record->credits + bounty.amount, record->faction_points, record->experience,
                               record->active_loadout);
    }
}

void GameServer::post_bounty(Client& client, const std::string& target, int64_t amount) {
    if (conquest_ || store_ == nullptr || client.character == 0) return;
    const bool at_terminal = std::any_of(mission_terminals_.begin(), mission_terminals_.end(), [&](const net::MissionTerminal& t) {
        return t.kind == "bounty" && flat_distance(client.state.position, t.position) <= t.radius + 2;
    });
    if (!at_terminal) {
        notify(client.entity, "Post bounties at a bounty terminal");
        return;
    }
    Client* mark = nullptr;
    for (Client& c : clients_) {
        if (c.name == target) mark = &c;
    }
    if (mark == &client) {
        notify(client.entity, "You can't put a bounty on yourself");
        return;
    }
    if (mark == nullptr || !mark->spec.bounty_flag) {
        notify(client.entity, std::format("{} isn't open to bounty hunters", target));
        return;
    }
    if (amount < min_posted_bounty) {
        notify(client.entity, std::format("A bounty is at least {} credits", min_posted_bounty));
        return;
    }
    if (client.credits < amount) {
        notify(client.entity, "Not enough credits");
        return;
    }
    load_posted_bounties();
    client.credits -= amount;
    save_economy(client);
    posted_.push_back({client.character, client.name, mark->name, amount, wall_now() + config_.bounty_post_seconds});
    save_posted_bounties();
    notify(client.entity, std::format("Posted {} cr on {}: theirs who collects it within {} h, else yours again", amount,
                                      mark->name, config_.bounty_post_seconds / 3600));
    notify(mark->entity, std::format("{} put {} credits on your head", client.name, amount));
}

// A hit's marks: Bloodhound (a Bounty Hunter's 45; in a match, whoever
// shoots you shows to your side) and Spotter (a Squad Leader's 85: whoever
// you shoot shows to yours).
void GameServer::specialist_hit(uint32_t attacker, uint32_t victim) {
    if (attacker == 0 || attacker == victim) return;
    // Companions take up their owner's fights (update_companions): whom
    // they hurt, and whoever hurts them or the companion.
    const auto grudge = uint32_t(companion_grudge_seconds * config_.tick_rate);
    for (ActiveCompanion& c : companions_) {
        // Who's hitting its owner (Taunt, Intercept: docs/COMPANIONS.md, 3).
        if (victim == c.owner && attacker != c.entity) {
            std::erase_if(c.hitters, [&](const ActiveCompanion::Hitter& h) { return h.entity == attacker; });
            c.hitters.push_back({attacker, tick_});
            if (c.hitters.size() > 8) c.hitters.erase(c.hitters.begin());
        }
        if (attacker == c.owner && victim != c.entity) {
            if (c.focus != victim) c.rethink = 0;  // (at once)
            c.focus = victim;
            c.focus_tick = tick_;
        } else if ((victim == c.owner || victim == c.entity) && attacker != c.owner &&
                   (c.threat == attacker || c.threat == 0 || tick_ - c.threat_tick >= grudge / 2)) {
            if (c.threat != attacker) c.rethink = 0;
            c.threat = attacker;
            c.threat_tick = tick_;
        }
    }
    Client* shooter = find(attacker);
    Client* hit = find(victim);
    if (conquest_ && hit != nullptr && (shooter != nullptr || find_npc(attacker) != nullptr) &&
        granted(*hit, "bounty_hunter", "bloodhound")) {
        mark_entity(attacker, field_team(*hit), victim, 5.0, net::FieldMark::marked);
    }
    if (shooter != nullptr && is_enemy(*shooter, victim) && granted(*shooter, "squad_leader", "spotter")) {
        mark_entity(victim, field_team(*shooter), attacker, 5.0, net::FieldMark::marked);
    }
    // Hamstring (a Ranger's 65): their hits slow 10% for 2 s.
    if (shooter != nullptr && is_enemy(*shooter, victim) && granted(*shooter, "ranger", "hamstring")) {
        if (hit != nullptr) {
            give_effect(*hit, {"rg_hamstring", "Hamstrung", attacker, 2, 2, {{Stat::run_speed, 0, 0.9}}, 0, 0,
                               DamageType::ballistic, effect_flag::debuff});
        } else if (Npc* n = find_npc(victim)) {
            npc_base_speed_.try_emplace(victim, n->walk_speed, n->run_speed);
            const auto it = std::find_if(npc_effects_.begin(), npc_effects_.end(),
                                         [&](const NpcEffect& e) { return e.entity == victim && e.id == "rg_hamstring"; });
            if (it != npc_effects_.end()) {
                it->remaining = 2;
            } else {
                npc_effects_.push_back({victim, "rg_hamstring", 2, 0.9, 0, DamageType::ballistic, attacker, false});
            }
        }
    }
}

// Squad Spawn Point (a Squad Leader's 85), in a match: a spawn beacon that
// goes where they go, while they live.
void GameServer::update_spawn_points() {
    if (!conquest_) return;
    for (const Client& c : clients_) {
        const auto it = std::find_if(deployables_.begin(), deployables_.end(), [&](const Deployable& d) {
            return d.owner == c.entity && d.ability == "sl_spawn_point";
        });
        if (c.life != Life::alive || !granted(c, "squad_leader", "spawn_point")) {
            if (it != deployables_.end()) deployables_.erase(it);
            continue;
        }
        if (it != deployables_.end()) {
            it->position = c.state.position;
            it->team = field_team(c);
            it->remaining = 3600;
            continue;
        }
        Deployable d;
        d.id = next_field_id_++;
        d.kind = DeployKind::spawn_beacon;
        d.ability = "sl_spawn_point";
        d.owner = c.entity;
        d.team = field_team(c);
        d.position = c.state.position;
        d.remaining = 3600;
        deployables_.push_back(d);
    }
    // Gone with their owner.
    std::erase_if(deployables_, [&](const Deployable& d) { return d.ability == "sl_spawn_point" && find(d.owner) == nullptr; });
}

void GameServer::update_bounties(double dt) {
    // Marks whose job is over (done, failed, abandoned, or their hunter
    // gone) leave the world: at once, or a dead outlaw after his body has lain a while.
    for (auto it = bounty_marks_.begin(); it != bounty_marks_.end();) {
        if (it->retire_in < 0) {
            const Client* hunter = find(it->hunter);
            const bool held = hunter != nullptr && std::any_of(hunter->jobs.begin(), hunter->jobs.end(),
                                                               [&](const Job& j) { return j.id == it->job; });
            if (!held) {
                const Npc* outlaw = it->entities.empty() ? nullptr : find_npc(it->entities.front());
                it->retire_in = outlaw != nullptr && outlaw->life != Life::alive ? 30.0 : 0.0;
            }
        }
        if (it->retire_in >= 0) {
            it->retire_in -= dt;
            if (it->retire_in < 0) {
                if (on_retire_mark) {
                    on_retire_mark(it->entities);
                } else {
                    for (const uint32_t e : it->entities) remove_npc(e);
                }
                it = bounty_marks_.erase(it);
                continue;
            }
        }
        ++it;
    }
    bounty_tick_ += dt;
    if (bounty_tick_ < 1.0 || conquest_) return;
    bounty_tick_ = 0;
    // Slice asks no one answered in time, or whose asker left.
    for (Client& c : clients_) {
        const size_t before = c.spec.slice_jobs.size();
        std::erase_if(c.spec.slice_jobs,
                      [&](const SliceJob& j) { return j.expires < specialist_clock_ || find(j.owner) == nullptr; });
        if (c.spec.slice_jobs.size() != before) {
            ++c.spec.revision;
            c.spec.sync_tick = 0;
        }
    }
    // Bloodhound, in the world: marks within 150 m stay on the hunter's HUD.
    for (Client& c : clients_) {
        if (c.life != Life::alive || c.jobs.empty() || !granted(c, "bounty_hunter", "bloodhound")) continue;
        for (Job& k : c.jobs) {
            if ((k.kind != JobKind::npc_mark && k.kind != JobKind::pvp_mark) || k.target_entity == 0) continue;
            std::optional<Vec3> p;
            if (const Client* o = find(k.target_entity)) p = o->state.position;
            else if (const Npc* n = find_npc(k.target_entity)) p = n->state.position;
            if (p && flat_distance(*p, c.state.position) <= 150.0) {
                if (flat_distance(*p, k.waypoint) > 5.0) {  // (the quest's waypoint follows)
                    for (QuestStep& step : k.quest.steps) {
                        if (step.kind == QuestStepKind::kill) step.where = *p;
                    }
                    ++c.quest_rev;
                    c.quest_sync_tick = 0;
                }
                k.waypoint = *p;
                mark_entity(k.target_entity, -2, c.entity, 1.5, net::FieldMark::bounty);
            }
        }
    }
    // Posted bounties nobody collected in time go back.
    if (store_ != nullptr) {
        load_posted_bounties();
        const int64_t now = wall_now();
        std::vector<PostedBounty> lapsed;
        std::erase_if(posted_, [&](const PostedBounty& b) {
            if (b.expires > now) return false;
            lapsed.push_back(b);
            return true;
        });
        if (!lapsed.empty()) save_posted_bounties();
        for (const PostedBounty& b : lapsed) refund_bounty(b, "nobody collected it in time");
    }
}

// ---------------------------------------------------------------------------
// Smuggler: slicing others' gear, the Black Market

int64_t GameServer::black_market(const Client& client, int64_t value) const {
    int64_t more = 0;
    if (granted(client, "smuggler", "black_market")) more += value / 4;
    if (granted(client, "merchant", "appraiser")) more += value * 15 / 100;
    return value + more;
}

int64_t GameServer::haggled(const Client& client, int64_t price) const {
    return granted(client, "merchant", "haggler") ? std::max<int64_t>(price > 0 ? 1 : 0, price - price / 10) : price;
}

void GameServer::vendor_trade_xp(Client& client, int64_t value) {
    const XpSource xp_from(*this, "trade");
    // 1 a credit, at least 10 (docs/XP_BALANCE.md, Merchant: 1.6, at least 16,
    // until 2026-12-22).
    earn_profession_xp(client, "merchant", std::max<int64_t>(10, value));
}

void GameServer::request_slice(Client& owner, uint64_t item_id, const std::string& slice_id, const std::string& smuggler) {
    if (conquest_ || config_.specialists == nullptr || config_.catalog == nullptr) return;
    const SliceDef* slice = config_.specialists->slice(slice_id);
    const auto it = std::find_if(owner.items.begin(), owner.items.end(), [&](const ItemInstance& i) { return i.id == item_id; });
    const ItemDef* def = it != owner.items.end() ? config_.catalog->find(it->def_id) : nullptr;
    if (slice == nullptr || def == nullptr) return;
    if ((slice->applies == "weapon" && def->kind != ItemKind::weapon) || (slice->applies == "armor" && def->kind != ItemKind::armor)) {
        notify(owner.entity, std::format("{} is for {}", slice->name, slice->applies));
        return;
    }
    Client* slicer = nullptr;
    for (Client& c : clients_) {
        if (c.name == smuggler && &c != &owner) slicer = &c;
    }
    if (slicer == nullptr || flat_distance(slicer->state.position, owner.state.position) > 10) {
        notify(owner.entity, std::format("{} isn't near enough to ask", smuggler));
        return;
    }
    if (specialist_level(*slicer, "smuggler") < std::max(50, slice->level)) {
        notify(owner.entity, std::format("{} can't slice {} (it takes a Smuggler {})", slicer->name, slice->name,
                                         std::max(50, slice->level)));
        return;
    }
    if (owner.credits < slice_job_fee) {
        notify(owner.entity, std::format("Asking a slice takes {} credits for the Smuggler", slice_job_fee));
        return;
    }
    // One ask per item: a new one replaces it.
    std::erase_if(slicer->spec.slice_jobs, [&](const SliceJob& j) { return j.owner == owner.entity && j.item_id == item_id; });
    slicer->spec.slice_jobs.push_back({next_slice_job_++, owner.entity, owner.name, item_id, def->display_name, slice->id,
                                       slice_job_fee, specialist_clock_ + slice_job_seconds});
    ++slicer->spec.revision;
    slicer->spec.sync_tick = 0;
    notify(slicer->entity, std::format("{} asks you to slice {} into their {} ({} cr): see your datapad's Slicing tab",
                                       owner.name, slice->name, def->display_name, slice_job_fee));
    notify(owner.entity, std::format("Asked {} to slice {} into your {}", slicer->name, slice->name, def->display_name));
}

void GameServer::answer_slice(Client& smuggler, uint64_t job_id, bool accept) {
    const XpSource xp_from(*this, "slice");
    const auto it = std::find_if(smuggler.spec.slice_jobs.begin(), smuggler.spec.slice_jobs.end(),
                                 [&](const SliceJob& j) { return j.id == job_id; });
    if (it == smuggler.spec.slice_jobs.end()) return;
    const SliceJob job = *it;
    smuggler.spec.slice_jobs.erase(it);
    ++smuggler.spec.revision;
    smuggler.spec.sync_tick = 0;
    Client* owner = find(job.owner);
    if (!accept) {
        if (owner) notify(owner->entity, std::format("{} won't slice your {}", smuggler.name, job.item_name));
        return;
    }
    const SliceDef* slice = config_.specialists ? config_.specialists->slice(job.slice) : nullptr;
    if (owner == nullptr || slice == nullptr || store_ == nullptr) {
        notify(smuggler.entity, "They've gone");
        return;
    }
    const auto item = std::find_if(owner->items.begin(), owner->items.end(), [&](const ItemInstance& i) { return i.id == job.item_id; });
    if (item == owner->items.end()) return;
    if (flat_distance(smuggler.state.position, owner->state.position) > 10) {
        notify(smuggler.entity, std::format("{} is too far away now", owner->name));
        return;
    }
    if (owner->credits < job.fee) {
        notify(smuggler.entity, std::format("{} can't pay any more", owner->name));
        return;
    }
    if (smuggler.credits < slice_cost) {
        notify(smuggler.entity, std::format("Slicing takes {} credits of parts", slice_cost));
        return;
    }
    ItemInstance sliced = *item;
    const bool first_slice = item_slice(*item).empty();
    set_item_slice(sliced, slice->id, granted(smuggler, "smuggler", "master_slicer") ? 1.5 : 1.0);
    if (!store_->update_item_colors(item->id, sliced.color_json)) return;
    item->color_json = sliced.color_json;
    owner->credits -= job.fee;
    smuggler.credits += job.fee - slice_cost;
    save_economy(*owner);
    save_economy(smuggler);
    rebuild_client_loadouts(*owner);
    owner->stats = stats_for(loadout_of(*owner), owner->species, config_.base_stats);
    ++owner->inventory_rev;
    owner->last_sync_tick = 0;
    notify(owner->entity, std::format("{} sliced {} into your {} (-{} cr)", smuggler.name, slice->name, job.item_name, job.fee));
    notify(smuggler.entity, std::format("Sliced {} into {}'s {} (+{} cr, {} for parts)", slice->name, owner->name,
                                        job.item_name, job.fee, slice_cost));
    earn_specialist_xp(smuggler, "smuggler", slice_xp(*slice, first_slice));
}

void GameServer::craft_droid(Client& client, const SchematicDef& schematic, const CraftPlan& plan,
                             const net::CraftRequest& req) {
    const SpecialistBook* book = config_.specialists;
    const CompanionTemplate* chassis = book ? book->companion(schematic.droid) : nullptr;
    if (chassis == nullptr || chassis->kind != CompanionKind::droid || config_.catalog == nullptr ||
        config_.crafting == nullptr || store_ == nullptr || client.character == 0) {
        notify(client.entity, std::format("{} can't be assembled here.", schematic.name));
        return;
    }
    for (const auto& [rid, amount] : plan.materials) {
        if (material_amount(client.materials, rid) < amount) {
            notify(client.entity, "Not enough materials in Material Vault.");
            return;
        }
    }
    // Its one bay: a primary function, a droid module item (ModuleFor =
    // droid) of its id (docs/COMPANIONS.md, 4).
    std::vector<uint64_t> used;
    std::vector<std::string> modules;
    for (const uint64_t id : req.enhancement_item_ids) {
        if (std::find(used.begin(), used.end(), id) != used.end() || item_in_any_loadout(client, id)) continue;
        const auto it = std::find_if(client.items.begin(), client.items.end(),
                                     [&](const ItemInstance& i) { return i.id == id; });
        if (it == client.items.end()) continue;
        const ItemDef* def = config_.catalog->find(it->def_id);
        if (def != nullptr && def->module_for == "companion") {
            notify(client.entity, std::format("{} is an enhancement: fit it into a companion's enhancement slot from the datapad.",
                                              def->display_name));
            return;
        }
        if (def == nullptr || def->kind != ItemKind::enhancement || def->module_for != "droid") {
            notify(client.entity, std::format("{} doesn't go in a droid.", def ? def->display_name : it->def_id));
            return;
        }
        used.push_back(id);
        modules.push_back(def->id);
    }
    if (const std::string why = check_droid_modules(*book, *chassis, modules, plan.level);
        !why.empty()) {
        notify(client.entity, why);
        return;
    }
    for (const uint64_t id : used) {
        if (!store_->remove_item(id)) return;
        std::erase_if(client.items, [&](const ItemInstance& i) { return i.id == id; });
    }
    for (const auto& [rid, amount] : plan.materials) add_material(client.materials, rid, -amount);
    save_materials(client);
    // Its grade and sockets are gear's (docs/COMPANIONS.md, 2 and 4): its
    // materials, its engineer's level, its focus, and Precision Assembly's
    // and Masterwork Droids' (the plan's grade bonus and Masterwork).
    const CraftPreview preview = config_.crafting->preview_craft(schematic, req.resource_ids, 0, plan.level,
                                                                 uint8_t(plan.focus), plan.grade_bonus,
                                                                 plan.exceptional_mult, plan.focus_scale,
                                                                 plan.socket_extra);
    CompanionRecord r;
    r.template_id = chassis->id;
    r.name = chassis->name;
    r.origin = "assembled";
    r.grade = CraftingBook::roll_craft_grade(preview, random_unit());
    r.sockets = roll_sockets(preview.sockets, random_unit());
    r.lean = roll_companion_lean(random_unit());
    r.modules = modules;
    r.hardened = granted(client, "droid_engineer", "hardened_circuits");
    store_->grant_item({0, client.character, schematic.output_item, ItemGrade::standard,
                        std::format("{} ({})", chassis->name, item_grade_name(r.grade)), companion_payload(r)});
    client.items = store_->list_items(client.character);
    ++client.inventory_rev;
    client.last_sync_tick = 0;
    ++client.crafting_rev;
    client.crafting_sync_tick = 0;
    // (Per material, the same at any focus: docs/AUGMENTS.md; the level gap
    // at its required level: docs/XP_BALANCE.md 4.2.)
    const XpSource xp_from(*this, "craft");
    earn_profession_xp(client, schematic.profession, int64_t(std::lround(double(schematic.base_xp) * plan.focus_xp_mult)),
                       false, schematic.required_level);
    quest_event(client, "craft", schematic.profession + "," + schematic.output_item + "," + chassis->id);
    show_action(client, "craft", 0, client.state.position);
    notify(client.entity, std::format("Assembled a {} ({}{})", chassis->name, item_grade_name(r.grade),
                                      companion_sockets_note(r.sockets)));
}

} // namespace swbfo::core
