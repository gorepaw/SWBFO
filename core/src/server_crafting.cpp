// Gathering, Material Vault, Unified Workbench crafting, Recipe Presets,
// Hub Work Orders, and Salvaging on the server (docs/PROFESSIONS.md).
#include <algorithm>
#include <cmath>
#include <format>

#include "swbfo/core/server.h"

namespace swbfo::core {

bool item_equipped_in_loadouts(const std::vector<CharacterLoadout>& loadouts, uint64_t item_id) {
    for (const CharacterLoadout& cl : loadouts) {
        if (cl.primary_id == item_id || cl.sidearm_id == item_id || cl.secondary_id == item_id) {
            return true;
        }
        for (const auto& [slot, id] : cl.gear_ids) {
            if (id == item_id) return true;
        }
        for (const auto& [slot, id] : cl.appearance_ids) {
            if (id == item_id) return true;
        }
    }
    return false;
}

namespace {

int profession_level(const ProfessionBook* book, const std::vector<ProfessionProgress>& progress, std::string_view id) {
    if (book == nullptr) return 1;
    return book->level_for(profession_xp(progress, id));
}

} // namespace

void GameServer::set_crafting(const CraftingBook* book, std::vector<net::Workbench> workbenches) {
    config_.crafting = book;
    workbenches_ = std::move(workbenches);
}

const std::vector<MaterialStack>* GameServer::materials_of(uint32_t entity) const {
    const Client* client = find(entity);
    return client ? &client->materials : nullptr;
}

const std::vector<RecipePreset>* GameServer::presets_of(uint32_t entity) const {
    const Client* client = find(entity);
    return client ? &client->presets : nullptr;
}

void GameServer::save_materials(Client& client) {
    if (store_ == nullptr || client.character == 0) return;
    try {
        store_->save_materials(client.character, client.materials);
    } catch (const std::exception& error) {
        say(std::format("material save error for {}: {}", client.name, error.what()));
    }
}

void GameServer::send_crafting_sync(Client& client) {
    net::CraftingSync sync;
    sync.revision = client.crafting_rev;
    sync.materials = client.materials;
    sync.presets = client.presets;
    sync.blueprints = client.blueprints;
    link_.send(client.endpoint, net::encode(sync));
    client.crafting_sync_tick = tick_;
}

bool GameServer::learn_blueprint(Client& client, const ItemDef& def, uint64_t item_id) {
    if (def.teaches.empty() || store_ == nullptr || client.character == 0) return false;
    // A Dye Formula (docs/CRAFTING.md, Dyes): its color joins the learned list.
    if (def.teaches.starts_with(dye_learned_prefix)) {
        const DyeColor* color =
            config_.catalog ? config_.catalog->dye(std::string_view(def.teaches).substr(dye_learned_prefix.size()))
                            : nullptr;
        if (color == nullptr) {
            notify(client.entity, def.display_name + " teaches nothing anyone can dye with.");
            return true;
        }
        if (color->known ||
            std::find(client.blueprints.begin(), client.blueprints.end(), def.teaches) != client.blueprints.end()) {
            notify(client.entity, std::format("You already know how to dye with {}.", color->name));
            return true;
        }
        if (!store_->remove_item(item_id)) return true;
        client.blueprints.push_back(def.teaches);
        std::string list;
        for (const std::string& id : client.blueprints) list += (list.empty() ? "" : ",") + id;
        store_->set_extra(client.character, "blueprints", list);
        client.items = store_->list_items(client.character);
        ++client.inventory_rev;
        client.last_sync_tick = 0;
        ++client.crafting_rev;
        notify(client.entity, std::format("Learned a dye: {}", color->name));
        return true;
    }
    // Its schematics (a whole armor set's, from a city blueprint): those
    // still hidden from this crafter.
    std::vector<const SchematicDef*> taught, fresh;
    for (const std::string& id : blueprint_teaches(def)) {
        const SchematicDef* sch = config_.crafting ? config_.crafting->find_schematic(id) : nullptr;
        if (sch == nullptr) continue;
        taught.push_back(sch);
        if (sch->blueprint &&
            std::find(client.blueprints.begin(), client.blueprints.end(), sch->id) == client.blueprints.end()) {
            fresh.push_back(sch);
        }
    }
    if (taught.empty()) {
        notify(client.entity, def.display_name + " teaches nothing anyone can make.");
        return true;
    }
    if (fresh.empty()) {
        notify(client.entity, taught.size() == 1 ? std::format("You already know how to make {}.", taught[0]->name)
                                                 : std::format("You already know everything {} teaches.",
                                                               def.display_name));
        return true;
    }
    if (!store_->remove_item(item_id)) return true;
    for (const SchematicDef* sch : fresh) client.blueprints.push_back(sch->id);
    std::string list;
    for (const std::string& id : client.blueprints) list += (list.empty() ? "" : ",") + id;
    store_->set_extra(client.character, "blueprints", list);
    client.items = store_->list_items(client.character);
    ++client.inventory_rev;
    client.last_sync_tick = 0;
    ++client.crafting_rev;
    notify(client.entity, fresh.size() == 1
                              ? std::format("Learned a blueprint: {} ({})", fresh[0]->name, fresh[0]->group)
                              : std::format("Learned a blueprint: {} ({} schematics, {})",
                                            def.display_name.substr(def.display_name.starts_with("Blueprint: ") ? 11 : 0),
                                            fresh.size(), fresh[0]->group));
    return true;
}

const GameServer::TownArea* GameServer::town_at(Vec3 at) const {
    const TownArea* best = nullptr;
    double best_d = 0;
    for (const TownArea& t : towns_) {
        const double d = std::hypot(at.x - t.center.x, at.z - t.center.z) - t.radius;
        if (best == nullptr || d < best_d) {
            best = &t;
            best_d = d;
        }
    }
    return best;
}

void GameServer::earn_town_reputation(Client& client, const TownArea& town, int64_t amount, bool quiet) {
    earn_reputation(client, town_reputation_key(town.id), town.name, amount, quiet);
}

void GameServer::earn_reputation(Client& client, const std::string& key, const std::string& name, int64_t amount,
                                 bool quiet) {
    if (amount == 0 || client.character == 0) return;
    const RepTier before = reputation_tier(client.reputation[key]);
    client.reputation[key] = clamp_reputation(client.reputation[key] + amount);
    const RepTier after = reputation_tier(client.reputation[key]);
    if (store_ != nullptr) {
        try {
            store_->save_reputation(client.character, client.reputation);
        } catch (const std::exception& error) {
            say(std::format("reputation save error for {}: {}", client.name, error.what()));
        }
    }
    ++client.inventory_rev;  // (reputation rides with the inventory)
    client.last_sync_tick = 0;
    if (quiet && after == before) return;
    notify(client.entity, after != before
                              ? std::format("{:+} {} reputation: you are now {}", amount, name,
                                            reputation_tier_name(after))
                              : std::format("{:+} {} reputation", amount, name));
}

void GameServer::grant_group_rewards(Client& client, const QuestReward& reward) {
    if (client.character == 0 || config_.catalog == nullptr) return;
    for (const auto& [id, amount] : reward.reputation) {
        if (const ReputationGroup* group = config_.catalog->group(id)) {
            earn_reputation(client, group_reputation_key(id), group->name, amount);
        } else {
            say(std::format("a quest gives reputation with {}, which isn't a [group]", id));
        }
    }
    for (const auto& [id, rank] : reward.ranks) {
        const ReputationGroup* group = config_.catalog->group(id);
        const auto it = group ? std::find(group->ranks.begin(), group->ranks.end(), rank) : std::vector<std::string>::const_iterator{};
        if (group == nullptr || it == group->ranks.end()) {
            say(std::format("a quest gives rank {} with {}, which isn't one of its [group]'s", rank, id));
            continue;
        }
        const int64_t level = int64_t(it - group->ranks.begin()) + 1;
        int64_t& held = client.reputation[group_rank_key(id)];
        if (level <= held) continue;  // (never lowered)
        held = level;
        if (store_ != nullptr) {
            try {
                store_->save_reputation(client.character, client.reputation);
            } catch (const std::exception& error) {
                say(std::format("reputation save error for {}: {}", client.name, error.what()));
            }
        }
        ++client.inventory_rev;
        client.last_sync_tick = 0;
        notify(client.entity, std::format("Promoted: {} ({})", rank, group->name));
    }
}

void GameServer::buy_city_blueprint(Client& client, const net::Quartermaster& qm, const ItemDef& def) {
    if (store_ == nullptr || client.character == 0) return;
    // Its own town's blueprint, or a Sabacc card this quartermaster offers
    // (at the offer's standing and price).
    const ItemDef::Offer* offer = find_offer(def, qm.town);
    if (def.town != qm.town && offer == nullptr) {
        notify(client.entity, qm.name + " doesn't sell that");
        return;
    }
    const RepTier rank = offer ? offer->rank : def.required_rank;
    // A Game Master (docs/GM.md): any standing, for nothing.
    const int64_t cost = client.gm ? 0 : offer ? offer->cost : def.cost_credits;
    // (A city's standing is "town:<id>"; a guild faction's, its group key.)
    const auto it = client.reputation.find(town_reputation_key(qm.town));
    const int64_t standing = it == client.reputation.end() ? 0 : it->second;
    if (!client.gm && reputation_tier(standing) < rank) {
        notify(client.entity, std::format("Requires {} standing with {}", reputation_tier_name(rank), qm.town_name));
        return;
    }
    if (!client.gm && !def.required_quest.empty() && !completed_quest(client, def.required_quest)) {
        notify(client.entity, std::format("Requires completing {}", quest_title(def.required_quest)));
        return;
    }
    if (client.credits < cost) {
        notify(client.entity, "Not enough credits");
        return;
    }
    client.credits -= cost;
    save_economy(client);
    // A Sabacc card rolls its emblem slots (docs/SABACC.md, Emblems: 10 / 5 / 1%).
    static const std::array<double, 4> card_slots = socket_odds(0);
    store_->grant_item({0, client.character, def.id, ItemGrade::standard, "",
                        item_takes_emblems(def) ? sockets_json(roll_sockets(card_slots, random_unit())) : "{}", 1});
    client.items = store_->list_items(client.character);
    ++client.inventory_rev;
    client.last_sync_tick = 0;
    notify(client.entity, std::format("Purchased {} (-{} Cr)", def.display_name, cost));
}

void GameServer::buy_token_ware(Client& client, const net::Quartermaster& qm, const ItemDef& def) {
    if (store_ == nullptr || client.character == 0 || config_.catalog == nullptr) return;
    if (def.town != qm.town) {
        notify(client.entity, qm.name + " doesn't sell that");
        return;
    }
    // A Game Master (docs/GM.md): for nothing.
    if (!client.gm) {
        for (const auto& [token, count] : def.cost_tokens) {
            if (held_count(client, token) < count) {
                notify(client.entity, std::format("Needs {} {}", count, item_name(token)));
                return;
            }
        }
        if (client.credits < def.cost_credits) {
            notify(client.entity, "Not enough credits");
            return;
        }
    }
    std::string paid;
    if (!client.gm) {
        for (const auto& [token, count] : def.cost_tokens) {
            take_items(client, token, count);
            paid += std::format("{}{} {}", paid.empty() ? "" : ", ", count, item_name(token));
        }
        if (def.cost_credits > 0) {
            client.credits -= def.cost_credits;
            paid += std::format("{}{} Cr", paid.empty() ? "" : ", ", def.cost_credits);
            save_economy(client);
        }
    }
    // ("bought": salvaged at the floor.)
    store_->grant_item({0, client.character, def.id, ItemGrade::standard, "", with_item_json_field("{}", "bought", "1"), 1});
    client.items = store_->list_items(client.character);
    ++client.inventory_rev;
    client.last_sync_tick = 0;
    notify(client.entity, paid.empty() ? std::format("Purchased {}", def.display_name)
                                       : std::format("Purchased {} (-{})", def.display_name, paid));
    quest_event(client, "buy", "quartermaster,tokens," + def.id);
}

void GameServer::buy_quartermaster_gear(Client& client, const net::Quartermaster& qm, const ItemDef& def,
                                        const ItemDef& bp) {
    if (store_ == nullptr || client.character == 0) return;
    const bool fp = bp.faction != "neutral";
    // A city's (or guild's) standing is "town:<id>" (or its group key); a war faction's, its id.
    const std::string key = fp ? bp.faction : town_reputation_key(bp.town);
    const auto it = client.reputation.find(key);
    const int64_t standing = it == client.reputation.end() ? 0 : it->second;
    if (!client.gm && reputation_tier(standing) < bp.required_rank) {
        notify(client.entity, fp ? std::format("Requires {} standing", reputation_tier_name(bp.required_rank))
                                 : std::format("Requires {} standing with {}", reputation_tier_name(bp.required_rank),
                                               qm.town_name));
        return;
    }
    if (!client.gm && !bp.required_quest.empty() && !completed_quest(client, bp.required_quest)) {
        notify(client.entity, std::format("Requires completing {}", quest_title(bp.required_quest)));
        return;
    }
    const int mark = config_.professions != nullptr
                         ? quartermaster_gear_mark(*config_.professions, def, client.professions)
                         : 0;
    // For credits, a war faction's too (the owner, 2026-12-28: what you own and
    // use costs credits). A Game Master (docs/GM.md): for nothing.
    const int64_t cost = client.gm ? 0 : haggled(client, quartermaster_gear_cost(bp, mark));
    if (client.credits < cost) {
        notify(client.entity, std::format("Not enough credits: {} needs {} Cr", item_display_name(def, mark), cost));
        return;
    }
    client.credits -= cost;
    if (!client.gm) vendor_trade_xp(client, cost);
    save_economy(client);
    // In its quartermaster's faction's paint, if it has one ("bought":
    // salvaged at the floor).
    store_->grant_item({0, client.character, def.id, ItemGrade::standard, "",
                        with_item_json_field(fp ? painted_color_json(def, normalize_faction(qm.faction)) : "{}", "bought", "1"),
                        1, mark});
    client.items = store_->list_items(client.character);
    ++client.inventory_rev;
    client.last_sync_tick = 0;
    notify(client.entity, std::format("Purchased {} (-{} Cr)", item_display_name(def, mark), cost));
    quest_event(client, "buy", quartermaster_buy_detail(fp ? bp.faction : qm.town, def.id));
}

// A haul with a gathering profession's perks: more from each (Bonus =
// yield), and a chance of it twice (double_haul).
int64_t GameServer::gathered_amount(Client& client, const std::string& profession, int64_t base) {
    if (config_.professions == nullptr) return base;
    const double more = perk_bonus(*config_.professions, client.professions, profession, "yield");
    int64_t qty = std::max<int64_t>(1, int64_t(std::llround(double(base) * (1.0 + std::max(0.0, more)))));
    if (random_unit() < perk_bonus(*config_.professions, client.professions, profession, "double_haul")) qty *= 2;
    return qty;
}

// What an artisan terminal's order pays, with the profession's order_pay perks.
int64_t GameServer::order_pay(const Client& client, const std::string& profession, int64_t base) const {
    if (config_.professions == nullptr) return base;
    const double more = perk_bonus(*config_.professions, client.professions, profession, "order_pay");
    return int64_t(std::llround(double(base) * (1.0 + std::max(0.0, more))));
}

void GameServer::handle_gather_request(Client& client, const net::GatherRequest& req, double now) {
    if (config_.crafting == nullptr || client.life != Life::alive) return;
    const CraftingBook& book = *config_.crafting;

    if (req.action == net::GatherRequest::extract_terrain) {
        if (client.extract_started >= 0.0) return;  // already at it
        if (world_.near_structure(client.state.position, extract_structure_clearance)) {
            notify(client.entity, "Cannot extract resources inside a city or near buildings.");
            return;
        }
        const ResourceCategory cat = ResourceCategory(req.category);
        if (!require_licence(client, cat == ResourceCategory::flora ? "foraging" : "surveying")) return;
        if (client.has_extracted) {
            const Vec3 d = client.state.position - client.last_extract_site;
            const double apart = std::hypot(d.x, d.z);
            const double spacing = extract_spacing_for(client, cat);
            if (apart < spacing) {
                notify(client.entity, std::format("This ground is worked out: move {} m from where you last extracted.",
                                                  int(std::ceil(spacing - apart))));
                return;
            }
        }
        const auto [res, conc] = resource_to_extract(cat, req.resource_id, client.state.position);
        if (res == nullptr) {
            notify(client.entity, !req.resource_id.empty() ? "That resource is gone from the planet: pin another."
                                  : cat == ResourceCategory::energy
                                      ? "No energy here you can extract by hand: generators harvest it."
                                      : "No matching resource signature nearby.");
            return;
        }
        // (Pinned to find a generator's spot: read, never taken by hand.)
        if (res->generator) {
            notify(client.entity, std::format("{} can't be extracted by hand: generators harvest it.", res->name));
            return;
        }
        client.extract_started = now;
        client.extract_from = client.state.position;
        client.extract_category = cat;
        client.extract_resource = req.resource_id;
        show_action(client, cat == ResourceCategory::flora ? std::string("forage")
                                                           : "survey_" + std::string(resource_category_name(cat)),
                    0, client.state.position);
        notify(client.entity, "Extracting: stay still.");
        return;
    }

    if (req.action == net::GatherRequest::harvest_corpse) {
        const uint32_t corpse_id = uint32_t(req.target_id);
        const auto it = std::find_if(corpse_loots_.begin(), corpse_loots_.end(),
                                     [&](const CorpseLoot& c) { return c.npc_entity == corpse_id; });
        if (it == corpse_loots_.end()) return;
        // A humanoid leaves nothing to harvest: its gear, looted and broken
        // down, is its salvage.
        if (it->remains == net::Remains::none) {
            notify(client.entity, "Nothing to salvage from " + it->name +
                                      ": loot their gear and break that down instead.");
            return;
        }
        const bool salvage = it->remains == net::Remains::salvage;
        if (it->harvested) {
            notify(client.entity, salvage ? "Already salvaged." : "Already harvested.");
            return;
        }
        const Vec3 d = client.state.position - it->position;
        if (d.x * d.x + d.z * d.z > 64.0) {
            notify(client.entity, salvage ? "Move closer to salvage." : "Move closer to harvest.");
            return;
        }
        if (!require_licence(client, salvage ? "salvaging" : "foraging")) return;
        // A droid's remains salvaged, a creature's harvested: a while at
        // them, held there (salvage_channel), a progress bar the while;
        // finish_corpse_harvest gives the haul.
        if (!client.spec.channel.empty() || client.state.vehicle >= 0) return;
        const std::string_view channel = salvage ? droid_channel : creature_channel;
        it->harvested = true;
        client.spec.channel = std::string(channel);
        client.spec.channel_target = corpse_id;
        client.spec.channel_remaining = corpse_channel_time;
        client.spec.channel_from = client.state.position;
        ++client.spec.revision;
        client.spec.sync_tick = 0;
        show_action(client, std::string(channel), corpse_id, it->position);
        return;
    }

    if (req.action == net::GatherRequest::salvage_item || req.action == net::GatherRequest::salvage_junk) {
        if (config_.catalog == nullptr || store_ == nullptr || client.character == 0) return;
        const bool batch = req.action == net::GatherRequest::salvage_junk;
        if (batch && req.item_ids.empty()) return;
        if (!require_licence(client, "salvaging")) return;
        // Breaking gear down is done at a crafting station of any kind, from
        // its Salvage tab or the inventory's Salvage button (bug report 191);
        // a Field Workshop belt is a bench wherever its wearer stands.
        if (!wears_garb(client, "field_workshop") && !at_crafting_station(client, "salvaging", "Salvaging", nullptr, true)) {
            notify(client.entity, "Stand at a crafting station to salvage.");
            return;
        }
        if (!batch) {
            salvage_owned_item(client, req.target_id, nullptr);
            return;
        }
        // "Salvage All Junk" (admin request 269): each as one salvage would
        // be, junk only; what's refused is left and counted.
        SalvageHaul haul;
        int refused = 0;
        for (const uint64_t id : req.item_ids) {
            if (!salvage_owned_item(client, id, &haul)) ++refused;
        }
        std::string summary;
        for (const MaterialStack& st : haul.materials) {
            const ResourceDef* r = book.find_resource(st.resource_id);
            if (!summary.empty()) summary += ", ";
            summary += std::format("{}x {}", st.amount, r ? r->name : st.resource_id);
        }
        for (const std::string& m : haul.modules) summary += ", and " + m;
        const std::string kept = refused > 0 ? std::format(" ({} skipped: not junk, equipped or wanted by a quest)", refused) : "";
        if (haul.salvaged == 0) {
            notify(client.entity, "Nothing salvaged" + kept + ".");
            return;
        }
        // (No note when the experience was floored, the owner's report 327:
        // "that line in the messages in the left rail is unnecessary".)
        notify(client.entity, std::format("Salvaged {} item{} -> {}{}", haul.salvaged, haul.salvaged == 1 ? "" : "s", summary, kept));
        show_action(client, "salvage", 0, client.state.position);
    }
}

bool GameServer::quest_wants_item(const Client& client, std::string_view def_id) const {
    if (quest_book_ == nullptr) return false;
    for (const QuestProgress& p : client.quests) {
        const QuestDef* def = p.done ? nullptr : quest_book_->find(p.id);
        if (def == nullptr) continue;
        for (size_t i = size_t(std::max(0, p.step)); i < def->steps.size(); ++i) {
            const QuestStep& step = def->steps[i];
            if ((step.kind == QuestStepKind::collect || step.kind == QuestStepKind::deliver) && step.target == def_id) return true;
        }
    }
    return false;
}

bool GameServer::salvage_owned_item(Client& client, uint64_t item_id, SalvageHaul* haul) {
    const CraftingBook& book = *config_.crafting;
    {
        if (item_in_any_loadout(client, item_id)) {
            if (haul == nullptr) notify(client.entity, "Unequip that item before salvaging it.");
            return false;
        }
        const auto it = std::find_if(client.items.begin(), client.items.end(),
                                     [&](const ItemInstance& inst) { return inst.id == item_id; });
        if (it == client.items.end()) return false;
        const ItemDef* def = config_.catalog->find(it->def_id);
        if (def == nullptr || def->kind == ItemKind::quest || def->id == rescue_beacon_item) return false;
        if (item_unsellable(*def)) {
            if (haul == nullptr) notify(client.entity, def->display_name + " can't be sold or salvaged.");
            return false;
        }
        // All Junk's: white junk only (never green or better, which ask
        // first), and none a quest still wants (a collect step's hides).
        if (haul != nullptr && (!salvage_junk(*def, it->grade) || quest_wants_item(client, def->id))) return false;

        const int lv = profession_level(config_.professions, client.professions, "salvaging");
        const double bonus =
            config_.professions ? perk_bonus(*config_.professions, client.professions, "salvaging", "yield") : 0.0;
        auto yield = book.salvage_yield(*def, lv, bonus, shown_grade(*def, it->grade), config_.planet);
        if (yield.materials.empty()) {
            if (haul == nullptr) notify(client.entity, std::format("There's nothing in {} to salvage.", def->display_name));
            return false;
        }
        const auto salvager = [&](std::string_view grant) {
            return config_.professions != nullptr && has_grant(*config_.professions, client.professions, "salvaging", grant);
        };
        // A Reclaimer's: its Mk and grade count.
        if (salvager("reclaimer")) {
            const double grade = it->grade >= ItemGrade::exceptional ? 2.0 : it->grade == ItemGrade::fine ? 1.5 : 1.0;
            const double factor = (1.0 + 0.15 * double(clamp_mark(it->mark))) * grade;
            for (MaterialStack& st : yield.materials) st.amount = int64_t(std::llround(double(st.amount) * factor));
        }
        // Circuit Recovery: weapons, shields and droid parts give electronics too.
        if (salvager("circuit_recovery") &&
            (def->kind == ItemKind::weapon || def->kind == ItemKind::deflector_shield || def->id.find("droid") != std::string::npos)) {
            // (Electronics Modules of the item's quality; the old circuit
            // resource for a book without components.)
            const ResourceDef* circuits =
                book.find_component("electronics_module")
                    ? book.find_resource(component_batch_id("electronics_module", salvage_quality(shown_grade(*def, it->grade))))
                    : nullptr;
            for (const ResourceDef& r : book.resources()) {
                const bool taken = std::any_of(yield.materials.begin(), yield.materials.end(),
                                               [&](const MaterialStack& m) { return m.resource_id == r.id; });
                if (circuits == nullptr && r.category == ResourceCategory::component && !taken) {
                    circuits = &r;
                    break;
                }
            }
            if (circuits != nullptr && !yield.materials.empty()) {
                yield.materials.push_back({circuits->id, std::max<int64_t>(1, yield.materials.front().amount / 2)});
            }
        }
        // Tinkerer: the modules crafted into it, back whole.
        std::vector<std::string> recovered = salvager("tinkerer") ? item_modules(*it) : std::vector<std::string>{};
        // Your own craft, or what a vendor or quartermaster sold (its
        // "bought"): the 10% floor, so making or buying things to break down
        // isn't a second way to level (docs/XP_BALANCE.md, Part 6).
        const bool floored = item_json_field(it->color_json, "crafter") == std::to_string(client.character) ||
                             !item_json_field(it->color_json, "bought").empty();
        // 40 x (1 + Mk) x its grade (docs/XP_BALANCE.md, Salvaging: 144, junk
        // 80, until 2026-12-22), as a Reclaimer's yield counts them.
        const double grade_x = it->grade >= ItemGrade::exceptional ? 2.0 : it->grade == ItemGrade::fine ? 1.5 : 1.0;
        const auto breakdown_xp = int64_t(std::llround(40.0 * double(1 + clamp_mark(it->mark)) * grade_x));
        if (!store_->remove_item(item_id)) return false;
        client.items.erase(it);
        for (const std::string& m : recovered) {
            if (config_.catalog->find(m) != nullptr) client.items.push_back(store_->grant_item({0, client.character, m}));
        }
        const bool twice = config_.professions != nullptr &&
                           random_unit() < perk_bonus(*config_.professions, client.professions, "salvaging", "double_haul");
        for (MaterialStack& st : yield.materials) {
            if (twice) st.amount *= 2;
            add_material(client.materials, st.resource_id, st.amount);
        }
        save_materials(client);
        ++client.inventory_rev;
        client.last_sync_tick = 0;
        ++client.crafting_rev;
        client.crafting_sync_tick = 0;
        const XpSource xp_from(*this, "salvage");
        earn_profession_xp(client, "salvaging", floored ? xp_floor(breakdown_xp) : breakdown_xp);
        if (haul != nullptr) {
            ++haul->salvaged;
            haul->floored = haul->floored || floored;
            for (const MaterialStack& st : yield.materials) add_material(haul->materials, st.resource_id, st.amount);
            for (const std::string& m : recovered) {
                if (const ItemDef* md = config_.catalog->find(m)) haul->modules.push_back(md->display_name);
            }
        } else {
            std::string summary;
            for (const MaterialStack& st : yield.materials) {
                const ResourceDef* r = book.find_resource(st.resource_id);
                if (!summary.empty()) summary += ", ";
                summary += std::format("{}x {}", st.amount, r ? r->name : st.resource_id);
            }
            for (const std::string& m : recovered) {
                if (const ItemDef* md = config_.catalog->find(m)) summary += ", and " + md->display_name;
            }
            notify(client.entity, std::format("Salvaged {} -> {}", def->display_name, summary));
            show_action(client, "salvage", 0, client.state.position);
        }
        salvage_treasure(client);
        quest_event(client, "harvest", "salvage,item,salvaging");
    }
    return true;
}

void GameServer::harvest_remains(Client& client, uint32_t npc_entity, const std::string& name, bool salvage) {
    const XpSource xp_from(*this, "gather");
    if (config_.crafting == nullptr) return;
    const CraftingBook& book = *config_.crafting;
    const std::string prof = salvage ? "salvaging" : "foraging";
    const int lv = profession_level(config_.professions, client.professions, prof);
    const auto forager = [&](std::string_view grant) {
        return !salvage && config_.professions != nullptr &&
               has_grant(*config_.professions, client.professions, "foraging", grant);
    };
    const Npc* body = find_npc(npc_entity);
    const bool big = body != nullptr && body->max_health >= big_game_health;
    const int body_level = fight_level(npc_entity);
    int64_t qty = gathered_amount(client, prof, std::max<int64_t>(3, 4 + lv / 12));
    // A Forager's Big Game: twice from a big creature.
    if (forager("big_game") && big) qty *= 2;
    // What it gives (docs/MATERIALS.md). (The old static ones, for a book
    // without classes or components: a test's.)
    std::vector<std::pair<const ResourceDef*, int64_t>> got;
    const auto old_static = [&](ResourceCategory cat) {
        std::vector<const ResourceDef*> choices;
        for (const ResourceDef& r : book.resources()) {
            if (r.category == cat) choices.push_back(&r);
        }
        return choices;
    };
    if (salvage) {
        // A droid: Electronics Modules and Metal Fasteners, a big one a
        // Blaster Power Handler too, their quality its level's.
        const int quality = std::clamp(200 + 8 * body_level, 200, 900);
        const auto batch = [&](std::string_view component) {
            return book.find_component(component) ? book.find_resource(component_batch_id(component, quality)) : nullptr;
        };
        const ResourceDef* electronics = batch("electronics_module");
        const ResourceDef* fasteners = batch("metal_fasteners");
        if (electronics != nullptr && fasteners != nullptr) {
            const int64_t modules = std::max<int64_t>(1, qty / 3);
            got.emplace_back(electronics, modules);
            got.emplace_back(fasteners, std::max<int64_t>(1, qty - modules));
            if (const ResourceDef* handler = batch("blaster_power_handler"); handler != nullptr && big) {
                got.emplace_back(handler, 1);
            }
        } else if (const auto choices = old_static(ResourceCategory::component); !choices.empty()) {
            got.emplace_back(choices[size_t(npc_entity) % choices.size()], qty);
        }
    } else {
        // A creature: all of what its body has, meat, hide and bone, the
        // harvest split between them by how much of each Galaxies gave
        // (largest remainder, so the total stays what one harvest gives),
        // each this planet's class of it; one of each at least while there's
        // enough to go round. A Forager's Full Carcass: half as much again,
        // split the same way. (One of them, a roll weighted by those amounts,
        // and Full Carcass all of them at half the harvest each, until
        // 2026-12-29: admin report 367.)
        std::vector<BodyResource> parts = npc_body ? npc_body(npc_entity) : std::vector<BodyResource>{};
        if (parts.empty()) parts = {{"meat_wild", 40}, {"hide_leathery", 30}, {"bone_mammal", 25}};
        std::vector<std::pair<const ResourceDef*, int>> found;
        for (const BodyResource& p : parts) {
            if (const ResourceDef* r = book.creature_resource(p.type, config_.planet)) found.emplace_back(r, p.amount);
        }
        if (found.empty()) {
            const auto choices = old_static(ResourceCategory::organic);
            for (const ResourceDef* r : choices) found.emplace_back(r, 1);
        }
        if (found.empty()) return;
        if (forager("full_carcass")) qty += qty / 2;
        std::vector<int> weights;
        for (const auto& [r, w] : found) weights.push_back(w);
        const std::vector<int64_t> shares = split_harvest(qty, weights);
        for (size_t i = 0; i < found.size(); ++i) {
            if (shares[i] > 0) got.emplace_back(found[i].first, shares[i]);
        }
    }
    if (got.empty()) return;
    std::string summary;
    for (const auto& [r, n] : got) {
        add_material(client.materials, r->id, n);
        summary += std::format("{}{}x {}", summary.empty() ? "" : ", ", n, r->name);
        // An artisan terminal's harvest mission: its type, harvested since it was taken.
        for (Job& j : client.jobs) {
            if (j.kind == JobKind::harvest && j.step == 0 && book.resource_has_type(*r, book.stands_for(j.item)) &&
                j.progress < j.needed && job_here(j)) {
                j.progress = std::min(j.needed, j.progress + double(n));
                ++client.quest_rev;  // (its count in the log)
                client.quest_sync_tick = 0;
            }
        }
    }
    save_materials(client);
    ++client.crafting_rev;
    client.crafting_sync_tick = 0;
    // 60 + 15% of its kill experience, the level gap at its level, so a
    // higher creature's body teaches more (docs/XP_BALANCE.md, Foraging and
    // Salvaging; a flat 112 until 2026-12-22).
    int64_t kill = npc_kill_xp ? npc_kill_xp(npc_entity) : 0;
    if (kill <= 0) kill = level_unit_xp(std::max(1, body_level));
    earn_profession_xp(client, prof, 60 + kill * 15 / 100, false, body_level);
    notify(client.entity, std::format("{} {} from {}", salvage ? "Salvaged" : "Harvested", summary, name));
    if (salvage) salvage_treasure(client);
    quest_event(client, "harvest", salvage ? "salvage,corpse,salvaging" : "organic,corpse,foraging");
}

int64_t GameServer::held_of_type(const Client& client, const std::string& type) const {
    if (config_.crafting == nullptr) return material_amount(client.materials, type);
    const CraftingBook& book = *config_.crafting;
    const std::string want = book.stands_for(type);
    int64_t held = 0;
    for (const MaterialStack& m : client.materials) {
        const ResourceDef* r = book.find_resource(m.resource_id);
        if (m.resource_id == type || (r != nullptr && book.resource_has_type(*r, want))) held += m.amount;
    }
    return held;
}

void GameServer::take_of_type(Client& client, const std::string& type, int64_t amount) {
    if (config_.crafting == nullptr) {
        add_material(client.materials, type, -amount);
        return;
    }
    const CraftingBook& book = *config_.crafting;
    const std::string want = book.stands_for(type);
    std::vector<std::pair<int, std::string>> stacks;  // (quality, id)
    for (const MaterialStack& m : client.materials) {
        const ResourceDef* r = book.find_resource(m.resource_id);
        if (m.amount > 0 && (m.resource_id == type || (r != nullptr && book.resource_has_type(*r, want)))) {
            stacks.emplace_back(r ? r->stats[size_t(ResourceStat::quality)] : 0, m.resource_id);
        }
    }
    std::sort(stacks.begin(), stacks.end());
    for (const auto& [q, id] : stacks) {
        if (amount <= 0) break;
        const int64_t take = std::min(amount, material_amount(client.materials, id));
        add_material(client.materials, id, -take);
        amount -= take;
    }
}

void GameServer::finish_corpse_harvest(Client& client, uint32_t corpse, bool salvage) {
    const auto it = std::find_if(corpse_loots_.begin(), corpse_loots_.end(),
                                 [&](const CorpseLoot& c) { return c.npc_entity == corpse; });
    const std::string name = it != corpse_loots_.end() ? it->name : std::string(salvage ? "the droid" : "the creature");
    if (it != corpse_loots_.end() && it->items.empty()) corpse_loots_.erase(it);
    harvest_remains(client, corpse, name, salvage);
}

void GameServer::drop_channel(Client& client) {
    // An ability's channel broken off (moved off it, a vehicle, dead, Cancel
    // Action: admin request 259): nothing done, so its cooldown back.
    if (!salvage_channel(client.spec.channel) && config_.specialists != nullptr) {
        if (const AbilityDef* a = config_.specialists->ability(client.spec.channel)) {
            if (const auto it = client.spec.cooldowns.find(a->id); it != client.spec.cooldowns.end()) {
                it->second = std::max(0.0, it->second - ability_cooldown_for(*a, client.stats));
            }
        }
    }
    if (corpse_channel(client.spec.channel)) {
        for (CorpseLoot& c : corpse_loots_) {
            if (c.npc_entity == client.spec.channel_target) c.harvested = false;
        }
    }
    client.spec.channel.clear();
    ++client.spec.revision;
    client.spec.sync_tick = 0;
}

void GameServer::salvage_treasure(Client& client) {
    if (config_.professions == nullptr || config_.catalog == nullptr || store_ == nullptr || client.character == 0) return;
    if (!has_grant(*config_.professions, client.professions, "salvaging", "treasure") || random_unit() >= 0.1) return;
    std::vector<const ItemDef*> modules;
    for (const ItemDef& d : config_.catalog->all()) {
        if (d.kind == ItemKind::enhancement && !d.module_for.empty()) modules.push_back(&d);
    }
    if (modules.empty()) return;
    const ItemDef& found = *modules[size_t(random_unit() * double(modules.size())) % modules.size()];
    client.items.push_back(store_->grant_item({0, client.character, found.id}));
    ++client.inventory_rev;
    client.last_sync_tick = 0;
    notify(client.entity, std::format("Treasure in the trash: a {}", found.display_name));
}

// What you got from the ground where you stood still: the resource pinned on
// your scanner, else the best of its kind there.
void GameServer::finish_extraction(Client& client, ResourceCategory cat) {
    const XpSource xp_from(*this, "gather");
    client.extract_started = -1.0;
    const auto [res, conc] = resource_to_extract(cat, client.extract_resource, client.state.position);
    if (res == nullptr || res->generator) {
        notify(client.entity, client.extract_resource.empty() ? "No matching resource signature nearby."
                                                              : "That resource is gone from the planet: pin another.");
        return;
    }
    client.has_extracted = true;
    client.last_extract_site = client.state.position;
    // The ground here tires (extract_site_factor): this kind taken nearby this hour.
    const double now = perk_clock();
    std::erase_if(client.extractions, [&](const Client::Extraction& e) { return now - e.when >= extract_site_window; });
    const int worked = int(std::count_if(client.extractions.begin(), client.extractions.end(), [&](const Client::Extraction& e) {
        return e.category == cat &&
               std::hypot(e.at.x - client.state.position.x, e.at.z - client.state.position.z) < extract_site_radius;
    }));
    client.extractions.push_back({client.state.position, cat, now});
    const double tired = extract_site_factor(worked);
    const std::string prof = cat == ResourceCategory::flora ? "foraging" : "surveying";
    const int lv = profession_level(config_.professions, client.professions, prof);
    const double yield_bonus = 1.0 + double(lv) * 0.01;
    int64_t qty = gathered_amount(client, prof, std::max<int64_t>(2, int64_t(std::llround((4.0 + 14.0 * conc) * yield_bonus))));
    const auto surveyor = [&](std::string_view grant) {
        return prof == "surveying" && config_.professions != nullptr &&
               has_grant(*config_.professions, client.professions, "surveying", grant);
    };
    const auto forager = [&](std::string_view grant) {
        return prof == "foraging" && config_.professions != nullptr &&
               has_grant(*config_.professions, client.professions, "foraging", grant);
    };
    // A Surveyor's Rich Veins and Mother Lode, a Forager's Lush Patches and
    // Plentiful Land: more from the rich ground.
    if (conc >= 0.6 && (surveyor("rich_veins") || forager("lush_patches"))) qty = int64_t(std::llround(double(qty) * 1.3));
    if (conc >= 0.8 && (surveyor("mother_lode") || forager("plentiful_land"))) qty *= 2;
    // A Sample Rich city's limits (H8f).
    if (const CitySpecialization* spec = specialization_at(client.state.position, "sample_rich")) {
        qty = std::max<int64_t>(1, int64_t(std::llround(double(qty) * (1.0 + spec->value))));
    }
    if (tired < 1.0) qty = std::max<int64_t>(1, int64_t(std::llround(double(qty) * tired)));
    add_material(client.materials, res->material(), qty);
    std::string extra;
    // Core Sample: a quarter as much of the richest other resource here.
    if (surveyor("core_sample")) {
        const ResourceDef* other = nullptr;
        double best = 0.0;
        for (const ResourceCategory c2 : {ResourceCategory::mineral, ResourceCategory::chemical, ResourceCategory::gas,
                                          ResourceCategory::water}) {
            if (c2 == cat) continue;
            const auto [r2, conc2] = resource_here(c2, client.state.position);
            if (r2 != nullptr && conc2 > best) {
                other = r2;
                best = conc2;
            }
        }
        if (other != nullptr) {
            const int64_t n = std::max<int64_t>(1, qty / 4);
            add_material(client.materials, other->material(), n);
            extra += std::format(", {}x {}", n, other->name);
        }
    }
    // Rare Finds: one in 20, a few of the finest of its kind on the planet.
    if (surveyor("rare_finds") && random_unit() < 0.05) {
        const ResourceDef* finest = nullptr;
        for (const ResourceDef* r : planet_resources()) {
            if (r->category == cat && !r->generator &&
                (finest == nullptr || r->stats[size_t(ResourceStat::quality)] > finest->stats[size_t(ResourceStat::quality)])) {
                finest = r;
            }
        }
        if (finest != nullptr) {
            const int64_t n = 3 + lv / 25;
            add_material(client.materials, finest->material(), n);
            extra += std::format(", and a rare find: {}x {}", n, finest->name);
        }
    }
    save_materials(client);
    ++client.crafting_rev;
    client.crafting_sync_tick = 0;
    // (x1.3 for the new curve on 2026-12-22, docs/XP_BALANCE.md, Surveying:
    // 60 + 100 x concentration before.)
    const int64_t xp = std::max<int64_t>(1, int64_t(std::llround((78 + conc * 130) * tired)));
    earn_profession_xp(client, prof, xp);
    if (tired < 1.0) extra += std::format("; this ground is tiring ({}%): move on", int(std::lround(tired * 100)));
    notify(client.entity, std::format("Extracted {}x {} ({}% concentration){}", qty, res->name, int(conc * 100.0), extra));
    quest_event(client, "extract", std::string(resource_category_name(cat)));
    // An artisan terminal's survey mission: this kind, rich enough, far enough out.
    for (Job& j : client.jobs) {
        if (j.kind != JobKind::survey || j.item != resource_category_name(cat) || !job_here(j)) continue;
        if (std::hypot(client.state.position.x - j.waypoint.x, client.state.position.z - j.waypoint.z) < j.radius) {
            notify(client.entity, std::format("Too near the terminal for {}: {} m out at least", j.quest.title, int(j.radius)));
            continue;
        }
        if (conc < j.needed - 1e-9) {
            notify(client.entity, std::format("Not rich enough for {}: {}% of {}%", j.quest.title, int(conc * 100.0),
                                              int(std::lround(j.needed * 100))));
        }
        j.progress = std::max(j.progress, conc);  // (update_jobs pays it once rich enough)
    }
}

// Extractions under way: done after `extract_time` standing where they began;
// broken off by moving (or dying).
void GameServer::update_extractions(double now) {
    if (config_.crafting == nullptr) return;
    for (Client& client : clients_) {
        if (client.extract_started < 0.0) continue;
        const Vec3 d = client.state.position - client.extract_from;
        if (client.life != Life::alive || std::hypot(d.x, d.z) > 1.0 || client.state.vehicle >= 0) {
            client.extract_started = -1.0;
            notify(client.entity, "Extraction broken off: you moved.");
        } else if (now - client.extract_started >= extract_time_for(client)) {
            finish_extraction(client, client.extract_category);
        }
    }
}

double GameServer::extract_time_for(const Client& client) const {
    // (A Forager's Quick Hands, for flora.)
    const bool flora = client.extract_category == ResourceCategory::flora;
    const bool quick = config_.professions != nullptr &&
                       has_grant(*config_.professions, client.professions, flora ? "foraging" : "surveying",
                                 flora ? "quick_hands" : "quick_extraction");
    return quick ? std::min(4.0, config_.extract_time) : config_.extract_time;
}

double GameServer::extract_spacing_for(const Client& client, ResourceCategory cat) const {
    // (A Surveyor's Close Spacing: 10 m. A Forager's Quick Hands, for flora: 10 m too.)
    const bool close = config_.professions != nullptr &&
                       (cat == ResourceCategory::flora
                            ? has_grant(*config_.professions, client.professions, "foraging", "quick_hands")
                            : has_grant(*config_.professions, client.professions, "surveying", "close_spacing"));
    return close ? std::min(10.0, config_.extract_spacing) : config_.extract_spacing;
}

bool GameServer::at_crafting_station(const Client& client, std::string_view profession, std::string_view what,
                                     std::optional<double>* bonus, bool quiet) {
    if (workbenches_.empty()) return true;
    bool near_one = false;
    bool fits = false;
    // The world's, and private stations placed in structures (docs/HOUSING.md, Part 2).
    std::vector<net::Workbench> benches = workbenches_;
    std::vector<int> grades(benches.size(), int(ItemGrade::standard));
    for (net::Workbench& wb : placed_stations(client, &grades)) benches.push_back(std::move(wb));
    bool closed = false;
    for (size_t i = 0; i < benches.size(); ++i) {
        const net::Workbench& wb = benches[i];
        const Vec3 d = client.state.position - wb.position;
        if (std::hypot(d.x, d.z) > wb.radius + 1.0) continue;
        // The town's, in a city battle's area, is put away till it's over
        // (docs/CITY_BATTLES.md); a structure's own station isn't the town's.
        if (i < workbenches_.size() && war_zone(wb.position)) {
            closed = true;
            continue;
        }
        near_one = true;
        if (!station_makes(wb.kind, profession)) continue;
        fits = true;
        if (bonus != nullptr) {
            const double b = station_grade_bonus(i < grades.size() ? grades[i] : int(ItemGrade::standard));
            *bonus = std::max(bonus->value_or(b), b);
        }
    }
    if (!fits && !quiet) {
        notify(client.entity, near_one ? std::format("{} is done at a {}.", what, station_name(station_for(profession)))
                              : closed ? std::string("The town's services are closed during the battle.")
                                       : std::string("Stand at a crafting station to craft."));
    }
    return fits;
}

void GameServer::handle_craft_request(Client& client, const net::CraftRequest& req) {
    const XpSource xp_from(*this, "craft");
    if (config_.crafting == nullptr) return;
    const CraftingBook& book = *config_.crafting;

    if (req.action == net::CraftRequest::save_preset) {
        if (store_ == nullptr || client.character == 0 || req.preset_name.empty() || req.schematic_id.empty()) return;
        RecipePreset preset;
        preset.name = req.preset_name;
        preset.schematic_id = req.schematic_id;
        preset.resource_ids = req.resource_ids;
        preset.enhancement_defs = req.enhancement_defs;
        preset.exp_quality_pct = uint8_t(std::clamp<int>(req.exp_quality_pct, 0, 100));
        preset.mark = req.mark;  // (net::CraftRequest::top_mark is preset_top_mark)
        store_->save_preset(client.character, preset);
        client.presets = store_->list_presets(client.character);
        ++client.crafting_rev;
        client.crafting_sync_tick = 0;
        notify(client.entity, std::format("Saved preset '{}'", preset.name));
        return;
    }

    if (req.action == net::CraftRequest::delete_preset) {
        if (store_ == nullptr || client.character == 0 || req.preset_name.empty()) return;
        if (store_->delete_preset(client.character, req.preset_name)) {
            client.presets = store_->list_presets(client.character);
            ++client.crafting_rev;
            client.crafting_sync_tick = 0;
        }
        return;
    }

    // An augment into a socket (docs/AUGMENTS.md): no station, no profession.
    if (req.action == net::CraftRequest::fit_augment) {
        if (!req.enhancement_item_ids.empty()) {
            fit_augment(client, req.item_id, req.enhancement_item_ids[0], int(req.batch_count));
        }
        return;
    }

    // At a station for a profession's work (where the world has stations at all).
    // (The best one's grade: a private station's, docs/HOUSING.md, Part 5.)
    std::optional<double> station_bonus;
    const auto at_station = [&](std::string_view profession, std::string_view what) {
        return at_crafting_station(client, profession, what, &station_bonus);
    };

    if (req.action == net::CraftRequest::dye) {
        // A Tailor dyes clothing (and a bodysuit), an Armorsmith armor
        // (docs/CRAFTING.md, Dyes): colors of its model's own palettes, for
        // two units of a chemical from the vault.
        if (store_ == nullptr || client.character == 0 || config_.catalog == nullptr) return;
        const auto it = std::find_if(client.items.begin(), client.items.end(),
                                     [&](const ItemInstance& inst) { return inst.id == req.item_id; });
        const ItemDef* def = it == client.items.end() ? nullptr : config_.catalog->find(it->def_id);
        if (def == nullptr) return;
        if (def->kind != ItemKind::clothing && def->kind != ItemKind::armor && def->kind != ItemKind::bodysuit) {
            notify(client.entity, "Only clothing and armor take a dye.");
            return;
        }
        if (!dye_values_ok(req.dye_values)) return;
        // Only the colors they know (a Dye Formula's), besides the piece's own.
        if (const DyeColor* refused = nullptr;
            !dye_allowed(*config_.catalog, *def, req.dye_values, client.blueprints, &refused)) {
            notify(client.entity, std::format("You don't know how to dye with {}: its Dye Formula teaches it.",
                                              refused ? refused->name : std::string("that color")));
            return;
        }
        const std::string profession = def->kind == ItemKind::armor ? "armorsmith" : "tailor";
        if (!at_station(profession, "Dyeing " + def->display_name)) return;
        // Dyeing is a Tailor's (armor an Armorsmith's): it takes the licence.
        // A Master Dyer's costs nothing and teaches half as much.
        if (!require_licence(client, profession)) return;
        const bool master_dyer = config_.professions != nullptr &&
                                 perk_bonus(*config_.professions, client.professions, profession, "dye_master") > 0;
        const ResourceDef* dye_stuff = nullptr;
        if (!req.dye_values.empty() && !master_dyer) {
            for (const MaterialStack& st : client.materials) {
                const ResourceDef* r = book.find_resource(st.resource_id);
                if (r && r->category == ResourceCategory::chemical && st.amount >= dye_cost &&
                    (dye_stuff == nullptr || st.amount > material_amount(client.materials, dye_stuff->id))) {
                    dye_stuff = r;
                }
            }
            if (dye_stuff == nullptr) {
                notify(client.entity, std::format("A dye takes {} Chemical from your Material Vault.", dye_cost));
                return;
            }
        }
        const std::string colors = with_item_json_field(it->color_json, "dye", req.dye_values);
        const bool recolored = colors != it->color_json;
        if (!store_->update_item_colors(it->id, colors)) return;
        it->color_json = colors;
        if (dye_stuff != nullptr) {
            add_material(client.materials, dye_stuff->id, -dye_cost);
            save_materials(client);
            ++client.crafting_rev;
            client.crafting_sync_tick = 0;
        }
        // Experience only for new colors, and each piece once an hour (docs/XP_BALANCE.md).
        if (!req.dye_values.empty() && recolored) {
            const double now = perk_clock();
            const auto last = client.dye_xp_at.find(it->id);
            if (last == client.dye_xp_at.end() || now - last->second >= dye_xp_every) {
                client.dye_xp_at[it->id] = now;
                earn_profession_xp(client, profession, master_dyer ? dye_master_xp : dye_xp);
            }
        }
        ++client.inventory_rev;
        client.last_sync_tick = 0;
        show_action(client, "dye", 0, client.state.position);
        notify(client.entity, req.dye_values.empty() ? std::format("Took the dye out of {}.", def->display_name)
                                              : std::format("Dyed {}.", def->display_name));
        return;
    }

    if (req.action == net::CraftRequest::craft) {
        if (store_ == nullptr || client.character == 0 || config_.catalog == nullptr) return;
        const SchematicDef* sch = book.find_schematic(req.schematic_id);
        if (sch == nullptr) return;
        // A Field Workshop's (docs/TAILORING.md): anywhere, out of a fight, no
        // better than Standard and no Focus, where no station for it is near.
        bool field = false;
        if (wears_garb(client, "field_workshop") && sch->droid.empty() &&
            !at_crafting_station(client, sch->profession, sch->name, &station_bonus, true)) {
            if (in_combat(client)) {
                notify(client.entity, "Not in a fight: a Field Workshop wants a moment's peace.");
                return;
            }
            field = true;
        } else if (!at_station(sch->profession, sch->name)) {
            return;
        }
        if (!require_licence(client, sch->profession)) return;
        std::string why;
        const std::optional<CraftPlan> plan =
            plan_craft(client, *sch, req.resource_ids, req.mark, field ? 0 : req.exp_quality_pct, why);
        if (!plan) {
            notify(client.entity, why);
            return;
        }
        // A droid: its chassis and the modules in its bays, one at a time.
        if (!sch->droid.empty()) {
            craft_droid(client, *sch, *plan, req);
            return;
        }
        // A component: into the vault, no item (docs/MATERIALS.md).
        if (!sch->component.empty()) {
            craft_component(client, *sch, *plan, req);
            return;
        }
        const ItemDef* out_def = plan->out_def;
        const std::string& output_id = plan->output_id;
        const int mark = plan->mark;
        const int batch = std::clamp<int>(req.batch_count, 1, 10);
        std::map<std::string, int64_t> needed;
        for (const auto& [rid, amt] : plan->materials) needed[rid] = amt * batch;
        for (const auto& [rid, amt] : needed) {
            if (material_amount(client.materials, rid) < amt) {
                notify(client.entity, "Not enough materials in Material Vault.");
                return;
            }
        }
        // Its modules: each tunes it (docs/CRAFTING.md, Modules) if it fits,
        // and betters its grade odds; one for something else isn't used.
        std::vector<uint64_t> enh_ids;
        std::string mods;
        for (const uint64_t eid : req.enhancement_item_ids) {
            if (int(enh_ids.size()) >= sch->enhancement_slots) break;
            if (std::find(enh_ids.begin(), enh_ids.end(), eid) != enh_ids.end()) continue;
            if (item_in_any_loadout(client, eid)) continue;
            const auto it = std::find_if(client.items.begin(), client.items.end(),
                                         [&](const ItemInstance& inst) { return inst.id == eid; });
            if (it == client.items.end()) continue;
            const ItemDef* edef = config_.catalog->find(it->def_id);
            if (edef == nullptr || edef->kind != ItemKind::enhancement) continue;
            if (!edef->module_for.empty()) {
                if (out_def == nullptr || !module_fits(*edef, *out_def)) {
                    notify(client.entity, std::format("{} doesn't fit {}.", edef->display_name, sch->name));
                    return;
                }
                mods += (mods.empty() ? "" : ",") + edef->id;
            }
            enh_ids.push_back(eid);
        }
        for (const auto& [rid, amt] : needed) {
            add_material(client.materials, rid, -amt);
        }
        for (const uint64_t eid : enh_ids) {
            store_->remove_item(eid);
            std::erase_if(client.items, [&](const ItemInstance& inst) { return inst.id == eid; });
        }
        const CraftPreview preview =
            craft_odds(*sch, *plan, req.resource_ids, int(enh_ids.size()), station_bonus.value_or(0.0));
        std::array<int, item_grade_count> made{};
        std::array<int, max_sockets + 1> socketed{};
        int extras = 0;
        int quality_low = 0, quality_high = 0;  // (decor's, docs/HOUSING.md, Quality)
        const bool steady = plan->graded && wears_garb(client, "steady_hands");
        for (int i = 0; i < batch; ++i) {
            ItemGrade grade = plan->graded ? CraftingBook::roll_craft_grade(preview, random_unit()) : ItemGrade::standard;
            // Steady Hands: a Flawed one made again, once. A Field Workshop's:
            // no better than Standard (docs/TAILORING.md), and no sockets.
            if (steady && grade == ItemGrade::flawed) grade = CraftingBook::roll_craft_grade(preview, random_unit());
            if (field) grade = std::min(grade, field_workshop_best);
            // Its augment sockets, a roll of their own (docs/AUGMENTS.md).
            const int sockets = plan->sockets && !field ? roll_sockets(preview.sockets, random_unit()) : 0;
            // A crafting perk's chance of one more, of the same grade.
            const int copies =
                (plan->extra_chance > 0.0 && random_unit() < plan->extra_chance ? 2 : 1) * plan->copies;
            extras += copies - 1;
            for (int c = 0; c < copies; ++c) {
                ++made[size_t(grade)];
                ++socketed[size_t(sockets)];
                if (plan->stacked) {
                    grant_stacked_item(client, *out_def, plan->unit_count, grade);
                } else {
                    std::string json = craft_json(*plan, mods, grade, sockets);
                    if (sch->quality) {
                        const int q = decor_quality(grade, preview.material_score, random_unit());
                        json = with_item_json_field(json, "quality", std::to_string(q));
                        quality_low = quality_low == 0 ? q : std::min(quality_low, q);
                        quality_high = std::max(quality_high, q);
                    }
                    client.items.push_back(store_->grant_item({0, client.character, output_id, grade, "", json, 1, mark}));
                }
            }
        }
        save_materials(client);
        ++client.inventory_rev;
        client.last_sync_tick = 0;
        ++client.crafting_rev;
        client.crafting_sync_tick = 0;
        // (Times what its focus cost in materials: the same experience per
        // material at any focus, docs/AUGMENTS.md.)
        const int64_t craft_xp =
            int64_t(std::llround(double(mark_craft_xp(sch->base_xp, mark) * batch) * plan->focus_xp_mult));
        // (The level gap at the schematic's level or its Mk's, the higher:
        // docs/XP_BALANCE.md, Crafting.)
        const int craft_level = std::max(sch->required_level, mark_level(mark));
        earn_profession_xp(client, sch->profession, craft_xp, false, craft_level);
        // Apprentice's Share (docs/TAILORING.md): group members near who are
        // trained in the craft learn a quarter as much from watching.
        if (wears_garb(client, "apprentice_share") && config_.professions != nullptr) {
            for (const uint32_t member : kill_party(client.entity, client.state.position)) {
                Client* m = find(member);
                if (m == nullptr || m == &client || (m->state.position - client.state.position).length() > apprentice_reach ||
                    !licensed(*config_.professions, m->professions, sch->profession)) {
                    continue;
                }
                earn_profession_xp(*m, sch->profession,
                                   std::max<int64_t>(1, int64_t(std::llround(double(craft_xp) * apprentice_share))), false,
                                   craft_level);
            }
        }
        // What it was, for quests' Detail: the crafter's profession, the item,
        // the profession the item levels (a weapon's or armor's), and its kind.
        std::string tags = sch->profession + "," + output_id;
        if (out_def != nullptr) {
            if (config_.professions != nullptr) {
                if (const ProfessionDef* used = mark_profession(*config_.professions, *out_def)) tags += "," + used->id;
            }
            if (out_def->kind == ItemKind::deflector_shield) tags += ",shield";
            if (out_def->kind == ItemKind::armor) tags += ",armor";
            if (out_def->kind == ItemKind::weapon) tags += ",weapon";
            if (out_def->kind == ItemKind::clothing) tags += ",clothing";
        }
        quest_event(client, "craft", tags);
        // "Crafted 3x E-11 Blaster Rifle Mk II (2 Fine, 1 Exceptional)".
        std::string grades;
        for (int g = item_grade_count - 1; plan->graded && g >= 0; --g) {
            if (made[size_t(g)] == 0) continue;
            const std::string_view name = item_grade_name(ItemGrade(g));
            grades += (grades.empty() ? "" : ", ") +
                      (batch + extras > 1 ? std::format("{} {}", made[size_t(g)], name) : std::string(name));
        }
        // "... (2 Fine, 1 Standard; 1 with 3 sockets, 1 with 1 socket)".
        std::string sockets_said;
        for (int n = max_sockets; plan->sockets && n >= 1; --n) {
            if (socketed[size_t(n)] == 0) continue;
            const std::string what = std::format("{} socket{}", n, n == 1 ? "" : "s");
            sockets_said += (sockets_said.empty() ? "" : ", ") +
                            (batch + extras > 1 ? std::format("{} with {}", socketed[size_t(n)], what) : what);
        }
        if (!sockets_said.empty()) grades += (grades.empty() ? "" : "; ") + sockets_said;
        if (quality_high > 0) {
            grades += (grades.empty() ? "" : "; ") +
                      (quality_low == quality_high ? std::format("quality {}", quality_low)
                                                   : std::format("quality {} to {}", quality_low, quality_high));
        }
        show_action(client, "craft", 0, client.state.position);
        notify(client.entity, std::format("Crafted {}x {}{}", batch + extras,
                                          out_def ? item_display_name(*out_def, mark) : sch->name,
                                          grades.empty() ? "" : " (" + grades + ")"));
    }
}

std::optional<GameServer::CraftPlan> GameServer::plan_craft(const Client& client, const SchematicDef& schematic,
                                                            std::span<const std::string> resources, int mark_asked,
                                                            int focus_asked, std::string& why,
                                                            std::optional<Vec3> at) const {
    if (config_.crafting == nullptr || config_.catalog == nullptr) return std::nullopt;
    const CraftingBook& book = *config_.crafting;
    const SchematicDef* sch = &schematic;
    CraftPlan plan;
    // Its crafting perks' (docs/PERKS.md): summed by key in its profession.
    const auto bonus = [&](std::string_view key) {
        return config_.professions ? perk_bonus(*config_.professions, client.professions, sch->profession, key) : 0.0;
    };
    const auto granted = [&](std::string_view profession, std::string_view grant) {
        return config_.professions != nullptr && has_grant(*config_.professions, client.professions, profession, grant);
    };
    // (A Lining Specialist's Armor-Weave Lining: from level 25, two a craft.)
    const bool lining = sch->output_item == armor_weave_item && bonus("lining") > 0;
    const int required = lining ? std::min(sch->required_level, lining_specialist_level) : sch->required_level;
    const int lv = profession_level(config_.professions, client.professions, sch->profession);
    if (lv < required) {
        why = std::format("Requires {} level {}.", sch->profession, required);
        return std::nullopt;
    }
    if (sch->blueprint &&
        std::find(client.blueprints.begin(), client.blueprints.end(), sch->id) == client.blueprints.end()) {
        why = std::format("Learn the blueprint for {} first.", sch->name);
        return std::nullopt;
    }
    plan.level = lv;
    // A Droid Engineer's Repair Bay: advanced kits, four at a time (Field
    // Kits: plain ones two at a time).
    const bool repair_bay = sch->output_item == "droid_repair_kit" && granted("droid_engineer", "repair_bay");
    const bool field_kits = !repair_bay && sch->output_item == "droid_repair_kit" && granted("droid_engineer", "field_kits");
    plan.output_id = repair_bay ? std::string("droid_repair_kit_advanced") : sch->output_item;
    const ItemDef* out_def = config_.catalog->find(plan.output_id);
    plan.out_def = out_def;
    // A Shipwright's Vehicle Mechanic: better speeders and ship parts,
    // from less; and Reinforced Hulls: tougher speeders and Armor parts,
    // for good (docs/SHIPS.md, Part 5).
    const bool speeder_mechanic = sch->profession == "shipwright" &&
                                  (sch->group == "Speeders" || sch->group == "Ship Parts") &&
                                  granted("shipwright", "speeder_mechanic");
    plan.reinforced = sch->profession == "shipwright" && out_def != nullptr &&
                      (out_def->kind == ItemKind::vehicle ||
                       (out_def->kind == ItemKind::ship_part && out_def->slot == "armor")) &&
                      granted("shipwright", "reinforced_hulls");
    // Its mark: up to its crafter's level's (an Ahead of the Curve's one
    // more), costing more the higher (less with Efficient Tooling).
    if (out_def != nullptr && item_takes_marks(*out_def)) {
        const int top = craft_max_mark(lv, int(std::lround(bonus("mark_above"))));
        plan.mark = mark_asked == net::CraftRequest::top_mark ? top : mark_asked;
        if (plan.mark > top) {
            why = std::format("{} takes {} level {}.", mark_name(plan.mark), sch->profession, mark_level(plan.mark));
            return std::nullopt;
        }
    }
    // Focus buys a better grade, so it costs nothing on what has none.
    // (A droid's grade and sockets are gear's: docs/COMPANIONS.md, 2.)
    plan.graded = (out_def != nullptr && item_takes_grade(*out_def) && !out_def->grade) || !sch->droid.empty();
    plan.focus = plan.graded ? std::clamp(focus_asked, 0, 100) : 0;
    const double per_mark = std::max(0.0, mark_material_step - bonus("mark_cost"));
    plan.focus_scale = std::clamp(1.0 - bonus("focus_cost"), 0.0, 1.0);  // a Focused Experimentation's
    // Gear's augment sockets (docs/AUGMENTS.md): a Socket Craft's one more, sometimes.
    plan.sockets = sch->sockets && out_def != nullptr && item_takes_sockets(*out_def);
    // (A droid's too: Extra Bay, docs/COMPANIONS.md, 4.)
    plan.socket_extra = plan.sockets || !sch->droid.empty() ? std::clamp(bonus("socket_extra"), 0.0, 1.0) : 0.0;
    plan.crafter = client.character;
    if (resources.size() < sch->slots.size()) {
        why = "Fill every material slot first.";
        return std::nullopt;
    }
    // A crafting perk's fewer materials (each in turn: 20% and 20% is 36%);
    // a Manufacturing Center city's limits too (H8f).
    double material_mult = speeder_mechanic ? 0.75 : 1.0;
    const Vec3 where = at.value_or(client.state.position);
    if (const CitySpecialization* spec = specialization_at(where, "manufacturing_center")) {
        material_mult *= std::clamp(1.0 - spec->value, 0.0, 1.0);
    }
    if (config_.professions != nullptr) {
        if (const ProfessionProgress* p = find_progress(client.professions, sch->profession)) {
            for (const std::string& id : p->perks) {
                if (const ProfessionPerkDef* perk = config_.professions->find_perk(id)) {
                    for (const auto& [k, v] : perk->bonuses) {
                        if (k == "materials") material_mult *= std::clamp(1.0 - v, 0.0, 1.0);
                    }
                }
            }
        }
    }
    // (What a slot takes at a focus: its mark's, its focus's, the perks'.)
    const auto slot_amount = [&](int amount, int focus) {
        return int64_t(std::max(
            1.0, std::ceil(double(craft_material_amount(amount, plan.mark, focus, per_mark, plan.focus_scale)) *
                               material_mult -
                           1e-6)));
    };
    int64_t used = 0, plain = 0;
    for (size_t i = 0; i < sch->slots.size(); ++i) {
        const ResourceDef* r = book.find_resource(resources[i]);
        if (r == nullptr || !book.resource_has_type(*r, sch->slots[i].type)) {
            why = "Invalid material for schematic slot.";
            return std::nullopt;
        }
        const int64_t amount = slot_amount(sch->slots[i].amount, plan.focus);
        plan.materials[r->id] += amount;
        used += amount;
        plain += slot_amount(sch->slots[i].amount, 0);
    }
    // Experience x the materials it takes over a plain craft's, counted
    // after rounding, so a focused craft never pays less experience per
    // material than plain crafts of the same Mk (the owner, 2027-01-01:
    // "you shouldnt get less exp for using your mats on experimentation
    // instead of spamming"; craft_xp_material_mult).
    plan.focus_xp_mult = craft_xp_material_mult(used, plain);
    plan.grade_bonus = bonus("grade") + (speeder_mechanic ? 0.15 : 0.0);
    // (A Research Center city's limits, H8f.)
    if (const CitySpecialization* spec = specialization_at(where, "research_center")) plan.grade_bonus += spec->value;
    plan.exceptional_mult = 1.0 + bonus("exceptional");
    // (An Armorsmith's Shield Specialist: a Deflector Shield a grade better.
    // A Shipwright's Test Pilot: a speeder or ship part a grade better.)
    if (out_def != nullptr && out_def->kind == ItemKind::deflector_shield) {
        plan.raise = int(std::lround(bonus("shield_grade")));
    } else if (out_def != nullptr && (out_def->kind == ItemKind::vehicle || out_def->kind == ItemKind::ship_part)) {
        plan.raise = int(std::lround(bonus("hull_grade")));
    }
    // A Pharmacologist's medicine rolls as if a module more went in (docs/PROFESSIONS.md).
    plan.pharmacologist = sch->profession == "doctor" && granted("doctor", "pharmacologist");
    // (A Bio-Engineer's Tissue Culture: tissues and additives two at a time.)
    const bool culture = (sch->output_item == "bio_tissue_organic" || sch->output_item == "bio_stim_additive") &&
                         granted("bio_engineer", "tissue_culture");
    // (An Architect's Production Line: furniture and kits, never a deed.)
    plan.deed = out_def != nullptr && out_def->kind == ItemKind::deed;
    plan.extra_chance = culture ? 1.0 : plan.deed ? 0.0 : bonus("extra_item");
    // An Ammo Press's: ammunition and grenades come out so many times over.
    const bool ammo = out_def != nullptr && out_def->kind == ItemKind::ammo;
    const bool ordnance = ammo || (out_def != nullptr && out_def->kind == ItemKind::weapon &&
                                   out_def->archetype == WeaponArchetype::grenade);
    const int press = ordnance ? 1 + std::max(0, int(std::lround(bonus("ammo_batch")))) : 1;
    plan.unit_count = (repair_bay   ? 4
                       : field_kits ? 2
                       : sch->output_count > 1 ? sch->output_count
                                               : (ammo ? out_def->ammo_batch : 1)) *
                      (ammo ? press : 1);
    // Ammunition comes out as a stack. Anything else made several at a time
    // (a schematic's OutputCount, Repair Bay's kits) comes out as so many
    // items, each with its crafter: only ammunition stacks (grant_stacked_item),
    // and until 2026-12-22 such a craft gave one.
    plan.stacked = ammo;
    if (ammo) {
        // (Better materials, more rounds: every round of a kind is the same.)
        plan.unit_count = ammo_yield(plan.unit_count, book.preview_craft(*sch, resources, 0, lv, 0).material_score);
    }
    const int units = ammo ? 1 : plan.unit_count;
    if (!ammo) plan.unit_count = 1;
    const int pressed = (ammo ? 1 : press) * (lining ? 2 : 1);  // grenades: whole ones
    // A Chef's meals: Hearty Portions' two a recipe; Slow Simmer's and
    // Signature Dish's marks on them (meal_effect reads them).
    const bool meal = out_def != nullptr && is_meal(*out_def);
    const int portions = meal ? 1 + std::max(0, int(std::lround(bonus("meal_batch")))) : 1;
    plan.copies = pressed * portions * units;
    plan.simmer = meal ? bonus("simmer") : 0.0;
    plan.signature = meal ? bonus("signature") : 0.0;
    plan.platter = meal && wears_garb(client, "banquet");
    // A Couturier's Exceptional clothing says so (twice its bonus, worn).
    plan.couture = out_def != nullptr && out_def->kind == ItemKind::clothing && bonus("couture") > 0;
    // An Architect's deeds: their maker, and Efficient Design's, Deep
    // Bore's and Master Planner's marks on them (docs/HOUSING.md, Part 5),
    // which the structure carries (structure_mark): an installation's
    // extraction, a house's or guild hall's decor, a factory's speed.
    if (plan.deed) {
        const StructureType* st = config_.structures ? config_.structures->find(out_def->deed) : nullptr;
        plan.json = with_item_json_field("{}", "maker", client.name);
        if (bonus("upkeep") > 0) {
            plan.json = with_item_json_field(plan.json, "upkeep", std::format("{}", efficient_design_upkeep));
        }
        if (st != nullptr && (st->kind == StructureKind::harvester || st->kind == StructureKind::generator) &&
            bonus("extraction") > 0) {
            plan.json = with_item_json_field(plan.json, "extraction", std::format("{}", deep_bore_extraction));
        }
        if (st != nullptr && st->decor_limit > 0 && bonus("planner") > 0) {
            plan.json = with_item_json_field(plan.json, "decor", std::format("{}", master_planner_decor));
        }
        if (st != nullptr && st->kind == StructureKind::factory && bonus("planner") > 0) {
            plan.json = with_item_json_field(plan.json, "factory", std::format("{}", master_planner_factory));
        }
    }
    return plan;
}

CraftPreview GameServer::craft_odds(const SchematicDef& schematic, const CraftPlan& plan,
                                    std::span<const std::string> resources, int modules, double station_bonus) const {
    const int n = std::min(2, modules + (plan.pharmacologist ? 1 : 0));
    CraftPreview preview =
        config_.crafting->preview_craft(schematic, resources, n, plan.level, uint8_t(plan.focus),
                                        plan.grade_bonus + station_bonus, plan.exceptional_mult, plan.focus_scale,
                                        plan.socket_extra);
    // (Gear's Exceptional stays its own roll: Shield Specialist lifts the rest.)
    if (plan.raise != 0) preview.odds = raise_grade_odds(preview.odds, plan.raise, schematic.sockets);
    return preview;
}

void GameServer::craft_component(Client& client, const SchematicDef& schematic, const CraftPlan& plan,
                                 const net::CraftRequest& req) {
    const CraftingBook& book = *config_.crafting;
    const int batch = std::clamp<int>(req.batch_count, 1, 10);
    std::map<std::string, int64_t> needed;
    for (const auto& [rid, amt] : plan.materials) needed[rid] = amt * batch;
    for (const auto& [rid, amt] : needed) {
        if (material_amount(client.materials, rid) < amt) {
            notify(client.entity, "Not enough materials in Material Vault.");
            return;
        }
    }
    for (const auto& [rid, amt] : needed) add_material(client.materials, rid, -amt);
    // Its quality: its materials', as the schematic weighs their stats, its
    // crafter's skill and a little luck, rolled each craft (component_quality).
    const CraftPreview preview = book.preview_craft(schematic, req.resource_ids, 0, plan.level, 0);
    const int64_t each = int64_t(std::max(1, schematic.output_count));
    std::map<int, int64_t> made;  // by batch quality
    for (int i = 0; i < batch; ++i) {
        const std::string batch_id = component_batch_id(
            schematic.component,
            component_quality(preview.material_score, plan.level, plan.grade_bonus, random_unit()));
        add_material(client.materials, batch_id, each);
        made[component_batch_quality(batch_id)] += each;
    }
    const int64_t count = each * batch;
    save_materials(client);
    ++client.crafting_rev;
    client.crafting_sync_tick = 0;
    earn_profession_xp(client, schematic.profession, schematic.base_xp * batch, false, schematic.required_level);
    quest_event(client, "craft", schematic.profession + "," + schematic.component + ",component");
    show_action(client, "craft", 0, client.state.position);
    const ComponentDef* c = book.find_component(schematic.component);
    std::string qualities;
    for (auto it = made.rbegin(); it != made.rend(); ++it) {
        qualities += (qualities.empty() ? "" : ", ") +
                     (made.size() == 1 ? std::format("quality {}", it->first)
                                       : std::format("{} of quality {}", it->second, it->first));
    }
    notify(client.entity, std::format("Crafted {}x {} ({})", count, c ? c->name : schematic.name, qualities));
}

void GameServer::fit_augment(Client& client, uint64_t item_id, uint64_t augment_id, int socket) {
    if (store_ == nullptr || client.character == 0 || config_.catalog == nullptr || item_id == augment_id) return;
    const auto find_item = [&](uint64_t id) {
        return std::find_if(client.items.begin(), client.items.end(), [&](const ItemInstance& inst) { return inst.id == id; });
    };
    const auto item = find_item(item_id);
    const auto augment = find_item(augment_id);
    if (item == client.items.end() || augment == client.items.end()) return;
    const ItemDef* def = config_.catalog->find(item->def_id);
    const ItemDef* adef = config_.catalog->find(augment->def_id);
    if (def == nullptr || adef == nullptr) return;
    // A Sabacc emblem into a card's emblem slot (docs/SABACC.md, Emblems):
    // the same, but one voice emblem to a card.
    const bool emblem = adef->kind == ItemKind::sabacc_emblem;
    if (emblem) {
        const int slots = item_takes_emblems(*def) ? item_sockets(*item) : 0;
        if (const std::string why = emblem_fit_problem(*config_.catalog, *adef, *def, slots, item_modules(*item), socket);
            !why.empty()) {
            notify(client.entity, why);
            return;
        }
    } else if (adef->module_for == "companion") {
        // (docs/COMPANIONS.md, 4: a companion's, from the datapad.)
        notify(client.entity, std::format("{} goes into a companion's enhancement slot: fit it from the datapad.", adef->display_name));
        return;
    } else if (adef->kind != ItemKind::enhancement || adef->module_for.empty() || adef->module_for == "droid") {
        notify(client.entity, std::format("{} isn't an augment.", adef->display_name));
        return;
    }
    const int sockets = emblem ? item_sockets(*item) : item_takes_sockets(*def) ? item_sockets(*item) : 0;
    if (!emblem && sockets == 0) {
        notify(client.entity, std::format("{} has no augment sockets.", def->display_name));
        return;
    }
    if (!emblem && !module_fits(*adef, *def)) {
        notify(client.entity, std::format("{} doesn't fit {}.", adef->display_name, def->display_name));
        return;
    }
    if (socket < 0 || socket >= sockets) return;
    if (in_combat(client)) {
        notify(client.entity, emblem ? "Not in a fight: fitting an emblem takes a steady hand."
                                     : "Not in a fight: fitting an augment takes a steady hand.");
        return;
    }
    // Into that socket: an augment already there is destroyed; an empty one
    // takes it after those fitted (they fill in order).
    std::vector<std::string> mods = item_modules(*item);
    std::string destroyed;
    if (socket < int(mods.size())) {
        if (const ItemDef* old = config_.catalog->find(mods[size_t(socket)])) destroyed = old->display_name;
        mods[size_t(socket)] = adef->id;
    } else {
        mods.push_back(adef->id);
    }
    std::string list;
    for (const std::string& id : mods) list += (list.empty() ? "" : ",") + id;
    std::string json = with_item_json_field(item->color_json, "mods", list);
    json = with_item_json_field(json, "sockets", std::to_string(sockets));
    if (!store_->update_item_colors(item->id, json)) return;
    item->color_json = json;
    // The augment is spent (one of a stack).
    if (augment->quantity > 1) {
        --augment->quantity;
        store_->update_item_quantity(augment->id, augment->quantity);
    } else {
        store_->remove_item(augment_id);
        client.items.erase(augment);
    }
    rebuild_client_loadouts(client);
    ++client.inventory_rev;
    client.last_sync_tick = 0;
    notify(client.entity, destroyed.empty()
                              ? std::format("Fitted {} into {}.", adef->display_name, def->display_name)
                              : std::format("Fitted {} into {}; the {} in that {} is destroyed.", adef->display_name,
                                            def->display_name, destroyed, emblem ? "slot" : "socket"));
}

std::string GameServer::craft_json(const CraftPlan& plan, const std::string& mods, ItemGrade grade, int sockets) const {
    std::string json = with_item_json_field(plan.json, "mods", mods);
    if (sockets > 0) json = with_item_json_field(json, "sockets", std::to_string(std::clamp(sockets, 0, max_sockets)));
    if (plan.crafter != 0) json = with_item_json_field(json, "crafter", std::to_string(plan.crafter));
    if (plan.couture && grade >= ItemGrade::exceptional) json = with_item_json_field(json, "couture", "1");
    if (plan.simmer > 0) json = with_item_json_field(json, "simmer", std::format("{}", 1.0 + plan.simmer));
    if (plan.signature > 0 && grade >= ItemGrade::exceptional) {
        json = with_item_json_field(json, "signature", std::format("{}", 1.0 + plan.signature));
    }
    if (plan.reinforced) json = with_item_json_field(json, "hull", std::format("{}", reinforced_hull_factor));
    if (plan.platter) json = with_item_json_field(json, "platter", "1");
    return json;
}

} // namespace swbfo::core
