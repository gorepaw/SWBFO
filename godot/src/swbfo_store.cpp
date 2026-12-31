#include "swbfo_store.h"

#include <cmath>
#include <cstdio>
#include <exception>

#include <godot_cpp/core/class_db.hpp>

#include "swbfo/core/body.h"
#include "swbfo/core/crafting.h"
#include "swbfo/core/name_rules.h"
#include "swbfo/core/sabacc.h"
#include "swbfo/core/ships.h"
#include "swbfo/core/specialist.h"
#include "swbfo/core/species.h"

namespace swbfo::godot_bindings {

namespace {

std::string to_std(const godot::String& s) {
    return s.utf8().get_data();
}

godot::Dictionary to_dict(const core::CharacterRecord& r) {
    godot::Dictionary out;
    out["id"] = int64_t(r.id);
    out["name"] = godot::String::utf8(r.name.c_str());
    out["species"] = godot::String::utf8(r.species.c_str());
    out["gender"] = godot::String::utf8(r.gender.c_str());
    out["location"] = godot::String::utf8(r.location.c_str());
    out["appearance"] = godot::String::utf8(r.appearance.c_str());
    out["position"] = godot::Vector3(real_t(r.position.x), real_t(r.position.y), real_t(r.position.z));
    out["yaw"] = double(r.yaw);
    out["credits"] = int64_t(r.credits);
    out["faction_points"] = int64_t(r.faction_points);
    out["experience"] = int64_t(r.experience);
    out["active_loadout"] = int64_t(r.active_loadout);
    return out;
}

godot::Dictionary to_dict(const core::ItemInstance& inst) {
    godot::Dictionary out;
    out["id"] = int64_t(inst.id);
    out["owner_id"] = int64_t(inst.owner_id);
    out["def_id"] = godot::String::utf8(inst.def_id.c_str());
    out["grade"] = int64_t(inst.grade);
    out["mark"] = int64_t(inst.mark);
    out["quantity"] = int64_t(inst.quantity);
    out["custom_name"] = godot::String::utf8(inst.custom_name.c_str());
    out["color_json"] = godot::String::utf8(inst.color_json.c_str());
    return out;
}

godot::Dictionary to_dict(const core::CharacterLoadout& lo) {
    godot::Dictionary out;
    out["slot_index"] = int64_t(lo.slot_index);
    out["name"] = godot::String::utf8(lo.name.c_str());
    out["primary_id"] = int64_t(lo.primary_id);
    out["sidearm_id"] = int64_t(lo.sidearm_id);
    out["secondary_id"] = int64_t(lo.secondary_id);
    godot::Dictionary gear, app;
    for (const auto& [k, v] : lo.gear_ids) {
        gear[godot::String::utf8(k.c_str())] = int64_t(v);
    }
    for (const auto& [k, v] : lo.appearance_ids) {
        app[godot::String::utf8(k.c_str())] = int64_t(v);
    }
    out["gear_ids"] = gear;
    out["appearance_ids"] = app;
    godot::Array hidden;  // its hidden Cosmetic Override slots (bug report 318)
    for (const std::string& slot : lo.appearance_hidden) hidden.push_back(godot::String::utf8(slot.c_str()));
    out["appearance_hidden"] = hidden;
    out["companion"] = godot::String::utf8(lo.companion.c_str());
    return out;
}

godot::Array modifier_array(const std::vector<core::StatModifier>& modifiers) {
    godot::Array mods;
    for (const core::StatModifier& m : modifiers) {
        godot::Dictionary md;
        const std::string_view sname = core::stat_name(m.stat);
        md["stat_name"] = godot::String::utf8(sname.data(), int(sname.size()));
        md["add"] = m.add;
        md["multiply"] = m.multiply;
        mods.push_back(md);
    }
    return mods;
}

godot::Dictionary hit_effect_dict(const core::HitEffect& e) {
    godot::Dictionary out;
    out["id"] = godot::String::utf8(e.id.c_str());
    out["name"] = godot::String::utf8(e.name.c_str());
    out["chance"] = e.chance;
    out["duration"] = e.duration;
    out["damage_per_second"] = e.damage_per_second;
    const std::string_view dt = core::damage_type_name(e.damage_type);
    out["damage_type"] = godot::String::utf8(dt.data(), int(dt.size()));
    out["modifiers"] = modifier_array(e.modifiers);
    return out;
}

// A perk in words: "+2% run speed", "5% tighter spread".
godot::String perk_line(const core::StatModifier& m) {
    std::string name(core::stat_name(m.stat));
    std::string what = name;
    if (name.rfind("mitigation", 0) == 0) {
        what = name == "mitigation" ? "resistance to everything" : name.substr(11) + " resistance";
    } else if (name == "explosion_push_resist") {
        what = "blast knockback resistance";
    } else if (name == "effect_resistance") {
        what = "resistance to debuffs";
    } else {
        for (char& c : what) {
            if (c == '_') c = ' ';
        }
    }
    char text[96];
    if (name == "ammo_saving") {  // "-25% ammo use" (every fourth shot free)
        std::snprintf(text, sizeof text, "%+.0f%% ammo use", -m.add * 100);
    } else if (m.add != 0) {
        const bool share = name.rfind("mitigation", 0) == 0 || name == "explosion_push_resist" ||
                           name == "effect_resistance" || name == "healing_received" || name == "ability_cooldown";
        if (share) {
            std::snprintf(text, sizeof text, "%+.1f%% %s", m.add * 100, what.c_str());
        } else {
            const char* unit = name == "shield_delay" ? "s" : "";
            std::snprintf(text, sizeof text, "%+.0f%s %s", m.add, unit, what.c_str());
        }
    } else {
        std::snprintf(text, sizeof text, "%+.0f%% %s", (m.multiply - 1) * 100, what.c_str());
    }
    std::string s = text;
    if (s.find(".0%") != std::string::npos) s.erase(s.find(".0%"), 2);
    return godot::String::utf8(s.c_str());
}

godot::String perk_line(const core::WeaponModifier& m) {
    const double pct = std::abs(m.multiply - 1) * 100;
    const bool less = m.multiply < 1;
    const char* what = "";
    switch (m.field) {
    case core::WeaponModifier::spread: what = less ? "tighter spread" : "wider spread"; break;
    case core::WeaponModifier::heat: what = less ? "less heat" : "more heat"; break;
    case core::WeaponModifier::reload: what = less ? "faster reload" : "slower reload"; break;
    case core::WeaponModifier::recovery: what = less ? "slower bloom recovery" : "faster bloom recovery"; break;
    case core::WeaponModifier::range: what = less ? "shorter full-damage range" : "longer full-damage range"; break;
    case core::WeaponModifier::speed: what = less ? "faster swings" : "slower swings"; break;
    case core::WeaponModifier::lunge: what = less ? "shorter lunge" : "stronger lunge"; break;
    case core::WeaponModifier::disrupt: what = less ? "weaker shield disruption" : "stronger shield disruption"; break;
    case core::WeaponModifier::velocity: what = less ? "slower bolts" : "faster bolts"; break;
    case core::WeaponModifier::headshot: what = less ? "less headshot damage" : "more headshot damage"; break;
    case core::WeaponModifier::crit: what = less ? "less critical hit chance" : "more critical hit chance"; break;
    case core::WeaponModifier::vehicle: what = less ? "less damage to vehicles" : "more damage to vehicles"; break;
    case core::WeaponModifier::shield: what = less ? "less damage to shields" : "more damage to shields"; break;
    case core::WeaponModifier::swap: what = less ? "faster weapon swap" : "slower weapon swap"; break;
    case core::WeaponModifier::recoil: what = less ? "less recoil" : "more recoil"; break;
    case core::WeaponModifier::aim: what = less ? "slower aiming down sights" : "faster aiming down sights"; break;
    case core::WeaponModifier::reach: what = less ? "shorter reach" : "longer reach"; break;
    }
    char text[96];
    std::snprintf(text, sizeof text, "%.0f%% %s", pct, what);
    return godot::String::utf8(text);
}

godot::Array perk_lines(const core::ProfessionPerk& perk) {
    godot::Array out;
    for (const core::StatModifier& m : perk.stats) out.push_back(perk_line(m));
    for (const core::WeaponModifier& m : perk.weapons) out.push_back(perk_line(m));
    return out;
}

godot::Dictionary to_dict(const core::ItemDef& d, const core::ItemCatalog& catalog) {
    godot::Dictionary out;
    out["id"] = godot::String::utf8(d.id.c_str());
    out["name"] = godot::String::utf8(d.display_name.c_str());
    out["description"] = godot::String::utf8(d.description.c_str());
    out["kind"] = godot::String::utf8(std::string(core::item_kind_name(d.kind)).c_str());
    out["slot"] = godot::String::utf8(d.slot.c_str());
    out["armor_class"] = godot::String::utf8(d.armor_class.c_str());  // armor's: light, medium, heavy (the tooltip says)
    out["archetype"] = godot::String::utf8(core::weapon_archetype_info(d.archetype).id.c_str());
    out["anim_set"] = godot::String::utf8(d.anim_set.c_str());
    out["faction"] = godot::String::utf8(d.faction.c_str());
    out["required_rank"] = godot::String::utf8(std::string(core::reputation_tier_name(d.required_rank)).c_str());
    out["required_rep"] = int64_t(core::reputation_threshold(d.required_rank));
    out["required_quest"] = godot::String::utf8(d.required_quest.c_str());
    out["cost_fp"] = int64_t(d.cost_faction_points);
    out["cost_credits"] = int64_t(d.cost_credits);
    out["quartermaster_ware"] = d.quartermaster_ware;  // its faction's quartermaster's, for credits
    out["sell_value"] = int64_t(d.sell_value);
    out["no_trade"] = core::item_no_trade(d);  // stays with its owner: no stall, container or sale
    out["no_destroy"] = d.no_destroy;          // the destroy button is hidden (the rescue beacon)
    // A Tailor's garb (docs/TAILORING.md): trade garb's effect, or the line
    // (doctor, force) whose stats it carries.
    if (const core::GarbEffect* g = core::garb_effect(d.garb)) {
        out["garb"] = godot::String::utf8(g->id.data(), int(g->id.size()));
        out["garb_name"] = godot::String::utf8(g->name.data(), int(g->name.size()));
        out["garb_text"] = godot::String::utf8(g->text.data(), int(g->text.size()));
    }
    out["garb_line"] = godot::String::utf8(d.garb_line.c_str());
    out["salvageable"] = core::salvageable(d);  // the workbench's Salvage tab lists only these
    // Grades: whether its copies have one, and the grade its def fixes (-1: none).
    out["graded"] = core::item_takes_grade(d);
    out["grade"] = d.grade ? int64_t(*d.grade) : int64_t(-1);
    out["heal_amount"] = d.heal_amount;
    out["teaches"] = godot::String::utf8(d.teaches.c_str());
    // What its Use button says (ItemTooltip.use_label): its own verb, else from what using it does.
    out["use_label"] = godot::String::utf8(d.use_label.c_str());
    out["meal"] = core::is_meal(d);
    out["structure_kit"] = core::is_structure_kit(d);
    out["companion"] = godot::String::utf8(d.companion.c_str());  // a dungeon familiar's template (docs/COMPANIONS.md, 7)
    out["companion_item"] = core::is_companion_item(d);           // an egg, a droid, a carrier or a familiar
    out["town"] = godot::String::utf8(d.town.c_str());  // a city quartermaster's blueprint: its town's id
    if (!d.cost_tokens.empty()) {
        // A token quartermaster's price (docs/DUNGEONS.md, E5): [{id, name, count}].
        godot::Array tokens;
        for (const auto& [token, count] : d.cost_tokens) {
            godot::Dictionary td;
            td["id"] = godot::String::utf8(token.c_str());
            const core::ItemDef* t = catalog.find(token);
            td["name"] = godot::String::utf8((t ? t->display_name : token).c_str());
            td["count"] = int64_t(count);
            tokens.push_back(td);
        }
        out["cost_tokens"] = tokens;
    }
    if (const core::ItemSet* set = d.item_set.empty() ? nullptr : catalog.item_set(d.item_set)) {
        // A set piece: its set's name and bonuses, for the tooltip.
        godot::Dictionary sd;
        sd["id"] = godot::String::utf8(set->id.c_str());
        sd["name"] = godot::String::utf8(set->name.c_str());
        godot::Array bonuses;
        for (const core::ItemSetBonus& b : set->bonuses) {
            godot::Dictionary bd;
            bd["pieces"] = int64_t(b.pieces);
            const std::string_view sname = core::stat_name(b.modifier.stat);
            bd["stat_name"] = godot::String::utf8(sname.data(), int(sname.size()));
            bd["add"] = b.modifier.add;
            bd["multiply"] = b.modifier.multiply;
            bonuses.push_back(bd);
        }
        sd["bonuses"] = bonuses;
        godot::PackedStringArray pieces;
        for (const core::ItemDef& other : catalog.all()) {
            if (other.item_set == set->id) pieces.push_back(godot::String::utf8(other.display_name.c_str()));
        }
        sd["pieces"] = pieces;
        out["set"] = sd;
    }
    out["basic"] = d.basic;
    // Finished gear its blueprint's quartermaster sells too (docs/CRAFTING.md): that blueprint's id.
    out["sold_with_blueprint"] = godot::String::utf8(d.sold_with_blueprint.c_str());
    if (!d.dye_variables.empty()) {
        // Dyes (docs/CRAFTING.md): which dye color each of its palettes'
        // entries is ({variable: [color ids]}), for the Dye tab's locks.
        godot::Dictionary colors;
        for (const core::DyeVariable& v : d.dye_variables) {
            godot::PackedStringArray ids;
            if (const std::vector<std::string>* palette = catalog.dye_palette(v.palette)) {
                for (const std::string& id : *palette) ids.push_back(godot::String::utf8(id.c_str()));
            }
            colors[godot::String::utf8(v.variable.c_str())] = ids;
        }
        out["dye_colors"] = colors;
    }
    if (d.kind == core::ItemKind::sabacc_card) {
        // A Sabacc card: its spec and face.
        out["card"] = godot::String::utf8(d.sabacc_card.c_str());
        if (const auto card = core::sabacc_card_from_spec(d.sabacc_card)) {
            out["card_label"] = godot::String::utf8(core::sabacc_card_label(*card).c_str());
        }
    }
    if (d.kind == core::ItemKind::sabacc_emblem) {
        // A Sabacc emblem (docs/SABACC.md, Emblems): whose standing it pays,
        // its pip's colour, and whether it's an Exalted show (and a voice).
        out["reputation"] = godot::String::utf8(d.emblem_reputation.c_str());
        out["reputation_name"] = godot::String::utf8(d.emblem_reputation_name.c_str());
        out["emblem_color"] = godot::Color(float(d.emblem_color[0]), float(d.emblem_color[1]), float(d.emblem_color[2]));
        out["flourish"] = d.emblem_flourish;
        out["voice"] = d.emblem_voice;
    }
    if (!d.offers.empty()) {
        // The city quartermasters that sell it ([sabacc_offer], [offer]: cards, bodysuits, decor).
        godot::Array offers;
        for (const core::ItemDef::Offer& o : d.offers) {
            godot::Dictionary od;
            od["town"] = godot::String::utf8(o.town.c_str());
            od["required_rank"] = godot::String::utf8(std::string(core::reputation_tier_name(o.rank)).c_str());
            od["required_rep"] = int64_t(core::reputation_threshold(o.rank));
            od["cost_credits"] = int64_t(o.cost);
            offers.push_back(od);
        }
        out["offers"] = offers;
    }
    if (d.kind == core::ItemKind::deed) {
        out["deed"] = godot::String::utf8(d.deed.c_str());  // the structure type it puts up
    }
    if (d.kind == core::ItemKind::ship_chassis) {
        // A ship's frame (docs/SHIPS.md): its Battlefront class and role.
        out["vehicle"] = godot::String::utf8(d.vehicle.c_str());
        out["ship_role"] = godot::String::utf8(d.ship_role.c_str());
    }
    if (d.kind == core::ItemKind::ship_part) {
        out["ship"] = ship_mods_to_dict(d.ship);  // its Standard grade's modifiers
    }
    if (d.kind == core::ItemKind::decor) {
        // Decor (docs/HOUSING.md, Part 2): its look (game/imported_assets/
        // decor/<id>.objects.json), and a container's capacity, a
        // station's kind or a terminal's ("network", or "vendor": H9).
        out["template"] = godot::String::utf8(d.swg_template.c_str());
        out["container"] = int64_t(d.decor_container);
        out["station"] = godot::String::utf8(d.decor_station.c_str());
        out["terminal"] = godot::String::utf8(d.decor_terminal.c_str());
        out["takes_quality"] = core::item_takes_quality(d);  // (docs/HOUSING.md, Quality)
    }
    if (d.kind == core::ItemKind::instrument) {
        // An instrument: the clip it's played with, whether it stands on the
        // floor, and what it adds to a performance (items.h).
        out["perform"] = godot::String::utf8(d.perform_clip.c_str());
        out["placed"] = d.placed;
        out["audience_radius"] = d.audience_radius;
        out["inspire_mult"] = d.inspire_mult;
        out["tips_mult"] = d.tips_mult;
    }
    out["vendor_sells"] = core::gear_vendor_sells(d);  // what a gear vendor offers
    out["ammo_class"] = godot::String::utf8(std::string(core::ammo_class_name(d.ammo_class)).c_str());
    out["ammo_batch"] = int64_t(d.ammo_batch);
    // Plain ammo (no effect, no sidegrade): the Swap Ammo key's "standard"
    // side, an effect ammo its "special" one (bug report 189).
    out["generic_ammo"] = d.kind == core::ItemKind::ammo && core::is_generic_ammo(d);
    out["ammo_cap"] = int64_t(core::max_ammo_for(d.ammo_class));  // a stack's most rounds
    // What it tunes a weapon by (ammo, an enhancement module, a weapon's own;
    // items.h weapon_knobs): the knobs it sets, named.
    godot::Array knobs;
    for (const core::WeaponKnob& k : core::weapon_knobs()) {
        if (!core::knob_set(d, k)) continue;
        godot::Dictionary kd;
        kd["key"] = godot::String::utf8(k.key.data(), int(k.key.size()));
        kd["label"] = godot::String::utf8(k.label.data(), int(k.label.size()));
        kd["value"] = d.*k.field;
        kd["multiply"] = k.combine == core::WeaponKnob::Combine::multiply;
        kd["higher_better"] = k.higher_better;
        knobs.push_back(kd);
    }
    out["knobs"] = knobs;
    if (d.damage_type) {
        const std::string_view dt = core::damage_type_name(*d.damage_type);
        out["damage_type"] = godot::String::utf8(dt.data(), int(dt.size()));
    }
    out["model"] = godot::String::utf8(d.model_path.c_str());
    out["module_for"] = godot::String::utf8(d.module_for.c_str());  // an enhancement module's: ranged, melee, armor, shield
    godot::PackedStringArray species;  // a species weapon's species (their ids)
    for (const core::Species sp : d.species) species.push_back(godot::String::utf8(core::species_def(sp).id.c_str()));
    out["species"] = species;
    if (const core::HitEffect* e = d.hit_effect.empty() ? nullptr : catalog.hit_effect(d.hit_effect)) {
        out["hit_effect"] = hit_effect_dict(*e);
    }
    if (const core::WeaponSignature* s = d.signature.empty() ? nullptr : catalog.signature(d.signature)) {
        godot::Dictionary sig;
        sig["name"] = godot::String::utf8(s->name.c_str());
        sig["description"] = godot::String::utf8(s->description.c_str());
        out["signature"] = sig;
    }

    godot::Array mods;
    for (const core::StatModifier& m : d.modifiers) {
        godot::Dictionary md;
        md["stat"] = int64_t(m.stat);
        const std::string_view sname = core::stat_name(m.stat);
        md["stat_name"] = godot::String::utf8(sname.data(), int(sname.size()));
        md["add"] = m.add;
        md["multiply"] = m.multiply;
        mods.push_back(md);
    }
    out["modifiers"] = mods;

    if (d.kind == core::ItemKind::weapon) {
        const core::WeaponDef w = catalog.resolve_weapon(d);
        godot::Dictionary ws;
        ws["damage"] = w.damage;
        ws["shot_delay"] = w.shot_delay;
        ws["rounds_per_clip"] = int64_t(w.rounds_per_clip);
        ws["heat_per_shot"] = w.heat_per_shot;
        ws["heat_shots"] = core::heat_shots_from_cold(w);  // (shots from cold to overheating; 0: never)
        ws["heat_recovery"] = core::heat_recovery_time(w);  // (s from overheated to firing again)
        ws["reload_time"] = w.reload_time;
        ws["bolt_speed"] = w.bolt_speed;
        ws["bolt_life"] = w.bolt_life;
        ws["yaw_spread"] = w.yaw_spread;
        ws["shots_per_salvo"] = int64_t(w.shots_per_salvo);
        ws["zoom_max"] = w.zoom_max;
        ws["explosion_damage"] = w.explosion_damage;
        ws["explosion_outer"] = w.explosion_outer;
        const std::string_view dt_name = core::damage_type_name(w.damage_type);
        ws["damage_type"] = godot::String::utf8(dt_name.data(), int(dt_name.size()));
        ws["bolt_color"] = godot::String::utf8(d.bolt_color_name.c_str());
        out["weapon_stats"] = ws;
    }
    return out;
}

} // namespace

godot::Dictionary ship_mods_to_dict(const core::ShipMods& m) {
    godot::Dictionary out;
    out["damage"] = m.damage;
    out["fire_rate"] = m.fire_rate;
    out["heat"] = m.heat;
    out["ordnance_damage"] = m.ordnance_damage;
    out["ordnance_reload"] = m.ordnance_reload;
    out["rounds"] = int64_t(m.rounds);
    out["speed"] = m.speed;
    out["turn"] = m.turn;
    out["boost"] = m.boost;
    out["energy"] = m.energy;
    out["hull"] = m.hull;
    out["shield"] = m.shield;
    out["shield_recharge"] = m.shield_recharge;
    out["turret_damage"] = m.turret_damage;  // the gunner seats' guns
    out["turret_fire_rate"] = m.turret_fire_rate;
    out["turret_heat"] = m.turret_heat;
    out["cannons"] = m.cannons;
    out["ordnance"] = m.ordnance;
    return out;
}

godot::Dictionary ship_loadout_to_dict(const core::ShipLoadout& lo) {
    godot::Dictionary out;
    out["slot_index"] = int64_t(lo.slot_index);
    out["name"] = godot::String::utf8(lo.name.c_str());
    out["chassis_id"] = int64_t(lo.chassis_id);
    godot::Dictionary parts;
    for (const auto& [slot, id] : lo.part_ids) parts[godot::String::utf8(slot.c_str())] = int64_t(id);
    out["part_ids"] = parts;
    return out;
}

core::ShipLoadout ship_loadout_from_dict(const godot::Dictionary& d) {
    core::ShipLoadout lo;
    lo.slot_index = d.has("slot_index") ? int(int64_t(d["slot_index"])) : 0;
    lo.name = d.has("name") ? std::string(godot::String(d["name"]).utf8().get_data()) : std::string();
    lo.chassis_id = d.has("chassis_id") ? uint64_t(int64_t(d["chassis_id"])) : 0;
    if (d.has("part_ids")) {
        const godot::Dictionary parts = d["part_ids"];
        const godot::Array keys = parts.keys();
        for (int i = 0; i < keys.size(); ++i) {
            const uint64_t id = uint64_t(int64_t(parts[keys[i]]));
            if (id != 0) lo.part_ids[std::string(godot::String(keys[i]).utf8().get_data())] = id;
        }
    }
    return lo;
}

godot::Error SwbfoCharacterStore::open(const godot::String& path) {
    last_error_.clear();
    store_.reset();
    try {
        store_ = std::make_unique<core::SqliteCharacterStore>(to_std(path));
        return godot::OK;
    } catch (const std::exception& e) {
        last_error_ = e.what();
        return godot::ERR_CANT_OPEN;
    }
}

void SwbfoCharacterStore::close() {
    store_.reset();
}

godot::Array SwbfoCharacterStore::list_characters() {
    godot::Array out;
    if (!store_) {
        return out;
    }
    try {
        for (const core::CharacterRecord& r : store_->list_all()) {
            godot::Dictionary d = to_dict(r);
            d["gm"] = store_->get_extra(r.id, "gm") == "1";  // a Game Master character (docs/GM.md)
            out.push_back(d);
        }
    } catch (const std::exception& e) {
        last_error_ = e.what();
    }
    return out;
}

godot::Dictionary SwbfoCharacterStore::create_character(const godot::String& name, const godot::String& species,
                                                      const godot::String& gender, const godot::String& appearance_json,
                                                      const godot::String& location, const godot::Vector3& position,
                                                      double yaw) {
    last_error_.clear();
    if (!store_) {
        last_error_ = "database not open";
        return {};
    }
    try {
        core::CharacterRecord req;
        req.name = to_std(name);
        req.species = to_std(species);
        req.gender = to_std(gender);
        req.appearance = to_std(appearance_json);
        req.location = to_std(location);
        req.position = {position.x, position.y, position.z};
        req.yaw = float(yaw);
        return to_dict(store_->create_character(req));
    } catch (const std::exception& e) {
        last_error_ = e.what();
        return {};
    }
}

bool SwbfoCharacterStore::delete_character(int64_t id) {
    last_error_.clear();
    if (!store_) {
        last_error_ = "database not open";
        return false;
    }
    try {
        return store_->remove(core::PersistentId(id));
    } catch (const std::exception& e) {
        last_error_ = e.what();
        return false;
    }
}

bool SwbfoCharacterStore::set_game_master(int64_t id, bool gm) {
    last_error_.clear();
    if (!store_) {
        last_error_ = "database not open";
        return false;
    }
    try {
        store_->set_extra(core::PersistentId(id), "gm", gm ? "1" : "");
        return true;
    } catch (const std::exception& e) {
        last_error_ = e.what();
        return false;
    }
}

godot::String SwbfoCharacterStore::get_last_error() const {
    return godot::String::utf8(last_error_.c_str());
}

godot::Error SwbfoCharacterStore::load_catalog(const godot::String& catalog_ini, const godot::String& bf2_items_dir) {
    last_error_.clear();
    try {
        catalog_.load(to_std(catalog_ini), to_std(bf2_items_dir));
        return godot::OK;
    } catch (const std::exception& e) {
        last_error_ = e.what();
        return godot::ERR_CANT_OPEN;
    }
}

godot::Array SwbfoCharacterStore::get_catalog() const {
    godot::Array out;
    for (const core::ItemDef& d : catalog_.all()) {
        out.push_back(to_dict(d, catalog_));
    }
    return out;
}

godot::Array SwbfoCharacterStore::get_dyes() const {
    godot::Array out;
    for (const core::DyeColor& c : catalog_.dyes()) {
        godot::Dictionary d;
        d["id"] = godot::String::utf8(c.id.c_str());
        d["name"] = godot::String::utf8(c.name.c_str());
        d["color"] = godot::Color::from_rgba8(c.rgb[0], c.rgb[1], c.rgb[2]);
        d["neutral"] = c.neutral;
        d["known"] = c.known;  // every dyer knows it
        d["learned_id"] = godot::String::utf8(core::dye_learned_id(c.id).c_str());
        d["formula"] = godot::String::utf8(core::dye_item_id(c.id).c_str());
        out.push_back(d);
    }
    return out;
}

godot::Array SwbfoCharacterStore::get_reputation_groups() const {
    godot::Array out;
    for (const core::ReputationGroup& g : catalog_.groups()) {
        godot::Dictionary d;
        d["id"] = godot::String::utf8(g.id.c_str());
        d["name"] = godot::String::utf8(g.name.c_str());
        d["description"] = godot::String::utf8(g.description.c_str());
        godot::PackedStringArray ranks;
        for (const std::string& r : g.ranks) ranks.push_back(godot::String::utf8(r.c_str()));
        d["ranks"] = ranks;
        out.push_back(d);
    }
    return out;
}

godot::Array SwbfoCharacterStore::list_items(int64_t char_id) {
    godot::Array out;
    if (!store_) return out;
    try {
        for (const core::ItemInstance& inst : store_->list_items(core::PersistentId(char_id))) {
            out.push_back(to_dict(inst));
        }
    } catch (const std::exception& e) {
        last_error_ = e.what();
    }
    return out;
}

godot::Dictionary SwbfoCharacterStore::grant_item(int64_t char_id, const godot::String& def_id, int64_t grade) {
    last_error_.clear();
    if (!store_) {
        last_error_ = "database not open";
        return {};
    }
    try {
        core::ItemInstance inst;
        inst.owner_id = core::PersistentId(char_id);
        inst.def_id = to_std(def_id);
        inst.grade = core::clamp_grade(int(grade));
        return to_dict(store_->grant_item(inst));
    } catch (const std::exception& e) {
        last_error_ = e.what();
        return {};
    }
}

bool SwbfoCharacterStore::remove_item(int64_t item_id) {
    last_error_.clear();
    if (!store_) return false;
    try {
        return store_->remove_item(core::PersistentId(item_id));
    } catch (const std::exception& e) {
        last_error_ = e.what();
        return false;
    }
}

godot::Dictionary SwbfoCharacterStore::get_reputation(int64_t char_id) {
    godot::Dictionary out;
    for (const std::string_view pf : core::playable_factions) {
        out[godot::String::utf8(pf.data(), int(pf.size()))] = int64_t(0);
    }
    if (!store_) return out;
    try {
        for (const auto& [faction, rep] : store_->list_reputation(core::PersistentId(char_id))) {
            out[godot::String::utf8(faction.c_str())] = int64_t(rep);
        }
    } catch (const std::exception& e) {
        last_error_ = e.what();
    }
    return out;
}

godot::Array SwbfoCharacterStore::list_loadouts(int64_t char_id) {
    godot::Array out;
    if (!store_) return out;
    try {
        for (const core::CharacterLoadout& lo : store_->list_loadouts(core::PersistentId(char_id))) {
            out.push_back(to_dict(lo));
        }
    } catch (const std::exception& e) {
        last_error_ = e.what();
    }
    return out;
}

godot::Error SwbfoCharacterStore::load_professions(const godot::String& path) {
    last_error_.clear();
    try {
        professions_.load(to_std(path));
        return godot::OK;
    } catch (const std::exception& e) {
        last_error_ = e.what();
        return godot::ERR_CANT_OPEN;
    }
}

godot::Array SwbfoCharacterStore::get_professions() const {
    godot::Array out;
    for (const core::ProfessionDef& def : professions_.all()) {
        godot::Dictionary entry;
        entry["id"] = godot::String::utf8(def.id.c_str());
        entry["name"] = godot::String::utf8(def.name.c_str());
        entry["description"] = godot::String::utf8(def.description.c_str());
        entry["category"] = godot::String::utf8(std::string(core::profession_category_name(def.category)).c_str());
        entry["wave"] = godot::String::utf8(def.wave.c_str());
        entry["available"] = def.available;
        entry["armor_class"] = godot::String::utf8(def.armor_class.c_str());
        entry["earns"] = godot::String::utf8(def.earns.c_str());
        entry["pool"] = godot::String::utf8(std::string(core::perk_pool_name(def.pool)).c_str());  // whose cap
        entry["first_perk"] = int64_t(def.first_perk_level);  // 1: its first tier is its licence
        entry["unlock"] = godot::String::utf8(def.unlock.c_str());  // the quest that opens it ("": always open)
        // Its perks (docs/PERKS.md): two at each level.
        godot::Array perks;
        for (const core::ProfessionPerkDef& p : def.perks) {
            godot::Dictionary pk;
            pk["id"] = godot::String::utf8(p.id.c_str());
            pk["level"] = int64_t(p.level);
            pk["choice"] = godot::String::utf8(std::string(1, p.choice).c_str());
            pk["name"] = godot::String::utf8(p.name.c_str());
            pk["description"] = godot::String::utf8(p.description.c_str());
            pk["needs"] = godot::String::utf8(p.needs.c_str());  // empty: it works
            // What sets it off (docs/PERKS.md, Triggers); empty: always on.
            pk["trigger"] = godot::String::utf8(
                p.trigger ? std::string(core::perk_trigger_name(p.trigger->trigger)).c_str() : "");
            pk["perks"] = perk_lines(p.perk);
            pk["cost"] = int64_t(core::perk_cost(p.level));  // what a trainer asks for teaching it
            perks.push_back(pk);
        }
        entry["perks"] = perks;
        out.push_back(entry);
    }
    return out;
}

godot::Dictionary SwbfoCharacterStore::profession_level(int64_t xp) const {
    const int level = professions_.level_for(xp);
    godot::Dictionary out;
    out["level"] = int64_t(level);
    out["into"] = xp - professions_.xp_for_level(level);
    out["needed"] = professions_.xp_to_next(level);
    return out;
}

godot::Error SwbfoCharacterStore::load_crafting(const godot::String& resources_path,
                                              const godot::String& schematics_path) {
    last_error_.clear();
    try {
        crafting_.load_resources(to_std(resources_path));
        crafting_.load_schematics(to_std(schematics_path));
        return godot::OK;
    } catch (const std::exception& e) {
        last_error_ = e.what();
        return godot::ERR_CANT_OPEN;
    }
}

godot::Dictionary resource_to_dict(const core::ResourceDef& r, int64_t now) {
    godot::Dictionary d;
    d["id"] = godot::String::utf8(r.id.c_str());
    d["name"] = godot::String::utf8(r.name.c_str());
    d["category"] = godot::String::utf8(std::string(core::resource_category_name(r.category)).c_str());
    d["category_label"] = godot::String::utf8(std::string(core::resource_category_label(r.category)).c_str());
    d["profession"] = godot::String::utf8(r.profession.c_str());
    godot::Dictionary stats;
    for (size_t i = 0; i < core::resource_stat_count; ++i) {
        const std::string_view sname = core::resource_stat_name(core::ResourceStat(i));
        stats[godot::String::utf8(sname.data(), int(sname.size()))] = int64_t(r.stats[i]);
    }
    d["stats"] = stats;
    d["class_id"] = godot::String::utf8(r.class_id.c_str());
    d["class_name"] = godot::String::utf8(r.class_name.c_str());
    d["planet"] = godot::String::utf8(r.planet.c_str());
    d["generator"] = r.generator;
    d["legacy"] = r.legacy;
    d["seconds_left"] = r.ends == 0 ? int64_t(-1) : std::max<int64_t>(0, r.ends - now);
    return d;
}

godot::Dictionary scan_to_dict(const core::ScanResult& res) {
    godot::Dictionary out;
    out["resource_id"] = godot::String::utf8(res.best_resource_id.c_str());
    out["resource_name"] = godot::String::utf8(res.best_resource_name.c_str());
    out["concentration"] = res.concentration;
    out["peak_x"] = res.peak_x;
    out["peak_z"] = res.peak_z;
    out["grid_n"] = int64_t(res.grid_n);
    out["step"] = res.step;
    godot::PackedFloat32Array grid;
    grid.resize(int(res.grid.size()));
    for (size_t i = 0; i < res.grid.size(); ++i) grid[int(i)] = res.grid[i];
    out["grid"] = grid;
    return out;
}

godot::Array SwbfoCharacterStore::get_resources() const {
    godot::Array out;
    for (const core::ResourceDef& r : crafting_.resources()) out.push_back(resource_to_dict(r));
    return out;
}

godot::Array SwbfoCharacterStore::get_schematics() const {
    godot::Array out;
    for (const core::SchematicDef& s : crafting_.schematics()) {
        godot::Dictionary d;
        d["id"] = godot::String::utf8(s.id.c_str());
        d["name"] = godot::String::utf8(s.name.c_str());
        d["group"] = godot::String::utf8(s.group.c_str());
        d["marks"] = s.marks;
        d["profession"] = godot::String::utf8(s.profession.c_str());
        d["required_level"] = int64_t(s.required_level);
        d["blueprint"] = s.blueprint;
        d["output_item"] = godot::String::utf8(s.output_item.c_str());
        d["base_xp"] = s.base_xp;
        d["enhancement_slots"] = int64_t(s.enhancement_slots);
        d["sockets"] = s.sockets;  // gear: rolls augment sockets, takes no modules (docs/AUGMENTS.md)
        d["droid"] = godot::String::utf8(s.droid.c_str());  // a droid's schematic: its chassis
        // A component's (docs/MATERIALS.md): what it makes, into the vault, OutputCount a craft.
        d["component"] = godot::String::utf8(s.component.c_str());
        d["component_name"] = godot::String::utf8(s.component.empty() ? "" : crafting_.type_label(s.component).c_str());
        d["output_count"] = int64_t(s.output_count);
        godot::Array slots, weights;
        for (const core::SchematicSlot& sl : s.slots) {
            godot::Dictionary sd;
            // Its type (docs/MATERIALS.md) and what it shows: "steel", "Steel".
            sd["type"] = godot::String::utf8(sl.type.c_str());
            sd["category"] = godot::String::utf8(std::string(core::resource_category_name(sl.category)).c_str());
            sd["category_label"] = godot::String::utf8(crafting_.type_label(sl.type).c_str());
            sd["amount"] = int64_t(sl.amount);
            slots.push_back(sd);
        }
        for (const core::StatWeight& w : s.weights) {
            godot::Dictionary wd;
            wd["stat"] = godot::String::utf8(std::string(core::resource_stat_name(w.stat)).c_str());
            wd["label"] = godot::String::utf8(std::string(core::resource_stat_label(w.stat)).c_str());
            wd["weight"] = w.weight;
            weights.push_back(wd);
        }
        d["slots"] = slots;
        d["weights"] = weights;
        out.push_back(d);
    }
    return out;
}

godot::Dictionary SwbfoCharacterStore::scan_terrain(const godot::String& category, double x, double z, double radius,
                                                  int64_t grid_n) const {
    const auto cat = core::resource_category_from_name(to_std(category));
    if (!cat) return {};
    return scan_to_dict(crafting_.scan_terrain(*cat, x, z, radius, int(grid_n)));
}

namespace {

// A resource as get_known_resources has it: its id, class and category.
core::ResourceDef resource_from_dict(const godot::Dictionary& resource) {
    core::ResourceDef r;
    r.id = resource.has("id") ? to_std(resource["id"]) : "";
    r.class_id = resource.has("class_id") ? to_std(resource["class_id"]) : "";
    r.category = core::resource_category_from_name(resource.has("category") ? to_std(resource["category"]) : "")
                     .value_or(core::ResourceCategory::mineral);
    return r;
}

}  // namespace

godot::String SwbfoCharacterStore::resource_type_line(const godot::Dictionary& resource) const {
    return godot::String::utf8(crafting_.recipe_type_line(resource_from_dict(resource)).c_str());
}

godot::PackedStringArray SwbfoCharacterStore::resource_types(const godot::Dictionary& resource) const {
    const core::ResourceDef r = resource_from_dict(resource);
    godot::PackedStringArray out;
    for (const std::string& t : crafting_.resource_types(r)) out.push_back(godot::String::utf8(t.c_str()));
    return out;
}

godot::PackedStringArray SwbfoCharacterStore::auto_fill_schematic(const godot::String& schematic_id,
                                                                const godot::Array& materials,
                                                                const godot::String& mode, int64_t mark,
                                                                int64_t focus_pct) const {
    godot::PackedStringArray out;
    const core::SchematicDef* s = crafting_.find_schematic(to_std(schematic_id));
    if (s == nullptr) return out;
    std::vector<core::MaterialStack> vault;
    vault.reserve(size_t(materials.size()));
    for (int i = 0; i < materials.size(); ++i) {
        godot::Dictionary d = materials[i];
        vault.push_back({to_std(d.get("resource_id", "")), int64_t(d.get("amount", 0))});
    }
    const std::string m = to_std(mode);
    const core::AutoFillMode fill_mode = m == "best_quality" ? core::AutoFillMode::best_quality
                                         : m == "cheapest"   ? core::AutoFillMode::cheapest
                                                             : core::AutoFillMode::best_stat;
    for (const std::string& rid : crafting_.auto_fill(*s, vault, fill_mode, int(mark), int(focus_pct))) {
        out.push_back(godot::String::utf8(rid.c_str()));
    }
    return out;
}

godot::Dictionary SwbfoCharacterStore::preview_craft(const godot::String& schematic_id,
                                                   const godot::PackedStringArray& resource_ids,
                                                   int64_t enhancement_count, int64_t crafter_level,
                                                   int64_t focus_pct, const godot::PackedStringArray& perks) const {
    godot::Dictionary out;
    const core::SchematicDef* s = crafting_.find_schematic(to_std(schematic_id));
    if (s == nullptr) return out;
    std::vector<std::string> rids;
    rids.reserve(size_t(resource_ids.size()));
    for (int i = 0; i < resource_ids.size(); ++i) rids.push_back(to_std(resource_ids[i]));
    // The crafter's perks in its profession (docs/PERKS.md): Experimentation, Masterwork.
    std::vector<std::string> known;
    for (int i = 0; i < perks.size(); ++i) known.push_back(to_std(perks[i]));
    // (Focused Experimentation: focus costs less; Socket Craft: a socket
    // more, sometimes, docs/AUGMENTS.md.)
    const auto bonus = [&](const char* key) {
        return core::perk_bonus(professions_, std::span<const std::string>(known), key);
    };
    core::CraftPreview p = crafting_.preview_craft(
        *s, rids, int(enhancement_count), int(crafter_level), uint8_t(std::clamp<int64_t>(focus_pct, 0, 100)),
        bonus("grade"), 1.0 + bonus("exceptional"), std::clamp(1.0 - bonus("focus_cost"), 0.0, 1.0),
        s->sockets ? std::clamp(bonus("socket_extra"), 0.0, 1.0) : 0.0);
    // (Shield Specialist: a Deflector Shield a grade better; never into Exceptional.)
    if (const core::ItemDef* out = catalog_.find(s->output_item); out && out->kind == core::ItemKind::deflector_shield) {
        p.odds = core::raise_grade_odds(p.odds, int(std::lround(bonus("shield_grade"))), s->sockets);
    }
    // A component's quality, worst roll to best (component_quality), in its
    // batches' steps; ammunition's rounds before an Ammo Press; decor's
    // quality bands (docs/HOUSING.md, Quality).
    if (!s->component.empty()) {
        const auto batch = [&](double roll) {
            return int64_t(core::component_batch_quality(core::component_batch_id(
                s->component, core::component_quality(p.material_score, int(crafter_level), bonus("grade"), roll))));
        };
        out["component_low"] = batch(0.0);
        out["component_high"] = batch(1.0);
    } else if (const core::ItemDef* made = catalog_.find(s->output_item); made && made->kind == core::ItemKind::ammo) {
        const int press = 1 + std::max(0, int(std::lround(bonus("ammo_batch"))));
        out["rounds"] = int64_t(
            core::ammo_yield((s->output_count > 1 ? s->output_count : made->ammo_batch) * press, p.material_score));
    }
    out["quality"] = s->quality;
    out["material_score"] = p.material_score;
    out["material_mult"] = p.material_mult;
    out["flawed"] = p.odds.flawed;
    out["standard"] = p.odds.standard;
    out["fine"] = p.odds.fine;
    out["exceptional"] = p.odds.exceptional;
    // Its odds of 0..3 augment sockets (docs/AUGMENTS.md); none for what takes none.
    out["sockets"] = s->sockets;
    godot::PackedFloat64Array sockets;
    for (const double v : p.sockets) sockets.push_back(v);
    out["socket_odds"] = sockets;
    return out;
}

int64_t SwbfoCharacterStore::item_quality(const godot::String& def_id, int64_t grade, const godot::String& color_json) const {
    const core::ItemDef* def = catalog_.find(to_std(def_id));
    return def ? core::item_quality(*def, core::clamp_grade(int(grade)), to_std(color_json)) : 0;
}

godot::Dictionary SwbfoCharacterStore::preview_egg(double quality_a, double quality_b, int64_t bio_level,
                                                 bool gene_splicer, bool master_geneticist) {
    // As the server engineers it (server_specialists.cpp, engineer_egg).
    core::DnaSample a{0, {}, quality_a};
    core::DnaSample b{0, {}, quality_b};
    if (quality_b >= 0 && gene_splicer) a.quality = b.quality = std::max(quality_a, quality_b);
    const double s = core::egg_sample_quality(a, quality_b >= 0 ? &b : nullptr);
    const core::CompanionGradeOdds odds = core::egg_grade_odds(s, int(bio_level), master_geneticist ? 2.0 : 1.0);
    godot::Dictionary out;
    out["flawed"] = odds[0];
    out["standard"] = odds[1];
    out["fine"] = odds[2];
    out["exceptional"] = odds[3];
    godot::PackedFloat64Array sockets;
    for (const double v : core::egg_socket_odds(s)) sockets.push_back(v);
    out["socket_odds"] = sockets;
    return out;
}

double SwbfoCharacterStore::perk_bonus(const godot::PackedStringArray& perks, const godot::String& key) const {
    std::vector<std::string> known;
    for (int i = 0; i < perks.size(); ++i) known.push_back(to_std(perks[i]));
    return core::perk_bonus(professions_, std::span<const std::string>(known), to_std(key));
}

godot::String SwbfoCharacterStore::name_problem(const godot::String& name) {
    return godot::String::utf8(core::character_name_problem(to_std(name)).c_str());
}

godot::Dictionary SwbfoCharacterStore::starter_kit_options() {
    const auto list = [](const std::vector<core::StarterOption>& options) {
        godot::Array out;
        for (const core::StarterOption& o : options) {
            godot::Dictionary d;
            d["id"] = godot::String::utf8(std::string(o.id).c_str());
            d["label"] = godot::String::utf8(std::string(o.label).c_str());
            godot::Array pieces;
            for (const core::StarterPiece& p : o.pieces) {
                godot::Dictionary piece;
                piece["slot"] = godot::String::utf8(std::string(p.slot).c_str());
                piece["item"] = godot::String::utf8(std::string(p.item).c_str());
                pieces.push_back(piece);
            }
            d["pieces"] = pieces;
            out.push_back(d);
        }
        return out;
    };
    godot::Dictionary out;
    out["primary"] = list(core::starter_primaries());
    out["armor"] = list(core::starter_armors());
    out["sidearm"] = list(core::starter_sidearms());
    out["unarmored_credits"] = int64_t(core::starter_unarmored_credits);
    // And what everyone has besides (ensure_starter_kit).
    out["credits"] = int64_t(core::starter_credits);
    out["faction_points"] = int64_t(core::starter_faction_points);
    out["ammo"] = int64_t(core::starting_standard_ammo);
    godot::PackedStringArray extras;
    extras.push_back("wp_grenade_c22");
    extras.push_back("psg_mark1");
    out["extras"] = extras;
    return out;
}

godot::String SwbfoCharacterStore::grade_name(int64_t grade) {
    const std::string_view n = core::item_grade_name(core::clamp_grade(int(grade)));
    return godot::String::utf8(n.data(), int(n.size()));
}

int64_t SwbfoCharacterStore::craft_material_amount(int64_t amount, int64_t mark, int64_t focus_pct) {
    return core::craft_material_amount(int(amount), int(mark), int(focus_pct));
}

godot::Error SwbfoCharacterStore::save_loadout(int64_t char_id, int64_t slot_index, const godot::Dictionary& loadout) {
    last_error_.clear();
    if (!store_) {
        last_error_ = "database not open";
        return godot::ERR_UNCONFIGURED;
    }
    try {
        core::CharacterLoadout lo;
        lo.slot_index = int(slot_index);
        lo.name = loadout.has("name") ? to_std(loadout["name"]) : ("Loadout " + std::to_string(slot_index + 1));
        lo.primary_id = loadout.has("primary_id") ? uint64_t(int64_t(loadout["primary_id"])) : 0;
        lo.sidearm_id = loadout.has("sidearm_id") ? uint64_t(int64_t(loadout["sidearm_id"])) : 0;
        lo.secondary_id = loadout.has("secondary_id") ? uint64_t(int64_t(loadout["secondary_id"])) : 0;
        if (loadout.has("gear_ids")) {
            godot::Dictionary gear = loadout["gear_ids"];
            godot::Array keys = gear.keys();
            for (int i = 0; i < keys.size(); ++i) {
                lo.gear_ids[to_std(keys[i])] = uint64_t(int64_t(gear[keys[i]]));
            }
        }
        if (loadout.has("appearance_ids")) {
            godot::Dictionary app = loadout["appearance_ids"];
            godot::Array keys = app.keys();
            for (int i = 0; i < keys.size(); ++i) {
                lo.appearance_ids[to_std(keys[i])] = uint64_t(int64_t(app[keys[i]]));
            }
        }
        if (loadout.has("appearance_hidden")) {
            godot::Array hidden = loadout["appearance_hidden"];
            for (int i = 0; i < hidden.size(); ++i) lo.appearance_hidden.insert(to_std(hidden[i]));
        }
        if (loadout.has("companion")) {
            lo.companion = to_std(loadout["companion"]);
        }
    store_->save_loadout(core::PersistentId(char_id), lo);
        return godot::OK;
    } catch (const std::exception& e) {
        last_error_ = e.what();
        return godot::FAILED;
    }
}

godot::Error SwbfoCharacterStore::ensure_starter_kit(int64_t char_id) {
    last_error_.clear();
    if (!store_) {
        last_error_ = "database not open";
        return godot::ERR_UNCONFIGURED;
    }
    try {
        const auto ch = store_->find(core::PersistentId(char_id));
        if (!ch) {
            last_error_ = "character not found";
            return godot::ERR_DOES_NOT_EXIST;
        }
        core::ensure_starter_kit(*store_, ch->id);
        return godot::OK;
    } catch (const std::exception& e) {
        last_error_ = e.what();
        return godot::FAILED;
    }
}

godot::String SwbfoCharacterStore::item_display_name(const godot::String& def_id, int64_t mark) const {
    const core::ItemDef* def = catalog_.find(to_std(def_id));
    return def == nullptr ? def_id : godot::String::utf8(core::item_display_name(*def, int(mark)).c_str());
}

godot::Dictionary SwbfoCharacterStore::mark_requirement(const godot::String& def_id, int64_t mark) const {
    godot::Dictionary out;
    out["level"] = int64_t(core::mark_level(int(mark)));
    out["profession"] = godot::String();
    const core::ItemDef* def = catalog_.find(to_std(def_id));
    if (def != nullptr && core::clamp_mark(int(mark)) > 0) {
        if (const core::ProfessionDef* p = core::mark_profession(professions_, *def)) {
            out["profession"] = godot::String::utf8(p->name.c_str());
        }
    }
    // (Worn gear's Mk health is on its Max Health line: resolve_item_stats.)
    return out;
}

int64_t SwbfoCharacterStore::item_sell_value(const godot::String& def_id, int64_t grade, int64_t mark) const {
    const core::ItemDef* def = catalog_.find(to_std(def_id));
    return def == nullptr ? 0 : core::item_sell_value(*def, core::clamp_grade(int(grade)), int(mark));
}

godot::Dictionary SwbfoCharacterStore::quartermaster_gear(const godot::String& def_id,
                                                        const godot::Array& professions) const {
    godot::Dictionary out;
    const core::ItemDef* def = catalog_.find(to_std(def_id));
    const core::ItemDef* bp = def != nullptr && !def->sold_with_blueprint.empty()
                                  ? catalog_.find(def->sold_with_blueprint)
                                  : nullptr;
    if (bp == nullptr) return out;
    std::vector<core::ProfessionProgress> progress;
    for (int64_t i = 0; i < professions.size(); ++i) {
        const godot::Dictionary p = professions[i];
        core::ProfessionProgress entry;
        entry.id = to_std(godot::String(p.get("id", "")));
        entry.xp = int64_t(p.get("xp", 0));
        progress.push_back(std::move(entry));
    }
    const int mark = core::quartermaster_gear_mark(professions_, *def, progress);
    out["mark"] = int64_t(mark);
    out["cost"] = core::quartermaster_gear_cost(*bp, mark);
    out["fp"] = false;  // (credits at every quartermaster since 2026-12-28)
    out["name"] = godot::String::utf8(core::item_display_name(*def, mark).c_str());
    return out;
}

int64_t SwbfoCharacterStore::item_sockets(const godot::String& def_id, const godot::String& color_json) const {
    const core::ItemDef* def = catalog_.find(to_std(def_id));
    // (A Sabacc card's emblem slots are kept as sockets are: docs/SABACC.md, Emblems.)
    if (def == nullptr || !(core::item_takes_sockets(*def) || core::item_takes_emblems(*def))) return 0;
    core::ItemInstance inst;
    inst.color_json = to_std(color_json);
    return core::item_sockets(inst);
}

bool SwbfoCharacterStore::augment_fits(const godot::String& augment_def_id, const godot::String& item_def_id) const {
    const core::ItemDef* augment = catalog_.find(to_std(augment_def_id));
    const core::ItemDef* item = catalog_.find(to_std(item_def_id));
    if (augment != nullptr && item != nullptr && augment->kind == core::ItemKind::sabacc_emblem) {
        return core::item_takes_emblems(*item);  // (an emblem into a Sabacc card's slot)
    }
    return augment != nullptr && item != nullptr && !augment->module_for.empty() && core::item_takes_sockets(*item) &&
           core::module_fits(*augment, *item);
}

godot::Dictionary SwbfoCharacterStore::companion_item(const godot::String& def_id, const godot::String& color_json) const {
    godot::Dictionary out;
    const core::ItemDef* def = catalog_.find(to_std(def_id));
    if (def == nullptr) return out;
    core::ItemInstance inst;
    inst.color_json = to_std(color_json);
    const std::optional<core::CompanionRecord> r = core::carried_companion(*def, inst);
    if (!r) return out;
    out["template"] = godot::String::utf8(r->template_id.c_str());
    out["name"] = godot::String::utf8(r->name.c_str());
    out["origin"] = godot::String::utf8(r->origin.c_str());
    out["droid"] = r->template_id.starts_with("droid_");  // (the datapad's own test: docs/COMPANIONS.md)
    out["mark"] = int64_t(std::max(0, r->mark));
    out["mark_xp"] = r->mark_xp;
    out["mark_cost"] = int64_t(core::companion_mark_cost(std::max(0, r->mark)));
    out["grade"] = int64_t(r->grade);
    out["grade_name"] = godot::String::utf8(std::string(core::item_grade_name(r->grade)).c_str());
    out["lean"] = def->companion.empty() ? godot::String::utf8(std::string(core::companion_lean_name(r->lean)).c_str())
                                         : godot::String();
    out["sockets"] = int64_t(r->sockets);
    godot::PackedStringArray augments;
    for (int i = 0; i < r->sockets; ++i) {
        const std::string id = size_t(i) < r->augments.size() ? r->augments[size_t(i)] : std::string();
        const core::ItemDef* a = id.empty() ? nullptr : catalog_.find(id);
        std::string name = a != nullptr ? a->display_name : id;
        if (const size_t colon = name.find(": "); colon != std::string::npos) name = name.substr(colon + 2);  // ("Creature Augment: ")
        augments.push_back(godot::String::utf8(name.c_str()));
    }
    out["augments"] = augments;
    int64_t picks = 0;
    for (const uint8_t p : r->perks) picks += p > 0 ? 1 : 0;
    out["perks"] = picks;
    out["mount"] = r->mount;
    return out;
}

godot::Dictionary SwbfoCharacterStore::resolve_item_stats(const godot::String& def_id, int64_t grade, int64_t mark,
                                                        const godot::String& color_json) const {
    godot::Dictionary out;
    const core::ItemDef* found = catalog_.find(to_std(def_id));
    if (found == nullptr) return out;
    // As the modules crafted into it tune it.
    core::ItemInstance inst;
    inst.color_json = to_std(color_json);
    const core::ItemDef tuned = catalog_.tuned(*found, inst);
    const core::ItemDef* def = &tuned;
    godot::PackedStringArray module_names;
    for (const std::string& id : core::item_modules(inst)) {
        if (const core::ItemDef* m = catalog_.find(id)) module_names.push_back(godot::String::utf8(m->display_name.c_str()));
    }
    out["modules"] = module_names;
    // Its augment sockets (docs/AUGMENTS.md): "modules" fills them in order.
    // A Sabacc card's emblem slots likewise ("modules": its emblems).
    out["sockets"] = int64_t(core::item_takes_sockets(*found) || core::item_takes_emblems(*found) ? core::item_sockets(inst) : 0);
    if (def->kind == core::ItemKind::weapon) {
        const core::WeaponDef w = catalog_.resolve_weapon(*def, core::clamp_grade(int(grade)), int(mark));
        out["damage"] = w.damage;
        out["shot_delay"] = w.shot_delay;
        out["shot_time"] = core::full_rate_shot_time(w);  // (its shots' average time apart: a burst gun's bursts in it)
        out["salvo_count"] = int64_t(std::max(1, w.salvo_count));
        out["rounds_per_clip"] = int64_t(w.rounds_per_clip);
        out["heat_per_shot"] = w.heat_per_shot;
        out["heat_shots"] = core::heat_shots_from_cold(w);  // (shots from cold to overheating; 0: never)
        out["heat_recovery"] = core::heat_recovery_time(w);  // (s from overheated to firing again)
        out["reload_time"] = w.reload_time;
        out["bolt_speed"] = w.bolt_speed;
        out["bolt_life"] = w.bolt_life;
        out["yaw_spread"] = w.yaw_spread;
        out["shots_per_salvo"] = int64_t(w.shots_per_salvo);
        out["zoom_max"] = w.zoom_max;
        out["explosion_damage"] = w.explosion_damage;
        out["explosion_outer"] = w.explosion_outer;
        out["projectile"] = core::projectile_name(w.projectile);
        out["heal"] = w.heal;  // a medpack's (its grade and mark in it), over heal_time s (0: at once)
        out["heal_time"] = w.heal_time;
        out["jump"] = w.jump;  // a jump pack's lift, m/s
        // A jetpack's (core step_jetpack): its lift, whether it hovers, and its
        // tank: a launch's share, a second's held, refilled a second.
        out["jet_hover"] = w.jet_hover;
        out["jet_jump"] = w.jet_jump;
        out["jet_fuel_initial"] = w.jet_fuel_initial;
        out["jet_fuel_cost"] = w.jet_fuel_cost;
        out["jet_fuel_recharge"] = w.jet_fuel_recharge;
        out["carried"] = int64_t(w.ammo);  // a tactical item's, a life (in hand and in reserve)
        out["melee_range"] = w.melee_range;
        out["melee_arc"] = w.melee_arc;
        out["melee_lunge"] = w.melee_lunge;
        out["melee_stagger"] = w.melee_stagger;
        out["shield_disrupt"] = w.shield_disrupt;
        const std::string_view dt_name = core::damage_type_name(w.damage_type);
        out["damage_type"] = godot::String::utf8(dt_name.data(), int(dt_name.size()));
        out["headshot_multiplier"] = w.headshot_multiplier;
        out["crit_chance"] = w.crit_chance;
        out["crit_multiplier"] = w.crit_multiplier;
        out["vehicle_factor"] = w.vehicle_factor;
        out["shield_factor"] = w.shield_factor;
        out["armor_factor"] = w.armor_factor;
        out["swap_time"] = w.swap_time;
        out["recoil"] = w.recoil;
        out["aim_speed"] = w.aim_speed;
        if (w.hit_effect) out["hit_effect"] = hit_effect_dict(*w.hit_effect);
    }
    const core::Gear g = catalog_.resolve_gear(*def, core::clamp_grade(int(grade)), int(mark));
    godot::Array mods;
    for (const core::StatModifier& m : g.modifiers) {
        godot::Dictionary md;
        const std::string_view sname = core::stat_name(m.stat);
        md["stat_name"] = godot::String::utf8(sname.data(), int(sname.size()));
        md["add"] = m.add;
        md["multiply"] = m.multiply;
        mods.push_back(md);
    }
    out["modifiers"] = mods;
    return out;
}

godot::Dictionary SwbfoCharacterStore::ship_loadout_stats(const godot::Dictionary& loadout, const godot::Array& items) const {
    std::vector<core::ItemInstance> inv;
    inv.reserve(size_t(items.size()));
    for (int i = 0; i < items.size(); ++i) {
        const godot::Dictionary d = items[i];
        core::ItemInstance inst;
        inst.id = d.has("id") ? uint64_t(int64_t(d["id"])) : 0;
        inst.def_id = d.has("def_id") ? to_std(d["def_id"]) : "";
        inst.grade = d.has("grade") ? core::clamp_grade(int(int64_t(d["grade"]))) : core::ItemGrade::standard;
        inst.color_json = d.has("color_json") ? to_std(d["color_json"]) : "";  // (Reinforced Hulls' "hull")
        inst.mark = d.has("mark") ? core::clamp_mark(int(int64_t(d["mark"]))) : 0;  // a part's Mk
        inv.push_back(std::move(inst));
    }
    godot::Dictionary out;
    const auto spec = core::resolve_ship(ship_loadout_from_dict(loadout), inv, catalog_);
    if (!spec) return out;
    out["vehicle"] = godot::String::utf8(spec->vehicle.c_str());
    out["faction"] = godot::String::utf8(spec->faction.c_str());
    out["role"] = godot::String::utf8(spec->role.c_str());
    out["name"] = godot::String::utf8(spec->name.c_str());
    out["mods"] = ship_mods_to_dict(spec->mods);
    return out;
}

godot::Dictionary SwbfoCharacterStore::ship_loadout_names(const godot::Array& loadouts, const godot::Array& items) const {
    std::vector<core::ItemInstance> inv;
    inv.reserve(size_t(items.size()));
    for (int i = 0; i < items.size(); ++i) {
        const godot::Dictionary d = items[i];
        core::ItemInstance inst;
        inst.id = d.has("id") ? uint64_t(int64_t(d["id"])) : 0;
        inst.def_id = d.has("def_id") ? to_std(d["def_id"]) : "";
        inv.push_back(std::move(inst));
    }
    std::vector<core::ShipLoadout> los;
    los.reserve(size_t(loadouts.size()));
    for (int i = 0; i < loadouts.size(); ++i) los.push_back(ship_loadout_from_dict(loadouts[i]));
    const std::vector<std::string> names = core::ship_loadout_names(los, inv, catalog_);
    godot::Dictionary out;
    for (size_t i = 0; i < los.size(); ++i) out[int64_t(los[i].slot_index)] = godot::String::utf8(names[i].c_str());
    return out;
}

godot::Dictionary SwbfoCharacterStore::ship_part_stats(const godot::String& def_id, int64_t grade, int64_t mark,
                                                     const godot::String& color_json) const {
    const core::ItemDef* def = catalog_.find(to_std(def_id));
    if (def == nullptr || def->kind != core::ItemKind::ship_part) return {};
    core::ItemInstance inst;
    inst.def_id = def->id;
    inst.grade = core::clamp_grade(int(grade));
    inst.mark = core::clamp_mark(int(mark));
    inst.color_json = to_std(color_json);
    return ship_mods_to_dict(core::ship_part_mods(*def, inst));
}

godot::Dictionary SwbfoCharacterStore::compute_loadout_stats(const godot::String& species, const godot::Dictionary& loadout,
                                                           const godot::Array& items) const {
    core::CharacterLoadout cl;
    cl.primary_id = loadout.has("primary_id") ? uint64_t(int64_t(loadout["primary_id"])) : 0;
    cl.sidearm_id = loadout.has("sidearm_id") ? uint64_t(int64_t(loadout["sidearm_id"])) : 0;
    cl.secondary_id = loadout.has("secondary_id") ? uint64_t(int64_t(loadout["secondary_id"])) : 0;
    if (loadout.has("gear_ids")) {
        godot::Dictionary gear = loadout["gear_ids"];
        godot::Array keys = gear.keys();
        for (int i = 0; i < keys.size(); ++i) {
            cl.gear_ids[to_std(keys[i])] = uint64_t(int64_t(gear[keys[i]]));
        }
    }
    std::vector<core::ItemInstance> inv;
    inv.reserve(size_t(items.size()));
    for (int i = 0; i < items.size(); ++i) {
        godot::Dictionary d = items[i];
        core::ItemInstance inst;
        inst.id = d.has("id") ? uint64_t(int64_t(d["id"])) : 0;
        inst.def_id = d.has("def_id") ? to_std(d["def_id"]) : "";
        inst.grade = d.has("grade") ? core::clamp_grade(int(int64_t(d["grade"]))) : core::ItemGrade::standard;
        inst.mark = d.has("mark") ? core::clamp_mark(int(int64_t(d["mark"]))) : 0;
        inv.push_back(std::move(inst));
    }
    const core::Species sp = core::species_from_name(to_std(species)).value_or(core::Species::human);
    const core::Loadout built = catalog_.build_loadout(cl, inv, sp);
    const core::CharacterStats stats = core::stats_for(built, sp);
    godot::Dictionary out;
    // The class the loadout counts as (most pieces; clothing is "none"), which
    // is the armor profession it levels; "" for no armor or clothing at all.
    out["armor_class"] = godot::String::utf8(built.armor_class.c_str());
    out["max_health"] = stats.max_health;
    out["run_speed"] = stats.move.run_speed;
    out["sprint_factor"] = stats.move.sprint_factor;
    out["max_energy"] = stats.move.max_energy;
    out["energy_restore"] = stats.move.energy_restore;
    out["mitigation"] = stats.mitigation;
    out["mitigation_ballistic"] = stats.mitigation_by_type[size_t(core::DamageType::ballistic)];
    out["mitigation_laser"] = stats.mitigation_by_type[size_t(core::DamageType::laser)];
    out["mitigation_electro"] = stats.mitigation_by_type[size_t(core::DamageType::electro)];
    out["mitigation_bio"] = stats.mitigation_by_type[size_t(core::DamageType::bio)];
    out["mitigation_explosive"] = stats.mitigation_by_type[size_t(core::DamageType::explosive)];
    out["mitigation_melee"] = stats.mitigation_by_type[size_t(core::DamageType::melee)];
    out["healing_received"] = stats.healing_received;
    out["ability_cooldown"] = stats.ability_cooldown;
    out["effect_resistance"] = stats.effect_resistance;
    return out;
}

godot::String SwbfoCharacterStore::worn_models(const godot::String& species, const godot::String& gender,
                                             const godot::Dictionary& loadout, const godot::Array& items) const {
    core::CharacterLoadout cl;
    for (const char* key : {"gear_ids", "appearance_ids"}) {
        if (!loadout.has(key)) continue;
        godot::Dictionary ids = loadout[key];
        godot::Array keys = ids.keys();
        auto& into = std::string_view(key) == "gear_ids" ? cl.gear_ids : cl.appearance_ids;
        for (int i = 0; i < keys.size(); ++i) {
            into[to_std(keys[i])] = uint64_t(int64_t(ids[keys[i]]));
        }
    }
    // Its hidden Cosmetic Override slots: nothing drawn there (bug report 318).
    if (loadout.has("appearance_hidden")) {
        godot::Array hidden = loadout["appearance_hidden"];
        for (int i = 0; i < hidden.size(); ++i) cl.appearance_hidden.insert(to_std(hidden[i]));
    }
    // Its tactical: a jetpack takes the back (resolve_worn_models).
    cl.secondary_id = loadout.has("secondary_id") ? uint64_t(int64_t(loadout["secondary_id"])) : 0;
    std::vector<core::ItemInstance> inv;
    inv.reserve(size_t(items.size()));
    for (int i = 0; i < items.size(); ++i) {
        godot::Dictionary d = items[i];
        core::ItemInstance inst;
        inst.id = d.has("id") ? uint64_t(int64_t(d["id"])) : 0;
        inst.def_id = d.has("def_id") ? to_std(d["def_id"]) : "";
        if (d.has("color_json")) inst.color_json = to_std(d["color_json"]);  // (its paint)
        inv.push_back(std::move(inst));
    }
    const core::Species sp = core::species_from_name(to_std(species)).value_or(core::Species::human);
    const core::Gender g = to_std(gender) == "female" ? core::Gender::female : core::Gender::male;
    return godot::String::utf8(core::resolve_worn_models(catalog_, cl, inv, sp, g).c_str());
}

godot::Dictionary SwbfoCharacterStore::buy_item(int64_t char_id, const godot::String& def_id,
                                              bool use_faction_points) {
    last_error_.clear();
    if (!store_) {
        last_error_ = "database not open";
        return {};
    }
    try {
        const std::string id_str = to_std(def_id);
        const core::ItemDef* def = catalog_.find(id_str);
        if (def == nullptr) {
            last_error_ = "unknown item: " + id_str;
            return {};
        }
        const auto ch = store_->find(core::PersistentId(char_id));
        if (!ch) {
            last_error_ = "character not found";
            return {};
        }
        int64_t credits = ch->credits;
        int64_t fp = ch->faction_points;
        if (use_faction_points) {
            // (A faction chassis costs Credits too: both, or nothing.)
            if (fp < def->cost_faction_points) {
                last_error_ = "insufficient faction points";
                return {};
            }
            if (credits < def->cost_credits) {
                last_error_ = "insufficient credits";
                return {};
            }
            fp -= def->cost_faction_points;
            credits -= def->cost_credits;
        } else {
            if (credits < def->cost_credits) {
                last_error_ = "insufficient credits";
                return {};
            }
            credits -= def->cost_credits;
        }
        store_->update_economy(ch->id, credits, fp, ch->experience, ch->active_loadout);
        return to_dict(store_->grant_item({0, ch->id, id_str, core::ItemGrade::standard, "", "{}", 1}));
    } catch (const std::exception& e) {
        last_error_ = e.what();
        return {};
    }
}

godot::Dictionary SwbfoCharacterStore::add_rewards(int64_t char_id, int64_t xp, int64_t faction_points,
                                                 int64_t credits) {
    last_error_.clear();
    if (!store_) {
        last_error_ = "database not open";
        return {};
    }
    try {
        const auto ch = store_->find(core::PersistentId(char_id));
        if (!ch) {
            last_error_ = "character not found";
            return {};
        }
        store_->update_economy(ch->id, ch->credits + credits, ch->faction_points + faction_points,
                               ch->experience + xp, ch->active_loadout);
        return to_dict(*store_->find(ch->id));
    } catch (const std::exception& e) {
        last_error_ = e.what();
        return {};
    }
}

godot::Error SwbfoCharacterStore::set_active_loadout(int64_t char_id, int64_t slot_index) {
    last_error_.clear();
    if (!store_) {
        last_error_ = "database not open";
        return godot::ERR_UNCONFIGURED;
    }
    try {
        const auto ch = store_->find(core::PersistentId(char_id));
        if (!ch) {
            last_error_ = "character not found";
            return godot::ERR_DOES_NOT_EXIST;
        }
        store_->update_economy(ch->id, ch->credits, ch->faction_points, ch->experience, int(slot_index));
        return godot::OK;
    } catch (const std::exception& e) {
        last_error_ = e.what();
        return godot::FAILED;
    }
}

godot::Array SwbfoCharacterStore::get_species_list() {
    godot::Array out;
    for (const core::SpeciesDef& sp : core::all_species()) {
        godot::Dictionary d;
        d["id"] = godot::String::utf8(sp.id.c_str());
        d["code"] = godot::String::utf8(sp.code.c_str());
        d["name"] = godot::String::utf8(sp.display_name.c_str());
        d["male_height"] = sp.male_body.height;
        d["female_height"] = sp.female_body.height;
        d["male_eye_height"] = sp.male_body.eye_height;
        d["female_eye_height"] = sp.female_body.eye_height;
        d["scale_min"] = sp.male_body.scale_min;
        d["scale_max"] = sp.male_body.scale_max;
        godot::PackedStringArray hidden;
        for (const std::string& slot : sp.hidden_slots) {
            hidden.push_back(godot::String::utf8(slot.c_str()));
        }
        d["hidden_slots"] = hidden;
        d["traits"] = godot::String::utf8(sp.traits_summary.c_str());
        out.push_back(d);
    }
    return out;
}

godot::Dictionary SwbfoCharacterStore::body_size(const godot::String& species, const godot::String& gender,
                                                 const godot::String& appearance, const godot::String& worn) {
    const std::string sp = species.utf8().get_data();
    const std::string look = appearance.utf8().get_data();
    const std::string models = worn.utf8().get_data();
    const core::BodySize body =
        core::body_size(core::species_from_name(sp).value_or(core::Species::human),
                        core::gender_from_name(gender.utf8().get_data()).value_or(core::Gender::male), look, models);
    godot::Dictionary d;
    d["eye"] = body.eye;
    d["crouched_eye"] = body.crouched_eye;
    d["radius"] = body.radius;
    d["height"] = body.height;
    d["crouched_height"] = body.crouched_height;
    d["head"] = body.head;
    d["ball"] = body.ball;
    return d;
}

void SwbfoCharacterStore::_bind_methods() {
    using godot::ClassDB;
    using godot::D_METHOD;
    ClassDB::bind_method(D_METHOD("open", "path"), &SwbfoCharacterStore::open);
    ClassDB::bind_method(D_METHOD("close"), &SwbfoCharacterStore::close);
    ClassDB::bind_method(D_METHOD("list_characters"), &SwbfoCharacterStore::list_characters);
    ClassDB::bind_method(
        D_METHOD("create_character", "name", "species", "gender", "appearance_json", "location", "position", "yaw"),
        &SwbfoCharacterStore::create_character);
    ClassDB::bind_method(D_METHOD("delete_character", "id"), &SwbfoCharacterStore::delete_character);
    ClassDB::bind_method(D_METHOD("set_game_master", "id", "gm"), &SwbfoCharacterStore::set_game_master);
    ClassDB::bind_method(D_METHOD("get_last_error"), &SwbfoCharacterStore::get_last_error);
    ClassDB::bind_method(D_METHOD("load_catalog", "catalog_ini", "bf2_items_dir"), &SwbfoCharacterStore::load_catalog);
    ClassDB::bind_method(D_METHOD("get_catalog"), &SwbfoCharacterStore::get_catalog);
    ClassDB::bind_method(D_METHOD("get_dyes"), &SwbfoCharacterStore::get_dyes);
    ClassDB::bind_method(D_METHOD("get_reputation_groups"), &SwbfoCharacterStore::get_reputation_groups);
    ClassDB::bind_method(D_METHOD("list_items", "char_id"), &SwbfoCharacterStore::list_items);
    ClassDB::bind_method(D_METHOD("get_reputation", "char_id"), &SwbfoCharacterStore::get_reputation);
    ClassDB::bind_method(D_METHOD("grant_item", "char_id", "def_id", "grade"), &SwbfoCharacterStore::grant_item,
                         DEFVAL(1));
    ClassDB::bind_method(D_METHOD("remove_item", "item_id"), &SwbfoCharacterStore::remove_item);
    ClassDB::bind_method(D_METHOD("list_loadouts", "char_id"), &SwbfoCharacterStore::list_loadouts);
    ClassDB::bind_method(D_METHOD("save_loadout", "char_id", "slot_index", "loadout"),
                         &SwbfoCharacterStore::save_loadout);
    ClassDB::bind_method(D_METHOD("ensure_starter_kit", "char_id"), &SwbfoCharacterStore::ensure_starter_kit);
    ClassDB::bind_method(D_METHOD("buy_item", "char_id", "def_id", "use_faction_points"), &SwbfoCharacterStore::buy_item);
    ClassDB::bind_method(D_METHOD("add_rewards", "char_id", "xp", "faction_points", "credits"),
                         &SwbfoCharacterStore::add_rewards);
    ClassDB::bind_method(D_METHOD("set_active_loadout", "char_id", "slot_index"),
                         &SwbfoCharacterStore::set_active_loadout);
    ClassDB::bind_method(D_METHOD("resolve_item_stats", "def_id", "grade", "mark", "color_json"),
                         &SwbfoCharacterStore::resolve_item_stats, DEFVAL(1), DEFVAL(0), DEFVAL("{}"));
    ClassDB::bind_method(D_METHOD("item_sockets", "def_id", "color_json"), &SwbfoCharacterStore::item_sockets);
    ClassDB::bind_method(D_METHOD("augment_fits", "augment_def_id", "item_def_id"), &SwbfoCharacterStore::augment_fits);
    ClassDB::bind_method(D_METHOD("companion_item", "def_id", "color_json"), &SwbfoCharacterStore::companion_item);
    ClassDB::bind_static_method("SwbfoCharacterStore", D_METHOD("grade_name", "grade"), &SwbfoCharacterStore::grade_name);
    ClassDB::bind_static_method("SwbfoCharacterStore", D_METHOD("name_problem", "name"), &SwbfoCharacterStore::name_problem);
    ClassDB::bind_static_method("SwbfoCharacterStore", D_METHOD("starter_kit_options"),
                                &SwbfoCharacterStore::starter_kit_options);
    ClassDB::bind_static_method("SwbfoCharacterStore", D_METHOD("craft_material_amount", "amount", "mark", "focus_pct"),
                                &SwbfoCharacterStore::craft_material_amount);
    ClassDB::bind_method(D_METHOD("item_display_name", "def_id", "mark"), &SwbfoCharacterStore::item_display_name,
                         DEFVAL(0));
    ClassDB::bind_method(D_METHOD("mark_requirement", "def_id", "mark"), &SwbfoCharacterStore::mark_requirement);
    ClassDB::bind_method(D_METHOD("item_sell_value", "def_id", "grade", "mark"), &SwbfoCharacterStore::item_sell_value,
                         DEFVAL(1), DEFVAL(0));
    ClassDB::bind_method(D_METHOD("quartermaster_gear", "def_id", "professions"),
                         &SwbfoCharacterStore::quartermaster_gear);
    ClassDB::bind_method(D_METHOD("compute_loadout_stats", "species", "loadout", "items"),
                         &SwbfoCharacterStore::compute_loadout_stats);
    ClassDB::bind_method(D_METHOD("ship_loadout_stats", "loadout", "items"), &SwbfoCharacterStore::ship_loadout_stats);
    ClassDB::bind_method(D_METHOD("ship_loadout_names", "loadouts", "items"), &SwbfoCharacterStore::ship_loadout_names);
    ClassDB::bind_method(D_METHOD("ship_part_stats", "def_id", "grade", "mark", "color_json"),
                         &SwbfoCharacterStore::ship_part_stats);
    ClassDB::bind_method(D_METHOD("worn_models", "species", "gender", "loadout", "items"),
                         &SwbfoCharacterStore::worn_models);
    ClassDB::bind_method(D_METHOD("load_professions", "path"), &SwbfoCharacterStore::load_professions);
    ClassDB::bind_method(D_METHOD("get_professions"), &SwbfoCharacterStore::get_professions);
    ClassDB::bind_method(D_METHOD("profession_level", "xp"), &SwbfoCharacterStore::profession_level);
    ClassDB::bind_method(D_METHOD("get_perk_cap"), &SwbfoCharacterStore::get_perk_cap);
    ClassDB::bind_method(D_METHOD("load_crafting", "resources_path", "schematics_path"),
                         &SwbfoCharacterStore::load_crafting);
    ClassDB::bind_method(D_METHOD("get_resources"), &SwbfoCharacterStore::get_resources);
    ClassDB::bind_method(D_METHOD("get_schematics"), &SwbfoCharacterStore::get_schematics);
    ClassDB::bind_method(D_METHOD("resource_types", "resource"), &SwbfoCharacterStore::resource_types);
    ClassDB::bind_method(D_METHOD("resource_type_line", "resource"), &SwbfoCharacterStore::resource_type_line);
    ClassDB::bind_method(D_METHOD("scan_terrain", "category", "x", "z", "radius", "grid_n"),
                         &SwbfoCharacterStore::scan_terrain, DEFVAL(60.0), DEFVAL(17));
    ClassDB::bind_method(D_METHOD("auto_fill_schematic", "schematic_id", "materials", "mode", "mark", "focus_pct"),
                         &SwbfoCharacterStore::auto_fill_schematic, DEFVAL(0), DEFVAL(0));
    ClassDB::bind_method(D_METHOD("item_quality", "def_id", "grade", "color_json"), &SwbfoCharacterStore::item_quality);
    ClassDB::bind_method(D_METHOD("preview_craft", "schematic_id", "resource_ids", "enhancement_count", "crafter_level", "focus_pct",
                                  "perks"),
                         &SwbfoCharacterStore::preview_craft, DEFVAL(godot::PackedStringArray()));
    ClassDB::bind_method(D_METHOD("perk_bonus", "perks", "key"), &SwbfoCharacterStore::perk_bonus);
    ClassDB::bind_static_method("SwbfoCharacterStore",
                                D_METHOD("preview_egg", "quality_a", "quality_b", "bio_level", "gene_splicer",
                                         "master_geneticist"),
                                &SwbfoCharacterStore::preview_egg);
    ClassDB::bind_static_method("SwbfoCharacterStore", D_METHOD("get_species_list"),
                                &SwbfoCharacterStore::get_species_list);
    ClassDB::bind_static_method("SwbfoCharacterStore", D_METHOD("body_size", "species", "gender", "appearance", "worn"),
                                &SwbfoCharacterStore::body_size);
}

} // namespace swbfo::godot_bindings
