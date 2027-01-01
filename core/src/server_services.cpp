// A hub's service points on the server: trainers (who teach a profession's
// milestones), the bank (credits and spare items, safe from death), clinics
// (who patch you up for a fee) and cloning terminals (where your clone is kept).
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <sstream>

#include "swbfo/core/fall_damage.h"
#include "swbfo/core/roulette.h"
#include "swbfo/core/server.h"
#include "swbfo/core/slots.h"

namespace swbfo::core {

namespace {

// Keeps a screenshot (a bug report's, or one for the website, or its note) as
// `dir`/`name`, unless the folder would then hold more than `total` bytes
// (counted once a process, then kept up to date): every planet's and battle's
// server in the process shares each folder's count.
bool keep_shot(const std::string& dir, const std::string& name, const std::vector<uint8_t>& bytes, uint64_t total) {
    static std::mutex mutex;
    static std::map<std::string, uint64_t> counted;
    std::lock_guard lock(mutex);
    std::error_code error;
    std::filesystem::create_directories(dir, error);
    if (error) return false;
    auto at = counted.find(dir);
    if (at == counted.end()) {
        at = counted.emplace(dir, 0).first;
        for (const auto& entry : std::filesystem::directory_iterator(dir, error)) {
            if (entry.is_regular_file(error)) at->second += entry.file_size(error);
        }
    }
    uint64_t* used = &at->second;
    if (*used + bytes.size() > total) return false;
    std::ofstream out(std::filesystem::path(dir) / name, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    if (!out) return false;
    *used += bytes.size();
    return true;
}

constexpr int64_t clinic_fee = 25;
constexpr int64_t travel_fare = 100;  // a shuttle ticket to another of the planet's towns (Stage 13)

// A bank item's fields on a line each, tab-separated (backslash escapes tab, newline and itself).
std::string escape(const std::string& text) {
    std::string out;
    for (const char c : text) {
        if (c == '\\') out += "\\\\";
        else if (c == '\t') out += "\\t";
        else if (c == '\n') out += "\\n";
        else out += c;
    }
    return out;
}

std::string unescape(const std::string& text) {
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\\' && i + 1 < text.size()) {
            ++i;
            out += text[i] == 't' ? '\t' : text[i] == 'n' ? '\n' : text[i];
        } else {
            out += text[i];
        }
    }
    return out;
}

std::vector<std::string> split_tabs(const std::string& line) {
    std::vector<std::string> out;
    std::string field;
    for (size_t i = 0; i < line.size(); ++i) {
        if (line[i] == '\\' && i + 1 < line.size()) {
            field += line[i];
            field += line[++i];
        } else if (line[i] == '\t') {
            out.push_back(unescape(field));
            field.clear();
        } else {
            field += line[i];
        }
    }
    out.push_back(unescape(field));
    return out;
}

bool equipped_anywhere(const std::vector<CharacterLoadout>& loadouts, uint64_t item_id) {
    for (const CharacterLoadout& cl : loadouts) {
        if (cl.primary_id == item_id || cl.sidearm_id == item_id || cl.secondary_id == item_id) return true;
        for (const auto& [slot, id] : cl.gear_ids) {
            if (id == item_id) return true;
        }
        for (const auto& [slot, id] : cl.appearance_ids) {
            if (id == item_id) return true;
        }
    }
    return false;
}

} // namespace

const net::Vendor* GameServer::service_near(const Client& client, const std::string& kind,
                                            const std::string& detail) const {
    for (const net::Vendor& v : vendors_) {
        if (v.kind != kind) continue;
        if (barred_from(client, v)) continue;  // (a city's militia's ban, H8d)
        if (!detail.empty()) {
            // `detail` is one of a comma-separated list.
            const std::string list = "," + v.detail + ",";
            if (list.find("," + detail + ",") == std::string::npos) continue;
        }
        const Vec3 d = client.state.position - v.position;
        if (std::hypot(d.x, d.z) <= v.radius + 1.5) return &v;
    }
    return nullptr;
}

namespace {

std::vector<std::string> split_commas(const std::string& text) {
    std::vector<std::string> out;
    std::string item;
    for (const char c : text) {
        if (c == ',') {
            if (!item.empty()) out.push_back(std::move(item));
            item.clear();
        } else {
            item += c;
        }
    }
    if (!item.empty()) out.push_back(std::move(item));
    return out;
}

std::string join_commas(const std::vector<std::string>& items) {
    std::string out;
    for (const std::string& item : items) {
        if (!out.empty()) out += ',';
        out += item;
    }
    return out;
}

int clamp_level(const std::string& text) {
    return text.empty() ? 0 : std::clamp(std::atoi(text.c_str()), 0, profession_max_level);
}

// Perks since replaced (aim speed: 2026-11-27; speeders: 2026-12-05; wrist rocket: 2026-12-07;
// taming: 2026-12-23) are their replacements, learned and paid for.
std::string current_perk_id(std::string id) {
    if (id == "rifles_quick_scope") return std::string("rifles_high_velocity");
    if (id == "carbines_sprint_ready") return std::string("carbines_burst_control");
    // (Speeders went to the Shipwright, 2026-12-05: its 65B is Field Kits.)
    if (id == "de_perk_speeders") return std::string("de_perk_field_kits");
    // (Wrist rockets became quartermaster weapons, 2026-12-07: its 25B is Marked for Death.)
    if (id == "bh_perk_wrist_rocket") return std::string("bh_perk_marked_for_death");
    // (Taming went, admin request 241: Beast Tamer is Imprinting, Steady Hand
    // Hardy Stock; Beast Master keeps its id, hatching now.)
    if (id == "ch_perk_tamer") return std::string("ch_perk_imprint");
    if (id == "ch_perk_steady") return std::string("ch_perk_hardy");
    return id;
}

// One play on a gambling game's lifetime record (gamble_record.h, the
// "slots_lifetime" or "roulette_lifetime" extra): added to the record as the
// store holds it, and saved. Not to the copy the server read when they
// joined, which can be behind the store. A join whose inventory load failed
// part way (logged as "inventory load error") went on without reading it,
// and an admin's account may have the character in on a second server
// before its first session has gone. A play added to such a copy wrote a
// smaller record over the stored one, and the history behind it was lost
// (admin report 384).
GambleRecord add_gamble_play(CharacterStore& store, PersistentId character, const std::string& key, int64_t stake,
                             int64_t payout) {
    GambleRecord record = parse_gamble_record(store.get_extra(character, key));
    record.add(stake, payout);
    store.set_extra(character, key, gamble_record_text(record));
    return record;
}

} // namespace

// Bug report 192: a saved character's professions with the perks they've
// learned. The store's professions keep only experience (a SQLite store's
// table has no more); the perks are kept apart, in its extras ("perks:<id>",
// as load_services_data reads them), and without them a licence perk (a
// Doctor's level-1 one, say) wasn't known for anyone not on here: a queued
// battle's experience for a licensed profession was dropped, and the battle
// lost its perks' switches once it showed them their saved progress.
std::vector<ProfessionProgress> GameServer::stored_professions(uint64_t character) const {
    if (store_ == nullptr || character == 0) return {};
    std::vector<ProfessionProgress> progress = store_->list_professions(character);
    if (config_.professions == nullptr) return progress;
    for (const ProfessionDef& def : config_.professions->all()) {
        if (!def.chooses()) continue;
        const std::string perks = store_->get_extra(character, "perks:" + def.id);
        if (perks.empty()) continue;  // (none learned; or a store that keeps them with the experience)
        ProfessionProgress& p = progress_for(progress, def.id);
        p.perks.clear();
        for (std::string& id : split_commas(perks)) {
            id = current_perk_id(std::move(id));
            const ProfessionDef* owner = nullptr;
            if (config_.professions->find_perk(id, &owner) && owner == &def) p.perks.push_back(std::move(id));
        }
    }
    return progress;
}

// What a character has with the services: what they've learned from
// trainers, the bank, where their clone is kept.
void GameServer::load_services_data(Client& client) {
    if (store_ == nullptr || client.character == 0) return;
    if (config_.professions != nullptr) {
        int64_t refund = 0;
        for (const ProfessionDef& def : config_.professions->all()) {
            const std::string trained = store_->get_extra(client.character, "trained:" + def.id);
            const std::string paid = store_->get_extra(client.character, "paid:" + def.id);
            const std::string perks = store_->get_extra(client.character, "perks:" + def.id);
            const std::string paid_perks = store_->get_extra(client.character, "paid_perks:" + def.id);
            if (trained.empty() && paid.empty() && perks.empty() && paid_perks.empty()) continue;
            // Learned before it had any experience: it may have no row yet.
            ProfessionProgress& p = progress_for(client.professions, def.id);
            p.trained = clamp_level(trained);
            p.paid = paid.empty() ? p.trained : clamp_level(paid);
            p.perks.clear();
            p.paid_perks.clear();
            // (Perks since replaced: their replacements, learned and paid for.)
            const auto renamed = [](std::string id) { return current_perk_id(std::move(id)); };
            for (std::string& id : split_commas(perks)) {
                id = renamed(std::move(id));
                const ProfessionDef* owner = nullptr;
                if (config_.professions->find_perk(id, &owner) && owner == &def) p.perks.push_back(std::move(id));
            }
            for (std::string& id : split_commas(paid_perks)) {
                id = renamed(std::move(id));
                const ProfessionDef* owner = nullptr;
                if (config_.professions->find_perk(id, &owner) && owner == &def) p.paid_perks.push_back(std::move(id));
            }
            if (def.chooses() && p.trained > 0) {
                // An old save's milestones, from before perks (docs/PERKS.md):
                // what they cost is refunded, and they're gone. A licence
                // milestone becomes the licence perk (its first A), free.
                for (const int level : {1, 25, 50, 75, 100}) {
                    if (level <= p.trained) refund += perk_cost(level);
                }
                if (def.first_perk_level == 1 && p.perks.empty()) {
                    for (const ProfessionPerkDef& perk : def.perks) {
                        if (perk.level == 1 && perk.choice == 'A') {
                            p.perks.push_back(perk.id);
                            p.paid_perks.push_back(perk.id);
                            store_->set_extra(client.character, "perks:" + def.id, perk.id);
                            store_->set_extra(client.character, "paid_perks:" + def.id, perk.id);
                        }
                    }
                }
                p.trained = 0;
                p.paid = 0;
                store_->set_extra(client.character, "trained:" + def.id, "0");
                store_->set_extra(client.character, "paid:" + def.id, "0");
            }
        }
        if (refund > 0) {
            client.credits += refund;
            store_->update_economy(client.character, client.credits, client.faction_points, client.experience,
                                   int(client.loadout));
            say(std::format("{}: {} Cr refunded for milestones (now perks)", client.name, refund));
        }
    }
    // Their records at the slot machines and the wheels (bug report 196),
    // shown on those screens from the first sync.
    // (gamble_record.h: kept whole here, the net's peak and trough with them,
    // for the website's leaderboards, bug report 236.)
    client.slots_record = parse_gamble_record(store_->get_extra(client.character, "slots_lifetime"));
    client.slot_spin.lifetime_pulls = client.slots_record.plays;
    client.slot_spin.lifetime_staked = client.slots_record.staked;
    client.slot_spin.lifetime_paid = client.slots_record.paid;
    client.roulette_record = parse_gamble_record(store_->get_extra(client.character, "roulette_lifetime"));
    client.roulette_spin.lifetime_spins = client.roulette_record.plays;
    client.roulette_spin.lifetime_staked = client.roulette_record.staked;
    client.roulette_spin.lifetime_paid = client.roulette_record.paid;
    client.bank_credits = std::atoll(store_->get_extra(client.character, "bank_credits").c_str());
    client.bank_items.clear();
    client.next_bank_id = 1;
    std::istringstream lines(store_->get_extra(client.character, "bank_items"));
    std::string line;
    while (std::getline(lines, line)) {
        const std::vector<std::string> f = split_tabs(line);
        if (f.size() < 5) continue;
        ItemInstance item;
        item.id = std::strtoull(f[0].c_str(), nullptr, 10);
        item.owner_id = client.character;
        item.def_id = f[1];
        item.grade = saved_grade(f[2]);
        item.custom_name = f[3];
        item.color_json = f[4];
        if (f.size() > 5) item.mark = clamp_mark(std::atoi(f[5].c_str()));
        client.next_bank_id = std::max(client.next_bank_id, item.id + 1);
        client.bank_items.push_back(std::move(item));
    }
    // Where their clone is kept: "x z planet". Only on its own planet: a
    // clone kept in Mos Eisley, dying on Naboo, was cloned at Mos Eisley's
    // spot on Naboo's map, out in the wilds (there, the nearest facility
    // clones them). One kept before planets were saved with it counts only
    // where this world has a cloning facility.
    const std::string bound = store_->get_extra(client.character, "bound");
    if (!bound.empty()) {
        std::istringstream fields(bound);
        double x = 0, z = 0;
        std::string planet;
        if (fields >> x >> z) {
            std::getline(fields >> std::ws, planet);
            const Vec3 at{x, 0, z};
            bool here = true;
            if (!planet.empty()) {
                here = config_.planet.empty() || normalize_planet(planet) == normalize_planet(config_.planet);
            } else if (!cloning_facilities_.empty() || cloning_facility_) {
                here = cloning_facility_ && std::hypot(cloning_facility_->x - x, cloning_facility_->z - z) < 60;
                for (const auto& [name, where] : cloning_facilities_) {
                    here = here || std::hypot(where.x - x, where.z - z) < 60;
                }
            }
            if (here) client.bound = at;
        }
    }
    // The rescue beacon's starport (admin report 275): Mos Eisley's unless bound elsewhere.
    client.beacon = decode_beacon_bind(store_->get_extra(client.character, beacon_bind_extra));
}

void GameServer::save_training(Client& client, const std::string& profession) {
    if (store_ == nullptr || client.character == 0) return;
    const ProfessionProgress* p = find_progress(client.professions, profession);
    if (p == nullptr) return;
    try {
        store_->set_extra(client.character, "trained:" + profession, std::to_string(p->trained));
        store_->set_extra(client.character, "paid:" + profession, std::to_string(p->paid));
        store_->set_extra(client.character, "perks:" + profession, join_commas(p->perks));
        store_->set_extra(client.character, "paid_perks:" + profession, join_commas(p->paid_perks));
    } catch (const std::exception& error) {
        say(std::format("training save error for {}: {}", client.name, error.what()));
    }
}

void GameServer::training_changed(Client& client) {
    ++client.profession_rev;
    client.professions_dirty = true;
    rebuild_client_loadouts(client);
    ++client.inventory_rev;
    client.last_sync_tick = 0;
    client.stats = stats_for(loadout_of(client), client.species, config_.base_stats);
    client.health = std::min(client.health, client.stats.max_health);
    client.shield = std::min(client.shield, client.stats.shield_capacity);
    refresh_abilities(client);
}

bool GameServer::require_licence(Client& client, const std::string& profession) {
    // Without a character store (a match, a test) nothing is learned to check.
    if (config_.professions == nullptr || store_ == nullptr || client.character == 0 ||
        licensed(*config_.professions, client.professions, profession)) {
        return true;
    }
    const ProfessionDef* def = config_.professions->find(profession);
    notify(client.entity, std::format("Learn {} from a trainer first.", def ? def->name : profession));
    return false;
}

void GameServer::save_bank(Client& client) {
    if (store_ == nullptr || client.character == 0) return;
    std::string text;
    for (const ItemInstance& item : client.bank_items) {
        text += std::format("{}\t{}\t{}\t{}\t{}\t{}\n", item.id, escape(item.def_id), int(item.grade),
                            escape(item.custom_name), escape(item.color_json), item.mark);
    }
    try {
        store_->set_extra(client.character, "bank_credits", std::to_string(client.bank_credits));
        store_->set_extra(client.character, "bank_items", text);
    } catch (const std::exception& error) {
        say(std::format("bank save error for {}: {}", client.name, error.what()));
    }
    ++client.inventory_rev;
    client.last_sync_tick = 0;
}

Vec3 GameServer::travel_set_down(const net::Vendor& to, const MoveParams& move, uint32_t slot) const {
    // Beside its stop: a shuttleport structure's (a town's or a city's) has
    // its terminal in its middle, on its landing pad, walled round in
    // Galaxies' models: off the pad, at its Arrival.
    Vec3 stop = to.position;
    if (config_.structures && to.kind == "travel") {
        for (const PlacedStructure& s : structures_) {
            const StructureType& t = config_.structures->types()[size_t(s.type)];
            if (t.function != "shuttleport" || !t.arrival) continue;
            const Vec3 terminal = civic_spot(t, s).first;
            if (std::hypot(terminal.x - stop.x, terminal.z - stop.z) > 0.5) continue;
            stop = place_point(s.placement, *t.arrival);
            stop.y = s.placement.position.y;
            break;
        }
    }
    // Spread out a little, on the same floor and in the same room. A
    // starport's stop is indoors (a side room's terminal): a spot through its
    // wall stood arrivals on the terrain under the building, below its floor.
    return set_down_spot(world_, move, stop, slot);
}

void GameServer::handle_service_request(Client& client, const net::ServiceRequest& req) {
    if (conquest_ || store_ == nullptr || client.character == 0 || client.life != Life::alive) return;
    if (req.action >= net::ServiceRequest::pvp_flag && req.action <= net::ServiceRequest::battle_side) {
        pvp_service(client, req);  // docs/CITY_BATTLES.md
        return;
    }
    // A city battle's area: its services are closed while it's on (its
    // terminals and people are gone). A lift, a ship loadout and leaving
    // a match aren't a service of the town's, and getting up from a Sabacc
    // table (or no longer waiting at one) never waits for the battle.
    if (war_zone(client.state.position) && req.action != net::ServiceRequest::lift &&
        req.action != net::ServiceRequest::leave_match && req.action != net::ServiceRequest::save_ship_loadout &&
        req.action != net::ServiceRequest::summon_ship && req.action != net::ServiceRequest::sabacc_leave &&
        req.action != net::ServiceRequest::sabacc_cancel && req.action != net::ServiceRequest::beacon_bind) {
        notify(client.entity, "The town's services are closed during the battle.");
        return;
    }
    if (req.action >= net::ServiceRequest::sabacc_open && req.action <= net::ServiceRequest::sabacc_leave) {
        handle_sabacc_request(client, req);
        return;
    }
    if (req.action == net::ServiceRequest::arcade_open || req.action == net::ServiceRequest::arcade_play) {
        handle_arcade_request(client, req);
        return;
    }
    const auto save_economy_now = [&] {
        store_->update_economy(client.character, client.credits, client.faction_points, client.experience,
                               int(client.loadout));
    };
    // A "gambling" service in reach whose name says which game it plays
    // ("Slot Machine", "Roulette Wheel"); null if none.
    const auto gambling_near = [&](const std::string& game) -> const net::Vendor* {
        const auto it = std::find_if(vendors_.begin(), vendors_.end(), [&](const net::Vendor& v) {
            if (v.kind != "gambling" || v.name.find(game) == std::string::npos) return false;
            if (barred_from(client, v)) return false;
            const Vec3 d = client.state.position - v.position;
            return std::hypot(d.x, d.z) <= v.radius + 1.5;
        });
        return it == vendors_.end() ? nullptr : &*it;
    };
    switch (req.action) {
    case net::ServiceRequest::learn_perk:
    case net::ServiceRequest::forget: {
        // A trainer teaches and takes back their own professions' perks (docs/PERKS.md).
        const ProfessionBook* book = config_.professions;
        if (book == nullptr) return;
        const ProfessionDef* def = nullptr;
        if (book->find_perk(req.id, &def) == nullptr) def = book->find(req.id);
        if (def == nullptr || !def->available || service_near(client, "trainer", def->id) == nullptr) {
            notify(client.entity, "There's no one here to teach that.");
            return;
        }
        if (!profession_open(client, def->id)) {
            const QuestDef* opens = quest_book_ != nullptr ? quest_book_->find(def->unlock) : nullptr;
            notify(client.entity, std::format("{} isn't open to you yet{}.", def->name,
                                              opens != nullptr ? ": " + opens->title + " opens it" : ""));
            return;
        }
        const TrainResult result = req.action == net::ServiceRequest::learn_perk
                                       ? learn_perk(*book, client.professions, req.id, client.credits)
                                       : forget(*book, client.professions, req.id);
        notify(client.entity, result.message);
        if (!result.ok) return;
        if (result.cost > 0) {
            client.credits -= result.cost;
            save_economy_now();
        }
        save_training(client, def->id);
        training_changed(client);
        if (req.action != net::ServiceRequest::forget) quest_event(client, "learn", def->id + "," + req.id);
        return;
    }
    case net::ServiceRequest::bank_deposit_credits:
    case net::ServiceRequest::bank_withdraw_credits: {
        if (service_near(client, "bank") == nullptr || req.amount <= 0) return;
        const bool deposit = req.action == net::ServiceRequest::bank_deposit_credits;
        int64_t& from = deposit ? client.credits : client.bank_credits;
        int64_t& to = deposit ? client.bank_credits : client.credits;
        const int64_t moved = std::min(req.amount, from);
        if (moved <= 0) return;
        from -= moved;
        to += moved;
        save_economy_now();
        save_bank(client);
        notify(client.entity, std::format("{} {} Cr", deposit ? "Deposited" : "Withdrew", moved));
        quest_event(client, "bank", deposit ? "credits,deposit" : "credits,withdraw");
        return;
    }
    case net::ServiceRequest::bank_deposit_item: {
        if (service_near(client, "bank") == nullptr || config_.catalog == nullptr) return;
        const auto it = std::find_if(client.items.begin(), client.items.end(),
                                     [&](const ItemInstance& i) { return i.id == req.item_id; });
        if (it == client.items.end()) return;
        const ItemDef* def = config_.catalog->find(it->def_id);
        if (def == nullptr || def->kind == ItemKind::quest) return;
        if (def->id == rescue_beacon_item) {
            notify(client.entity, "Your rescue beacon stays with you.");
            return;
        }
        if (equipped_anywhere(client.char_loadouts, it->id) || item_in_ship_loadouts(client.ship_loadouts, it->id)) {
            notify(client.entity, "Unequip that before banking it.");
            return;
        }
        if (client.bank_items.size() >= 500) {
            notify(client.entity, "Your bank is full.");
            return;
        }
        ItemInstance banked = *it;
        banked.id = client.next_bank_id++;
        if (!store_->remove_item(it->id)) return;
        client.bank_items.push_back(std::move(banked));
        client.items = store_->list_items(client.character);
        ++client.inventory_rev;
        save_bank(client);
        notify(client.entity, "Banked " + item_name(def->id));
        quest_event(client, "bank", "item,deposit");
        return;
    }
    case net::ServiceRequest::bank_withdraw_item: {
        if (service_near(client, "bank") == nullptr) return;
        const auto it = std::find_if(client.bank_items.begin(), client.bank_items.end(),
                                     [&](const ItemInstance& i) { return i.id == req.item_id; });
        if (it == client.bank_items.end()) return;
        store_->grant_item({0, client.character, it->def_id, it->grade, it->custom_name, it->color_json, 1, it->mark});
        const std::string name = item_name(it->def_id);
        client.bank_items.erase(it);
        client.items = store_->list_items(client.character);
        ++client.inventory_rev;
        save_bank(client);
        notify(client.entity, "Took " + name + " from the bank");
        return;
    }
    case net::ServiceRequest::heal: {
        if (service_near(client, "clinic") == nullptr) return;
        if (client.health >= client.stats.max_health && client.shield >= client.stats.shield_capacity) {
            notify(client.entity, "You don't need patching up.");
            return;
        }
        if (client.credits < clinic_fee) {
            notify(client.entity, std::format("{} Cr for a patch-up.", clinic_fee));
            return;
        }
        client.credits -= clinic_fee;
        save_economy_now();
        client.health = client.stats.max_health;
        client.shield = client.stats.shield_capacity;
        notify(client.entity, std::format("Patched up (-{} Cr)", clinic_fee));
        quest_event(client, "heal");
        return;
    }
    case net::ServiceRequest::bind: {
        const net::Vendor* terminal = service_near(client, "cloning");
        if (terminal == nullptr) return;
        client.bound = terminal->position;
        store_->set_extra(client.character, "bound",
                          std::format("{} {} {}", terminal->position.x, terminal->position.z, config_.planet));
        notify(client.entity, "Your clone is kept here now: " + terminal->name);
        quest_event(client, "bind");
        return;
    }
    case net::ServiceRequest::beacon_bind:
        bind_rescue_beacon(client);
        return;
    case net::ServiceRequest::travel: {
        // A shuttle (or starport transport) to another of the planet's travel
        // points; from a starport, to another planet's (Stage 13).
        const net::Vendor* from = service_near(client, "travel");
        if (from == nullptr) from = service_near(client, "starport");
        // T9: a zone's own flights (the Quarantine Zone's Rodian Smugglers), only
        // among themselves: Detail = "<fare>|<quest id>", the quest (a camp's
        // collection slot) done once the camp's been found on foot.
        if (from == nullptr) from = service_near(client, "camp_travel");
        if (from == nullptr) return;
        const bool camp_flight = from->kind == "camp_travel";
        const auto offworld = std::find_if(vendors_.begin(), vendors_.end(), [&](const net::Vendor& v) {
            return v.kind == "travel_offworld" && v.name == req.id;
        });
        if (offworld != vendors_.end()) {
            if (from->kind != "starport") {
                notify(client.entity, "Ships to other planets leave from a starport.");
                return;
            }
            if (client.state.vehicle >= 0) {
                notify(client.entity, "Put your vehicle away before boarding.");
                return;
            }
            const size_t bar = offworld->detail.find('|');
            // (A Traveller's Cloak rides free: docs/TAILORING.md.)
            const int64_t fare = wears_garb(client, "travellers_cloak") ? 0
                                 : bar == std::string::npos               ? 1000
                                                                          : std::atoll(offworld->detail.c_str() + bar + 1);
            if (client.credits < fare) {
                notify(client.entity, std::format("A ticket to {} is {} Cr.", offworld->name, fare));
                return;
            }
            if (!on_offworld_travel) {
                notify(client.entity, "No ships are flying there.");
                return;
            }
            client.credits -= fare;
            save_economy_now();
            quest_event(client, "travel", "starport,offworld," + offworld->name);
            say(std::format("{} bought passage from {} to {} ({} Cr)", client.name, from->name, offworld->name, fare));
            on_offworld_travel(client.entity, offworld->name);
            return;
        }
        const auto to = std::find_if(vendors_.begin(), vendors_.end(), [&](const net::Vendor& v) {
            const bool kind = camp_flight ? v.kind == "camp_travel" : (v.kind == "travel" || v.kind == "starport");
            return kind && v.name == req.id;
        });
        if (to == vendors_.end() || to->name == from->name) {
            notify(client.entity, "No shuttle goes there from here.");
            return;
        }
        if (client.state.vehicle >= 0) {
            notify(client.entity, "Put your vehicle away before boarding.");
            return;
        }
        // A city's shuttleport adds its travel fee, for its treasury (H8c).
        const bool civic_port = !camp_flight && size_t(from - vendors_.data()) >= town_vendors_;
        const City* port_city = civic_port ? city_at(from->position) : nullptr;
        const int64_t fee = port_city == nullptr || city_perk_met(client, *port_city, port_city->perk_travel)
                                ? 0
                                : std::max(0, port_city->travel_fee);  // (H12: its mayor's perk waives it)
        // (A Traveller's Cloak's ticket is free; a player city's own fee isn't.)
        int64_t fare = (wears_garb(client, "travellers_cloak") ? 0 : travel_fare) + fee;
        if (camp_flight) {
            const size_t bar = to->detail.find('|');
            fare = wears_garb(client, "travellers_cloak") ? 0 : std::max<int64_t>(0, std::atoll(to->detail.c_str()));
            const std::string found = bar == std::string::npos ? std::string() : to->detail.substr(bar + 1);
            if (!found.empty()) {
                const auto p = std::find_if(client.quests.begin(), client.quests.end(),
                                            [&](const QuestProgress& q) { return q.id == found; });
                if (p == client.quests.end() || !p->done) {
                    notify(client.entity, std::format("Nobody flies you to {} until you've found it on foot.", to->name));
                    return;
                }
            }
        }
        if (client.credits < fare) {
            notify(client.entity, std::format("A ticket to {} is {} Cr.", to->name, fare));
            return;
        }
        client.credits -= fare;
        save_economy_now();
        if (fee > 0) city_income(from->position, fee, "travel_fee", client.name);
        client.state.position = travel_set_down(*to, client.stats.move, client.entity > 0 ? client.entity - 1 : 0);
        // (weapons and all as they were)
        client.state.velocity = {};
        client.history.clear();
        ++client.spawn_count;  // clients jump there rather than glide
        client.extract_started = -1.0;
        client.switching_to = -1;
        notify(client.entity, std::format("Arrived at {} ({} Cr)", to->name, fare));
        quest_event(client, "travel", "shuttle," + to->name);
        say(std::format("{} travelled from {} to {}", client.name, from->name, to->name));
        return;
    }
    case net::ServiceRequest::slot_spin: {
        // A Lugjack (slots.h): a "gambling" service that's a slot machine.
        const net::Vendor* machine = gambling_near("Slot");
        if (machine == nullptr) {
            notify(client.entity, "You are too far from the machine to play.");
            return;
        }
        if (!is_slot_bet(req.amount) || now_ < client.next_slot_spin) return;  // (the reels still turning)
        if (client.credits < req.amount) {
            notify(client.entity, std::format("You need {} Cr on you to bet that.", req.amount));
            return;
        }
        std::uniform_int_distribution<int> stop(0, slot_reel_stops - 1);
        SlotReels reels{};
        for (SlotSymbol& symbol : reels) symbol = slot_symbol_at(stop(slot_rng_));
        const int64_t payout = req.amount * slot_payout(reels);
        client.credits += payout - req.amount;
        save_economy_now();
        client.next_slot_spin = now_ + slot_spin_interval;
        net::SlotSpin& spin = client.slot_spin;
        ++spin.serial;
        for (size_t i = 0; i < reels.size(); ++i) spin.reels[i] = uint8_t(reels[i]);
        spin.bet = req.amount;
        spin.payout = payout;
        // The character's lifetime record (bug reports 196 and 236), kept as
        // it goes: the stored one, this pull added (admin report 384).
        client.slots_record = add_gamble_play(*store_, client.character, "slots_lifetime", req.amount, payout);
        spin.lifetime_pulls = client.slots_record.plays;
        spin.lifetime_staked = client.slots_record.staked;
        spin.lifetime_paid = client.slots_record.paid;
        ++client.inventory_rev;  // (the result goes in InventorySync)
        client.last_sync_tick = 0;
        if (payout >= req.amount * 100) {
            say(std::format("{} hit {}x on {} ({} Cr)", client.name, payout / req.amount, machine->name, payout));
        }
        // Standing with the machine's town, a point a pull.
        if (const TownArea* town = town_at(machine->position)) {
            earn_town_reputation(client, *town, slot_pull_reputation, true);
        }
        quest_event(client, "gamble", "slots");
        return;
    }
    case net::ServiceRequest::roulette_spin: {
        // A Jubilee Wheel (roulette.h): one bet a spin, `amount` on the spot `id`.
        const net::Vendor* wheel = gambling_near("Roulette");
        if (wheel == nullptr) {
            notify(client.entity, "You are too far from the wheel to bet.");
            return;
        }
        if (!is_roulette_spot(req.id) || !is_roulette_stake(req.amount) || now_ < client.next_roulette_spin) {
            return;  // (not a bet the wheel takes, or the ball still rolling)
        }
        if (client.credits < req.amount) {
            notify(client.entity, std::format("You need {} Cr on you to bet that.", req.amount));
            return;
        }
        const int pocket = std::uniform_int_distribution<int>(0, roulette_pockets - 1)(slot_rng_);
        const int64_t payout = roulette_return(req.id, pocket, req.amount);
        client.credits += payout - req.amount;
        save_economy_now();
        client.next_roulette_spin = now_ + roulette_spin_interval;
        net::RouletteSpin& spin = client.roulette_spin;
        ++spin.serial;
        spin.pocket = uint8_t(pocket);
        spin.spot = req.id;
        spin.stake = req.amount;
        spin.payout = payout;
        // (The lifetime record, as at the Lugjack: the stored one, this spin added.)
        client.roulette_record = add_gamble_play(*store_, client.character, "roulette_lifetime", req.amount, payout);
        spin.lifetime_spins = client.roulette_record.plays;
        spin.lifetime_staked = client.roulette_record.staked;
        spin.lifetime_paid = client.roulette_record.paid;
        ++client.inventory_rev;  // (the result goes in InventorySync)
        client.last_sync_tick = 0;
        // Standing with the wheel's town, a point a spin (as at the Lugjack).
        if (const TownArea* town = town_at(wheel->position)) {
            earn_town_reputation(client, *town, roulette_spin_reputation, true);
        }
        quest_event(client, "gamble", "roulette");
        return;
    }
    case net::ServiceRequest::donate_faction_points: {
        // Faction Points given to the quartermaster you stand at, in hundreds,
        // for as much standing: a war faction's with its side (and half that
        // off its enemy's, as any standing earned with a side), a city's (or a
        // guild faction's) with its town. Only what reaches the cap is taken.
        if (req.amount < net::fp_donation_step || req.amount % net::fp_donation_step != 0) return;
        const net::Quartermaster* qm = nullptr;
        for (const net::Quartermaster& q : quartermasters_) {
            const Vec3 d = client.state.position - q.position;
            if (std::hypot(d.x, d.z) > q.radius + 1.5) continue;
            if (!q.town.empty() || normalize_faction(q.faction) != "neutral") {
                qm = &q;
                break;
            }
        }
        if (qm == nullptr) {
            notify(client.entity, "Stand at a faction or city quartermaster to give Faction Points.");
            return;
        }
        const bool city = !qm->town.empty();
        const std::string key = city ? town_reputation_key(qm->town) : normalize_faction(qm->faction);
        std::string name = city ? (qm->town_name.empty() ? qm->name : qm->town_name) : key;
        if (!city && !name.empty()) name[0] = char(std::toupper(static_cast<unsigned char>(name[0])));
        const auto it = client.reputation.find(key);
        const int64_t standing = it == client.reputation.end() ? 0 : it->second;
        const int64_t gained = clamp_reputation(standing + req.amount) - standing;
        if (gained <= 0) {
            notify(client.entity, std::format("Your standing with {} is as high as it goes.", name));
            return;
        }
        const int64_t cost = (gained + net::fp_donation_step - 1) / net::fp_donation_step * net::fp_donation_step;
        if (client.faction_points < cost) {
            notify(client.entity, std::format("You have only {} FP.", client.faction_points));
            return;
        }
        client.faction_points -= cost;
        save_economy_now();
        if (!city) {
            if (const std::string enemy = opposing_faction(key); !enemy.empty()) {
                client.reputation[enemy] = clamp_reputation(client.reputation[enemy] - gained / 2);
            }
        }
        notify(client.entity, std::format("Gave {} FP to {}", cost, qm->name));
        earn_reputation(client, key, name, gained);  // (saves the standing, and says it)
        return;
    }
    default:
        return;
    }
}

std::optional<Vec3> GameServer::starport_arrival(const std::string& name, uint32_t slot) const {
    for (const net::Vendor& v : vendors_) {
        if (v.kind == "starport" && v.name == name) return travel_set_down(v, config_.base_stats.move, slot);
    }
    return std::nullopt;
}

// The rescue beacon (persistence.h): to its bound starport (admin report 275:
// Mos Eisley's until its owner binds it elsewhere), set down as a shuttle's
// passengers are; on another planet, the galaxy flies them there. Again only
// after rescue_beacon_cooldown, kept with the character. Death is the clone
// bay's business still (clone_bay).
void GameServer::use_rescue_beacon(Client& client) {
    if (conquest_ || client.life != Life::alive || store_ == nullptr || client.character == 0) return;
    if (client.state.vehicle >= 0) {
        notify(client.entity, "Leave your vehicle before calling for rescue.");
        return;
    }
    const int64_t now =
        std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    const int64_t ready = std::atoll(store_->get_extra(client.character, "rescue_beacon_ready").c_str());
    if (now < ready) {
        const int64_t left = ready - now;
        notify(client.entity, std::format("Your rescue beacon is recharging: {}:{:02} left.", left / 60, left % 60));
        return;
    }
    const BeaconBind& to = client.beacon;
    const auto recharge = [&] {
        store_->set_extra(client.character, "rescue_beacon_ready", std::to_string(now + rescue_beacon_cooldown));
    };
    // (A world with no planets, a lone hub's: its own starports.)
    const bool here = !config_.instance && (config_.planet.empty() ||
                                            normalize_planet(to.planet) == normalize_planet(config_.planet));
    if (here) {
        const std::optional<Vec3> spot = starport_arrival(to.starport, client.entity > 0 ? client.entity - 1 : 0);
        if (!spot) {
            notify(client.entity, std::format("No ship answers your beacon here: {} can't be reached.", to.starport));
            return;
        }
        client.state.position = *spot;
        client.state.velocity = {};
        client.history.clear();
        ++client.spawn_count;  // clients jump there rather than glide
        client.extract_started = -1.0;
        client.switching_to = -1;
        recharge();
        notify(client.entity, std::format("Your rescue beacon brought you to {}.", to.starport));
        say(std::format("{} used a rescue beacon to {}", client.name, to.starport));
        return;
    }
    if (!on_beacon_travel || !on_beacon_travel(client.entity, to.planet, to.starport)) {
        notify(client.entity, std::format("No ship answers your beacon here: {} can't be reached.", to.starport));
        return;
    }
    client.extract_started = -1.0;
    client.switching_to = -1;
    recharge();
    notify(client.entity, std::format("Your rescue beacon is taking you to {}, {}.", to.starport, to.planet));
    say(std::format("{} used a rescue beacon to {} ({})", client.name, to.starport, to.planet));
}

// Bind Here (admin report 275): only in a starport (its building's ground,
// StarportArea), which the server works out, never the client.
void GameServer::bind_rescue_beacon(Client& client) {
    if (store_ == nullptr || client.character == 0) return;
    const StarportArea* port = config_.instance ? nullptr : starport_area_at(starports_, client.state.position);
    if (port == nullptr) {
        notify(client.entity, "Stand in a starport to bind your rescue beacon there.");
        return;
    }
    const BeaconBind bind{config_.planet.empty() ? std::string(beacon_default_planet) : config_.planet, port->name};
    if (normalize_planet(client.beacon.planet) == normalize_planet(bind.planet) && client.beacon.starport == bind.starport) {
        notify(client.entity, std::format("Your rescue beacon is already bound to {}.", bind.starport));
        return;
    }
    client.beacon = bind;
    store_->set_extra(client.character, beacon_bind_extra, encode_beacon_bind(bind));
    ++client.inventory_rev;  // (the bind goes in InventorySync)
    client.last_sync_tick = 0;
    notify(client.entity, std::format("Bound to {}: your rescue beacon takes you here now.", bind.starport));
    say(std::format("{} bound their rescue beacon to {}", client.name, bind.starport));
}

void GameServer::update_starport_presence() {
    if (conquest_) return;
    for (Client& client : clients_) {
        if (client.character == 0) continue;
        const StarportArea* port =
            starports_.empty() || config_.instance ? nullptr : starport_area_at(starports_, client.state.position);
        const std::string here = port != nullptr ? port->name : std::string();
        if (here == client.beacon_here) continue;
        client.beacon_here = here;
        ++client.inventory_rev;
        client.last_sync_tick = 0;
    }
}

std::optional<Vec3> GameServer::clone_bay_spot(const Client& client, Vec3 near, std::string& facility) const {
    const std::optional<Vec3> bay = clone_bay(client, near, facility);
    if (!bay) return std::nullopt;
    const uint32_t slot = client.entity > 0 ? client.entity - 1 : 0;
    Vec3 pos = world_.clamp(*bay + Vec3{1.5 * double(slot % 4), 0, 0});
    const double ground = world_.terrain().height_at(pos.x, pos.z);
    pos.y = world_.support_at(pos.x, pos.z, ground + 1.0, client.stats.move.step_up).height;
    if (pos.y < -1e8) pos.y = ground;
    return pos;
}

void GameServer::rescue_fallen(double dt) {
    // (A space battle's flyers have its floor instead, min_fly_y: run_match.)
    if (conquest_ && conquest_->battlefield().is_space()) return;
    const auto classes = vehicle_classes();
    // A battle's map: anyone under its lowest ground by this much is out of
    // it for good, through one of its cuts or out through a wall, where no
    // death region of its own caught them (Battlefront II's ships and
    // interiors have one under their decks; not every map does).
    constexpr double battle_fall_depth = 50;
    std::optional<double> battle_floor;
    // Whether a body in `state` is fallen out of the world now: falling (a
    // hover vehicle's body rides `altitude` over its feet).
    const auto fallen = [&](const MoveState& state) {
        if (state.grounded) return false;
        Vec3 feet = state.position;
        if (state.vehicle >= 0 && size_t(state.vehicle) < classes.size() &&
            classes[size_t(state.vehicle)].kind == VehicleKind::hover) {
            feet.y -= classes[size_t(state.vehicle)].altitude;
        }
        if (conquest_) {
            if (!battle_floor) battle_floor = world_.terrain().lowest() - battle_fall_depth;
            if (feet.y < *battle_floor) return true;
        }
        return world_.fallen_out(feet);
    };
    for (Client& client : clients_) {
        if (client.life != Life::alive) {
            client.fallen = 0;
            continue;
        }
        // A gunner rides where its vehicle is (kept grounded there): the vehicle's fall is theirs.
        const Vehicle* gunned = client.state.vehicle >= 0 && client.state.seat > 0 ? vehicle_gunned_by(client.entity) : nullptr;
        const bool out = fallen(gunned != nullptr ? gunned->state : client.state);
        // A pilot flown in under the world at speed (a way into it
        // simulate_flyer missed): a crash, not a fall (bug report 280: no
        // explosion, no death, only "you fell out of the world"). Up onto the
        // ground over it, stopped dead: update_vehicles, next, reckons it as
        // any crash, at speed the ship's end and its crew's death. (Down a
        // battle's cut there's no ground over it: off the map, as before.)
        if (out && client.state.vehicle >= 0 && client.state.seat == 0 &&
            size_t(client.state.vehicle) < classes.size() &&
            classes[size_t(client.state.vehicle)].kind == VehicleKind::flyer &&
            client.state.velocity.length() > flyer_crash_speed &&
            !world_.terrain().cut_at(client.state.position.x, client.state.position.z)) {
            const Vec3 at = client.state.position;
            client.state.position.y = world_.terrain().height_at(at.x, at.z) +
                                      classes[size_t(client.state.vehicle)].landed_height;
            client.state.velocity = {};
            client.history.clear();
            ++client.spawn_count;  // (clients jump it there)
            client.fallen = 0;
            say(std::format("{} crashed in under the world at ({:.1f}, {:.1f}, {:.1f})", client.name, at.x, at.y, at.z));
            continue;
        }
        client.fallen = out ? client.fallen + dt : 0;
        if (client.fallen >= fall_rescue_time) rescue_fallen(client);
    }
    // Empty vehicles fallen out (their riders brought back, or none aboard):
    // gone, not blown up, as one left empty too long goes.
    for (Vehicle& v : vehicles_) {
        const bool manned = v.driver != 0 || std::any_of(v.gunners.begin(), v.gunners.end(), [](uint32_t g) { return g != 0; });
        if (v.dead_for >= 0 || manned) {
            v.fallen = 0;
            continue;
        }
        v.fallen = fallen(v.state) ? v.fallen + dt : 0;
        if (v.fallen < fall_rescue_time) continue;
        constexpr double wreck_time = 3;  // as server_vehicles.cpp's: taken away at once
        v.dead_for = wreck_time;
        if (conquest_ && v.spawn >= 0 && size_t(v.spawn) < spawn_wait_.size()) {
            spawn_wait_[size_t(v.spawn)] = conquest_->battlefield().vehicle_spawns[size_t(v.spawn)].respawn_time;
        }
        if (v.city_spawn >= 0 && size_t(v.city_spawn) < city_spawn_wait_.size() && city_battle_ &&
            size_t(v.city_spawn) < city_battle_->setup().vehicle_spawns.size() &&
            size_t(v.city_spawn) < city_spawned_.size() && city_spawned_[size_t(v.city_spawn)] == v.id) {
            city_spawn_wait_[size_t(v.city_spawn)] = city_vehicle_wait(city_battle_->setup().vehicle_spawns[size_t(v.city_spawn)]);
        }
        say(std::format("a {} fell out of the world at ({:.1f}, {:.1f}, {:.1f}): taken away",
                        size_t(v.cls) < classes.size() ? classes[size_t(v.cls)].label : std::string("vehicle"),
                        v.state.position.x, v.state.position.y, v.state.position.z));
    }
    // The server's people and creatures: back where they were put, as
    // they were (their health, their fight), and nothing else: no kill, no
    // loot, no word to whoever spawned them (on_npc_killed). Clients jump
    // them there rather than glide.
    for (Npc& npc : npcs_) {
        if (npc.hidden || npc.life != Life::alive) {
            npc.fallen = 0;
            continue;
        }
        npc.fallen = fallen(npc.state) ? npc.fallen + dt : 0;
        if (npc.fallen < fall_rescue_time) continue;
        say(std::format("{} (entity {}) fell out of the world at ({:.1f}, {:.1f}, {:.1f}): put back", npc.name,
                        npc.entity, npc.state.position.x, npc.state.position.y, npc.state.position.z));
        npc.fallen = 0;
        npc.state.position = npc.home;
        npc.state.velocity = {};
        npc.state.grounded = true;
        npc.history.clear();
        ++npc.spawn_count;
    }
}

void GameServer::rescue_fallen(Client& client) {
    // Under the world with nothing below, they'd fall for good (through a
    // seam in the ground, or out of a building's cellar under the terrain).
    // Brought back where a death would bring them, but it's no death: no
    // credits, experience, durability, insurance, reinforcement or ticket
    // lost, nothing counted on the scoreboard, no medal's life ended, and
    // their health, shields, ammo and effects as they were (a battle's
    // spawn screen gives the fresh ones any spawn does).
    const Vec3 fell_at = client.state.position;
    say(std::format("{} fell out of the world at ({:.1f}, {:.1f}, {:.1f}): brought back", client.name, fell_at.x,
                    fell_at.y, fell_at.z));
    client.fallen = 0;
    if (client.state.vehicle >= 0) leave_vehicle(client);  // (it follows, empty: rescue_fallen(dt))
    client.extract_started = -1.0;
    if (conquest_ || city_spawn_screen(client)) {
        // A battle's fighter: back to the spawn screen, as the warmup's end
        // sends everyone (bots pick a post again at once).
        return_to_waiting(client);
        notify(client.entity, "You fell out of the world: choose where to spawn again (no reinforcement lost).");
        return;
    }
    std::string facility;
    std::string where;
    if (const std::optional<Vec3> post = city_battle_respawn(client, fell_at)) {
        // A city battle's bot fighter (at a post its side holds, or its
        // staging point), or someone kept out of its area: as respawn().
        Vec3 pos = world_.clamp(*post);
        const double terrain = world_.terrain().height_at(pos.x, pos.z);
        pos.y = world_.support_at(pos.x, pos.z, std::max(terrain, post->y) + 1.0, client.stats.move.step_up).height;
        if (pos.y < -1e8) pos.y = terrain;
        client.state.position = pos;
        where = "back";
    } else if (const std::optional<Vec3> bay = clone_bay_spot(client, fell_at, facility)) {
        client.state.position = *bay;
        where = client.bound ? std::string("to your cloning terminal") : "to " + facility;
    } else {
        client.state.position = spawn_point(client.entity > 0 ? client.entity - 1 : 0);
        where = "back";
    }
    client.state.velocity = {};
    client.state.grounded = true;
    client.history.clear();
    ++client.spawn_count;  // clients jump there rather than glide (and no landing of theirs hurts: fall_watch)
    notify(client.entity, std::format("You fell out of the world and were brought {}. Nothing was lost.", where));
}

std::optional<double> GameServer::fall_watch(Client& client) {
    if (client.fall_spawn != client.spawn_count) {
        // Spawned, cloned, brought back or moved since the last step: the
        // fall it's in, if any, is the move's (and so spared), not its own.
        client.fall_spawn = client.spawn_count;
        client.fall_safe = true;
    }
    if (client.life != Life::alive || client.state.vehicle >= 0) {
        client.fall_safe = true;  // (riding: out of it, its first landing is spared)
        return std::nullopt;
    }
    if (client.state.grounded) {
        client.fall_safe = false;
        client.fall_from = client.state.position;
        return std::nullopt;
    }
    return client.state.velocity.y;
}

void GameServer::land(Client& client, double sinking, double dt) {
    if (!client.state.grounded) return;  // still in the air
    const bool spared = client.fall_safe;
    client.fall_safe = false;
    if (spared || client.life != Life::alive || client.state.vehicle >= 0 || client.gm || client.spectating) return;
    // Its speed down as it met the ground: the step's (simulate_move takes
    // gravity's off it, then stops it there).
    const MoveParams& move = client.stats.move;
    const double impact = move.gravity * dt - sinking;
    const double share = fall_damage_share(impact, move.gravity, fall_height(move.jump_speed, move.gravity));
    if (share <= 0) return;
    const Vec3 feet = client.state.position;
    const Heightfield& ground = world_.terrain();
    // Into water, wading or swimming (not in a cave under a lake's bed): spared.
    if (const std::optional<double> surface = ground.water_at(feet.x, feet.z);
        surface && feet.y <= *surface + 0.05 && !ground.cut_at(feet.x, feet.z) &&
        feet.y >= ground.height_at(feet.x, feet.z) - World::under_bed) {
        return;
    }
    // Down through the ground's surface (where it isn't cut away) onto
    // something under it, a cave's floor or a cellar's: through a seam, as
    // the old terrain lets fast movers fall, and spared as the rescue of
    // someone falling with nothing under them is (rescue_fallen).
    if (client.fall_from.y >= ground.height_at(client.fall_from.x, client.fall_from.z) - 0.5 &&
        feet.y < ground.height_at(feet.x, feet.z) - 2 && !ground.cut_at(feet.x, feet.z)) {
        return;
    }
    // Straight to health: past shields, armor and perks.
    const double amount = share * client.stats.max_health;
    client.health = std::max(0.0, client.health - amount);
    events_.push_back({net::CombatEvent::hit, 0, client.entity, float(amount)});
    if (client.health > 0) return;
    // Only from under fall_most_damage: a death as any other nobody dealt
    // (a match's death region's): its reinforcement or ticket, and in a match
    // the assists of whoever hurt it lately; out in the world, a death's cost.
    say(std::format("{} died of a fall ({:.0f} m)", client.name, fall_height(impact, move.gravity)));
    notify(client.entity, "That fall was the end of you.");
    kill(client, 0);
}

void GameServer::handle_lift(Client& client, int64_t direction) {
    if (client.life != Life::alive || client.state.vehicle >= 0 || direction == 0) return;
    const Lift* lift = world_.lift_at(client.state.position);
    if (lift == nullptr) return;
    const std::optional<double> stop = World::lift_stop(*lift, client.state.position.y, direction > 0 ? 1 : -1);
    if (!stop) return;
    // Straight up or down the shaft, standing where they stood.
    client.state.position.y = *stop;
    client.state.velocity = {};
    client.history.clear();
    ++client.spawn_count;  // clients jump there rather than glide
}

// The pause menu's Report Bug: stamped with who sent it and where they stood,
// kept (by the hub, from a battle; else in the store) and always logged. One a
// minute per player, except an admin's account (bug report 78: theirs are the
// reports acted on), as its join token or hub ticket says, never the client;
// a refusal or a store failure is told to them.
void GameServer::handle_bug_report(Client& client, const net::BugReportSend& report, double now) {
    if (report.text.find_first_not_of(" \t\r\n") == std::string::npos) return;
    if (!client.admin && now - client.bug_reported_at < 60) {
        notify(client.entity, "Bug report: one a minute, please; wait a moment and send it again");
        return;
    }
    client.bug_reported_at = now;
    BugReport bug;
    bug.reported_at = wall_now();
    bug.reporter = client.name;
    bug.account = client.account;
    bug.server = config_.server_id.empty() ? "local" : config_.server_id;
    bug.location = config_.battlefield ? "battle " + config_.battlefield->name
                   : config_.planet.empty() ? std::string("world")
                                            : config_.planet;
    if (const MoveState* state = state_of(client.entity)) bug.position = state->position;
    bug.text = report.text;
    bug.context = report.context;
    int64_t id = 0;
    try {
        if (on_bug_report) {
            id = on_bug_report(bug);
        } else if (store_ != nullptr) {
            id = store_->record_bug(bug);
        }
    } catch (const std::exception& error) {
        say(std::format("can't record {}'s bug report: {}", client.name, error.what()));
    }
    say(std::format("bug report {} from {} at {} ({:.0f}, {:.0f}, {:.0f}): {}", id, client.name, bug.location,
                    bug.position.x, bug.position.y, bug.position.z, report.text.substr(0, 200)));
    const bool kept = id != 0 || (!on_bug_report && store_ == nullptr);  // no store: the log is its record
    notify(client.entity, kept ? "Bug report sent. Thank you!" : "Bug report couldn't be saved; please try later");
    // Its screenshot, to come in parts (bug report 40): kept as
    // `<reported_at>-<reporter>.jpg`, the report's own time and name (a
    // battle's report gets its number only on the hub's loop).
    client.shot_token = 0;
    client.shot.clear();
    if (report.shot_token == 0) return;
    if (!kept || config_.bug_shot_dir.empty() || report.shot_size == 0 || report.shot_size > max_bug_shot) {
        link_.send(client.endpoint, net::encode(net::BugShotAck{report.shot_token, 0, false, true}));
        return;
    }
    std::string who;
    for (const char c : client.name) who += std::isalnum(uint8_t(c)) ? c : '_';
    client.shot_token = report.shot_token;
    client.shot_size = report.shot_size;
    client.shot_name = std::format("{}-{}.jpg", bug.reported_at, who.substr(0, 40));
    client.shot_site = false;
    client.shot.reserve(report.shot_size);
    client.shot_started = now;
}

// F11: a screenshot for the website, from an admin (the join token's or the
// hub's ticket's word, never the client's), to come in parts as a bug report's
// does. Kept as `<taken>-<name>.webp` in site_shot_dir with a `.txt` note
// beside it: who, where and what the client says (its map, town, time of day).
void GameServer::handle_site_shot(Client& client, const net::SiteShotSend& shot, double now) {
    if (shot.token == 0) return;
    const auto refuse = [&](const std::string& why) {
        link_.send(client.endpoint, net::encode(net::BugShotAck{shot.token, 0, false, true}));
        notify(client.entity, "Screenshot not sent: " + why);
    };
    if (!client.admin) {
        refuse("screenshots for the website are an admin's");
        return;
    }
    if (config_.site_shot_dir.empty()) {
        refuse("this server doesn't keep them");
        return;
    }
    if (shot.size == 0 || shot.size > max_site_shot) {
        refuse("it's too big");
        return;
    }
    if (now - client.site_shot_at < site_shot_gap) {
        refuse("one every few seconds, please");
        return;
    }
    client.site_shot_at = now;
    const int64_t taken = wall_now();
    std::string who;
    for (const char c : client.name) who += std::isalnum(uint8_t(c)) ? c : '_';
    const std::string location = config_.battlefield ? "battle " + config_.battlefield->name
                                 : config_.planet.empty() ? std::string("world")
                                                          : config_.planet;
    Vec3 at{};
    if (const MoveState* state = state_of(client.entity)) at = state->position;
    client.shot_note = std::format("taken: {}\nby: {} (account {})\nserver: {}\nwhere: {} at {:.1f} {:.1f} {:.1f}\n{}\n",
                                   taken, client.name, client.account,
                                   config_.server_id.empty() ? "local" : config_.server_id, location, at.x, at.y,
                                   at.z, clean_report_text(shot.context, 2048, true));
    client.shot_token = shot.token;
    client.shot_size = shot.size;
    client.shot_name = std::format("{}-{}.webp", taken, who.substr(0, 40));
    client.shot_site = true;
    client.shot.clear();
    client.shot.reserve(shot.size);
    client.shot_started = now;
}

// The pause menu's Report Player (docs/BACKEND.md, Reading player reports): who
// was reported and why, stamped with who sent it, where, and the reported
// player's last chat lines this server still has. The text is a stranger's:
// cleaned of control characters and only ever kept and printed. One a minute
// per player and `max_reports_a_day` per account; yourself, and anyone the
// server doesn't know (online anywhere in this process, or saved), refused.
void GameServer::handle_player_report(Client& client, const net::PlayerReportSend& report, double now) {
    constexpr size_t max_reports_a_day = 20;
    constexpr size_t evidence_lines = 20;
    const auto refuse = [&](const std::string& why) { notify(client.entity, "Report not sent: " + why); };
    const auto lower = [](std::string s) {
        for (char& c : s) c = char(std::tolower(uint8_t(c)));
        return s;
    };
    if (now - client.player_reported_at < 60) {
        refuse("one a minute, please; wait a moment and send it again.");
        return;
    }
    const std::string asked = clean_report_text(report.target, 32, false);
    if (asked.empty()) {
        refuse("say which player.");
        return;
    }
    if (lower(asked) == lower(client.name)) {
        refuse("you can't report yourself.");
        return;
    }
    // Who: online on any server of this process (the chat's; any case), else a saved character (spelled as saved).
    std::string target = chat_->online_name(asked);
    if (target.empty() && store_ != nullptr) {
        if (const auto saved = store_->find_by_name(asked)) target = saved->name;  // (as spelled: the menu lists them so)
    }
    if (target.empty() || lower(target) == lower(client.name)) {
        refuse(target.empty() ? "there's no player named " + asked + "." : "you can't report yourself.");
        return;
    }
    // At most max_reports_a_day an account in a day (else, with no accounts, a name):
    // what this server has seen, and what the store has kept (a hub's other servers').
    const int64_t wall = wall_now();
    const std::string who = client.account != 0 ? "a" + std::to_string(client.account) : "n" + client.name;
    std::vector<int64_t>& made = player_report_log_[who];
    std::erase_if(made, [&](int64_t at) { return at < wall - 86400; });
    int64_t today = int64_t(made.size());
    if (store_ != nullptr && client.account != 0) {
        today = std::max(today, store_->count_player_reports_by(client.account, wall - 86400));
    }
    if (today >= int64_t(max_reports_a_day)) {
        refuse(std::format("{} reports a day is the most; try again tomorrow.", max_reports_a_day));
        return;
    }
    client.player_reported_at = now;
    made.push_back(wall);

    PlayerReport stored;
    stored.reported_at = wall;
    stored.reporter = client.name;
    stored.account = client.account;
    stored.target = target;
    stored.target_account = account_of(target);
    stored.server = config_.server_id.empty() ? "local" : config_.server_id;
    stored.location = config_.battlefield ? "battle " + config_.battlefield->name
                      : config_.planet.empty() ? std::string("world")
                                               : config_.planet;
    stored.reason = net::report_reason_name(report.reason);
    stored.text = clean_report_text(report.text, net::max_report_chars, true);
    // What the target said that the chat still holds (it keeps the last chat_kept lines of
    // everyone's), oldest first: what they said aloud or to everyone, emoted, whispered to
    // someone (as the whisper they sent) and said to a group. Their own words only.
    std::vector<std::string> evidence;
    const std::string wanted = lower(target);
    for (const ChatLine& line : chat_->since(0)) {
        if (line.from.empty() || lower(line.from) != wanted) continue;
        const char* kind = nullptr;
        switch (line.kind) {
        case ChatKind::global: kind = "chat"; break;
        case ChatKind::say: kind = "say"; break;
        case ChatKind::yell: kind = "yell"; break;
        case ChatKind::emote: kind = "emote"; break;
        case ChatKind::whisper_in: kind = "whisper"; break;
        case ChatKind::group: kind = "group"; break;
        case ChatKind::whisper_out:
        case ChatKind::notice: break;  // (not theirs: `from` is the other party, or the system's)
        }
        if (kind != nullptr) evidence.push_back(std::format("[{}] {}", kind, clean_report_text(line.text, 400, false)));
    }
    if (evidence.size() > evidence_lines) evidence.erase(evidence.begin(), evidence.end() - evidence_lines);
    for (const std::string& line : evidence) stored.evidence += (stored.evidence.empty() ? "" : "\n") + line;

    int64_t id = 0;
    try {
        if (on_player_report) {
            id = on_player_report(stored);
        } else if (store_ != nullptr) {
            id = store_->record_player_report(stored);
        }
    } catch (const std::exception& error) {
        say(std::format("can't record {}'s report on {}: {}", client.name, target, error.what()));
    }
    say(std::format("player report {} from {} on {} ({}) at {}, {} line(s) of evidence: {}", id, client.name, target,
                    stored.reason, stored.location, evidence.size(),
                    clean_report_text(stored.text, 200, false)));
    const bool kept = id != 0 || (!on_player_report && store_ == nullptr);  // no store: the log is its record
    if (kept) {
        notify(client.entity, "Report sent. Thank you.");
    } else {
        refuse("it couldn't be saved; please try later.");
    }
}

void GameServer::handle_bug_shot(Client& client, const net::BugShotPart& part, double now) {
    if (part.token == 0) return;
    if (part.token == client.shot_kept_token) {
        link_.send(client.endpoint, net::encode(net::BugShotAck{part.token, 0, true, false}));  // (its acknowledgement was lost)
        return;
    }
    const auto refuse = [&] {
        link_.send(client.endpoint, net::encode(net::BugShotAck{part.token, 0, false, true}));
        client.shot_token = 0;
        client.shot.clear();
        client.shot.shrink_to_fit();
    };
    if (part.token != client.shot_token || now - client.shot_started > bug_shot_time) {
        refuse();
        return;
    }
    // In order: a part from where we are adds on; any other (a resend of
    // one we have) is answered with how much we have.
    if (part.offset == client.shot.size() && client.shot.size() + part.data.size() <= client.shot_size) {
        client.shot.insert(client.shot.end(), part.data.begin(), part.data.end());
    }
    if (client.shot.size() < client.shot_size) {
        link_.send(client.endpoint, net::encode(net::BugShotAck{part.token, uint32_t(client.shot.size()), false, false}));
        return;
    }
    if (client.shot_site) {
        // The website's: a WebP ("RIFF", its size, "WEBP"), its note first
        // (whoever picks the picture up finds the note already there).
        const auto& b = client.shot;
        const bool webp = b.size() > 12 && std::memcmp(b.data(), "RIFF", 4) == 0 && std::memcmp(b.data() + 8, "WEBP", 4) == 0;
        const std::string note_name = client.shot_name.substr(0, client.shot_name.size() - 5) + ".txt";
        const std::vector<uint8_t> note(client.shot_note.begin(), client.shot_note.end());
        const bool noted = webp && keep_shot(config_.site_shot_dir, note_name, note, max_site_shots_total);
        if (!noted || !keep_shot(config_.site_shot_dir, client.shot_name, b, max_site_shots_total)) {
            say(std::format("{}'s website screenshot not kept ({})", client.name, webp ? "no room" : "not a WebP"));
            notify(client.entity, webp ? "Screenshot not sent: no room left for screenshots on the server"
                                       : "Screenshot not sent: it wasn't a WebP");
            refuse();
            return;
        }
        say(std::format("{}'s website screenshot kept: {} ({} KB)", client.name, client.shot_name, b.size() / 1024));
        notify(client.entity, "Screenshot sent for the website");
    } else {
        // A JPEG, or nothing (its first bytes: FF D8 FF).
        const bool jpeg = client.shot.size() > 3 && client.shot[0] == 0xFF && client.shot[1] == 0xD8 && client.shot[2] == 0xFF;
        if (!jpeg || !keep_shot(config_.bug_shot_dir, client.shot_name, client.shot, max_bug_shots_total)) {
            say(std::format("{}'s bug report screenshot not kept ({})", client.name, jpeg ? "no room" : "not a JPEG"));
            refuse();
            return;
        }
        say(std::format("{}'s bug report screenshot kept: {} ({} KB)", client.name, client.shot_name, client.shot.size() / 1024));
    }
    link_.send(client.endpoint, net::encode(net::BugShotAck{part.token, uint32_t(client.shot.size()), true, false}));
    client.shot_kept_token = part.token;
    client.shot_token = 0;
    client.shot.clear();
    client.shot.shrink_to_fit();
}

// T9: zones (MapZone). Each second: who's in which, told when it changes;
// out of a vehicle in one that refuses them; and its hazard kept on anyone in
// it without the effect that keeps it off (the Blackwing inoculation).
const MapZone* GameServer::zone_at(Vec3 p) const {
    for (const MapZone& zone : zones_) {
        if (zone.contains(p)) return &zone;
    }
    return nullptr;
}

bool GameServer::zone_cleared(const MapZone& zone) const {
    const auto it = zone_clear_until_.find(zone.name);
    return it != zone_clear_until_.end() && it->second > now_;
}

void GameServer::update_zones(double dt) {
    if (zones_.empty() || conquest_) return;
    zone_clock_ += dt;
    if (zone_clock_ < 1.0) return;
    const double step = zone_clock_;
    zone_clock_ = 0;
    for (Client& client : clients_) {
        if (client.life != Life::alive) continue;
        const MapZone* zone = zone_at(client.state.position);
        const std::string here = zone != nullptr ? zone->name : std::string();
        if (here != client.zone_here) {
            if (zone != nullptr) {
                notify(client.entity, zone->no_vehicles ? std::format("Entering {}: no vehicles or mounts", zone->name)
                                                        : std::format("Entering {}", zone->name));
            } else {
                notify(client.entity, std::format("Leaving {}", client.zone_here));
            }
            client.zone_here = here;
        }
        if (zone == nullptr) {
            client.zone_damage_clock = 0;
            continue;
        }
        if (zone->no_vehicles && client.state.vehicle >= 0) {
            leave_vehicle(client);
            notify(client.entity, std::format("Vehicles and mounts can't go into {}", zone->name));
        }
        if (zone_cleared(*zone)) {
            client.zone_damage_clock = 0;
            continue;
        }
        const auto has = [&](std::string_view name) {
            return std::any_of(client.spec.effects.begin(), client.spec.effects.end(),
                               [&](const TimedEffect& e) { return e.name == name; });
        };
        if (!zone->immune.empty() && has(zone->immune)) continue;
        // Worn gear that keeps it off (the loadout in use).
        if (!zone->immune_worn.empty() && client.loadout < client.char_loadouts.size()) {
            bool worn = false;
            for (const auto& [slot, id] : client.char_loadouts[client.loadout].gear_ids) {
                const auto it = std::find_if(client.items.begin(), client.items.end(),
                                             [&](const ItemInstance& inst) { return inst.id == id; });
                if (it == client.items.end()) continue;
                for (const std::string& glob : zone->immune_worn) worn = worn || id_glob_match(glob, it->def_id);
            }
            if (worn) {
                client.zone_damage_clock = 0;
                continue;
            }
        }
        if (zone->damage > 0) {
            client.zone_damage_clock += step;
            if (client.zone_damage_clock >= zone->damage_every) {
                client.zone_damage_clock = 0;
                if (!zone->damage_text.empty()) notify(client.entity, zone->damage_text);
                damage(client, zone->damage * client.stats.max_health, zone->damage_type, 0);
                if (client.life != Life::alive) continue;
            }
        }
        if (zone->hazard.empty()) continue;
        const bool fresh = !has(zone->hazard_name);
        TimedEffect hazard;
        hazard.id = "zone:" + zone->name;
        hazard.name = zone->hazard_name;
        hazard.remaining = hazard.duration = zone->hazard_minutes * 60.0;
        hazard.modifiers = zone->hazard;
        hazard.flags = effect_flag::debuff;
        give_effect(client, std::move(hazard));
        if (fresh && has(zone->hazard_name)) {
            notify(client.entity, zone->immune_hint.empty() ? zone->hazard_name + " takes hold"
                                                             : zone->hazard_name + " takes hold. " + zone->immune_hint);
        }
    }
}

} // namespace swbfo::core
