// Factories (docs/HOUSING.md, Part 4, H7): a factory runs one of its
// owner's Recipe Presets (its Mk and modules too), worked out at loading
// with their crafting then (plan_craft; the factory's grade as a private
// station's), a craft every 10 minutes at Standard, from its input hopper
// (materials from the vault, modules from the inventory) into its output
// hopper (collected into the inventory, at a Harvester Network terminal or
// by it). It's worked out lazily with the installations (run_factory). No
// experience.

#include <algorithm>
#include <cmath>
#include <format>

#include "swbfo/core/persistence.h"
#include "swbfo/core/server.h"

namespace swbfo::core {

namespace {

constexpr double factory_reach = 12.0;  // meters from its ground: worked by it

std::string crafts(int n) { return std::format("{} craft{}", n, n == 1 ? "" : "s"); }

} // namespace

bool GameServer::near_structure(const Client& client, const PlacedStructure& s, double reach) const {
    if (!config_.structures || s.type < 0) return false;
    const StructureBox b = structure_box(config_.structures->types()[size_t(s.type)], s.placement);
    const Vec3 me = client.state.position;
    const double dx = std::max({b.min_x - me.x, 0.0, me.x - b.max_x});
    const double dz = std::max({b.min_z - me.z, 0.0, me.z - b.max_z});
    return std::hypot(dx, dz) <= reach;
}

void GameServer::factory_detail(net::StructureDetail& d, const PlacedStructure& s, const Client& client) const {
    if (!config_.structures) return;
    const StructureType& t = config_.structures->types()[size_t(s.type)];
    if (t.kind != StructureKind::factory) return;
    const FactoryRun& run = s.factory;
    d.can_collect = d.can_manage ||
                    std::find(s.hoppers.begin(), s.hoppers.end(), client.name) != s.hoppers.end();
    d.running = s.installation.running;
    d.status = factory_status(s, t, maintenance_rate(s));
    d.rate = float(factory_rate(t, s));
    d.factory_preset = run.preset;
    d.factory_schematic = run.schematic;
    d.factory_item = run.item;
    d.factory_mark = uint8_t(std::clamp(run.mark, 0, 255));
    d.factory_count = uint16_t(std::clamp(run.count, 0, 65535));
    d.factory_made = uint16_t(std::clamp(run.made, 0, 65535));
    d.factory_supplied = uint16_t(std::clamp(factory_supplied_crafts(s), 0, 65535));
    d.factory_progress = float(std::clamp(run.progress, 0.0, 1.0));
    if (run.graded) {
        d.factory_odds = {float(run.odds.flawed), float(run.odds.standard), float(run.odds.fine),
                          float(run.odds.exceptional)};
    }
    for (const MaterialStack& m : run.materials) {
        if (d.factory_materials.size() >= net::max_hopper_entries) break;
        d.factory_materials.push_back({m.resource_id, float(m.amount)});
    }
    for (const std::string& def : run.modules) {
        if (d.factory_modules.size() >= net::max_factory_modules) break;
        if (std::any_of(d.factory_modules.begin(), d.factory_modules.end(),
                        [&](const net::StructureDetail::Module& m) { return m.item == def; })) {
            continue;
        }
        d.factory_modules.push_back({def, uint8_t(std::count(run.modules.begin(), run.modules.end(), def)),
                                     uint16_t(std::clamp(factory_module_count(run, def), 0, 65535))});
    }
    d.output_capacity = uint16_t(std::clamp(factory_capacity(t, s.grade), 0, 65535));
    if (d.can_collect) {
        for (const HopperStack& h : s.installation.hopper) {
            if (d.hopper.size() >= net::max_hopper_entries) break;
            d.hopper.push_back({h.resource, float(h.amount)});
        }
        for (const FactoryOutput& o : s.output) {
            if (d.output.size() >= net::max_factory_outputs) break;
            d.output.push_back({o.item, uint8_t(std::clamp(o.grade, 0, 255)), uint8_t(std::clamp(o.mark, 0, 255)),
                                uint16_t(std::clamp(o.quantity, 1, 65535)), uint16_t(std::clamp(o.count, 0, 65535))});
        }
    }
    if (d.can_manage) d.hoppers = s.hoppers;
}

bool GameServer::empty_output_to_owner(PlacedStructure& s) {
    // (The modules it holds go back with its output.)
    for (FactoryOutput& m : s.factory.module_stock) {
        if (m.count > 0) s.output.push_back(std::move(m));
    }
    s.factory.module_stock.clear();
    if (s.output.empty()) return true;
    if (s.owner == 0 || config_.catalog == nullptr) {
        s.output.clear();
        return true;
    }
    // Into their inventory where they're playing, else the store's.
    for (GameServer* g : all_servers()) {
        for (Client& c : g->clients_) {
            if (c.character != s.owner || g->store_ == nullptr) continue;
            for (const FactoryOutput& o : s.output) {
                const ItemDef* def = g->config_.catalog ? g->config_.catalog->find(o.item) : nullptr;
                if (def == nullptr) continue;
                for (int i = 0; i < o.count; ++i) {
                    // Ammunition as a stack; anything else one item each (an
                    // output of several a craft saved before 2026-12-22 too).
                    if (def->kind == ItemKind::ammo) {
                        g->grant_stacked_item(c, *def, o.quantity, clamp_grade(o.grade));
                    } else {
                        for (int u = 0; u < std::max(1, o.quantity); ++u) {
                            c.items.push_back(g->store_->grant_item(
                                {0, c.character, o.item, clamp_grade(o.grade), "", o.json, 1, o.mark}));
                        }
                    }
                }
            }
            ++c.inventory_rev;
            c.last_sync_tick = 0;
            s.output.clear();
            return true;
        }
    }
    if (store_ == nullptr) return true;
    try {
        while (!s.output.empty()) {
            FactoryOutput& o = s.output.back();
            for (; o.count > 0; --o.count) {
                store_->grant_item({0, s.owner, o.item, clamp_grade(o.grade), "", o.json, o.quantity, o.mark});
            }
            s.output.pop_back();
        }
    } catch (const std::exception& error) {
        say(std::format("structure {}: its output couldn't go to its owner ({})", s.id, error.what()));
        return false;
    }
    return true;
}

std::string GameServer::factory_action(Client& client, GameServer& home, PlacedStructure& s,
                                       const net::StructureRequest& request, std::string& message) {
    using A = net::StructureRequest;
    const StructureType& t = home.config_.structures->types()[size_t(s.type)];
    if (t.kind != StructureKind::factory) return "That isn't a factory.";
    const bool owner = s.owner != 0 && s.owner == client.character;
    const bool admin = owner || std::find(s.admins.begin(), s.admins.end(), client.name) != s.admins.end();
    const bool collector =
        admin || std::find(s.hoppers.begin(), s.hoppers.end(), client.name) != s.hoppers.end();
    FactoryRun& run = s.factory;
    InstallationState& st = s.installation;
    const bool reached = (&home == this && near_structure(client, s, factory_reach)) || at_network(client);
    const std::string where = "at a Harvester Network terminal (every town's artisan terminals, or one placed in "
                              "a house) or by the factory";
    // A def's module items in the client's inventory they may give (not in a loadout).
    const auto spare_modules = [&](const std::string& def) {
        std::vector<size_t> out;
        for (size_t i = 0; i < client.items.size(); ++i) {
            if (client.items[i].def_id == def && !item_in_any_loadout(client, client.items[i].id)) out.push_back(i);
        }
        return out;
    };
    // Materials (from the client's vault) and modules (from their
    // inventory) for up to `wanted` more crafts into it: the crafts' worth
    // put in.
    const auto fill = [&](int wanted) {
        int n = std::max(0, wanted);
        for (const MaterialStack& m : run.materials) {
            if (m.amount > 0) n = std::min<int>(n, int(material_amount(client.materials, m.resource_id) / m.amount));
        }
        for (const std::string& def : run.modules) {
            const int each = int(std::count(run.modules.begin(), run.modules.end(), def));
            n = std::min(n, int(spare_modules(def).size()) / each);
        }
        if (n <= 0) return 0;
        for (const MaterialStack& m : run.materials) {
            add_material(client.materials, m.resource_id, -m.amount * n);
            hopper_add(st, m.resource_id, double(m.amount * n));
        }
        save_materials(client);
        ++client.crafting_rev;
        client.crafting_sync_tick = 0;
        std::vector<std::string> taken = run.modules;
        std::sort(taken.begin(), taken.end());
        taken.erase(std::unique(taken.begin(), taken.end()), taken.end());
        bool moved = false;
        for (const std::string& def : taken) {
            const int each = int(std::count(run.modules.begin(), run.modules.end(), def));
            std::vector<size_t> spare = spare_modules(def);
            std::vector<uint64_t> ids;
            for (int k = 0; k < each * n && k < int(spare.size()); ++k) {
                const ItemInstance& inst = client.items[spare[size_t(k)]];
                const auto it = std::find_if(run.module_stock.begin(), run.module_stock.end(), [&](const FactoryOutput& m) {
                    return m.item == inst.def_id && m.grade == int(inst.grade) && m.json == inst.color_json;
                });
                if (it == run.module_stock.end()) {
                    run.module_stock.push_back({inst.def_id, int(inst.grade), 0, 1, inst.color_json, 1});
                } else {
                    ++it->count;
                }
                ids.push_back(inst.id);
            }
            for (const uint64_t id : ids) {
                store_->remove_item(id);
                std::erase_if(client.items, [&](const ItemInstance& i) { return i.id == id; });
                moved = true;
            }
        }
        if (moved) {
            ++client.inventory_rev;
            client.last_sync_tick = 0;
        }
        return n;
    };
    // Its input hopper's whole units into the client's vault, its modules
    // into their inventory.
    const auto empty_input = [&] {
        int64_t total = 0;
        for (const FactoryOutput& m : run.module_stock) {
            for (int k = 0; k < m.count; ++k) {
                client.items.push_back(
                    store_->grant_item({0, client.character, m.item, clamp_grade(m.grade), "", m.json, 1}));
                ++total;
            }
        }
        if (!run.module_stock.empty()) {
            run.module_stock.clear();
            ++client.inventory_rev;
            client.last_sync_tick = 0;
        }
        for (const HopperStack& h : st.hopper) {
            const int64_t n = int64_t(std::floor(h.amount + 1e-6));
            if (n <= 0) continue;
            add_material(client.materials, h.resource, n);
            total += n;
        }
        st.hopper.clear();
        if (total > 0) {
            save_materials(client);
            ++client.crafting_rev;
            client.crafting_sync_tick = 0;
        }
        return total;
    };
    const int every = int(std::lround(60.0 / std::max(0.01, factory_rate(t, s))));
    switch (request.action) {
    case A::collect: {
        if (!collector) return "Only its owner, admins and Hopper list collect from it.";
        if (!reached) return "Collect " + where + ".";
        if (store_ == nullptr || client.character == 0 || config_.catalog == nullptr) return "Collecting needs a saved character.";
        int taken = 0;
        std::string got;
        for (auto it = s.output.begin(); it != s.output.end();) {
            const ItemDef* def = config_.catalog->find(it->item);
            if ((!request.text.empty() && it->item != request.text) || def == nullptr) {
                ++it;
                continue;
            }
            for (int i = 0; i < it->count; ++i) {
                // (As empty_output_to_owner: ammunition stacked, else one each.)
                if (def->kind == ItemKind::ammo) {
                    grant_stacked_item(client, *def, it->quantity, clamp_grade(it->grade));
                } else {
                    for (int u = 0; u < std::max(1, it->quantity); ++u) {
                        client.items.push_back(store_->grant_item(
                            {0, client.character, it->item, clamp_grade(it->grade), "", it->json, 1, it->mark}));
                    }
                }
            }
            taken += it->count;
            const ItemGrade grade = clamp_grade(it->grade);
            got += std::format("{}{} {}{}", got.empty() ? "" : ", ", it->count, item_display_name(*def, it->mark),
                               grade == ItemGrade::standard ? std::string() : " (" + std::string(item_grade_name(grade)) + ")");
            it = s.output.erase(it);
        }
        if (taken == 0) return "Its output hopper is empty.";
        ++client.inventory_rev;
        client.last_sync_tick = 0;
        message = std::format("Collected {} into your inventory.", got);
        return {};
    }
    case A::factory_load: {
        if (!owner) return "Only its owner loads it: it makes things with their crafting.";
        if (!reached) return "Load it " + where + ".";
        if (config_.crafting == nullptr || config_.catalog == nullptr || store_ == nullptr || client.character == 0) {
            return "It can't make anything here.";
        }
        const auto preset = std::find_if(client.presets.begin(), client.presets.end(),
                                         [&](const RecipePreset& p) { return p.name == request.text; });
        if (preset == client.presets.end()) return "Choose one of your Recipe Presets.";
        const SchematicDef* sch = config_.crafting->find_schematic(preset->schematic_id);
        if (sch == nullptr) return "That preset's schematic is no longer made.";
        if (!sch->droid.empty()) return std::format("{} is assembled by hand, at a station.", sch->name);
        // (Components are a crafter's own work: docs/MATERIALS.md.)
        if (!sch->component.empty()) return std::format("{} is made by hand, at a station.", sch->name);
        if (!station_makes(t.station, sch->profession)) {
            return std::format("A {} doesn't make {}: that's done at a {}.", t.name, sch->name,
                               station_name(station_for(sch->profession)));
        }
        if (config_.professions != nullptr && !licensed(*config_.professions, client.professions, sch->profession)) {
            const ProfessionDef* def = config_.professions->find(sch->profession);
            return std::format("Learn {} from a trainer first.", def ? def->name : sch->profession);
        }
        std::string why;
        const std::optional<CraftPlan> plan =
            plan_craft(client, *sch, preset->resource_ids, preset->mark, preset->exp_quality_pct, why,
                       s.placement.position);
        if (!plan) return why;
        if (plan->out_def == nullptr) return "It can't make that.";
        // Its modules, as a hand craft takes them: as many as the schematic
        // has slots; a module for something else refused.
        std::vector<std::string> modules;
        std::string mods;
        for (const std::string& def_id : preset->enhancement_defs) {
            if (int(modules.size()) >= sch->enhancement_slots) break;
            const ItemDef* edef = config_.catalog->find(def_id);
            if (edef == nullptr || edef->kind != ItemKind::enhancement) continue;
            if (!edef->module_for.empty()) {
                if (!module_fits(*edef, *plan->out_def)) return std::format("{} doesn't fit {}.", edef->display_name, sch->name);
                mods += (mods.empty() ? "" : ",") + edef->id;
            }
            modules.push_back(edef->id);
        }
        // What it had back in the vault first, and the new run.
        const int64_t returned = empty_input();
        FactoryRun next;
        next.preset = preset->name;
        next.schematic = sch->id;
        next.item = plan->output_id;
        next.mark = plan->mark;
        next.count = std::clamp<int>(int(std::min<int64_t>(request.amount, max_factory_count)), 1, max_factory_count);
        next.copies = std::max(1, plan->copies);
        next.quantity = plan->stacked ? std::max(1, plan->unit_count) : 1;
        next.graded = plan->graded;
        const CraftPreview odds =
            craft_odds(*sch, *plan, preset->resource_ids, int(modules.size()), station_grade_bonus(s.grade));
        next.odds = odds.odds;
        if (plan->sockets) next.sockets = odds.sockets;  // (docs/AUGMENTS.md)
        if (sch->quality) next.quality = odds.material_score;  // (docs/HOUSING.md, Quality)
        next.extra = plan->extra_chance;
        for (const auto& [rid, amt] : plan->materials) next.materials.push_back({rid, amt});
        next.modules = modules;
        next.json = craft_json(*plan, mods, ItemGrade::standard);
        next.json_top = craft_json(*plan, mods, ItemGrade::exceptional);
        if (next.json_top == next.json) next.json_top.clear();
        run = std::move(next);
        st.running = false;
        st.harvested_at = home.unix_now();
        const int put = fill(run.count);
        message = std::format("Loaded {} ({}x {}{}): {} for {} of {} in its input hopper", run.preset, run.count,
                              item_display_name(*plan->out_def, run.mark),
                              run.copies > 1 ? std::format(", {} a craft", run.copies) : std::string(),
                              run.modules.empty() ? "materials" : "materials and modules", crafts(put),
                              crafts(run.count));
        if (returned > 0) message += "; what it held before is back with you";
        message += ". Start it to begin.";
        return {};
    }
    case A::factory_fill: {
        if (!admin) return "Only its owner and admins fill it.";
        if (!reached) return "Fill it " + where + ".";
        if (run.schematic.empty()) return "Load a Recipe Preset into it first.";
        if (run.made >= run.count) return "Its run is done: load it again.";
        const int wanted = run.count - run.made - factory_supplied_crafts(s);
        if (wanted <= 0) return "It has the materials for the rest of its run.";
        const int put = fill(wanted);
        if (put == 0) return run.modules.empty() ? "You haven't the materials for a craft."
                                                 : "You haven't the materials and modules for a craft.";
        message = std::format("Materials for {} more in its input hopper ({} of the {} left).", crafts(put),
                              factory_supplied_crafts(s), run.count - run.made);
        return {};
    }
    case A::factory_unload: {
        if (!owner) return "Only its owner unloads it.";
        if (!reached) return "Unload it " + where + ".";
        if (run.schematic.empty() && st.hopper.empty() && run.module_stock.empty()) return "Nothing is loaded.";
        const bool had_modules = !run.module_stock.empty();
        const int64_t returned = empty_input();
        run = {};
        st.running = false;
        message = returned > 0 ? std::format("Unloaded: its materials back in your Material Vault{}.",
                                             had_modules ? ", its modules in your inventory" : "")
                               : std::string("Unloaded.");
        return {};
    }
    case A::start:
        if (!admin) return "Only its owner and admins start it.";
        if (run.schematic.empty()) return "Load a Recipe Preset into it first.";
        if (run.made >= run.count) return "Its run is done: load it again.";
        if (st.running) return "It's running already.";
        st.running = true;
        st.harvested_at = home.unix_now();
        message = std::format("It's running: a craft every {} minutes.", every);
        if (!factory_supplied(s)) message += " It needs materials first.";
        return {};
    case A::stop:
        if (!admin) return "Only its owner and admins stop it.";
        if (!st.running) return "It's stopped already.";
        st.running = false;
        message = "It's stopped.";
        return {};
    default:
        return "A factory doesn't do that.";
    }
}

} // namespace swbfo::core
