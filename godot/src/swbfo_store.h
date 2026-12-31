#pragma once

#include <memory>
#include <string>

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include "swbfo/core/crafting.h"
#include "swbfo/core/items.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/sqlite_store.h"

namespace swbfo::godot_bindings {

// A resource as the front end sees it (store's and client's): id, name,
// category (+ _label), profession, stats {quality: ..}, and a spawn's class,
// planet, generator, legacy and the seconds it has left (`ends` - `now`; -1
// for a static one).
godot::Dictionary resource_to_dict(const core::ResourceDef& r, int64_t now = 0);
// A scan (core::scan_resources) as multi_scanner.gd reads it.
godot::Dictionary scan_to_dict(const core::ScanResult& res);
// A ship loadout (docs/SHIPS.md) as the front end has it: {slot_index, name,
// chassis_id, part_ids: {slot: item id}}; and back.
godot::Dictionary ship_loadout_to_dict(const core::ShipLoadout& lo);
core::ShipLoadout ship_loadout_from_dict(const godot::Dictionary& d);
// Ship modifiers (core::ShipMods) as a dictionary of their names.
godot::Dictionary ship_mods_to_dict(const core::ShipMods& m);

// Exposes core::SqliteCharacterStore and core::all_species() to the Godot
// front-end menus (Load Character, Character Creator).
class SwbfoCharacterStore : public godot::RefCounted {
    GDCLASS(SwbfoCharacterStore, godot::RefCounted)

public:
    godot::Error open(const godot::String& path);
    void close();

    godot::Array list_characters();
    godot::Dictionary create_character(const godot::String& name, const godot::String& species,
                                       const godot::String& gender, const godot::String& appearance_json,
                                       const godot::String& location, const godot::Vector3& position, double yaw);
    bool delete_character(int64_t id);
    // Marks a character a Game Master (docs/GM.md): a server playing this
    // database honors it for an admin; one that hasn't seen the character is
    // asked to make it one (net::Hello::gm). list_characters' "gm" says so.
    bool set_game_master(int64_t id, bool gm);
    godot::String get_last_error() const;

    godot::Error load_catalog(const godot::String& catalog_ini, const godot::String& bf2_items_dir);
    godot::Array get_catalog() const;
    // Dye colors (docs/CRAFTING.md, Dyes): id, name, color, neutral, known, learned_id, formula.
    godot::Array get_dyes() const;
    // The guild factions (the catalog's [group]s): {id, name, description, ranks}.
    godot::Array get_reputation_groups() const;
    godot::Array list_items(int64_t char_id);
    godot::Dictionary get_reputation(int64_t char_id);
    godot::Dictionary grant_item(int64_t char_id, const godot::String& def_id, int64_t grade = 1);
    bool remove_item(int64_t item_id);
    godot::Array list_loadouts(int64_t char_id);
    godot::Error save_loadout(int64_t char_id, int64_t slot_index, const godot::Dictionary& loadout);
    godot::Error ensure_starter_kit(int64_t char_id);
    godot::Dictionary buy_item(int64_t char_id, const godot::String& def_id, bool use_faction_points);
    godot::Dictionary add_rewards(int64_t char_id, int64_t xp, int64_t faction_points, int64_t credits);
    godot::Error set_active_loadout(int64_t char_id, int64_t slot_index);

    // `color_json`: an owned copy's, for the modules crafted into it.
    // `grade`: core ItemGrade (0 Flawed .. 4 Legendary).
    godot::Dictionary resolve_item_stats(const godot::String& def_id, int64_t grade = 1, int64_t mark = 0,
                                           const godot::String& color_json = "{}") const;
    // An owned copy's augment sockets (core item_sockets; 0 for what takes
    // none), and whether an augment fits an item (core module_fits):
    // docs/AUGMENTS.md.
    int64_t item_sockets(const godot::String& def_id, const godot::String& color_json) const;
    bool augment_fits(const godot::String& augment_def_id, const godot::String& item_def_id) const;
    // The companion an item holds (an egg, a droid, a Creature Carrier, a
    // dungeon familiar: core carried_companion), for its tooltip ({} for
    // anything else): {template, name, origin, droid, mark, mark_xp,
    // mark_cost, grade, grade_name, lean ("" for a familiar: rolled when
    // unpacked), sockets, augments (names, "" empty), perks (picks made),
    // mount}. docs/COMPANIONS.md, 7 and 8.
    godot::Dictionary companion_item(const godot::String& def_id, const godot::String& color_json) const;
    // A grade's name ("Fine"), and a slot's materials for a craft at a mark
    // and Experimentation Focus (core craft_material_amount).
    static godot::String grade_name(int64_t grade);
    // Why a new character can't be called `name` (core character_name_problem), or "".
    static godot::String name_problem(const godot::String& name);
    // The creator's starting gear (core items.h starter_primaries,
    // starter_armors, starter_sidearms): {primary, armor, sidearm: [{id,
    // label, pieces: [{slot, item}]}], unarmored_credits}, and what every
    // new character has besides: credits, faction_points, ammo, extras.
    static godot::Dictionary starter_kit_options();
    static int64_t craft_material_amount(int64_t amount, int64_t mark, int64_t focus_pct);
    // An item's name at a mark ("E-11 Blaster Rifle Mk IV"), and what the
    // mark asks for: {level, profession (its name; "" for the character's
    // highest), health (worn gear: the max health it adds, as a share)};
    // level 1 and "" for Mk 0.
    godot::String item_display_name(const godot::String& def_id, int64_t mark) const;
    godot::Dictionary mark_requirement(const godot::String& def_id, int64_t mark) const;
    // What a vendor pays for a copy (core::item_sell_value: SellValue x Mk x grade).
    int64_t item_sell_value(const godot::String& def_id, int64_t grade, int64_t mark) const;
    // Finished gear from its blueprint's quartermaster (docs/CRAFTING.md,
    // Finished gear), for a character with these professions
    // (SwbfoClient.get_professions()): {mark, cost (in the blueprint's
    // currency), fp (whether that's Faction Points), name (at that Mk)};
    // empty if no quartermaster sells it.
    godot::Dictionary quartermaster_gear(const godot::String& def_id, const godot::Array& professions) const;
    godot::Dictionary compute_loadout_stats(const godot::String& species, const godot::Dictionary& loadout,
                                              const godot::Array& items) const;
    // What a loadout shows on this species and gender: core resolve_worn_models
    // (its gear, its cosmetic override, a bodysuit, a species' own armor).
    godot::String worn_models(const godot::String& species, const godot::String& gender,
                              const godot::Dictionary& loadout, const godot::Array& items) const;
    // A ship loadout (ship_loadout_to_dict's) as it would fly (core
    // resolve_ship): {vehicle, faction, role, name, mods: ship_mods_to_dict};
    // {} without an owned chassis.
    godot::Dictionary ship_loadout_stats(const godot::Dictionary& loadout, const godot::Array& items) const;
    // The ship loadouts' names as shown (core ship_loadout_names, admin
    // report 279): {slot_index: name}, a blank name its chassis's.
    godot::Dictionary ship_loadout_names(const godot::Array& loadouts, const godot::Array& items) const;
    // A ship part's modifiers at a grade and Mk (core ship_part_mods), as
    // ship_mods_to_dict; {} for anything but a part.
    godot::Dictionary ship_part_stats(const godot::String& def_id, int64_t grade, int64_t mark,
                                      const godot::String& color_json) const;

    // The profession roster, for the planner: load it, then its professions
    // (each with its milestones or perks and what they do, in words), and where
    // an amount of experience stands on the curve: {level, into, needed}.
    godot::Error load_professions(const godot::String& path);
    godot::Array get_professions() const;
    godot::Dictionary profession_level(int64_t xp) const;
    int64_t get_perk_cap() const { return core::perk_cap; }

    // Gathering & crafting data + deterministic scanner/preview helpers.
    godot::Error load_crafting(const godot::String& resources_path, const godot::String& schematics_path);
    godot::Array get_resources() const;
    godot::Array get_schematics() const;
    // What slots a resource fills (docs/MATERIALS.md): its types.
    godot::PackedStringArray resource_types(const godot::Dictionary& resource) const;
    // What recipes take it as, most specific first: "Copper / Non-Ferrous Metal / Metal".
    godot::String resource_type_line(const godot::Dictionary& resource) const;
    godot::Dictionary scan_terrain(const godot::String& category, double x, double z, double radius = 60.0,
                                   int64_t grid_n = 17) const;
    godot::PackedStringArray auto_fill_schematic(const godot::String& schematic_id, const godot::Array& materials,
                                                 const godot::String& mode, int64_t mark = 0,
                                                 int64_t focus_pct = 0) const;
    // {material_score, material_mult, flawed, standard, fine, exceptional}.
    // A piece of decor's quality, 1 to 100 (items.h, item_quality); 0: it has none.
    int64_t item_quality(const godot::String& def_id, int64_t grade, const godot::String& color_json) const;
    godot::Dictionary preview_craft(const godot::String& schematic_id, const godot::PackedStringArray& resource_ids,
                                    int64_t enhancement_count, int64_t crafter_level,
                                    int64_t focus_pct, const godot::PackedStringArray& perks) const;
    // An egg's odds before it's engineered (docs/COMPANIONS.md, 2 and 4), from
    // its samples' quality (`quality_b` < 0: one sample) and the engineer's
    // level and perks: {flawed, standard, fine, exceptional, socket_odds}.
    static godot::Dictionary preview_egg(double quality_a, double quality_b, int64_t bio_level, bool gene_splicer,
                                         bool master_geneticist);
    // The sum of a perk Bonus key across perk ids (docs/PERKS.md).
    double perk_bonus(const godot::PackedStringArray& perks, const godot::String& key) const;

    static godot::Array get_species_list();
    // A character's body as shots and hits see it (core body_size: its
    // bodysuit's, by `worn`'s "override:<model>", else its species' at its
    // appearance's height): {eye, crouched_eye, radius, height,
    // crouched_height, head}, metres. The server fires its shots from `eye`.
    static godot::Dictionary body_size(const godot::String& species, const godot::String& gender,
                                       const godot::String& appearance, const godot::String& worn);

protected:
    static void _bind_methods();

private:
    std::unique_ptr<core::SqliteCharacterStore> store_;
    core::ItemCatalog catalog_;
    core::ProfessionBook professions_;
    core::CraftingBook crafting_;
    std::string last_error_;
};

} // namespace swbfo::godot_bindings
