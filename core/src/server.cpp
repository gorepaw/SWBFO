#include "swbfo/core/server.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <format>
#include <numbers>
#include <set>
#include <sstream>
#include <tuple>

#include "swbfo/core/melee_combo.h"
#include "swbfo/core/net/bytes.h"
#include "swbfo/core/net/pack.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/name_rules.h"
#include "swbfo/core/performance.h"
#include "swbfo/core/xp_help.h"

namespace swbfo::core {

namespace {

// A price with thousands separators (1,000,000 Cr): a faction ship's run to millions.
std::string grouped_digits(int64_t n) {
    std::string digits = std::to_string(n < 0 ? -n : n);
    for (int i = int(digits.size()) - 3; i > 0; i -= 3) digits.insert(size_t(i), ",");
    return n < 0 ? "-" + digits : digits;
}

// Professions: a point of armor experience for each 5 damage taken
// (ASSUMPTION), each 4 in a match (dying a dozen times a battle out-earned
// every kill: 2026-12-06; both halved again the same day, then doubled
// back the same day: armor fell behind; all experience doubled 2026-12-20,
// bug report 150), and 125 for a weapon's kill of a soldier in a match (as a
// battle's reward counts a kill). A match's were 10 and 50 until 2026-12-22,
// when its BattlePace (x2.5) went into them (docs/XP_BALANCE.md 4.1).
// (Armor's rates since 2026-12-22: armor_xp_per_damage and
// battle_armor_damage_per_unit, profession.h.)
// A battle's kill (docs/XP_BALANCE.md, Part 8): 3 level-appropriate kills'
// worth (u, at the killing profession's level), Melee's 4 for closing the
// distance, Pilot's from a vehicle 3 as anyone's; an assist half (assists.h).
// Until 2026-12-22, 125 and Pilot's 625. Heavy Weapons: 6 u for a vehicle's
// worth of hull dealt to the other side. (The units: GameServer's
// battle_kill_units and the rest, server.h.)
// An assist on a match's kill (assists.h, bug report 165): half a kill's.
// A Tactician's repair tool (docs/XP_BALANCE.md 4.5): this many u at the
// Tactician's level for this long of whole mending, paid at most this often.
// (Until 2026-12-22 any gadget that killed nothing paid 80 a use.)
constexpr double tactician_repair_units = 0.15;
constexpr double tactician_use_every = 5.0;
// Encoded snapshots kept per client as packing baselines: about a second's worth.
constexpr size_t max_sent_snapshots = 32;
// A bot's inputs waiting at most (the oldest go): a tenth of a second's.
constexpr size_t bot_max_waiting = 3;
// Ticks in a row a bot is moved on as it was going, with no input of its
// own: a second's. After that it stands still until one comes.
constexpr uint32_t bot_max_silent = 30;

// Whether a blow or a bolt going `way` takes a target facing `yaw` from
// behind (within 60 degrees of its back: a perk's, Flanker).
bool from_behind(Vec3 way, float yaw) {
    const double length = std::hypot(way.x, way.z);
    if (length < 1e-6) return false;
    const double facing = (way.x * -std::sin(double(yaw)) + way.z * -std::cos(double(yaw))) / length;
    return facing > 0.5;
}

// Thrown away from a blast at `from` at `speed` m/s, and off its feet:
// alive or killed by it (bug report 80: the dead were left where they fell).
void fling(MoveState& state, Vec3 from, double speed) {
    if (speed <= 0) return;
    Vec3 away = state.position + Vec3{0, 1.0, 0} - from;
    away = away.length() > 1e-3 ? away * (1 / away.length()) : Vec3{0, 1, 0};
    away.y = std::max(away.y, 0.35);
    state.velocity += away * (speed / away.length());
    state.grounded = false;
}

// The companion a loadout takes into a queued match when its Companion Slot
// is empty: the one out at their side as they go, else the datapad's first
// that may go into a battle (tactical-sized, or bred small by Tactical
// Strain) and that they're trained to field. A match fields only what its
// loadout brought (summon_companion), and the slot is set by hand in the
// datapad, so a player who called companions in the open world had none
// there at all. "" when none can go.
std::string match_companion(const SpecialistBook& book, const SpecialistState& spec,
                            const std::map<std::string, int>& levels) {
    const auto fits = [&](const CompanionRecord& r) {
        const CompanionTemplate* tpl = book.companion(r.template_id);
        if (tpl == nullptr || (!tpl->tactical() && !r.tactical)) return false;
        const auto it = levels.find(tpl->kind == CompanionKind::droid ? "droid_operations" : "creature_handler");
        // (Its Mk too: docs/COMPANIONS.md.)
        return it != levels.end() && it->second >= std::max(tpl->level, companion_mark_level(r.mark));
    };
    for (const CompanionRecord& r : spec.companions) {
        if (r.id == spec.active_companion && fits(r)) return format_companion(r);
    }
    for (const CompanionRecord& r : spec.companions) {
        if (fits(r)) return format_companion(r);
    }
    return {};
}

} // namespace

GameServer::GameServer(net::Link& link, const World& world, ServerConfig config, CharacterStore* store)
    : link_(link), world_(world), config_(std::move(config)), store_(config_.battlefield ? nullptr : store) {
    chat_ = config_.chat ? config_.chat : std::make_shared<ChatChannel>();
    groups_ = config_.groups ? config_.groups : std::make_shared<GroupRoster>();
    if (config_.battlefield) {
        // A flag stands on what's under it, as Battlefront's falls there: a
        // map places some a few metres up (Kamino's, Mustafar's, Mygeeto's),
        // out of a soldier's reach (Conquest's pickup: within 2.5 m up or
        // down). Within 10 m down: further is a hole, not a placing.
        for (Flag& flag : config_.battlefield->flags) {
            const double ground = world_.ground_at(flag.home.x, flag.home.z, flag.home.y, 0.5).height;
            if (ground < flag.home.y && flag.home.y - ground <= 10) {
                flag.home.y = ground;
            }
        }
        conquest_.emplace(*config_.battlefield, !config_.single_match);
        // Its vehicle classes, its ships' derived ones to come after them
        // (never moved: room for all a class index holds), and a space
        // battle's hangars (docs/SHIPS.md).
        match_classes_ = config_.battlefield->vehicles;
        match_classes_.reserve(128);
        if (config_.battlefield->has_fleet()) hangar_ = plan_hangars(*config_.battlefield, world_);
    }
    // The open world's ships (docs/CITY_BATTLES.md, Part 3): its vehicle
    // classes, then its ships' derived ones, as a battle's.
    if (!config_.battlefield &&
        std::any_of(config_.world_vehicles.begin(), config_.world_vehicles.end(),
                    [](const VehicleClass& c) { return c.kind == VehicleKind::flyer; })) {
        match_classes_ = config_.world_vehicles;
        match_classes_.reserve(128);
    }
    add_companion_looks();  // Stage 12
}

bool GameServer::match_over() const {
    return conquest_ && config_.single_match && conquest_->state().phase == Phase::ended &&
           conquest_->state().time_left <= 0;
}

void GameServer::set_recruiters(std::vector<net::Recruiter> recruiters, std::vector<std::string> factions) {
    recruiters_ = std::move(recruiters);
    factions_ = std::move(factions);
}

void GameServer::set_quartermasters(std::vector<net::Quartermaster> quartermasters) {
    quartermasters_ = std::move(quartermasters);
}

uint32_t GameServer::add_range_target(std::string name, Vec3 home, Vec3 patrol_end, double speed, double max_health,
                                      double mitigation, double respawn_time) {
    RangeTarget t;
    t.entity = next_entity_++;
    t.name = std::move(name);
    t.home = world_.clamp(home);
    t.home.y = world_.ground_at(t.home.x, t.home.z, t.home.y + 1.0, 0.5).height;
    if (t.home.y < -1e8) t.home.y = world_.terrain().height_at(t.home.x, t.home.z);
    t.patrol_end = world_.clamp(patrol_end);
    t.patrol_end.y = world_.ground_at(t.patrol_end.x, t.patrol_end.z, t.patrol_end.y + 1.0, 0.5).height;
    if (t.patrol_end.y < -1e8) t.patrol_end.y = world_.terrain().height_at(t.patrol_end.x, t.patrol_end.z);
    t.position = t.home;
    t.speed = std::max(0.0, speed);
    t.max_health = std::max(1.0, max_health);
    t.health = t.max_health;
    t.mitigation = std::clamp(mitigation, 0.0, 0.9);
    t.respawn_time = std::max(0.2, respawn_time);
    targets_.push_back(std::move(t));
    return targets_.back().entity;
}

void GameServer::set_player_loadouts(uint32_t entity, std::vector<Loadout> loadouts,
                                     std::vector<std::string> worn_per_loadout) {
    Client* client = find(entity);
    if (client == nullptr || loadouts.empty()) {
        return;
    }
    client->custom_loadouts = std::move(loadouts);
    client->worn_per_loadout = std::move(worn_per_loadout);
    if (client->loadout >= client->custom_loadouts.size()) {
        client->loadout = 0;
    }
    client->stats = stats_for(loadout_of(*client), client->species, config_.base_stats);
    if (client->life == Life::waiting || client->health <= 0 || client->health > client->stats.max_health) {
        client->health = client->stats.max_health;
    }
    reset_loadout(client->state, loadout_of(*client), client->stats);
    ++client->inventory_rev;
    client->last_sync_tick = 0;
}

std::vector<Loadout> GameServer::build_player_loadouts(uint32_t entity, std::vector<std::string>* out_worn) const {
    const Client* client = find(entity);
    if (client == nullptr || config_.catalog == nullptr) {
        return {};
    }
    std::vector<Loadout> out;
    if (out_worn) out_worn->clear();
    for (const CharacterLoadout& cl : client->char_loadouts) {
        out.push_back(config_.catalog->build_loadout(cl, client->items, client->species));
        apply_professions(*client, cl, out.back());
        // An empty Companion Slot: a companion that can go, so one answers
        // the companion key there as in the open world.
        if (out.back().companion.empty() && config_.specialists != nullptr) {
            out.back().companion = match_companion(*config_.specialists, client->spec, out.back().specialist_levels);
        }
        // With an effect ammo, its guns with plain ammo too: what they fire
        // once that ammo's stack runs dry in the match (fall_back_to_plain_ammo).
        if (out.back().unified_standard_ammo >= 0 || out.back().unified_heavy_ammo >= 0) {
            CharacterLoadout plain = cl;
            plain.gear_ids.erase("ammo_standard");
            plain.gear_ids.erase("ammo_heavy");
            Loadout plain_lo = config_.catalog->build_loadout(plain, client->items, client->species);
            apply_professions(*client, plain, plain_lo);
            out.back().plain_weapons = plain_lo.weapons;
        }
        require_standard_ammo(out.back());  // (none in the Std Ammo slot: none to fire, bug report 189)
        if (out_worn) {
            out_worn->push_back(resolve_worn_models(*config_.catalog, cl, client->items, client->species, client->gender));
        }
    }
    return out;
}

void GameServer::award_battle_rewards(const std::string& name, const std::string& faction, const BattleReward& reward) {
    if (store_ == nullptr) {
        return;
    }
    try {
        if (const auto saved = store_->find_by_name(name)) {
            const int64_t cr = saved->credits + reward.credits;
            const int64_t fp = saved->faction_points + reward.faction_points;
            const int64_t xp = saved->experience + reward.xp;
            store_->update_economy(saved->id, cr, fp, xp, saved->active_loadout);
            std::map<std::string, int64_t> rep = store_->list_reputation(saved->id);
            const std::string norm = normalize_faction(faction);
            if (!norm.empty() && norm != "neutral") {
                rep[norm] = clamp_reputation(rep[norm] + reward.faction_points);
                const std::string opp = opposing_faction(norm);
                if (!opp.empty()) {
                    rep[opp] = clamp_reputation(rep[opp] - reward.faction_points / 2);
                }
                store_->save_reputation(saved->id, rep);
            }
            for (Client& c : clients_) {
                if (c.name == name) {
                    c.credits = cr;
                    c.faction_points = fp;
                    c.experience = xp;
                    c.reputation = rep;
                    ++c.inventory_rev;
                    c.last_sync_tick = 0;
                }
            }
        }
    } catch (const std::exception& e) {
        say(std::format("reward save error for {}: {}", name, e.what()));
    }
}

namespace {

// Each stack (an item id) set to what it has left; at none, gone, and out of
// every loadout (`scrubbed`).
bool apply_stack_quantities(CharacterStore* store, PersistentId char_id, std::vector<ItemInstance>& items,
                            std::vector<CharacterLoadout>& char_loadouts, const std::vector<StackAmmoLeft>& stacks,
                            bool& scrubbed) {
    bool changed = false;
    scrubbed = false;
    if (store == nullptr || char_id == 0) return false;
    for (const StackAmmoLeft& stack : stacks) {
        const int new_qty = stack.left;
        if (new_qty < 0 || stack.stack == 0) continue;
        const auto it = std::find_if(items.begin(), items.end(),
                                     [&](const ItemInstance& inst) { return inst.id == stack.stack; });
        if (it == items.end() || it->quantity == new_qty) continue;
        changed = true;
        if (new_qty > 0) {
            it->quantity = new_qty;
            store->update_item_quantity(it->id, new_qty);
        } else {
            const uint64_t dead_id = it->id;
            store->remove_item(dead_id);
            items.erase(it);
            for (CharacterLoadout& lo : char_loadouts) {
                bool lo_chg = false;
                for (auto g = lo.gear_ids.begin(); g != lo.gear_ids.end();) {
                    if (g->second == dead_id) { g = lo.gear_ids.erase(g); lo_chg = true; }
                    else ++g;
                }
                if (lo_chg) store->save_loadout(char_id, lo);
            }
            scrubbed = true;
        }
    }
    return changed;
}

// The world's: the loadout in hand's stacks (`active_slot`'s ammo slots) set
// to what's left of them.
bool apply_ammo_quantities(CharacterStore* store, PersistentId char_id, std::vector<ItemInstance>& items,
                           std::vector<CharacterLoadout>& char_loadouts, size_t active_slot,
                           int rem_std, int rem_hvy, bool& scrubbed) {
    scrubbed = false;
    if (char_loadouts.empty()) return false;
    const CharacterLoadout& cl = char_loadouts[std::min(active_slot, char_loadouts.size() - 1)];
    std::vector<StackAmmoLeft> stacks;
    for (const auto& [slot_key, ac, qty] :
         {std::tuple<const char*, AmmoClass, int>{"ammo_standard", AmmoClass::standard, rem_std},
          std::tuple<const char*, AmmoClass, int>{"ammo_heavy", AmmoClass::heavy, rem_hvy}}) {
        const auto git = cl.gear_ids.find(slot_key);
        if (qty >= 0 && git != cl.gear_ids.end() && git->second != 0) stacks.push_back({git->second, ac, qty});
    }
    return apply_stack_quantities(store, char_id, items, char_loadouts, stacks, scrubbed);
}

} // namespace

void GameServer::apply_match_inspiration(const std::string& name, const std::string& inspiration) {
    if (store_ == nullptr) return;
    try {
        for (Client& c : clients_) {
            if (c.name == name && c.character != 0) {
                c.spec.inspiration = parse_inspiration(inspiration).value_or(Inspiration{});
                return;
            }
        }
        if (const auto saved = store_->find_by_name(name)) store_->set_extra(saved->id, "inspiration", inspiration);
    } catch (const std::exception& error) {
        say(std::format("inspiration save error for {}: {}", name, error.what()));
    }
}

void GameServer::apply_match_ammo_consumption(const std::string& name, const std::vector<StackAmmoLeft>& stacks) {
    if (store_ == nullptr || stacks.empty()) {
        return;
    }
    try {
        Client* live = nullptr;
        for (Client& c : clients_) {
            if (c.name == name) {
                live = &c;
                break;
            }
        }
        if (live != nullptr && live->character != 0) {
            bool scrubbed = false;
            if (apply_stack_quantities(store_, live->character, live->items, live->char_loadouts, stacks, scrubbed)) {
                rebuild_client_loadouts(*live);
                // (Special cells spent in the match: plain ones carried in
                // their place, bug report 189; only where a slot's emptied.)
                if (scrubbed) equip_plain_standard_ammo(*live);
                // Back already: their guns hold what's left now, so the
                // world's next sync doesn't save the old count over it.
                reset_soldier_weapons(*live);
                const CombatState own = soldier_combat(*live);
                live->synced_std_ammo = remaining_unified_ammo(own, loadout_of(*live), AmmoClass::standard);
                live->synced_hvy_ammo = remaining_unified_ammo(own, loadout_of(*live), AmmoClass::heavy);
                ++live->inventory_rev;
                live->last_sync_tick = 0;
            }
            return;
        }
        if (const auto saved = store_->find_by_name(name)) {
            auto items = store_->list_items(saved->id);
            auto los = loadout_slots(*store_, saved->id);
            bool scrubbed = false;
            apply_stack_quantities(store_, saved->id, items, los, stacks, scrubbed);
        }
    } catch (const std::exception& e) {
        say(std::format("ammo sync error for {}: {}", name, e.what()));
    }
}

ItemInstance GameServer::grant_stacked_item(Client& client, const ItemDef& def, int delta_qty, ItemGrade grade) {
    if (store_ == nullptr || client.character == 0) {
        return {};
    }
    const int add_qty = std::max(1, delta_qty);
    if (def.kind == ItemKind::ammo && def.ammo_class != AmmoClass::none) {
        // A stack grows to the standard and no further (an ammo saving makes
        // it last longer instead; one bigger from before is kept, not grown).
        const int cap = max_ammo_for(def.ammo_class);
        // The stack in the loadout in hand now holds `qty`: its guns' spare
        // rounds too. (Plain heavy warheads aren't counted: their guns'
        // rounds aren't the stack's.)
        const auto refill_in_hand = [&](const ItemInstance& inst, int qty) {
            if (client.char_loadouts.empty() || !is_counted_ammo(def)) return;
            const auto& cl = client.char_loadouts[std::min(client.loadout, client.char_loadouts.size() - 1)];
            const auto git = cl.gear_ids.find(def.slot);
            if (git == cl.gear_ids.end() || git->second != inst.id) return;
            int clip_sum = 0;
            const Loadout& lo = loadout_of(client);
            CombatState* stash = stashed_combat(client);  // (bought from the saddle)
            CombatState& own = stash != nullptr ? *stash : client.state.combat;
            for (int s = 0; s < weapon_slots; ++s) {
                if (const WeaponDef* w = weapon_in_slot(lo, s); w && w->ammo_class == def.ammo_class) {
                    clip_sum += std::max<int>(0, own.weapons[size_t(s)].rounds);
                }
            }
            const int spare = std::max(0, qty - clip_sum);
            for (int s = 0; s < weapon_slots; ++s) {
                if (const WeaponDef* w = weapon_in_slot(lo, s); w && w->ammo_class == def.ammo_class) {
                    own.weapons[size_t(s)].reserve = int16_t(spare);
                }
            }
            if (def.ammo_class == AmmoClass::standard) client.synced_std_ammo = qty;
            else if (def.ammo_class == AmmoClass::heavy) client.synced_hvy_ammo = qty;
        };
        // Onto the stacks held as far as each holds, the rest new stacks of
        // at most `cap` (the owner, 2026-12-28, report 343: rounds over a
        // full stack were lost before, never a second stack). The first
        // stack that took any is returned.
        int left = add_qty;
        std::optional<ItemInstance> first;
        for (ItemInstance& inst : client.items) {
            if (left <= 0) break;
            if (inst.def_id == def.id && inst.quantity < cap) {
                const int added = std::min(left, cap - inst.quantity);
                inst.quantity += added;
                left -= added;
                store_->update_item_quantity(inst.id, inst.quantity);
                rebuild_client_loadouts(client);
                refill_in_hand(inst, inst.quantity);
                if (!first) first = inst;
            }
        }
        while (left > 0) {
            const int qty = std::min(cap, left);
            left -= qty;
            ItemInstance created = store_->grant_item({0, client.character, def.id, grade, "", "{}", qty});
            client.items.push_back(created);
            // Plain standard rounds bought, crafted or given after the last ran
            // out (bug report 189): into every loadout's empty Std Ammo slot, so
            // its guns fire again without a trip to the Gear screen.
            if (def.id == standard_ammo_item && equip_standard_ammo(client, created.id)) {
                refill_in_hand(created, created.quantity);
            }
            if (!first) first = created;
        }
        return first.value_or(ItemInstance{});
    }
    ItemInstance created = store_->grant_item({0, client.character, def.id, grade, "", "{}", 1});
    client.items.push_back(created);
    return created;
}

bool GameServer::equip_standard_ammo(Client& client, uint64_t item_id) {
    if (store_ == nullptr || client.character == 0 || item_id == 0) return false;
    const auto owned = [&](uint64_t id) {
        return std::any_of(client.items.begin(), client.items.end(), [&](const ItemInstance& i) { return i.id == id; });
    };
    bool changed = false;
    for (CharacterLoadout& cl : client.char_loadouts) {
        const auto git = cl.gear_ids.find("ammo_standard");
        if (git != cl.gear_ids.end() && git->second != 0 && owned(git->second)) continue;  // (it has some)
        cl.gear_ids["ammo_standard"] = item_id;
        store_->save_loadout(client.character, cl);
        changed = true;
    }
    if (changed) {
        rebuild_client_loadouts(client);
        ++client.inventory_rev;
        client.last_sync_tick = 0;
    }
    return changed;
}

void GameServer::top_up_battle_ammo(Client& client) {
    if (client.bot || client.bot_ticketed || client.custom_loadouts.empty()) return;
    const Loadout& lo = loadout_of(client);
    if (lo.unified_standard_ammo != 0) return;  // (rounds left, or not counted: a bot's, a guest's)
    const bool fires_standard = std::any_of(lo.weapons.begin(), lo.weapons.end(), [](const std::optional<WeaponDef>& w) {
        return w && w->ammo_class == AmmoClass::standard;
    });
    if (!fires_standard) return;  // (a blade, a launcher: nothing to give)
    if (conquest_) {
        // A queued battle's: for the match only. What's left of their own
        // stack is nothing now (player_result), whatever of these is left.
        // (Every loadout run dry: one on a stack with rounds left keeps its own.)
        for (Loadout& l : client.custom_loadouts) {
            if (l.unified_standard_ammo == 0) issue_free_standard_ammo(l, free_battle_standard_ammo);
        }
        client.free_std_ammo = true;
        ++client.inventory_rev;  // (its pool, and its guns firing plain rounds, to the client)
        client.last_sync_tick = 0;
    } else {
        // A city battle's: real rounds, the plain stack's (equipped where
        // the Std Ammo slot's empty, grant_stacked_item).
        const ItemDef* def = config_.catalog ? config_.catalog->find(standard_ammo_item) : nullptr;
        if (def == nullptr || store_ == nullptr || client.character == 0) return;
        const ItemInstance got = grant_stacked_item(client, *def, free_battle_standard_ammo);
        // (Added to a plain stack another loadout holds: in this one too.)
        equip_standard_ammo(client, got.id);
        rebuild_client_loadouts(client);
        ++client.inventory_rev;
        client.last_sync_tick = 0;
    }
    // (A queued battle's are its own, gone at its end; a city battle's go in the inventory.)
    notify(client.entity, conquest_ ? std::format("Out of your standard ammo: {} free rounds, for this battle only",
                                                  free_battle_standard_ammo)
                                    : std::format("Out of standard ammo: {} rounds issued for the battle",
                                                  free_battle_standard_ammo));
}

void GameServer::resupply_at_droid(Client& client, double fraction) {
    if (fraction <= 0) return;
    if (!conquest_) {
        // Open world / city battles: tacticals recharge normally, and players
        // receive real Standard Tibanna Cells (+50 per recharge at
        // droid_ammo_step) up to 200 Standard Tibanna Cells held.
        resupply(client.state, loadout_of(client), fraction, false);
        if (client.bot || client.bot_ticketed || store_ == nullptr || client.character == 0 ||
            config_.catalog == nullptr) {
            return;
        }
        const ItemDef* std_def = config_.catalog->find(standard_ammo_item);
        if (std_def == nullptr) return;
        sync_client_ammo(client, true);
        int held_std = 0;
        for (const ItemInstance& inst : client.items) {
            if (inst.def_id == standard_ammo_item) held_std += std::max(0, inst.quantity);
        }
        if (held_std >= droid_standard_ammo_cap) return;
        const int step = std::max(1, int(std::ceil(fraction * droid_standard_ammo_cap)));
        const int add = std::min(step, droid_standard_ammo_cap - held_std);
        const ItemInstance got = grant_stacked_item(client, *std_def, add);
        if (equip_standard_ammo(client, got.id) && !client.char_loadouts.empty()) {
            const auto& cl = client.char_loadouts[std::min(client.loadout, client.char_loadouts.size() - 1)];
            const auto git = cl.gear_ids.find("ammo_standard");
            if (git != cl.gear_ids.end() && git->second == got.id) {
                const Loadout& lo = loadout_of(client);
                CombatState* stash = stashed_combat(client);
                CombatState& own = stash != nullptr ? *stash : client.state.combat;
                int clip_sum = 0;
                for (int s = 0; s < weapon_slots; ++s) {
                    if (const WeaponDef* w = weapon_in_slot(lo, s); w && w->ammo_class == AmmoClass::standard) {
                        clip_sum += std::max<int>(0, own.weapons[size_t(s)].rounds);
                    }
                }
                const int spare = std::max(0, got.quantity - clip_sum);
                for (int s = 0; s < weapon_slots; ++s) {
                    if (const WeaponDef* w = weapon_in_slot(lo, s); w && w->ammo_class == AmmoClass::standard) {
                        own.weapons[size_t(s)].reserve = int16_t(spare);
                    }
                }
                client.synced_std_ammo = got.quantity;
            }
        }
        ++client.inventory_rev;
        client.last_sync_tick = 0;
        return;
    }
    // Queued BF2 match: if a specialist standard-ammo stack ran dry, switch
    // to plain standard weapons before topping up Standard Tibanna Cells so
    // the droid never refills spent special ammo.
    if (!client.bot && !client.bot_ticketed && !client.custom_loadouts.empty()) {
        Loadout& active = client.custom_loadouts[std::min(client.loadout, client.custom_loadouts.size() - 1)];
        if (!active.standard_ammo_plain &&
            remaining_unified_ammo(client.state.combat, active, AmmoClass::standard) == 0) {
            const Loadout from = active;
            for (Loadout& lo : client.custom_loadouts) {
                if (!shares_ammo_pool(from, lo, AmmoClass::standard)) continue;
                lo.standard_ammo_plain = true;
                lo.free_standard_ammo = true;
                for (int s = 0; s < weapon_slots; ++s) {
                    std::optional<WeaponDef>& w = lo.weapons[size_t(s)];
                    if (w && w->ammo_class == AmmoClass::standard && lo.plain_weapons[size_t(s)]) {
                        w = lo.plain_weapons[size_t(s)];
                    }
                }
            }
            ++client.inventory_rev;
            client.last_sync_tick = 0;
        }
    }
    resupply(client.state, loadout_of(client), fraction, true);
}

void GameServer::sync_client_ammo(Client& client, bool flush_now) {
    if (conquest_ || store_ == nullptr || client.character == 0 || client.custom_loadouts.empty()) {
        return;
    }
    // Aboard a vehicle or mount, the combat state is its weapons', not the
    // soldier's (theirs is stashed until they get out): counted against the
    // soldier's loadout it reads as no ammo left, and the stack was deleted.
    // The item keeps what was last synced on foot.
    if (client.state.vehicle >= 0) {
        return;
    }
    const Loadout& lo = loadout_of(client);
    const int rem_std = remaining_unified_ammo(client.state.combat, lo, AmmoClass::standard);
    const int rem_hvy = remaining_unified_ammo(client.state.combat, lo, AmmoClass::heavy);
    if (rem_std == client.synced_std_ammo && rem_hvy == client.synced_hvy_ammo && !flush_now) {
        return;
    }
    if (!flush_now && client.ammo_sync_timer < 0.5 && rem_std != 0 && rem_hvy != 0) {
        return;
    }
    client.ammo_sync_timer = 0.0;
    client.synced_std_ammo = rem_std;
    client.synced_hvy_ammo = rem_hvy;
    // The loadouts on the same stacks as the one in hand: one on another
    // stack keeps that stack's count (Eyvarr Kresh, 2026-12-27: before, a
    // switch to it wrote this stack's rounds onto it).
    const Loadout in_hand = lo;
    for (Loadout& cur : client.custom_loadouts) {
        if (rem_std >= 0 && shares_ammo_pool(in_hand, cur, AmmoClass::standard)) cur.unified_standard_ammo = rem_std;
        if (rem_hvy >= 0 && shares_ammo_pool(in_hand, cur, AmmoClass::heavy)) cur.unified_heavy_ammo = rem_hvy;
    }
    bool scrubbed = false;
    if (apply_ammo_quantities(store_, client.character, client.items, client.char_loadouts, client.loadout,
                              rem_std, rem_hvy, scrubbed)) {
        if (scrubbed) {
            rebuild_client_loadouts(client);
            // Special cells run dry with plain ones carried: the plain ones
            // go in the emptied Std Ammo slot (bug report 189).
            // (None carried: backup power, which the client says once, on the
            // first shot fired on it: report 342. Said here too, it doubled.)
            // (A plain stack run dry with another held, as rounds past a full
            // stack now make, report 343: that one, said as such.)
            if (rem_std == 0 && equip_plain_standard_ammo(client)) {
                notify(client.entity, in_hand.standard_ammo_plain
                                          ? "Stack of Standard Tibanna Cells used up: the next one equipped"
                                          : "Out of special ammo: standard rounds equipped");
            }
            reset_loadout(client.state, loadout_of(client), client.stats);
            // (Run dry mid-fight: its clip of backup power takes a reload.)
            for (WeaponState& w : client.state.combat.weapons) w.rounds = std::max<int16_t>(0, w.rounds);
        }
        ++client.inventory_rev;
    }
}

bool GameServer::equip_plain_standard_ammo(Client& client) {
    const ItemInstance* best = nullptr;
    for (const ItemInstance& inst : client.items) {
        if (inst.def_id == standard_ammo_item && inst.quantity > 0 && (best == nullptr || inst.quantity > best->quantity)) {
            best = &inst;
        }
    }
    return best != nullptr && equip_standard_ammo(client, best->id);
}

net::PlayerStatus* GameServer::status(uint32_t entity) {
    Client* client = find(entity);
    return client ? &client->status : nullptr;
}

void GameServer::notify(uint32_t entity, const std::string& text) {
    if (Client* client = find(entity)) {
        // Several in one tick (a kill's reward and the quest it advanced) share the line.
        const std::string line = client->notice_tick == tick_ && !client->status.notice.empty()
                                     ? client->status.notice + "  |  " + text
                                     : text;
        client->status.notice = line.substr(0, 255);
        client->notice_tick = tick_;
        ++client->status.notice_id;
    }
}

bool GameServer::notify_player(const std::string& name, const std::string& text) {
    for (const Client& client : clients_) {
        if (client.name == name && client.character != 0) {
            notify(client.entity, text);
            return true;
        }
    }
    return false;
}

void GameServer::transfer(uint32_t entity, const net::Transfer& transfer) {
    if (Client* client = find(entity)) {
        client->transfer = transfer;
        client->transfer_tick = tick_ + uint32_t(3 * config_.tick_rate);
    }
}

void GameServer::transfer_all(const net::Transfer& transfer) {
    for (const Client& client : clients_) {
        this->transfer(client.entity, transfer);
    }
}

std::string GameServer::name_of(uint32_t entity) const {
    const Client* client = find(entity);
    return client ? client->name : std::string();
}

void GameServer::say(const std::string& text) const {
    if (log) {
        log(text);
    }
}

void GameServer::send(const net::Endpoint& to, const auto& message) {
    link_.send(to, net::encode(message));
}

GameServer::Client* GameServer::find(const net::Endpoint& endpoint) {
    auto it = std::find_if(clients_.begin(), clients_.end(), [&](const Client& c) { return c.endpoint == endpoint; });
    return it == clients_.end() ? nullptr : &*it;
}

GameServer::Client* GameServer::find(uint32_t entity) {
    auto it = std::find_if(clients_.begin(), clients_.end(), [&](const Client& c) { return c.entity == entity; });
    return it == clients_.end() ? nullptr : &*it;
}

const GameServer::Client* GameServer::find(uint32_t entity) const {
    auto it = std::find_if(clients_.begin(), clients_.end(), [&](const Client& c) { return c.entity == entity; });
    return it == clients_.end() ? nullptr : &*it;
}

std::optional<GameServer::Credentials> GameServer::credentials_of(uint32_t entity) const {
    const Client* client = find(entity);
    if (client == nullptr) return std::nullopt;
    return Credentials{client->account, client->admin};
}

std::string GameServer::playing_on_account(uint64_t account, const std::string& name) const {
    if (account == 0) return {};
    for (const Client& c : clients_) {
        if (c.account == account && c.name != name && !c.bot_ticketed) return c.name;
    }
    return playing_in_battles ? playing_in_battles(account, name) : std::string();
}

uint64_t GameServer::account_of(const std::string& name) const {
    for (const Client& c : clients_) {
        if (c.name == name && c.account != 0) return c.account;
    }
    const auto known = known_accounts_.find(name);
    if (known != known_accounts_.end()) return known->second.account;
    // Else whose the saved character is (set when it joined with an account).
    if (store_ != nullptr) {
        if (const auto saved = store_->find_by_name(name)) {
            const std::string account = store_->get_extra(saved->id, "account");
            if (!account.empty() && account.find_first_not_of("0123456789") == std::string::npos &&
                account.size() <= 19) {
                return std::stoull(account);
            }
        }
    }
    return 0;
}

std::vector<uint32_t> GameServer::entities() const {
    std::vector<uint32_t> ids;
    for (const Client& client : clients_) {
        ids.push_back(client.entity);
    }
    return ids;
}

const MoveState* GameServer::state_of(uint32_t entity) const {
    if (const Client* client = find(entity)) {
        return &client->state;
    }
    const Npc* npc = find_npc(entity);
    return npc == nullptr ? nullptr : &npc->state;
}

const BodySize* GameServer::body_of(uint32_t entity) const {
    const Client* client = find(entity);
    return client == nullptr ? nullptr : &client->body;
}

double GameServer::height_on(uint32_t entity, double human_y) const {
    const BodySize* body = body_of(entity);
    return body != nullptr ? body->at(human_y) : human_y;
}

BodySize GameServer::body_of(const Client& c) const {
    // What it shows (describe's worn): its loadout's worn models; a bot's
    // or a guest's plain clothes are no bodysuit.
    const bool own_worn = !c.custom_loadouts.empty() && c.loadout < c.worn_per_loadout.size();
    return body_size(c.species, c.gender, c.appearance, own_worn ? std::string_view(c.worn_per_loadout[c.loadout]) : "");
}

uint32_t GameServer::add_npc(const std::string& name, Vec3 position, double yaw, uint16_t look, uint8_t pose,
                             uint16_t colors, double radius) {
    constexpr double lift = 1;  // from a meter over where it's put (as spawns are)
    const MoveParams params;
    Npc npc;
    npc.entity = next_entity_++;
    npc.name = name;
    npc.look = look;
    npc.pose = pose;
    npc.colors = colors;
    npc.radius = radius;
    npc.state.position = world_.clamp(position);
    npc.state.position.y = world_.support_at(npc.state.position.x, npc.state.position.z,
                                             position.y + lift, params.step_up).height;
    if (npc.state.position.y < -1e8) {
        npc.state.position.y = world_.terrain().height_at(npc.state.position.x, npc.state.position.z);
    }
    npc.state.yaw = float(yaw);
    npc.state.grounded = true;
    npc.input.yaw = float(yaw);
    npc.home = npc.state.position;
    npc_index_[npc.entity] = npcs_.size();
    npcs_.push_back(npc);
    return npc.entity;
}

uint32_t GameServer::add_combat_npc(const std::string& name, Vec3 position, double yaw, uint16_t look,
                                    const NpcCombatSpec& spec, uint16_t colors) {
    constexpr double lift = 1;
    const MoveParams params;
    Npc npc;
    npc.entity = next_entity_++;
    npc.name = name;
    npc.look = look;
    npc.pose = 0;
    npc.actor_kind = spec.actor_kind;
    npc.passive = spec.passive;
    npc.level = std::max(0, spec.level);
    npc.elite = spec.elite;
    npc.colors = colors;
    npc.radius = spec.move_radius > 0 ? spec.move_radius : spec.hit_radius;
    npc.max_health = std::max(1.0, spec.max_health);
    npc.health = npc.max_health;
    npc.hit_radius = std::max(0.2, spec.hit_radius);
    npc.hit_height = std::max(0.4, spec.hit_height);
    npc.hit_length = std::max(0.0, spec.hit_length);
    npc.hit_below = std::max(0.0, spec.hit_below);
    npc.hit_lift = std::max(0.0, spec.hit_lift);
    npc.mitigation = std::clamp(spec.mitigation, 0.0, 0.9);
    npc.walk_speed = spec.walk_speed;
    npc.run_speed = spec.run_speed;
    npc.loadout = spec.loadout;
    npc.weapon_model = spec.weapon_model;
    npc.anim_set = spec.anim_set;
    npc.surrenders = spec.surrenders;
    npc.taken = spec.taken;
    npc.state.position = world_.clamp(position);
    npc.state.position.y = world_.support_at(npc.state.position.x, npc.state.position.z,
                                             position.y + lift, params.step_up).height;
    if (npc.state.position.y < -1e8) {
        npc.state.position.y = world_.terrain().height_at(npc.state.position.x, npc.state.position.z);
    }
    npc.state.yaw = float(yaw);
    npc.state.grounded = true;
    npc.input.yaw = float(yaw);
    npc.home = npc.state.position;
    CharacterStats own = stats_for(npc.loadout, config_.base_stats);
    reset_loadout(npc.state, npc.loadout, own);
    npc_index_[npc.entity] = npcs_.size();
    npcs_.push_back(std::move(npc));
    return npcs_.back().entity;
}

GameServer::Npc* GameServer::find_npc(uint32_t entity) {
    const auto it = npc_index_.find(entity);
    return it == npc_index_.end() ? nullptr : &npcs_[it->second];
}

const GameServer::Npc* GameServer::find_npc(uint32_t entity) const {
    const auto it = npc_index_.find(entity);
    return it == npc_index_.end() ? nullptr : &npcs_[it->second];
}

void GameServer::remove_npc(uint32_t entity) {
    const auto it = npc_index_.find(entity);
    if (it == npc_index_.end()) {
        return;
    }
    detach_corpse_loot(entity);
    std::erase(wards_, entity);
    const size_t index = it->second;
    npc_index_.erase(it);
    if (index + 1 != npcs_.size()) {
        npcs_[index] = std::move(npcs_.back());
        npc_index_[npcs_[index].entity] = index;
    }
    npcs_.pop_back();
}

std::vector<Vec3> GameServer::player_positions() const {
    std::vector<Vec3> out;
    out.reserve(clients_.size());
    for (const Client& client : clients_) {
        if (client.life != Life::waiting) {
            out.push_back(client.state.position);
        }
    }
    return out;
}

bool GameServer::npc_awake_at(Vec3 position) const {
    return conquest_ || config_.npc_sim_radius <= 0 || player_grid_.any_near(position, config_.npc_sim_radius);
}

ServerPerf GameServer::take_perf(double now) {
    ServerPerf out = perf_;
    out.window = perf_since_ < 0 ? double(out.ticks) / config_.tick_rate : now - perf_since_;
    perf_ = {};
    perf_since_ = now;
    return out;
}

std::optional<GameServer::NpcInfo> GameServer::npc_info(uint32_t entity) const {
    const Npc* npc = find_npc(entity);
    if (!npc) return std::nullopt;
    return NpcInfo{npc->entity, npc->name, npc->state, npc->health, npc->max_health, npc->life,
                   npc->actor_kind, npc->last_attacker, npc->last_damaged_tick, npc->hidden,
                   npc->hit_radius, npc->hit_height, npc->scale};
}

std::vector<KillAssist> GameServer::npc_assists(uint32_t entity, uint32_t killer) const {
    const Npc* npc = find_npc(entity);
    if (!npc) return {};
    return npc->assists.assists(killer, tick_, assist_window_ticks(), npc->max_health);
}

uint32_t GameServer::assist_window_ticks() const {
    return uint32_t(std::lround(assist_window_seconds * config_.tick_rate));
}

void GameServer::tally_assist(Client& victim, uint32_t attacker, double amount) {
    // Only a match's deaths and a city battle's fighters' earn weapon
    // experience (an open-world player's killed by another earns none), so
    // only theirs are tallied.
    if (attacker == 0 || attacker == victim.entity || amount <= 0) return;
    Client* by = find(attacker);
    if (by == nullptr) return;
    if (conquest_) {
        if (allied(by->team, victim.team)) return;
        by->match_damage += amount;  // (toward taking part: took_part)
    } else if (!city_battle_foes(*by, victim)) {
        return;
    }
    victim.assists.hit(attacker, amount, tick_, credit_profession(*by), assist_window_ticks());
}

bool GameServer::city_battle_foes(const Client& by, const Client& victim) const {
    // A city battle's player fighting another side's fighter, a player's or a
    // bot's (bug report 326: these taught nothing). Its bots earn nothing.
    return !conquest_ && city_battle_ && !by.bot && by.battle_side >= 0 && victim.battle_side >= 0 &&
           by.battle_side != victim.battle_side;
}

void GameServer::set_npc_pose(uint32_t entity, uint8_t pose) {
    if (Npc* npc = find_npc(entity)) npc->pose = pose;
}

void GameServer::set_npc_scale(uint32_t entity, double scale) {
    if (Npc* npc = find_npc(entity)) npc->scale = uint8_t(std::clamp<long>(std::lround(scale * 100), 10, 255));
}

double GameServer::heal(Client& client, double amount, double* given) {
    if (client.life != Life::alive || amount <= 0) return 0;
    const double before = client.health;
    client.health = std::min(client.stats.max_health,
                             client.health + amount * std::max(0.0, client.stats.healing_received));
    const double healed = client.health - before;
    // What enemies took, given back first (no more than is missing: rest and
    // a medpack give health back too).
    const double owed = std::min(client.enemy_hurt, std::max(0.0, client.stats.max_health - before));
    const double counted = std::min(owed, healed);
    client.enemy_hurt = owed - counted;
    // Everything given back teaches, whatever took it (bug report 246).
    if (given != nullptr) *given += healed;
    return healed;
}

void GameServer::heal_npc(uint32_t entity, double amount) {
    if (Npc* npc = find_npc(entity); npc && npc->life == Life::alive && amount > 0) {
        npc->health = std::min(npc->max_health, npc->health + amount);
    }
}

void GameServer::set_npc_invulnerable(uint32_t entity, bool on) {
    if (Npc* npc = find_npc(entity)) npc->invulnerable = on;
}

void GameServer::set_npc_ward(uint32_t entity, bool on) {
    std::erase(wards_, entity);
    if (on && entity != 0) wards_.push_back(entity);
}

bool GameServer::npc_invulnerable(uint32_t entity) const {
    const Npc* npc = find_npc(entity);
    return npc != nullptr && npc->invulnerable;
}

std::vector<uint32_t> GameServer::players() const {
    std::vector<uint32_t> out;
    for (const Client& client : clients_) {
        if (!client.bot) out.push_back(client.entity);
    }
    return out;
}

void GameServer::raise_quest_event(const std::string& name, const std::vector<uint32_t>& players) {
    // (As a console's: everyone aboard an instance, the instance's id its detail.)
    const std::string detail = config_.instance ? config_.instance->id : std::string();
    for (Client& c : clients_) {
        if (c.bot) continue;
        if (config_.instance || std::find(players.begin(), players.end(), c.entity) != players.end()) {
            quest_event(c, name, detail);
        }
    }
}

void GameServer::respawn_npc(uint32_t entity, Vec3 position, double yaw) {
    detach_corpse_loot(entity);
    Npc* npc = find_npc(entity);
    if (!npc) return;
    constexpr double lift = 1.0;
    const MoveParams params;
    npc->life = Life::alive;
    npc->health = npc->max_health;
    npc->hidden = false;
    npc->pose = 0;
    npc->last_attacker = 0;
    npc->last_damaged_tick = 0;
    npc->assists.clear();
    npc->state = MoveState{};
    npc->state.position = world_.clamp(position);
    npc->state.position.y = world_.support_at(npc->state.position.x, npc->state.position.z,
                                              position.y + lift, params.step_up).height;
    if (npc->state.position.y < -1e8) {
        npc->state.position.y = world_.terrain().height_at(npc->state.position.x, npc->state.position.z);
    }
    npc->state.yaw = float(yaw);
    npc->state.grounded = true;
    npc->input = MoveInput{};
    npc->home = npc->state.position;
    npc->fallen = 0;
    npc->input.yaw = float(yaw);
    ++npc->spawn_count;
    CharacterStats own = stats_for(npc->loadout, config_.base_stats);
    reset_loadout(npc->state, npc->loadout, own);
}

void GameServer::set_npc_gate(uint32_t entity, std::shared_ptr<const QuestGate> gate) {
    if (Npc* npc = find_npc(entity)) npc->gate = std::move(gate);
}

bool GameServer::gate_open(const QuestGate* gate, uint32_t entity) const {
    if (gate == nullptr || gate->steps.empty()) return true;
    const Client* c = find(entity);
    if (c == nullptr) {
        const uint32_t owner = companion_owner_of(entity);
        if (owner == 0) return true;  // (an escort's person, another NPC)
        c = find(owner);
        if (c == nullptr) return false;
    }
    if (c->gate_steps_tick != tick_) {
        // Theirs and their group's here (as kill_party finds them, at any range).
        c->gate_steps.clear();
        const auto add = [&](const Client& who) {
            for (const QuestProgress& p : who.quests) {
                if (!p.done) c->gate_steps.emplace_back(p.id, p.step);
            }
        };
        add(*c);
        if (c->group_present && groups_) {
            if (const std::optional<GroupView> group = groups_->group_of(c->name)) {
                for (const Client& other : clients_) {
                    if (&other != c && other.group_present &&
                        std::find(group->members.begin(), group->members.end(), other.name) != group->members.end()) {
                        add(other);
                    }
                }
            }
        }
        c->gate_steps_tick = tick_;
    }
    for (const auto& step : gate->steps) {
        if (std::find(c->gate_steps.begin(), c->gate_steps.end(), step) != c->gate_steps.end()) return true;
    }
    return false;
}

void GameServer::set_npc_hidden(uint32_t entity, bool hidden) {
    if (hidden) {
        detach_corpse_loot(entity);
    }
    if (Npc* npc = find_npc(entity)) npc->hidden = hidden;
}

void GameServer::set_vendors(std::vector<net::Vendor> vendors) {
    vendors_ = std::move(vendors);
    town_vendors_ = vendors_.size();
    vendors_.insert(vendors_.end(), civic_services_.begin(), civic_services_.end());
}

void GameServer::award_credits(uint32_t entity, int64_t credits) {
    if (credits == 0) return;
    Client* client = find(entity);
    if (!client) return;
    client->credits = std::max<int64_t>(0, client->credits + credits);
    if (store_ != nullptr && client->character != 0) {
        try {
            store_->update_economy(client->character, client->credits, client->faction_points,
                                   client->experience, int(client->loadout));
        } catch (const std::exception& error) {
            say(std::format("credits persist error: {}", error.what()));
        }
    }
}

void GameServer::set_corpse_loot(uint32_t npc_entity, uint32_t owner_entity, const std::string& name, Vec3 position,
                                 std::vector<net::LootItemEntry> items) {
    clear_corpse_loot(npc_entity);
    if (items.empty()) return;
    // Clothing, meals and structure kits drop Standard: their grade is a craft's.
    for (net::LootItemEntry& e : items) {
        const ItemDef* def = config_.catalog ? config_.catalog->find(e.def_id) : nullptr;
        if (def != nullptr && crafted_grade_only(*def)) e.grade = ItemGrade::standard;
    }
    corpse_loots_.push_back({npc_entity, owner_entity, name, position, std::move(items)});
    corpse_loots_.back().expires = now_ + corpse_loot_seconds;
    corpse_loots_.back().remains = remains_of(npc_entity);
    // Already harvested where it fell (a Forager's Field Dresser).
    if (const auto it = std::find(dressed_corpses_.begin(), dressed_corpses_.end(), npc_entity); it != dressed_corpses_.end()) {
        corpse_loots_.back().harvested = true;
        dressed_corpses_.erase(it);
    }
}

net::Remains GameServer::remains_of(uint32_t npc_entity) const {
    const Npc* n = find_npc(npc_entity);
    if (n == nullptr || (n->actor_kind != 2 && n->actor_kind != 3)) return net::Remains::none;
    if (n->look >= 1 && size_t(n->look) <= looks_.size() && mechanical_look(looks_[size_t(n->look) - 1])) {
        return net::Remains::salvage;
    }
    return n->actor_kind == 2 ? net::Remains::organic : net::Remains::none;
}

bool GameServer::npc_has_loot(uint32_t npc_entity) const {
    return std::any_of(corpse_loots_.begin(), corpse_loots_.end(), [npc_entity](const CorpseLoot& c) {
        return c.npc_entity == npc_entity && !c.items.empty();
    });
}

void GameServer::clear_corpse_loot(uint32_t npc_entity) {
    std::erase_if(corpse_loots_, [npc_entity](const CorpseLoot& c) { return c.npc_entity == npc_entity; });
}

void GameServer::detach_corpse_loot(uint32_t npc_entity) {
    std::erase_if(corpse_loots_, [npc_entity](const CorpseLoot& c) {
        return c.npc_entity == npc_entity && c.items.empty();
    });
    for (CorpseLoot& c : corpse_loots_) {
        if (c.npc_entity != npc_entity) continue;
        for (LootRoll& r : loot_rolls_) {
            if (r.corpse == npc_entity) r.corpse = next_loot_id_;
        }
        c.npc_entity = next_loot_id_++;
        if (next_loot_id_ == 0) next_loot_id_ = 0xF0000000u;
        c.harvested = true;  // the body's gone: nothing left to harvest
    }
}

void GameServer::npc_melee(uint32_t attacker_entity, uint32_t victim_entity, double raw_damage, DamageType type) {
    if (Client* victim = find(victim_entity)) {
        if (victim->life == Life::alive) damage(*victim, raw_damage, type, attacker_entity);
    } else if (Npc* npc = find_npc(victim_entity); npc && npc->life == Life::alive) {
        damage_npc(*npc, raw_damage, type, attacker_entity);  // (another NPC: a companion, say)
    }
}

int64_t GameServer::award_xp(uint32_t entity, int64_t xp, const std::string& profession, int content_level) {
    Client* client = find(entity);
    if (!client || xp <= 0) return 0;
    const XpSource xp_from(*this, "kill");
    client->experience += xp;
    int64_t paid = 0;
    if (const std::string held = profession.empty() ? credit_profession(*client) : profession; !held.empty()) {
        // (A Tactician's kill 125%, for the wait between throws: 4.5.)
        paid = earn_profession_xp(*client, held, held == "tactician" ? xp * 5 / 4 : xp, false, content_level);
        companion_share_xp(*client, held, xp, content_level);  // (bug report 129)
    } else {
        paid = route_xp(*client, xp, false, content_level);
    }
    if (store_ != nullptr && client->character != 0) {
        try {
            store_->update_economy(client->character, client->credits, client->faction_points,
                                   client->experience, int(client->loadout));
        } catch (const std::exception&) {
        }
    }
    return paid;
}

void GameServer::steer_npc(uint32_t entity, const MoveInput& input) {
    for (Npc& npc : npcs_) {
        if (npc.entity == entity) {
            npc.input = input;
            if (npc.actor_kind <= 1) {
                npc.input.buttons &= MoveInput::sprint | MoveInput::jump;  // citizens don't fight
            }
        }
    }
}

std::vector<uint32_t> GameServer::npcs() const {
    std::vector<uint32_t> ids;
    for (const Npc& npc : npcs_) {
        ids.push_back(npc.entity);
    }
    return ids;
}

void GameServer::set_state(uint32_t entity, const MoveState& state) {
    if (Client* client = find(entity)) {
        client->state = state;
    } else if (Npc* npc = find_npc(entity)) {
        npc->state = state;
    }
}

double GameServer::health_of(uint32_t entity) const {
    const Client* client = find(entity);
    return client ? client->health : 0;
}

double GameServer::shield_of(uint32_t entity) const {
    const Client* client = find(entity);
    return client ? client->shield : 0;
}

bool GameServer::alive(uint32_t entity) const {
    if (const Client* client = find(entity)) return client->life == Life::alive;
    if (!escortee(entity)) return false;
    const Npc* npc = find_npc(entity);
    return npc != nullptr && npc->life == Life::alive && !npc->hidden;
}

std::vector<uint32_t> GameServer::escort_targets() const {
    std::vector<uint32_t> out;
    for (const Client& client : clients_) {
        for (const EscortRun& run : client.escorts) {
            if (run.entity != 0) out.push_back(run.entity);
        }
    }
    out.insert(out.end(), wards_.begin(), wards_.end());
    return out;
}

bool GameServer::escortee(uint32_t entity) const {
    if (entity == 0) return false;
    if (std::find(wards_.begin(), wards_.end(), entity) != wards_.end()) return true;
    for (const Client& client : clients_) {
        for (const EscortRun& run : client.escorts) {
            if (run.entity == entity) return true;
        }
    }
    return false;
}

std::optional<net::EntityState> GameServer::describe(uint32_t entity) const {
    const Client* client = find(entity);
    return client ? std::optional(describe(*client)) : std::nullopt;
}

std::optional<PlayerProfile> GameServer::profile_of(uint32_t entity) const {
    const Client* client = find(entity);
    if (client == nullptr) {
        return std::nullopt;
    }
    return PlayerProfile{client->species, client->gender, client->appearance};
}

void GameServer::set_player_profile(uint32_t entity, const PlayerProfile& profile) {
    Client* client = find(entity);
    if (client == nullptr) {
        return;
    }
    client->species = profile.species;
    client->gender = profile.gender;
    if (!profile.appearance.empty()) {
        client->appearance = profile.appearance;
    }
    client->stats = stats_for(loadout_of(*client), client->species, config_.base_stats);
    if (client->life == Life::waiting || client->health <= 0 || client->health > client->stats.max_health) {
        client->health = client->stats.max_health;
    }
}

std::optional<PlayerProgress> GameServer::progress_of(uint32_t entity) const {
    const Client* client = find(entity);
    if (client == nullptr) return std::nullopt;
    return PlayerProgress{client->credits, client->faction_points, client->experience, client->professions};
}

std::optional<PlayerProgress> GameServer::saved_progress(const std::string& name) const {
    for (const Client& c : clients_) {
        if (c.name == name && c.character != 0) return progress_of(c.entity);
    }
    if (store_ == nullptr) return std::nullopt;
    try {
        const auto saved = store_->find_by_name(name);
        if (!saved) return std::nullopt;
        // (With their perks: a battle shown it goes by them, bug report 192.)
        return PlayerProgress{saved->credits, saved->faction_points, saved->experience,
                              stored_professions(saved->id)};
    } catch (const std::exception& error) {
        say(std::format("can't read {}'s progress: {}", name, error.what()));
        return std::nullopt;
    }
}

bool GameServer::set_player_progress(uint32_t entity, const PlayerProgress& progress) {
    Client* client = find(entity);
    if (client == nullptr) return false;
    client->credits = progress.credits;
    client->faction_points = progress.faction_points;
    client->experience = progress.experience;
    if (client->professions != progress.professions) {
        client->professions = progress.professions;
        ++client->profession_rev;  // (its ProfessionSync: the "+N XP" the client shows)
        client->profession_sync_tick = 0;
    }
    return true;
}

bool GameServer::set_player_progress(const std::string& name, const PlayerProgress& progress) {
    const std::optional<uint32_t> entity = entity_named(name);
    return entity && set_player_progress(*entity, progress);
}

net::EntityState GameServer::describe(const Client& c) const {
    net::EntityState out;
    out.id = c.entity;
    out.state = c.state;
    out.health = float(c.health);
    out.max_health = float(c.stats.max_health);
    out.shield = float(c.shield);
    out.max_shield = float(c.stats.shield_capacity);
    out.life = c.life;
    out.spawn_count = c.spawn_count;
    out.team = int8_t(c.team);
    out.loadout = uint8_t(c.loadout);
    out.kills = c.kills;
    out.deaths = c.deaths;
    out.captures = c.captures;
    out.actor_kind = 0;
    out.species = uint8_t(c.species);
    out.gender = uint8_t(c.gender);
    out.name = c.name;
    out.appearance = c.appearance;
    out.quiet = c.stats.radar_quiet > 0;
    out.bot = c.bot || c.bot_ticketed;
    out.gm = c.gm;
    out.pvp_side = conquest_ || !c.pvp.flagged() ? int8_t(-1) : int8_t(c.pvp.side);  // docs/CITY_BATTLES.md
    if (!c.custom_loadouts.empty()) {
        const Loadout& lo = loadout_of(c);
        if (const WeaponDef* w = weapon_in_slot(lo, c.state.combat.weapon)) {
            out.weapon_model = w->model;
            out.anim_set = w->anim_set;
            out.combo = w->combo;
            out.saber = w->saber_color;
        }
        if (c.loadout < c.worn_per_loadout.size()) {
            out.worn = c.worn_per_loadout[c.loadout];
        }
    } else if (config_.catalog != nullptr) {
        out.worn = plain_clothes(*config_.catalog, c.species, c.gender);  // a bot's, or a guest's: plain clothes
    }
    return out;
}

const Loadout& GameServer::loadout_of(const Client& client) const {
    if (!client.custom_loadouts.empty()) {
        return client.custom_loadouts[std::min(client.loadout, client.custom_loadouts.size() - 1)];
    }
    if (config_.battlefield && client.team >= 0) {
        const auto& loadouts = config_.battlefield->team(client.team).loadouts;
        return loadouts[std::min(client.loadout, loadouts.size() - 1)];
    }
    return config_.loadout;
}

void GameServer::scrub_item_from_loadouts(Client& client, uint64_t item_id) {
    if (store_ == nullptr || client.character == 0 || item_id == 0) return;
    for (CharacterLoadout& cl : client.char_loadouts) {
        bool changed = false;
        if (cl.primary_id == item_id) { cl.primary_id = 0; changed = true; }
        if (cl.sidearm_id == item_id) { cl.sidearm_id = 0; changed = true; }
        if (cl.secondary_id == item_id) { cl.secondary_id = 0; changed = true; }
        for (auto git = cl.gear_ids.begin(); git != cl.gear_ids.end();) {
            if (git->second == item_id) { git = cl.gear_ids.erase(git); changed = true; } else { ++git; }
        }
        for (auto ait = cl.appearance_ids.begin(); ait != cl.appearance_ids.end();) {
            if (ait->second == item_id) { ait = cl.appearance_ids.erase(ait); changed = true; } else { ++ait; }
        }
        if (changed) {
            store_->save_loadout(client.character, cl);
        }
    }
    scrub_item_from_ship_loadouts(client, item_id);
}

void GameServer::rebuild_client_loadouts(Client& client) {
    if (config_.catalog == nullptr) {
        return;
    }
    client.custom_loadouts.clear();
    client.worn_per_loadout.clear();
    for (const CharacterLoadout& cl : client.char_loadouts) {
        client.custom_loadouts.push_back(
            config_.catalog->build_loadout(cl, client.items, client.species));
        apply_professions(client, cl, client.custom_loadouts.back());
        // Standard rounds come from the Std Ammo slot's stack, or there are
        // none (bug report 189); plain heavy warheads aren't counted.
        require_standard_ammo(client.custom_loadouts.back());
        if (!conquest_) {
            unlimited_world_ammo(client.custom_loadouts.back());  // (a match keeps Battlefront's loads)
        }
        client.worn_per_loadout.push_back(
            resolve_worn_models(*config_.catalog, cl, client.items, client.species, client.gender));
    }
    if (!client.custom_loadouts.empty() && client.loadout >= client.custom_loadouts.size()) {
        client.loadout = 0;
    }
}

void GameServer::save_character_loadout(Client& client, CharacterLoadout clean) {
    if (conquest_ || store_ == nullptr || config_.catalog == nullptr || client.character == 0 ||
        clean.slot_index < 0 || clean.slot_index >= max_character_loadouts) {
        return;
    }
    // Owned, and (a marked item) at a level the character has reached.
    const auto owns = [&](uint64_t id) {
        if (id == 0) return true;
        const auto it = std::find_if(client.items.begin(), client.items.end(),
                                     [id](const ItemInstance& inst) { return inst.id == id; });
        if (it == client.items.end()) return false;
        const ItemDef* def = config_.catalog->find(it->def_id);
        if (def != nullptr && !species_can_use(*def, client.species)) {
            notify(client.entity, std::format("Only a {} can use {}.",
                                              species_def(def->species.front()).display_name,
                                              def->display_name));
            return false;
        }
        // A weapon of a profession not open to them (a lightsaber
        // before the Force is: docs/JEDI.md, J4).
        if (def != nullptr && def->kind == ItemKind::weapon && config_.professions != nullptr) {
            const ProfessionDef* line =
                config_.professions->for_archetype(weapon_archetype_info(def->archetype).id);
            if (line != nullptr && !profession_open(client, line->id)) {
                notify(client.entity, std::format("{} needs the {} profession.", def->display_name, line->name));
                return false;
            }
        }
        if (def == nullptr || config_.professions == nullptr ||
            can_use_mark(*config_.professions, *def, it->mark, client.professions)) {
            return true;
        }
        notify(client.entity, std::format("{} needs level {}.", item_display_name(*def, it->mark),
                                          mark_level(it->mark)));
        return false;
    };
    // Stage 12: the Companion Slot keeps a companion from their datapad.
    if (!clean.companion.empty() &&
        std::none_of(client.spec.companions.begin(), client.spec.companions.end(), [&](const CompanionRecord& r) {
            return std::to_string(r.id) == clean.companion;
        })) {
        clean.companion.clear();
    }
    // Each item only where it fits: the gear, or (worn things) the
    // cosmetic override.
    const auto fits = [&](uint64_t item_id, std::string_view slot, bool appearance) {
        const auto it = std::find_if(client.items.begin(), client.items.end(),
                                     [&](const ItemInstance& inst) { return inst.id == item_id; });
        const ItemDef* def = it == client.items.end() ? nullptr : config_.catalog->find(it->def_id);
        return def == nullptr || item_fits_slot(*def, slot, appearance);
    };
    const auto keep_weapon = [&](uint64_t& id, std::string_view slot) {
        if (!owns(id) || !fits(id, slot, false)) id = 0;
    };
    keep_weapon(clean.primary_id, "primary");
    keep_weapon(clean.sidearm_id, "sidearm");
    keep_weapon(clean.secondary_id, "secondary");
    std::set<uint64_t> worn;  // (one ring can't be on both hands)
    for (auto it = clean.gear_ids.begin(); it != clean.gear_ids.end();) {
        if (!owns(it->second) || !fits(it->second, it->first, false) || !worn.insert(it->second).second) {
            it = clean.gear_ids.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = clean.appearance_ids.begin(); it != clean.appearance_ids.end();) {
        if (!owns(it->second) || !fits(it->second, it->first, true)) {
            it = clean.appearance_ids.erase(it);
        } else {
            ++it;
        }
    }
    // Hidden override slots (bug report 318): only the worn ones and the bodysuit's.
    std::erase_if(clean.appearance_hidden,
                  [](const std::string& slot) { return !is_worn_slot(slot) && slot != full_body_slot; });
    // Bug report 189: a blank slot first given a weapon, with nothing in its
    // Std Ammo slot, takes the biggest plain stack carried, so its guns fire
    // (a new character's starter kit fills only its first loadout; the
    // one-time grant filled every slot of those made before). Once a slot
    // has its weapons, what's in its Std Ammo slot is left as saved.
    if (!clean.gear_ids.contains("ammo_standard") &&
        (clean.primary_id != 0 || clean.sidearm_id != 0 || clean.secondary_id != 0)) {
        const auto before = std::find_if(client.char_loadouts.begin(), client.char_loadouts.end(),
                                         [&](const CharacterLoadout& cl) { return cl.slot_index == clean.slot_index; });
        const bool blank = before == client.char_loadouts.end() ||
                           (before->primary_id == 0 && before->sidearm_id == 0 && before->secondary_id == 0 &&
                            !before->gear_ids.contains("ammo_standard"));
        const ItemInstance* plain = nullptr;
        for (const ItemInstance& inst : client.items) {
            if (inst.def_id == standard_ammo_item && inst.quantity > 0 &&
                (plain == nullptr || inst.quantity > plain->quantity)) {
                plain = &inst;
            }
        }
        if (blank && plain != nullptr) clean.gear_ids["ammo_standard"] = plain->id;
    }
    if (clean.name.empty()) {
        clean.name = "Loadout " + std::to_string(clean.slot_index + 1);
    }
    sync_client_ammo(client, true);
    store_->save_loadout(client.character, clean);
    client.char_loadouts = loadout_slots(*store_, client.character);
    rebuild_client_loadouts(client);
    ++client.inventory_rev;
    client.last_sync_tick = 0;
    if (client.loadout < client.char_loadouts.size() &&
        client.char_loadouts[client.loadout].slot_index == clean.slot_index) {
        client.stats = stats_for(loadout_of(client), client.species, config_.base_stats);
        client.health = std::min(client.health, client.stats.max_health);
        reset_soldier_weapons(client);
    }
    loadout_quest_events(client, clean);
}

void GameServer::copy_character_loadout(Client& client, int64_t from, int64_t to) {
    if (conquest_ || store_ == nullptr || config_.catalog == nullptr || client.character == 0) return;
    if (from < 0 || to < 0 || from >= max_character_loadouts || to >= max_character_loadouts) return;
    if (from == to) {
        notify(client.entity, "A loadout can't be copied onto itself.");
        return;
    }
    // Each by its slot (an unsaved one: empty, "Loadout N").
    const auto saved = [&](int64_t slot) {
        for (const CharacterLoadout& cl : client.char_loadouts) {
            if (cl.slot_index == int(slot)) return cl;
        }
        CharacterLoadout blank;
        blank.slot_index = int(slot);
        blank.name = "Loadout " + std::to_string(slot + 1);
        return blank;
    };
    // Every slot of the source, under the target's own name. An item can
    // be in any number of loadouts at once (only a ring on both hands of
    // one is refused), so nothing moves: both now refer to the same items.
    CharacterLoadout copy = saved(from);
    const std::string source_name = copy.name;
    const std::string target_name = saved(to).name;
    copy.slot_index = int(to);
    copy.name = target_name;
    save_character_loadout(client, std::move(copy));
    notify(client.entity, std::format("Copied {}'s gear into {}.", source_name, target_name));
}

void GameServer::send_inventory_sync(Client& client) {
    net::InventorySync sync;
    sync.revision = client.inventory_rev;
    sync.items = client.items;
    sync.loadouts = client.char_loadouts;
    sync.ship_loadouts = client.ship_loadouts;
    sync.resolved_loadouts = client.custom_loadouts;
    sync.bank_credits = client.bank_credits;
    sync.bank_items = client.bank_items;
    sync.reputation = client.reputation;
    sync.slot_spin = client.slot_spin;
    sync.roulette_spin = client.roulette_spin;
    sync.beacon_planet = client.beacon.planet;
    sync.beacon_starport = client.beacon.starport;
    sync.beacon_here = client.beacon_here;
    send(client.endpoint, sync);
    client.last_sync_tick = tick_;
}

void GameServer::update(double now) {
    if (!started_) {
        started_ = true;
        next_tick_time_ = now;
        next_save_time_ = now + config_.save_interval;
    } else if (const double gap = now - now_; gap > unheard_gap) {
        // Not updated a while (bug report 332: the loop every planet shares
        // held up 8.6 s as a city battle's bots were let go): it wasn't
        // listening then, so that time isn't its clients' silence. Only the
        // time it listened through counts toward client_timeout; else
        // everyone was dropped as it came back, those whose packets of that
        // time weren't still waiting (the socket's buffer full) at once, as
        // GameClient::update does for the server.
        for (Client& client : clients_) client.last_heard += gap - unheard_gap;
    }
    now_ = now;
    chat_->update(now);
    std::erase_if(corpse_loots_, [now](const CorpseLoot& c) { return c.expires > 0 && now >= c.expires; });
    receive(now);
    if (!loot_rolls_.empty()) update_loot_rolls();
    const double dt = 1 / config_.tick_rate;
    if (now - next_tick_time_ > 0.25) {
        next_tick_time_ = now;  // stalled (e.g. a debugger): don't try to catch up
    }
    while (now >= next_tick_time_) {
        step();
        next_tick_time_ += dt;
    }
    update_structures();
    update_resource_spawns();
    drop_silent(now);
    if (now >= next_save_time_) {
        save_all();
        next_save_time_ = now + config_.save_interval;
    }
}

void GameServer::receive(double now) {
    while (auto datagram = link_.receive()) {
        try {
            handle(datagram->from, *datagram, now);
        } catch (const net::PacketError& error) {
            say(std::format("dropped a packet from {}: {}", datagram->from.to_string(), error.what()));
        }
    }
}

void GameServer::handle(const net::Endpoint& from, const net::Datagram& datagram, double now) {
    const net::Message message = net::decode(datagram.data);
    Client* client = find(from);
    if (const auto* hello = std::get_if<net::Hello>(&message)) {
        if (client == nullptr) {
            client = join(from, *hello);
            if (client == nullptr) {
                return;
            }
            if (on_join) {
                const uint32_t entity = client->entity;
                on_join(entity, client->name);
                client = find(entity);
            }
            // (Bots are never on it: hosted, with no accounts to tell them
            // by, a city battle's 32 each came online on the chat.)
            if (client != nullptr && !client->name.empty() && !client->bot && !client->bot_ticketed &&
                (chat_member ? chat_member(client->name) : !config_.auth_key || client->account != 0)) {
                // On the chat: the last few lines said (of those they may
                // read), and (first on any of the process's servers) that
                // they came online.
                social_arrive(*client);  // (their ignores: the lines below leave those out)
                const std::vector<ChatLine> recent =
                    chat_->since_for(client->name, 0, 8, groups_->social(client->name).ignores);
                const uint32_t latest = chat_->latest();
                chat_->arrive(client->name);
                client->chat_present = true;
                client->chat_acked = recent.empty() ? latest : recent.front().id - 1;
                client->chat_sent = client->chat_acked;
                group_arrive(*client);
            }
        }
        // Also answers a repeated Hello whose Welcome was lost.
        net::Welcome welcome{client->entity, config_.tick_rate, tick_, client->character, recruiters_, factions_,
                             looks_, quartermasters_,
                             std::vector<net::Vendor>(vendors_.begin(), vendors_.begin() + std::ptrdiff_t(town_vendors_)),
                             quest_npcs_, mission_terminals_, workbenches_,
                             client->admin ? battle_choices_ : std::vector<net::BattleChoice>{}};
        for (size_t i = 0; i < world_hangar_.pads.size() && i < town_pads_; ++i) {
            // (The starports'; a player city's, clients take from its
            // structures, and a city ship's, they lift.)
            const ShipPad& pad = world_hangar_.pads[i];
            welcome.pads.push_back({pad.position, float(pad.yaw), float(pad.half_width), float(pad.half_length)});
        }
        send(from, welcome);
    }
    if (client == nullptr) {
        return;  // not connected: ignore everything but Hello
    }
    client->last_heard = now;
    if (const auto* batch = std::get_if<net::InputBatch>(&message)) {
        client->snapshot_ack = std::max(client->snapshot_ack, batch->snapshot_ack);
        // Batches overlap: keep only inputs newer than any already seen.
        uint32_t newest = client->queue.empty() ? client->last_input : client->queue.back().sequence;
        for (const MoveInput& input : batch->inputs) {
            if (input.sequence > newest && std::isfinite(input.yaw) && std::isfinite(input.pitch) &&
                std::isfinite(input.view_tick)) {
                client->queue.push_back(input);
                newest = input.sequence;
            }
        }
        while (client->queue.size() > config_.max_queued_inputs) {
            client->queue.pop_front();
        }
    } else if (const auto* request = std::get_if<net::SpawnRequest>(&message)) {
        // Alive, a bot on foot aboard a capital ship (Orbital Assault,
        // GameClient::redeploy) goes back to spawn at a post on the ground.
        // From its own ship's hangar (a pilot no pad came free for) at no
        // ticket's cost: waiting there for good, it never died, so never
        // spawned again, and its side drained into its hangar. From the
        // enemy's (a boarder done there) as a death, its ticket spent, as a
        // player would leave: boarders that stayed drained their side into
        // the enemy's ship (Bot::update). Anyone else alive, it's ignored.
        if (client->life == Life::alive) {
            if (!(client->bot || client->bot_ticketed) || !conquest_ || client->state.vehicle >= 0 ||
                client->team < 0 || client->team > 1) {
                return;
            }
            const Battlefield& field = conquest_->battlefield();
            int ship = -1;
            for (const CapitalShip& s : field.capital_ships) {
                if (s.contains(client->state.position)) ship = s.team;
            }
            if (field.mode != GameMode::orbital_assault || ship < 0 || request->post >= field.posts.size() ||
                field.posts[request->post].aboard) {
                return;
            }
            if (ship == client->team) {
                return_to_waiting(*client);
                ++space_tally_[size_t(client->team)].out.pilots_redeployed;
            } else {
                kill(*client, 0);
                ++space_tally_[size_t(client->team)].out.boarders_redeployed;
                return;  // (its next spawn asked for as after any death)
            }
        }
        client->wants_spawn = *request;
    } else if (const auto* queue = std::get_if<net::QueueRequest>(&message)) {
        // Joining a queue takes standing at a War Terminal (the mode asked
        // for says ground or space battles); leaving doesn't. A city battle's
        // terminals are gone while it's on.
        const net::Recruiter* terminal = nullptr;
        if (queue->team >= 0 && war_zone(client->state.position)) {
            notify(client->entity, "The town's services are closed during the battle.");
            return;
        }
        // (A player city's War Terminals too, Township and up.)
        const std::vector<net::Recruiter> city_terminals =
            queue->team >= 0 ? city_war_terminals() : std::vector<net::Recruiter>{};
        for (const std::vector<net::Recruiter>* list : {&std::as_const(recruiters_), &city_terminals}) {
            for (const net::Recruiter& r : *list) {
                const Vec3 d = client->state.position - r.position;
                if (std::hypot(d.x, d.z) <= r.radius + 1 && std::abs(d.y) <= (list == &recruiters_ ? 1e9 : 3.0)) {
                    terminal = &r;
                    break;
                }
            }
            if (terminal != nullptr) break;
        }
        if (on_queue && !client->transfer && (queue->team < 0 || (client->life == Life::alive && terminal))) {
            const uint8_t kind = terminal ? uint8_t(terminal->kind) : uint8_t(net::Recruiter::ground);
            on_queue(client->entity, queue->team, queue->mode, kind, client->admin ? queue->battlefield : std::string());
            if (queue->team >= 0) {
                quest_event(*client, "queue", net::Recruiter::queues_space(kind, queue->mode) ? "space" : "ground");
            }
        }
    } else if (const auto* ack = std::get_if<net::InventoryAck>(&message)) {
        if (ack->revision == client->inventory_rev) {
            client->acked_inventory_rev = ack->revision;
        }
    } else if (const auto* career_ack = std::get_if<net::CareerAck>(&message)) {
        if (career_ack->revision == client->career_rev) {
            client->acked_career_rev = career_ack->revision;
        }
    } else if (const auto* structure_ack = std::get_if<net::StructureAck>(&message)) {
        if (structure_ack->revision == structures_rev_) {
            client->acked_structures_rev = structure_ack->revision;
        }
    } else if (const auto* manage = std::get_if<net::StructureRequest>(&message)) {
        if (!client->bot) handle_structure_request(*client, *manage);
    } else if (const auto* decor_request = std::get_if<net::DecorRequest>(&message)) {
        if (!client->bot) handle_decor_request(*client, *decor_request);
    } else if (const auto* decor_edit = std::get_if<net::DecorEdit>(&message)) {
        if (!client->bot) handle_decor_edit(*client, *decor_edit);
    } else if (const auto* container = std::get_if<net::ContainerRequest>(&message)) {
        if (!client->bot) handle_container_request(*client, *container);
    } else if (const auto* vendor = std::get_if<net::VendorRequest>(&message)) {
        if (!client->bot) handle_vendor_request(*client, *vendor);  // H9
    } else if (const auto* city_quest = std::get_if<net::CityQuestRequest>(&message)) {
        if (!client->bot) handle_city_quest_request(*client, *city_quest);  // H12
    } else if (const auto* resources = std::get_if<net::ResourceRequest>(&message)) {
        if (!client->bot) handle_resource_request(*client, *resources);
    } else if (const auto* targeting = std::get_if<net::TargetRequest>(&message)) {
        handle_target_request(*client, *targeting);
    } else if (const auto* place = std::get_if<net::StructurePlaceRequest>(&message)) {
        // A deed used, a structure moved or a Game Master's built: checked
        // as its ghost moves, then done.
        if (!client->bot) send(client->endpoint, place_request(*client, *place));
    } else if (const auto* hub_edit_request = std::get_if<net::HubEditRequest>(&message)) {
        // The placement editor (docs/HUB_EDITOR.md).
        if (!client->bot) send(client->endpoint, hub_edit(*client, *hub_edit_request));
    } else if (const auto* profession_ack = std::get_if<net::ProfessionAck>(&message)) {
        if (profession_ack->revision == client->profession_rev) {
            client->acked_profession_rev = profession_ack->revision;
        }
    } else if (const auto* quest_ack = std::get_if<net::QuestAck>(&message)) {
        if (quest_ack->revision == client->quest_rev) {
            client->acked_quest_rev = quest_ack->revision;
        }
    } else if (const auto* quest = std::get_if<net::QuestRequest>(&message)) {
        handle_quest_request(*client, *quest);  // (a city battle's area: what it closes, it says: bug report 193)
    } else if (const auto* sabacc_ack = std::get_if<net::SabaccAck>(&message)) {
        if (sabacc_ack->revision == client->sabacc_rev) {
            client->acked_sabacc_rev = sabacc_ack->revision;
        }
    } else if (const auto* arcade_ack = std::get_if<net::ArcadeAck>(&message)) {
        if (arcade_ack->revision == client->arcade.revision) {
            client->acked_arcade_rev = arcade_ack->revision;
        }
    } else if (const auto* arcade_input = std::get_if<net::ArcadeInput>(&message)) {
        handle_arcade_input(*client, *arcade_input);
    } else if (const auto* group_ack = std::get_if<net::GroupAck>(&message)) {
        if (group_ack->revision == client->group_rev) {
            client->acked_group_rev = group_ack->revision;
        }
    } else if (const auto* social_ack = std::get_if<net::SocialAck>(&message)) {
        if (social_ack->revision == client->social_rev) {
            client->acked_social_rev = social_ack->revision;
        }
    } else if (const auto* group_request = std::get_if<net::GroupRequest>(&message)) {
        handle_group_request(*client, *group_request);
    } else if (const auto* crafting_ack = std::get_if<net::CraftingAck>(&message)) {
        if (crafting_ack->revision == client->crafting_rev) {
            client->acked_crafting_rev = crafting_ack->revision;
        }
    } else if (const auto* gather = std::get_if<net::GatherRequest>(&message)) {
        handle_gather_request(*client, *gather, now);
    } else if (const auto* craft = std::get_if<net::CraftRequest>(&message)) {
        handle_craft_request(*client, *craft);
    } else if (const auto* service = std::get_if<net::ServiceRequest>(&message)) {
        if (service->action == net::ServiceRequest::leave_match) {
            if (conquest_ && on_leave_match && !client->transfer) on_leave_match(client->entity);
        } else if (service->action == net::ServiceRequest::lift) {
            handle_lift(*client, service->amount);
        } else if (service->action == net::ServiceRequest::copy_loadout) {
            copy_character_loadout(*client, int64_t(service->item_id), service->amount);  // bug report 187
        } else if (service->action == net::ServiceRequest::save_ship_loadout) {
            save_ship_loadout(*client, service->id);  // docs/SHIPS.md
        } else if (service->action == net::ServiceRequest::summon_ship) {
            summon_ship(*client, service->amount);
        } else {
            handle_service_request(*client, *service);
        }
    } else if (const auto* spec_request = std::get_if<net::SpecialistRequest>(&message)) {
        handle_specialist_request(*client, *spec_request);  // Stage 12
    } else if (const auto* spec_ack = std::get_if<net::SpecialistAck>(&message)) {
        if (spec_ack->revision == client->spec.revision) {
            client->spec.acked = spec_ack->revision;
        }
    } else if (const auto* save_lo = std::get_if<net::SaveLoadoutRequest>(&message)) {
        save_character_loadout(*client, save_lo->loadout);
    } else if (const auto* sw = std::get_if<net::SwitchLoadoutRequest>(&message)) {
        if (city_spawn_screen(*client)) {
            // Bug report 209: a live city battle's fighter changes loadout
            // as in a queued battle, only on the spawn screen when they
            // respawn (take_spawn_loadout), never by the open world's switch.
            notify(client->entity, std::format("No loadout switching in the battle for {}: pick your loadout on the "
                                               "spawn screen when you respawn.",
                                               city_battle_->setup().town_name));
        } else if (!conquest_ && client->life == Life::alive && sw->slot < client->custom_loadouts.size() &&
            sw->slot != client->loadout) {
            client->switching_to = int(sw->slot);
            client->switch_remaining = loadout_switch_time;
            // Held still from the inputs after those already here: the
            // client stops moving as it asks (GameClient::switch_loadout).
            client->switch_from_input = (client->queue.empty() ? client->last_input : client->queue.back().sequence) + 1;
        }
    } else if (const auto* buy = std::get_if<net::ShopBuyRequest>(&message)) {
        if (war_zone(client->state.position)) {
            notify(client->entity, "The town's services are closed during the battle.");
        } else if (!conquest_ && store_ != nullptr && config_.catalog != nullptr && client->character != 0) {
            const ItemDef* def = config_.catalog->find(buy->def_id);
            // Finished gear its blueprint's quartermaster sells (docs/CRAFTING.md,
            // Finished gear): a town's (or guild's) by its town key, a war
            // faction's by its side (a neutral quartermaster: any side's).
            const ItemDef* bp = def != nullptr && !def->sold_with_blueprint.empty()
                                    ? config_.catalog->find(def->sold_with_blueprint)
                                    : nullptr;
            if (bp != nullptr) {
                const auto sells = [&](const net::Quartermaster& q) {
                    // (For credits at every quartermaster since 2026-12-28, whatever
                    // currency the buyer asked in: buy_quartermaster_gear.)
                    if (!bp->town.empty()) return q.town == bp->town;
                    const std::string qf = normalize_faction(q.faction);
                    return q.town.empty() && (qf == "neutral" || qf == bp->faction);
                };
                for (const net::Quartermaster& q : quartermasters_) {
                    const Vec3 d = client->state.position - q.position;
                    if (std::hypot(d.x, d.z) <= q.radius + 1.5 && sells(q)) {
                        buy_quartermaster_gear(*client, q, *def, *bp);
                        break;
                    }
                }
            } else if (def != nullptr && def->kind != ItemKind::junk) {
                const net::Quartermaster* matched_qm = nullptr;
                for (const net::Quartermaster& q : quartermasters_) {
                    const Vec3 d = client->state.position - q.position;
                    if (std::hypot(d.x, d.z) > q.radius + 1.5) continue;
                    // A Sabacc card (they're scattered) or a native's bodysuit,
                    // from a quartermaster that offers it ([offer]).
                    if (!def->offers.empty()) {
                        if (find_offer(*def, q.town) != nullptr) {
                            matched_qm = &q;
                            break;
                        }
                        continue;
                    }
                    // A city's blueprints from its own quartermaster, who sells nothing else.
                    if (!def->town.empty() || !q.town.empty()) {
                        if (def->town == q.town) {
                            matched_qm = &q;
                            break;
                        }
                        continue;
                    }
                    const std::string qf = normalize_faction(q.faction);
                    const bool faction_ok = def->faction == "neutral" || qf == "neutral" || def->faction == qf;
                    if (faction_ok) {
                        matched_qm = &q;
                        break;
                    }
                }
                const bool near_gear_vendor = std::any_of(vendors_.begin(), vendors_.end(),
                                                          [&](const net::Vendor& v) {
                    // Gear vendors sell supplies, enhancements and the basic weapons, armor and
                    // shields for Credits (gear_vendor_sells); garages sell vehicles.
                    if (barred_from(*client, v)) return false;  // (a city's ban, H8d)
                    if (!((v.kind == "gear_vendor" && gear_vendor_sells(*def)) ||
                          (v.kind == "garage" && def->kind == ItemKind::vehicle) ||
                          // A flight instructor's starships (docs/SHIPS.md Part 7).
                          (v.kind == "ship_dealer" && ship_dealer_sells(*def)))) {
                        return false;
                    }
                    const Vec3 d = client->state.position - v.position;
                    return std::hypot(d.x, d.z) <= v.radius + 1.5;
                });
                if (matched_qm != nullptr && is_token_vendor(matched_qm->town)) {
                    buy_token_ware(*client, *matched_qm, *def);
                } else if (matched_qm != nullptr && !matched_qm->town.empty()) {
                    buy_city_blueprint(*client, *matched_qm, *def);
                } else if ((buy->use_faction_points || def->quartermaster_ware) && matched_qm != nullptr) {
                    // (A quartermaster's ware, a war faction's emblem or the flight
                    // jacket: for credits alone, the owner, 2026-12-28.)
                    if (def->cost_faction_points <= 0 && !def->quartermaster_ware) {
                        notify(client->entity, def->display_name + " is not available for Faction Points");
                    } else {
                        const std::string qf = normalize_faction(matched_qm->faction);
                        const std::string rep_faction = def->faction != "neutral" ? def->faction : qf;
                        const int64_t rep_val = rep_faction != "neutral" && client->reputation.contains(rep_faction)
                                                    ? client->reputation.at(rep_faction)
                                                    : 0;
                        // A Game Master (docs/GM.md): any standing, for nothing.
                        const bool gm = client->gm;
                        if (!gm && reputation_tier(rep_val) < def->required_rank) {
                            notify(client->entity,
                                   std::format("Requires {} standing", reputation_tier_name(def->required_rank)));
                        } else if (!gm && !def->required_quest.empty() &&
                                   !completed_quest(*client, def->required_quest)) {
                            notify(client->entity,
                                   std::format("Requires completing {}", quest_title(def->required_quest)));
                        } else if (const int64_t fp_cost = gm ? 0 : haggled(*client, def->cost_faction_points),
                                   cr_cost = gm ? 0 : haggled(*client, def->cost_credits);
                                   client->faction_points < fp_cost || client->credits < cr_cost) {
                            // A faction chassis costs Credits as well as Faction Points
                            // (docs/SHIPS.md Part 1): both, or nothing is taken.
                            const bool fp_short = client->faction_points < fp_cost;
                            const bool cr_short = client->credits < cr_cost;
                            const std::string fp_s = grouped_digits(fp_cost), cr_s = grouped_digits(cr_cost);
                            notify(client->entity,
                                   fp_short && cr_short
                                       ? std::format("Not enough Faction Points or credits: {} needs {} FP and {} Cr",
                                                     def->display_name, fp_s, cr_s)
                                   : fp_short ? std::format("Not enough Faction Points: {} needs {} FP",
                                                            def->display_name, fp_s)
                                   : fp_cost <= 0 ? std::format("Not enough credits: {} needs {} Cr", def->display_name, cr_s)
                                              : std::format("Not enough credits: {} needs {} Cr as well as {} FP",
                                                            def->display_name, cr_s, fp_s));
                        } else {
                            client->faction_points -= fp_cost;
                            client->credits -= cr_cost;
                            // (A chassis's by its points; a ware for credits alone, by those.)
                            if (!gm) vendor_trade_xp(*client, fp_cost > 0 ? fp_cost : cr_cost);
                            store_->update_economy(client->character, client->credits, client->faction_points,
                                                   client->experience, int(client->loadout));
                            // In its quartermaster's faction's paint, if it has one (a Katarn);
                            // "bought": salvaged at the floor.
                            store_->grant_item({0, client->character, def->id, ItemGrade::standard, "",
                                                with_item_json_field(painted_color_json(*def, qf), "bought", "1"), 1});
                            client->items = store_->list_items(client->character);
                            ++client->inventory_rev;
                            client->last_sync_tick = 0;
                            notify(client->entity,
                                   cr_cost > 0 && fp_cost > 0
                                       ? std::format("Purchased {} (-{} FP, -{} Cr)", def->display_name,
                                                     grouped_digits(fp_cost), grouped_digits(cr_cost))
                                   : cr_cost > 0 || def->quartermaster_ware
                                       ? std::format("Purchased {} (-{} Cr)", def->display_name, grouped_digits(cr_cost))
                                       : std::format("Purchased {} (-{} FP)", def->display_name, fp_cost));
                            quest_event(*client, "buy",
                                        quartermaster_buy_detail(normalize_faction(matched_qm->faction), def->id));
                        }
                    }
                } else if (!buy->use_faction_points && near_gear_vendor && def->cost_credits > 0 &&
                           (client->gm ||  // (a Game Master's are free: docs/GM.md)
                            client->credits >= haggled(*client, def->cost_credits) +
                                                   sales_tax_on(client->state.position, haggled(*client, def->cost_credits),
                                                                client))) {
                    sync_client_ammo(*client, true);
                    const int64_t price = client->gm ? 0 : haggled(*client, def->cost_credits);
                    const int64_t tax = client->gm ? 0 : sales_tax_on(client->state.position, price, client);  // a city's (H8c)
                    const int64_t cost = price + tax;
                    client->credits -= cost;
                    if (!client->gm) city_income(client->state.position, tax, "sales_tax", client->name);
                    if (!client->gm) vendor_trade_xp(*client, price);
                    store_->update_economy(client->character, client->credits, client->faction_points,
                                           client->experience, int(client->loadout));
                    const int qty = def->kind == ItemKind::ammo ? def->ammo_batch : 1;
                    if (def->kind == ItemKind::ammo) {
                        grant_stacked_item(*client, *def, qty);
                    } else {
                        // ("bought": salvaged at the floor.)
                        store_->grant_item({0, client->character, def->id, ItemGrade::standard, "",
                                            with_item_json_field("{}", "bought", "1"), 1});
                    }
                    client->items = store_->list_items(client->character);
                    ++client->inventory_rev;
                    client->last_sync_tick = 0;
                    notify(client->entity, def->kind == ItemKind::ammo
                                               ? std::format("Purchased {} x{} (-{} Cr)", def->display_name, qty, cost)
                                               : std::format("Purchased {} (-{} Cr)", def->display_name, cost));
                    quest_event(*client, "buy",
                                std::string(def->kind == ItemKind::vehicle ? "garage" : "gear_vendor") + "," + def->id);
                }
            }
        }
    } else if (const auto* del = std::get_if<net::DestroyItemRequest>(&message)) {
        if (conquest_) {
            // (Battles don't touch the inventory: said, not silently ignored; report 349.)
            notify(client->entity, "Items can't be destroyed during a battle: destroy it in the open world");
        } else if (store_ != nullptr && config_.catalog != nullptr && client->character != 0) {
            const auto it = std::find_if(client->items.begin(), client->items.end(),
                                         [&](const ItemInstance& inst) { return inst.id == del->item_id; });
            const ItemDef* del_def = it != client->items.end() ? config_.catalog->find(it->def_id) : nullptr;
            if (del_def != nullptr && (del_def->no_destroy || del_def->id == rescue_beacon_item)) {
                // (NoDestroy = yes: the rescue beacon; the id check is a belt for a catalog without the flag.)
                notify(client->entity, std::format("The {} can't be destroyed", del_def->display_name));
            } else if (it != client->items.end() && store_->remove_item(del->item_id)) {
                scrub_item_from_loadouts(*client, del->item_id);
                client->items = store_->list_items(client->character);
                client->char_loadouts = loadout_slots(*store_, client->character);
                rebuild_client_loadouts(*client);
                ++client->inventory_rev;
                client->last_sync_tick = 0;
                client->stats = stats_for(loadout_of(*client), client->species, config_.base_stats);
                client->health = std::min(client->health, client->stats.max_health);
                reset_soldier_weapons(*client);
            }
        }
    } else if (const auto* take = std::get_if<net::LootTakeRequest>(&message)) {
        if (!conquest_ && client->life == Life::alive) {
            const auto cit = std::find_if(corpse_loots_.begin(), corpse_loots_.end(), [&](const CorpseLoot& c) {
                if (c.npc_entity != take->corpse_entity) return false;
                if (c.owner_entity != 0 && c.owner_entity != client->entity) return false;
                const Vec3 d = client->state.position - c.position;
                return std::hypot(d.x, d.z) <= 7.0;
            });
            if (cit != corpse_loots_.end()) {
                std::vector<net::LootItemEntry> taken;
                for (auto iit = cit->items.begin(); iit != cit->items.end();) {
                    if (take->slot < 0 || int(iit->slot) == int(take->slot)) {
                        taken.push_back(*iit);
                        iit = cit->items.erase(iit);
                    } else {
                        ++iit;
                    }
                }
                if (!taken.empty()) {
                    for (const net::LootItemEntry& entry : taken) give_loot_item(*client, entry);
                    if (taken.size() == 1 && config_.catalog != nullptr) {
                        const ItemDef* def = config_.catalog->find(taken[0].def_id);
                        notify(client->entity, "Looted " + (def ? item_display_name(*def, taken[0].mark) : taken[0].def_id));
                    } else {
                        notify(client->entity, std::format("Looted {} item(s)", taken.size()));
                    }
                    quest_event(*client, "loot");
                }
                if (cit->items.empty() && (cit->harvested || config_.crafting == nullptr)) {
                    corpse_loots_.erase(cit);
                }
            }
        }
    } else if (const auto* sell = std::get_if<net::VendorSellRequest>(&message)) {
        if (war_zone(client->state.position)) {
            notify(client->entity, "The town's services are closed during the battle.");
        } else if (!conquest_ && store_ != nullptr && config_.catalog != nullptr && client->character != 0) {
            // Only junk dealers buy, and only junk: a new player sold all
            // their starter gear to an outfitter once, not knowing better.
            // (A Fixer's Suit sells junk to any shop: docs/TAILORING.md.)
            const bool fixer = wears_garb(*client, "fixers_suit");
            const bool near_vendor = std::any_of(vendors_.begin(), vendors_.end(), [&](const net::Vendor& v) {
                if (v.kind != "junk_dealer" && !(fixer && (v.kind == "gear_vendor" || v.kind == "garage"))) return false;
                const Vec3 d = client->state.position - v.position;
                return std::hypot(d.x, d.z) <= v.radius + 1.5;
            });
            if (near_vendor) {
                if (sell->sell_all_junk) {
                    int sold_count = 0;
                    int64_t total_cr = 0;
                    for (const ItemInstance& inst : client->items) {
                        const ItemDef* def = config_.catalog->find(inst.def_id);
                        if (def != nullptr && def->kind == ItemKind::junk && store_->remove_item(inst.id)) {
                            ++sold_count;
                            total_cr += black_market(*client, std::max<int64_t>(1, item_sell_value(*def, inst.grade, inst.mark)));
                        }
                    }
                    if (sold_count > 0) {
                        client->credits += total_cr;
                        vendor_trade_xp(*client, total_cr);
                        store_->update_economy(client->character, client->credits, client->faction_points,
                                               client->experience, int(client->loadout));
                        client->items = store_->list_items(client->character);
                        ++client->inventory_rev;
                        client->last_sync_tick = 0;
                        notify(client->entity, std::format("Sold {} junk item(s) for {} Cr", sold_count, total_cr));
                        quest_event(*client, "sell", "junk_dealer");
                    }
                } else if (sell->item_id != 0) {
                    const auto it = std::find_if(client->items.begin(), client->items.end(),
                                                 [&](const ItemInstance& inst) { return inst.id == sell->item_id; });
                    if (it != client->items.end()) {
                        const ItemDef* def = config_.catalog->find(it->def_id);
                        if (def != nullptr && item_unsellable(*def)) {
                            notify(client->entity, def->display_name + " can't be sold or salvaged.");
                        } else if (def != nullptr && def->kind != ItemKind::junk) {
                            notify(client->entity, "Junk dealers buy only junk");
                        } else if (def != nullptr && def->sell_value > 0 && store_->remove_item(sell->item_id)) {
                            scrub_item_from_loadouts(*client, sell->item_id);
                            const int64_t paid = black_market(*client, item_sell_value(*def, it->grade, it->mark));
                            client->credits += paid;
                            vendor_trade_xp(*client, paid);
                            store_->update_economy(client->character, client->credits, client->faction_points,
                                                   client->experience, int(client->loadout));
                            client->items = store_->list_items(client->character);
                            client->char_loadouts = loadout_slots(*store_, client->character);
                            rebuild_client_loadouts(*client);
                            ++client->inventory_rev;
                            client->last_sync_tick = 0;
                            client->stats = stats_for(loadout_of(*client), client->species, config_.base_stats);
                            client->health = std::min(client->health, client->stats.max_health);
                            reset_soldier_weapons(*client);
                            notify(client->entity, std::format("Sold {} for {} Cr", def->display_name, paid));
                            quest_event(*client, "sell", "junk_dealer");
                        }
                    }
                }
            }
        }
    } else if (const auto* use = std::get_if<net::UseItemRequest>(&message)) {
        if (!conquest_ && client->life == Life::alive && store_ != nullptr && config_.catalog != nullptr &&
            client->character != 0) {
            const auto it = std::find_if(client->items.begin(), client->items.end(),
                                         [&](const ItemInstance& inst) { return inst.id == use->item_id; });
            if (it != client->items.end()) {
                const ItemDef* def = config_.catalog->find(it->def_id);
                if (def != nullptr && def->id == rescue_beacon_item) {
                    use_rescue_beacon(*client);
                } else if (def != nullptr && def->kind == ItemKind::deed) {
                    // Placed through StructurePlaceRequest (the client's placement mode).
                    notify(client->entity, "Choose where it stands: a deed is placed from your inventory");
                } else if (def != nullptr && def->kind == ItemKind::vehicle) {
                    call_vehicle(*client, *def, *it);
                } else if (def != nullptr && learn_blueprint(*client, *def, use->item_id)) {
                    // A blueprint: learned (or said why not).
                } else if (def != nullptr && use_specialist_item(*client, *def, use->item_id)) {
                    // Stage 12: used.
                } else if (def != nullptr && def->kind == ItemKind::supply && (def->heal_amount > 0 || is_meal(*def)) &&
                           (client->health < client->stats.max_health || is_meal(*def)) && in_combat(*client)) {
                    // Food heals (and a meal feeds) out of combat; in a fight, a medpack does.
                    notify(client->entity, "Not in a fight: food is eaten out of combat (use a medpack)");
                } else if (def != nullptr && def->kind == ItemKind::supply && (def->heal_amount > 0 || is_meal(*def)) &&
                           (client->health < client->stats.max_health || is_meal(*def))) {
                    const ItemInstance eaten = *it;
                    if (store_->remove_item(use->item_id)) {
                        const double before = client->health;
                        if (def->heal_amount > 0) heal(*client, def->heal_amount);
                        // A meal's Well Fed (a Chef's, docs/PERKS.md): the one before it gone.
                        if (is_meal(*def)) {
                            give_effect(*client, meal_effect(*def, eaten));
                            ++client->spec.revision;
                            client->spec.sync_tick = 0;
                            // A platter (a Banquet apron's cooking, docs/TAILORING.md):
                            // the eater's group near shares its Well Fed.
                            if (item_json_field(eaten.color_json, "platter") == "1") {
                                for (const uint32_t member : kill_party(client->entity, client->state.position)) {
                                    Client* m = find(member);
                                    if (m == nullptr || m == client || m->life != Life::alive ||
                                        (m->state.position - client->state.position).length() > banquet_reach) {
                                        continue;
                                    }
                                    give_effect(*m, meal_effect(*def, eaten));
                                    ++m->spec.revision;
                                    m->spec.sync_tick = 0;
                                    notify(m->entity, std::format("{} shared a platter: {}", client->name,
                                                                  def->buff_id.empty() ? std::string("Well Fed")
                                                                                       : def->display_name));
                                }
                            }
                        }
                        client->items = store_->list_items(client->character);
                        ++client->inventory_rev;
                        client->last_sync_tick = 0;
                        notify(client->entity, std::format("Used {} (+{} HP{})", def->display_name,
                                                           int(std::round(client->health - before)),
                                                           !is_meal(*def)        ? std::string()
                                                           : def->buff_id.empty() ? std::string(", Well Fed")
                                                                                  : ", " + def->display_name));
                        quest_event(*client, "eat", def->id + (is_meal(*def) ? ",meal" : ""));
                    }
                }
            }
        }
    } else if (const auto* chat = std::get_if<net::ChatSend>(&message)) {
        handle_chat(*client, chat->text, chat->target, now);
    } else if (const auto* bug = std::get_if<net::BugReportSend>(&message)) {
        handle_bug_report(*client, *bug, now);
    } else if (const auto* player_report = std::get_if<net::PlayerReportSend>(&message)) {
        handle_player_report(*client, *player_report, now);
    } else if (const auto* part = std::get_if<net::BugShotPart>(&message)) {
        handle_bug_shot(*client, *part, now);
    } else if (const auto* site_shot = std::get_if<net::SiteShotSend>(&message)) {
        handle_site_shot(*client, *site_shot, now);
    } else if (const auto* chat_ack = std::get_if<net::ChatAck>(&message)) {
        if (chat_ack->id > client->chat_acked && chat_ack->id <= chat_->latest()) {
            client->chat_acked = chat_ack->id;
        }
    } else if (std::holds_alternative<net::Goodbye>(message)) {
        say(std::format("{} (entity {}) left", client->name, client->entity));
        chat_depart(*client, now);
        report_left_match(*client);
        retire_ambushes(*client);
        city_battle_departed(*client);
        save({client, 1});
        clients_.erase(clients_.begin() + (client - clients_.data()));
    }
}

GameServer::Client* GameServer::join(const net::Endpoint& from, const net::Hello& hello) {
    const std::string& name = hello.name;
    const uint64_t ticket = hello.ticket;
    const int team = hello.team;
    const std::string& join_token = hello.join_token;
    // The look the player brought, if it makes sense: for a character this
    // server creates now (or one it never got a look for).
    const auto brought_species = species_from_name(hello.species);
    const auto brought_gender = gender_from_name(hello.gender);
    const bool brought_look = brought_species && brought_gender && hello.appearance.size() <= 4096 &&
                              hello.appearance.starts_with('{');
    // The starting gear picked in the creator rides in the appearance
    // ("starter": items.h take_starter_choice): kept apart, the look alone saved.
    std::string brought_appearance = hello.appearance;
    const std::string brought_starter = brought_look ? take_starter_choice(brought_appearance) : std::string{};
    bool made_now = false;  // created on this join: its Start quests (offer_starting_quests)
    const auto refuse = [&](const std::string& reason) {
        say(std::format("refused {} from {}: {}", name, from.to_string(), reason));
        send(from, net::Refused{reason});
        return nullptr;
    };
    if (name.empty() || name.size() > 32) {
        return refuse("names are 1 to 32 characters");
    }
    if (std::any_of(clients_.begin(), clients_.end(), [&](const Client& c) { return c.name == name; })) {
        return refuse(name + " is already playing");
    }
    // Accounts: a join token signed for this server (docs/BACKEND.md).
    uint64_t account = 0;
    bool admin = !config_.auth_key.has_value();
    // Processes on the server's own machine (the deploy probe, in-process bots)
    // join without one: only someone already on the machine can come from there.
    constexpr uint32_t loopback = 0x7F000001;
    if (config_.auth_key && !admit && from.address != loopback) {
        if (!token_check_) {
            token_check_.emplace(*config_.auth_key, config_.server_id);
        }
        const uint64_t unix_now = uint64_t(std::chrono::duration_cast<std::chrono::seconds>(
                                               std::chrono::system_clock::now().time_since_epoch())
                                               .count());
        std::erase_if(known_accounts_, [&](const auto& k) { return k.second.until < unix_now; });
        const auto known = known_accounts_.find(name);
        const bool expected = arrivals_.contains(name) || known != known_accounts_.end();
        auto checked = token_check_->check(join_token, unix_now, expected);
        if (!checked.token && !expected) {
            // The game's one token, spent by another of this account's
            // characters: a character made after playing one (the launcher
            // gets a token per launch). That account's holder is back.
            auto again = token_check_->check(join_token, unix_now, true);
            if (again.token && std::any_of(known_accounts_.begin(), known_accounts_.end(), [&](const auto& k) {
                    return k.second.account == again.token->account;
                })) {
                checked = std::move(again);
            }
        }
        if (!checked.token) {
            return refuse(checked.refusal);
        }
        if (known != known_accounts_.end() && known->second.account != checked.token->account) {
            return refuse("that character belongs to another account");
        }
        account = checked.token->account;
        admin = checked.token->admin;
        // One character at a time per account (no multiboxing: swbfo.com/rules):
        // on any planet, in any of their hubs' battles, in any instance. A
        // character moving between them is the same name; an admin's account
        // may run several to test with.
        if (!admin) {
            std::vector<GameServer*> servers = all_servers();
            if (galaxy_instances) {
                for (GameServer* g : galaxy_instances()) {
                    if (std::find(servers.begin(), servers.end(), g) == servers.end()) servers.push_back(g);
                }
            }
            for (const GameServer* g : servers) {
                if (const std::string other = g->playing_on_account(account, name); !other.empty()) {
                    return refuse(std::format("{} on your account is still in the game: one character at a "
                                              "time. If it just left, try again in a minute.",
                                              other));
                }
            }
        }
        known_accounts_[name] = {account, unix_now + 12 * 3600};
    }
    int admitted_team = -1;
    if (admit) {
        const std::optional<Admission> admission = admit(name, ticket, team);
        if (!admission) {
            return refuse("this match only admits players sent by its hub");
        }
        admitted_team = admission->team;
        // Who they are, as their hub checked them in (its ticket's): their
        // account (their reports' and the one-character rule's) and an
        // admin's rights, never anything the client says.
        account = admission->credentials.account;
        admin = admission->credentials.admin;
    }
    Client joined;
    joined.endpoint = from;
    joined.name = name;
    joined.bot = bot_ticket != 0 && ticket == bot_ticket && from.address == 0x7F000001;
    joined.bot_ticketed = bot_ticket != 0 && ticket == bot_ticket;
    joined.account = account;
    joined.admin = admin && !joined.bot && !joined.bot_ticketed;
    joined.entity = next_entity_++;

    if (conquest_) {
        // The smaller team; then wait for the client to choose a spawn.
        std::array<int, 3> sizes{};
        for (const Client& c : clients_) {
            if (c.team >= 0 && c.team <= natives_team) {
                ++sizes[size_t(c.team)];
            }
        }
        joined.team = admitted_team >= 0 ? std::min(admitted_team, 1) : sizes[1] < sizes[0] ? 1 : 0;
        // A native (a bot asking), while the battlefield has room for one.
        const auto& natives = conquest_->battlefield().natives;
        if (team == natives_team && natives && sizes[natives_team] < natives->count) {
            joined.team = natives_team;
        }
        joined.life = Life::waiting;
        const Battlefield& field = conquest_->battlefield();
        Vec3 view = field.center();
        for (const CommandPost& post : field.posts) {
            if (post.owner == joined.team) {
                view = post.position;
                break;
            }
        }
        view = world_.clamp(view);
        view.y = world_.terrain().height_at(view.x, view.z);
        joined.state.position = view;
        joined.stats = stats_for(loadout_of(joined), joined.species, config_.base_stats);
        reset_loadout(joined.state, loadout_of(joined), joined.stats);
        clients_.push_back(joined);
        say(std::format("{} joined from {} as entity {} on team {}", name, from.to_string(), joined.entity,
                        field.team(joined.team).name));
        return &clients_.back();
    }

    // Side by side with whoever's already in (by players, not entity ids:
    // a hub's people take ids too, which put a lone player meters off the
    // spawn point, off a shuttleport's ticket counter).
    Vec3 spawn = spawn_point(uint32_t(clients_.size()));
    std::string where = "new";
    // A city battle's bot (C4): no character.
    const bool city_bot = joined.bot_ticketed && city_bots_.contains(name);
    if (store_ != nullptr && !city_bot) {
        try {
            auto saved = store_->find_by_name(name);
            if (saved && account != 0 && store_->get_extra(saved->id, "account") != std::to_string(account)) {
                return refuse("that character belongs to another account");
            }
            // Made anew in the creator after the player deleted the old one
            // (a delete only reaches their own machine): the old one goes,
            // as an account deletion removes it. An account's only: on a
            // server without accounts a name proves nothing.
            if (saved && hello.fresh && account != 0) {
                store_->remove(saved->id);
                say(std::format("{} was made anew: the old character by that name is removed (account {})", name,
                                account));
                saved.reset();
            }
            if (saved) {
                joined.character = saved->id;
                joined.state.yaw = saved->yaw;
                joined.species = species_from_name(saved->species).value_or(Species::human);
                joined.gender = gender_from_name(saved->gender).value_or(Gender::male);
                if (!saved->location.empty()) {
                    joined.location = saved->location;
                }
                if (!saved->appearance.empty()) {
                    joined.appearance = saved->appearance;
                }
                // Created here before servers took a look (protocol 68): the
                // player's own, from now on (saved with the character).
                if (brought_look && (saved->appearance.empty() || saved->appearance == "{}")) {
                    joined.species = *brought_species;
                    joined.gender = *brought_gender;
                    joined.appearance = brought_appearance;
                }
                spawn = world_.clamp(saved->position);
                where = "returning";
            } else {
                // A new player character's name (swbfo.com/rules); bots and
                // servers without accounts name their own.
                if (account != 0) {
                    if (const std::string why = character_name_problem(name); !why.empty()) {
                        return refuse(why);
                    }
                }
                CharacterRecord created{.name = name, .position = spawn, .yaw = 0};
                if (brought_look) {
                    joined.species = *brought_species;
                    joined.gender = *brought_gender;
                    joined.appearance = brought_appearance;
                    created.species = species_def(joined.species).id;
                    created.gender = joined.gender == Gender::female ? "female" : "male";
                    created.appearance = joined.appearance;
                }
                joined.character = store_->create_character(created).id;
                made_now = true;
                if (account != 0) {
                    store_->set_extra(joined.character, "account", std::to_string(account));
                }
                // Its starting gear (ensure_starter_kit, below, grants it).
                if (!brought_starter.empty()) {
                    store_->set_extra(joined.character, starter_kit_key,
                                      format_starter_choice(parse_starter_choice(brought_starter)));
                }
                // A Game Master (docs/GM.md): asked for when it's made, by an admin only.
                if (hello.gm && joined.admin) {
                    store_->set_extra(joined.character, "gm", "1");
                    say(std::format("{} was made a Game Master character (account {})", name, account));
                }
            }
            // Its powers last only while its account is an admin's.
            joined.gm = joined.admin && store_->get_extra(joined.character, "gm") == "1";
        } catch (const std::exception& error) {
            say(std::format("storage error: {}", error.what()));
            return refuse("the server can't load characters right now");
        }
    }
    bool ammo_granted = false;  // (the standard ammo grant: told once they're in, below)
    RetiredMigration retired;   // (items of retired ids: told once they're in, below)
    // Stand on whatever is under the spawn point, near its height: a building
    // floor, or the terrain. A saved position may have been mid-jump.
    if (store_ != nullptr && config_.catalog != nullptr && joined.character != 0) {
        try {
            ensure_starter_kit(*store_, joined.character);
            ensure_rescue_beacon(*store_, joined.character);
            // Standard ammo needed again (bug report 189): 2,000 rounds, once.
            if (ensure_standard_ammo_grant(*store_, joined.character)) {
                say(std::format("{} was given {} standard rounds (bug report 189)", name, starting_standard_ammo));
                ammo_granted = true;
            }
            // No stack over its 9,999 (report 343): an old bigger one split.
            if (const int split = split_oversized_ammo_stacks(*store_, joined.character, *config_.catalog)) {
                say(std::format("{}: {} oversized ammo stack{} split (report 343)", name, split, split == 1 ? "" : "s"));
            }
            // Items of ids no longer in the catalog (report 349): replaced, or
            // refunded onto the credits read just below.
            migrate_retired_items(*store_, joined.character, *config_.catalog, retired);
            if (auto refreshed = store_->find(joined.character)) {
                joined.credits = refreshed->credits;
                joined.faction_points = refreshed->faction_points;
                joined.experience = refreshed->experience;
                joined.loadout = size_t(std::max(0, refreshed->active_loadout));
            }
            joined.items = store_->list_items(joined.character);
            joined.reputation = store_->list_reputation(joined.character);
            for (const std::string_view pf : playable_factions) {
                joined.reputation.try_emplace(std::string(pf), 0);
            }
            joined.char_loadouts = loadout_slots(*store_, joined.character);
            joined.ship_loadouts = decode_ship_loadouts(store_->get_extra(joined.character, "ship_loadouts"));
            rebuild_client_loadouts(joined);
            joined.inventory_rev = 1;
            joined.quests = store_->list_quests(joined.character);
            for (QuestProgress& quest : joined.quests) quest.deadline = 0;  // the clock starts over
            // Left an instance without escaping (E1): its steps again, from
            // the one that sent them (but not the instance's own, here).
            if (quest_book_ != nullptr &&
                quest_book_->rewind_instances(joined.quests, config_.instance ? config_.instance->id : std::string())) {
                save_journal(joined);
            }
            if (quest_book_ != nullptr && quest_book_->fit_saved(joined.quests)) save_journal(joined);
            joined.quest_rev = 1;
            joined.professions = store_->list_professions(joined.character);
            joined.profession_rev = 1;
            load_services_data(joined);
            join_retired_items(joined, retired);  // (the bank's, now it's loaded)
            load_specialist_data(joined);  // Stage 12: before the loadouts are rebuilt below
            if (!conquest_) load_pvp_flag(joined);  // docs/CITY_BATTLES.md
            structure_login(joined);
            joined.materials = store_->list_materials(joined.character);
            joined.presets = store_->list_presets(joined.character);
            {
                std::istringstream ids(store_->get_extra(joined.character, "blueprints"));
                for (std::string id; std::getline(ids, id, ',');) {
                    if (!id.empty()) joined.blueprints.push_back(id);
                }
                // Schematics every crafter knew until 2026-12-21 that went
                // behind a blueprint (docs/BLUEPRINT_SOURCES.md): a crafter
                // who could make them keeps them, given once at this login.
                if (config_.catalog != nullptr && config_.crafting != nullptr &&
                    store_->get_extra(joined.character, std::string(grandfather_extra)) != "1") {
                    const std::vector<std::string> kept = grandfathered_schematics(
                        *config_.catalog, *config_.crafting, joined.blueprints, [&](std::string_view prof) {
                            const int64_t xp = profession_xp(joined.professions, prof);
                            if (xp <= 0) return 0;
                            return config_.professions ? config_.professions->level_for(xp) : 1;
                        });
                    if (!kept.empty()) {
                        joined.blueprints.insert(joined.blueprints.end(), kept.begin(), kept.end());
                        std::string list;
                        for (const std::string& id : joined.blueprints) list += (list.empty() ? "" : ",") + id;
                        store_->set_extra(joined.character, "blueprints", list);
                    }
                    store_->set_extra(joined.character, std::string(grandfather_extra), "1");
                }
            }
            joined.crafting_rev = 1;
            rebuild_client_loadouts(joined);  // with their professions' perks
        } catch (const std::exception& error) {
            say(std::format("inventory load error for {}: {}", name, error.what()));
        }
    }
    if (store_ != nullptr && joined.character != 0) {
        try {
            joined.career = decode_career(store_->get_extra(joined.character, "career"));  // (Statistics)
            joined.career_rev = 1;
        } catch (const std::exception& error) {
            say(std::format("career load error for {}: {}", name, error.what()));
        }
    }
    // Off a starship from another planet (Stage 13): at its starport.
    if (const auto arrival = arrivals_.find(name); arrival != arrivals_.end()) {
        spawn = world_.clamp(arrival->second);
        // A height below the world: unknown (the ground there, then).
        spawn.y = (arrival->second.y < -1e8 ? world_.terrain().height_at(spawn.x, spawn.z) : arrival->second.y) + 1.0;
        arrivals_.erase(arrival);
        where = "arriving";
    }
    if (city_bot) {
        city_bot_joined(joined, spawn);  // docs/CITY_BATTLES.md, C4
        where = "city battle bot";
    }
    const Loadout& initial_lo = loadout_of(joined);
    joined.stats = stats_for(initial_lo, joined.species, config_.base_stats);
    spawn.y = world_.ground_at(spawn.x, spawn.z, spawn.y, joined.stats.move.step_up).height;
    if (spawn.y < -1e8) {
        // Nothing under it from there (inside a building, over its rooms'
        // terrain holes): from over the ground, else the ground itself.
        const double terrain = world_.terrain().height_at(spawn.x, spawn.z);
        spawn.y = world_.ground_at(spawn.x, spawn.z, terrain + 2.0, joined.stats.move.step_up).height;
        if (spawn.y < -1e8) {
            spawn.y = terrain;
        }
    }
    joined.state.position = spawn;
    reset_loadout(joined.state, initial_lo, joined.stats);
    joined.health = joined.stats.max_health;
    joined.shield = joined.stats.shield_capacity;
    clients_.push_back(joined);
    say(std::format("{} joined from {} as entity {} ({} character {}) at ({:.2f}, {:.2f}, {:.2f})", name,
                    from.to_string(), joined.entity, where, joined.character, spawn.x, spawn.y, spawn.z));
    // Stage 13: characters are kept on their planet. One saved on another
    // is sent there (keeping that location); everyone else is here now.
    if (!config_.planet.empty()) {
        Client& here = clients_.back();
        const bool elsewhere = where != "arriving" && here.location != config_.planet && on_wrong_planet &&
                               on_wrong_planet(here.entity, here.location);
        if (!elsewhere) {
            here.location = config_.planet;
        }
    }
    // Profession terminal jobs taken before they left (bug report 199).
    if (!conquest_ && clients_.back().character != 0) restore_jobs(clients_.back());
    // Levels reached while away (a battle's, a match's): a quest they call.
    if (!conquest_ && clients_.back().character != 0) offer_called_quests(clients_.back());
    // The Legacy's hand-offs missed (a Next added since, one held back for level).
    if (!conquest_ && clients_.back().character != 0) resume_hand_offs(clients_.back());
    // Just made: Getting Started's and the Legacy's first leads (NewCharacter = yes).
    if (!conquest_ && made_now && clients_.back().character != 0) offer_starting_quests(clients_.back());
    // The one-time standard ammo grant, said once (the join that gave it).
    if (ammo_granted) notify(clients_.back().entity, standard_ammo_grant_notice());
    // What became of their items of retired ids, said once (report 349).
    if (config_.catalog != nullptr) {
        const std::vector<std::string> lines = retired_notices(retired, *config_.catalog);
        for (const std::string& line : lines) chat_->notice(clients_.back().name, line);
        if (!lines.empty()) notify(clients_.back().entity, lines.front());
    }
    return &clients_.back();
}

void GameServer::join_retired_items(Client& joined, RetiredMigration& migration) {
    if (store_ == nullptr || config_.catalog == nullptr || joined.character == 0) return;
    // The bank's: rewritten in place or taken out, the refunds paid here.
    RetiredMigration bank;
    if (migrate_retired_list(joined.bank_items, *config_.catalog, bank)) {
        save_bank(joined);
        if (bank.credits() > 0 || bank.faction_points() > 0) {
            joined.credits += bank.credits();
            joined.faction_points += bank.faction_points();
            store_->update_economy(joined.character, joined.credits, joined.faction_points, joined.experience,
                                   int(joined.loadout));
        }
    }
    for (const auto& [id, t] : bank.retired) {
        RetiredTally& sum = migration.retired[id];
        sum.count += t.count;
        sum.credits += t.credits;
        sum.faction_points += t.faction_points;
    }
    for (const std::string& id : bank.unknown) migration.count_unknown(id);
    for (const auto& [id, t] : migration.retired) {
        say(std::format("{}: {} item(s) of retired id {} {} (report 349)", joined.name, t.count, id,
                        t.credits > 0 || t.faction_points > 0
                            ? std::format("refunded ({} Cr, {} FP)", t.credits, t.faction_points)
                            : std::string("replaced")));
    }
    warn_unknown_items(migration, joined.name);
}

void GameServer::warn_unknown_items(const RetiredMigration& migration, std::string_view where) {
    for (const std::string& id : migration.unknown) {
        if (!warned_item_ids_.insert(id).second) continue;
        say(std::format("warning: {} holds item id '{}', which is in no catalog and not retired "
                        "(game/items/retired_items.ini): kept as a Retired item its owner can destroy",
                        where, id));
    }
}

void GameServer::save_all() {
    save(clients_);
}

void GameServer::save(std::span<const Client> clients) {
    if (store_ == nullptr) {
        return;
    }
    flush_xp_ledger();  // (an away mayor's too, with no one here)
    if (clients.empty()) {
        return;
    }
    std::vector<CharacterRecord> records;
    for (const Client& client : clients) {
        if (client.character == 0) continue;  // (a city battle's bot: none)
        record_arcade_score(client);  // (a game they leave unfinished counts as far as it got)
        records.push_back({client.character, client.name, client.state.position, client.state.yaw,
                           species_def(client.species).id, client.gender == Gender::female ? "female" : "male",
                           client.location, client.appearance});
        if (config_.instance) {
            // An instance's players are saved at its exit (E1): where they'd
            // be if it went (its height unknown here: the ground there).
            records.back().location = config_.instance->exit_planet;
            records.back().position = config_.instance->exit;
        }
    }
    try {
        store_->save(records);
    } catch (const std::exception& error) {
        say(std::format("storage error, {} character(s) not saved: {}", records.size(), error.what()));
    }
    for (const Client& client : clients) {
        if (client.professions_dirty && client.character != 0) {
            try {
                store_->save_professions(client.character, client.professions);
                client.professions_dirty = false;
            } catch (const std::exception& error) {
                say(std::format("profession save error for {}: {}", client.name, error.what()));
            }
        }
        save_specialist_data(client);  // Stage 12
    }
}

void GameServer::step() {
    const auto tick_started = std::chrono::steady_clock::now();
    const double dt = 1 / config_.tick_rate;
    const bool seats_taken = bot_seats != nullptr && !bot_seats->empty();
    // A dead body (bug report 80): whether it's still flying or sliding from
    // what killed it, and one that fell out of the world back where it died.
    const auto corpse_moving = [](const MoveState& s) {
        return !s.grounded || s.velocity.x != 0 || s.velocity.z != 0;
    };
    const auto corpse_kept_in_world = [&](MoveState& s, Vec3 died_at) {
        if (!s.grounded && world_.fallen_out(s.position)) {
            s.position = died_at;
            s.velocity = {};
            s.grounded = true;
        }
    };
    for (Client& client : clients_) {
        client.body = body_of(client);  // (its bodysuit, species or height may have changed)
        if (!client.seat && client.bot_ticketed && seats_taken) {
            client.seat = bot_seats->find(client.entity);
            client.bot = client.bot || client.seat != nullptr;
        }
        if (client.seat) {
            // In its seat: the controls it holds there now. Fresh (it has
            // thought since the last tick), they're its input; else it goes
            // on as it was going, as below.
            MoveInput held;
            uint32_t serial = 0;
            {
                std::lock_guard lock(client.seat->mutex);
                held = client.seat->input;
                serial = client.seat->input_serial;
            }
            client.queue.clear();
            const bool fresh = serial != client.seat_serial;
            client.seat_serial = serial;
            if (fresh) {
                client.last_heard = now_;
                client.bot_silent = 0;
            } else if (client.life == Life::alive) {
                held = client.bot_last;
                held.buttons &= uint8_t(MoveInput::sprint | MoveInput::block | MoveInput::crouch | MoveInput::use);
                if (++client.bot_silent > bot_max_silent) {
                    held = held_still(held);
                    ++perf_.bot_stood;
                } else {
                    ++perf_.bot_carried;
                }
            }
            if (fresh || client.life == Life::alive) {
                held.sequence = client.last_input + 1;
                client.queue.push_back(held);
            }
        } else if (client.bot) {
            // One a tick, and never many waiting (this server catching up
            // after a slow pass of its loop, theirs having gone on; or its
            // late ones, come at once after a slow pass of theirs): played
            // three to a tick as a player's are, every bot darted ahead.
            // Those that may wait are what keeps one at hand when the next
            // comes a little late.
            while (client.queue.size() > bot_max_waiting) {
                client.last_input = client.queue.front().sequence;
                client.queue.pop_front();
                ++perf_.bot_dropped;
            }
            if (!client.queue.empty()) {
                client.bot_silent = 0;
            } else if (client.life == Life::alive) {
                // None this tick: on as it was going. Its shots and jumps
                // stay its own; crouch and use, which act on a press, stay
                // held as they were: let go here, a press its late input
                // still held came again (into a turret, and straight out).
                // Every tick it's alive it's moved, with an input of its
                // own or without (left out of a tick, it hung where it was,
                // still at a run, and went on from there a moment later).
                MoveInput carry = client.bot_last;
                carry.buttons &=
                    uint8_t(MoveInput::sprint | MoveInput::block | MoveInput::crouch | MoveInput::use);
                if (++client.bot_silent > bot_max_silent) {
                    carry = held_still(carry);  // not a word for a second: it stops there
                    ++perf_.bot_stood;
                } else {
                    ++perf_.bot_carried;
                }
                carry.sequence = client.last_input;
                client.queue.push_back(carry);
            }
        }
        const size_t per_tick = client.bot ? 1 : config_.max_inputs_per_tick;
        bool stepped = false;
        for (size_t i = 0; i < per_tick && !client.queue.empty(); ++i) {
            MoveInput input = client.queue.front();
            client.queue.pop_front();
            client.last_input = input.sequence;
            if (client.bot) {
                client.bot_last = input;
            }
            if (client.life == Life::waiting) {
                continue;  // not in the world
            }
            const Battlefield* field = conquest_ ? &conquest_->battlefield() : nullptr;
            if (client.switching_to >= 0 && input.sequence >= client.switch_from_input) {
                input = held_still(input);  // changing loadouts: no moving, firing or using
            }
            if (client.life == Life::alive && held_channel(client.spec.channel)) {
                input = held_still(input);  // a channel (a salvage, a harvest, a task's): held there till it's done
            }
            // Doors shut to them are walls to them (docs/HOUSING.md, Locked doors).
            refresh_locks(client);
            client.stats.move.locked_structures = client.locked_structures;
            // Landed ships are solid to players on foot, as their clients
            // predict (the owner, 2026-12-30: "yes, landed ships should block
            // players"), and ground vehicles; outside towns, and not to bots
            // (the owner, 2026-12-30: "Outside towns only", "All walk
            // through": vehicles_block). (A bot's client knows it's one: its
            // EntityState's bot.)
            std::vector<MoveBlocker> blockers;
            if (!client.bot && !client.bot_ticketed && client.state.vehicle < 0) {
                vehicle_blockers(client.state.position, blockers);
            }
            client.stats.move.blockers = blockers;
            client.pushing = input.forward != 0 || input.right != 0;  // (update_unstuck)
            const std::optional<double> falling = fall_watch(client);  // (fall_damage.h)
            const auto shot = simulate_character(client.state, input, client.life == Life::alive, world_,
                                                 loadout_of(client), client.stats, dt, vehicle_classes(), field,
                                                 &client.body);
            client.stats.move.locked_structures = {};
            client.stats.move.blockers = {};
            if (falling) land(client, *falling, dt);
            stepped = true;
            update_targeting(client, input, dt);
            if (shot) {
                fire(client, *shot, input.view_tick);
            }
            // The use button (a press): into a vehicle or out of it.
            const bool use = input.held(MoveInput::use);
            if (use && !client.use_held && client.life == Life::alive && !disarm_mine(client) &&
                !vehicle_classes().empty()) {
                use_vehicle(client);
            }
            client.use_held = use;
        }
        if (client.life == Life::dead && client.state.vehicle < 0) {
            // A body thrown by what killed it (bug report 80) flies on and
            // lands, though no input comes for it (a dead bot sends none).
            if (!stepped && corpse_moving(client.state)) {
                MoveInput idle;
                idle.yaw = client.state.yaw;
                simulate_character(client.state, idle, false, world_, loadout_of(client), client.stats, dt);
            }
            corpse_kept_in_world(client.state, client.died_at);
        }
        sync_gadgets(client);
    }
    // Where the players in the world are, for what's near them (Stage 13).
    player_grid_.clear();
    for (const Client& client : clients_) {
        if (client.life != Life::waiting) {
            player_grid_.insert(client.entity, client.state.position);
        }
    }
    // The server's own people, creatures, and bandits, by how they're steered.
    // Outside a match, those no player is near stand still, unsimulated.
    const bool freeze_far = !conquest_ && config_.npc_sim_radius > 0;
    if (!npcs_.empty()) {
        const CharacterStats stats = stats_for(config_.loadout, config_.base_stats);
        CharacterStats own = stats;
        for (Npc& npc : npcs_) {
            if (npc.hidden) {
                continue;
            }
            if (npc.actor_kind >= 2 && npc.life != Life::alive) {
                // Its body, thrown by what killed it (bug report 80), flies on
                // and lands; its loot goes with it.
                if (corpse_moving(npc.state)) {
                    own = stats;
                    own.move.radius = npc.radius > 0 ? npc.radius : stats.move.radius;
                    MoveInput idle;
                    idle.yaw = npc.state.yaw;
                    simulate_character(npc.state, idle, false, world_, config_.loadout, own, dt);
                    corpse_kept_in_world(npc.state, npc.died_at);
                    for (CorpseLoot& c : corpse_loots_) {
                        if (c.npc_entity == npc.entity) c.position = npc.state.position;
                    }
                }
                continue;
            }
            if (freeze_far && !player_grid_.any_near(npc.state.position, config_.npc_sim_radius)) {
                ++perf_.npc_frozen;
                continue;
            }
            ++perf_.npc_ticks;
            if (npc.actor_kind >= 2) {
                own = stats_for(npc.loadout, config_.base_stats);
                own.move.radius = npc.radius > 0 ? npc.radius : stats.move.radius;
                own.move.run_speed = (npc.input.buttons & MoveInput::sprint) ? npc.run_speed : npc.walk_speed;
                own.move.energy_drain_sprint *= npc.sprint_drain;  // (a companion's Fleet)
                const Loadout& npc_lo = npc.actor_kind == 3 ? npc.loadout : config_.loadout;
                const auto shot = simulate_character(npc.state, npc.input, true, world_, npc_lo, own, dt);
                if (shot && npc.actor_kind == 3) {
                    fire_npc(npc, *shot);
                }
            } else {
                own = stats;
                own.move.radius = npc.radius > 0 ? npc.radius : stats.move.radius;
                simulate_character(npc.state, npc.input, true, world_, config_.loadout, own, dt);
            }
        }
    }
    // Shooting-range targets: patrol and respawn.
    for (RangeTarget& target : targets_) {
        if (!target.alive) {
            target.respawn_timer -= dt;
            if (target.respawn_timer <= 0) {
                target.alive = true;
                target.health = target.max_health;
            }
            continue;
        }
        const double dist = (target.patrol_end - target.home).length();
        if (target.speed > 0 && dist > 1e-3) {
            target.phase += target.speed * dt / dist;
            const double cycle = std::fmod(target.phase, 2.0);
            const double alpha = cycle <= 1.0 ? cycle : 2.0 - cycle;
            target.position = target.home + (target.patrol_end - target.home) * alpha;
            const double gy = world_.ground_at(target.position.x, target.position.z, target.position.y + 1.0, 0.5).height;
            if (gy > -1e8) target.position.y = gy;
        }
    }
    // World loadout switching channels.
    if (!conquest_) {
        for (Client& client : clients_) {
            if (client.switching_to >= 0) {
                if (client.life != Life::alive || client.switching_to >= int(client.custom_loadouts.size())) {
                    client.switching_to = -1;
                    client.switch_remaining = 0.0;
                } else if (city_spawn_screen(client)) {
                    // Bug report 209: begun before they were a live battle's
                    // fighter (it went live, or they walked back into it).
                    client.switching_to = -1;
                    client.switch_remaining = 0.0;
                    notify(client.entity, std::format("Loadout switch cancelled: in the battle for {}, pick your "
                                                      "loadout on the spawn screen when you respawn.",
                                                      city_battle_->setup().town_name));
                } else {
                    client.switch_remaining -= dt;
                    if (client.switch_remaining <= 0.0) {
                        sync_client_ammo(client, true);
                        client.loadout = size_t(client.switching_to);
                        client.switching_to = -1;
                        client.switch_remaining = 0.0;
                        client.stats = stats_for(loadout_of(client), client.species, config_.base_stats);
                        client.health = std::min(client.health, client.stats.max_health);
                        client.shield = client.stats.shield_capacity;
                        client.shield_recharge_timer = 0;
                        client.shield_disrupt_timer = 0;
                        reset_soldier_weapons(client);
                        const CombatState own = soldier_combat(client);
                        client.synced_std_ammo = remaining_unified_ammo(own, loadout_of(client), AmmoClass::standard);
                        client.synced_hvy_ammo = remaining_unified_ammo(own, loadout_of(client), AmmoClass::heavy);
                        if (store_ != nullptr && client.character != 0) {
                            try {
                                store_->update_economy(client.character, client.credits, client.faction_points,
                                                       client.experience, int(client.loadout));
                            } catch (const std::exception&) {
                            }
                        }
                        notify(client.entity, "Switched to " + loadout_of(client).name);
                        quest_event(client, "loadout");
                    }
                }
            }
        }
    }
    ++tick_;
    // A match's time alive, toward taking part (took_part).
    if (conquest_) {
        for (Client& client : clients_) {
            if (client.life == Life::alive) client.match_alive_seconds += dt;
        }
    }

    for (Client& client : clients_) {
        if (client.life != Life::alive) {
            continue;
        }
        client.shield_recharge_timer = std::max(0.0, client.shield_recharge_timer - dt);
        client.shield_disrupt_timer = std::max(0.0, client.shield_disrupt_timer - dt);
        const double capacity = client.stats.shield_capacity;
        const double over = std::max(0.0, client.stats.shield_overcharge);
        if (client.shield > capacity) {
            // Overcharged (a perk's: Overcharge): the extra drains away over 6 s.
            client.shield = std::max(capacity, client.shield - capacity * over / 6.0 * dt);
        } else if (client.shield_recharge_timer <= 0 && client.shield_disrupt_timer <= 0 && client.shield < capacity &&
                   client.stats.shield_recharge > 0) {
            client.shield = std::min(capacity, client.shield + client.stats.shield_recharge * dt);
            if (client.shield >= capacity && over > 0) client.shield = capacity * (1 + over);
        }
        if (!conquest_) {
            client.ammo_sync_timer += dt;
            sync_client_ammo(client, false);
            if (client.state.vehicle < 0) {
                if (const WeaponDef* sec = weapon_in_slot(loadout_of(client), secondary_slot); sec && sec->ammo > 0) {
                    const int clip = std::max(1, sec->rounds_per_clip);
                    const int full = sec->ammo * clip;
                    WeaponState& sw = client.state.combat.weapons[secondary_slot];
                    int cur = std::max<int>(0, sw.rounds) + std::max<int>(0, sw.reserve);
                    if (cur < full) {
                        client.secondary_recharge_timer += dt;
                        while (client.secondary_recharge_timer >= tactical_recharge_seconds && cur < full) {
                            client.secondary_recharge_timer -= tactical_recharge_seconds;
                            if (sw.rounds < clip) ++sw.rounds;
                            else sw.reserve = int16_t(std::max<int>(0, sw.reserve) + 1);
                            ++cur;
                        }
                    } else {
                        client.secondary_recharge_timer = 0.0;
                    }
                }
            }
        }
    }

    // Where everyone is this tick, kept for a second for rewinding.
    const size_t keep = size_t(config_.tick_rate) + 2;
    for (Client& client : clients_) {
        client.history.emplace_back(tick_, client.state.position);
        while (client.history.size() > keep) {
            client.history.pop_front();
        }
    }
    // Vehicles' and NPCs' too, turned as they were (bug report 19).
    const auto record = [&](std::deque<PoseSample>& history, const MoveState& s) {
        history.push_back({tick_, s.position, s.yaw, s.pitch, s.roll});
        while (history.size() > keep) history.pop_front();
    };
    for (Vehicle& v : vehicles_) {
        // (A driven one as its driver is: its own state is copied from theirs
        // a step later.)
        const Client* driver = v.driver != 0 ? find(v.driver) : nullptr;
        if (v.dead_for < 0) record(v.history, driver != nullptr ? driver->state : v.state);
    }
    for (Npc& npc : npcs_) {
        if (npc.life == Life::alive && !npc.hidden) record(npc.history, npc.state);
    }
    // Fallen out of the world (under the terrain with nothing below): brought
    // back, at no cost; empty vehicles taken away (server_services.cpp).
    rescue_fallen(1 / config_.tick_rate);
    update_unstuck(1 / config_.tick_rate);  // (wedged in the world: admin report 282)
    update_vehicles(1 / config_.tick_rate);
    shove_from_vehicles();  // (players on foot a vehicle on the move came into: aside of it)
    update_tow_cables(1 / config_.tick_rate);  // Stage 11
    advance_bolts();
    if (conquest_) {
        run_match();
    } else {
        for (Client& client : clients_) {
            if (client.life == Life::dead && tick_ >= client.respawn_tick && city_spawn_screen(client)) {
                return_to_waiting(client);  // a city battle's: the spawn screen (bug report 48)
            } else if (client.life == Life::dead && tick_ >= client.respawn_tick && !hold_for_reinforcements(client)) {
                respawn(client);
            } else if (client.life == Life::waiting) {
                // On a city battle's spawn screen: there once they've picked,
                // with a reinforcement for them; the battle over, or their
                // side out, back as anyone else (outside its area).
                if (!city_spawn_screen(client)) {
                    client.wants_spawn.reset();
                    respawn(client);
                } else if (reinforcements_fielded(client)) {
                    sit_out_city_battle(client);  // (none left for them: a spectator now, bug report 94)
                } else if (!hold_for_reinforcements(client)) {
                    spawn_city_fighter(client);
                }
            }
        }
    }
    advance_pickups();
    if (!conquest_) {
        update_city_battle(1 / config_.tick_rate);  // docs/CITY_BATTLES.md
        update_pvp(1 / config_.tick_rate);
        if (tick_ % uint32_t(std::max(1.0, config_.tick_rate)) == 0) update_planet_control();  // bug report 127
    }
    if (tick_ % 15 == 0) {
        check_quest_positions();
    }
    update_extractions(now_);
    if (tick_ % uint32_t(std::max(1.0, config_.tick_rate)) == 0) update_city_crossings();
    update_zones(1 / config_.tick_rate);  // T9
    if (tick_ % uint32_t(std::max(1.0, config_.tick_rate)) == 0) update_starport_presence();  // admin report 275
    if (!gates_.empty() && tick_ % uint32_t(std::max(1.0, config_.tick_rate)) == 0) tick_gates();  // docs/DUNGEONS.md, E4
    update_specialists(1 / config_.tick_rate);
    update_sabacc();

    net::Snapshot base_snapshot;
    base_snapshot.server_tick = tick_;
    // Every entity described once, with and without its strings (Stage 13:
    // a client is sent each entity's strings only when it may not have them).
    struct Described {
        net::EntityState full;
        net::EntityState lean;  // without its strings
    };
    const auto described = [](net::EntityState entity) {
        entity.static_key = net::static_key(entity);
        entity.has_static = true;
        Described out{entity, entity};
        out.lean.has_static = false;
        out.lean.name.clear();
        out.lean.appearance.clear();
        out.lean.weapon_model.clear();
        out.lean.anim_set.clear();
        out.lean.worn.clear();
        return out;
    };
    std::vector<Described> player_entities;
    player_entities.reserve(clients_.size());
    for (const Client& client : clients_) {
        player_entities.push_back(described(describe(client)));
    }
    const auto make_npc_entity = [&](const Npc& npc) {
        net::EntityState entity;
        entity.id = npc.entity;
        entity.state = npc.state;
        entity.health = float(npc.actor_kind >= 2 ? npc.health : config_.base_stats.max_health);
        entity.max_health = float(npc.actor_kind >= 2 ? npc.max_health : config_.base_stats.max_health);
        entity.life = npc.life;
        entity.spawn_count = npc.spawn_count;
        entity.team = -1;
        entity.look = npc.look;
        entity.pose = npc.pose;
        entity.actor_kind = npc.actor_kind;
        entity.passive = npc.passive;
        entity.colors = npc.colors;
        entity.scale = npc.scale;
        if (npc.actor_kind >= 2) {
            entity.name = npc.name;
        }
        if (npc.actor_kind == 2 || npc.actor_kind == 3 || npc.actor_kind == 5) {
            entity.level = uint8_t(std::clamp(npc.level, 0, 255));  // what you'd fight
            entity.elite = npc.elite;
        }
        if (npc.actor_kind == 3 || (npc.actor_kind == 4 && !npc.weapon_model.empty())) {
            entity.weapon_model = npc.weapon_model;
            entity.anim_set = npc.anim_set;
            // A lightsaber's (a Dark Jedi's, docs/JEDI.md): its blade's colour
            // and the combo it fights by, as a player's is sent.
            if (const WeaponDef* w = weapon_in_slot(npc.loadout, npc.state.combat.weapon); w && !w->saber_color.empty()) {
                entity.combo = w->combo;
                entity.saber = w->saber_color;
            }
        }
        return entity;
    };
    std::vector<Described> npc_entities;
    // Each one's gate, if it's a quest-only foe still standing (admin report
    // 348: unseen by those not on its steps; its body is everyone's).
    std::vector<const QuestGate*> npc_gates;
    npc_entities.reserve(npcs_.size());
    npc_gates.reserve(npcs_.size());
    npc_grid_.clear();
    for (const Npc& npc : npcs_) {
        if (!npc.hidden) {
            npc_grid_.insert(uint32_t(npc_entities.size()), npc.state.position);
            npc_entities.push_back(described(make_npc_entity(npc)));
            npc_gates.push_back(npc.life == Life::alive ? npc.gate.get() : nullptr);
        }
    }
    for (const std::vector<Bolt>* list : {&bolts_, &mines_}) {
        for (const Bolt& bolt : *list) {
            base_snapshot.bolts.push_back({bolt.id, bolt.drawn_owner(), bolt.drawn_weapon(), bolt.def.projectile,
                                           bolt.position, bolt.velocity, bolt.deflected, bolt.muzzle});
        }
    }
    base_snapshot.events = std::move(events_);
    events_.clear();
    base_snapshot.explosions = std::move(explosions_);
    explosions_.clear();
    base_snapshot.impacts = std::move(impacts_);
    impacts_.clear();
    for (const Pickup& pickup : pickups_) {
        base_snapshot.pickups.push_back({pickup.id, pickup.kind, pickup.position, float(pickup.life)});
    }
    for (const RangeTarget& t : targets_) {
        base_snapshot.targets.push_back({t.entity, t.name, t.position, float(t.health), float(t.max_health), t.alive});
    }
    std::set<uint32_t> city_gun_ids;  // (C9: sent only near)
    for (const Vehicle& v : vehicles_) {
        base_snapshot.vehicles.push_back(describe(v));
        if (v.city_gun >= 0) city_gun_ids.insert(v.id);
    }
    if (conquest_) {
        base_snapshot.match = conquest_->state();
    }
    put_ship_classes(base_snapshot);  // docs/SHIPS.md
    put_next_city_battle(base_snapshot);  // bug report 24
    put_city_fleet(base_snapshot);        // C9
    if (city_battle_) {
        base_snapshot.city_battle = city_battle_->state();  // docs/CITY_BATTLES.md
    }
    for (Client& client : clients_) {
        client.status.credits = client.credits;
        client.status.faction_points = client.faction_points;
        client.status.experience = client.experience;
        client.status.admin = client.admin;
        client.status.gm = client.gm;
        if (!conquest_) {  // PvP (docs/CITY_BATTLES.md)
            const int64_t wall = wall_now();
            client.status.pvp_side = client.pvp.flagged() ? int8_t(client.pvp.side) : int8_t(-1);
            client.status.pvp_kind = uint8_t(client.pvp.kind);
            client.status.unflag_in =
                uint16_t(std::clamp<int64_t>(client.pvp.unflag_at ? client.pvp.unflag_at - wall : 0, 0, 65535));
            client.status.battle_flag_in = uint16_t(
                std::clamp<int64_t>(client.pvp.battle_ends_at ? client.pvp.battle_ends_at - wall : 0, 0, 65535));
            client.status.pick_in =
                client.pick_deadline >= 0 ? float(std::max(0.0, client.pick_deadline - now_)) : -1.0f;
            client.status.city_fighter = city_spawn_screen(client);  // (bug report 209)
        }
        client.status.active_loadout = uint8_t(client.loadout);
        client.status.switching_loadout = int8_t(client.switching_to);
        client.status.switch_progress =
            client.switching_to >= 0
                ? float(std::clamp(1.0 - client.switch_remaining / loadout_switch_time, 0.0, 1.0))
                : 0.0f;
        client.status.tactical_next = 0;
        client.status.target = client.target;
        client.status.missile_target = client.missile_target;
        client.status.missile_lock = float(client.missile_lock);
        client.status.incoming_missile = float(incoming_missile(client));
        if (!conquest_ && client.state.vehicle < 0) {
            if (const WeaponDef* sec = weapon_in_slot(loadout_of(client), secondary_slot); sec && sec->ammo > 0) {
                const WeaponState& sw = client.state.combat.weapons[secondary_slot];
                if (std::max<int>(0, sw.rounds) + std::max<int>(0, sw.reserve) < sec->ammo * std::max(1, sec->rounds_per_clip)) {
                    client.status.tactical_next = uint8_t(std::clamp(
                        int(std::ceil(tactical_recharge_seconds - client.secondary_recharge_timer)), 1, 255));
                }
            }
        }
        client.status.extract_progress =
            client.extract_started >= 0.0 && extract_time_for(client) > 0.0
                ? float(std::clamp((now_ - client.extract_started) / extract_time_for(client), 0.0, 1.0))
                : -1.0f;
        client.status.extract_site_x = float(client.last_extract_site.x);
        client.status.extract_site_z = float(client.last_extract_site.z);
        client.status.extract_spacing =
            client.has_extracted ? float(extract_spacing_for(client, ResourceCategory::mineral)) : 0.0f;
        client.status.forage_spacing =
            client.has_extracted ? float(extract_spacing_for(client, ResourceCategory::flora)) : 0.0f;
        const uint8_t new_combat_level = uint8_t(std::clamp(combat_level_of(client), 1, 100));
        if (new_combat_level != client.status.combat_level) {
            client.status.combat_level = new_combat_level;
            ++client.quest_rev;
            client.quest_sync_tick = 0;
        }
        client.status.inventory_rev = client.inventory_rev;
        net::Snapshot client_snapshot = base_snapshot;
        // Interest management (Stage 13): outside a match, only what's near.
        {
            const bool open_world = !conquest_;
            const Vec3 at = client.state.position;
            std::set<uint32_t> seen;
            const auto d2_to = [&](Vec3 p) {
                const double dx = p.x - at.x, dz = p.z - at.z;
                return dx * dx + dz * dz;
            };
            // Within radius, or kept while within its margin once sent.
            const auto in_view = [&](uint32_t id, double d2, double radius) {
                if (!open_world || radius <= 0 || d2 <= radius * radius) {
                    return true;
                }
                const double outer = radius + config_.view_margin;
                return d2 <= outer * outer && client.seen_entities.contains(id);
            };
            const auto add = [&](const Described& e) {
                if (e.full.id != client.entity && hidden_from(client.entity, e.full.id)) {
                    return;  // cloaked or smoked from this client (Stage 12)
                }
                if (std::find(client.hidden_npcs.begin(), client.hidden_npcs.end(), e.full.id) !=
                    client.hidden_npcs.end()) {
                    return;  // a quest person who turned on this player (QuestStep::turns)
                }
                auto [it, fresh] = client.sent_static.try_emplace(e.full.id);
                Client::SentStatic& sent = it->second;
                bool full = false;
                if (fresh || sent.key != e.full.static_key) {
                    sent = {e.full.static_key, tick_, tick_};
                    full = true;
                } else if (tick_ - sent.since < 8 || tick_ - sent.last_full >= 90) {
                    // Again for the first few ticks (in case one's lost), then now and then.
                    sent.last_full = tick_;
                    full = true;
                }
                client_snapshot.entities.push_back(full ? e.full : e.lean);
                // Only its own in full: everyone else's as drawn.
                client_snapshot.entities.back().full_state = e.full.id == client.entity;
                seen.insert(e.full.id);
                ++perf_.entities_sent;
                perf_.static_sent += full ? 1 : 0;
            };
            for (const Described& e : player_entities) {
                if (e.full.id == client.entity || in_view(e.full.id, d2_to(e.full.state.position), config_.player_view_radius)) {
                    add(e);
                }
            }
            const auto gated = [&](size_t index) {
                return npc_gates[index] != nullptr && !gate_open(npc_gates[index], client.entity);
            };
            if (!open_world || config_.npc_view_radius <= 0) {
                for (size_t i = 0; i < npc_entities.size(); ++i) {
                    if (!gated(i)) add(npc_entities[i]);
                }
            } else {
                npc_grid_.for_each_near(at, config_.npc_view_radius + config_.view_margin,
                                        [&](uint32_t index, Vec3, double d2) {
                                            const Described& e = npc_entities[index];
                                            if (!gated(index) && in_view(e.full.id, d2, config_.npc_view_radius)) {
                                                add(e);
                                            }
                                        });
            }
            // A city battle's capital ships' guns (C9, some 85 of them, each
            // a vehicle's worth of every snapshot): only to those near one, a
            // ship's pilots and boarders, past the guns' reach (auto_turret_range,
            // 380 m), up and down too (kept within the margin once sent). The
            // town's, a kilometre under the ships, aren't sent them.
            if (open_world && !city_gun_ids.empty()) {
                constexpr double city_gun_view_radius = 600;
                std::erase_if(client_snapshot.vehicles, [&](const net::VehicleState& s) {
                    if (!city_gun_ids.contains(s.id)) return false;
                    const Vec3 d = s.position - at;
                    if (!in_view(s.id, d.dot(d), city_gun_view_radius)) return true;
                    seen.insert(s.id);
                    return false;
                });
            }
            std::erase_if(client.sent_static, [&](const auto& entry) { return !seen.contains(entry.first); });
            client.seen_entities = std::move(seen);
            if (open_world && config_.effect_view_radius > 0) {
                const double r2 = config_.effect_view_radius * config_.effect_view_radius;
                std::erase_if(client_snapshot.bolts, [&](const net::BoltState& b) {
                    return b.owner != client.entity && d2_to(b.position) > r2;
                });
                std::erase_if(client_snapshot.explosions, [&](const net::Explosion& x) {
                    return x.owner != client.entity && d2_to(x.position) > r2;
                });
                std::erase_if(client_snapshot.impacts, [&](const net::Impact& x) {
                    return x.owner != client.entity && d2_to(x.position) > r2;
                });
            }
        }
        if (!corpse_loots_.empty()) {
            // Far enough that its loot beam shows from across a fight: only
            // its owner (the killing blow) is sent it, the nearest 8 at most.
            constexpr double corpse_range2 = 200.0 * 200.0;
            std::vector<std::pair<double, size_t>> nearby;
            for (size_t ci = 0; ci < corpse_loots_.size(); ++ci) {
                const CorpseLoot& c = corpse_loots_[ci];
                if (c.items.empty()) continue;
                if (c.owner_entity != 0 && c.owner_entity != client.entity) continue;
                const double dx = c.position.x - client.state.position.x;
                const double dz = c.position.z - client.state.position.z;
                const double d2 = dx * dx + dz * dz;
                if (d2 <= corpse_range2) {
                    nearby.push_back({d2, ci});
                }
            }
            if (nearby.size() > 8) {
                std::partial_sort(nearby.begin(), nearby.begin() + 8, nearby.end());
                nearby.resize(8);
            }
            for (const auto& [_, ci] : nearby) {
                const CorpseLoot& c = corpse_loots_[ci];
                // (Its remains, until someone's had them.)
                client_snapshot.corpses.push_back(
                    {c.npc_entity, c.name, c.position, c.items, c.harvested ? net::Remains::none : c.remains});
            }
        }
        client_snapshot.last_input = client.last_input;
        client_snapshot.field = field_state_for(client.entity);
        client_snapshot.you = client.status;
        if (client.seat) {
            // A bot in its seat: as built, not encoded, packed and sent.
            auto shown = std::make_shared<const net::Snapshot>(std::move(client_snapshot));
            std::lock_guard lock(client.seat->mutex);
            client.seat->snapshots.push_back(std::move(shown));
            while (client.seat->snapshots.size() > BotSeat::max_waiting) {
                client.seat->snapshots.pop_front();
            }
        } else {
            const uint32_t snapshot_tick = client_snapshot.server_tick;
            std::vector<uint8_t> bytes = net::encode(net::Message{std::move(client_snapshot)});
            // Packed against the newest snapshot the client holds, if it's one
            // still kept here; otherwise against nothing (docs/BACKEND.md).
            net::PackedSnapshot packed{snapshot_tick, 0, {}};
            std::span<const uint8_t> baseline;
            for (const auto& [tick, sent] : client.sent_snapshots) {
                if (tick == client.snapshot_ack) {
                    packed.baseline = tick;
                    baseline = sent;
                }
            }
            packed.data = net::deflate_with(bytes, baseline);
            const std::vector<uint8_t> wire = net::encode(net::Message{std::move(packed)});
            ++perf_.snapshots;
            perf_.snapshot_bytes += wire.size();
            perf_.snapshot_unpacked_bytes += bytes.size();
            perf_.largest_snapshot = std::max(perf_.largest_snapshot, wire.size());
            link_.send(client.endpoint, wire);
            client.sent_snapshots.emplace_back(snapshot_tick, std::move(bytes));
            while (client.sent_snapshots.size() > max_sent_snapshots) {
                client.sent_snapshots.pop_front();
            }
        }
        if (client.inventory_rev != client.acked_inventory_rev &&
            (client.last_sync_tick == 0 || tick_ - client.last_sync_tick >= 8)) {
            send_inventory_sync(client);
        }
        if (quest_book_ != nullptr && client.quest_rev != client.acked_quest_rev &&
            (client.quest_sync_tick == 0 || tick_ - client.quest_sync_tick >= 8)) {
            send_quest_sync(client);
        }
        if (config_.professions != nullptr && client.profession_rev != client.acked_profession_rev &&
            (client.profession_sync_tick == 0 || tick_ - client.profession_sync_tick >= 8)) {
            send_profession_sync(client);
        }
        if (client.crafting_rev != client.acked_crafting_rev &&
            (client.crafting_sync_tick == 0 || tick_ - client.crafting_sync_tick >= 8)) {
            send_crafting_sync(client);
        }
        if (client.career_rev != client.acked_career_rev &&
            (client.career_sync_tick == 0 || tick_ - client.career_sync_tick >= 8)) {
            send_career_sync(client);
        }
        if ((config_.structures || !gates_.empty()) && !client.bot && client.acked_structures_rev != structures_rev_ &&
            (client.structures_sync_tick == 0 || tick_ - client.structures_sync_tick >= 8)) {
            send_structure_sync(client);
        }
        if (client.sabacc_rev != client.acked_sabacc_rev &&
            (client.sabacc_sync_tick == 0 || tick_ - client.sabacc_sync_tick >= 8)) {
            send_sabacc_sync(client);
        }
        if (client.arcade.revision != client.acked_arcade_rev &&
            (client.arcade_sync_tick == 0 || tick_ - client.arcade_sync_tick >= 8)) {
            send_arcade_sync(client);
        }
        if (client.group_present) {
            refresh_group_sync(client);
            if (client.group_rev != client.acked_group_rev &&
                (client.group_sync_tick == 0 || tick_ - client.group_sync_tick >= 8)) {
                send_group_sync(client);
            }
            refresh_social_sync(client);
            if (client.social_rev != client.acked_social_rev &&
                (client.social_sync_tick == 0 || tick_ - client.social_sync_tick >= 8)) {
                send_social_sync(client);
            }
        }
        if (client.chat_acked < chat_->latest() &&
            (client.chat_sent < chat_->latest() || client.chat_sync_tick == 0 || tick_ - client.chat_sync_tick >= 8)) {
            send_chat_sync(client);
        }
        if (client.transfer) {
            send(client.endpoint, *client.transfer);
        }
    }
    if (bot_seats) {
        bot_seats->publish(tick_);  // the seated bots' turn to think
    }
    // Transferred clients that never said goodbye.
    std::erase_if(clients_, [&](const Client& client) {
        const bool gone = client.transfer && tick_ >= client.transfer_tick;
        if (gone) {
            say(std::format("{} (entity {}) transferred", client.name, client.entity));
            if (client.chat_present) chat_->depart(client.name, now_);
            if (client.group_present) groups_->absent(client.name, group_where());
            report_left_match(client);
            retire_ambushes(client);
            city_battle_departed(client);
            save({&client, 1});
        }
        return gone;
    });
    const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - tick_started).count();
    ++perf_.ticks;
    perf_.tick_seconds += took;
    perf_.worst_tick = std::max(perf_.worst_tick, took);
}

void GameServer::run_match() {
    const double dt = 1 / config_.tick_rate;
    const Battlefield& field = conquest_->battlefield();
    for (Client& client : clients_) {
        if (client.life == Life::dead && tick_ >= client.respawn_tick) {
            return_to_waiting(client);
        }
        // So do death regions, at once, and falling through a hole in the
        // terrain with nothing below (flyers in space use min_fly_y instead).
        const auto classes = vehicle_classes();
        // (A soldier's state.vehicle is its vehicle's class, not its place
        // in vehicles_: read as the latter, pilots were often taken for
        // soldiers and killed by the soldiers' bounds.)
        const bool in_flyer = client.state.vehicle >= 0 && size_t(client.state.vehicle) < classes.size() &&
                              classes[size_t(client.state.vehicle)].kind == VehicleKind::flyer;
        // Under a space battle's floor, a flyer dies. Anyone else fallen that
        // far under a map (out through a hole or a wall where no death
        // region waits) is brought back to the spawn screen with nothing
        // lost (rescue_fallen: that's no fall, fall_damage.h).
        const double death_y = (in_flyer && field.is_space()) ? field.min_fly_y - 50.0 : -1e18;
        // (Not Orbital Assault's pilots: its maps' death regions are walls
        // against soldiers climbing out, Yavin 4's 175 m tall, and pilots have
        // the sky to the FlyBounds.)
        const bool exempt = in_flyer && field.mode == GameMode::orbital_assault;
        if (client.life == Life::alive &&
            ((!exempt && conquest_->deadly(client.state.position, !in_flyer)) || client.state.position.y < death_y)) {
            kill(client, 0);
            continue;
        }
        // Damage regions hurt so much a second, armor or not (Mustafar's
        // lava, at once); not a crew inside a vehicle (the vehicle takes
        // the region's vehicle rate: Polis Massa's vacuum, none, so AAT
        // crews it hovered out into burned in it, a dozen a battle).
        if (client.life == Life::alive && client.state.vehicle < 0) {
            if (const double rate = field.damage_rate(client.state.position); rate > 0) {
                client.health = std::max(0.0, client.health - rate * dt);
                if (client.health <= 0) {
                    kill(client, 0);
                    continue;
                }
            }
        }
        // Health and ammo droids: every so often (each its own delay), to
        // whoever stands by them (while the droid is intact).
        if (client.life == Life::alive) {
            for (size_t i = 0; i < field.powerups.size(); ++i) {
                if (!conquest_->powerup_alive(i)) {
                    continue;
                }
                const PowerupStation& station = field.powerups[i];
                const double prev = (tick_ > 0 ? tick_ - 1 : 0) * dt / station.delay;
                const double now = tick_ * dt / station.delay;
                if (std::floor(now) == std::floor(prev) || !station.reaches(client.state.position)) {
                    continue;
                }
                heal(client, station.health);
                // An ammo droid tops up a step at a time, as Battlefront's did:
                // tactical recharge + 50 Standard Tibanna Cells each visit up
                // to 200 Standard Tibanna Cells held.
                resupply_at_droid(client, std::min(station.ammo, droid_ammo_step));
            }
        }
        // Leaving the battlefield kills, after a warning.
        if (client.life == Life::alive &&
            !(in_flyer ? field.contains_flying(client.state.position) : field.contains(client.state.position))) {
            client.outside += dt;
            if (client.outside >= field.out_of_bounds_time) {
                kill(client, 0);
            }
        } else {
            client.outside = 0;
        }
    }

    std::vector<Conquest::Unit> units;
    for (const Client& client : clients_) {
        if (client.life == Life::alive) {
            units.push_back({client.team, client.state.position, client.entity, client.state.vehicle < 0});
            // Stage 12: a Smuggler slices command posts as fast as two
            // (a second unit that can't carry a flag: no entity, on foot).
            if (client.state.vehicle < 0 && granted(client, "smuggler", "post_slicer")) {
                units.push_back({client.team, client.state.position, 0, true});
            }
        }
    }
    if (conquest_->state().phase == Phase::live) {
        match_live_time_ += dt;
        if (field.is_space()) sample_space(dt);
    }
    const auto match_events = conquest_->step(dt, units, clients_.size());
    for (size_t i = 0; i < field.destructibles.size(); ++i) {
        world_.set_destroyed(i, !conquest_->destructible_alive(i));
    }
    for (const MatchEvent& event : match_events) {
        switch (event.kind) {
        case MatchEvent::went_live:
            say("the match is live");
            bolts_.clear();
            mines_.clear();
            pickups_.clear();
            match_live_time_ = 0;
            match_captures_ = 0;
            space_tally_ = {};
            space_sample_wait_ = 0;
            for (Client& client : clients_) {
                client.kills = client.deaths = client.captures = 0;
                client.weapon_kills.clear();
                reset_match_awards(client);
                client.battle_profession_xp.clear();
                return_to_waiting(client);
            }
            break;
        case MatchEvent::restarted:
            say("warmup for the next match");
            pickups_.clear();
            for (Client& client : clients_) {
                return_to_waiting(client);
            }
            break;
        case MatchEvent::ended: {
            say(event.team >= 0 ? std::format("{} won", field.teams[size_t(event.team)].name)
                                : std::string("the match is a draw"));
            MatchResult result{field.name, event.team, {}};
            result.mode = field.mode;
            result.teams = {field.teams[0].name, field.teams[1].name};
            result.tickets = conquest_->state().tickets;
            result.scores = conquest_->state().scores;
            result.duration = match_live_time_;
            result.captures = match_captures_;
            if (field.is_space()) {
                result.space_monitored = true;
                result.space = space_telemetry();
            }
            for (const Client& client : clients_) {
                say(std::format("  {:<16} {:<12} {} kills, {} deaths, {} captures", client.name,
                                field.team(client.team).name, client.kills, client.deaths, client.captures));
                result.players.push_back(player_result(client));
            }
            if (on_match_ended) {
                on_match_ended(result);
            }
            break;
        }
        case MatchEvent::captured:
        case MatchEvent::neutralized: {
            const CommandPost& post = field.posts[size_t(event.post)];
            for (Client& client : clients_) {
                // (On foot: a vehicle's riders neither took nor held it, bug report 195.)
                if (client.team == event.team && client.life == Life::alive && client.state.vehicle < 0 &&
                    post.contains(client.state.position)) {
                    ++client.captures;
                    award_progress(client, AwardCount::points, points_per_capture);
                }
            }
            events_.push_back({event.kind == MatchEvent::captured ? net::CombatEvent::captured
                                                                   : net::CombatEvent::neutralized,
                               uint32_t(event.team), uint32_t(event.post), 0});
            say(std::format("{} {} {}", field.teams[size_t(event.team)].name,
                            event.kind == MatchEvent::captured ? "captured" : "neutralized", post.shown_name()));
            ++match_captures_;
            break;
        }
        case MatchEvent::flag_taken:
        case MatchEvent::flag_dropped:
        case MatchEvent::flag_returned:
        case MatchEvent::flag_captured: {
            // CombatEvent: attacker = the soldier (0: none), victim = the flag, damage = the team.
            const auto kind = event.kind == MatchEvent::flag_taken      ? net::CombatEvent::flag_taken
                              : event.kind == MatchEvent::flag_dropped  ? net::CombatEvent::flag_dropped
                              : event.kind == MatchEvent::flag_returned ? net::CombatEvent::flag_returned
                                                                        : net::CombatEvent::flag_captured;
            events_.push_back({kind, event.entity, uint32_t(event.post), float(event.team)});
            if (event.kind == MatchEvent::flag_captured) {
                ++match_captures_;
                if (Client* carrier = find(event.entity)) {
                    ++carrier->captures;
                    award_progress(*carrier, AwardCount::points, points_per_capture);
                }
            }
            if (event.team >= 0 && event.team < 2) {
                const char* what = event.kind == MatchEvent::flag_taken     ? "took a flag"
                                   : event.kind == MatchEvent::flag_dropped ? "dropped a flag"
                                   : event.kind == MatchEvent::flag_returned ? "returned their flag"
                                                                             : "captured a flag";
                say(std::format("{} {}", field.teams[size_t(event.team)].name, what));
            }
            break;
        }
        }
    }
    // Bug report 76: once a second while it's live, its players' figures so
    // far (not its bots'), for the hub to pay what they've earned since.
    progress_wait_ -= dt;
    if (on_match_progress && conquest_->state().phase == Phase::live && progress_wait_ <= 0) {
        progress_wait_ = 1.0;
        std::vector<PlayerResult> figures;
        for (const Client& client : clients_) {
            if (!client.bot && !client.bot_ticketed) figures.push_back(player_result(client));
        }
        for (const PlayerResult& player : figures) on_match_progress(player);
    }

    for (Client& client : clients_) {
        if (client.life != Life::waiting || !client.wants_spawn) {
            continue;
        }
        if (hold_for_reinforcements(client)) continue;
        const size_t loadout = client.wants_spawn->loadout;
        const size_t post = client.wants_spawn->post;
        const size_t avail_loadouts =
            client.custom_loadouts.empty() ? field.team(client.team).loadouts.size() : client.custom_loadouts.size();
        if (loadout < avail_loadouts && post == beacon_spawn_post && spawn_at_beacon(client, loadout)) {
            continue;  // Stage 12: at a squad spawn beacon
        }
        if (loadout < avail_loadouts && can_spawn_at(client.team, post)) {
            spawn_at_post(client, loadout, post);
        }
    }
}

void GameServer::return_to_waiting(Client& client) {
    // Out of any vehicle first: a pilot sent back to spawn (the warmup over)
    // mustn't stay its driver, nor keep its class in their state.
    if (client.state.vehicle >= 0) leave_vehicle(client);
    client.remote_chair = -1;
    client.life = Life::waiting;
    client.health = 0;
    client.shield = 0;
    client.outside = 0;
    client.wants_spawn.reset();
    client.state.velocity = {};
}

bool GameServer::is_mobile_spawn(const Vehicle& vehicle, int team, const Battlefield& field,
                                 std::span<const VehicleClass> classes) const {
    if (vehicle.dead_for >= 0 || vehicle.team < 0 || vehicle.team != team ||
        size_t(vehicle.cls) >= classes.size()) {
        return false;
    }
    const VehicleClass& cls = classes[size_t(vehicle.cls)];
    if (!cls.is_transport || cls.spawn_points.empty()) {
        return false;
    }
    if (vehicle.driver != 0) {
        return true;
    }
    if (vehicle.spawn >= 0 && size_t(vehicle.spawn) < field.vehicle_spawns.size()) {
        const Vec3 origin = field.vehicle_spawns[size_t(vehicle.spawn)].position;
        return (vehicle.state.position - origin).length() > 25.0;
    }
    return false;
}

bool GameServer::reinforcements_fielded(const Client& client) const {
    std::optional<double> left;
    int side = -1;
    if (conquest_) {
        side = client.team;
        left = conquest_->reinforcements(side);
    } else if (city_battle_ && client.battle_side >= 0 && city_battle_->fighting(client.battle_side) &&
               city_battle_->state().phase == CityPhase::live) {
        side = client.battle_side;
        left = double(city_battle_->state().tickets[size_t(side)]);
    }
    if (!left) return false;
    const auto alive = std::count_if(clients_.begin(), clients_.end(), [&](const Client& c) {
        return &c != &client && !c.transfer && c.life == Life::alive && (conquest_ ? c.team : c.battle_side) == side;
    });
    return double(alive) >= std::ceil(*left);
}

bool GameServer::hold_for_reinforcements(Client& client) {
    if (city_benched(client)) {  // (an out side's bot: never back, bug report 48)
        client.held_for_reinforcements = true;
        return true;
    }
    if (!reinforcements_fielded(client)) {
        client.held_for_reinforcements = false;
        return false;
    }
    if (!client.held_for_reinforcements && !client.bot) {
        notify(client.entity, "Every reinforcement your side has left is already in the field: you'll go in when one falls");
    }
    client.held_for_reinforcements = true;
    return true;
}

bool GameServer::can_spawn_at(int team, size_t post) const {
    if (!conquest_) {
        return false;
    }
    const Battlefield& field = conquest_->battlefield();
    if (post < field.posts.size()) {
        return conquest_->can_spawn(team, post);
    }
    if (conquest_->state().phase == Phase::ended || team < 0 || team >= 2) {
        return false;
    }
    size_t idx = post - field.posts.size();
    const auto classes = vehicle_classes();
    for (const Vehicle& v : vehicles_) {
        if (is_mobile_spawn(v, team, field, classes)) {
            if (idx-- == 0) {
                return true;
            }
        }
    }
    return false;
}

void GameServer::spawn_at_post(Client& client, size_t loadout_index, size_t post_index) {
    const Battlefield& field = conquest_->battlefield();
    const uint32_t slot = next_spawn_slot_++;
    Vec3 position;
    double face_yaw = 0;
    bool exact_height = false;
    double from_y = 0;
    std::string spawn_name;
    if (post_index >= field.posts.size()) {
        // Mobile transport spawn (commandflyer spawn points).
        size_t wanted = post_index - field.posts.size();
        const Vehicle* transport = nullptr;
        const auto classes = vehicle_classes();
        for (const Vehicle& v : vehicles_) {
            if (is_mobile_spawn(v, client.team, field, classes)) {
                if (wanted-- == 0) {
                    transport = &v;
                    break;
                }
            }
        }
        if (transport == nullptr) {
            return;
        }
        const VehicleClass& cls = classes[size_t(transport->cls)];
        spawn_name = cls.label;
        const Vec3 local = cls.spawn_points[slot % cls.spawn_points.size()];
        position = vehicle_to_world(transport->state.position, transport->state.yaw, local);
        face_yaw = transport->state.yaw;
        exact_height = !transport->state.grounded;
        from_y = position.y;
    } else {
        const CommandPost& post = field.posts[post_index];
        spawn_name = post.shown_name();
        // At the post's spawn points in turn, or spread around it (golden-angle
        // steps); facing away from it.
        const double angle = double(slot) * 2.399963;
        // Natives at its ally spawn points, if it has them.
        const bool ally = client.team == natives_team && !post.ally_spawn_points.empty();
        const auto& points = ally ? post.ally_spawn_points : post.spawn_points;
        position = points.empty() ? post.position + Vec3{std::cos(angle), 0, std::sin(angle)} * post.spawn_radius
                                  : points[slot % points.size()];
        // (Not a capital ship's hangar's, Orbital Assault's: up in the sky
        // past the soldiers' bounds, they put its soldiers on the ground below.)
        if (!post.aboard) {
            position.x = std::clamp(position.x, field.min_x, field.max_x);
            position.z = std::clamp(position.z, field.min_z, field.max_z);
        }
        position = world_.clamp(position);
        // On the surface at the spawn point's height, if it has one; else on
        // the terrain (or what stands on it).
        from_y = ally || post.aboard || (post.spawn_heights && !post.spawn_points.empty())
                     ? position.y
                     : world_.terrain().height_at(position.x, position.z);
        face_yaw = std::atan2(-(position.x - post.position.x), -(position.z - post.position.z));
    }
    if (conquest_ && client.spawn_count > 0 && !client.custom_loadouts.empty()) {
        const Loadout& prev = loadout_of(client);
        const int rem_std = remaining_unified_ammo(client.state.combat, prev, AmmoClass::standard);
        const int rem_hvy = remaining_unified_ammo(client.state.combat, prev, AmmoClass::heavy);
        bool ran_dry = false;
        // To the loadouts on the same stacks only: another stack keeps its
        // own count (Eyvarr Kresh, 2026-12-27). (prev is one of them: its
        // stacks are read before it changes, and carrying doesn't change them.)
        const Loadout from = prev;
        for (Loadout& lo : client.custom_loadouts) {
            // An effect heavy ammo run out last life: plain warheads from this
            // one. (Standard rounds run out get free ones: top_up_battle_ammo.)
            ran_dry |= carry_ammo_left(lo, shares_ammo_pool(from, lo, AmmoClass::standard) ? rem_std : -1,
                                       shares_ammo_pool(from, lo, AmmoClass::heavy) ? rem_hvy : -1);
        }
        if (ran_dry) {
            ++client.inventory_rev;  // (its guns as they are now, to the client)
            client.last_sync_tick = 0;
            notify(client.entity, "Out of special heavy ammo: firing standard warheads");
        }
    }
    client.loadout = loadout_index;
    const Loadout& loadout = loadout_of(client);
    client.stats = stats_for(loadout, client.species, config_.base_stats);
    constexpr double spawn_lift = 1;
    if (!exact_height) {
        position.y = world_.support_at(position.x, position.z, from_y + spawn_lift, client.stats.move.step_up).height;
    }

    client.state = MoveState{};
    client.state.position = position;
    client.state.yaw = float(face_yaw);
    reset_loadout(client.state, loadout, client.stats);
    client.health = client.stats.max_health;
    client.enemy_hurt = 0;
    client.armor_pending.clear();  // (a new life: its armor lessons too, 4.3)
    client.life_hit_enemy = false;
    client.armor_lessons.clear();
    client.shield = client.stats.shield_capacity;
    client.shield_recharge_timer = 0;
    client.shield_disrupt_timer = 0;
    client.life = Life::alive;
    client.outside = 0;
    client.history.clear();
    client.wants_spawn.reset();
    ++client.spawn_count;
    say(std::format("{} spawned with {} at {}", client.name, loadout.name, spawn_name));
}

void GameServer::fire(Client& shooter, const Shot& shot, double view_tick) {
    const auto classes = vehicle_classes();
    const bool driving = shooter.state.vehicle >= 0 && size_t(shooter.state.vehicle) < classes.size();
    const VehicleSeat* seat = driving ? vehicle_seat(classes[size_t(shooter.state.vehicle)], shooter.state.seat) : nullptr;
    const bool in_flyer = driving && classes[size_t(shooter.state.vehicle)].kind == VehicleKind::flyer;
    if (seat != nullptr && seat->tow_lock_range > 0) {
        fire_tow_cable(shooter, *seat);  // Stage 11: a harpoon, not a bolt
        return;
    }
    const Loadout& lo = seat       ? seat->loadout
                        : driving ? classes[size_t(shooter.state.vehicle)].loadout
                                  : loadout_of(shooter);
    const WeaponDef* def = weapon_in_slot(lo, shot.weapon);
    if (def == nullptr) {
        return;
    }
    WeaponDef backup_def;
    if (shot.backup_ammo && !driving && shot.weapon >= 0 && shot.weapon < weapon_slots) {
        const WeaponDef& base = lo.plain_weapons[size_t(shot.weapon)] ? *lo.plain_weapons[size_t(shot.weapon)] : *def;
        backup_def = base;
        backup_def.damage *= backup_standard_ammo_damage;
        if (backup_def.damage_final >= 0) backup_def.damage_final *= backup_standard_ammo_damage;
        backup_def.explosion_damage *= backup_standard_ammo_damage;
        def = &backup_def;
    }
    const WeaponDef& weapon = *def;
    if (weapon.projectile != Projectile::cloak) {
        break_cloak(shooter);  // Stage 12 (a stealth field is its own: sync_gadgets)
    }
    // A city battle's spectator (bug report 56): their shots are only drawn,
    // faint; they drop, mend and earn nothing.
    const bool ghost = shooter.spectating;
    if (shot.release) {
        release_gadget(shooter, shot.weapon, weapon);  // a detpack set off, a droid brought down
        return;
    }
    // A Tactician's gadget is paid for what it does (docs/XP_BALANCE.md 4.5):
    // its kills (credit_profession, 125%), a dispenser's pickups an ally takes
    // (advance_pickups), a stealth field near enemies (sync_gadgets), a fusion
    // cutter what it mends (below). Until 2026-12-22, any use every 5 s.
    const bool repairing = weapon.projectile == Projectile::repair;
    if (weapon.projectile == Projectile::cloak) {
        return;  // (on: sync_gadgets shows it)
    }
    if (weapon.projectile == Projectile::dispense) {
        // A powerup dispenser: its pickup, dropped a step ahead.
        if (driving || ghost) return;
        const double yaw = shooter.state.yaw;
        Vec3 at = shooter.state.position + Vec3{-std::sin(yaw), 0, -std::cos(yaw)} * 1.5;
        at.y = world_.support_at(at.x, at.z, shooter.state.position.y + 1.0, 1.5).height;
        const ProfessionDef* by = config_.professions ? config_.professions->for_archetype(weapon.archetype) : nullptr;
        spawn_pickup(PickupKind(std::min<size_t>(weapon.dispense, pickup_kind_count - 1)), at, shooter.entity,
                     by != nullptr ? by->id : std::string());
        return;
    }
    if (repairing) {
        if (driving || ghost) return;
        // Its experience is what it mends (bug report 210: it was paid for
        // holding it, mending or not): a use that mends its whole amount owes
        // a use's share of tactician_repair_units' rate, a part of one that
        // part, nothing mended nothing; whole points paid at most that often.
        const double mended = fire_repair(shooter, shot, weapon);
        const ProfessionDef* p = config_.professions ? config_.professions->for_archetype(weapon.archetype) : nullptr;
        if (p != nullptr && p->id == "tactician") {
            shooter.perks.repair_xp_owed +=
                mended * tactician_repair_units * double(level_unit_xp(specialist_level(shooter, p->id))) *
                std::max(0.05, weapon.shot_delay) / tactician_use_every;
            if (shooter.perks.repair_xp_owed >= 1 - 1e-9 && perk_clock() - shooter.perks.tool_xp_at >= tactician_use_every) {
                const auto xp = int64_t(std::floor(shooter.perks.repair_xp_owed + 1e-9));
                shooter.perks.repair_xp_owed = std::max(0.0, shooter.perks.repair_xp_owed - double(xp));
                shooter.perks.tool_xp_at = perk_clock();
                const XpSource xp_from(*this, "ability");
                earn_profession_xp(shooter, p->id, xp);
            }
        }
        return;
    }
    if (weapon.projectile == Projectile::jump) {
        // A jump pack: no shot, its user lifted up and forward (not from a vehicle).
        if (driving) return;
        MoveState s = shooter.state;
        const double yaw = s.yaw;
        const Vec3 forward{-std::sin(yaw), 0, -std::cos(yaw)};
        s.velocity = s.velocity * 0.5 + forward * (weapon.jump * 0.6);
        s.velocity.y = weapon.jump;
        s.grounded = false;
        set_state(shooter.entity, s);
        shooter.fall_safe = true;  // (its landing never hurts: fall_damage.h)
        return;
    }
    if (weapon.projectile == Projectile::heal) {
        // A medpack: no shot, its user healed, at once or over its time.
        if (weapon.heal_time > 0) {
            TimedEffect e;
            e.id = "medpack";
            e.name = "Medpack";
            e.source = shooter.entity;
            e.remaining = e.duration = weapon.heal_time;
            e.heal_per_second = weapon.heal / weapon.heal_time;
            give_effect(shooter, std::move(e));
        } else {
            heal(shooter, weapon.heal);
        }
        return;
    }
    // The tick being simulated is tick_ + 1; the shooter saw others at view_tick.
    const double rewind = std::clamp(double(tick_ + 1) - view_tick, 0.0, config_.max_rewind * config_.tick_rate);
    if (weapon.projectile == Projectile::cone) {
        fire_cone(shooter, shot, weapon, rewind);
        return;
    }
    if (weapon.projectile == Projectile::melee) {
        // (A lightsaber thrown, J5c: none in hand till it's caught.)
        if (!weapon.saber_color.empty() && shooter.spec.thrown_bolt != 0) return;
        const bool harmless = conquest_ && conquest_->state().phase == Phase::ended;
        const bool pvp_blocked = !conquest_ && !config_.pvp_enabled && shooter.team != hostile_npc_team;
        if (harmless || ghost) {
            return;  // (a spectator's swing: seen, striking nothing)
        }
        // A combo's hit deals its attack's share and reaches its blade's
        // length (Shot::melee_scale, melee_reach); a plain swing the weapon's.
        const double hit_damage = weapon.damage * (shot.melee_scale > 0 ? shot.melee_scale : 1.0);
        const double reach = shot.melee_reach > 0 ? weapon.melee_range * shot.melee_reach / 1.5 : weapon.melee_range;
        const Vec3 fwd{-std::sin(double(shooter.state.yaw)), 0, -std::cos(double(shooter.state.yaw))};
        const double cos_half = std::cos(weapon.melee_arc * std::numbers::pi / 180.0);
        const double now = perk_clock();
        // A riposte (a perk's: after a parry, the next hit crits), spent by the first hit.
        const auto take_riposte = [&] {
            const bool ready = shooter.perks.riposte_until >= now;
            if (ready) shooter.perks.riposte_until = -1e9;
            return ready;
        };
        // Hits in a row on one target: the third staggers `combo_stagger`
        // times as long (a perk's: Teras Kasi Master), and starts over.
        const auto combo = [&](uint32_t victim) {
            PerkState& p = shooter.perks;
            p.combo_count = p.combo_target == victim && now - p.combo_time <= 1.5 ? p.combo_count + 1 : 1;
            p.combo_target = victim;
            p.combo_time = now;
            if (p.combo_count < 3) return 1.0;
            p.combo_count = 0;
            return weapon.combo_stagger;
        };
        // (`chest`: where on it it's seen from the eyes, over its feet: a
        // player's by its body, BodySize::at.)
        const auto in_arc = [&](Vec3 target_pos, double radius, double& out_dist, double chest = 1.0) {
            const Vec3 delta = target_pos - shooter.state.position;
            if (delta.y < -1.2 || delta.y > 2.0) return false;
            const double horiz = std::hypot(delta.x, delta.z);
            if (horiz > reach + radius) return false;
            if (horiz > 1e-4) {
                const double dot = (delta.x * fwd.x + delta.z * fwd.z) / horiz;
                if (dot < cos_half) return false;
            }
            out_dist = horiz;
            return !shot_hit(shot.origin, target_pos + Vec3{0, chest, 0});
        };
        {
            for (Client& target : clients_) {
                const bool teammate = allied(shooter.team, target.team) && !config_.friendly_fire;
                if (target.entity == shooter.entity || target.life != Life::alive || teammate || target.spectating ||
                    (pvp_blocked && !pvp_allowed(shooter.entity, target.entity)) || shielded_by_vehicle(target)) {
                    continue;
                }
                const Vec3 target_pos = body_at(target, double(tick_) - rewind);
                double dist = 0;
                const BodySize body = target.body.posed(target.state);  // (a droideka's ball rolling)
                if (!in_arc(target_pos, body.radius, dist, body.at(1.0))) {
                    continue;
                }
                bool facing_block = false;
                if (target.state.blocking) {
                    const Vec3 to_shooter = shooter.state.position - target_pos;
                    const double len = std::hypot(to_shooter.x, to_shooter.z);
                    if (len > 1e-4) {
                        const Vec3 t_fwd{-std::sin(double(target.state.yaw)), 0, -std::cos(double(target.state.yaw))};
                        facing_block = (to_shooter.x * t_fwd.x + to_shooter.z * t_fwd.z) / len >= 0.0;
                    } else {
                        facing_block = true;
                    }
                }
                // The blocker's weapon: how much a block lets through and
                // costs (Iron Guard), whether a parry sets up a riposte.
                const WeaponDef* guard = weapon_in_slot(loadout_of(target), target.state.combat.weapon);
                const bool parried = facing_block && target.state.parry_window > 0;
                if (facing_block && !parried && weapon.unblockable) {
                    facing_block = false;  // Sweeping Blows: through a block (not a parry)
                }
                if (parried) {
                    damage(target, hit_damage * 0.15, DamageType::melee, shooter.entity, 0.0);
                    stagger(shooter, 0.6);
                    if (guard != nullptr && guard->riposte) target.perks.riposte_until = now + 1.5;
                } else if (facing_block) {
                    damage(target, hit_damage * (guard != nullptr ? guard->block_leak : 0.45), DamageType::melee,
                           shooter.entity, 0.0);
                    target.state.energy =
                        std::max(0.0, target.state.energy - 15.0 * (guard != nullptr ? guard->block_cost : 1.0));
                } else {
                    const double share = target.stats.max_health > 0 ? target.health / target.stats.max_health : 1;
                    const bool riposte = take_riposte();
                    damage(target,
                           perk_shot_damage(&shooter, shot.weapon, weapon, hit_damage, false, share,
                                            from_behind(target_pos - shooter.state.position, target.state.yaw), riposte),
                           DamageType::melee, shooter.entity, weapon.shield_disrupt, weapon.shield_factor,
                           weapon.armor_factor);
                    stagger(target, weapon.melee_stagger * combo(target.entity));
                    if (weapon.knockback > 0) {  // (killed by it too: bug report 80)
                        knock_back(target, shooter.state.position, weapon.knockback);  // Sweeping Blows
                    }
                    give_hit_effect(weapon, shooter.entity, target);
                    perk_hit(shooter, shot.weapon,
                             {target.entity, &target, nullptr, dist, false, target.life != Life::alive});
                }
                impacts_.push_back(
                    {shooter.entity, uint8_t(shot.weapon), target_pos + Vec3{0, target.body.at(1.1), 0}, {0, 1, 0}, true});
            }
        }
        if (shooter.team != hostile_npc_team) {
            for (Npc& npc : npcs_) {
                if (npc.hidden || npc.actor_kind < 2 || npc.life != Life::alive) continue;
                if (npc.gate && !gate_open(npc.gate.get(), shooter.entity)) continue;  // (not theirs: admin report 348)
                double dist = 0;
                if (in_arc(npc.state.position, npc.hit_radius, dist)) {
                    const double share = npc.max_health > 0 ? npc.health / npc.max_health : 1;
                    const bool riposte = take_riposte();
                    damage_npc(npc,
                               perk_shot_damage(&shooter, shot.weapon, weapon, hit_damage, false, share,
                                                from_behind(npc.state.position - shooter.state.position, npc.state.yaw),
                                                riposte),
                               DamageType::melee, shooter.entity);
                    // (NPCs aren't staggered by a blow, but by a combo's third, and thrown back.)
                    if (const double c = combo(npc.entity); c > 1 && npc.life == Life::alive) {
                        npc.state.stagger = std::max(npc.state.stagger, float(weapon.melee_stagger * c));
                    }
                    if (weapon.knockback > 0 && npc.pose != surrendered_pose) {  // (killed by it too: bug report 80)
                        Vec3 away{npc.state.position.x - shooter.state.position.x, 0,
                                  npc.state.position.z - shooter.state.position.z};
                        const double len = std::hypot(away.x, away.z);
                        away = len > 1e-4 ? away * (1 / len) : fwd;
                        npc.state.velocity += Vec3{away.x, 0.35, away.z} * weapon.knockback;
                        npc.state.grounded = false;
                    }
                    give_hit_effect(weapon, shooter.entity, npc);
                    perk_hit(shooter, shot.weapon, {npc.entity, nullptr, &npc, dist, false, npc.life != Life::alive});
                    impacts_.push_back(
                        {shooter.entity, uint8_t(shot.weapon), npc.state.position + Vec3{0, 1.0, 0}, {0, 1, 0}, true});
                }
            }
        }
        for (RangeTarget& target : targets_) {
            if (!target.alive) continue;
            double dist = 0;
            if (in_arc(target.position, hit_radius, dist)) {
                damage_target(target, hit_damage, DamageType::melee, shooter.entity);
                impacts_.push_back(
                    {shooter.entity, uint8_t(shot.weapon), target.position + Vec3{0, 1.0, 0}, {0, 1, 0}, true});
            }
        }
        if (const Battlefield* field = destructible_field()) {
            std::vector<Blast> blasts;
            if (conquest_) {
                const auto& stations = conquest_->battlefield().powerups;
                for (size_t i = 0; i < stations.size(); ++i) {
                    if (!conquest_->powerup_alive(i)) continue;
                    double dist = 0;
                    if (in_arc(stations[i].position, PowerupStation::hit_radius + 0.6, dist)) {
                        damage_powerup(i, hit_damage, shooter.entity, blasts);
                    }
                }
            }
            const auto& objects = field->destructibles;
            for (size_t i = 0; i < objects.size(); ++i) {
                if (!destructible_standing(i)) continue;
                double dist = 0;
                if (in_arc(objects[i].nearest(shooter.state.position), 1.0, dist)) {
                    damage_destructible(i, hit_damage, shooter.entity, blasts);
                }
            }
            for (size_t i = 0; i < blasts.size(); ++i) {
                explode(blasts[i], blasts);
            }
        }
        return;
    }
    // A charged throw (the mortar launchers') goes further the longer it charged.
    const double throw_factor =
        weapon.max_pressed_time > 0 && weapon.projectile == Projectile::grenade ? 0.4 + 0.6 * shot.charge : 1.0;
    // A starfighter's aim assist: bolts aimed near the craft the guns held
    // go where they'll meet it (server_targeting.cpp).
    std::vector<Vec3> directions = shot.directions;
    assist_shot(shooter, shot, weapon, view_tick, directions);
    uint8_t muzzle = shot.muzzle;  // (each pellet the next fire point: bug report 265)
    const bool drawn = !driving && !ghost && take_draw(shooter, shot.weapon);  // (Quick Draw)
    for (const Vec3& direction : directions) {
        Bolt bolt;
        bolt.id = next_bolt_++;
        bolt.owner = shooter.entity;
        bolt.team = shooter.team;
        bolt.weapon = uint8_t(shot.weapon);
        bolt.muzzle = muzzle;
        muzzle = uint8_t((muzzle + 1) % muzzle_cycle);
        bolt.position = shot.origin;
        bolt.def = weapon;
        bolt.from_vehicle = driving;
        bolt.velocity = direction * (weapon.bolt_speed * throw_factor);
        bolt.ghost = ghost;
        if (weapon.drone) {
            if (ghost) continue;  // (no recon droid flies for a spectator)
            // A recon droid: out at once, hovering a little ahead, a trap that flies.
            bolt.position = shot.origin + Vec3{direction.x, 0, direction.z} * 1.0;
            bolt.velocity = {};
            bolt.resting = true;
            bolt.life = weapon.fuse;
            bolt.wait = weapon.arm_time;
            bolt.shots_left = weapon.trap_shots;
            bolt.health = weapon.deploy_health > 0 ? weapon.deploy_health : mine_health;
            mines_.push_back(bolt);
            continue;
        }
        if (ghost) {
            // (Homing on nothing: no one's warned of a spectator's rocket.)
        } else if (driving && locks_over_time(weapon) &&
                   (in_flyer || (conquest_ && conquest_->battlefield().is_space()))) {
            // A starfighter's (anywhere) or a space battle's: it homes on
            // what it's locked (held LockTime: a craft in the air only).
            bolt.homing = shooter.missile_slot == shot.weapon && shooter.missile_lock >= 1 ? shooter.missile_target : 0;
        } else if (weapon.projectile == Projectile::missile && weapon.lock_on_range > 0 && !weapon.guided) {
            // (From a flyer, only at a craft in the air: never anything on
            // the ground, the owner, 2026-12-29.)
            bolt.homing = missile_lock(shooter, shot.origin, direction, weapon.lock_on_range, in_flyer);
        }
        // A grenade timed from where it lands flies at most this long first.
        constexpr double longest_flight = 10;
        const bool timed = weapon.projectile == Projectile::grenade && !weapon.explode_on_impact;
        bolt.life = !timed ? weapon.bolt_life : weapon.timer_on_contact ? longest_flight : weapon.fuse;
        bolt.gravity = weapon.bolt_gravity * shooter.stats.move.gravity;
        bolt.rewind = rewind;
        bolt.shots_left = weapon.trap_shots;
        bolt.ricochets = weapon.projectile == Projectile::bolt ? weapon.ricochets : 0;
        bolt.pierces = weapon.projectile == Projectile::bolt ? weapon.pierces : 0;
        bolt.aimed = shot.aimed;
        bolt.crit = drawn;
        bolt.fresh = weapon.beam_time > 0;
        bolts_.push_back(bolt);
    }
}

void GameServer::fire_npc(Npc& shooter, const Shot& shot) {
    const WeaponDef* def = weapon_in_slot(shooter.loadout, shot.weapon);
    if (def == nullptr) {
        return;
    }
    WeaponDef weapon = *def;
    // Open-world NPCs' guns hit lighter (open_world_npc_ranged_damage_scale,
    // bug report 206): the bolt, its fall-off and its blast, before an armed
    // special builds on it.
    if (const double scale = npc_ranged_scale() * npc_gun_growth(shooter); scale != 1.0) {
        weapon.damage *= scale;
        if (weapon.damage_final >= 0) weapon.damage_final *= scale;
        weapon.explosion_damage *= scale;
    }
    // An armed special (arm_npc_special) rides on this shot: harder, and
    // its states where it lands (each pellet).
    std::shared_ptr<const BoltSpecial> special;
    if (shooter.armed && perk_clock() <= shooter.armed_until) {
        BoltSpecial b = *shooter.armed;
        b.base = weapon.damage;
        if (b.special.damage_type) weapon.damage_type = *b.special.damage_type;
        weapon.damage *= special_damage(b.special, b.rank);
        special = std::make_shared<const BoltSpecial>(std::move(b));
    }
    shooter.armed.reset();
    for (const Vec3& direction : shot.directions) {
        Bolt bolt;
        bolt.id = next_bolt_++;
        bolt.owner = shooter.entity;
        bolt.team = hostile_npc_team;
        bolt.weapon = uint8_t(shot.weapon);
        bolt.position = shot.origin;
        bolt.def = weapon;
        bolt.velocity = direction * weapon.bolt_speed;
        constexpr double longest_flight = 10;
        const bool timed = weapon.projectile == Projectile::grenade && !weapon.explode_on_impact;
        bolt.life = !timed ? weapon.bolt_life : weapon.timer_on_contact ? longest_flight : weapon.fuse;
        bolt.gravity = weapon.bolt_gravity * config_.base_stats.move.gravity;
        bolt.rewind = 0;
        bolt.shots_left = weapon.trap_shots;
        bolt.special = special;
        bolts_.push_back(bolt);
    }
}

bool GameServer::allied(int a, int b) const {
    return conquest_ ? conquest_->battlefield().allied(a, b) : a >= 0 && a == b;
}

std::optional<World::RayHit> GameServer::shot_hit(Vec3 a, Vec3 b) const {
    auto hit = world_.raycast_hit(a, b);
    if (conquest_) {
        if (const auto t = conquest_->door_hit(a, b); t && (!hit || *t < hit->t)) {
            const Vec3 d = b - a;
            const double length = d.length();
            hit = World::RayHit{*t, length > 1e-9 ? d * (-1.0 / length) : Vec3{0, 1, 0}};
        }
    } else if (!city_ships_.empty()) {
        // A city battle's ships' doors shut (bug report 96), as a match's.
        if (const auto t = city_door_hit(city_ships_, city_doors_, a, b); t && (!hit || *t < hit->t)) {
            const Vec3 d = b - a;
            const double length = d.length();
            hit = World::RayHit{*t, length > 1e-9 ? d * (-1.0 / length) : Vec3{0, 1, 0}};
        }
    }
    return hit;
}

std::optional<Vec3> GameServer::exposed_rider_feet(const Client& client) const {
    if (client.state.vehicle < 0 || client.state.seat > 0 || size_t(client.state.vehicle) >= vehicles_.size()) {
        return std::nullopt;
    }
    const Vehicle& v = vehicles_[size_t(client.state.vehicle)];
    const auto classes = vehicle_classes();
    if (v.cls < 0 || size_t(v.cls) >= classes.size() || !classes[size_t(v.cls)].exposed_rider) {
        return std::nullopt;
    }
    Vec3 feet = vehicle_to_world(v.state.position, v.state.yaw, classes[size_t(v.cls)].rider_seat);
    feet.y = std::max(feet.y, v.state.position.y);  // (a seat below the origin: the pose lifts them to it)
    return feet;
}

Vec3 GameServer::position_at(const Client& client, double tick) const {
    const auto& h = client.history;
    if (h.empty() || tick >= h.back().first) {
        return client.state.position;
    }
    if (tick <= h.front().first) {
        return h.front().second;
    }
    for (size_t i = 1; i < h.size(); ++i) {
        if (tick <= h[i].first) {
            const auto& [t0, p0] = h[i - 1];
            const auto& [t1, p1] = h[i];
            const double f = (tick - t0) / double(t1 - t0);
            return p0 + (p1 - p0) * f;
        }
    }
    return client.state.position;
}

GameServer::PoseSample GameServer::pose_at(const std::deque<PoseSample>& history, const MoveState& now, double tick) {
    const PoseSample current{0, now.position, now.yaw, now.pitch, now.roll};
    if (history.empty() || tick >= history.back().tick) return current;
    if (tick <= history.front().tick) return history.front();
    for (size_t i = 1; i < history.size(); ++i) {
        if (tick > history[i].tick) continue;
        const PoseSample& a = history[i - 1];
        const PoseSample& b = history[i];
        const double f = (tick - a.tick) / double(std::max<uint32_t>(1, b.tick - a.tick));
        const auto turn = [f](float from, float to) {
            return float(double(from) + std::remainder(double(to) - double(from), 2 * std::numbers::pi) * f);
        };
        return {uint32_t(tick), a.position + (b.position - a.position) * f, turn(a.yaw, b.yaw), turn(a.pitch, b.pitch),
                turn(a.roll, b.roll)};
    }
    return current;
}

std::optional<double> GameServer::saber_deflects(const Client& client, const Bolt& bolt) const {
    if (bolt.def.projectile != Projectile::bolt || bolt.def.explosion_damage > 0 || bolt.visual) return std::nullopt;
    const WeaponDef* held = weapon_in_slot(loadout_of(client), client.state.combat.weapon);
    if (held == nullptr || held->saber_color.empty() || held->projectile != Projectile::melee) return std::nullopt;
    if (client.spec.thrown_bolt != 0) return std::nullopt;  // (thrown: J5c)
    const ComboDef* combo = find_melee_combo(held->combo);
    const int at = client.state.combat.combo;
    if (combo == nullptr || at < 0 || size_t(at) >= combo->states.size()) return std::nullopt;
    const ComboState& stance = combo->states[size_t(at)];
    if (!stance.deflect || client.state.energy <= 0 || client.state.energy < stance.deflect_cost) return std::nullopt;
    // Where the bolt comes from, against where the deflector faces: 0
    // ahead, positive to its right (degrees).
    const double yaw = client.state.yaw;
    const double cx = -bolt.velocity.x, cz = -bolt.velocity.z;
    if (std::hypot(cx, cz) < 1e-6) return std::nullopt;
    const double ahead = cx * -std::sin(yaw) + cz * -std::cos(yaw);
    const double right = cx * std::cos(yaw) - cz * std::sin(yaw);
    const double angle = std::atan2(right, ahead) * 180.0 / std::numbers::pi;
    if (angle < stance.deflect_min || angle > stance.deflect_max) return std::nullopt;
    return stance.deflect_cost;
}

void GameServer::advance_bolts() {
    const double dt = 1 / config_.tick_rate;
    // After a match ends, bolts fly on but harm nobody.
    const bool harmless = conquest_ && conquest_->state().phase == Phase::ended;
    // Explosions damage the bolt list's owners, so collect them first.
    std::vector<Blast> blasts;
    std::vector<Bolt> fired;  // a trap's shots, added after
    // Where an enemy of a placed mine's is, near enough to set it off: their
    // chest (a vehicle's middle).
    const auto mine_target = [&](const Bolt& bolt) -> std::optional<Vec3> {
        const double r = bolt.def.trigger_radius;
        // (A turret's or a droid's reach, wider, is as far up and down as half of it.)
        const auto near = [&](Vec3 at, double reach) {
            const Vec3 d = at - bolt.position;
            const bool level = r > 6 ? std::abs(d.y) < r * 0.5 : d.y > -1.0 && d.y < 2.5;
            return d.x * d.x + d.z * d.z <= reach * reach && level;
        };
        const bool pvp_blocked = !conquest_ && !config_.pvp_enabled && bolt.team != hostile_npc_team;
        for (const Client& target : clients_) {
            if (target.life != Life::alive || target.state.vehicle >= 0 || target.entity == bolt.owner ||
                (allied(bolt.team, target.team) && !config_.friendly_fire) || target.spectating ||
                (pvp_blocked && !pvp_allowed(bolt.owner, target.entity))) {
                continue;
            }
            if (near(target.state.position, r)) return target.state.position + Vec3{0, target.body.at(1.2), 0};
        }
        // Not a friend's (actor kind 4) but a companion its owner may hurt:
        // never a quest escort's person or an encounter's ward. Nor an empty
        // vehicle (nobody's to fight, as Battlefront's go neutral), nor one
        // whose rider its owner may not hurt (the player bug report of
        // 2026-12-28: a Separatist Auto-Turret shot at everyone's ships,
        // speeders and companions).
        if (bolt.team != hostile_npc_team) {
            for (const Npc& npc : npcs_) {
                if (npc.hidden || npc.actor_kind < 2 || npc.life != Life::alive) continue;
                if (npc.gate && !gate_open(npc.gate.get(), bolt.owner)) continue;  // (not theirs: admin report 348)
                if (const uint32_t keeper = npc.actor_kind == 4 ? companion_owner_of(npc.entity) : 0;
                    npc.actor_kind == 4 && (keeper == 0 || !gadget_may_harm(bolt, keeper))) {
                    continue;
                }
                if (near(npc.state.position, r + npc.hit_radius)) return npc.state.position + Vec3{0, 1.0, 0};
            }
        }
        for (const Vehicle& v : vehicles_) {
            if (v.dead_for >= 0 || v.driver == 0 || (allied(bolt.team, v.team) && !config_.friendly_fire) ||
                !gadget_may_harm(bolt, v.driver)) {
                continue;
            }
            if (near(v.state.position, r + 2.5)) return v.state.position + Vec3{0, 1.0, 0};
        }
        return std::nullopt;
    };
    std::vector<Bolt> settled;  // placed mines that came to rest this tick
    std::erase_if(mines_, [&](Bolt& bolt) {
        const WeaponDef& def = bolt.def;
        bolt.life -= dt;
        {
            // A placed mine or trap: armed after a moment, it waits for an
            // enemy, and is gone when it's lain its time (or destroyed).
            if (bolt.life <= 0 || bolt.health <= 0) {
                return true;
            }
            if (def.drone) {
                advance_drone(bolt, dt);
            }
            bolt.wait -= dt;
            if (harmless || bolt.wait > 0) {
                return false;
            }
            if (const Client* by = find(bolt.owner); by != nullptr && by->spectating) {
                return false;  // (its owner's side out, it waits for no one: bug report 56)
            }
            const std::optional<Vec3> target = mine_target(bolt);
            if (!target) {
                return false;
            }
            if (def.trap_shots <= 0) {
                blasts.push_back({bolt, bolt.position, {0, 1, 0}, false});
                return true;
            }
            // A trap's shot: a fast bolt from just above it, at them.
            Bolt shot = bolt;
            shot.id = next_bolt_++;
            shot.weapon = uint8_t(bolt.weapon | net::trap_shot_flag);
            // (A floating turret's from its hovering muzzle.)
            shot.position = bolt.position + Vec3{0, def.deploy_rise > 0 ? def.deploy_rise + 0.26 : 0.4, 0};
            Vec3 aim = *target - shot.position;
            aim = aim.length() > 1e-6 ? aim * (1 / aim.length()) : Vec3{0, 1, 0};
            shot.def.projectile = Projectile::bolt;
            shot.def.drone = false;
            shot.def.remote_detonate = false;
            shot.def.trigger_radius = 0;
            shot.def.explosion_damage = 0;
            shot.def.explosion_outer = 0;
            shot.def.bolt_life = 0.5;
            shot.velocity = aim * 200.0;
            shot.life = 0.5;
            shot.gravity = 0;
            shot.rewind = 0;
            shot.resting = false;
            shot.touched = false;
            fired.push_back(shot);
            bolt.wait = def.trap_interval;
            return --bolt.shots_left <= 0;
        }
    });
    std::erase_if(bolts_, [&](Bolt& bolt) {
        const WeaponDef& def = bolt.def;
        if (bolt.fresh) {
            bolt.fresh = false;  // (a beam: seen leaving its gun first)
            return false;
        }
        // A tactical's own hit (an auto-turret's or recon droid's shot, a
        // thrown grenade's, a utility shot's) is its profession's, whatever
        // its owner holds as it lands (the owner, 2026-12-28).
        const bool tactical = !bolt.from_vehicle && !bolt.deflected && tactical_archetype(def.archetype);
        const CreditScope credit(credit_, tactical ? KillCredit{bolt.owner, def.archetype, true} : KillCredit{});
        bolt.life -= dt;
        // A thrown lightsaber: flown by update_saber_throw (J5c).
        if (bolt.def.projectile == Projectile::saber) return bolt.life <= 0;
        if (bolt.visual) {
            // A cone's streak: drawn, it stops at walls and harms nothing.
            const Vec3 to = bolt.position + bolt.velocity * dt;
            if (shot_hit(bolt.position, to)) return true;
            bolt.position = to;
            return bolt.life <= 0;
        }
        // A spectator's (bug report 56): as harmless as a battle's that's over.
        const bool inert = harmless || bolt.ghost;
        if (bolt.resting) {
            if (bolt.life <= 0) {
                if (!def.remote_detonate) {  // (a detpack left too long fizzles: ExplosionExpire)
                    blasts.push_back({bolt, bolt.position, {0, 1, 0}, false});
                }
                return true;
            }
            return false;
        }
        const Vec3 from = bolt.position;
        bolt.velocity.y -= bolt.gravity * dt;
        if (def.projectile == Projectile::missile) {
            steer_missile(bolt, dt);
        }
        if (def.projectile == Projectile::missile && def.bolt_acceleration > 0) {
            const double speed = bolt.velocity.length();
            if (speed > 0) {
                bolt.velocity += bolt.velocity * (def.bolt_acceleration * dt / speed);
            }
        }
        // A beam reaches as far as its file says and no further: its last
        // step only what's left of its life (a bolt's may overshoot a step).
        const Vec3 to = from + bolt.velocity * (def.beam_time > 0 ? std::clamp(bolt.life + dt, 0.0, dt) : dt);
        // The first thing along the way: the world (shut doors too), someone
        // where the shooter saw them, or a living health/ammo droid.
        // Bouncing grenades pass people by.
        const auto world_hit = shot_hit(from, to);
        std::optional<double> nearest = world_hit ? std::optional(world_hit->t) : std::nullopt;
        Vec3 normal = world_hit ? world_hit->normal : Vec3{0, 1, 0};
        Client* victim = nullptr;
        Npc* hit_npc = nullptr;
        RangeTarget* hit_target = nullptr;
        double victim_top = 0;  // the top of the victim's body (its head's), when hit
        double victim_head = head_size;  // how much of its top is its head (a player's body's own)
        int hit_powerup = -1;
        const bool bounces = def.projectile == Projectile::grenade && !def.explode_on_impact;
        const bool pvp_blocked = !conquest_ && !config_.pvp_enabled && bolt.team != hostile_npc_team;
        // A placed trap's (an auto-turret's, a recon droid's): it passes what
        // its owner may not harm (gadget_may_harm), as it never aims at it.
        const bool gadget_shot = (bolt.weapon & net::trap_shot_flag) != 0 && bolt.team != hostile_npc_team;
        for (Client& target : clients_) {
            const bool teammate = allied(bolt.team, target.team) && !config_.friendly_fire;
            if (bounces || inert || (pvp_blocked && !pvp_allowed(bolt.owner, target.entity)) ||
                target.entity == bolt.owner || target.entity == bolt.passed || target.life != Life::alive ||
                teammate || shielded_by_vehicle(target) || target.spectating) {
                continue;  // (a driver inside: its vehicle takes the hit; a spectator blocks nothing)
            }
            // Its posture now (not rewound: ASSUMPTION, close enough). A
            // rider in the open: seated on a bike; standing at a turret's
            // gun (bug report 102: a minigun turret's gunner, cut off at a
            // seated rider's height, had head and shoulders over its walls
            // that no shot touched).
            const bool riding = target.state.vehicle >= 0;
            const Vec3 feet = body_at(target, double(tick_) - bolt.rewind);
            bool at_turret = false;
            if (riding && size_t(target.state.vehicle) < vehicles_.size()) {
                const int cls = vehicles_[size_t(target.state.vehicle)].cls;
                const auto kinds = vehicle_classes();
                at_turret = cls >= 0 && size_t(cls) < kinds.size() && kinds[size_t(cls)].kind == VehicleKind::turret;
            }
            // Its own body's (body.h: a Yoda's 0.77 m, a Wookiee's 2.14; a
            // droideka rolling, its ball's).
            const BodySize body = target.body.posed(target.state);
            const double height = at_turret ? body.height
                                  : riding  ? body.at(rider_hit_height)
                                  : body.top(target.state.crouched);
            const auto t = segment_hits_cylinder(from, to, feet, body.radius, height);
            if (t && (!nearest || *t < *nearest)) {
                nearest = t;
                victim = &target;
                victim_top = feet.y + height;
                victim_head = body.head;
                const double speed = bolt.velocity.length();
                normal = speed > 1e-6 ? bolt.velocity * (-1.0 / speed) : Vec3{0, 1, 0};
            }
        }
        if (!bounces && !inert) {
            // Players' shots hit creatures and outlaws (passing through a quest
            // escort's person); hostile ones hit only an escort's person.
            const bool hostile = bolt.team == hostile_npc_team;
            for (Npc& npc : npcs_) {
                if (npc.hidden || npc.actor_kind < 2 || npc.life != Life::alive || npc.entity == bolt.passed) continue;
                if (hostile != (npc.actor_kind == 4 && escortee(npc.entity))) continue;
                // A quest-only foe not its shooter's passes it by (admin report 348).
                if (npc.gate && !gate_open(npc.gate.get(), bolt.owner)) continue;
                // A placed gadget's shot passes a friend's (as it picks its
                // marks: mine_target) unless a companion its owner may hurt.
                if (const uint32_t keeper = gadget_shot && npc.actor_kind == 4 ? companion_owner_of(npc.entity) : 0;
                    gadget_shot && npc.actor_kind == 4 && (keeper == 0 || !gadget_may_harm(bolt, keeper))) {
                    continue;
                }
                const double h = npc.state.crouched ? std::min(npc.hit_height, crouched_hit_height) : npc.hit_height;
                // Where its shooter saw it (bug report 19).
                const PoseSample seen = pose_at(npc.history, npc.state, double(tick_) - bolt.rewind);
                // (A lair's den reaches under its middle, where a slope falls
                // away under its rocks: bug reports 163, 164. A flier's body
                // hovers over its feet: admin report 293.)
                const auto t = segment_hits_body(from, to, seen.position + Vec3{0, npc.hit_lift - npc.hit_below, 0},
                                                 seen.yaw, npc.hit_radius, h + npc.hit_below, npc.hit_length);
                if (t && (!nearest || *t < *nearest)) {
                    nearest = t;
                    victim = nullptr;
                    hit_npc = &npc;
                    victim_top = seen.position.y + npc.hit_lift + h;
                    victim_head = head_size;
                    const double speed = bolt.velocity.length();
                    normal = speed > 1e-6 ? bolt.velocity * (-1.0 / speed) : Vec3{0, 1, 0};
                }
            }
        }
        if (!bounces && !inert) {
            for (RangeTarget& target : targets_) {
                if (!target.alive) continue;
                const auto t = segment_hits_cylinder(from, to, target.position, hit_radius, hit_height);
                if (t && (!nearest || *t < *nearest)) {
                    nearest = t;
                    victim = nullptr;
                    hit_npc = nullptr;
                    hit_target = &target;
                    victim_top = target.position.y + hit_height;
                    victim_head = head_size;
                    const double speed = bolt.velocity.length();
                    normal = speed > 1e-6 ? bolt.velocity * (-1.0 / speed) : Vec3{0, 1, 0};
                }
            }
        }
        if (conquest_ && !inert && !bounces) {
            const auto& stations = conquest_->battlefield().powerups;
            for (size_t i = 0; i < stations.size(); ++i) {
                if (!conquest_->powerup_alive(i)) {
                    continue;
                }
                const auto t = segment_hits_cylinder(from, to, stations[i].position, PowerupStation::hit_radius,
                                                     PowerupStation::hit_height);
                if (t && (!nearest || *t < *nearest)) {
                    nearest = t;
                    victim = nullptr;
                    hit_powerup = int(i);
                    const double speed = bolt.velocity.length();
                    normal = speed > 1e-6 ? bolt.velocity * (-1.0 / speed) : Vec3{0, 1, 0};
                }
            }
            // A droid's own exported collision mesh may catch the ray slightly
            // ahead of its cylinder hitbox; attribute world hits inside its padded volume.
            if (victim == nullptr && hit_powerup < 0 && nearest) {
                const Vec3 at = from + (to - from) * *nearest;
                constexpr double pad_r = PowerupStation::hit_radius + 0.25;
                for (size_t i = 0; i < stations.size(); ++i) {
                    if (!conquest_->powerup_alive(i)) {
                        continue;
                    }
                    const Vec3 d = at - stations[i].position;
                    if (d.x * d.x + d.z * d.z <= pad_r * pad_r && d.y >= -0.25 &&
                        d.y <= PowerupStation::hit_height + 0.25) {
                        hit_powerup = int(i);
                        break;
                    }
                }
            }
        }
        Bolt* hit_mine = nullptr;
        if (!bounces && !inert) {
            for (Bolt& mine : mines_) {
                if (mine.owner == bolt.owner || (allied(bolt.team, mine.team) && !config_.friendly_fire)) continue;
                // Where it's drawn: lying there, or hovering over it (the
                // auto-turret: bug report 339).
                const double rise = mine.def.deploy_rise;
                const auto t = segment_hits_cylinder(from, to, mine.position + Vec3{0, rise > 0 ? rise - 0.02 : -0.05, 0},
                                                     0.3, rise > 0 ? 0.56 : 0.35);
                if (t && (!nearest || *t < *nearest)) {
                    nearest = t;
                    victim = nullptr;
                    hit_npc = nullptr;
                    hit_target = nullptr;
                    hit_powerup = -1;
                    hit_mine = &mine;
                    const double speed = bolt.velocity.length();
                    normal = speed > 1e-6 ? bolt.velocity * (-1.0 / speed) : Vec3{0, 1, 0};
                }
            }
        }
        Vehicle* hit_vehicle = nullptr;
        Vec3 hit_vehicle_at;  // its origin where it was judged hit (Impact::offset's)
        if (!bounces && !inert) {
            const auto classes = vehicle_classes();
            // A turret set into a hull (a capital ship's, guarding its bay)
            // sits just behind the hull's own surface: it's hit by what
            // strikes the hull this near it, else hardly ever at all.
            const double length = std::max(1e-6, (to - from).length());
            const double sunk = 2.5 / length;  // (a share of this step)
            // The shooter's group here, found at need: the vehicles they
            // drive or called let the shooter's bolts by.
            std::vector<uint32_t> group;
            bool group_found = false;
            const auto shooter_group = [&]() -> std::span<const uint32_t> {
                if (group_found) return group;
                group_found = true;
                const Client* shooter = find(bolt.owner);
                if (shooter == nullptr || !shooter->group_present) return group;
                if (const std::optional<GroupView> g = groups_->group_of(shooter->name)) {
                    for (const Client& c : clients_) {
                        if (c.group_present && std::find(g->members.begin(), g->members.end(), c.name) != g->members.end()) {
                            group.push_back(c.entity);
                        }
                    }
                }
                return group;
            };
            for (Vehicle& v : vehicles_) {
                if (v.dead_for >= 0 || (allied(bolt.team, v.team) && !config_.friendly_fire)) {
                    continue;
                }
                // Never stopped by the shooter's own (in the open world
                // their team is -1: allied() never spared their own ship),
                // nor by their group's (follow-up to admin report 388).
                if (vehicle_lets_bolt_by(bolt.owner, v.driver, v.owner, v.gunners) ||
                    ((v.driver != 0 || v.owner != 0) &&
                     vehicle_lets_bolt_by(bolt.owner, v.driver, v.owner, {}, shooter_group()))) {
                    continue;
                }
                // Its rider in the open, hit on the way: the rider takes it,
                // shot off it (bug report 38). The vehicle's box closes round
                // them (a bike's, a turret's), and its face came first, so a
                // rider could be hit only above it.
                if (victim != nullptr && victim->state.vehicle == int(&v - vehicles_.data())) {
                    continue;
                }
                if (gadget_shot && !gadget_may_harm(bolt, v.driver != 0 ? v.driver : v.owner)) {
                    continue;
                }
                const VehicleClass& cls = classes[size_t(v.cls)];
                const bool behind_hull = cls.kind == VehicleKind::turret && world_hit && nearest && world_hit->t == *nearest;
                // Where its shooter saw it (bug report 19): a driven one as
                // its driver is drawn, a while back; an empty one, as it is;
                // a flyer's box tilted as it was.
                const Client* driver = v.driver != 0 ? find(v.driver) : nullptr;
                const PoseSample seen = driver != nullptr
                                            ? pose_at(v.history, driver->state, double(tick_) - bolt.rewind)
                                            : pose_at({}, v.state, 0);
                const bool tilts = cls.kind == VehicleKind::flyer;
                // (A landed flyer's box as it stands: admin report 375.)
                const bool landed = landed_box(cls, driver != nullptr ? driver->state : v.state);
                // Fired from inside a parked one's box (standing under a
                // landed ship, between its legs): out of it, not stopped at
                // the muzzle.
                if (v.driver == 0 && inside_vehicle(from, seen.position, seen.yaw, cls, tilts ? seen.pitch : 0.0,
                                                    tilts ? seen.roll : 0.0, landed)) {
                    continue;
                }
                const auto hits = [&](Vec3 end) {
                    return segment_hits_vehicle(from, end, seen.position, seen.yaw, cls, tilts ? seen.pitch : 0.0,
                                                tilts ? seen.roll : 0.0, landed);
                };
                std::optional<double> t;
                if (behind_hull) {
                    // Looked for a little past the step's end, too.
                    if (const auto beyond = hits(to + (to - from) * sunk)) {
                        t = *beyond * (1 + sunk);
                    }
                } else {
                    t = hits(to);
                }
                if (t && (!nearest || *t < *nearest + (behind_hull ? sunk : 0.0))) {
                    nearest = t;
                    victim = nullptr;
                    hit_npc = nullptr;
                    hit_target = nullptr;
                    hit_powerup = -1;
                    hit_mine = nullptr;
                    hit_vehicle = &v;
                    hit_vehicle_at = seen.position;
                    const double speed = bolt.velocity.length();
                    normal = speed > 1e-6 ? bolt.velocity * (-1.0 / speed) : Vec3{0, 1, 0};
                }
            }
        }
        // A proximity fuse (a perk's: rockets burst passing near an enemy),
        // before whatever it would hit further on.
        if (def.proximity_fuse > 0 && def.projectile == Projectile::missile && !inert) {
            const Vec3 step = to - from;
            const double step2 = std::max(1e-9, step.dot(step));
            std::optional<double> burst;
            const auto check = [&](Vec3 chest) {
                const double t = std::clamp((chest - from).dot(step) / step2, 0.0, 1.0);
                const Vec3 closest = from + step * t;
                if ((chest - closest).length() <= def.proximity_fuse && (!nearest || t < *nearest) && (!burst || t < *burst)) {
                    burst = t;
                }
            };
            for (const Client& target : clients_) {
                if (target.entity == bolt.owner || target.life != Life::alive || shielded_by_vehicle(target) ||
                    (allied(bolt.team, target.team) && !config_.friendly_fire) || target.spectating ||
                    (pvp_blocked && !pvp_allowed(bolt.owner, target.entity))) {
                    continue;
                }
                check(body_at(target, double(tick_) - bolt.rewind) + Vec3{0, target.body.at(1.0), 0});
            }
            if (bolt.team != hostile_npc_team) {
                for (const Npc& npc : npcs_) {
                    if (!npc.hidden && npc.actor_kind >= 2 && npc.life == Life::alive &&
                        (!npc.gate || gate_open(npc.gate.get(), bolt.owner))) {
                        check(npc.state.position + Vec3{0, npc.hit_lift + npc.hit_height * 0.5, 0});
                    }
                }
            }
            if (burst) {
                blasts.push_back({bolt, from + step * *burst, {0, 1, 0}, false});
                return true;
            }
        }
        if (hit_mine != nullptr) {
            const Vec3 at = from + (to - from) * *nearest;
            hit_mine->health -= bolt_damage(def, def.bolt_life - bolt.life);
            if (def.explosion_damage > 0 && def.explosion_outer > 0) {
                blasts.push_back({bolt, at, normal, false});
            } else {
                impacts_.push_back({bolt.drawn_owner(), bolt.drawn_weapon(), at, normal, false});
            }
            return true;
        }
        if (hit_vehicle != nullptr) {
            const Vec3 at = from + (to - from) * *nearest;
            // Drawn on the vehicle as each sees it (admin report 357: a
            // starfighter's hits went off where it had been, 20 m or more
            // behind it as its pilot saw it): its id and where on it; on its
            // shield while it held (shield_vehicle takes the hit first).
            const uint32_t struck = hit_vehicle->id;
            const Vec3 offset = at - hit_vehicle_at;
            const bool shielded = hit_vehicle->shield > 0;
            award_vehicle_hit(bolt.owner, *hit_vehicle, def);
            if (!bolt.from_vehicle) perk_vehicle_hit(bolt.owner, bolt.weapon, *hit_vehicle);
            damage_vehicle(*hit_vehicle, bolt_damage(def, def.bolt_life - bolt.life) * def.vehicle_factor, bolt.owner,
                           blasts, def.explosion_damage > 0);
            if (def.explosion_damage > 0 && def.explosion_outer > 0) {
                Blast blast{bolt, at, normal, false};
                blast.on_vehicle = struck;
                blast.offset = offset;
                blasts.push_back(blast);
            } else {
                net::Impact impact{bolt.drawn_owner(), bolt.drawn_weapon(), at, normal, true};
                impact.vehicle = struck;
                impact.offset = offset;
                impact.shield = shielded;
                impacts_.push_back(impact);
            }
            return true;
        }
        if (victim != nullptr) {
            const Vec3 at = from + (to - from) * *nearest;
            if (const auto cost = saber_deflects(*victim, bolt)) {
                // Back at its shooter (docs/JEDI.md J3c): theirs no more but
                // the deflector's, at full strength again, a new bolt to draw.
                const uint32_t shooter = bolt.owner;
                victim->state.energy = std::max(0.0, victim->state.energy - *cost);
                Vec3 aim = at - bolt.velocity;  // (its shooter gone: straight back)
                if (const Client* back = find(shooter); back != nullptr && back->life == Life::alive) {
                    aim = back->state.position + Vec3{0, back->body.at(1.0), 0};  // (its own body's middle)
                } else if (const Npc* npc = find_npc(shooter); npc != nullptr && npc->life == Life::alive) {
                    aim = npc->state.position + Vec3{0, npc->hit_lift + npc->hit_height * 0.5, 0};
                }
                // Not dead on: anywhere within 4 degrees of its shooter
                // (ASSUMPTION, J7 tunes it), by the bolt's new id; dead on
                // with the Force's Deflection Mastery.
                bolt.id = next_bolt_++;
                Vec3 way = aim - at;
                const double length = way.length();
                const std::vector<std::string>& grants = loadout_of(*victim).grants;
                const bool true_aim =
                    std::find(grants.begin(), grants.end(), "force:true_deflection") != grants.end();
                if (length > 1e-6 && !true_aim) {
                    const Vec3 along = way * (1.0 / length);
                    const double flat = std::hypot(along.x, along.z);
                    const Vec3 side = flat > 1e-6 ? Vec3{-along.z / flat, 0, along.x / flat} : Vec3{1, 0, 0};
                    const Vec3 up{along.y * side.z - along.z * side.y, along.z * side.x - along.x * side.z,
                                  along.x * side.y - along.y * side.x};
                    const uint32_t h = bolt.id * 2654435761u;
                    const double turn = double(h & 0xffff) / 65535.0 * 2 * std::numbers::pi;
                    const double off = std::sqrt(double(h >> 16) / 65535.0) * std::tan(4.0 * std::numbers::pi / 180);
                    way += (side * std::cos(turn) + up * std::sin(turn)) * (off * length);
                }
                if (!bolt.deflected) {
                    bolt.look_owner = bolt.owner;
                    bolt.look_weapon = bolt.weapon;
                }
                bolt.deflected = true;
                bolt.owner = victim->entity;
                bolt.team = victim->team;
                bolt.weapon = victim->state.combat.weapon;
                bolt.passed = victim->entity;
                bolt.rewind = 0;
                bolt.homing = 0;
                bolt.life = def.bolt_life;
                bolt.velocity = length > 1e-6 ? way * (bolt.velocity.length() / way.length()) : bolt.velocity * -1.0;
                bolt.position = at;
                events_.push_back({net::CombatEvent::deflected, victim->entity, shooter, 0});
                return false;
            }
            // A block turns a bolt aside from the front, for stamina (a perk's: Deflect).
            if (victim->state.blocking && def.projectile == Projectile::bolt) {
                const WeaponDef* guard = weapon_in_slot(loadout_of(*victim), victim->state.combat.weapon);
                // (Coming at it within 60 degrees of where it faces: its front, as
                // from_behind sees the bolt's way turned around.)
                if (guard != nullptr && guard->deflect > 0 && victim->state.energy >= guard->deflect &&
                    from_behind(bolt.velocity * -1.0, victim->state.yaw)) {
                    victim->state.energy -= guard->deflect;
                    impacts_.push_back({bolt.drawn_owner(), bolt.drawn_weapon(), at, normal, false});
                    return true;
                }
            }
            // Less after a long flight; double in the head.
            const bool headshot = at.y >= victim_top - victim_head;
            const double flown = def.bolt_life - bolt.life;
            Client* shooter = find(bolt.owner);
            const double share = victim->stats.max_health > 0 ? victim->health / victim->stats.max_health : 1;
            damage(*victim,
                   perk_shot_damage(shooter, bolt.weapon, def, bolt_damage(def, flown), headshot, share,
                                    from_behind(bolt.velocity, victim->state.yaw), bolt.crit) *
                       (bolt.from_vehicle ? 1.0 : opening_factor(shooter, bolt.weapon, victim->entity)),
                   def.damage_type, bolt.owner, 0.0, def.shield_factor, def.armor_factor);
            give_hit_effect(def, bolt.owner, *victim);
            bolt_special_hit(bolt, victim->entity, at);  // (an NPC special it carries)
            if (shooter != nullptr) {
                award_hit(*shooter, *victim, def, headshot);
                perk_hit(*shooter, bolt.weapon,
                         {victim->entity, victim, nullptr, (victim->state.position - shooter->state.position).length(),
                          headshot, victim->life != Life::alive, bolt.aimed});
            }
            if (def.explosion_damage > 0 && def.explosion_outer > 0) {
                blasts.push_back({bolt, at, normal, false});
            } else {
                impacts_.push_back({bolt.drawn_owner(), bolt.drawn_weapon(), at, normal, true});
                if (bolt.pierces > 0) {  // on through the body (a perk's: Piercing Round)
                    --bolt.pierces;
                    spend_pierce(bolt.def);
                    bolt.passed = victim->entity;
                    bolt.position = at;
                    return bolt.life <= 0;
                }
            }
            return true;
        }
        if (hit_npc != nullptr) {
            const Vec3 at = from + (to - from) * *nearest;
            const bool headshot = hit_npc->actor_kind == 3 && at.y >= victim_top - head_size;
            const double flown = def.bolt_life - bolt.life;
            Client* shooter = find(bolt.owner);
            const double share = hit_npc->max_health > 0 ? hit_npc->health / hit_npc->max_health : 1;
            const bool was_alive = hit_npc->life == Life::alive;
            damage_npc(*hit_npc,
                       perk_shot_damage(shooter, bolt.weapon, def, bolt_damage(def, flown), headshot, share,
                                        from_behind(bolt.velocity, hit_npc->state.yaw), bolt.crit) *
                           (bolt.from_vehicle ? 1.0 : opening_factor(shooter, bolt.weapon, hit_npc->entity)),
                       def.damage_type, bolt.owner);
            give_hit_effect(def, bolt.owner, *hit_npc);
            bolt_special_hit(bolt, hit_npc->entity, at);
            if (shooter != nullptr) {
                perk_hit(*shooter, bolt.weapon,
                         {hit_npc->entity, nullptr, hit_npc,
                          (hit_npc->state.position - shooter->state.position).length(), headshot,
                          was_alive && hit_npc->life != Life::alive, bolt.aimed});
            }
            if (def.explosion_damage > 0 && def.explosion_outer > 0) {
                blasts.push_back({bolt, at, normal, false});
            } else {
                impacts_.push_back({bolt.drawn_owner(), bolt.drawn_weapon(), at, normal, true});
                if (bolt.pierces > 0) {  // on through the body (Piercing Round)
                    --bolt.pierces;
                    spend_pierce(bolt.def);
                    bolt.passed = hit_npc->entity;
                    bolt.position = at;
                    return bolt.life <= 0;
                }
            }
            return true;
        }
        if (hit_target != nullptr) {
            const Vec3 at = from + (to - from) * *nearest;
            const bool headshot = at.y >= victim_top - head_size;
            const double flown = def.bolt_life - bolt.life;
            damage_target(*hit_target, hit_damage(def, bolt_damage(def, flown), headshot, random_unit()),
                          def.damage_type, bolt.owner);
            if (def.explosion_damage > 0 && def.explosion_outer > 0) {
                blasts.push_back({bolt, at, normal, false});
            } else {
                impacts_.push_back({bolt.drawn_owner(), bolt.drawn_weapon(), at, normal, true});
            }
            return true;
        }
        if (hit_powerup >= 0) {
            const Vec3 at = from + (to - from) * *nearest;
            damage_powerup(size_t(hit_powerup), def.damage, bolt.owner, blasts);
            if (def.explosion_damage > 0 && def.explosion_outer > 0) {
                blasts.push_back({bolt, at, normal, false});
            } else {
                impacts_.push_back({bolt.drawn_owner(), bolt.drawn_weapon(), at, normal, false});
            }
            return true;
        }
        if (nearest) {
            const Vec3 at = from + (to - from) * *nearest;
            if (!bounces && !inert && world_hit && world_hit->t == *nearest && world_hit->destructible >= 0) {
                damage_destructible(size_t(world_hit->destructible),
                                    bolt_damage(def, def.bolt_life - bolt.life) * def.building_factor, bolt.owner,
                                    blasts, def.shield_factor);
            }
            if (!bounces) {
                if (def.explosion_damage > 0 && def.explosion_outer > 0) {
                    blasts.push_back({bolt, at, normal, false});
                } else {
                    impacts_.push_back({bolt.drawn_owner(), bolt.drawn_weapon(), at, normal, false});
                    if (bolt.ricochets > 0 && world_hit && world_hit->t == *nearest) {
                        // Off the wall (a perk's: Ricochet), mirrored about it.
                        --bolt.ricochets;
                        bolt.passed = 0;
                        bolt.velocity = bolt.velocity - normal * (2 * bolt.velocity.dot(normal));
                        bolt.position = at + normal * 0.02;
                        return bolt.life <= 0;
                    }
                }
                return true;
            }
            // A bounce off the surface it hit: back out of it with Rebound
            // of the speed it came in with, along it losing some to Friction
            // (ASSUMPTION: kept 1 / (1 + Friction / 4) of it). It comes to
            // rest on ground once slow. Its timer may start now.
            bolt.position = from + (to - from) * std::max(0.0, *nearest - 0.05);
            const double into = bolt.velocity.dot(normal);
            const Vec3 across = bolt.velocity - normal * into;
            bolt.velocity = across * (1 / (1 + def.friction / 4)) - normal * (into * def.rebound);
            if (!bolt.touched && def.timer_on_contact) {
                bolt.life = def.fuse;
            }
            bolt.touched = true;
            if (normal.y > 0.7 && bolt.velocity.length() < 1.5) {
                bolt.resting = true;
                bolt.velocity = {};
                bolt.wait = def.arm_time;  // a mine arms a moment after it settles
                if (def.trigger_radius > 0) {
                    if (bolt.ghost) return true;  // (a spectator's lies down as nothing)
                    bolt.health = def.deploy_health > 0 ? def.deploy_health : mine_health;
                    settled.push_back(bolt);
                    return true;
                }
            }
        } else {
            bolt.position = to;
        }
        if (bolt.life <= 0) {
            if (bounces && def.trigger_radius <= 0) {
                blasts.push_back({bolt, bolt.position, {0, 1, 0}, false});  // the fuse ran out
            }
            return true;
        }
        return false;
    });
    bolts_.insert(bolts_.end(), fired.begin(), fired.end());
    mines_.insert(mines_.end(), settled.begin(), settled.end());
    if (!harmless) {
        for (size_t i = 0; i < blasts.size(); ++i) {
            const Blast blast = blasts[i];
            explode(blast, blasts);
        }
    }
    std::erase_if(mines_, [&](const Bolt& mine) {
        if (mine.health > 0) return false;
        explosions_.push_back({mine.owner, mine.weapon, mine.position, {0, 1, 0}, 1.0f});
        return true;
    });
}

bool GameServer::disarm_mine(const Client& client) {
    if (client.state.vehicle >= 0 || client.spectating) {
        return false;  // (a city battle's spectator touches no one's: bug report 56)
    }
    const auto it = std::find_if(mines_.begin(), mines_.end(), [&](const Bolt& mine) {
        const Vec3 d = mine.position - client.state.position;
        return mine.owner != client.entity && !(allied(mine.team, client.team) && !config_.friendly_fire) &&
               d.x * d.x + d.z * d.z <= disarm_reach * disarm_reach && std::abs(d.y) < 1.5;
    });
    if (it == mines_.end()) {
        return false;
    }
    impacts_.push_back({client.entity, 0, it->position, {0, 1, 0}, false});
    mines_.erase(it);
    return true;
}

void GameServer::damage_powerup(size_t index, double amount, uint32_t attacker, std::vector<Blast>& blasts) {
    if (!conquest_ || !conquest_->powerup_alive(index) || amount <= 0) {
        return;
    }
    events_.push_back({net::CombatEvent::hit, attacker, 0, float(amount)});
    if (conquest_->damage_powerup(index, amount)) {
        Blast blast;
        blast.bolt.owner = attacker;
        blast.bolt.team = -1;
        blast.bolt.weapon = net::droid_explosion_weapon;
        blast.at = conquest_->battlefield().powerups[index].position + Vec3{0, 0.7, 0};
        blast.normal = {0, 1, 0};
        blast.droid = true;
        blast.credit = credit_;
        blasts.push_back(blast);
    }
}

void GameServer::damage_destructible(size_t index, double amount, uint32_t attacker, std::vector<Blast>& blasts,
                                     double shield_factor) {
    if (!conquest_ && city_fleet_) {
        damage_city_part(index, amount, attacker, blasts, shield_factor);
        return;
    }
    if (!conquest_ || !conquest_->destructible_alive(index) || amount <= 0) {
        return;
    }
    const Battlefield& field = conquest_->battlefield();
    if (amount < 1e11 && attacker != 0 && !config_.friendly_fire) {
        if (const Client* src = find(attacker)) {
            for (const SpaceSystem& sys : field.space_systems) {
                if (sys.destructible == int(index) && sys.owner_team >= 0 && field.allied(src->team, sys.owner_team)) {
                    return;
                }
            }
        }
    }
    if (conquest_->destructible_shielded(index)) {
        // Its shield takes it, the pool its ship's systems share (a linked
        // destruction, 1e12, it stops); what an emptied one doesn't takes
        // the system, and the shield generator goes with it.
        // The shield takes the shot times the weapon's ShieldScale (what an
        // emptied one doesn't take reaches the system at full strength).
        if (amount >= 1e11 || shield_factor <= 0) {
            return;
        }
        const double into_shield = amount * shield_factor;
        Conquest::ShieldHit hit = conquest_->hit_shield(index, into_shield);
        if (attacker != 0 && hit.through < into_shield) {
            // The shooter's told (else nothing showed it).
            events_.push_back({net::CombatEvent::shielded, attacker, uint32_t(index), float(into_shield - hit.through)});
        }
        hit.through /= shield_factor;
        if (hit.broken >= 0) {
            say(std::format("{}'s shield is down", field.destructibles[size_t(hit.broken)].name));
            damage_destructible(size_t(hit.broken), 1e12, attacker, blasts);
        }
        if (hit.through <= 0) {
            return;
        }
        amount = hit.through;
    }
    if (field.destructibles[index].invulnerable()) {
        return;  // a capital ship's hull: only its shield takes hits
    }
    if (attacker != 0 && amount < 1e11) {
        events_.push_back({net::CombatEvent::hit, attacker, 0, float(amount)});
    }
    if (conquest_->damage_destructible(index, amount)) {
        const Destructible& d = field.destructibles[index];
        world_.set_destroyed(index, true);
        say(std::format("{} destroyed", d.name));
        Blast blast;
        blast.bolt.owner = attacker;
        blast.bolt.team = -1;
        blast.bolt.weapon = net::object_explosion_weapon;
        blast.at = d.center;
        blast.normal = {0, 1, 0};
        blast.destructible = int(index);
        blast.credit = credit_;
        blasts.push_back(blast);

        for (const SpaceSystem& sys : field.space_systems) {
            if (sys.destructible == int(index) && sys.owner_team >= 0 && sys.points > 0) {
                conquest_->add_score(1 - sys.owner_team, sys.points);
                count_space_system(1 - sys.owner_team, attacker);
            }
        }
        // Orbital Assault: a capital ship's systems cost its side
        // reinforcements, and losing the last of them loses the ship.
        if (const int lost = conquest_->system_destroyed(index); lost >= 0) {
            const std::string text = std::format("The {} capital ship is lost", field.teams[size_t(lost)].name);
            say(text);
            for (const Client& other : clients_) {
                notify(other.entity, text);
            }
        }
        for (const DestroyLink& link : field.destroy_links) {
            if (link.source == int(index)) {
                for (const int target : link.targets) {
                    if (target >= 0 && size_t(target) != index) {
                        damage_destructible(size_t(target), 1e12, attacker, blasts);
                    }
                }
            }
        }
        // The turrets that go with it: a DestroyTurrets link's, and a
        // frigate's own, named after it (cis_frig1_tur2: Battlefront's
        // SetupFrigateDeaths kills them with it; they were left hanging in
        // space where it had been).
        const auto lower = [](std::string s) {
            for (char& ch : s) ch = char(std::tolower(uint8_t(ch)));
            return s;
        };
        std::vector<std::string> names, prefixes;
        for (const TurretMainframe& link : field.destroy_turrets) {
            if (link.destructible == int(index)) {
                for (const std::string& n : link.turrets) names.push_back(lower(n));
            }
        }
        for (const SpaceSystem& sys : field.space_systems) {
            if (sys.destructible == int(index) && sys.kind == "frigates") prefixes.push_back(lower(d.name) + "_");
        }
        if (!names.empty() || !prefixes.empty()) {
            for (Vehicle& v : vehicles_) {
                if (v.dead_for >= 0 || v.spawn < 0 || size_t(v.spawn) >= field.vehicle_spawns.size()) {
                    continue;
                }
                const std::string tname = lower(field.vehicle_spawns[size_t(v.spawn)].name);
                const bool linked = std::find(names.begin(), names.end(), tname) != names.end() ||
                                    std::any_of(prefixes.begin(), prefixes.end(),
                                                [&](const std::string& p) { return tname.starts_with(p); });
                if (linked) {
                    if (v.driver != 0) {
                        if (Client* driver = find(v.driver)) {
                            leave_vehicle(*driver);
                            kill(*driver, attacker);
                        }
                    }
                    v.dead_for = 1e9;
                }
            }
        }
    }
}

// Damage to everyone near: teammates are spared (unless friendly fire is
// on), the thrower isn't (ASSUMPTION: Battlefront hurts the thrower too).
void GameServer::explode(const Blast& blast, std::vector<Blast>& blasts) {
    const Bolt& bolt = blast.bolt;
    WeaponDef droid_def;
    if (blast.droid) {
        // Battlefront's com_inf_rechargedroid_exp: small burst when a droid blows up.
        droid_def.explosion_damage = 20.0;
        droid_def.explosion_inner = 1.25;
        droid_def.explosion_outer = 2.5;
    } else if (blast.vehicle >= 0 && size_t(blast.vehicle) < vehicle_classes().size()) {
        // A destroyed vehicle's own explosion (its class's).
        const VehicleClass& cls = vehicle_classes()[size_t(blast.vehicle)];
        droid_def.explosion_damage = cls.explosion_damage;
        droid_def.explosion_inner = cls.explosion_inner;
        droid_def.explosion_outer = std::max(cls.explosion_outer, 0.1);
    } else if (const Battlefield* field = destructible_field();
               blast.destructible >= 0 && field != nullptr && size_t(blast.destructible) < field->destructibles.size()) {
        // A destroyed object's own explosion, out from its middle.
        const Destructible& d = field->destructibles[size_t(blast.destructible)];
        droid_def.explosion_damage = d.explosion_damage;
        droid_def.explosion_inner = d.explosion_inner;
        droid_def.explosion_outer = d.explosion_outer;
    }
    const WeaponDef& def = blast.droid || blast.destructible >= 0 || blast.vehicle >= 0 ? droid_def : bolt.def;
    // Its kills are its weapon's: a Tactician's grenade or mine, though a
    // rifle's in hand by the time it goes off. A wreck's, a destroyed
    // object's or a droid's are whatever destroyed it (a turret's, an
    // ability's, the weapon in hand).
    const std::string archetype = &def == &bolt.def ? bolt.def.archetype : std::string();
    const bool own_blast = blast.droid || blast.destructible >= 0 || blast.vehicle >= 0;
    const CreditScope credit(
        credit_, own_blast ? blast.credit
                           : KillCredit{bolt.owner, archetype,
                                        !bolt.from_vehicle && !bolt.deflected && tactical_archetype(archetype)});
    if (blast.vehicle >= 0 && def.explosion_damage <= 0) {
        // No harm, but drawn.
        explosions_.push_back({bolt.owner, bolt.weapon, blast.at, blast.normal, float(def.explosion_outer)});
        return;
    }
    if (def.explosion_damage <= 0 || def.explosion_outer <= 0) {
        return;
    }
    explosions_.push_back({bolt.owner, bolt.weapon, blast.at, blast.normal, float(def.explosion_outer),
                           blast.on_vehicle, blast.offset});
    if (bolt.ghost || (bolt.owner != 0 && spectating(bolt.owner))) {
        return;  // a city battle's spectator's: drawn, touching nothing (bug report 56)
    }
    for (Bolt& mine : mines_) {
        if (mine.id != bolt.id) {
            // (explosion_damage measures to 1 m above the feet it's given: its middle.)
            const double middle = mine.def.deploy_rise > 0 ? mine.def.deploy_rise + 0.26 : 0.0;
            mine.health -= explosion_damage(def, blast.at, mine.position + Vec3{0, middle - 1.0, 0});
        }
    }
    // From a little off the surface it went off at: walls shelter whoever
    // it can't see (chest or head).
    const Vec3 center = blast.at + blast.normal * 0.1;
    const auto sheltered = [&](Vec3 feet) {
        return shot_hit(center, feet + Vec3{0, 1.0, 0}) && shot_hit(center, feet + Vec3{0, 1.6, 0});
    };
    const bool pvp_blocked = !conquest_ && !config_.pvp_enabled && bolt.team != hostile_npc_team;
    for (Client& target : clients_) {
        const bool teammate = !blast.droid && allied(bolt.team, target.team) &&
                              target.entity != bolt.owner && !config_.friendly_fire;
        // Killed a moment ago (by the shot's own hit, a rocket's, before its
        // blast): thrown all the same, though it takes no more harm (bug
        // report 80: its body dropped where it stood).
        const bool just_killed = target.life == Life::dead && tick_ - target.died_tick <= 1;
        if ((target.life != Life::alive && !just_killed) || shielded_by_vehicle(target) || target.spectating) {
            continue;  // (a driver inside: its vehicle takes it; a city battle's spectator, nothing)
        }
        const Vec3 target_pos = target.state.vehicle >= 0 ? body_at(target, double(tick_))
                                : blast.droid ? target.state.position
                                              : position_at(target, double(tick_) - bolt.rewind);
        if (sheltered(target_pos)) {
            continue;
        }
        // Thrown away from it (teammates too: a blast doesn't take sides).
        const double push_resist =
            loadout_of(target).triggered.empty() ? target.stats.explosion_push_resist : active_stats(target).explosion_push_resist;
        const double push = explosion_push(def, blast.at, target.state.position) *
                            (1.0 - std::clamp(push_resist, 0.0, max_mitigation));
        const bool hunted = pvp_blocked && pvp_allowed(bolt.owner, target.entity);  // Stage 12
        if (push > 0 && !(pvp_blocked && !hunted && target.entity != bolt.owner)) {
            fling(target.state, blast.at, push);  // (killed by it too: its body flies on, bug report 80)
        }
        if (just_killed || teammate || (pvp_blocked && !hunted && target.entity != bolt.owner)) {
            continue;
        }
        // Its own blast (a perk's: Danger Close, less).
        const double amount = explosion_damage(def, blast.at, target_pos, target.body.posed(target.state)) *
                              (target.entity == bolt.owner && !blast.droid ? target.stats.self_blast : 1.0);
        if (amount > 0) {
            const DamageType blast_type = def.damage_type == DamageType::electro ? DamageType::electro : DamageType::explosive;
            damage(target, amount, blast_type, bolt.owner, 0.0, def.shield_factor, def.armor_factor);
            give_hit_effect(def, bolt.owner, target);
            if (bolt.special) special_states(target, bolt.special->special, bolt.special->base, bolt.owner, blast.at);
            if (Client* shooter = find(bolt.owner); shooter != nullptr && shooter != &target) {
                perk_hit(*shooter, bolt.weapon,
                         {target.entity, &target, nullptr, (target.state.position - shooter->state.position).length(),
                          false, target.life != Life::alive});
            }
        }
    }
    if (bolt.team != hostile_npc_team) {
        for (Npc& npc : npcs_) {
            // Killed by it, or by the shot's own hit a moment ago: its body
            // thrown as a soldier's is (bug report 80; a big creature's less,
            // by its girth against a person's; not one that gave up).
            const bool just_killed = npc.life == Life::dead && tick_ - npc.died_tick <= 1;
            if (npc.hidden || npc.actor_kind < 2 || (npc.life != Life::alive && !just_killed) ||
                sheltered(npc.state.position)) {
                continue;
            }
            const double girth = npc.radius > 0 ? npc.radius / config_.base_stats.move.radius : 1.0;
            const double thrown = explosion_push(def, blast.at, npc.state.position) / std::max(1.0, girth);
            if (just_killed) {
                if (npc.pose != surrendered_pose) fling(npc.state, blast.at, thrown);
                continue;
            }
            // A lair's den (actor kind 5) by its rocks, as a shot finds it
            // (bug reports 163, 164), and a flier by its hovering body (admin
            // report 293); everyone else by a soldier's body.
            const double amount =
                npc.actor_kind == 5
                    ? explosion_damage(def, blast.at, npc.state.position - Vec3{0, npc.hit_below, 0}, npc.hit_radius,
                                       npc.hit_height + npc.hit_below)
                : npc.hit_lift > 0
                    ? explosion_damage(def, blast.at, npc.state.position + Vec3{0, npc.hit_lift, 0}, npc.hit_radius,
                                       npc.hit_height)
                    : explosion_damage(def, blast.at, npc.state.position);
            if (amount > 0) {
                const bool was_alive = npc.life == Life::alive;
                damage_npc(npc, amount, DamageType::explosive, bolt.owner);
                if (was_alive && npc.life == Life::dead && npc.pose != surrendered_pose) {
                    fling(npc.state, blast.at, thrown);
                }
                give_hit_effect(def, bolt.owner, npc);
                if (Client* shooter = find(bolt.owner)) {
                    perk_hit(*shooter, bolt.weapon,
                             {npc.entity, nullptr, &npc, (npc.state.position - shooter->state.position).length(), false,
                              was_alive && npc.life != Life::alive});
                }
            }
        }
    }
    for (RangeTarget& target : targets_) {
        if (!target.alive || sheltered(target.position)) continue;
        const double amount = explosion_damage(def, blast.at, target.position);
        if (amount > 0) {
            damage_target(target, amount, DamageType::explosive, bolt.owner);
        }
    }
    // Vehicles in reach: from the nearest point of their bodies, as
    // objects' bounds (and the weapon's VehicleScale).
    {
        const auto classes = vehicle_classes();
        for (Vehicle& v : vehicles_) {
            if (v.dead_for >= 0 || (allied(bolt.team, v.team) && !config_.friendly_fire &&
                                    v.driver != bolt.owner)) {
                continue;
            }
            const VehicleClass& cls = classes[size_t(v.cls)];
            const double distance = distance_to_vehicle(blast.at, v.state.position, v.state.yaw, cls, 0, 0,
                                                        landed_box(cls, v.state));  // (as it stands: admin report 375)
            const double full = def.explosion_damage * (blast.droid || blast.destructible >= 0 || blast.vehicle >= 0
                                                            ? 1.0
                                                            : def.explosion_vehicle_factor);
            const double amount = distance <= def.explosion_inner ? full
                                  : distance >= def.explosion_outer
                                      ? 0.0
                                      : full * (def.explosion_outer - distance) /
                                            std::max(1e-6, def.explosion_outer - def.explosion_inner);
            if (amount > 0) {
                damage_vehicle(v, amount, bolt.owner, blasts, true);
            }
        }
    }
    if (conquest_) {
        const auto& stations = conquest_->battlefield().powerups;
        for (size_t i = 0; i < stations.size(); ++i) {
            if (!conquest_->powerup_alive(i)) {
                continue;
            }
            const double amount = explosion_damage(def, blast.at, stations[i].position);
            if (amount > 0 && !sheltered(stations[i].position)) {
                damage_powerup(i, amount, bolt.owner, blasts);
            }
        }
    }
    if (const Battlefield* field = destructible_field()) {
        // Objects whose bounds it reaches (not its own: that's gone).
        // ASSUMPTION: full damage within the inner radius of the nearest
        // point of its bounds, falling to nothing at the outer, unsheltered.
        const auto& objects = field->destructibles;
        for (size_t i = 0; i < objects.size(); ++i) {
            if (int(i) == blast.destructible || !destructible_standing(i)) {
                continue;
            }
            const double distance = (objects[i].nearest(blast.at) - blast.at).length();
            const double full = def.explosion_damage * def.explosion_building_factor;  // (its BuildingScale)
            const double amount = distance <= def.explosion_inner ? full
                                  : distance >= def.explosion_outer
                                      ? 0.0
                                      : full * (def.explosion_outer - distance) /
                                            (def.explosion_outer - def.explosion_inner);
            if (amount > 0) {
                damage_destructible(i, amount, bolt.owner, blasts);
            }
        }
    }
}

void GameServer::damage_npc(Npc& npc, double raw, DamageType type, uint32_t attacker) {
    if (npc.hidden || npc.actor_kind < 2 || npc.life != Life::alive || raw <= 0 || npc.invulnerable) {
        return;
    }
    if (const Client* by = find(attacker); by != nullptr && by->spectating) {
        return;  // a city battle's spectator hurts nothing (bug report 43)
    }
    if (npc.gate && !gate_open(npc.gate.get(), attacker)) {
        return;  // a quest-only foe, not theirs to fight (admin report 348)
    }
    raw *= gunnery(attacker) * level_factor(attacker, npc.entity) * award_damage_factor(attacker, nullptr) *
           intimidated_factor(attacker) * hunters_mark_factor(attacker, npc.entity) * companion_out_factor(attacker);
    raw = companion_hit(npc.entity, attacker, raw, type) * npc_damage_taken(npc.entity);  // Stage 12
    raw *= npc.taken[size_t(type)];  // (docs/DUNGEONS.md, E3: its type's Resists)
    if (raw <= 0) {
        return;
    }
    const double amount = raw * (1.0 - npc.mitigation);
    // Shared Pain (E3's buff): a share sent back on a player who dealt it.
    if (npc.reflect > 0 && perk_clock() < npc.reflect_until) {
        if (Client* back = find(attacker); back != nullptr && back->life == Life::alive) {
            damage(*back, amount * npc.reflect, type, npc.entity);
        }
    }
    const double landed = std::min(npc.health, amount);
    npc.health = std::max(0.0, npc.health - amount);
    if (on_npc_damaged && landed > 0) on_npc_damaged(npc.entity, attacker, landed, companion_striking_);
    if (npc.actor_kind == 4) companion_hurt(npc);  // (a companion's Last Stand)
    specialist_hit(attacker, npc.entity);  // (Spotter)
    npc.last_attacker = attacker;
    npc.last_damaged_tick = tick_;
    if (const Client* by = find(attacker)) {  // toward an assist (bug report 165)
        npc.assists.hit(attacker, amount, tick_, credit_profession(*by), assist_window_ticks());
    }
    events_.push_back({net::CombatEvent::hit, attacker, npc.entity, float(amount)});
    if (npc.health <= 0) {
        npc.life = Life::dead;
        npc.pose = npc.surrenders ? surrendered_pose : 0;  // (kneeling, not fallen)
        npc.input = MoveInput{};
        npc.died_at = npc.state.position;
        npc.died_tick = tick_;
        // It stops where it stands; thrown already, it flies on (bug report 80).
        if (npc.state.grounded) npc.state.velocity = {};
        events_.push_back({net::CombatEvent::kill, attacker, npc.entity, 0});
        if (on_npc_killed) {
            on_npc_killed(npc.entity, attacker);
        }
        gate_guard_killed(npc.entity, attacker);  // docs/DUNGEONS.md, E4
        specialist_kill(npc.entity, attacker, true);  // Stage 12
    }
}

void GameServer::damage_target(RangeTarget& target, double raw, DamageType, uint32_t attacker) {
    if (!target.alive || raw <= 0) {
        return;
    }
    const double amount = raw * (1.0 - target.mitigation);
    target.health = std::max(0.0, target.health - amount);
    events_.push_back({net::CombatEvent::hit, attacker, target.entity, float(amount)});
    if (target.health <= 0) {
        target.alive = false;
        target.respawn_timer = target.respawn_time;
        events_.push_back({net::CombatEvent::kill, attacker, target.entity, 0});
        // A practice target knocked down: "range", with the weapon's profession.
        if (Client* shooter = find(attacker)) quest_event(*shooter, "range", credit_profession(*shooter));
    }
}

// Damage after the victim's mitigation (its armor, mostly), absorbed by any
// active Deflector Shield before reaching health.
void GameServer::damage(Client& victim, double raw, DamageType type, uint32_t attacker, double shield_disrupt,
                        double shield_factor, double armor_factor) {
    if (victim.life != Life::alive || victim.gm || victim.spectating) {  // (a Game Master takes no harm, nor a spectator)
        return;
    }
    if (const Client* by = find(attacker); by != nullptr && by->spectating) {
        return;  // a city battle's spectator hurts no one (bug report 43)
    }
    if (const Npc* by = find_npc(attacker); by != nullptr && by->gate && !gate_open(by->gate.get(), victim.entity)) {
        return;  // a quest-only foe, not there for them (admin report 348)
    }
    raw *= gunnery(attacker) * level_factor(attacker, victim.entity) * award_damage_factor(attacker, &victim) *
           intimidated_factor(attacker) * hunters_mark_factor(attacker, victim.entity) * companion_out_factor(attacker);
    // Its companions' Rally, Distract and Bodyguard (docs/COMPANIONS.md, 3).
    raw = companion_guard_owner(victim, raw, type, attacker);
    if (armor_factor != 1.0) {
        // A weapon made for armor (or poor against it): its factor in full on
        // a whole heavy kit, in part on lighter or less armor.
        raw *= std::max(0.0, 1.0 + (armor_factor - 1.0) * loadout_of(victim).armor_weight);
    }
    const bool perks = !loadout_of(victim).triggered.empty();
    double amount = mitigated_damage(perks ? active_stats(victim) : victim.stats, raw, type);
    if (amount <= 0) {
        return;
    }
    if (perks) {
        amount = perk_incoming(victim, amount, type, attacker);
    }
    victim.last_hurt_at = perk_clock();
    specialist_hit(attacker, victim.entity);  // (Bloodhound, Spotter)
    if (victim.spec.performing) {  // (an Entertainer never performs in a fight)
        victim.spec.performing = false;
        ++victim.spec.revision;
        victim.spec.sync_tick = 0;
        notify(victim.entity, "You stop performing");
    }
    if (victim.switching_to >= 0) {
        victim.switching_to = -1;
        victim.switch_remaining = 0.0;
        notify(victim.entity, "Loadout switch interrupted!");
    }
    const double shield_before = victim.shield;
    const ShieldHitResult hit = apply_shield_damage(victim.shield, amount, type, shield_disrupt, shield_factor);
    if (perks && shield_before > 0 && victim.shield <= 0) {
        perk_shield_broken(victim);
    }
    if (type == DamageType::explosive && victim.stats.blast_shield > 0 && victim.stats.shield_capacity > 0) {
        // A share of a blast refills the shield (a perk's: Reactive Plating).
        victim.shield = std::min(victim.stats.shield_capacity, victim.shield + amount * victim.stats.blast_shield);
    }
    victim.shield_recharge_timer = std::max(victim.shield_recharge_timer, victim.stats.shield_delay);
    if (hit.disrupt_seconds > 0) {
        victim.shield_disrupt_timer = std::max(victim.shield_disrupt_timer, hit.disrupt_seconds);
    }
    // What went past the health left (a rocket's into a soldier at 20) wasn't taken.
    const double overkill = std::max(0.0, hit.health_damage - victim.health);
    victim.health = std::max(0.0, victim.health - hit.health_damage);
    events_.push_back({net::CombatEvent::hit, attacker, victim.entity, float(amount)});
    tally_assist(victim, attacker, amount);  // (bug report 165)
    // An enemy's hurt (an NPC's; another player's where they may fight, or a
    // battle's other side): what a heal teaches from. Not their own, an
    // ally's, or a fall's (land: straight to health, no attacker).
    if (attacker != 0 && attacker != victim.entity) {
        const Client* by = find(attacker);
        const bool enemy = by == nullptr || (conquest_ ? !allied(by->team, victim.team)
                                                       : pvp_allowed(attacker, victim.entity));
        if (enemy) {
            victim.enemy_hurt = std::min(victim.stats.max_health, victim.enemy_hurt + hit.health_damage - overkill);
        }
    }
    // A battle's armor counts a life's hits once that life hits an enemy (4.3).
    if (conquest_ && attacker != 0 && attacker != victim.entity) {
        if (Client* by = find(attacker); by != nullptr && !by->life_hit_enemy && !allied(by->team, victim.team)) {
            by->life_hit_enemy = true;
            for (const auto& [armor, xp] : by->armor_pending) by->armor_xp[armor] += xp;
            by->armor_pending.clear();
            pay_armor_xp(*by, 0);
        }
    }
    if (attacker != 0 && attacker != victim.entity) {
        // Armor learns from hits taken (docs/XP_BALANCE.md 4.3), shared among
        // the armor professions by the pieces worn (two light pieces of five:
        // two fifths to Light Armor). The hit before the armor's mitigation,
        // so heavy armor levels as fast as none; less any overkill.
        const double taken = raw * std::max(0.0, 1.0 - overkill / amount);
        const auto shares = config_.professions ? armor_xp_shares(*config_.professions, loadout_of(victim))
                                                : std::vector<std::pair<std::string, double>>{};
        if (!shares.empty() && taken > 0) {
            if (conquest_) {
                // A battle: a level-appropriate kill's worth (u, at each
                // armor's level) for every 300 taken, held until this life
                // hits an enemy.
                for (const auto& [armor, share] : shares) {
                    const int lv = config_.professions->level_for(profession_xp(victim.professions, armor));
                    const double xp = taken / battle_armor_damage_per_unit * double(level_unit_xp(lv)) * share;
                    (victim.life_hit_enemy ? victim.armor_xp : victim.armor_pending)[armor] += xp;
                }
                if (victim.life_hit_enemy) pay_armor_xp(victim, 0);
            } else {
                // Out in the world: 6 a point, each enemy teaching at most its
                // kill's experience; the level gap at the enemy's level.
                const double xp = take_armor_lesson(victim, attacker, taken * armor_xp_per_damage);
                for (const auto& [armor, share] : shares) victim.armor_xp[armor] += xp * share;
                pay_armor_xp(victim, fight_level(attacker));
            }
        }
    }
    companion_owner_hurt(victim);  // (a companion's Second Wind)
    // Lucky (a Smuggler's 85): once a life, a killing blow leaves 1 health.
    if (victim.health <= 0 && !victim.spec.lucky_used && granted(victim, "smuggler", "lucky")) {
        victim.spec.lucky_used = true;
        victim.health = 1;
        notify(victim.entity, "Lucky: that should have killed you");
    }
    if (victim.health <= 0 && !(perks && perk_lethal(victim))) {
        kill(victim, attacker);
    }
}

int64_t GameServer::battle_units_xp(const Client& client, const std::string& profession, double units) const {
    const int level = config_.professions != nullptr
                          ? config_.professions->level_for(profession_xp(client.professions, profession))
                          : 1;
    return int64_t(std::llround(units * double(level_unit_xp(level))));
}

double GameServer::take_armor_lesson(Client& victim, uint32_t attacker, double xp) {
    const Npc* npc = find_npc(attacker);
    const uint8_t life = npc != nullptr ? npc->spawn_count : 0;
    if (victim.armor_lessons.size() > 256) {  // (the dead and gone forgotten)
        std::erase_if(victim.armor_lessons, [&](const auto& entry) {
            const Npc* n = find_npc(entry.first);
            return n == nullptr || n->life != Life::alive;
        });
    }
    Client::ArmorLesson& lesson = victim.armor_lessons[attacker];
    if (lesson.life != life) lesson = {life, 0.0};  // (respawned: a new enemy)
    int64_t cap = npc != nullptr && npc_kill_xp ? npc_kill_xp(attacker) : 0;
    if (cap <= 0) cap = level_unit_xp(fight_level(attacker));
    const double left = std::max(0.0, double(cap) - lesson.taught);
    const double given = std::min(std::max(0.0, xp), left);
    lesson.taught += given;
    return given;
}

void GameServer::pay_armor_xp(Client& client, int content_level) {
    const XpSource xp_from(*this, "armor");
    for (auto& [armor, part] : client.armor_xp) {
        if (part < 1) continue;
        const auto points = int64_t(part);
        part -= double(points);
        earn_profession_xp(client, armor, points, false, content_level);
    }
}

void GameServer::kill(Client& victim, uint32_t attacker, bool is_flyer) {
    const XpSource xp_from(*this, "kill");
    if (on_match_kill && conquest_ && !victim.gm) {
        MatchKill k;
        k.victim = victim.entity;
        k.attacker = attacker;
        k.victim_team = victim.team;
        k.victim_at = victim.state.position;
        const auto classes = vehicle_classes();
        if (victim.state.vehicle >= 0 && size_t(victim.state.vehicle) < classes.size()) {
            k.victim_vehicle = classes[size_t(victim.state.vehicle)].name;
        }
        if (const Client* by = attacker != 0 ? find(attacker) : nullptr) {
            k.attacker_team = by->team;
            k.attacker_at = by->state.position;
            if (by->state.vehicle >= 0) {
                const size_t ci = size_t(by->state.vehicle);
                k.weapon = ci < classes.size() ? "vehicle:" + classes[ci].name : std::string("vehicle");
            } else if (const WeaponDef* w = weapon_in_slot(loadout_of(*by), by->state.combat.weapon)) {
                k.weapon = w->name;
            }
        }
        on_match_kill(k);
    }
    if (victim.state.vehicle >= 0) {
        const auto classes = vehicle_classes();
        // (state.vehicle is its class, not an index into vehicles_.)
        const size_t vi = size_t(victim.state.vehicle);
        if (vi < classes.size() && classes[vi].kind == VehicleKind::flyer) {
            is_flyer = true;
        }
        leave_vehicle(victim);
    }
    // A Game Master can't die (docs/GM.md): whatever would have killed it
    // (its vehicle blowing up, say) leaves it whole. Nor a city battle's
    // spectator (bug report 43).
    if (victim.gm || victim.spectating) {
        victim.health = victim.stats.max_health;
        victim.shield = victim.stats.shield_capacity;
        return;
    }
    // Monitoring (docs/SHIPS.md): a player's death aloft (its pilot or gunner).
    if (is_flyer && !victim.bot && conquest_ && conquest_->battlefield().is_space() && victim.team >= 0 &&
        victim.team < 2) {
        ++space_tally_[size_t(victim.team)].out.player_deaths_aloft;
    }
    victim.health = 0;
    victim.shield = 0;
    victim.life = Life::dead;
    victim.died_at = victim.state.position;
    victim.died_tick = tick_;
    perk_life_ended(victim);
    victim.respawn_tick = tick_ + uint32_t(std::lround(config_.respawn_delay * config_.tick_rate));
    ++victim.deaths;
    end_award_life(victim);  // its medals' progress and bonuses (they go with its effects)
    events_.push_back({net::CombatEvent::kill, attacker, victim.entity, 0});
    specialist_kill(victim.entity, attacker, false);  // Stage 12
    Client* killer = attacker != 0 ? find(attacker) : nullptr;
    if (killer != nullptr && killer != &victim) {
        ++killer->kills;
        award_kill(*killer, victim);
        if (conquest_ && killer->state.vehicle < 0) {
            if (const WeaponDef* w = weapon_in_slot(loadout_of(*killer), killer->state.combat.weapon)) {
                ++killer->weapon_kills[w->name];
            }
        } else if (conquest_ && killer->state.vehicle >= 0) {
            // By its class (state.vehicle is one), so a fighter's kills can be weighed against another's.
            const auto classes = vehicle_classes();
            const size_t ci = size_t(killer->state.vehicle);
            ++killer->weapon_kills[ci < classes.size() ? "vehicle:" + classes[ci].name : std::string("vehicle")];
        }
        // A match's kill, or a city battle's (docs/CITY_BATTLES.md, Rewards:
        // "kills earn profession experience as a match's do"; bug report
        // 326, the owner: "i dont seem to be getting any weapon exp").
        if ((conquest_ && !allied(killer->team, victim.team)) || city_battle_foes(*killer, victim)) {
            if (const std::string held = credit_profession(*killer); !held.empty()) {
                // (A Tactician's 125%, for the wait between throws: 4.5.)
                const int64_t xp = battle_units_xp(*killer, held,
                                                   held == "melee"       ? battle_melee_kill_units
                                                   : held == "tactician" ? battle_kill_units * 1.25
                                                                         : battle_kill_units);
                earn_profession_xp(*killer, held, xp);
                companion_share_xp(*killer, held, xp);  // (bug report 129)
            }
        }
    }
    // Its assists (assists.h, bug report 165): whoever else of another side
    // hurt it enough, lately enough, earns half a kill's for what they hurt
    // it with (a city battle's too: tally_assist). (Its tally starts again
    // with its next life.)
    if (conquest_ || (city_battle_ && victim.battle_side >= 0)) {
        for (const KillAssist& assist :
             victim.assists.assists(attacker, tick_, assist_window_ticks(), victim.stats.max_health)) {
            Client* helper = find(assist.entity);
            if (helper == nullptr || helper == &victim || assist.profession.empty()) continue;
            ++helper->match_assists;
            const double units = assist.profession == "melee" ? battle_melee_kill_units : battle_kill_units;
            const int64_t xp = battle_units_xp(*helper, assist.profession, units * assist_xp_share);
            earn_profession_xp(*helper, assist.profession, xp);
            companion_share_xp(*helper, assist.profession, xp);
        }
    }
    victim.assists.clear();
    if (conquest_) {
        conquest_->killed(victim.team, is_flyer);
        drop_pickup(victim.state.position);
    } else if (city_battle_death(victim)) {
        drop_pickup(victim.state.position);  // a city battle's fighter: a reinforcement, no credits (docs/CITY_BATTLES.md)
    } else if (killer != nullptr && killer != &victim && pvp_allowed(killer->entity, victim.entity)) {
        // Killed by another player (a flag's or a bounty's fight): no credits lost.
    } else if (victim.character != 0) {
        // (Less with their clone kept in a Clone Lab city, H8f.)
        double share = 0.1;
        if (victim.bound) {
            if (const CitySpecialization* spec = specialization_at(*victim.bound, "clone_lab")) {
                share = std::clamp(spec->value, 0.0, share);
            }
        }
        const int64_t lost = std::max<int64_t>(0, int64_t(std::floor(double(victim.credits) * share)));
        if (lost > 0) {
            victim.credits -= lost;
            save_economy(victim);
            notify(victim.entity, std::format("Died in the wild: lost {} credits ({}%)", lost, int(std::lround(share * 100))));
        }
    }
    // A quest's fight lost (bug report 120): back to the step that starts
    // it (QuestBook::death_step), its foes taken away (apply_quests).
    if (!conquest_ && !victim.bot && quest_book_ != nullptr && !victim.quests.empty()) {
        if (QuestEffects died = quest_book_->on_death(victim.quests); died.changed) apply_quests(victim, std::move(died));
    }
    say(killer != nullptr ? std::format("{} killed {}", killer->name, victim.name)
                          : std::format("{} died", victim.name));
}

double GameServer::random_unit() {
    uint64_t z = (rng_ += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    z ^= z >> 31;
    return double(z >> 11) / double(1ull << 53);
}

void GameServer::spawn_pickup(PickupKind kind, Vec3 position, uint32_t owner, const std::string& profession) {
    constexpr size_t max_pickups = 64;
    if (pickups_.size() >= max_pickups) {
        pickups_.erase(pickups_.begin());
    }
    pickups_.push_back({next_pickup_++, kind, position, pickup_def(kind).lifespan, owner, profession});
}

void GameServer::drop_pickup(Vec3 at) {
    const auto kind = roll_pickup(random_unit());
    if (!kind) {
        return;
    }
    // Rest on the floor right under where the soldier fell; nothing dropped
    // over a chasm, in lava, or out of bounds.
    const double ground = world_.ground_at(at.x, at.z, at.y + 0.5, 0).height;
    if (ground < -1e8 || ground > at.y + 1.0 || at.y - ground > 3.0) {
        return;
    }
    const Vec3 landed{at.x, ground, at.z};
    if (conquest_) {
        const Battlefield& field = conquest_->battlefield();
        if (!field.contains(landed) || field.harmful(landed)) {
            return;
        }
    }
    spawn_pickup(*kind, landed);
}

void GameServer::advance_pickups() {
    if (pickups_.empty()) {
        return;
    }
    const double dt = 1 / config_.tick_rate;
    constexpr double reach2 = pickup_radius * pickup_radius;
    constexpr double vertical_reach = 1.5;
    std::erase_if(pickups_, [&](Pickup& pickup) {
        pickup.life -= dt;
        if (pickup.life <= 0) {
            return true;
        }
        const PickupDef& def = pickup_def(pickup.kind);
        for (Client& client : clients_) {
            if (client.life != Life::alive || client.spectating) {  // (a spectator leaves them to the fighters)
                continue;
            }
            const double dx = client.state.position.x - pickup.position.x;
            const double dz = client.state.position.z - pickup.position.z;
            if (dx * dx + dz * dz > reach2 || std::abs(client.state.position.y - pickup.position.y) > vertical_reach) {
                continue;
            }
            // Only consumed if the soldier can actually use some of it:
            // walking over a health pack at full health leaves it for someone
            // else, as in Battlefront.
            bool used = false;
            if (def.health > 0 && client.health < client.stats.max_health) {
                heal(client, def.health);
                used = true;
            }
            if (def.ammo_clips > 0 && resupply_clips(client.state, loadout_of(client), def.ammo_clips)) {
                used = true;
            }
            if (def.energy > 0 && client.state.energy < client.stats.move.max_energy) {
                client.state.energy = std::min(client.stats.move.max_energy, client.state.energy + def.energy);
                used = true;
            }
            if (used) {
                // A Supply Drop's or a dispenser's (docs/XP_BALANCE.md 4.5):
                // 0.75 u at their own level to whoever put it down when an
                // ally in a fight takes it (use_self_buff_share their own), once in
                // use_repeat_seconds a taker.
                Client* by = pickup.owner != 0 && !pickup.profession.empty() ? find(pickup.owner) : nullptr;
                const bool ally = by != nullptr && (by == &client || (conquest_ ? allied(client.team, by->team)
                                                                                 : !pvp_allowed(by->entity, client.entity)));
                if (ally && in_combat(client) && fresh_use(*by, "pickup", client.entity)) {
                    pay_use(*by, pickup.profession, by == &client ? 0.75 * use_self_buff_share : 0.75, own_use_level);
                }
                return true;
            }
        }
        return false;
    });
}

Vec3 GameServer::spawn_point(uint32_t index) const {
    Vec3 spawn = world_.clamp(config_.spawn + Vec3{config_.spawn_spacing * (index % 8), 0, 0});
    const double terrain = world_.terrain().height_at(spawn.x, spawn.z);
    spawn.y = world_.ground_at(spawn.x, spawn.z, terrain, config_.base_stats.move.step_up).height;
    return spawn;
}

void GameServer::respawn(Client& client) {
    sync_client_ammo(client, true);
    take_spawn_loadout(client);  // (a city battle's fighter's pick)
    const bool was_dead = client.life == Life::dead;
    client.life = Life::alive;
    client.health = client.stats.max_health;
    client.enemy_hurt = 0;
    client.armor_pending.clear();  // (a new life: its armor lessons too, 4.3)
    client.life_hit_enemy = false;
    client.armor_lessons.clear();
    client.shield = client.stats.shield_capacity;
    client.shield_recharge_timer = 0;
    client.shield_disrupt_timer = 0;
    const float yaw = client.state.yaw;
    // Where it died, not where its body was thrown to (bug report 80).
    const Vec3 fell_at = was_dead ? client.died_at : client.state.position;
    client.state = MoveState{};
    std::string facility;
    const std::optional<Vec3> clone_at = clone_bay(client, fell_at, facility);
    if (const std::optional<Vec3> post = conquest_ ? std::nullopt : city_battle_respawn(client, fell_at)) {
        // A city battle's fighter: at a post their side holds, or its staging point.
        Vec3 pos = world_.clamp(*post);
        const double terrain = world_.terrain().height_at(pos.x, pos.z);
        pos.y = world_.support_at(pos.x, pos.z, std::max(terrain, post->y) + 1.0, client.stats.move.step_up).height;
        if (pos.y < -1e8) pos.y = terrain;
        client.state.position = pos;
    } else if (!conquest_ && clone_at) {
        // Beside its middle, in the same room, never in a wall (report 354).
        const uint32_t slot = client.entity > 0 ? client.entity - 1 : 0;
        client.state.position = set_down_spot(world_, client.stats.move, *clone_at, slot);
        notify(client.entity, client.bound ? std::string("Cloned at your cloning terminal") : "Cloned at " + facility);
    } else {
        client.state.position = spawn_point(client.entity - 1);
    }
    client.state.yaw = yaw;
    client.wants_spawn.reset();  // (a city battle's bot pilot's, used)
    reset_loadout(client.state, loadout_of(client), client.stats);
    client.history.clear();
    ++client.spawn_count;
    say(std::format("{} respawned", client.name));
}

std::optional<Vec3> GameServer::clone_bay(const Client& client, Vec3 near, std::string& facility) const {
    facility = "Mos Eisley Cloning Facility";
    std::optional<Vec3> at = client.bound ? client.bound : cloning_facility_;
    if (!client.bound && !cloning_facilities_.empty()) {
        // The nearest town's (Stage 13).
        double best = 1e300;
        for (const auto& [name, where] : cloning_facilities_) {
            const double d = std::hypot(where.x - near.x, where.z - near.z);
            if (d < best) {
                best = d;
                at = where;
                facility = name;
            }
        }
    }
    return at;
}

PlayerResult GameServer::player_result(const Client& client) {
    const Loadout& lo = loadout_of(client);
    const CombatState own = soldier_combat(client);  // (not a vehicle's guns)
    PlayerResult out{client.name, client.team, client.kills, client.deaths, client.captures,
                     client.battle_profession_xp,
                     // (On free rounds: their own stack's spent, bug report 189.)
                     lo.free_standard_ammo ? 0 : remaining_unified_ammo(own, lo, AmmoClass::standard),
                     remaining_unified_ammo(own, lo, AmmoClass::heavy),
                     format_inspiration(client.spec.inspiration), client.stats.xp_gain,
                     client.stats.faction_gain};
    if (const WeaponDef* primary = weapon_in_slot(lo, 0)) {
        out.primary_weapon = primary->name;
    }
    // Each stack's own leftovers, for the hub to save back to it (not to
    // whatever loadout is active when they're back).
    out.ammo_left = stack_ammo_left(client.custom_loadouts, client.loadout, own);
    out.weapon_kills = client.weapon_kills;
    out.headshots = client.headshots;
    out.vehicles_destroyed = client.vehicles_destroyed;
    out.points = client.points;
    out.best_life_points = client.best_life_points;
    out.best_streak = client.best_streak;
    out.medals = client.medals;
    if (config_.professions != nullptr) out.routed = routed_professions(*config_.professions, lo);
    out.seconds_alive = client.match_alive_seconds;
    out.assists = client.match_assists;
    out.damage = client.match_damage;
    if (!lo.companion.empty()) {
        if (const auto r = parse_companion(lo.companion)) out.companion = r->id;
    }
    return out;
}

void GameServer::report_left_match(const Client& client) {
    if (!conquest_ || !on_left_match || conquest_->state().phase == Phase::ended) {
        return;  // (at the end, MatchResult carries it)
    }
    on_left_match(player_result(client));
}

CombatState GameServer::soldier_combat(const Client& client) {
    const CombatState* stash = stashed_combat(client);
    return stash != nullptr ? *stash : client.state.combat;
}

CombatState* GameServer::stashed_combat(const Client& client) {
    if (client.state.vehicle < 0) return nullptr;
    // (A wreck's too, till its crew's out of it: blown up, it's marked dead
    // before they're thrown out, request 341.)
    for (Vehicle& v : vehicles_) {
        if (client.state.seat == 0) {
            if (v.driver == client.entity) return &v.driver_combat;
            continue;
        }
        const size_t k = size_t(client.state.seat - 1);
        if (k < v.gunners.size() && k < v.gunner_combat.size() && v.gunners[k] == client.entity) return &v.gunner_combat[k];
    }
    return nullptr;
}

void GameServer::reset_soldier_weapons(Client& client) {
    CombatState* stash = stashed_combat(client);
    if (stash == nullptr) {
        reset_loadout(client.state, loadout_of(client), client.stats);
        return;
    }
    MoveState own;
    own.combat = *stash;
    reset_loadout(own, loadout_of(client), client.stats);
    *stash = own.combat;
}

// A line typed into the chat (parse_chat_command): said to everyone, aloud
// to those near, whispered, an emote; or a command answered with notices.
// What's said: as many at once as the player's allowance has (it refills),
// else a notice to slow down.
void GameServer::handle_chat(Client& client, const std::string& text, uint32_t target, double now) {
    if (!client.chat_present) return;
    const ChatCommand command = parse_chat_command(text);
    using K = ChatCommand::Kind;
    const auto tell = [&](const std::string& line) { chat_->notice(client.name, line); };
    const Social* social = nullptr;
    switch (command.kind) {
    case K::place:
    case K::unplace:
    case K::deed:
        structure_command(client, command);
        return;
    case K::decor:
        decor_command(client, command.text);
        return;
    case K::appeals:
    case K::judge:
        senate_command(client, command);  // (H11: Game Masters only)
        return;
    case K::battle:
        // An admin starts a city battle now (docs/CITY_BATTLES.md): the hub chooses the town.
        if (!client.admin || conquest_) {
            tell("Only an admin can start a city battle.");
        } else if (command.text.starts_with("sink ")) {
            tell(sink_city_ship(command.text.substr(5), client.entity));  // (C9: trying a ship's loss)
        } else if (command.text.starts_with("out ")) {
            tell(knock_out_city_side(command.text.substr(4)));  // (bug report 88: trying a side's knock-out)
        } else if (command.text.starts_with("hold ")) {
            tell(hold_planet_command(command.text.substr(5)));  // (bug report 127: trying planet control)
        } else if (command.text == "cancel") {
            tell(cancel_city_battle());  // (the End key's, after its confirmation)
        } else if (!on_city_battle_request) {
            tell("There are no city battles here.");
        } else {
            tell(on_city_battle_request(command.text));
        }
        return;
    case K::unstuck:
        unstuck_command(client);
        return;
    case K::invite:
    case K::join:
    case K::decline:
    case K::leave:
    case K::kick:
    case K::leader:
        group_command(client, command, target);
        return;
    case K::friend_add:
    case K::friend_remove:
    case K::friends:
    case K::ignore_add:
    case K::ignore_remove:
    case K::ignores:
        social_command(client, command);
        return;
    case K::help: {
        std::string topic = command.text;
        for (char& c : topic) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (topic == "xp" || topic == "exp" || topic == "experience") {
            // (experience_help: the rules' own numbers, as the wiki's page.)
            tell("How experience works (with tables on swbfo.com/wiki, How experience works):");
            for (const XpHelpLine& line : experience_help(config_.professions)) tell(line.text);
            return;
        }
        if (topic == "combat" || topic == "level" || topic == "combat level") {
            // (combat_level_help: the rules' own numbers, as the wiki's page.)
            tell("How combat level works (with a table on swbfo.com/wiki, How combat level works):");
            for (const XpHelpLine& line : combat_level_help()) tell(line.text);
            return;
        }
        tell("Chat: what you type goes to everyone. Commands:");
        tell(std::format("/say (/s) <text>: those near you hear it ({:.0f} m), over your head. "
                         "/yell (/y) <text>: in capitals, farther ({:.0f} m).",
                         chat_say_range, chat_yell_range));
        tell("/whisper (/w, /tell) <name> <text>: to one player, wherever they are. "
             "/reply (/r) <text>: to whoever whispered you last.");
        tell("/me <text>: what you do (\"/me waves\"). /emotes [start]: the emotes, as /bow, "
             "or /wave <name> (or aim at someone).");
        tell("/startdance [dance]: what you dance when you Perform. /startmusic [number] (/song): "
             "what you play. Alone, each lists the choices.");
        tell(std::format("Groups (up to {}): /invite <name> (or aim at them), /join or /decline an invite, /leave, "
                         "/kick <name>, /leader <name>. /g <text>: to your group.",
                         group_max_members));
        tell(std::format("Friends (up to {}): /friend <name>, /unfriend <name>, /friends lists them (online, and "
                         "where). Friends both ways see each other on the map (M) and radar.",
                         friends_max));
        tell(std::format("Ignore (up to {}): /ignore <name> hides what they say, whisper and emote, and their "
                         "invites; /unignore <name>; /ignores lists them.",
                         ignores_max));
        tell(std::format("/unstuck: wedged in a wall or a rock, stand still {:.0f} s (not in a fight) and you're moved "
                         "clear.", unstuck_delay));
        tell("/help xp: how experience works. /help combat: how combat level works.");
        return;
    }
    case K::dance:
    case K::song: {
        const bool dance = command.kind == K::dance;
        std::string& chosen = dance ? client.spec.dance_choice : client.spec.song_choice;
        const std::string_view current = !chosen.empty() ? std::string_view(chosen)
                                         : dance         ? default_dance
                                                         : default_song;
        if (command.text.empty()) {
            if (dance) {
                std::string line;
                for (const DanceStyle& d : dance_styles) {
                    line += std::format("{}{}{}", line.empty() ? "" : ", ", d.name, d.id == current ? " (yours)" : "");
                }
                tell("Dances: " + line + ". /startdance <dance> picks one.");
            } else {
                tell(std::format("Songs 1 to {}; you play song {}. /startmusic <number> picks one.", songs.size(),
                                 song_number(current)));
            }
            return;
        }
        const std::optional<std::string_view> found = dance ? find_dance(command.text) : find_song(command.text);
        if (!found) {
            tell(dance ? std::format("No dance \"{}\". /startdance lists them.", command.text)
                       : std::format("Songs are numbered 1 to {}.", songs.size()));
            return;
        }
        chosen = std::string(*found);
        if (dance) {
            const auto it = std::find_if(dance_styles.begin(), dance_styles.end(),
                                         [&](const DanceStyle& d) { return d.id == *found; });
            tell(std::format("You'll dance the {} when you perform.", it->name));
        } else {
            tell(std::format("You'll play song {} when you perform.", song_number(*found)));
        }
        return;
    }
    case K::emotes: {
        if (!config_.socials || config_.socials->empty()) {
            tell("No emotes here (the Galaxies export hasn't been run).");
            return;
        }
        std::string start = command.text;
        for (char& c : start) c = char(std::tolower(static_cast<unsigned char>(c)));
        std::string line;
        size_t shown = 0;
        for (const std::string& name : config_.socials->names()) {
            if (!name.starts_with(start)) continue;
            if (!line.empty() && line.size() + name.size() + 3 > chat_max_length) {
                tell(line);
                line.clear();
            }
            line += (line.empty() ? "/" : ", /") + name;
            ++shown;
        }
        if (!line.empty()) tell(line);
        tell(shown == 0 ? std::format("No emotes start with \"{}\".", start)
                        : std::format("{} emote{}. Do one alone, at someone you aim at, or at a name: /bow <name>.",
                                      shown, shown == 1 ? "" : "s"));
        return;
    }
    case K::social:
        social = config_.socials ? config_.socials->find(command.name) : nullptr;
        if (social == nullptr) {
            tell(std::format("No command or emote /{}. /help lists the commands.", command.name));
            return;
        }
        break;
    default:
        break;
    }
    client.chat_allowance = std::min(chat_burst, client.chat_allowance + (now - client.chat_said_at) / chat_refill);
    client.chat_said_at = now;
    if (client.chat_allowance < 1) {
        notify(client.entity, "Chat: slow down a moment");
        return;
    }
    bool said = false;
    switch (command.kind) {
    case K::global:
        said = chat_->say(client.name, command.text) != 0;
        break;
    case K::say:
    case K::yell: {
        const bool yell = command.kind == K::yell;
        if (command.text.empty()) {
            tell(yell ? "Yell what? /yell <text>" : "Say what? /say <text>");
            return;
        }
        said = chat_->local(yell ? ChatKind::yell : ChatKind::say, client.name, client.entity, command.text,
                            chat_near(client, yell ? chat_yell_range : chat_say_range)) != 0;
        break;
    }
    case K::group: {
        const std::optional<GroupView> group = groups_->group_of(client.name);
        if (!group) {
            tell("You're not in a group. /invite <name> starts one.");
            return;
        }
        if (command.text.empty()) {
            tell("Say what to your group? /g <text>");
            return;
        }
        said = chat_->group(client.name, command.text, group->members) != 0;
        break;
    }
    case K::emote:
        if (command.text.empty()) {
            tell("Do what? /me <text> (\"/me waves\"), or an emote: /emotes lists them.");
            return;
        }
        said = chat_->local(ChatKind::emote, client.name, client.entity, client.name + " " + command.text,
                            chat_near(client, chat_say_range)) != 0;
        break;
    case K::whisper:
    case K::reply: {
        const std::string to = command.kind == K::whisper ? command.name : chat_->reply_to(client.name);
        if (to.empty()) {
            tell(command.kind == K::whisper ? "Whisper to whom? /whisper <name> <text>"
                                            : "No one has whispered you yet.");
            return;
        }
        // Ignored (docs/SOCIAL.md): it isn't sent, either way.
        if (const std::string them = chat_->online_name(to); !them.empty() && them != client.name) {
            if (groups_->ignores(them, client.name)) {
                tell(std::format("{} is ignoring you.", them));
                return;
            }
            if (groups_->ignores(client.name, them)) {
                tell(std::format("You're ignoring {}: /unignore {} first.", them, them));
                return;
            }
        }
        switch (chat_->whisper(client.name, to, command.text)) {
        case WhisperResult::sent: said = true; break;
        case WhisperResult::empty: tell(std::format("Whisper what to {}?", to)); break;
        case WhisperResult::offline: tell(std::format("{} is not online.", to)); break;
        case WhisperResult::self: tell("You can't whisper to yourself."); break;
        }
        break;
    }
    case K::social:
        do_social(client, *social, command.text, target);
        said = true;
        break;
    default:
        break;
    }
    if (said) {
        client.chat_allowance -= 1;
    }
}

std::vector<std::string> GameServer::chat_near(const Client& client, double range) const {
    std::vector<std::string> out;
    for (const Client& other : clients_) {
        if (other.chat_present && (other.state.position - client.state.position).length() <= range) {
            out.push_back(other.name);
        }
    }
    return out;
}

// An emote (Galaxies' social): done alone, to oneself, or to someone near:
// named (a player, any case, or a named NPC), else whom the player aims at.
// Each reads their own line: the one doing it, whom it's done to (a
// player), and everyone else near; and those near see it done: its
// Galaxies animation, the field action "emote:<animation>" (clients play
// all_b_emt_<animation>).
void GameServer::do_social(Client& client, const Social& social, const std::string& named, uint32_t target) {
    const auto same = [](std::string_view a, std::string_view b) {
        return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
                   return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
               });
    };
    const auto pronouns = [](Gender g) {
        return g == Gender::female ? SocialPerson::Pronouns::she : SocialPerson::Pronouns::he;
    };
    const auto near = [&](Vec3 at) { return (at - client.state.position).length() <= chat_say_range; };
    const SocialPerson actor{client.name, pronouns(client.gender)};
    std::optional<SocialPerson> whom;
    const Client* whom_player = nullptr;
    uint32_t whom_entity = 0;
    Vec3 whom_at = client.state.position;
    const auto aim_at_npc = [&](const Npc& npc) {
        whom = SocialPerson{npc.name, npc.actor_kind == 2 ? SocialPerson::Pronouns::it : SocialPerson::Pronouns::they};
        whom_entity = npc.entity;
        whom_at = npc.state.position;
    };
    if (!named.empty()) {
        if (same(named, client.name) || same(named, "self") || same(named, "me")) {
            whom = actor;
        }
        for (const Client& other : clients_) {
            if (!whom && &other != &client && same(named, other.name) && near(other.state.position)) {
                whom = SocialPerson{other.name, pronouns(other.gender)};
                whom_player = &other;
                whom_entity = other.entity;
                whom_at = other.state.position;
            }
        }
        if (!whom) {
            const Npc* nearest = nullptr;
            double best = chat_say_range;
            for (const Npc& npc : npcs_) {
                const double d = (npc.state.position - client.state.position).length();
                if (!npc.hidden && npc.life == Life::alive && d <= best && same(named, npc.name)) {
                    nearest = &npc;
                    best = d;
                }
            }
            if (nearest != nullptr) aim_at_npc(*nearest);
        }
        if (!whom) {
            chat_->notice(client.name, std::format("No one called \"{}\" is near enough.", named));
            return;
        }
    } else if (target != 0 && target != client.entity) {
        if (const Client* other = find(target); other != nullptr && near(other->state.position)) {
            whom = SocialPerson{other->name, pronouns(other->gender)};
            whom_player = other;
            whom_entity = other->entity;
            whom_at = other->state.position;
        } else if (const Npc* npc = find_npc(target);
                   npc != nullptr && !npc->name.empty() && !npc->hidden && near(npc->state.position)) {
            aim_at_npc(*npc);
        }
    }
    const SocialLines lines = social_lines(social, actor, whom ? &*whom : nullptr);
    if (lines.you.empty()) {
        chat_->notice(client.name, whom ? std::format("/{} can't be done to someone.", social.name)
                                        : std::format("/{} needs someone: aim at them, or /{} <name>.", social.name,
                                                      social.name));
        return;
    }
    std::vector<std::string> others = chat_near(client, chat_say_range);
    std::erase_if(others, [&](const std::string& name) {
        return name == client.name || (whom_player != nullptr && name == whom_player->name);
    });
    chat_->local(ChatKind::emote, client.name, client.entity, lines.you, {client.name});
    if (whom_player != nullptr && whom_player->chat_present) {
        chat_->local(ChatKind::emote, client.name, client.entity, lines.them, {whom_player->name});
    }
    chat_->local(ChatKind::emote, client.name, client.entity, lines.others, std::move(others));
    // Its animation: the case's (alone, to oneself, to someone), else another of its.
    const size_t which = !whom ? 0 : (whom->name == client.name ? 1 : 2);
    std::string animation = social.animations[which];
    for (size_t i = 0; animation.empty() && i < social.animations.size(); ++i) animation = social.animations[i];
    if (!animation.empty()) {
        show_action(client, "emote:" + animation, whom_entity == client.entity ? 0 : whom_entity, whom_at);
    }
    // Quests waiting on an emote to this person (an emote step: Twelve Angry Meatlumps).
    if (quest_book_ != nullptr && whom && whom_player == nullptr && whom_entity != 0 && whom_entity != client.entity) {
        if (const Npc* npc = find_npc(whom_entity)) {
            apply_quests(client, quest_book_->on_emote(client.quests, npc->name, social.name));
        }
    }
}

void GameServer::send_chat_sync(Client& client) {
    net::ChatSync sync;
    sync.lines = chat_->since_for(client.name, client.chat_acked, 32, groups_->social(client.name).ignores);
    if (sync.lines.empty()) {
        client.chat_acked = chat_->latest();  // (none of the rest is theirs, or older than the channel keeps)
        return;
    }
    // Everything up to the channel's latest is sent: those after the last
    // line here aren't theirs (unless 32 didn't fit them all; then it's
    // sent again from what they acknowledge).
    client.chat_sent = sync.lines.size() < 32 ? chat_->latest() : sync.lines.back().id;
    client.chat_sync_tick = std::max<uint32_t>(1, tick_);
    send(client.endpoint, sync);
}

void GameServer::chat_depart(Client& client, double now) {
    if (client.chat_present) {
        chat_->depart(client.name, now);
        client.chat_present = false;
    }
    group_depart(client);
}

void GameServer::drop_silent(double now) {
    for (Client& client : clients_) {
        if (now - client.last_heard > config_.client_timeout) {
            sync_client_ammo(client, true);
        }
    }
    std::erase_if(clients_, [&](const Client& client) {
        const bool silent = now - client.last_heard > config_.client_timeout;
        if (silent) {
            say(std::format("{} (entity {}) timed out", client.name, client.entity));
            if (client.chat_present) chat_->depart(client.name, now);
            if (client.group_present) groups_->absent(client.name, group_where());
            report_left_match(client);
            retire_ambushes(client);
            city_battle_departed(client);
            save({&client, 1});
        }
        return silent;
    });
}

} // namespace swbfo::core
