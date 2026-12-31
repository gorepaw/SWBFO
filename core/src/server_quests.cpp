// GameServer's quests: the journal each character keeps, what advances it
// (kills, places, talking, carrying), and the quest log clients are sent.
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <format>
#include <sstream>

#include "swbfo/core/server.h"

namespace swbfo::core {
namespace {

constexpr double talk_reach = 6;  // meters from a quest NPC
constexpr size_t comms_kept = 4;  // QuestSync::comms
constexpr double ambush_lasts = 600;      // seconds before an ambush's survivors are taken back
constexpr double ambush_corpses = 60;     // seconds its dead lie, once all are down
constexpr double ambush_leash = 300;      // meters away the player leaves it behind
constexpr double quest_clock_ambush_range = 300;  // meters from where its clock started a TimeoutAmbush still springs
constexpr double escort_default_health = 600;  // an escort's person's, unless its step says (Health)
constexpr double escort_respawn_seconds = 8;   // a killed one waits at the start again after

double flat_distance(Vec3 a, Vec3 b) {
    return std::hypot(a.x - b.x, a.z - b.z);
}

bool same_name(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(uint8_t(x)) == std::tolower(uint8_t(y));
           });
}

// A playable faction's name for its standing ("rebellion" -> "Rebel
// Alliance"); "" if it isn't one.
std::string faction_standing_name(std::string_view id) {
    const std::string faction = normalize_faction(id);
    if (faction == "rebellion") return "Rebel Alliance";
    if (faction == "empire") return "Galactic Empire";
    if (faction == "republic") return "Republic";
    if (faction == "separatists") return "Separatists";
    return {};
}

} // namespace

uint8_t best_war_sides(const std::map<std::string, int64_t>& reputation) {
    uint8_t sides = 0;
    int64_t best = std::numeric_limits<int64_t>::min();
    for (size_t i = 0; i < war_factions.size(); ++i) {
        const auto it = reputation.find(std::string(war_factions[i]));
        const int64_t standing = it == reputation.end() ? 0 : it->second;
        if (standing > best) {
            best = standing;
            sides = 0;
        }
        if (standing == best) sides |= uint8_t(1u << i);
    }
    return sides;
}

int faction_quartermaster_for(const std::vector<net::Quartermaster>& quartermasters,
                              const std::map<std::string, int64_t>& reputation, Vec3 from) {
    const uint8_t sides = best_war_sides(reputation);
    int best = -1, any = -1;
    double best_d = 1e300, any_d = 1e300;
    for (size_t i = 0; i < quartermasters.size(); ++i) {
        const net::Quartermaster& q = quartermasters[i];
        if (!q.town.empty()) continue;  // a city's, a guild's or a token vendor's
        const std::string side = normalize_faction(q.faction);
        const auto at = std::find(war_factions.begin(), war_factions.end(), side);
        if (at == war_factions.end()) continue;
        const double d = flat_distance(q.position, from);
        if (d < any_d) {
            any_d = d;
            any = int(i);
        }
        if ((sides >> (at - war_factions.begin()) & 1) != 0 && d < best_d) {
            best_d = d;
            best = int(i);
        }
    }
    return best >= 0 ? best : any;
}

int faction_terminal_for(const std::vector<net::MissionTerminal>& terminals,
                         const std::map<std::string, int64_t>& reputation, Vec3 from) {
    const uint8_t sides = best_war_sides(reputation);
    int best = -1, any = -1;
    double best_d = 1e300, any_d = 1e300;
    for (size_t i = 0; i < terminals.size(); ++i) {
        const FactionTerminalSide* side = faction_terminal_side(terminals[i].kind);
        if (side == nullptr) continue;
        const auto at = std::find(war_factions.begin(), war_factions.end(), side->side);
        if (at == war_factions.end()) continue;
        const double d = flat_distance(terminals[i].position, from);
        if (d < any_d) {
            any_d = d;
            any = int(i);
        }
        if ((sides >> (at - war_factions.begin()) & 1) != 0 && d < best_d) {
            best_d = d;
            best = int(i);
        }
    }
    return best >= 0 ? best : any;
}

std::string quartermaster_buy_detail(std::string_view faction_or_town, std::string_view item) {
    std::string detail = "quartermaster,";
    const std::string side = normalize_faction(faction_or_town);
    if (std::find(war_factions.begin(), war_factions.end(), side) != war_factions.end()) {
        detail += std::string(faction_quartermaster_tag) + ",";
    }
    return detail + std::string(faction_or_town) + "," + std::string(item);
}

std::vector<std::string> GameServer::reward_standing_lines(const QuestReward& reward) const {
    std::vector<std::string> out;
    for (const auto& [id, amount] : reward.reputation) {
        std::string name = faction_standing_name(id);
        if (name.empty()) {
            const ReputationGroup* group = config_.catalog ? config_.catalog->group(id) : nullptr;
            name = group ? group->name : id;
        }
        out.push_back(std::format("{:+} {} standing", amount, name));
    }
    for (const auto& [id, rank] : reward.ranks) {
        const ReputationGroup* group = config_.catalog ? config_.catalog->group(id) : nullptr;
        out.push_back(std::format("Rank: {} ({})", rank, group ? group->name : id));
    }
    if (!reward.buff.empty()) {
        const int minutes = int(std::lround(reward.buff_minutes));
        out.push_back(minutes >= 60 && minutes % 60 == 0 ? std::format("{} ({} h)", reward.buff_name, minutes / 60)
                                                         : std::format("{} ({} min)", reward.buff_name, minutes));
    }
    return out;
}

void GameServer::set_quests(const QuestBook* book, std::vector<net::QuestNpc> npcs,
                            std::vector<net::MissionTerminal> terminals) {
    quest_book_ = book;
    // Its city quests (H12) from this galaxy's board.
    if (book != nullptr) {
        book->bind_city_quests(
            [token = std::weak_ptr<GameServer*>(self_token_)](std::string_view id) -> const QuestDef* {
                const std::shared_ptr<GameServer*> server = token.lock();
                return server ? (*server)->city_quest_lookup(id) : nullptr;
            },
            self_token_.get());
    }
    quest_npcs_ = std::move(npcs);
    mission_terminals_ = std::move(terminals);
    for (Client& client : clients_) {
        ++client.quest_rev;
        client.quest_sync_tick = 0;
    }
}

const std::vector<QuestProgress>* GameServer::quests_of(uint32_t entity) const {
    const Client* client = find(entity);
    return client ? &client->quests : nullptr;
}

int GameServer::held_count(const Client& client, const std::string& def_id) const {
    return int(std::count_if(client.items.begin(), client.items.end(),
                             [&](const ItemInstance& item) { return item.def_id == def_id; }));
}

std::string GameServer::item_name(const std::string& def_id) const {
    if (def_id.starts_with(collection_piece_prefix)) {
        // A reward naming a collection: a piece of it (QuestBook::missing_piece).
        const QuestDef* collection =
            quest_book_ ? quest_book_->find(std::string_view(def_id).substr(collection_piece_prefix.size())) : nullptr;
        return "a piece for " + (collection ? collection->title : def_id);
    }
    const ItemDef* def = config_.catalog ? config_.catalog->find(def_id) : nullptr;
    return def ? def->display_name : def_id;
}

void GameServer::give_item(Client& client, const std::string& def_id, ItemGrade grade, int mark) {
    const int m = clamp_mark(mark);
    if (store_ != nullptr && client.character != 0) {
        store_->grant_item({0, client.character, def_id, grade, "", "{}", 1, m});
        client.items = store_->list_items(client.character);
    } else {
        uint64_t next_id = 1;
        for (const ItemInstance& item : client.items) next_id = std::max(next_id, item.id + 1);
        client.items.push_back({next_id, 0, def_id, grade, "", "{}", 1, m});
    }
    ++client.inventory_rev;
    client.last_sync_tick = 0;
}

bool GameServer::completed_quest(const Client& client, const std::string& quest_id) const {
    if (quest_id.empty()) return true;
    return std::any_of(client.quests.begin(), client.quests.end(),
                       [&](const QuestProgress& p) { return p.id == quest_id && p.done; });
}

std::string GameServer::quest_title(const std::string& quest_id) const {
    if (quest_book_ != nullptr) {
        if (const QuestDef* q = quest_book_->find(quest_id)) {
            if (!q->title.empty()) return q->title;
        }
    }
    return quest_id;
}

std::vector<ItemInstance> GameServer::take_items(Client& client, const std::string& def_id, int count) {
    // The worst first: a delivery hands over what's worth least.
    std::vector<ItemInstance> matching;
    for (const ItemInstance& item : client.items) {
        if (item.def_id == def_id) matching.push_back(item);
    }
    std::sort(matching.begin(), matching.end(),
              [](const ItemInstance& a, const ItemInstance& b) { return a.grade < b.grade; });
    bool loadouts = false;
    std::vector<ItemInstance> taken;
    for (int i = 0; i < count && i < int(matching.size()); ++i) {
        const uint64_t id = matching[size_t(i)].id;
        taken.push_back(matching[size_t(i)]);
        if (store_ != nullptr && client.character != 0) {
            store_->remove_item(id);
        }
        std::erase_if(client.items, [id](const ItemInstance& item) { return item.id == id; });
        const auto before = client.char_loadouts;
        scrub_item_from_loadouts(client, id);
        loadouts = loadouts || before != client.char_loadouts;
    }
    if (store_ != nullptr && client.character != 0) {
        client.items = store_->list_items(client.character);
    }
    if (loadouts) {
        rebuild_client_loadouts(client);
    }
    ++client.inventory_rev;
    client.last_sync_tick = 0;
    return taken;
}

void GameServer::save_economy(Client& client) {
    if (store_ == nullptr || client.character == 0) return;
    try {
        store_->update_economy(client.character, client.credits, client.faction_points, client.experience,
                               int(client.loadout));
    } catch (const std::exception& error) {
        say(std::format("economy save error for {}: {}", client.name, error.what()));
    }
}

void GameServer::apply_quests(Client& client, QuestEffects effects) {
    if (quest_book_ == nullptr) return;
    std::vector<std::string> notes;
    bool changed = false;
    // Comms go to the client's comm window, with the journal.
    const auto hear = [&](const std::vector<QuestEffects::Comm>& from) {
        for (const QuestEffects::Comm& comm : from) {
            client.comms.push_back({++client.comm_serial, comm.quest_id, comm.from, comm.text});
            changed = true;
        }
        if (client.comms.size() > comms_kept) {
            client.comms.erase(client.comms.begin(), client.comms.end() - std::ptrdiff_t(comms_kept));
        }
    };
    std::vector<std::string> boarding;  // instances a step sends the player to (E1)
    // An effect may finish what the next step waits on (a delivery's reward
    // completes a collect step, a step ends where the next one is): look
    // again, a few times at most.
    for (int pass = 0; pass < 6; ++pass) {
        bool inventory = false;
        bool granted = false;
        for (const auto& [quest, instance] : effects.boarding) boarding.push_back(instance);
        for (const QuestEffects::Note& note : effects.notes) {
            if (!note.text.starts_with("Quest complete: ") &&
                !note.text.starts_with("Collection complete: ")) {  // said below, with the reward
                notes.push_back(note.text);
            }
        }
        hear(effects.comms);
        // Sent back by a death (QuestBook::on_death): what its steps sprang
        // goes (a turned person stands again), to spring anew when it starts.
        for (const std::string& id : effects.rewound) {
            std::erase_if(client.ambushes, [&](const AmbushRun& run) {
                if (run.quest_id != id) return false;
                if (on_retire_mark) on_retire_mark(run.entities);
                if (run.hidden_npc != 0) std::erase(client.hidden_npcs, run.hidden_npc);
                return true;
            });
            client.quest_clock_at.erase(id);
        }
        for (const QuestEffects::Ambush& ambush : effects.ambushes) {
            if (ambush.timeout) {
                const auto at = client.quest_clock_at.find(ambush.quest_id);
                if (at == client.quest_clock_at.end() ||
                    std::hypot(client.state.position.x - at->second.x, client.state.position.z - at->second.z) >
                        quest_clock_ambush_range) {
                    continue;
                }
            }
            spring_ambush(client, ambush.quest_id, ambush.ambush);
        }
        for (const std::string& item : effects.grant) {
            give_item(client, item);
            notes.push_back("Found " + item_name(item));
            inventory = true;
        }
        for (const std::string& item : effects.given) {
            give_item(client, item);
            notes.push_back("Received " + item_name(item));
            inventory = true;
        }
        for (const auto& [item, count] : effects.take) {
            take_items(client, item, count);
            notes.push_back(count > 1 ? std::format("Handed over {} x{}", item_name(item), count)
                                      : "Handed over " + item_name(item));
            inventory = true;
        }
        for (const std::string& id : effects.completed) {
            const QuestDef* def = quest_book_->find(id);
            if (def == nullptr) continue;
            // A player's city quest (H12): paid from its escrow, its own way.
            if (city_quest_number(def->id) != 0) {
                finish_city_quest(client, *def, notes);
                inventory = true;
                continue;
            }
            if (!def->slot_of.empty()) {
                // A collection's slot: its pieces go into it (they're taken), and how far it is.
                for (const QuestStep& step : def->steps) {
                    const ItemDef* item = config_.catalog ? config_.catalog->find(step.target) : nullptr;
                    if (step.kind == QuestStepKind::collect && item != nullptr && item->kind == ItemKind::quest &&
                        held_count(client, step.target) > 0) {
                        take_items(client, step.target, std::min(step.count, held_count(client, step.target)));
                        inventory = true;
                    }
                }
                if (const QuestDef* collection = quest_book_->find(def->slot_of)) {
                    notes.push_back(std::format("{}: {} ({}/{})", collection->title, def->title,
                                                quest_book_->slots_done(*collection, client.quests),
                                                collection->slots.size()));
                }
                continue;
            }
            // A profession it opens (Unlock =, the Force's: docs/JEDI.md, J4):
            // its weapons, trainer and pool from now on.
            if (config_.professions != nullptr) {
                for (const ProfessionDef& line : config_.professions->all()) {
                    if (line.unlock != def->id) continue;
                    notes.push_back(std::format("The {} profession is open to you", line.name));
                    training_changed(client);
                }
            }
            const int64_t credits = def->mission ? city_mission_credits(client, *def) : def->reward.credits;
            client.credits += credits;
            client.experience += def->reward.experience;
            const XpSource xp_from(*this, "quest");
            // (The level gap, 4.2; what they got is what the line below quotes: bug report 226.)
            const int64_t xp_paid = route_xp(client, def->reward.experience, false, def->level);
            client.faction_points += int64_t(std::llround(double(def->reward.faction_points) * client.stats.faction_gain));
            save_economy(client);
            {
                // Standing with a playable faction (the Legacy's Rebel and
                // Imperial faction points) here; guild factions' and ranks there.
                QuestReward groups = def->reward;
                std::erase_if(groups.reputation, [&](const auto& entry) {
                    const std::string name = faction_standing_name(entry.first);
                    if (name.empty()) return false;
                    earn_reputation(client, normalize_faction(entry.first), name, entry.second);
                    return true;
                });
                grant_group_rewards(client, groups);
            }
            // A record keeper's reset (docs/THEMEPARKS.md): the park's quests
            // out of the journal, to be done again.
            for (const std::string& park : def->reward.resets) {
                if (quest_book_->reset_park(client.quests, park) > 0) {
                    notes.push_back("Your service history is reset: you may serve again from the start");
                }
            }
            if (!def->reward.clears_zone.empty()) {
                // A zone cleared for a while (the bunker's vents back on).
                double& until = zone_clear_until_[def->reward.clears_zone];
                until = std::max(until, now_ + def->reward.clears_minutes * 60.0);
                const int minutes = int(std::lround((until - now_) / 60.0));
                for (Client& other : clients_) {
                    const MapZone* zone = zone_at(other.state.position);
                    if (&other == &client || (zone != nullptr && zone->name == def->reward.clears_zone)) {
                        notify(other.entity, std::format("{} is clear for {} minutes", def->reward.clears_zone, minutes));
                    }
                }
            }
            if (!def->reward.buff.empty()) {
                // A quest's blessing (Flowers for Shmi's Grace of Shmi).
                TimedEffect blessing;
                blessing.id = "quest:" + def->id;
                blessing.name = def->reward.buff_name;
                blessing.remaining = blessing.duration = def->reward.buff_minutes * 60.0;
                for (const std::string& text : def->reward.buff) {
                    blessing.modifiers.push_back(parse_stat_modifier(text, def->id));
                }
                give_effect(client, std::move(blessing));
                notes.push_back("You feel " + def->reward.buff_name);
            }
            // City reputation: with the giver's town (a mission's: its target's).
            {
                std::optional<Vec3> from;
                if (def->mission) {
                    for (const QuestStep& step : def->steps) {
                        if (step.where) {
                            from = step.where;
                            break;
                        }
                    }
                } else {
                    const auto giver = std::find_if(quest_npcs_.begin(), quest_npcs_.end(),
                                                    [&](const net::QuestNpc& n) { return n.name == def->giver; });
                    if (giver != quest_npcs_.end()) from = giver->position;
                }
                if (const TownArea* town = from ? town_at(*from) : nullptr) {
                    earn_town_reputation(client, *town, quest_town_reputation(def->level, def->mission));
                }
            }
            // Gear awarded by a quest comes at the Mk appropriate to the quest's level
            // (matching mark_level / quartermaster_gear_mark so a player at the quest's
            // level can equip it immediately).
            const auto reward_mark = [&](const std::string& item_id) {
                const ItemDef* idef = config_.catalog ? config_.catalog->find(item_id) : nullptr;
                if (idef == nullptr) return 0;
                if (idef->kind == ItemKind::weapon || idef->kind == ItemKind::armor ||
                    idef->kind == ItemKind::deflector_shield || idef->kind == ItemKind::ship_part ||
                    is_line_garb(*idef)) {
                    return clamp_mark(def->level / 10);
                }
                return 0;
            };
            std::vector<std::string> given;  // the reward's items, a collection's piece as which
            for (const std::string& item : def->reward.items) {
                std::string piece = item;
                if (item.starts_with(collection_piece_prefix)) {
                    // A piece the player still needs of that collection (none once it's done).
                    piece = quest_book_->missing_piece(
                        std::string_view(item).substr(collection_piece_prefix.size()), client.quests,
                        [&](std::string_view def_id) { return held_count(client, std::string(def_id)); },
                        uint64_t(tick_) * 2654435761u + client.quests.size());
                    if (piece.empty()) continue;
                }
                give_item(client, piece, ItemGrade::standard, reward_mark(piece));
                given.push_back(piece);
                inventory = true;
            }
            std::vector<std::string> chosen;  // the reward the player chose, if it had a choice
            for (const auto& [quest, item] : effects.chosen) {
                if (quest == id) {
                    give_item(client, item, ItemGrade::standard, reward_mark(item));
                    chosen.push_back(item);
                    inventory = true;
                }
            }
            // Quest items have done their job (but not a collection's piece just given).
            for (const QuestStep& step : def->steps) {
                const ItemDef* item = config_.catalog ? config_.catalog->find(step.target) : nullptr;
                if (std::find(given.begin(), given.end(), step.target) != given.end()) continue;
                if (item != nullptr && item->kind == ItemKind::quest && held_count(client, step.target) > 0) {
                    take_items(client, step.target, held_count(client, step.target));
                    inventory = true;
                }
            }
            std::string reward;
            if (credits > 0) reward += std::format(" +{} Cr", credits);
            if (xp_paid > 0) reward += std::format(" +{} XP", xp_paid);
            if (def->reward.faction_points > 0) reward += std::format(" +{} FP", def->reward.faction_points);
            for (const std::string& item : given) reward += ", " + item_name(item);
            for (const std::string& item : chosen) reward += ", " + item_name(item);
            if (!def->badge.empty()) reward += ", " + def->badge;
            std::string line = (def->collection.empty() ? "Quest complete: " : "Collection complete: ") + def->title +
                               (reward.empty() ? "" : " (" + reward.substr(1) + ")");
            if (!def->done_text.empty() && !def->mission) {
                // Its last words in the comm window, as its steps' comms come:
                // from DoneFrom, else whoever last spoke over the comm, else the giver.
                std::string from = def->done_from;
                for (auto step = def->steps.rbegin(); from.empty() && step != def->steps.rend(); ++step) {
                    from = step->comm_from;
                }
                if (from.empty()) from = def->giver;
                hear({{def->id, from, def->done_text}});
            } else if (!def->done_text.empty()) {
                line = def->done_text + "\n" + line;
            }
            notes.push_back(std::move(line));
            say(std::format("{} completed {}", client.name, def->id));
            // The chain goes on by itself (the Legacy's hand-offs and comm-given quests).
            for (const std::string& next_id : def->next) {
                const QuestDef* next = quest_book_->find(next_id);
                if (next == nullptr) {
                    say(std::format("{} names Next = {}, which isn't a quest", def->id, next_id));
                    continue;
                }
                // A Next for the other side (or already taken) passes quietly.
                if (!quest_book_->open_to(*next, client.quests, &client.reputation)) continue;
                // One too far above them waits, as one whose prerequisites
                // aren't done (bug report 44): its giver, or whoever takes up
                // the chain again (regiver), has it once they're close enough.
                if (const int level = combat_level_of(client); !quest_level_met(*next, level)) {
                    const std::string& by = next->giver.empty() ? quest_book_->regiver(next->id) : next->giver;
                    notes.push_back(by.empty() ? std::format("{} waits until you're combat level {}", next->title,
                                                             quest_open_level(*next))
                                               : std::format("{} waits until you're combat level {}: then see {}",
                                                             next->title, quest_open_level(*next), by));
                    continue;
                }
                if (!quest_book_->can_accept(*next, client.quests, &client.reputation)) {
                    notify(client.entity, std::format("Make room in your journal to take on {}", next->title));
                    continue;
                }
                QuestEffects started = quest_book_->accept(client.quests, *next);
                for (const QuestEffects::Note& note : started.notes) notes.push_back(note.text);
                hear(started.comms);
                for (const QuestEffects::Ambush& ambush : started.ambushes) {
                    spring_ambush(client, ambush.quest_id, ambush.ambush);
                }
                for (const std::string& item : started.given) {
                    give_item(client, item);
                    notes.push_back("Received " + item_name(item));
                }
                granted = true;
            }
        }
        changed = changed || effects.changed || granted;
        if (!effects.changed && !inventory && !granted) {
            break;
        }
        // (Not the dead's: sent back by a death to a place they lie in, it
        // would move on, its ambush springing on no one.)
        QuestEffects more = client.life == Life::alive ? quest_book_->on_position(client.quests, client.state.position)
                                                       : QuestEffects{};
        QuestEffects held = quest_book_->on_inventory(
            client.quests, [&](const std::string& item) { return held_count(client, item); });
        more.notes.insert(more.notes.end(), held.notes.begin(), held.notes.end());
        more.completed.insert(more.completed.end(), held.completed.begin(), held.completed.end());
        more.changed = more.changed || held.changed;
        effects = std::move(more);
    }
    for (const std::string& instance : boarding) {
        // Off to an instance (docs/DUNGEONS.md, E1): the galaxy starts it and
        // sends the player and asks their group. If it can't, the step's to
        // be done again.
        if (on_enter_instance && on_enter_instance(client.entity, instance)) continue;
        quest_book_->rewind_instances(client.quests);
        notes.push_back("The trip is off: try again later");
        say(std::format("{} can't go to instance {}", client.name, instance));
        changed = true;
    }
    if (changed) {
        ++client.quest_rev;
        client.quest_sync_tick = 0;
        save_journal(client);
    }
    if (!notes.empty()) {
        // The newest few, newest last (a notice is one line).
        std::string text;
        for (size_t i = notes.size() > 2 ? notes.size() - 2 : 0; i < notes.size(); ++i) {
            text += (text.empty() ? "" : "  |  ") + notes[i];
        }
        notify(client.entity, text);
    }
    if (changed) settle_quest_steps(client);
}

void GameServer::offer_called_quests(Client& client) {
    if (quest_book_ == nullptr || config_.professions == nullptr || client.character == 0) return;
    for (const QuestDef& def : quest_book_->quests()) {
        if (def.calls.empty() && def.calls_any.first <= 0) continue;
        bool reached = std::all_of(def.calls.begin(), def.calls.end(), [&](const auto& call) {
            return profession_standing(*config_.professions, client.professions, call.first).level >= call.second;
        });
        if (reached && def.calls_any.first > 0) {
            // Any so many professions at the level (the Force: any two at
            // 100), not one this quest itself opens.
            int at_level = 0;
            for (const ProfessionProgress& p : client.professions) {
                const ProfessionDef* prof = config_.professions->find(p.id);
                if (prof != nullptr && !same_name(prof->unlock, def.id) &&
                    config_.professions->level_for(p.xp) >= def.calls_any.second) {
                    ++at_level;
                }
            }
            reached = at_level >= def.calls_any.first;
        }
        if (!reached || !quest_book_->open_to(def, client.quests, &client.reputation)) continue;
        if (!quest_book_->can_accept(def, client.quests, &client.reputation)) {
            notify(client.entity, std::format("Make room in your journal to take on {}", def.title));
            continue;
        }
        say(std::format("{} is called to {}", client.name, def.id));
        apply_quests(client, quest_book_->accept(client.quests, def));
    }
}

void GameServer::resume_hand_offs(Client& client) {
    if (quest_book_ == nullptr || client.character == 0) return;
    const int level = combat_level_of(client);
    for (const QuestDef* def : quest_book_->missed_hand_offs(client.quests, &client.reputation, level)) {
        if (!quest_book_->can_accept(*def, client.quests, &client.reputation, level)) continue;
        say(std::format("{} picks up {}, a hand-off they missed", client.name, def->id));
        apply_quests(client, quest_book_->accept(client.quests, *def));
    }
}

void GameServer::offer_starting_quests(Client& client) {
    if (quest_book_ == nullptr || client.character == 0) return;
    for (const QuestDef& def : quest_book_->quests()) {
        if (!def.start || !quest_book_->open_to(def, client.quests, &client.reputation) ||
            !quest_book_->can_accept(def, client.quests, &client.reputation)) {
            continue;
        }
        say(std::format("{} starts with {}", client.name, def.id));
        apply_quests(client, quest_book_->accept(client.quests, def));
    }
}

void GameServer::settle_quest_steps(Client& client) {
    // (Each settled step can start another that's settled already: a few deep at most.)
    if (quest_book_ == nullptr || settle_depth_ >= 8) return;
    std::vector<std::pair<std::string, std::string>> events;
    for (const QuestProgress& p : client.quests) {
        const QuestDef* def = p.done ? nullptr : quest_book_->find(p.id);
        if (def == nullptr || p.step >= int(def->steps.size())) continue;
        const QuestStep& step = def->steps[size_t(p.step)];
        if (step.kind != QuestStepKind::event) continue;
        if (same_name(step.target, "learn") && !step.detail.empty()) {
            // Known already: a perk of that profession, or that perk.
            for (const ProfessionProgress& known : client.professions) {
                const bool perk = std::find(known.perks.begin(), known.perks.end(), step.detail) != known.perks.end();
                if (perk || (same_name(known.id, step.detail) && !known.perks.empty())) {
                    events.emplace_back("learn", known.id + "," + step.detail);
                    break;
                }
            }
        } else if (same_name(step.target, "equip") && client.loadout < client.char_loadouts.size()) {
            events.emplace_back("equip", loadout_tags(client, client.char_loadouts[client.loadout]));
        }
    }
    ++settle_depth_;
    for (const auto& [name, detail] : events) quest_event(client, name, detail);
    --settle_depth_;
}

void GameServer::save_journal(Client& client) {
    if (store_ == nullptr || client.character == 0) return;
    std::vector<QuestProgress> kept;
    for (const QuestProgress& p : client.quests) {
        if (job_of_quest(p.id) == 0) kept.push_back(p);
    }
    // In an instance, saved as if out of it (as its saved place is its
    // exit): if the player's next back elsewhere, the steps that sent them
    // in are to be done again. An escape (its step done) keeps them on.
    if (config_.instance && quest_book_ != nullptr) quest_book_->rewind_instances(kept);
    try {
        store_->save_quests(client.character, kept);
    } catch (const std::exception& error) {
        say(std::format("quest save error for {}: {}", client.name, error.what()));
    }
}

void GameServer::quest_kill(uint32_t killer, const KillTags& tags, Vec3 at) {
    Client* client = find(killer);
    if (client == nullptr || quest_book_ == nullptr || client->quests.empty()) return;
    apply_quests(*client, quest_book_->on_kill(client->quests, tags, at,
                                               [&](std::string_view item) {
                                                   return held_count(*client, std::string(item));
                                               }));
}

void GameServer::loadout_quest_events(Client& client, const CharacterLoadout& saved) {
    if (quest_book_ == nullptr || client.quests.empty() || config_.catalog == nullptr) return;
    quest_event(client, "equip", loadout_tags(client, saved));
    if (!saved.appearance_ids.empty()) quest_event(client, "override");
}

std::string GameServer::loadout_tags(const Client& client, const CharacterLoadout& saved) const {
    std::string tags;
    if (config_.catalog == nullptr) return tags;
    const auto tag = [&](const std::string& t) {
        if (t.empty() || ("," + tags + ",").find("," + t + ",") != std::string::npos) return;
        tags += (tags.empty() ? "" : ",") + t;
    };
    bool armored = false;
    const auto look_at = [&](uint64_t id) {
        if (id == 0) return;
        const auto it = std::find_if(client.items.begin(), client.items.end(),
                                     [&](const ItemInstance& inst) { return inst.id == id; });
        const ItemDef* def = it == client.items.end() ? nullptr : config_.catalog->find(it->def_id);
        if (def == nullptr) return;
        if (config_.professions != nullptr) {
            if (const ProfessionDef* used = mark_profession(*config_.professions, *def)) tag(used->id);
        }
        if (def->kind == ItemKind::weapon) tag("weapon");
        if (def->kind == ItemKind::armor) {
            tag("armor");
            armored = true;
        }
        if (def->kind == ItemKind::deflector_shield) tag("shield");
        if (def->kind == ItemKind::clothing) tag("clothing");
        if (def->kind == ItemKind::vehicle) tag("mount");
    };
    look_at(saved.primary_id);
    look_at(saved.sidearm_id);
    look_at(saved.secondary_id);
    for (const auto& [slot, id] : saved.gear_ids) look_at(id);
    if (!armored) tag("unarmored");
    return tags;
}

std::string GameServer::terminal_kind_of(const std::string& name) const {
    for (const net::MissionTerminal& t : mission_terminals_) {
        if (t.name != name) continue;
        if (t.kind.empty()) return "general";
        // (Either side's work is a faction's: a step may ask for any.)
        return faction_terminal_side(t.kind) != nullptr ? t.kind + ",faction" : t.kind;
    }
    return "general";
}

std::optional<Vec3> GameServer::event_place(const QuestStep& step, Vec3 from, int done) const {
    std::optional<Vec3> best;
    double nearest = 1e300;
    const std::vector<Vec3> places = event_places(step);
    for (size_t i = 0; i < places.size(); ++i) {
        if (QuestBook::object_used(done, int(i))) continue;
        if (const double d = flat_distance(places[i], from); d < nearest) {
            nearest = d;
            best = places[i];
        }
    }
    return best;
}

int GameServer::event_place_at(const QuestStep& step, Vec3 at) const {
    // (A service's reach is a few metres; a little more for the lag.)
    constexpr double reach = 8.0;
    int best = -1;
    double nearest = reach;
    const std::vector<Vec3> places = event_places(step);
    for (size_t i = 0; i < places.size(); ++i) {
        if (const double d = flat_distance(places[i], at); d <= nearest) {
            nearest = d;
            best = int(i);
        }
    }
    return best;
}

std::vector<Vec3> GameServer::event_places(const QuestStep& step) const {
    const std::string& name = step.target;
    const std::string& detail = step.detail;
    std::vector<Vec3> places;
    const auto consider = [&](Vec3 at) { places.push_back(at); };
    // A vendor or service point of `kind` (and, if `tag` is given, with it
    // among its detail's: a trainer's professions).
    const auto vendors = [&](std::string_view kind, std::string_view tag = {}) {
        for (const net::Vendor& v : vendors_) {
            if (v.kind == kind && (tag.empty() || detail_matches(tag, v.detail))) consider(v.position);
        }
    };
    if (name == "sell") {
        vendors(detail.empty() ? "junk_dealer" : detail);
    } else if (name == "buy") {
        if (detail == "quartermaster") {
            for (const net::Quartermaster& q : quartermasters_) consider(q.position);
        } else if (detail == faction_quartermaster_tag) {
            for (const net::Quartermaster& q : quartermasters_) {
                const std::string side = normalize_faction(q.faction);
                if (q.town.empty() && std::find(war_factions.begin(), war_factions.end(), side) != war_factions.end()) {
                    consider(q.position);
                }
            }
        } else {
            vendors(detail == "garage" ? "garage" : "gear_vendor");
        }
    } else if (name == "bank" || name == "bazaar") {
        vendors(name);
    } else if (name == "heal") {
        vendors("clinic");
    } else if (name == "bind") {
        vendors("cloning");
    } else if (name == "learn" && !detail.empty()) {
        vendors("trainer", detail);
    } else if (name == "travel") {
        if (detail != "starport" && detail != "offworld") vendors("travel");
        if (detail != "shuttle") vendors("starport");
    } else if (name == "open" && (detail == "bazaar" || detail == "data_terminal")) {
        vendors(detail);
    } else if (name == "queue") {
        const bool space = detail == "space";
        for (const net::Recruiter& r : recruiters_) {
            if (detail.empty() || r.kind == net::Recruiter::both || (r.kind == net::Recruiter::space) == space) {
                consider(r.position);
            }
        }
    } else if (name == "mission") {
        for (const net::MissionTerminal& t : mission_terminals_) {
            if (detail.empty() || detail_matches(detail, terminal_kind_of(t.name))) consider(t.position);
        }
    }
    return places;
}

void GameServer::quest_event(Client& client, const std::string& name, const std::string& detail) {
    if (quest_book_ == nullptr || client.quests.empty()) return;
    // (An EachPlace step's place: the one the player stands at, bug report 239.)
    apply_quests(client, quest_book_->on_event(client.quests, name, detail, [&](const QuestStep& step) {
        return event_place_at(step, client.state.position);
    }));
}

bool GameServer::quest_battle(const std::string& name, bool space, bool won) {
    for (Client& client : clients_) {
        if (client.name == name) {
            if (quest_book_ != nullptr && !client.quests.empty()) {
                apply_quests(client, quest_book_->on_battle(client.quests, space, won));
            }
            if (space && !space_standing_group_.empty() && config_.catalog != nullptr) {
                // A pilot's work for the planet's power (Tatooine's: Jabba's).
                if (const ReputationGroup* group = config_.catalog->group(space_standing_group_)) {
                    earn_reputation(client, group_reputation_key(group->id), group->name,
                                    won ? space_standing_win_ : space_standing_loss_);
                }
            }
            return true;
        }
    }
    return false;
}

void GameServer::check_quest_positions() {
    if (quest_book_ == nullptr) return;
    for (Client& client : clients_) {
        // Collections (docs/THEMEPARKS.md, T6): their slots in the journal
        // once open, and done once their slots are, after each change.
        // A faction quartermaster step's waypoint follows the side they stand
        // best with (bug report 261): the log is sent again when that changes.
        if (const uint8_t sides = best_war_sides(client.reputation); sides != client.quest_war_sides) {
            client.quest_war_sides = sides;
            if (!client.quests.empty()) {
                ++client.quest_rev;
                client.quest_sync_tick = 0;
            }
        }
        if (client.settled_quest_rev != client.quest_rev) {
            client.settled_quest_rev = client.quest_rev;
            QuestEffects settled = quest_book_->settle(client.quests, &client.reputation);
            if (settled.changed) apply_quests(client, std::move(settled));  // (it looks again after, once)
        }
        // What's carried changed (looted, bought, sold): collect steps, and
        // the counts the log shows.
        if (client.inventory_rev != client.quest_inventory_rev) {
            client.quest_inventory_rev = client.inventory_rev;
            if (!client.quests.empty()) {
                ++client.quest_rev;
                client.quest_sync_tick = 0;
                QuestEffects held = quest_book_->on_inventory(
                    client.quests, [&](const std::string& item) { return held_count(client, item); });
                if (held.changed) {
                    apply_quests(client, std::move(held));
                }
            }
        }
        if (!client.quests.empty() && client.life == Life::alive) {
            // (From where it last looked, unless the player was moved there: respawned, travelled.)
            const Vec3 at = client.state.position;
            const bool walked = client.quest_from && std::hypot(at.x - client.quest_from->x, at.z - client.quest_from->z) < 60;
            QuestEffects effects = quest_book_->on_position(client.quests, at, walked ? &*client.quest_from : nullptr);
            client.quest_from = at;
            if (effects.changed) {
                apply_quests(client, std::move(effects));
            }
        } else {
            client.quest_from.reset();
        }
        if (!client.quests.empty()) {
            QuestEffects clock = quest_book_->tick(client.quests, perk_clock());  // (the server's seconds)
            if (clock.changed) {
                apply_quests(client, std::move(clock));
            }
        }
        // Where each running clock started (after the tick: a timeout's ambush has looked).
        std::erase_if(client.quest_clock_at, [&](const auto& entry) {
            return std::none_of(client.quests.begin(), client.quests.end(), [&](const QuestProgress& p) {
                return !p.done && p.deadline != 0 && p.id == entry.first;
            });
        });
        for (const QuestProgress& p : client.quests) {
            if (!p.done && p.deadline != 0) client.quest_clock_at.try_emplace(p.id, client.state.position);
        }
        update_ambushes(client);
        update_escorts(client);
    }
}

void GameServer::spring_ambush(Client& client, const std::string& quest_id, const QuestAmbush& ambush) {
    if (!on_spawn_ambush || ambush.empty() || client.life != Life::alive) return;
    AmbushRun run;
    run.quest_id = quest_id;
    run.ambush = ambush;
    run.waves_left = ambush.waves - 1;
    run.at = client.state.position;
    run.started = perk_clock();
    run.entities = on_spawn_ambush(ambush.type, ambush.count, run.at, client.entity, false);
    if (run.entities.empty()) {
        say(std::format("{}: no creature or bandit type {} to ambush with", quest_id, ambush.type));
        return;
    }
    notify(client.entity, ambush.waves > 1 ? std::format("Ambush! ({} waves)", ambush.waves) : "Ambush!");
    client.ambushes.push_back(std::move(run));
}

void GameServer::turn_on(Client& client, const std::string& quest_id, const net::QuestNpc& npc,
                         const std::string& type) {
    if (!on_spawn_ambush || client.life != Life::alive) return;
    const MoveState* where = state_of(npc.entity);
    AmbushRun run;
    run.quest_id = quest_id;
    run.ambush = {type, 1, 1};
    run.at = where ? where->position : npc.position;
    run.started = perk_clock();
    run.entities = on_spawn_ambush(type, 1, run.at, client.entity, true);
    if (run.entities.empty()) {
        say(std::format("{}: no creature or bandit type {} for {} to turn into", quest_id, type, npc.name));
        return;
    }
    run.hidden_npc = npc.entity;
    client.hidden_npcs.push_back(npc.entity);
    notify(client.entity, npc.name + " turns on you!");
    client.ambushes.push_back(std::move(run));
}

void GameServer::update_ambushes(Client& client) {
    const double now = perk_clock();
    std::erase_if(client.ambushes, [&](AmbushRun& run) {
        const bool any_alive = std::any_of(run.entities.begin(), run.entities.end(), [&](uint32_t entity) {
            const auto info = npc_info(entity);
            return info && info->life == Life::alive;
        });
        const bool left_behind = flat_distance(run.at, client.state.position) > ambush_leash;
        if (!any_alive && run.waves_left > 0 && !left_behind && client.life == Life::alive) {
            // The next wave, round where the player is now.
            --run.waves_left;
            std::vector<uint32_t> more = on_spawn_ambush ? on_spawn_ambush(run.ambush.type, run.ambush.count,
                                                                            client.state.position, client.entity,
                                                                            false)
                                                         : std::vector<uint32_t>{};
            run.entities.insert(run.entities.end(), more.begin(), more.end());
            notify(client.entity, run.waves_left > 0 ? std::format("Another wave! ({} more after it)", run.waves_left)
                                                     : "Another wave! (the last)");
            return false;
        }
        if (!any_alive && run.cleared_at < 0) run.cleared_at = now;
        const bool done = (run.cleared_at >= 0 && now - run.cleared_at > ambush_corpses) ||
                          now - run.started > ambush_lasts || left_behind;
        if (done && on_retire_mark) on_retire_mark(run.entities);
        if (done && run.hidden_npc != 0) std::erase(client.hidden_npcs, run.hidden_npc);
        return done;
    });
}

void GameServer::retire_ambushes(const Client& client) {
    for (const EscortRun& run : client.escorts) {
        if (run.entity != 0) remove_npc(run.entity);
    }
    if (!on_retire_mark) return;
    for (const AmbushRun& run : client.ambushes) on_retire_mark(run.entities);
}

void GameServer::spawn_escortee(EscortRun& run, const QuestStep& step) {
    // Their look: the hub's (Hub adds every escort step's Follower).
    uint16_t look = 0;
    if (const auto it = std::find(looks_.begin(), looks_.end(), step.look); it != looks_.end()) {
        look = uint16_t(it - looks_.begin() + 1);
    }
    Vec3 at = step.spots.empty() ? Vec3{} : step.spots.front();
    if (!step.spot_heights) {
        at.y = world_.terrain().height_at(at.x, at.z) + 2;  // on what stands there (add_combat_npc)
    }
    NpcCombatSpec spec;
    spec.actor_kind = 4;  // a friend's (as a companion is): the client draws and names them so
    spec.max_health = step.health > 0 ? step.health : escort_default_health;
    spec.walk_speed = 2.2;
    spec.run_speed = 6.0;
    const double yaw = step.where ? std::atan2(-(step.where->x - at.x), -(step.where->z - at.z)) : 0.0;
    run.entity = add_combat_npc(step.npc, at, yaw, look, spec, 0);
    run.left_since = -1;
}

void GameServer::update_escorts(Client& client) {
    if (quest_book_ == nullptr) return;
    const double now = perk_clock();
    // The escort steps under way here, and their people out for them.
    struct Wanted {
        std::string id;
        int step;
        bool following;
    };
    std::vector<Wanted> wanted;
    for (const QuestProgress& p : client.quests) {
        const QuestDef* def = p.done ? nullptr : quest_book_->find(p.id);
        if (def == nullptr || p.step >= int(def->steps.size())) continue;
        const QuestStep& step = def->steps[size_t(p.step)];
        if (step.kind == QuestStepKind::escort && quest_book_->here(step)) {
            wanted.push_back({p.id, p.step, QuestBook::escort_following(p)});
        }
    }
    std::erase_if(client.escorts, [&](const EscortRun& run) {
        const bool still = std::any_of(wanted.begin(), wanted.end(),
                                       [&](const Wanted& w) { return w.id == run.quest_id && w.step == run.step; });
        if (!still && run.entity != 0) remove_npc(run.entity);  // done (arrived), abandoned, or moved on
        return !still;
    });
    for (const Wanted& w : wanted) {
        const QuestDef* def = quest_book_->find(w.id);
        const QuestStep& step = def->steps[size_t(w.step)];
        auto it = std::find_if(client.escorts.begin(), client.escorts.end(),
                               [&](const EscortRun& run) { return run.quest_id == w.id && run.step == w.step; });
        if (it == client.escorts.end()) {
            client.escorts.push_back({w.id, w.step});
            it = client.escorts.end() - 1;
        }
        EscortRun& run = *it;
        Npc* npc = run.entity != 0 ? find_npc(run.entity) : nullptr;
        if (run.entity != 0 && (npc == nullptr || npc->life != Life::alive)) {
            // Killed: they lie a moment, then wait at the start again.
            if (npc != nullptr) remove_npc(run.entity);
            run.entity = 0;
            run.respawn_at = now + escort_respawn_seconds;
            if (w.following) {
                apply_quests(client, quest_book_->on_escort(client.quests, w.id, EscortEvent::killed));
                return;  // (the journal changed under us: the rest next time)
            }
            continue;
        }
        if (run.entity == 0) {
            if (now >= run.respawn_at) spawn_escortee(run, step);
            continue;
        }
        const Vec3 me = npc->state.position;
        const Vec3 player = client.state.position;
        const double apart = std::hypot(me.x - player.x, me.z - player.z);
        MoveInput input;
        input.yaw = npc->state.yaw;
        if (!w.following) {
            // Waiting where the step starts, for the player to come for them.
            npc->input = input;
            if (client.life == Life::alive && apart <= escort_meet_reach) {
                apply_quests(client, quest_book_->on_escort(client.quests, w.id, EscortEvent::met));
                return;
            }
            continue;
        }
        if (step.where && std::hypot(me.x - step.where->x, me.z - step.where->z) <= step.radius) {
            apply_quests(client, quest_book_->on_escort(client.quests, w.id, EscortEvent::arrived));
            return;  // (their NPC goes with the step, above, next time)
        }
        // Left behind: the player fell, or went on too far, for a while.
        if (client.life != Life::alive || apart > escort_leash) {
            if (run.left_since < 0) run.left_since = now;
            if (now - run.left_since >= escort_left_seconds) {
                remove_npc(run.entity);
                run.entity = 0;
                run.respawn_at = now + 1;
                apply_quests(client, quest_book_->on_escort(client.quests, w.id, EscortEvent::left));
                return;
            }
        } else {
            run.left_since = -1;
        }
        // Following: at the player's side, walking when they walk, running to catch up.
        if (client.life == Life::alive && apart > 2.5) {
            input.yaw = float(std::atan2(-(player.x - me.x), -(player.z - me.z)));
            input.forward = 127;
            if (apart > 6) input.buttons = MoveInput::sprint;
        }
        npc->input = input;
        npc->pose = 0;
    }
}

void GameServer::handle_quest_request(Client& client, const net::QuestRequest& request) {
    // A gate's panel (docs/DUNGEONS.md, E4): "gate:<index>", quests or none.
    if (request.action == net::QuestRequest::use && request.quest_id.starts_with("gate:")) {
        if (client.life != Life::alive || conquest_) return;
        try {
            // (A keypad's number comes as the target.)
            use_gate_panel(client, size_t(std::stoul(request.quest_id.substr(5))),
                           int(std::min<uint32_t>(request.target, 99999999)));
        } catch (const std::exception&) {
        }
        return;
    }
    if (quest_book_ == nullptr || conquest_) return;
    // A city battle's area, forming or live: its town's people and terminals
    // are put away (the client hides their prompts), so talking to them, a
    // mission terminal and taking what one offered are refused, and it says
    // so. What isn't the town's still answers: a quest's objects (a wreck
    // mission's wreck out in the area was silently ignored: bug report 193),
    // an item used on a creature or bandit, and the log's abandon, skip and
    // reward choice.
    if (war_zone(client.state.position)) {
        bool towns = request.action == net::QuestRequest::talk || request.action == net::QuestRequest::terminal ||
                     request.action == net::QuestRequest::accept;
        if (request.action == net::QuestRequest::apply) {
            towns = std::any_of(quest_npcs_.begin(), quest_npcs_.end(),
                                [&](const net::QuestNpc& n) { return n.entity == request.target; });
        }
        if (towns) {
            notify(client.entity, "The town's services are closed during the battle.");
            return;
        }
    }
    const auto held = [&](const std::string& item) { return held_count(client, item); };
    switch (request.action) {
    case net::QuestRequest::talk: {
        const auto npc = std::find_if(quest_npcs_.begin(), quest_npcs_.end(),
                                      [&](const net::QuestNpc& n) { return n.entity == request.target; });
        if (npc == quest_npcs_.end() || client.life != Life::alive) return;
        if (std::find(client.hidden_npcs.begin(), client.hidden_npcs.end(), npc->entity) !=
            client.hidden_npcs.end()) {
            return;  // turned on this player: not there to talk to
        }
        const MoveState* where = state_of(npc->entity);
        if (flat_distance(where ? where->position : npc->position, client.state.position) > talk_reach) return;
        // Someone who turns on the player (QuestStep::turns): when the talk
        // finishes their step, or again while the fight after it waits.
        std::vector<std::pair<std::string, std::string>> turning;  // (quest id, type)
        const auto turns_here = [&](const QuestDef& def, int step) -> const std::string* {
            if (step < 0 || step >= int(def.steps.size())) return nullptr;
            const QuestStep& s = def.steps[size_t(step)];
            return s.kind == QuestStepKind::talk_to && !s.turns.empty() && same_name(s.npc, npc->name) ? &s.turns
                                                                                                         : nullptr;
        };
        std::vector<std::pair<std::string, int>> before;
        for (const QuestProgress& p : client.quests) {
            if (p.done) continue;
            const QuestDef* def = quest_book_->find(p.id);
            if (def == nullptr) continue;
            before.emplace_back(p.id, p.step);
            const bool fighting = std::any_of(client.ambushes.begin(), client.ambushes.end(),
                                              [&](const AmbushRun& run) { return run.hidden_npc == npc->entity; });
            if (const std::string* type = turns_here(*def, p.step - 1); type && !fighting) {
                turning.emplace_back(p.id, *type);  // turned before, and got away: again
            }
        }
        QuestEffects talk_fx = quest_book_->on_talk(client.quests, npc->name, held);
        // (A talk that finished a quest or moved one on, offering nothing,
        // closes the offers: no "no more work" from a regiver mid-chain.)
        bool completed_here = !talk_fx.completed.empty();
        for (const auto& [id, step] : before) {
            const auto p = std::find_if(client.quests.begin(), client.quests.end(),
                                        [&](const QuestProgress& q) { return q.id == id; });
            if (p == client.quests.end() || p->step == step) continue;
            completed_here = true;
            if (const std::string* type = turns_here(*quest_book_->find(id), step)) turning.emplace_back(id, *type);
        }
        apply_quests(client, std::move(talk_fx));
        for (const auto& [id, type] : turning) turn_on(client, id, *npc, type);
        if (!turning.empty()) break;
        if (npc->giver) {
            client.offers.clear();
            const int level = combat_level_of(client);  // (work too far above it isn't offered yet)
            for (const QuestDef* def : quest_book_->offered_by(npc->name, client.quests, &client.reputation, level)) {
                client.offers.push_back(def->id);
            }
            client.offer_source = npc->name;
            client.offer_bonus = 0;
            client.offer_note = client.offers.empty()
                                    ? (completed_here ? std::string("__completed__")
                                                      : quest_book_->why_none(npc->name, client.quests,
                                                                              &client.reputation, level))
                                    : "";
            ++client.offer_serial;
            ++client.quest_rev;
            client.quest_sync_tick = 0;
        }
        break;
    }
    case net::QuestRequest::terminal: {
        if (client.life != Life::alive) return;
        size_t index = request.target;
        double bonus = 0;  // (a city's Improved Job Market)
        if (request.target == net::QuestRequest::city_terminal) {
            // A player city's: the nearest town's terminal of its kind's work,
            // used where it stands (docs/HOUSING.md, Civic structures).
            uint64_t structure = 0, piece = 0;
            if (std::sscanf(request.quest_id.c_str(), "%llu %llu", reinterpret_cast<unsigned long long*>(&structure),
                            reinterpret_cast<unsigned long long*>(&piece)) != 2) {
                return;
            }
            const CityMissionTerminal city = city_mission_terminal(structure, piece);
            if (city.why == "That isn't here.") return;
            if (flat_distance(city.position, client.state.position) > city_mission_terminal_reach + 1.5 ||
                std::abs(city.position.y - client.state.position.y) > 3) {
                return;
            }
            if (!city.why.empty()) {
                notify(client.entity, city.why);
                return;
            }
            index = city.mirror;
            if (const CitySpecialization* spec = specialization_at(city.position, "improved_job_market")) {
                bonus = spec->value;
            }
        } else if (index >= mission_terminals_.size() ||
                   flat_distance(mission_terminals_[index].position, client.state.position) >
                       mission_terminals_[index].radius + 1.5) {
            return;
        }
        const net::MissionTerminal& terminal = mission_terminals_[index];
        client.offers.clear();
        client.job_offers.clear();
        client.offer_note.clear();
        if (terminal.kind.empty() || terminal.kind == "general") {
            for (const QuestDef* def : quest_book_->missions(tick_ / config_.tick_rate, client.quests, 6,
                                                             &terminal.position, combat_level_of(client))) {
                client.offers.push_back(def->id);
            }
        } else {
            // A profession's terminal: jobs made for whoever asks, and the same
            // ones again until the window turns (ServerConfig::job_offer_window).
            const double span = config_.job_offer_window;
            const uint64_t window = span > 0 ? uint64_t(double(tick_) / config_.tick_rate / span) : uint64_t(tick_);
            std::erase_if(client.job_windows,
                          [&](const Client::JobWindow& w) { return span <= 0 || w.window != window; });
            const auto kept = std::find_if(client.job_windows.begin(), client.job_windows.end(),
                                           [&](const Client::JobWindow& w) { return w.terminal == index; });
            if (kept != client.job_windows.end()) {
                client.job_offers = kept->jobs;
                for (const Job& j : client.job_offers) client.offers.push_back(j.quest.id);
                client.offer_note = kept->jobs.empty() && kept->note.empty()
                                        ? std::format("{} has no more work for you for now.", terminal.name)
                                        : kept->note;
            } else {
                offer_jobs(client, terminal);
                if (span > 0) client.job_windows.push_back({index, window, client.job_offers, client.offer_note});
            }
        }
        client.offer_source = terminal.name;
        client.offer_bonus = bonus;
        ++client.offer_serial;
        ++client.quest_rev;
        client.quest_sync_tick = 0;
        break;
    }
    case net::QuestRequest::accept: {
        if (std::find(client.offers.begin(), client.offers.end(), request.quest_id) == client.offers.end()) return;
        if (job_of_quest(request.quest_id) != 0) {
            accept_job(client, request.quest_id);
            break;
        }
        const QuestDef* def = quest_book_->find(request.quest_id);
        const int level = combat_level_of(client);
        if (def != nullptr && !quest_level_met(*def, level)) {
            // (Offered at a higher level: their gear's changed since.)
            notify(client.entity, std::format("{} needs combat level {}", def->title, quest_open_level(*def)));
            return;
        }
        // (A Courier takes one more: docs/TAILORING.md.)
        const int more = wears_garb(client, "courier") ? courier_missions : 0;
        if (def == nullptr || !quest_book_->can_accept(*def, client.quests, &client.reputation, level, more)) {
            notify(client.entity, def && def->mission ? std::format("You can take at most {} missions at a time",
                                                                    max_active_missions + more)
                                                      : "You can't take that quest now");
            return;
        }
        std::erase(client.offers, request.quest_id);
        apply_quests(client, quest_book_->accept(client.quests, *def));
        if (def->mission) note_city_mission(client, def->id);
        // A chain quest taken back from its regiver: its first step's talk
        // (to them, Zef Ando) is this one.
        if (def->giver.empty() && !def->steps.empty() && def->steps[0].kind == QuestStepKind::talk_to &&
            same_name(def->steps[0].npc, client.offer_source) &&
            same_name(quest_book_->regiver(def->id), client.offer_source)) {
            apply_quests(client, quest_book_->on_talk(client.quests, client.offer_source, held));
        }
        if (def->mission) quest_event(client, "mission", terminal_kind_of(client.offer_source));
        break;
    }
    case net::QuestRequest::abandon: {
        if (const Job* job = find_job(client, request.quest_id)) {
            abandon_job(client, job->id);
            break;
        }
        const QuestDef* def = quest_book_->find(request.quest_id);
        QuestEffects effects = quest_book_->abandon(client.quests, request.quest_id);
        if (effects.changed) release_city_quest(client.character, request.quest_id);  // (H12: its slot free again)
        if (def != nullptr && effects.changed) {
            for (const QuestStep& step : def->steps) {
                const ItemDef* item = config_.catalog ? config_.catalog->find(step.target) : nullptr;
                if (item != nullptr && item->kind == ItemKind::quest && held_count(client, step.target) > 0) {
                    take_items(client, step.target, held_count(client, step.target));
                }
            }
        }
        apply_quests(client, std::move(effects));
        break;
    }
    case net::QuestRequest::open: {
        // A screen the client opened: only these count (nothing in them is worth faking).
        static const std::array<std::string_view, 13> screens = {
            "map", "datapad", "inventory", "loadouts", "professions", "log", "chat", "newsnet",
            "data_terminal", "war_terminal", "options", "info_terminal", "bazaar"};
        if (std::find(screens.begin(), screens.end(), request.quest_id) == screens.end()) return;
        quest_event(client, "open", request.quest_id);
        break;
    }
    case net::QuestRequest::skip: {
        apply_quests(client, quest_book_->skip(client.quests, request.quest_id));
        break;
    }
    case net::QuestRequest::choose: {
        apply_quests(client, quest_book_->choose(client.quests, request.quest_id, int(request.target)));
        break;
    }
    case net::QuestRequest::use: {
        if (client.life != Life::alive) return;
        if (Job* job = find_job(client, request.quest_id)) {
            use_job_object(client, *job, int(request.target));
            break;
        }
        // An object that needs items (the Sarlacc's livers): say so.
        for (const QuestProgress& p : client.quests) {
            if (p.done || p.id != request.quest_id) continue;
            const QuestDef* def = quest_book_->find(p.id);
            if (def == nullptr || p.step >= int(def->steps.size())) break;
            const auto [item, count] = QuestBook::object_needs(def->steps[size_t(p.step)], int(request.target));
            if (!item.empty() && held_count(client, item) < count) {
                notify(client.entity, count > 1 ? std::format("You need {} x{}", item_name(item), count)
                                                : "You need the " + item_name(item));
                return;
            }
            break;
        }
        apply_quests(client, quest_book_->on_use(client.quests, request.quest_id, int(request.target),
                                                 client.state.position, [&](std::string_view item) {
                                                     return held_count(client, std::string(item));
                                                 }));
        break;
    }
    case net::QuestRequest::apply: {
        if (client.life != Life::alive) return;
        handle_quest_apply(client, request.quest_id, request.target);
        break;
    }
    }
}

void GameServer::handle_quest_apply(Client& client, const std::string& quest_id, uint32_t target) {
    const auto progress = std::find_if(client.quests.begin(), client.quests.end(),
                                       [&](const QuestProgress& p) { return !p.done && p.id == quest_id; });
    const QuestDef* def = progress != client.quests.end() ? quest_book_->find(quest_id) : nullptr;
    if (def == nullptr || progress->step >= int(def->steps.size())) return;
    const QuestStep& step = def->steps[size_t(progress->step)];
    if (step.kind != QuestStepKind::apply) return;
    // Who: a quest person, or a creature or bandit, alive and in reach.
    std::string person;
    std::optional<KillTags> tags;
    Vec3 where;
    const auto npc = std::find_if(quest_npcs_.begin(), quest_npcs_.end(),
                                  [&](const net::QuestNpc& n) { return n.entity == target; });
    if (npc != quest_npcs_.end()) {
        person = npc->name;
        const MoveState* state = state_of(npc->entity);
        where = state ? state->position : npc->position;
    } else if (const Npc* other = find_npc(target);
               other != nullptr && other->life == Life::alive && other->actor_kind >= 2 && kill_tags_of) {
        tags = kill_tags_of(target);
        if (tags->type_id.empty()) return;
        where = other->state.position;
    } else if (other != nullptr && other->life == Life::alive && other->actor_kind == 1 && other->name == "Citizen") {
        tags = KillTags{.type_id = quest_citizens};  // a town's wandering people (On = citizen)
        where = other->state.position;
    } else {
        return;
    }
    if (flat_distance(where, client.state.position) > talk_reach) return;
    if (held_count(client, step.target) < 1) {
        notify(client.entity, "You need the " + item_name(step.target));
        return;
    }
    const std::string key = std::format("{}#{}", quest_id, progress->step);
    if (tags && client.quest_applied[key].contains(target)) {
        notify(client.entity, "You've already done that one");
        return;
    }
    // Whether it counts, first: a creature it defeats dies before the step
    // moves on (its kill can't count for the next step too).
    // A townsperson who turns the player in (Caught): one in caught_chance,
    // each the same for this player and quest (it can't be tried again).
    bool caught = false;
    if (tags && tags->type_id == quest_citizens && step.caught_chance > 0) {
        const uint64_t roll = std::hash<std::string>{}(std::format("{}#{}#{}", quest_id, target, client.entity));
        caught = double(roll % 10000) / 10000.0 < step.caught_chance;
    }
    std::vector<QuestProgress> trial = client.quests;
    if (!quest_book_->on_apply(trial, quest_id, person, tags ? &*tags : nullptr, where, caught).changed) {
        notify(client.entity, "That's not what the " + item_name(step.target) + " is for");
        return;
    }
    const bool defeats = tags && step.defeats;
    std::erase_if(client.quest_applied, [&](const auto& entry) {
        return entry.first.starts_with(quest_id + "#") && entry.first != key;
    });
    if (tags) client.quest_applied[key].insert(target);
    if (defeats) {
        if (Npc* other = find_npc(target)) {
            damage_npc(*other, other->health * 1000 + 1e6, DamageType::electro, client.entity);
        }
    }
    apply_quests(client, quest_book_->on_apply(client.quests, quest_id, person, tags ? &*tags : nullptr, where, caught));
}

std::string GameServer::step_text(const QuestStep& step) const {
    if (!step.text.empty()) return step.text;
    switch (step.kind) {
    case QuestStepKind::go_to: return "Travel to the marked location";
    case QuestStepKind::kill: return "Kill " + step.target;
    case QuestStepKind::collect: return "Collect " + item_name(step.target);
    case QuestStepKind::talk_to: return "Talk to " + step.npc;
    case QuestStepKind::deliver: return "Bring " + item_name(step.target) + " to " + step.npc;
    case QuestStepKind::event: return "Do: " + step.target;
    case QuestStepKind::use: return "Use the " + step.target;
    case QuestStepKind::battle:
        return std::format("{} a {} battle{}", step.win ? "Win" : "Fight", step.target,
                           step.count > 1 ? std::format(" ({} times)", step.count) : "");
    case QuestStepKind::race: return "Run the race";
    case QuestStepKind::apply:
        return "Use the " + item_name(step.target) + " on " +
               (step.npc.empty() ? (step.on == quest_citizens ? std::string("townspeople") : step.on) : step.npc);
    case QuestStepKind::emote: return "/" + step.emotes.front().front() + " at " + step.npc;
    default: break;
    }
    return {};
}

net::QuestInfo GameServer::describe_quest(const Client& client, const QuestDef& def,
                                          const QuestProgress* progress) const {
    net::QuestInfo info;
    info.id = def.id;
    info.title = def.title;
    info.giver = def.giver;
    info.summary = def.summary;
    info.mission = def.mission;
    info.line = def.line;
    info.level = uint8_t(std::clamp(def.level, 1, 100));
    info.credits = def.reward.credits;
    info.experience = def.reward.experience;
    info.faction_points = def.reward.faction_points;
    info.choices = def.reward.choices;
    info.standing = reward_standing_lines(def.reward);
    for (const std::string& item : def.reward.items) {
        if (item.starts_with(collection_piece_prefix)) {
            info.standing.push_back("A piece for " + item_name(item).substr(std::string("a piece for ").size()));
        } else {
            info.items.push_back(item);
        }
    }
    if (!def.badge.empty()) info.standing.push_back("Badge: " + def.badge);
    const size_t current = progress ? size_t(std::clamp(progress->step, 0, int(def.steps.size()) - 1)) : 0;
    const size_t shown = progress ? current + 1 : def.steps.size();
    for (size_t i = 0; i < shown && i < def.steps.size(); ++i) {
        std::string text = step_text(def.steps[i]);
        // A step on another planet says which (it can't be done, or shown, here).
        if (quest_book_ != nullptr && !quest_book_->here(def.steps[i])) {
            text += " (" + quest_book_->where_name(def.steps[i]) + ")";  // galaxy.ini's name: "Yavin 4"
        }
        info.steps.push_back(std::move(text));
    }
    if (def.steps.empty()) return info;
    if (progress && QuestBook::choosing(*progress, def)) {
        info.choosing = true;  // every step done (all shown), no waypoint
        info.step = uint8_t(std::min<size_t>(def.steps.size(), 255));
        return info;
    }
    const QuestStep& step = def.steps[current];
    info.step = uint8_t(current);
    info.needed = uint16_t(step.kind == QuestStepKind::go_to || step.kind == QuestStepKind::talk_to ? 0 : step.count);
    if (progress && progress->deadline > 0) {
        info.time_left = float(std::max(0.0, progress->deadline - perk_clock()));
    }
    if (const int timer = QuestBook::timer_start(def, int(current)); timer >= 0) {
        info.time_limit = float(def.steps[size_t(timer)].time);
    }
    if (step.kind == QuestStepKind::race && progress && (quest_book_ == nullptr || quest_book_->here(step))) {
        // The checkpoints after the start; the next is the waypoint, and the
        // rest are drawn as gates.
        info.needed = uint16_t(step.spots.size() - 1);
        info.count = uint16_t(std::clamp(progress->count - 1, 0, int(info.needed)));
        for (size_t i = size_t(std::max(0, progress->count)); i < step.spots.size(); ++i) {
            info.course.push_back(step.spots[i]);
        }
        if (!info.course.empty()) {
            info.has_waypoint = true;
            info.waypoint = info.course.front();
        }
        info.area_radius = float(step.radius);
        return info;
    }
    if (progress) {
        const int have = step.kind == QuestStepKind::collect || step.kind == QuestStepKind::deliver
                             ? held_count(client, step.target)
                             : QuestBook::step_done(step, progress->count);  // (a mask's: those done)
        info.count = uint16_t(std::clamp(have, 0, int(info.needed)));
    }
    if (quest_book_ != nullptr && !quest_book_->here(step)) {
        return info;  // no waypoint or targets for a step on another planet
    }
    if (step.kind == QuestStepKind::battle && progress) {
        // Skippable (Legacy decision: until space play is more solid), and the
        // nearest terminal that queues for its kind of battle is the waypoint.
        info.can_skip = true;
        if (const QuestDef* other = quest_book_ ? quest_book_->find(step.skip_to) : nullptr) {
            info.skip_to = other->title;
        }
        const bool space = step.target == "space";
        double nearest = 1e300;
        for (const net::Recruiter& r : recruiters_) {
            const bool fits = r.kind == net::Recruiter::both || (r.kind == net::Recruiter::space) == space;
            if (const double d = flat_distance(r.position, client.state.position); fits && d < nearest) {
                nearest = d;
                info.has_waypoint = true;
                info.waypoint = r.position;
            }
        }
    } else if (step.kind == QuestStepKind::use && progress) {
        // The objects not used yet; the waypoint is the nearest of them.
        double nearest = 1e300;
        for (size_t i = 0; i < step.spots.size(); ++i) {
            if (QuestBook::object_used(progress->count, int(i))) continue;
            const Vec3 spot = step.spots[i];
            info.objects.push_back({uint8_t(i), QuestBook::object_name(step, int(i)),
                                    QuestBook::object_look(step, int(i)),
                                    step.spot_heights ? spot : Vec3{spot.x, 0, spot.z}, step.spot_heights,
                                    float(step.radius)});
            if (const double d = flat_distance(spot, client.state.position); d < nearest) {
                nearest = d;
                info.has_waypoint = true;
                info.waypoint = step.spot_heights ? spot : Vec3{spot.x, 0, spot.z};
            }
        }
    } else if (step.kind == QuestStepKind::escort && progress) {
        // Their person while they wait (where they stand), then where to bring them.
        info.has_waypoint = true;
        if (QuestBook::escort_following(*progress) && step.where) {
            info.waypoint = *step.where;
        } else {
            Vec3 at = step.spots.empty() ? Vec3{} : step.spots.front();
            for (const EscortRun& run : client.escorts) {
                if (run.quest_id == def.id && run.entity != 0) {
                    if (const MoveState* st = state_of(run.entity)) at = st->position;
                }
            }
            info.waypoint = step.spot_heights ? at : Vec3{at.x, 0, at.z};
        }
    } else if (step.where) {
        info.has_waypoint = true;
        info.waypoint = *step.where;
    } else if (!step.npc.empty()) {
        for (const net::QuestNpc& npc : quest_npcs_) {
            if (npc.name == step.npc) {
                const MoveState* state = state_of(npc.entity);
                info.has_waypoint = true;
                info.waypoint = state ? state->position : npc.position;
                break;
            }
        }
    } else if (step.kind == QuestStepKind::event && step.target == "buy" && step.detail == faction_quartermaster_tag) {
        // The war faction quartermaster of the side they stand best with (bug report 261).
        if (const int at = faction_quartermaster_for(quartermasters_, client.reputation, client.state.position); at >= 0) {
            info.has_waypoint = true;
            info.waypoint = quartermasters_[size_t(at)].position;
        }
    } else if (step.kind == QuestStepKind::event && step.target == "mission" && step.detail == "faction") {
        // The faction terminal of the side they stand best with (admin request 267).
        if (const int at = faction_terminal_for(mission_terminals_, client.reputation, client.state.position); at >= 0) {
            info.has_waypoint = true;
            info.waypoint = mission_terminals_[size_t(at)].position;
        }
    } else if (step.kind == QuestStepKind::event) {
        // (An EachPlace step's: the nearest place not done yet, bug report 239.)
        if (const auto place = event_place(step, client.state.position,
                                           progress && step.each_place ? progress->count : 0)) {
            info.has_waypoint = true;
            info.waypoint = *place;
        }
    }
    if (step.kind == QuestStepKind::emote && progress) {
        // Its people still to please: marked, the nearest the waypoint.
        double best = 1e30;
        for (int i = 0; i < int(step.spot_names.size()); ++i) {
            if (QuestBook::object_used(progress->count, i)) continue;
            info.targets.push_back(step.spot_names[size_t(i)]);
            for (const net::QuestNpc& npc : quest_npcs_) {
                if (npc.name != step.spot_names[size_t(i)]) continue;
                const MoveState* state = state_of(npc.entity);
                const Vec3 at = state ? state->position : npc.position;
                const double d = flat_distance(at, client.state.position);
                if (d < best) {
                    best = d;
                    info.has_waypoint = true;
                    info.waypoint = at;
                    info.step_npc = npc.name;
                }
            }
        }
    }
    if (step.kind == QuestStepKind::talk_to || step.kind == QuestStepKind::deliver ||
        step.kind == QuestStepKind::apply) {
        info.step_npc = step.npc;
    }
    if (step.kind == QuestStepKind::apply) {
        info.apply_item = item_name(step.target);
    }
    // What to kill (or take the drop from): marked in the world, and the
    // nearest place they live is the waypoint when the step names none.
    const std::string& prey = step.kind == QuestStepKind::kill    ? step.target
                              : step.kind == QuestStepKind::apply ? step.on
                              : step.kind == QuestStepKind::collect
                                  ? (!step.drop_from.empty() ? step.drop_from : step.track)
                              : step.kind == QuestStepKind::use ? step.drop_from
                                                                : std::string();
    if (step.kind == QuestStepKind::apply && step.on == quest_citizens) {
        info.targets = {"Citizen"};  // a town's wandering people (the hub's crowd)
        if (step.where) info.area_radius = float(step.radius);
    } else if (!prey.empty() && quest_book_ != nullptr && step.kind == QuestStepKind::use) {
        info.targets = quest_book_->target_names(prey);  // (the waypoint stays the nearest object)
    } else if (!prey.empty() && quest_book_ != nullptr) {
        info.targets = quest_book_->target_names(prey);
        if (step.where) {
            info.area_radius = float(step.radius);
            // A place of its own on a cave's or a bunker's floor: the
            // waypoint stands at the floor of the camp or lair there, as
            // nearest_of's do (a Position or Area is only across: the client
            // dropped it onto the ground over the cave, admin report 378).
            if (info.has_waypoint && info.waypoint.x == step.where->x && info.waypoint.z == step.where->z) {
                if (const auto floor = quest_book_->floor_near(prey, *step.where, step.radius)) {
                    info.waypoint.y = *floor;
                }
            }
        } else if (const auto nearest = quest_book_->nearest_of(
                       prey, client.state.position, std::max(1, QuestBook::clear_need(def, current)))) {
            info.has_waypoint = true;
            info.waypoint = *nearest;
        }
    }
    return info;
}

// Admin report 370: the chevrons over what a quest wants went by name, so the
// planet's own level 4 Valarian Thugs by Mos Eisley wore those of Reelo
// Baruk's level 18 compound thugs (also "Valarian Thug"), which their kills
// never counted for. Now the server names them, by the test that counts them
// (QuestBook::on_kill: the step's kind, gang or "creature"; in its area).
std::vector<uint32_t> GameServer::quest_prey_near(const Client& client) const {
    std::vector<uint32_t> out;
    if (quest_book_ == nullptr || !kill_tags_of || client.quests.empty()) return out;
    struct Want {
        const QuestStep* step;
        const std::string* prey;
    };
    std::vector<Want> wants;
    for (const QuestProgress& p : client.quests) {
        if (p.done || job_of_quest(p.id) != 0) continue;  // (a job's are its own NPCs, by name)
        const QuestDef* def = quest_book_->find(p.id);
        if (def == nullptr || p.step < 0 || p.step >= int(def->steps.size()) || QuestBook::choosing(p, *def)) continue;
        const QuestStep& step = def->steps[size_t(p.step)];
        if (!quest_book_->here(step)) continue;
        // (As describe_quest marks them.)
        static const std::string none;
        const std::string& prey = step.kind == QuestStepKind::kill    ? step.target
                                  : step.kind == QuestStepKind::apply ? step.on
                                  : step.kind == QuestStepKind::collect
                                      ? (!step.drop_from.empty() ? step.drop_from : step.track)
                                  : step.kind == QuestStepKind::use ? step.drop_from
                                                                    : none;
        if (prey.empty() || (step.kind == QuestStepKind::apply && prey == quest_citizens)) continue;
        wants.push_back({&step, &prey});
    }
    if (wants.empty()) return out;
    constexpr double quest_prey_range = 170;  // m: the client draws them within 160 (HubUI.MARKER_RANGE)
    for (const uint32_t entity : client.seen_entities) {
        const Npc* n = find_npc(entity);
        if (n == nullptr || n->life != Life::alive || n->hidden || n->actor_kind < 2 ||
            flat_distance(n->state.position, client.state.position) > quest_prey_range) {
            continue;
        }
        const KillTags tags = kill_tags_of(entity);
        if (tags.type_id.empty()) continue;
        for (const Want& w : wants) {
            if (!target_matches(*w.prey, tags)) continue;
            if (w.step->kind != QuestStepKind::use && !QuestBook::in_area(*w.step, tags, n->state.position)) continue;
            out.push_back(entity);
            break;
        }
        if (out.size() >= 512) break;  // (as many as a field carries)
    }
    return out;
}

void GameServer::send_quest_sync(Client& client) {
    net::QuestSync sync;
    sync.revision = client.quest_rev;
    if (quest_book_ != nullptr) {
        for (const QuestProgress& progress : client.quests) {
            if (const uint64_t job = job_of_quest(progress.id); job != 0) {
                for (const Job& j : client.jobs) {
                    if (j.id == job) sync.active.push_back(describe_job(client, j, true));
                }
                continue;
            }
            const QuestDef* def = quest_book_->find(progress.id);
            if (def == nullptr) continue;
            if (QuestBook::collection_part(*def)) {
                // (In the collections, below.) A slot on a use step here: its objects.
                if (!progress.done && !def->steps.empty() && def->steps[0].kind == QuestStepKind::use &&
                    quest_book_->here(def->steps[0])) {
                    sync.collection_objects.push_back(describe_quest(client, *def, &progress));
                }
                continue;
            }
            if (!def->badge.empty() && progress.done) sync.badges.push_back(def->badge);
            if (progress.done) {
                sync.completed.push_back(def->title);
                sync.completed_lines.push_back(def->line);
            } else {
                sync.active.push_back(describe_quest(client, *def, &progress));
            }
        }
        for (const std::string& id : client.offers) {
            const size_t before = sync.offers.size();
            if (job_of_quest(id) != 0) {
                for (const Job& j : client.job_offers) {
                    if (j.quest.id == id) sync.offers.push_back(describe_job(client, j, false));
                }
            } else if (const QuestDef* def = quest_book_->find(id)) {
                sync.offers.push_back(describe_quest(client, *def, nullptr));
            }
            // (A city's Improved Job Market: what it pays taken here.)
            if (client.offer_bonus > 0 && sync.offers.size() > before) {
                int64_t& credits = sync.offers.back().credits;
                credits = std::llround(double(credits) * (1.0 + client.offer_bonus));
            }
        }
    }
    if (quest_book_ != nullptr) {
        // Every collection this hub knows, open or not (docs/THEMEPARKS.md, T6),
        // other planets' too (an instance's hub has none of its own: bug report 147).
        std::vector<const QuestDef*> known;
        for (const QuestDef& def : quest_book_->quests()) known.push_back(&def);
        for (const auto& elsewhere : quest_book_->elsewhere()) {
            for (const auto& [id, def] : *elsewhere) {
                if (quest_book_->find(id) == &def) known.push_back(&def);
            }
        }
        for (const QuestDef* known_def : known) {
            const QuestDef& def = *known_def;
            if (def.collection.empty()) continue;
            net::CollectionInfo c;
            c.quest = describe_quest(client, def, nullptr);
            c.quest.giver = def.collection;
            c.badge = def.badge;
            const QuestProgress* own = nullptr;
            for (const QuestProgress& p : client.quests) {
                if (p.id == def.id) own = &p;
            }
            c.done = own != nullptr && own->done;
            c.open = c.done || quest_book_->requirements_met(def, client.quests, &client.reputation);
            for (const std::string& slot_id : def.slots) {
                const QuestDef* slot = quest_book_->find(slot_id);
                if (slot == nullptr || slot->steps.empty()) continue;
                const QuestStep& step = slot->steps[0];
                const QuestProgress* p = nullptr;
                for (const QuestProgress& q : client.quests) {
                    if (q.id == slot_id) p = &q;
                }
                const int need = step.kind == QuestStepKind::use ? step.count : std::max(1, step.count);
                int have = 0;
                if (c.done || (p != nullptr && p->done)) {
                    have = need;
                } else if (p != nullptr) {
                    have = step.kind == QuestStepKind::collect ? held_count(client, step.target)
                                                               : QuestBook::step_done(step, p->count);
                }
                std::string text = slot->title;
                if (step.kind == QuestStepKind::quest && slot->title == slot->id) {
                    const QuestDef* named = quest_book_->find(step.target);
                    text = named ? named->title : step.target;
                }
                c.quest.steps.push_back(std::move(text));
                c.counts.push_back(uint16_t(std::clamp(have, 0, need)));
                c.needs.push_back(uint16_t(std::clamp(need, 1, 65535)));
            }
            if (c.done && !def.badge.empty()) sync.badges.push_back(def.badge);
            sync.collections.push_back(std::move(c));
        }
    }
    sync.offer_source = client.offer_source;
    sync.offer_serial = client.offer_serial;
    sync.offer_note = client.offer_note;
    sync.comms = client.comms;
    if (quest_book_ != nullptr) {
        const int level = combat_level_of(client);
        for (const std::string& giver : quest_book_->givers()) {
            // Work worth doing now; work that's too easy for you is as good as none for now.
            // (Work too far above them isn't open yet: the giver's waiting, as for a prerequisite.)
            const auto offered = quest_book_->offered_by(giver, client.quests, &client.reputation, level);
            const bool worth = std::any_of(offered.begin(), offered.end(), [&](const QuestDef* def) {
                return def->level + quest_trivial_gap > level;
            });
            if (giver != "Mission Terminal" && worth) {
                sync.ready_givers.push_back(giver);
                // The marker's color: the line of the work worth doing (a Legacy offer first);
                // "faction" if it's all faction work, its emblem then (bug report 257).
                std::vector<const QuestDef*> worth_doing;
                for (const QuestDef* def : offered) {
                    if (def->level + quest_trivial_gap > level) worth_doing.push_back(def);
                }
                sync.ready_lines.push_back(giver_marker_line(worth_doing));
            } else if (giver != "Mission Terminal" && !offered.empty()) {
                // Work open to you, all of it too easy: its marker's outlined in its line's color.
                sync.waiting_givers.push_back(giver);
                sync.waiting_lines.push_back(giver_marker_line(offered));
                sync.easy_givers.push_back(giver);
            } else if (giver != "Mission Terminal" && quest_book_->has_work_left(giver, client.quests)) {
                sync.waiting_givers.push_back(giver);
                sync.waiting_lines.push_back(quest_book_->giver_line(giver, client.quests));
            }
        }
    }
    link_.send(client.endpoint, net::encode(sync));
    client.quest_sync_tick = tick_;
}

// A city's Improved Job Market (docs/HOUSING.md, Specializations): the
// general missions taken at its mission terminals, each with how much more
// it pays ("quest id<TAB>0.15" a line), in one character extra. Kept only
// while in the journal and not done.
void GameServer::note_city_mission(Client& client, const std::string& quest_id) {
    if (store_ == nullptr || client.character == 0) return;
    try {
        const std::string text = store_->get_extra(client.character, std::string(city_mission_extra));
        if (text.empty() && client.offer_bonus <= 0) return;
        std::string out;
        std::istringstream in(text);
        for (std::string line; std::getline(in, line);) {
            const size_t tab = line.find('\t');
            if (tab == std::string::npos || line.substr(0, tab) == quest_id) continue;
            const std::string id = line.substr(0, tab);
            const bool open = std::any_of(client.quests.begin(), client.quests.end(),
                                          [&](const QuestProgress& q) { return q.id == id && !q.done; });
            if (open) out += line + "\n";
        }
        if (client.offer_bonus > 0) out += std::format("{}\t{}\n", quest_id, client.offer_bonus);
        if (out != text) store_->set_extra(client.character, std::string(city_mission_extra), out);
    } catch (const std::exception& error) {
        say(std::format("city mission save error for {}: {}", client.name, error.what()));
    }
}

int64_t GameServer::city_mission_credits(Client& client, const QuestDef& def) {
    int64_t credits = def.reward.credits;
    if (store_ == nullptr || client.character == 0) return credits;
    try {
        const std::string text = store_->get_extra(client.character, std::string(city_mission_extra));
        if (text.empty()) return credits;
        std::string out;
        std::istringstream in(text);
        for (std::string line; std::getline(in, line);) {
            const size_t tab = line.find('\t');
            if (tab == std::string::npos) continue;
            if (line.substr(0, tab) == def.id) {
                const double more = std::clamp(std::atof(line.c_str() + tab + 1), 0.0, 1.0);
                credits = int64_t(std::llround(double(credits) * (1.0 + more)));
            } else {
                out += line + "\n";
            }
        }
        if (out != text) store_->set_extra(client.character, std::string(city_mission_extra), out);
    } catch (const std::exception& error) {
        say(std::format("city mission load error for {}: {}", client.name, error.what()));
    }
    return credits;
}

} // namespace swbfo::core
