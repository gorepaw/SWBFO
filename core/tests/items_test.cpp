#include "swbfo/core/items.h"
#include "swbfo/core/combat.h"
#include "swbfo/core/crafting.h"
#include "swbfo/core/loot.h"
#include "swbfo/core/persistence.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/specialist.h"

#include <algorithm>
#include <filesystem>
#include <map>
#include <sstream>
#include <fstream>
#include <regex>
#include <set>
#include <cmath>

#include "test.h"

// A Battlefront weapon's strength against another's, on the sidegrade
// budget's terms (core::sidegrade_score): its damage a second (a shot's
// pellets and blast, a burst's shots, a clip's reload spread over its
// rounds), spread, reach, heat, bolt speed and vehicle damage.
double battlefront_score(const swbfo::core::WeaponDef& w, const swbfo::core::WeaponDef& b) {
    using namespace swbfo::core;
    const auto pw = [](double v, double e) { return std::pow(std::max(v, 0.01), e); };
    const auto ratio = [](double x, double y) { return x > 0 && y > 0 ? x / y : 1.0; };
    const auto shot = [](const WeaponDef& x) {
        return x.projectile == Projectile::cone ? std::max(x.damage, x.cone_max_damage)
                                                : x.damage * x.shots_per_salvo + x.explosion_damage;
    };
    const auto cycle = [](const WeaponDef& x) {  // a shot's share of the time
        double t = x.shot_delay + (x.salvo_count - 1) * x.salvo_delay + x.max_pressed_time;
        if (x.rounds_per_clip > 0) t += x.reload_time * x.shots_per_salvo * x.salvo_count / x.rounds_per_clip;
        return t / x.salvo_count;
    };
    const auto reach = [](const WeaponDef& x) {
        return x.projectile == Projectile::grenade ? 1.0
               : x.projectile == Projectile::cone  ? x.cone_length
                                                   : x.bolt_speed * x.bolt_life;
    };
    double s = ratio(shot(w), shot(b)) * ratio(cycle(b), cycle(w));
    s *= pw(ratio(w.yaw_spread + w.pitch_spread, b.yaw_spread + b.pitch_spread), -0.35);
    s *= pw(ratio(reach(w), reach(b)), 0.35) * pw(ratio(w.heat_per_shot, b.heat_per_shot), -0.3);
    s *= pw(ratio(w.bolt_speed, b.bolt_speed), 0.1) * pw(ratio(w.vehicle_factor, b.vehicle_factor), 0.1);
    return s;
}

using namespace swbfo::core;
using swbfo::test::near;

// The creator's starting gear (2026-12-24): every option's pieces are real
// basics in their slots, the armor weights are their sets' classes, the
// launcher isn't the clone PLX-1, Composite is no basic any more (Bounty
// Hunter is the heavy set), and ensure_starter_kit grants what was picked.
void test_starter_choices() {
    std::filesystem::path root = std::filesystem::current_path();
    while (!root.empty() && !std::filesystem::exists(root / "game" / "items" / "swg_catalog.ini") &&
           root.parent_path() != root) {
        root = root.parent_path();
    }
    ItemCatalog real;
    real.load(root / "game" / "items" / "swg_catalog.ini");
    CHECK(starter_primaries().size() == 6 && starter_armors().size() == 4 && starter_sidearms().size() == 2);
    for (const auto* options : {&starter_primaries(), &starter_armors(), &starter_sidearms()}) {
        for (const StarterOption& o : *options) {
            for (const StarterPiece& piece : o.pieces) {
                const ItemDef* def = real.find(piece.item);
                CHECK(def != nullptr);
                if (def == nullptr) continue;
                CHECK(def->slot == piece.slot && def->faction == "neutral");
                // A basic, but for the old starter's carbine and pistol (the E-11,
                // the DH-17) and the scattergun and lance (the basics are a poison
                // spray and a staff).
                if (piece.item != "wp_rifle_e11" && piece.item != "wp_pistol_dh17" && piece.item != "wp_rifle_sg82" &&
                    piece.item != "wp_melee_vibrolance") {
                    CHECK(def->basic);
                }
                if (def->kind == ItemKind::armor) {
                    CHECK(def->armor_class == o.id);
                } else {
                    CHECK(def->kind == ItemKind::weapon);
                }
            }
        }
    }
    const auto option = [](const std::vector<StarterOption>& options, std::string_view id) {
        return std::find_if(options.begin(), options.end(), [&](const StarterOption& o) { return o.id == id; });
    };
    CHECK(option(starter_armors(), "unarmored")->pieces.empty() && option(starter_armors(), "heavy")->pieces.size() == 7);
    const ItemDef* launcher = real.find(option(starter_primaries(), "launcher")->pieces.front().item);
    CHECK(launcher && launcher->bf2_base != "rep_weap_inf_rocket_launcher" &&
          launcher->archetype == WeaponArchetype::heavy_launcher && launcher->basic);
    const ItemDef* plx = real.find("wp_heavy_rocket_launcher");
    CHECK(plx && !plx->basic && plx->faction == "republic");
    const ItemDef* melee = real.find(option(starter_primaries(), "melee")->pieces.front().item);
    CHECK(melee && melee->archetype == WeaponArchetype::melee_2h);
    for (const char* slot : {"helmet", "chest", "leggings", "boots", "gloves", "biceps", "bracers"}) {
        const ItemDef* comp = real.find(std::string("armor_composite_") + slot);
        const ItemDef* bh = real.find(std::string("armor_bounty_hunter_") + slot);
        const ItemDef* chitin = real.find(std::string("armor_chitin_") + slot);
        const ItemDef* bone = real.find(std::string("armor_bone_") + slot);
        const ItemDef* padded = real.find(std::string("armor_padded_") + slot);
        CHECK(comp && !comp->basic && comp->armor_class == "heavy");
        // (Jabba's blueprint since 2026-12-24: Padded, Bone and Chitin are the basics.)
        CHECK(bh && !bh->basic && bh->armor_class == "heavy");
        CHECK(chitin && chitin->basic && chitin->armor_class == "heavy");
        CHECK(bone && bone->basic && bone->armor_class == "medium");
        CHECK(padded && padded->basic && padded->armor_class == "light");
    }

    // The text: parsed part by part, unknown parts kept at their defaults.
    StarterChoice none = parse_starter_choice("");
    CHECK(!none.chosen && none.primary == "carbine" && none.armor == "unarmored" && none.sidearm == "pistol");
    StarterChoice picked = parse_starter_choice("Launcher, heavy,vibroblade");
    CHECK(picked.chosen && picked.primary == "launcher" && picked.armor == "heavy" && picked.sidearm == "vibroblade");
    CHECK(format_starter_choice(picked) == "launcher,heavy,vibroblade");
    StarterChoice odd = parse_starter_choice("lightsaber,medium");
    CHECK(odd.chosen && odd.primary == "carbine" && odd.armor == "medium" && odd.sidearm == "pistol");
    // Out of the appearance JSON, wherever the creator put it.
    std::string look = R"({"height":0.5,"starter":"sniper,light,pistol","hair":"x"})";
    CHECK(take_starter_choice(look) == "sniper,light,pistol" && look == R"({"height":0.5,"hair":"x"})");
    look = R"({"height":0.5,"starter":"melee,medium,vibroblade"})";
    CHECK(take_starter_choice(look) == "melee,medium,vibroblade" && look == R"({"height":0.5})");
    look = R"({"starter":"rifle,unarmored,pistol"})";
    CHECK(take_starter_choice(look) == "rifle,unarmored,pistol" && look == "{}");
    look = R"({"height":0.5})";
    CHECK(take_starter_choice(look).empty() && look == R"({"height":0.5})");
    look = R"({"starter":"rifle\",x"})";  // (anything else in it: not ours, left alone)
    CHECK(take_starter_choice(look).empty());

    // The kit itself.
    MemoryCharacterStore store;
    const auto held = [&](PersistentId id, std::string_view slot) {
        const auto los = store.list_loadouts(id);
        if (los.empty()) return std::string();
        uint64_t item = 0;
        if (slot == "primary") item = los[0].primary_id;
        else if (slot == "sidearm") item = los[0].sidearm_id;
        else if (los[0].gear_ids.contains(std::string(slot))) item = los[0].gear_ids.at(std::string(slot));
        for (const ItemInstance& i : store.list_items(id)) {
            if (i.id == item) return i.def_id;
        }
        return std::string();
    };
    const auto tank = store.create_character({0, "Tank", {0, 0, 0}, 0, "human", "female"});
    store.set_extra(tank.id, starter_kit_key, "launcher,heavy,vibroblade");
    ensure_starter_kit(store, tank.id);
    CHECK(held(tank.id, "primary") == "wp_heavy_shoulder_launcher" && held(tank.id, "sidearm") == "wp_melee_vibroblade");
    CHECK(held(tank.id, "chest") == "armor_chitin_chest" && held(tank.id, "helmet") == "armor_chitin_helmet" &&
          held(tank.id, "belt").empty() && held(tank.id, "boots") == "armor_chitin_boots");
    CHECK(held(tank.id, "deflector_shield") == "psg_mark1" && held(tank.id, "ammo_standard") == standard_ammo_item);
    // Carried: the plain clothes and the spare jacket, beside the armor.
    const auto tank_items = store.list_items(tank.id);
    for (const char* id : {"cloth_shirt_tunic", "cloth_pants_cargo", "cloth_boots_leather", "cloth_jacket_rebel"}) {
        CHECK(std::any_of(tank_items.begin(), tank_items.end(), [&](const ItemInstance& i) { return i.def_id == id; }));
    }
    CHECK(tank_items.size() == 9 + 7 && store.find(tank.id)->credits == 500);
    // Unarmored, picked: plain clothes and the extra credits.
    const auto runner = store.create_character({0, "Runner", {0, 0, 0}, 0, "human", "male"});
    store.set_extra(runner.id, starter_kit_key, "sniper,unarmored,pistol");
    ensure_starter_kit(store, runner.id);
    CHECK(held(runner.id, "primary") == "wp_rifle_dlt20a" && held(runner.id, "chest") == "cloth_shirt_tunic" &&
          held(runner.id, "sidearm") == "wp_pistol_dh17");
    CHECK(store.find(runner.id)->credits == 500 + starter_unarmored_credits);
    // A Wookiee in light armor: the padded pieces worn (its species' set shows), its own clothes carried.
    const auto wookiee = store.create_character({0, "Kashyyk", {0, 0, 0}, 0, "wookiee", "male"});
    store.set_extra(wookiee.id, starter_kit_key, "melee,light,pistol");
    ensure_starter_kit(store, wookiee.id);
    CHECK(held(wookiee.id, "primary") == "wp_melee_vibrolance" && held(wookiee.id, "chest") == "armor_padded_chest" &&
          held(wookiee.id, "leggings") == "armor_padded_leggings");
    const auto wk_items = store.list_items(wookiee.id);
    CHECK(std::any_of(wk_items.begin(), wk_items.end(), [](const ItemInstance& i) { return i.def_id == "cloth_shirt_wke_s01"; }));
    // No choice (an older client, a test): the old kit, no extra credits.
    const auto plain = store.create_character({0, "Plain", {0, 0, 0}, 0, "human", "male"});
    ensure_starter_kit(store, plain.id);
    CHECK(held(plain.id, "primary") == "wp_rifle_e11" && held(plain.id, "chest") == "cloth_shirt_tunic" &&
          store.find(plain.id)->credits == 500);
}

// Every item id that ever shipped (game/items/shipped_item_ids.txt) is in the
// catalog or retired (game/items/retired_items.ini), so no saved item is left
// with an id the game doesn't know (the owner, 2026-12-29, report 349: a
// removed blueprint, bp_armor_chitin, shown as a weapon he couldn't destroy).
// And every catalog id is in the list, so the next one removed is caught too:
// `items_test --add-shipped-ids` (from the repo root) adds the new ones.
void test_shipped_ids(bool add) {
    std::filesystem::path root = std::filesystem::current_path();
    while (!root.empty() && !std::filesystem::exists(root / "game" / "items" / "swg_catalog.ini") &&
           root.parent_path() != root) {
        root = root.parent_path();
    }
    ItemCatalog real;
    real.load(root / "game" / "items" / "swg_catalog.ini");
    const std::filesystem::path list = root / "game" / "items" / "shipped_item_ids.txt";
    std::vector<std::string> header;
    std::set<std::string> shipped;
    {
        std::ifstream in(list);
        CHECK(in.good());
        for (std::string line; std::getline(in, line);) {
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
            if (line.empty()) continue;
            if (line.front() == '#') {
                if (shipped.empty()) header.push_back(line);
                continue;
            }
            shipped.insert(line);
        }
    }
    CHECK(shipped.size() > 1000);
    // Shipped, and now neither in the catalog nor retired.
    for (const std::string& id : shipped) {
        if (real.find(id) == nullptr && real.retired(id) == nullptr) {
            std::printf("FAIL: item id %s shipped and is no longer in the catalog: give it a [retired] entry in "
                        "game/items/retired_items.ini (ReplacedBy, or RefundCredits/RefundFactionPoints)\n",
                        id.c_str());
            ++swbfo::test::failures;
        }
    }
    // A retired id back in the catalog: the catalog's item wins, so its entry is dead.
    for (const RetiredItem& r : real.retired_items()) {
        if (real.find(r.id) != nullptr) {
            std::printf("FAIL: %s is in the catalog and in retired_items.ini: take its [retired] entry out\n",
                        r.id.c_str());
            ++swbfo::test::failures;
        }
        CHECK(r.replaced_by.empty() || real.find(r.replaced_by) != nullptr);
        CHECK(!r.replaced_by.empty() || r.refund_credits > 0 || r.refund_faction_points > 0);
    }
    // New ids: listed with --add-shipped-ids.
    std::vector<std::string> missing;
    for (const ItemDef& def : real.all()) {
        if (!shipped.contains(def.id)) missing.push_back(def.id);
    }
    if (add && !missing.empty()) {
        shipped.insert(missing.begin(), missing.end());
        std::ofstream out(list, std::ios::binary);
        for (const std::string& line : header) out << line << "\n";
        for (const std::string& id : shipped) out << id << "\n";
        std::printf("items_test: added %zu new id(s) to %s\n", missing.size(), list.string().c_str());
        missing.clear();
    }
    for (const std::string& id : missing) {
        std::printf("FAIL: item id %s isn't in game/items/shipped_item_ids.txt: run items_test --add-shipped-ids "
                    "from the repo root (so removing it later is caught)\n",
                    id.c_str());
        ++swbfo::test::failures;
    }
    // The blueprint of report 349: refunded at Nashal's old price.
    const RetiredItem* chitin = real.retired("bp_armor_chitin");
    CHECK(real.find("bp_armor_chitin") == nullptr && chitin != nullptr && chitin->replaced_by.empty() &&
          chitin->refund_credits == 8000 && chitin->refund_faction_points == 0 && shipped.contains("bp_armor_chitin"));
}

int main(int argc, char** argv) {
    const std::filesystem::path ini_path = std::filesystem::temp_directory_path() / "swbfo_items_test_catalog.ini";
    {
        std::ofstream out(ini_path);
        out << "[item]\n"
            << "Id = wp_rifle_e11\n"
            << "Name = E-11 Blaster Carbine\n"
            << "Kind = weapon\n"
            << "Archetype = rifle_auto\n"
            << "DamageMult = 1.0\n"
            << "RateMult = 1.1\n"
            << "\n"
            << "[item]\n"
            << "Id = wp_pistol_dl44\n"
            << "Name = DL-44 Heavy Pistol\n"
            << "Kind = weapon\n"
            << "Archetype = pistol\n"
            << "Slot = sidearm\n"
            << "DamageMult = 1.2\n"
            << "RateMult = 0.85\n"
            << "\n"
            << "[item]\n"
            << "Id = armor_stormtrooper_chest\n"
            << "Name = Stormtrooper Chestplate\n"
            << "Kind = armor\n"
            << "ArmorClass = medium\n"
            << "Slot = chest\n"
            << "Resist = laser:1\n"
            << "\n"
            << "[item]\n"
            << "Id = psg_mark1\n"
            << "Name = Personal Shield Generator Mk I\n"
            << "Kind = deflector_shield\n"
            << "Slot = deflector_shield\n"
            << "Modifier = mitigation_laser + 0.12\n";
    }

    ItemCatalog catalog;
    catalog.load(ini_path);
    std::filesystem::remove(ini_path);

    CHECK(catalog.all().size() == 4);
    const ItemDef* e11 = catalog.find("wp_rifle_e11");
    CHECK(e11 != nullptr && e11->anim_set == "rifle" && e11->slot == "primary");

    // Grades: -8% Flawed, +8% Fine, +16% Exceptional (Legendary +16% for now).
    const WeaponDef base_w = catalog.resolve_weapon(*e11);
    CHECK(near(catalog.resolve_weapon(*e11, ItemGrade::flawed).damage, base_w.damage * 0.92));
    CHECK(near(catalog.resolve_weapon(*e11, ItemGrade::fine).damage, base_w.damage * 1.08));
    CHECK(near(catalog.resolve_weapon(*e11, ItemGrade::exceptional).damage, base_w.damage * 1.16));
    CHECK(near(catalog.resolve_weapon(*e11, ItemGrade::legendary).damage, base_w.damage * 1.16));
    CHECK(catalog.resolve_weapon(*e11, ItemGrade::exceptional).heat_per_shot <= base_w.heat_per_shot);
    CHECK(item_grade_name(ItemGrade::exceptional) == "Exceptional" && item_grade_from_name("fine") == ItemGrade::fine &&
          !item_grade_from_name("rare"));
    CHECK(grade_from_quality(0.1) == ItemGrade::flawed && grade_from_quality(0.5) == ItemGrade::standard &&
          grade_from_quality(0.9) == ItemGrade::fine);
    CHECK(saved_grade("3") == ItemGrade::exceptional && saved_grade("0.9000") == ItemGrade::fine &&
          saved_grade("") == ItemGrade::standard && saved_grade("9") == ItemGrade::legendary);
    CHECK(item_takes_grade(*e11) && shown_grade(*e11, ItemGrade::fine) == ItemGrade::fine);
    {
        ItemDef junk;
        junk.kind = ItemKind::junk;
        CHECK(!item_takes_grade(junk) && !shown_grade(junk, ItemGrade::fine));  // white
        junk.grade = ItemGrade::legendary;
        CHECK(shown_grade(junk, ItemGrade::standard) == ItemGrade::legendary);
        ItemDef relic = *e11;
        relic.grade = ItemGrade::legendary;  // its def's grade, whatever the copy's
        CHECK(near(catalog.resolve_weapon(relic, ItemGrade::flawed).damage, base_w.damage * 1.16));
    }

    // Build loadout for Human vs Wookiee: every species wears every slot (a
    // Wookiee's chest armor only doesn't show).
    const std::vector<ItemInstance> inv{
        {1, 10, "wp_rifle_e11", ItemGrade::standard, "", "{}"},
        {2, 10, "wp_pistol_dl44", ItemGrade::standard, "", "{}"},
        {3, 10, "armor_stormtrooper_chest", ItemGrade::standard, "", "{}"},
        {4, 10, "psg_mark1", ItemGrade::standard, "", "{}"},
    };
    CharacterLoadout cl;
    cl.primary_id = 1;
    cl.sidearm_id = 2;
    cl.gear_ids["chest"] = 3;
    cl.gear_ids["deflector_shield"] = 4;

    const Loadout hum_lo = catalog.build_loadout(cl, inv, Species::human);
    CHECK(hum_lo.weapons[primary_slot] && hum_lo.weapons[sidearm_slot]);
    CHECK(hum_lo.gear.size() == 2);

    const Loadout wke_lo = catalog.build_loadout(cl, inv, Species::wookiee);
    CHECK(wke_lo.gear.size() == 2);

    const CharacterStats hum_stats = stats_for(hum_lo);
    const CharacterStats wke_stats = stats_for(wke_lo, Species::wookiee);
    // The chest: its 2/7 share of the medium budget (100 health, 12% typed,
    // all of it laser), with the shield's 12% laser.
    const double chest_hp = 400.0 + 100.0 * 2 / 7, chest_laser = 0.12 + 0.12 * 2 / 7;
    CHECK(near(hum_stats.max_health, chest_hp));
    CHECK(near(wke_stats.max_health, chest_hp + 40));  // and the Wookiee's own 40
    CHECK(near(hum_stats.mitigation_by_type[size_t(DamageType::laser)], chest_laser));
    CHECK(near(wke_stats.mitigation_by_type[size_t(DamageType::laser)], chest_laser));
    CHECK(near(hum_stats.mitigation, 0.20 * 2 / 7));

    // Mk tiers: names, levels, and the power curve (x2 at Mk X).
    CHECK(mark_name(0).empty() && mark_name(4) == "Mk IV" && mark_name(10) == "Mk X" && mark_name(12) == "Mk X");
    CHECK(mark_level(0) == 1 && mark_level(1) == 10 && mark_level(9) == 90 && mark_level(10) == 100);
    CHECK(item_display_name(*e11, 4) == "E-11 Blaster Carbine Mk IV" &&
          item_display_name(*e11, 0) == "E-11 Blaster Carbine");
    CHECK(near(catalog.resolve_weapon(*e11, ItemGrade::standard, 10).damage, base_w.damage * 2));
    CHECK(near(catalog.resolve_weapon(*e11, ItemGrade::standard, 5).damage, base_w.damage * 1.5));
    CHECK(near(catalog.resolve_weapon(*e11, ItemGrade::fine, 10).damage, base_w.damage * 2 * 1.08));
    {
        double total = 0;
        for (const std::string_view s : {"deflector_shield", "helmet", "chest", "biceps", "bracers", "gloves", "belt",
                                         "leggings", "boots"}) {
            total += defense_mark_weight(s);
        }
        CHECK(near(total, 1.0) && defense_mark_weight("shirt") == 0);
        // Mk health's own weights (docs/GEAR_SCALING.md, Option B): the small
        // slots' floor of 0.075, summing to 1 too.
        double mk_total = 0;
        for (const std::string_view s : {"deflector_shield", "helmet", "chest", "biceps", "bracers", "gloves", "belt",
                                         "leggings", "boots"}) {
            mk_total += mark_health_weight(s);
        }
        CHECK(near(mk_total, 1.0) && mark_health_weight("belt") == 0.075 && mark_health_weight("chest") == 0.15 &&
              mark_health_weight("shirt") == 0);
        CHECK(near(armor_mark_reference("light"), 460) && near(armor_mark_reference("medium"), 500) &&
              near(armor_mark_reference("heavy"), 540));

        std::vector<ItemInstance> marked = inv;
        for (ItemInstance& i : marked) i.mark = 10;
        const Loadout hum10_lo = catalog.build_loadout(cl, marked, Species::human);
        const CharacterStats hum10 = stats_for(hum10_lo);
        // A Mk X medium chest: +0.15 x 500 flat; a Mk X Deflector Shield: +0.3 x
        // the health before marks of the armor worn with it (400 + the chest's).
        CHECK(near(hum10.max_health, chest_hp + 0.15 * 500 + 0.30 * chest_hp));
        CHECK(near(hum10.mitigation_by_type[size_t(DamageType::laser)], chest_laser));  // marks don't touch mitigation
        CHECK(near(hum10_lo.weapons[primary_slot]->damage, hum_lo.weapons[primary_slot]->damage * 2));
        // A Wookiee's marks give the same health as anyone's (flat: not on its own 40).
        const CharacterStats wke10 =
            stats_for(catalog.build_loadout(cl, marked, Species::wookiee), Species::wookiee);
        CHECK(near(wke10.max_health - wke_stats.max_health, hum10.max_health - hum_stats.max_health));
        // Unmarked: no change.
        CHECK(catalog.build_loadout(cl, inv, Species::human).gear.size() == 2);

        // A Deflector Shield's mark grows its capacity and recharge, and gives
        // it Mk health (a medium kit's share where nothing's worn with it).
        ItemDef psg;
        psg.kind = ItemKind::deflector_shield;
        psg.slot = "deflector_shield";
        psg.modifiers = {{Stat::shield_capacity, 100}, {Stat::shield_recharge, 20}, {Stat::mitigation, 0.1}};
        const Gear g = catalog.resolve_gear(psg, ItemGrade::standard, 10);
        CHECK(g.modifiers.size() == 4 && near(g.modifiers[0].add, 200) && near(g.modifiers[1].add, 40) &&
              near(g.modifiers[2].add, 0.1) && g.modifiers[3].stat == Stat::max_health && near(g.modifiers[3].add, 150));
        CHECK(catalog.resolve_gear(psg, ItemGrade::standard, 0).modifiers.size() == 3);  // (Mk 0: none)
        const Gear g_light = catalog.resolve_gear(psg, ItemGrade::exceptional, 10, false, 460);
        CHECK(g_light.modifiers.size() == 4 && near(g_light.modifiers[3].add, 1.16 * 0.3 * 460));
        // Filled augment sockets (docs/AUGMENTS.md): 2.5% each on what its
        // grade scales: a shield's capacity, recharge and Mk health, a gun's
        // damage (not its heat).
        ItemDef psg2 = psg;
        psg2.socket_bonus = 2 * augment_socket_bonus;
        const Gear g2 = catalog.resolve_gear(psg2, ItemGrade::standard, 10);
        CHECK(g2.modifiers.size() == 4 && near(g2.modifiers[0].add, 200 * 1.05) && near(g2.modifiers[1].add, 40 * 1.05) &&
              near(g2.modifiers[3].add, 150 * 1.05));
        const ItemDef* e11 = catalog.find("wp_rifle_e11");
        CHECK(e11 != nullptr);
        if (e11 != nullptr) {
            ItemDef e11_three = *e11;
            e11_three.socket_bonus = 3 * augment_socket_bonus;
            const WeaponDef plain = catalog.resolve_weapon(*e11, ItemGrade::fine, 2);
            const WeaponDef three = catalog.resolve_weapon(e11_three, ItemGrade::fine, 2);
            CHECK(near(three.damage, plain.damage * 1.075) && near(three.heat_per_shot, plain.heat_per_shot));
        }
    }

    // Whole kits (bug report 204, docs/GEAR_SCALING.md): every Standard kit
    // of one class has exactly its old health at every Mk (its class's x
    // mark_scale), every piece's Max Health line rises at every Mk, and grade
    // multiplies the Mk health too.
    {
        constexpr std::array<std::string_view, 8> kit_slots{"helmet", "chest",    "biceps", "bracers",
                                                            "gloves", "belt", "leggings", "boots"};
        const std::filesystem::path kit_path = std::filesystem::temp_directory_path() / "swbfo_items_test_kits.ini";
        {
            std::ofstream out(kit_path);
            for (const char* cls : {"light", "medium", "heavy"}) {
                for (const std::string_view slot : kit_slots) {
                    out << "[item]\nId = kit_" << cls << "_" << slot << "\nName = Kit " << slot
                        << "\nKind = armor\nArmorClass = " << cls << "\nSlot = " << slot << "\nResist = laser:1\n\n";
                }
            }
            out << "[item]\nId = kit_shield\nName = Kit Shield\nKind = deflector_shield\nSlot = deflector_shield\n"
                << "Modifier = shield_capacity + 100\n";
        }
        ItemCatalog kits;
        kits.load(kit_path);
        std::filesystem::remove(kit_path);
        const auto kit_health = [&](const std::string& cls, int mark, ItemGrade grade) {
            std::vector<ItemInstance> items;
            CharacterLoadout lo;
            uint64_t id = 1;
            for (const std::string_view slot : kit_slots) {
                items.push_back({id, 10, "kit_" + cls + "_" + std::string(slot), grade, "", "{}", 1, mark});
                lo.gear_ids[std::string(slot)] = id++;
            }
            items.push_back({id, 10, "kit_shield", grade, "", "{}", 1, mark});
            lo.gear_ids["deflector_shield"] = id;
            return stats_for(kits.build_loadout(lo, items, Species::human)).max_health;
        };
        CHECK(near(kit_health("medium", 0, ItemGrade::standard), 500));
        CHECK(near(kit_health("medium", 1, ItemGrade::standard), 550));
        CHECK(near(kit_health("medium", 3, ItemGrade::standard), 650));
        CHECK(near(kit_health("medium", 5, ItemGrade::standard), 750));
        CHECK(near(kit_health("medium", 10, ItemGrade::standard), 1000));
        for (int mk = 0; mk <= max_mark; ++mk) {
            CHECK(near(kit_health("light", mk, ItemGrade::standard), 460 * mark_scale(mk)));
            CHECK(near(kit_health("medium", mk, ItemGrade::standard), 500 * mark_scale(mk)));
            CHECK(near(kit_health("heavy", mk, ItemGrade::standard), 540 * mark_scale(mk)));
        }
        // Exceptional: its grade on the flat part and the Mk part (400 + 116 + 580).
        CHECK(near(kit_health("medium", 10, ItemGrade::exceptional), 1096));
        CHECK(near(kit_health("medium", 5, ItemGrade::exceptional), 806));

        // A belt's Max Health line: its share of the budget (Mk 0 as before),
        // and at least +3.5 more at every Mk, more again a grade up.
        const auto belt_health = [&](const char* cls, ItemGrade grade, int mark) {
            const ItemDef* belt = kits.find(std::string("kit_") + cls + "_belt");
            double hp = 0;
            if (belt != nullptr) {
                for (const StatModifier& m : kits.resolve_gear(*belt, grade, mark).modifiers) {
                    if (m.stat == Stat::max_health) hp += m.add;
                }
            }
            return hp;
        };
        CHECK(near(belt_health("medium", ItemGrade::standard, 0), 100.0 / 14));
        for (const char* cls : {"light", "medium", "heavy"}) {
            for (int mk = 1; mk <= max_mark; ++mk) {
                CHECK(belt_health(cls, ItemGrade::standard, mk) - belt_health(cls, ItemGrade::standard, mk - 1) > 3.4);
                CHECK(belt_health(cls, ItemGrade::exceptional, mk) > belt_health(cls, ItemGrade::fine, mk));
            }
        }
        // (The report's Mk III Exceptional belt against a Mk I: about +21 and +8 more.)
        CHECK(std::lround(belt_health("medium", ItemGrade::exceptional, 3)) == 21);
        CHECK(near(belt_health("medium", ItemGrade::exceptional, 3), 1.16 * (100.0 / 14 + 0.075 * 0.3 * 500)));
        // The chest's line, and one Max Health line a piece however marked.
        const ItemDef* chest = kits.find("kit_medium_chest");
        CHECK(chest != nullptr);
        if (chest != nullptr) {
            const Gear c3 = kits.resolve_gear(*chest, ItemGrade::standard, 3);
            CHECK(std::count_if(c3.modifiers.begin(), c3.modifiers.end(),
                                [](const StatModifier& m) { return m.stat == Stat::max_health; }) == 1);
            CHECK(near(belt_health("medium", ItemGrade::standard, 3) - belt_health("medium", ItemGrade::standard, 0),
                       0.075 * 0.3 * 500));
        }
        // The armor weight (the x1.6 vs heavy trade) still reads the class budget, not Mk health.
        std::vector<ItemInstance> heavy10;
        CharacterLoadout heavy_lo;
        uint64_t hid = 1;
        for (const std::string_view slot : kit_slots) {
            heavy10.push_back({hid, 10, "kit_heavy_" + std::string(slot), ItemGrade::exceptional, "", "{}", 1, 10});
            heavy_lo.gear_ids[std::string(slot)] = hid++;
        }
        CHECK(near(kits.build_loadout(heavy_lo, heavy10, Species::human).armor_weight, 1.0));
        heavy_lo.gear_ids.erase("chest");
        CHECK(near(kits.build_loadout(heavy_lo, heavy10, Species::human).armor_weight, 5.0 / 7));
    }

    // Sell value: SellValue x Mk x grade (a graded item's), at least 1.
    {
        ItemDef belt;
        belt.kind = ItemKind::armor;
        belt.sell_value = 20;
        CHECK(item_sell_value(belt, ItemGrade::standard, 0) == 20);
        CHECK(item_sell_value(belt, ItemGrade::standard, 1) == 22);
        CHECK(item_sell_value(belt, ItemGrade::standard, 3) == 26);
        CHECK(item_sell_value(belt, ItemGrade::exceptional, 3) == 30);
        CHECK(item_sell_value(belt, ItemGrade::flawed, 0) == 18);
        CHECK(item_sell_value(belt, ItemGrade::exceptional, 10) == 46);
        for (int mk = 1; mk <= max_mark; ++mk) {
            CHECK(item_sell_value(belt, ItemGrade::standard, mk) > item_sell_value(belt, ItemGrade::standard, mk - 1));
            CHECK(item_sell_value(belt, ItemGrade::fine, mk) > item_sell_value(belt, ItemGrade::standard, mk));
        }
        ItemDef junk;
        junk.kind = ItemKind::junk;
        junk.sell_value = 20;
        CHECK(item_sell_value(junk, ItemGrade::exceptional, 0) == 20);  // (ungraded: no grade)
        junk.sell_value = 0;
        CHECK(item_sell_value(junk, ItemGrade::standard, 5) == 0);  // (doesn't sell)
        junk.sell_value = 1;
        CHECK(item_sell_value(junk, ItemGrade::standard, 0) == 1);
    }

    // Starter kit + resolve_worn_models (appearance overrides & slots a Wookiee doesn't show)
    MemoryCharacterStore store;
    const auto bob = store.create_character({0, "Bob", {0, 0, 0}, 0, "human", "male"});
    ensure_starter_kit(store, bob.id);
    const auto bob_items = store.list_items(bob.id);
    const auto bob_los = store.list_loadouts(bob.id);
    // 2,000 standard rounds in the Std Ammo slot (bug report 189: needed again).
    CHECK(bob_items.size() == 9 && bob_los.size() == 1);
    CHECK(!bob_los.empty() && bob_los[0].gear_ids.count("ammo_standard") == 1 &&
          bob_los[0].gear_ids.count("chest") == 1 && bob_los[0].gear_ids.count("leggings") == 1 &&
          bob_los[0].gear_ids.count("boots") == 1 && bob_los[0].appearance_ids.empty());
    {
        const auto ammo = std::find_if(bob_items.begin(), bob_items.end(),
                                       [](const ItemInstance& i) { return i.def_id == standard_ammo_item; });
        CHECK(ammo != bob_items.end() && ammo->quantity == starting_standard_ammo && !bob_los.empty() &&
              bob_los[0].gear_ids.at("ammo_standard") == ammo->id);
        // ...and the one-time grant for older characters never adds to it.
        CHECK(store.get_extra(bob.id, standard_ammo_grant_key) == "1");
        CHECK(!ensure_standard_ammo_grant(store, bob.id));
        CHECK(store.list_items(bob.id).size() == 9);
    }
    const auto bob_after = *store.find(bob.id);
    CHECK(bob_after.credits == 500 && bob_after.faction_points == 100);
    // A character made before bug report 189 (no flag): 2,000 rounds once,
    // onto their old plain stack as far as it holds (9,999), the rest a new
    // stack, in every loadout slot with an empty Std Ammo slot; a loadout
    // holding special cells keeps them. Never again.
    {
        const auto old = store.create_character({0, "Oldtimer", {0, 0, 0}, 0, "human", "male"});
        const ItemInstance rifle = store.grant_item({0, old.id, "wp_rifle_e11", ItemGrade::standard, "", "{}"});
        const ItemInstance burning = store.grant_item({0, old.id, "ammo_tibanna_burning", ItemGrade::standard, "", "{}", 300});
        const ItemInstance stack = store.grant_item({0, old.id, std::string(standard_ammo_item), ItemGrade::standard, "", "{}", 9000});
        CharacterLoadout plain_lo{.slot_index = 0, .name = "Plain", .primary_id = rifle.id};
        CharacterLoadout hot_lo{.slot_index = 1, .name = "Hot", .primary_id = rifle.id};
        hot_lo.gear_ids["ammo_standard"] = burning.id;
        store.save_loadout(old.id, plain_lo);
        store.save_loadout(old.id, hot_lo);
        ensure_starter_kit(store, old.id);  // (has items: no kit, and no flag from it)
        CHECK(store.get_extra(old.id, standard_ammo_grant_key).empty());
        CHECK(ensure_standard_ammo_grant(store, old.id));
        const auto items = store.list_items(old.id);
        int plain_rounds = 0, plain_stacks = 0;
        for (const ItemInstance& i : items) {
            if (i.def_id != standard_ammo_item) continue;
            plain_rounds += i.quantity;
            ++plain_stacks;
            if (i.id == stack.id) CHECK(i.quantity == max_standard_ammo);
        }
        CHECK(plain_rounds == 9000 + starting_standard_ammo && plain_stacks == 2);
        const auto slots = loadout_slots(store, old.id);
        CHECK(slots.size() == size_t(max_character_loadouts));
        for (const CharacterLoadout& lo : slots) {
            const auto git = lo.gear_ids.find("ammo_standard");
            CHECK(git != lo.gear_ids.end());
            if (git != lo.gear_ids.end()) CHECK(git->second == (lo.slot_index == 1 ? burning.id : stack.id));
        }
        CHECK(!ensure_standard_ammo_grant(store, old.id));  // (once)
        CHECK(store.list_items(old.id).size() == items.size());
    }
    // A Wookiee starts in its own clothes: no jacket or boots its body hides.
    const auto chewie = store.create_character({0, "Chewie", {0, 0, 0}, 0, "wookiee", "male"});
    ensure_starter_kit(store, chewie.id);
    const auto chewie_items = store.list_items(chewie.id);
    const auto chewie_los = store.list_loadouts(chewie.id);
    CHECK(chewie_items.size() == 7 && chewie_los.size() == 1);  // (its rounds too, bug report 189)
    const auto worn_def = [&](const std::string& slot) {
        const uint64_t id =
            chewie_los.empty() || !chewie_los[0].gear_ids.contains(slot) ? 0 : chewie_los[0].gear_ids.at(slot);
        for (const ItemInstance& i : chewie_items) {
            if (i.id == id) return i.def_id;
        }
        return std::string();
    };
    CHECK(worn_def("chest") == "cloth_shirt_wke_s01" && worn_def("leggings") == "cloth_skirt_wke_s01" &&
          worn_def("boots").empty());

    // Reward calculation: always Gear-Matters rules (+15% FP & Credits). Its
    // experience is in u (docs/XP_BALANCE.md, Weapons): 10 a win, 7 a draw, 4
    // a loss and 4 a capture; its kills pay in the match, 3 u each.
    const BattleReward gear_win = compute_battle_reward(true, false, 4, 2);
    CHECK(gear_win.xp == 0 && gear_win.units == 18 && gear_win.faction_points == 218 && gear_win.credits == 391);
    // Leaving early keeps the kills' and captures' share, not the outcome's.
    const BattleReward left = compute_left_battle_reward(4, 2);
    CHECK(left.units == 8 && left.faction_points == 103 && left.credits == 161);
    CHECK(compute_battle_reward(false, true, 0, 0).units == 7 && compute_battle_reward(false, false, 0, 1).units == 8);
    static_assert(max_character_loadouts == 5);

    // Worn models: appearance overrides armor visually; a Wookiee's chest armor doesn't show
    const std::filesystem::path worn_ini = std::filesystem::temp_directory_path() / "swbfo_worn_test_catalog.ini";
    {
        std::ofstream out(worn_ini);
        out << "[item]\nId = armor_stormtrooper_chest\nKind = armor\nSlot = chest\nModel = armor/stormtrooper/chest_{g}.gltf\n"
            << "[item]\nId = cloth_jacket_rebel\nKind = clothing\nSlot = chest\nModel = clothing/jacket_rebel_{g}.gltf\n"
            << "[item]\nId = speeder_test\nKind = vehicle\nVehicle = swg_speeder_bike\nSlot = mount\nModel = swg_vehicles/speeder/speeder.gltf\n"
            << "[item]\nId = helm\nKind = armor\nSlot = helmet\nModel = armor/h_{g}.gltf\n"
            << "[item]\nId = suit\nKind = bodysuit\nModel = characters/suit/suit.gltf\n"
            << "[item]\nId = painted_suit\nKind = bodysuit\nModel = characters/droid/droid.gltf\n"
            << "Paint = neutral: index_texture_1=3, index_color_1=7\n"
            << "[item]\nId = wke_shirt\nKind = clothing\nSlot = chest\nSpecies = wookiee\nModel = clothing/wke_{g}.gltf\n";
    }
    ItemCatalog worn_cat;
    worn_cat.load(worn_ini);
    std::filesystem::remove(worn_ini);
    std::vector<ItemInstance> winv{{1, 1, "armor_stormtrooper_chest", ItemGrade::standard, "", "{}"},
                                   {2, 1, "cloth_jacket_rebel", ItemGrade::standard, "", "{}"},
                                   {3, 1, "speeder_test", ItemGrade::standard, "", "{}"},
                                   {4, 1, "helm", ItemGrade::standard, "", "{}"},
                                   {5, 1, "suit", ItemGrade::standard, "", "{}"},
                                   {6, 1, "wke_shirt", ItemGrade::standard, "", "{}"},
                                   {7, 1, "painted_suit", ItemGrade::standard, "", "{}"},
                                   {8, 1, "painted_suit", ItemGrade::standard, "", R"({"dye":"index_color_1=2"})"}};
    CharacterLoadout wcl;
    wcl.gear_ids["chest"] = 1;
    wcl.gear_ids["mount"] = 3;  // a mount isn't worn: it's summoned
    CHECK(resolve_worn_models(worn_cat, wcl, winv, Species::human, Gender::female) == "armor/stormtrooper/chest_f.gltf");
    CHECK(resolve_worn_models(worn_cat, wcl, winv, Species::wookiee, Gender::male).empty());
    {
        // Clothing cut for a Wookiee shows on one, where the rest doesn't.
        CharacterLoadout own = wcl;
        own.gear_ids["chest"] = 6;
        CHECK(resolve_worn_models(worn_cat, own, winv, Species::wookiee, Gender::female) == "clothing/wke_f.gltf");
        CHECK(resolve_worn_models(worn_cat, own, winv, Species::ithorian, Gender::female).empty());
    }
    wcl.appearance_ids["chest"] = 2;
    CHECK(resolve_worn_models(worn_cat, wcl, winv, Species::human, Gender::male) == "clothing/jacket_rebel_m.gltf");
    wcl.appearance_ids["boots"] = 4;  // only where it fits
    wcl.appearance_ids["helmet"] = 4;
    CHECK(resolve_worn_models(worn_cat, wcl, winv, Species::human, Gender::male) ==
          "clothing/jacket_rebel_m.gltf,armor/h_m.gltf");
    // A bodysuit is a look only: in the gear it's nothing; in the override
    // it shows in place of everything.
    CHECK(worn_cat.find("suit")->slot == "full_body");
    CharacterLoadout scl;
    scl.gear_ids = {{"chest", 1}, {"full_body", 5}};
    CHECK(resolve_worn_models(worn_cat, scl, winv, Species::human, Gender::male) == "armor/stormtrooper/chest_m.gltf");
    scl.appearance_ids = {{"helmet", 4}, {"full_body", 5}};
    CHECK(resolve_worn_models(worn_cat, scl, winv, Species::human, Gender::male) == "override:characters/suit/suit.gltf");
    // A painted one (a Galaxies body's scheme) carries its paint, then its dye.
    scl.appearance_ids["full_body"] = 7;
    CHECK(resolve_worn_models(worn_cat, scl, winv, Species::human, Gender::male) ==
          "override:characters/droid/droid.gltf?index_texture_1=3&index_color_1=7");
    scl.appearance_ids["full_body"] = 8;
    CHECK(resolve_worn_models(worn_cat, scl, winv, Species::human, Gender::male) ==
          "override:characters/droid/droid.gltf?index_texture_1=3&index_color_1=7&index_color_1=2");
    // A slot hidden in the override (bug report 318) shows nothing: not the
    // gear's piece, nor the override's (hiding wins; the item stays in it).
    {
        CharacterLoadout hidden = wcl;  // (gear chest 1; override chest 2, helmet 4)
        hidden.appearance_hidden = {"helmet"};
        CHECK(resolve_worn_models(worn_cat, hidden, winv, Species::human, Gender::male) == "clothing/jacket_rebel_m.gltf");
        CHECK(hidden.appearance_ids.at("helmet") == 4);
        hidden.appearance_hidden.insert("chest");
        CHECK(resolve_worn_models(worn_cat, hidden, winv, Species::human, Gender::male).empty());
        hidden.appearance_ids.erase("chest");  // (the gear's own chest, hidden all the same)
        CHECK(resolve_worn_models(worn_cat, hidden, winv, Species::human, Gender::male).empty());
        // A hidden bodysuit: none, and the pieces show as without one.
        CharacterLoadout suited = scl;  // (gear chest 1; override helmet 4, bodysuit 8)
        suited.appearance_hidden = {"full_body"};
        CHECK(resolve_worn_models(worn_cat, suited, winv, Species::human, Gender::male) ==
              "armor/stormtrooper/chest_m.gltf,armor/h_m.gltf");
        suited.appearance_hidden.insert("chest");
        CHECK(resolve_worn_models(worn_cat, suited, winv, Species::human, Gender::male) == "armor/h_m.gltf");
        suited.appearance_hidden = {"helmet"};  // (a bodysuit not hidden still shows alone)
        CHECK(resolve_worn_models(worn_cat, suited, winv, Species::human, Gender::male).starts_with("override:"));
    }

    // A jetpack in the tactical slot takes the back: the back slot's piece,
    // gear's or the override's, isn't shown, and a jetpack's Back prop (the
    // Mandalorian jetpack's model) is, last; any other tactical leaves it.
    {
        const std::filesystem::path ini = std::filesystem::temp_directory_path() / "swbfo_worn_jetpack_catalog.ini";
        {
            std::ofstream out(ini);
            out << "[item]\nId = pack\nKind = clothing\nSlot = back\nModel = clothing/pack_{g}.gltf\n"
                << "[item]\nId = pack2\nKind = clothing\nSlot = back\nModel = clothing/pack2_{g}.gltf\n"
                << "[item]\nId = shirt\nKind = clothing\nSlot = chest\nModel = clothing/shirt_{g}.gltf\n"
                << "[item]\nId = trooper_pack\nKind = weapon\nArchetype = gadget\nGadget = jetpack\nModel = none\n"
                << "[item]\nId = mando_pack\nKind = weapon\nArchetype = gadget\nGadget = hero_jetpack\n"
                << "Back = jetpack_mandalorian\nModel = none\n"
                << "[item]\nId = cutter\nKind = weapon\nArchetype = gadget\nGadget = repair\nModel = none\n";
        }
        ItemCatalog cat;
        cat.load(ini);
        std::filesystem::remove(ini);
        CHECK(is_jetpack(*cat.find("trooper_pack")) && is_jetpack(*cat.find("mando_pack")) &&
              !is_jetpack(*cat.find("cutter")) && !is_jetpack(*cat.find("pack")));
        CHECK(cat.find("mando_pack")->back_prop == "jetpack_mandalorian" && cat.find("trooper_pack")->back_prop.empty());
        const std::vector<ItemInstance> inv{{1, 1, "pack", ItemGrade::standard, "", "{}"},
                                            {2, 1, "pack2", ItemGrade::standard, "", "{}"},
                                            {3, 1, "shirt", ItemGrade::standard, "", "{}"},
                                            {4, 1, "trooper_pack", ItemGrade::standard, "", "{}"},
                                            {5, 1, "mando_pack", ItemGrade::standard, "", "{}"},
                                            {6, 1, "cutter", ItemGrade::standard, "", "{}"}};
        CharacterLoadout cl;
        cl.gear_ids = {{"chest", 3}, {"back", 1}};
        cl.secondary_id = 6;  // a fusion cutter: the backpack shows
        CHECK(resolve_worn_models(cat, cl, inv, Species::human, Gender::male) ==
              "clothing/pack_m.gltf,clothing/shirt_m.gltf");
        cl.secondary_id = 4;  // the jet trooper's: no backpack, and no model of its own
        CHECK(resolve_worn_models(cat, cl, inv, Species::human, Gender::male) == "clothing/shirt_m.gltf");
        cl.appearance_ids["back"] = 2;  // nor the override's
        cl.secondary_id = 5;  // the Mandalorian's model instead
        CHECK(resolve_worn_models(cat, cl, inv, Species::human, Gender::female) ==
              "clothing/shirt_f.gltf,prop:jetpack_mandalorian");
        CharacterLoadout bare;
        bare.secondary_id = 5;
        CHECK(resolve_worn_models(cat, bare, inv, Species::human, Gender::male) == "prop:jetpack_mandalorian");
        // Back is a jetpack's.
        {
            std::ofstream out(ini);
            out << "[item]\nId = cutter\nKind = weapon\nArchetype = gadget\nGadget = repair\nBack = x\nModel = none\n";
        }
        bool refused = false;
        try {
            ItemCatalog bad;
            bad.load(ini);
        } catch (const std::exception&) {
            refused = true;
        }
        std::filesystem::remove(ini);
        CHECK(refused);
    }

    // Reputation standing helpers + opposing faction calculation
    CHECK(normalize_faction("CIS") == "separatists" && normalize_faction("Imperial") == "empire");
    CHECK(opposing_faction("rebellion") == "empire" && opposing_faction("republic") == "separatists");
    CHECK(reputation_tier(-3500) == RepTier::hated && reputation_tier(-100) == RepTier::unfriendly);
    CHECK(reputation_tier(0) == RepTier::neutral && reputation_tier(3000) == RepTier::friendly);
    CHECK(reputation_tier(9000) == RepTier::honored && reputation_tier(21000) == RepTier::revered);
    CHECK(reputation_tier(42000) == RepTier::exalted);

    // Unified ammo: caps (9,999 standard / 99 heavy) and horizontal sidegrades
    const std::filesystem::path ammo_ini = std::filesystem::temp_directory_path() / "swbfo_ammo_test_catalog.ini";
    {
        std::ofstream out(ammo_ini);
        out << "[item]\nId = r1\nKind = weapon\nArchetype = rifle_auto\nSlot = primary\n"
            << "[item]\nId = h1\nKind = weapon\nArchetype = heavy_launcher\nSlot = primary\n"
            << "[item]\nId = wb\nKind = weapon\nArchetype = rifle_auto\nSlot = primary\nBoltColor = blue\n"
            << "[item]\nId = a_burn\nKind = ammo\nAmmoClass = standard\nAmmoBatch = 100\n"
            << "DamageMult = 1.15\nRateMult = 0.87\nDamageType = laser\nBoltColor = red\n"
            << "OnHit = burn\n"
            << "[item]\nId = a_hvy\nKind = ammo\nAmmoClass = heavy\nAmmoBatch = 12\n"
            << "[item]\nId = a_std\nKind = ammo\nAmmoClass = standard\nAmmoBatch = 100\n"
            << "[hit_effect]\nId = burn\nName = Burning\nChance = 0.5\nDuration = 3\nDamagePerSecond = 12\n"
            << "DamageType = laser\nModifier = run_speed * 0.9\n"
            << "[item]\nId = r2\nKind = weapon\nArchetype = rifle_auto\nSlot = primary\nVelocityMult = 2\n"
            << "HeadshotMult = 1.5\nCritChance = 0.1\nCritMult = 2.5\nVehicleMult = 0.5\nShieldMult = 1.5\n"
            << "SwapMult = 0.5\nRecoil = 0.8\nAimSpeedMult = 1.25\n";
    }
    ItemCatalog ammo_cat;
    ammo_cat.load(ammo_ini);
    std::filesystem::remove(ammo_ini);
    std::vector<ItemInstance> ainv{
        {1, 1, "r1", ItemGrade::standard, "", "{}", 1},
        {2, 1, "a_burn", ItemGrade::standard, "", "{}", 25000},
        {3, 1, "h1", ItemGrade::standard, "", "{}", 1},
        {4, 1, "a_hvy", ItemGrade::standard, "", "{}", 250},
        {5, 1, "a_std", ItemGrade::standard, "", "{}", 3},
    };
    CharacterLoadout acl;
    acl.primary_id = 1;
    acl.gear_ids["ammo_standard"] = 2;
    const Loadout std_lo = ammo_cat.build_loadout(acl, ainv, Species::human);
    // (A stack bigger than the standard, from before ammo savings replaced
    // carrying more, is carried as it is up to max_old_ammo_stack: never
    // cut back.)
    CHECK(std_lo.unified_standard_ammo == int(max_standard_ammo * max_old_ammo_stack));
    // ...but on join such a stack is split (the owner, 2026-12-28, report 343:
    // "10998 / 9999 rounds", grown under Corellian Munitions' old +10%): cut
    // to the cap, the rest new stacks of at most the cap, no round lost; the
    // loadout keeps the first. A stack at or under its cap is left alone.
    {
        const auto vet = store.create_character({0, "Overstacked", {0, 0, 0}, 0, "human", "male"});
        const ItemInstance big = store.grant_item({0, vet.id, "a_std", ItemGrade::standard, "", "{}", 10998});
        const ItemInstance huge = store.grant_item({0, vet.id, "a_burn", ItemGrade::fine, "", "{}", 25000});
        const ItemInstance hvy = store.grant_item({0, vet.id, "a_hvy", ItemGrade::standard, "", "{}", 150});
        const ItemInstance full = store.grant_item({0, vet.id, "a_std", ItemGrade::standard, "", "{}", 9999});
        const ItemInstance rifle = store.grant_item({0, vet.id, "r1", ItemGrade::standard, "", "{}"});
        CharacterLoadout lo{.slot_index = 0, .name = "Vet", .primary_id = rifle.id};
        lo.gear_ids["ammo_standard"] = big.id;
        store.save_loadout(vet.id, lo);
        CHECK(split_oversized_ammo_stacks(store, vet.id, ammo_cat) == 3);
        std::map<std::string, int> rounds;
        std::map<std::string, int> stacks;
        for (const ItemInstance& i : store.list_items(vet.id)) {
            if (i.def_id.starts_with("a_")) {
                rounds[i.def_id] += i.quantity;
                ++stacks[i.def_id];
                CHECK(i.quantity >= 1 && i.quantity <= max_ammo_for(ammo_cat.find(i.def_id)->ammo_class));
                if (i.def_id == "a_burn") CHECK(i.grade == ItemGrade::fine);  // (the same grade)
            }
            if (i.id == big.id || i.id == full.id) CHECK(i.quantity == max_standard_ammo);
            if (i.id == huge.id) CHECK(i.quantity == max_standard_ammo);
            if (i.id == hvy.id) CHECK(i.quantity == max_heavy_ammo);
        }
        CHECK(rounds["a_std"] == 10998 + 9999 && stacks["a_std"] == 3);   // 9999, 999 and the full 9999
        CHECK(rounds["a_burn"] == 25000 && stacks["a_burn"] == 3);        // 9999, 9999, 5002
        CHECK(rounds["a_hvy"] == 150 && stacks["a_hvy"] == 2);            // 99, 51
        const auto los = store.list_loadouts(vet.id);
        CHECK(los.size() == 1 && los[0].gear_ids.at("ammo_standard") == big.id);
        CHECK(split_oversized_ammo_stacks(store, vet.id, ammo_cat) == 0);  // (nothing left over its cap)
    }
    CHECK(std_lo.weapons[primary_slot] && std_lo.weapons[primary_slot]->ammo_class == AmmoClass::standard);
    CHECK(std::abs(std_lo.weapons[primary_slot]->damage - WeaponDef{}.damage * 1.15) < 1e-6);
    // The ammo's effect is the gun's firing it.
    CHECK(ammo_cat.hit_effect("burn") != nullptr && ammo_cat.hit_effects().size() == 1);
    const auto& burn = std_lo.weapons[primary_slot]->hit_effect;
    CHECK(burn && burn->id == "burn" && burn->name == "Burning" && burn->chance == 0.5 && burn->duration == 3 &&
          burn->damage_per_second == 12 && burn->damage_type == DamageType::laser && burn->modifiers.size() == 1);
    // Without the ammo, none.
    CharacterLoadout bare;
    bare.primary_id = 1;
    CHECK(!ammo_cat.build_loadout(bare, ainv, Species::human).weapons[primary_slot]->hit_effect);
    // An empty primary or sidearm slot: fists, nothing in the hands; a real
    // weapon is held over them.
    {
        const Loadout fists = ammo_cat.build_loadout(CharacterLoadout{}, ainv, Species::human);
        CHECK(fists.weapons[primary_slot] && fists.weapons[sidearm_slot] && is_unarmed(*fists.weapons[sidearm_slot]));
        CHECK(fists.weapons[primary_slot]->projectile == Projectile::melee);
        CHECK(fists.weapons[primary_slot]->model == "none");
        CHECK(fists.weapons[primary_slot]->archetype == "melee");
        CHECK(preferred_hand_slot(fists) == primary_slot);
        const Loadout rifle = ammo_cat.build_loadout(bare, ainv, Species::human);
        CHECK(!is_unarmed(*rifle.weapons[primary_slot]) && is_unarmed(*rifle.weapons[sidearm_slot]));
        CHECK(preferred_hand_slot(rifle) == primary_slot);
        Loadout pistol = fists;
        pistol.weapons[sidearm_slot] = ammo_cat.resolve_weapon(*ammo_cat.find("r1"));
        CHECK(preferred_hand_slot(pistol) == sidearm_slot);
    }

    // A weapon's handling keys, over the archetype's.
    const WeaponDef base = ammo_cat.resolve_weapon(*ammo_cat.find("r1"));
    const WeaponDef tuned = ammo_cat.resolve_weapon(*ammo_cat.find("r2"));
    // A BoltColor weapon's muzzle flash and lights are its bolt's colour, not its archetype's red (bug report 142).
    {
        const WeaponDef blue = ammo_cat.resolve_weapon(*ammo_cat.find("wb"));
        CHECK(blue.bolt_texture == "com_sfx_laser_blue");
        CHECK(blue.flash_color[2] > blue.flash_color[0] && blue.flash_color[2] > 0.99);
        CHECK(blue.flash_light_color[2] > blue.flash_light_color[0]);
        CHECK(blue.light_color[2] > blue.light_color[0]);
        CHECK(base.flash_color[0] > base.flash_color[2]);
    }
    CHECK(std::abs(tuned.bolt_speed - base.bolt_speed * 2) < 1e-6);
    CHECK(std::abs(tuned.bolt_speed * tuned.bolt_life - base.bolt_speed * base.bolt_life) < 1e-6);  // as far
    CHECK(std::abs(tuned.headshot_multiplier - base.headshot_multiplier * 1.5) < 1e-6);
    CHECK(std::abs(tuned.crit_chance - 0.1) < 1e-9 && std::abs(tuned.crit_multiplier - 2.5) < 1e-9);
    CHECK(std::abs(tuned.vehicle_factor - base.vehicle_factor * 0.5) < 1e-6);
    CHECK(std::abs(tuned.shield_factor - 1.5) < 1e-9 && std::abs(tuned.swap_time - base.swap_time * 0.5) < 1e-9);
    CHECK(std::abs(tuned.recoil - 0.8) < 1e-9 && std::abs(tuned.aim_speed - 1.25) < 1e-9);
    CHECK(base.recoil == 0 && base.aim_speed == 1 && !base.hit_effect);

    // An OnHit naming no [hit_effect] is an error.
    {
        std::ofstream out(ammo_ini);
        out << "[item]\nId = a_bad\nKind = ammo\nOnHit = nothing\n";
    }
    bool threw = false;
    try {
        ItemCatalog bad;
        bad.load(ammo_ini);
    } catch (const std::exception&) {
        threw = true;
    }
    std::filesystem::remove(ammo_ini);
    CHECK(threw);

    CharacterLoadout hcl;
    hcl.primary_id = 3;
    hcl.gear_ids["ammo_heavy"] = 4;
    const Loadout hvy_lo = ammo_cat.build_loadout(hcl, ainv, Species::human);
    // Plain warheads aren't counted: the launcher carries its own load (-1).
    CHECK(ammo_cat.find("a_hvy") && is_generic_ammo(*ammo_cat.find("a_hvy")));
    CHECK(!is_generic_ammo(*ammo_cat.find("a_burn")));
    CHECK(!is_counted_ammo(*ammo_cat.find("a_hvy")) && is_counted_ammo(*ammo_cat.find("a_burn")));
    CHECK(hvy_lo.unified_heavy_ammo == -1 && hvy_lo.unified_standard_ammo == -1);
    CHECK(hvy_lo.weapons[primary_slot] && hvy_lo.weapons[primary_slot]->ammo_class == AmmoClass::heavy);
    CHECK(ammo_cat.build_loadout(bare, ainv, Species::human).unified_standard_ammo == -1);
    // Bug report 189: plain standard rounds are counted again (the stack's
    // 3), a gun firing them unchanged; a player's empty Std Ammo slot is none
    // at all (require_standard_ammo), a bot's (never through it) unlimited.
    {
        CHECK(ammo_cat.find("a_std") && is_generic_ammo(*ammo_cat.find("a_std")) &&
              is_counted_ammo(*ammo_cat.find("a_std")));
        const double base_rifle_damage = ammo_cat.build_loadout(bare, ainv, Species::human).weapons[primary_slot]->damage;
        CharacterLoadout scl = bare;
        scl.gear_ids["ammo_standard"] = 5;
        Loadout plain = ammo_cat.build_loadout(scl, ainv, Species::human);
        CHECK(plain.unified_standard_ammo == 3);
        CHECK(std::abs(plain.weapons[primary_slot]->damage - base_rifle_damage) < 1e-6 &&
              !plain.weapons[primary_slot]->hit_effect);
        Loadout empty = ammo_cat.build_loadout(bare, ainv, Species::human);
        require_standard_ammo(empty);
        CHECK(empty.unified_standard_ammo == 0);
        require_standard_ammo(plain);  // (has some: left be)
        CHECK(plain.unified_standard_ammo == 3);
        Loadout launcher = hvy_lo;
        require_standard_ammo(launcher);  // (a launcher's heavy load isn't touched)
        CHECK(launcher.unified_heavy_ammo == -1);
        unlimited_world_ammo(empty);  // (counted: out in the world too)
        CHECK(empty.unified_standard_ammo == 0 && empty.weapons[primary_slot]->ammo == plain.weapons[primary_slot]->ammo);

        // Firing spends Standard Tibanna Cells first, then falls back to
        // infinite backup power (backup_ammo = true) once empty.
        const auto shots_from = [&](const Loadout& lo) {
            MoveState gun;
            reset_loadout(gun, lo, CharacterStats{});
            MoveInput pull;
            pull.weapon = primary_slot;
            pull.buttons = uint8_t(MoveInput::fire | MoveInput::reload);
            int normal_pellets = 0;
            int backup_pellets = 0;
            for (int i = 0; i < 1800; ++i) {  // (a minute: past any heat or reload)
                pull.sequence = uint32_t(i);
                if (const auto shot = simulate_weapons(gun, pull, lo, 1.0 / 30.0)) {
                    if (shot->backup_ammo) backup_pellets += int(shot->directions.size());
                    else normal_pellets += int(shot->directions.size());
                }
            }
            return std::tuple{normal_pellets, backup_pellets, remaining_unified_ammo(gun.combat, lo, AmmoClass::standard)};
        };
        const auto [fired_norm, fired_bkp, left] = shots_from(plain);
        CHECK(fired_norm == 3 && fired_bkp > 0 && left == 0);
        const auto [empty_norm, empty_bkp, left_empty] = shots_from(empty);
        CHECK(empty_norm == 0 && empty_bkp > 0 && left_empty == 0);
        Loadout bots = ammo_cat.build_loadout(bare, ainv, Species::human);  // (-1: as before)
        unlimited_world_ammo(bots);
        const auto [bot_norm, bot_bkp, bot_left] = shots_from(bots);
        CHECK(bot_norm > 3 && bot_bkp == 0 && bot_left == -1);

        // A battle's free rounds: the pool set, an effect gun back to plain
        // (its stack is gone); nothing for a loadout that doesn't count them.
        Loadout spent = std_lo;
        spent.plain_weapons = ammo_cat.build_loadout(bare, ainv, Species::human).weapons;
        spent.unified_standard_ammo = 0;
        CHECK(issue_free_standard_ammo(spent, free_battle_standard_ammo));
        CHECK(spent.unified_standard_ammo == 99 && !spent.weapons[primary_slot]->hit_effect &&
              std::abs(spent.weapons[primary_slot]->damage - base_rifle_damage) < 1e-6);
        MoveState respawned;
        reset_loadout(respawned, spent, CharacterStats{});
        CHECK(remaining_unified_ammo(respawned.combat, spent, AmmoClass::standard) == 99);
        Loadout uncounted = hvy_lo;
        CHECK(!issue_free_standard_ammo(uncounted, free_battle_standard_ammo) && uncounted.unified_standard_ammo == -1);
    }
    // Out in the world those guns never run dry; a match keeps their load.
    {
        Loadout world = hvy_lo;
        const int match_load = hvy_lo.weapons[primary_slot]->ammo;
        unlimited_world_ammo(world);
        CHECK(match_load > 0 && world.weapons[primary_slot]->ammo == 0);
        Loadout counted = std_lo;  // an effect ammo's stack is still spent
        const int counted_load = counted.weapons[primary_slot]->ammo;
        unlimited_world_ammo(counted);
        CHECK(counted.weapons[primary_slot]->ammo == counted_load);
    }
    // In a match, an effect stack run dry: from the next respawn its guns are
    // the plain ones, with their own load, and the stack counts as spent.
    {
        Loadout match = std_lo;
        match.plain_weapons = ammo_cat.build_loadout(bare, ainv, Species::human).weapons;
        CHECK(fall_back_to_plain_ammo(match, AmmoClass::standard));
        CHECK(!fall_back_to_plain_ammo(match, AmmoClass::standard));  // (once)
        CHECK(match.unified_standard_ammo == -1 && match.ammo_spent[size_t(AmmoClass::standard)]);
        CHECK(!match.weapons[primary_slot]->hit_effect &&
              std::abs(match.weapons[primary_slot]->damage - WeaponDef{}.damage) < 1e-6);
        MoveState fresh;
        reset_loadout(fresh, match, CharacterStats{});
        CHECK(remaining_unified_ammo(fresh.combat, match, AmmoClass::standard) == 0);  // what's reported
        CHECK(fresh.combat.weapons[primary_slot].rounds == match.weapons[primary_slot]->rounds_per_clip);
        CHECK(!fall_back_to_plain_ammo(match, AmmoClass::heavy));  // (no heavy effect ammo)
    }

    // The sidegrade budget: the archetype scores 1; trading damage for rate
    // of fire breaks even; every weapon and ammo in the real catalog is within
    // tolerance of its budget (a species weapon's is bigger).
    {
        ItemDef plain;
        CHECK(near(sidegrade_score(plain), 1.0));
        ItemDef trade;
        trade.damage_mult = 1.25;
        trade.rate_mult = 0.8;
        CHECK(near(sidegrade_score(trade), 1.0));
        trade.modifiers = {{Stat::run_speed, 0, 0.9}};
        CHECK(sidegrade_score(trade) < 0.9);
        trade.species = {Species::wookiee};
        CHECK(near(sidegrade_budget(trade), 1.0 + species_weapon_bonus));
        CHECK(species_can_use(trade, Species::wookiee) && !species_can_use(trade, Species::human) &&
              species_can_use(plain, Species::human));

        std::filesystem::path root = std::filesystem::current_path();
        while (!root.empty() && !std::filesystem::exists(root / "game" / "items" / "swg_catalog.ini") &&
               root.parent_path() != root) {
            root = root.parent_path();
        }
        ItemCatalog real;
        real.load(root / "game" / "items" / "swg_catalog.ini");
        // Bug report 189: Standard Tibanna Cells are plain, counted, a basic
        // (gear vendors sell them), and the Bazaar's General Store offers them
        // 100 at a time for their price.
        {
            const ItemDef* cells = real.find(standard_ammo_item);
            CHECK(cells != nullptr && is_generic_ammo(*cells) && is_counted_ammo(*cells) && cells->basic &&
                  cells->ammo_class == AmmoClass::standard && cells->ammo_batch == 100 && cells->cost_credits == 25 &&
                  gear_vendor_sells(*cells));
            const auto stocked = general_store_listings(real);
            const auto it = std::find_if(stocked.begin(), stocked.end(),
                                         [](const BazaarListing& l) { return l.item.def_id == standard_ammo_item; });
            CHECK(it != stocked.end() && it->price == 25 && it->item.quantity == 100 &&
                  it->id >= general_store_listing_base);
        }
        for (const ItemDef& def : real.all()) {
            if (def.kind != ItemKind::weapon && def.kind != ItemKind::ammo) continue;
            if (def.battlefront) continue;  // (Battlefront II's own, as it balanced them)
            const double score = sidegrade_score(def);
            const bool ok = std::abs(score - sidegrade_budget(def)) <= sidegrade_tolerance;
            std::printf("%-28s %-15s %.3f / %.2f%s\n", def.id.c_str(), weapon_archetype_info(def.archetype).id.c_str(),
                        score, sidegrade_budget(def), ok ? "" : "  OVER/UNDER");
            CHECK(ok);
        }

        // Every species' starter clothes are in the catalog: clothing it may
        // wear, in the order the kit puts on (chest, leggings, boots); a
        // Wookiee's and an Ithorian's their own, which their bodies show.
        const std::array<std::string_view, 3> kit_slots{"chest", "leggings", "boots"};
        for (size_t si = 0; si < species_count; ++si) {
            const Species sp = Species(si);
            const std::vector<std::string_view> clothes = starter_clothes(sp);
            CHECK(clothes.size() == 2 || clothes.size() == 3);
            for (size_t i = 0; i < clothes.size(); ++i) {
                const ItemDef* def = real.find(clothes[i]);
                CHECK(def != nullptr && def->kind == ItemKind::clothing && species_can_use(*def, sp) &&
                      def->slot == kit_slots[i] && def->cost_credits > 0);
                if (sp == Species::wookiee || sp == Species::ithorian) {
                    CHECK(def != nullptr && def->species == std::vector{sp});
                }
            }
        }
        CHECK(plain_clothes(real, Species::wookiee, Gender::female) ==
              "clothing/wke_shirt_s01_f.gltf,clothing/wke_skirt_s01_f.gltf");
        CHECK(plain_clothes(real, Species::trandoshan, Gender::male) ==
              "clothing/shirt_tunic_m.gltf,clothing/pants_cargo_m.gltf");  // (its boots don't show)

        // Battlefront II's weapons (docs/WEAPONS.md): every gadget is one of
        // Battlefront's, and with the imported classes at hand (an install's
        // export: not in the repo), every item on one finds it.
        for (const ItemDef& def : real.all()) {
            if (def.kind == ItemKind::weapon && def.archetype == WeaponArchetype::gadget) {
                CHECK(!gadget_weapon(def.gadget).name.empty());
            }
        }
        if (const auto bf2_items = root / "game" / "imported_assets" / "items"; std::filesystem::exists(bf2_items)) {
            // Battlefront II is the center of balance: an archetype's own
            // numbers (what it fires without the import) are the Battlefront
            // weapon it names, exactly.
            for (int a = 0; a <= int(WeaponArchetype::gadget); ++a) {
                const WeaponArchetypeInfo& info = weapon_archetype_info(WeaponArchetype(a));
                if (info.bf2_weapon_base.empty()) continue;
                const auto path = bf2_items / (info.bf2_weapon_base + ".ini");
                if (!std::filesystem::exists(path)) {
                    std::printf("%s: no imported %s\n", info.id.c_str(), info.bf2_weapon_base.c_str());
                    CHECK(false);
                    continue;
                }
                const WeaponDef real = load_weapon(path);
                const WeaponDef own = default_archetype_weapon(info.archetype);
                const auto same = [&](const char* field, double a, double b) {
                    if (std::abs(a - b) > 1e-6 * std::max(1.0, std::abs(b))) {
                        std::printf("%s %s: %g, %s has %g\n", info.id.c_str(), field, a, info.bf2_weapon_base.c_str(), b);
                        CHECK(false);
                    }
                };
#define SAME(f) same(#f, double(own.f), double(real.f))
                SAME(projectile); SAME(ammo); SAME(shot_delay); SAME(rounds_per_clip); SAME(reload_time);
                SAME(heat_per_shot); SAME(heat_recover_rate); SAME(heat_threshold); SAME(yaw_spread);
                SAME(pitch_spread); SAME(spread_per_shot); SAME(spread_recover_rate); SAME(spread_limit);
                SAME(shots_per_salvo); SAME(salvo_count); SAME(salvo_delay); SAME(max_pressed_time); SAME(zoom_min);
                SAME(zoom_max); SAME(damage); SAME(vehicle_factor); SAME(explosion_vehicle_factor); SAME(bolt_speed);
                SAME(bolt_gravity); SAME(bolt_life); SAME(damage_transition_delay); SAME(damage_transition_period);
                SAME(damage_final); SAME(bolt_acceleration); SAME(rebound); SAME(friction); SAME(explode_on_impact);
                SAME(fuse); SAME(timer_on_contact); SAME(lock_on_range); SAME(turn_rate); SAME(cone_length);
                SAME(cone_angle); SAME(max_targets); SAME(cone_max_damage); SAME(explosion_damage);
                SAME(explosion_inner); SAME(explosion_outer); SAME(explosion_push); SAME(push_inner);
                SAME(push_outer); SAME(shot_elevate); SAME(building_factor);
                SAME(explosion_building_factor); SAME(ai_people);
#undef SAME
            }
            ItemCatalog imported;
            imported.load(root / "game" / "items" / "swg_catalog.ini", bf2_items);
            for (const ItemDef& def : imported.all()) {
                if (def.kind != ItemKind::weapon || !def.battlefront || def.bf2_base.empty() ||
                    def.archetype == WeaponArchetype::gadget) {
                    continue;  // (an archetype's own, or a gadget's numbers)
                }
                if (!std::filesystem::exists(bf2_items / (def.bf2_base + ".ini"))) {
                    std::printf("%s: no imported %s\n", def.id.c_str(), def.bf2_base.c_str());
                    CHECK(false);
                    continue;
                }
                // The four sides' standard issue (rifle, pistol, sniper rifle,
                // shotgun, launcher, thermal detonator) is the center the
                // Galaxies weapons are budgeted around: each within the same
                // tolerance of its archetype's Battlefront weapon. (A weapon
                // with a signature on one's numbers isn't: signature_test.)
                static const std::regex standard_issue(
                    "(rep|cis|imp|all)_weap_inf_(rifle|pistol|sniper_rifle|shotgun|rocket_launcher|thermaldetonator)");
                if (def.signature.empty() && std::regex_match(def.bf2_base, standard_issue)) {
                    ItemDef plain;
                    plain.id = "plain";
                    plain.kind = ItemKind::weapon;
                    plain.archetype = def.archetype;
                    plain.bf2_base = weapon_archetype_info(def.archetype).bf2_weapon_base;
                    const double score = battlefront_score(imported.resolve_weapon(def, ItemGrade::standard, 0),
                                                           imported.resolve_weapon(plain, ItemGrade::standard, 0));
                    // (Its own four rifles are further apart than that with their
                    // clips counted: the E-11 fires every 0.166 s, the rest 0.2.)
                    const bool ok = std::abs(score - 1.0) <= sidegrade_tolerance + 0.01;
                    std::printf("standard issue %-28s %-15s %.3f%s\n", def.id.c_str(),
                                weapon_archetype_info(def.archetype).id.c_str(), score, ok ? "" : "  OVER/UNDER");
                    CHECK(ok);
                }
                const WeaponDef w = imported.resolve_weapon(def, ItemGrade::standard, 0);
                std::printf("%-34s %-9s dmg %6.1f x%d salvo %d charge %.2f cone %.0f/%.0f lock %.0f%s turn %.1f\n",
                            def.id.c_str(), projectile_name(w.projectile), w.damage, w.shots_per_salvo, w.salvo_count,
                            w.max_pressed_time, w.cone_length, w.cone_angle, w.lock_on_range, w.guided ? " guided" : "",
                            w.turn_rate);
            }
        }

        // Armor (docs/ARMOR.md): every piece is its slot's share of its
        // class's budget, its typed resistance spread by its Resist, with at
        // most one small perk; the slots' shares make a whole kit.
        {
            double shares = 0;
            for (const std::string_view s : worn_slots) shares += armor_slot_share(s);
            CHECK(near(shares, 1.0) && armor_slot_share(full_body_slot) == 0 &&
                  armor_slot_share("deflector_shield") == 0);
            CHECK(armor_budget("light").mitigation < armor_budget("medium").mitigation &&
                  armor_budget("medium").mitigation < armor_budget("heavy").mitigation &&
                  armor_budget("light").run_speed > armor_budget("heavy").run_speed && armor_budget("none").health == 0);
        }
        for (const ItemDef& def : real.all()) {
            if (def.kind == ItemKind::clothing) {
                // Clothing never gives health, general mitigation or healing received;
                // only Doctor's (bio) and Force (electro) garb carry typed resistance.
                bool ok = is_worn_slot(def.slot);
                for (const StatModifier& m : def.modifiers) {
                    const bool forbidden = m.stat == Stat::max_health || m.stat == Stat::mitigation ||
                                           m.stat == Stat::damage_taken || m.stat == Stat::healing_received;
                    const bool typed = m.stat >= Stat::mitigation_ballistic && m.stat <= Stat::mitigation_melee;
                    ok = ok && !forbidden && (!typed || is_line_garb(def));
                }
                CHECK(ok);
                continue;
            }
            if (def.kind == ItemKind::bodysuit) {  // the one look-only item
                CHECK(def.slot == full_body_slot && def.modifiers.empty() && !def.model_path.empty());
                continue;
            }
            if (def.kind != ItemKind::armor) continue;
            double resist = 0;
            for (const auto& [type, share] : def.resist) resist += share;
            bool perk_ok = def.perks.size() <= 3;
            for (const StatModifier& p : def.perks) {
                // Signature-piece perks stay strictly sidegrades: never raw
                // max health, general mitigation or typed resistance.
                const bool forbidden = p.stat == Stat::max_health || p.stat == Stat::mitigation ||
                                       (p.stat >= Stat::mitigation_ballistic && p.stat <= Stat::mitigation_melee);
                const bool mult_ok = p.multiply > 0.5 && p.multiply <= 1.30 + 1e-9;
                const bool add_ok = p.add == 0 ||
                                    (p.stat == Stat::max_energy && p.add <= 30) ||
                                    (p.stat == Stat::slide_time && p.add <= 0.8) ||
                                    (p.stat == Stat::charge && p.add <= 0.8) ||
                                    (p.stat == Stat::roll_chain && p.add <= 1.0) ||
                                    (p.stat == Stat::radar_quiet && p.add <= 1.0) ||
                                    (p.add > 0 && p.add <= 0.50 + 1e-9);
                perk_ok = perk_ok && !forbidden && mult_ok && add_ok;
            }
            std::printf("%-28s %-7s %-9s resist %.2f perks %zu%s\n", def.id.c_str(), def.armor_class.c_str(),
                        def.slot.c_str(), resist, def.perks.size(), near(resist, 1.0) && perk_ok ? "" : "  BAD");
            CHECK(is_worn_slot(def.slot) && near(resist, 1.0) && perk_ok);
        }
        {
            // A whole Stormtrooper kit is the medium budget.
            std::vector<ItemInstance> kit;
            CharacterLoadout kit_lo;
            for (const std::string_view s : worn_slots) {
                if (s == back_slot) continue;  // (a backpack's, not a piece of a kit)
                const std::string id = "armor_stormtrooper_" + std::string(s);
                CHECK(real.find(id) != nullptr);
                kit.push_back({kit.size() + 1, 1, id});
                kit_lo.gear_ids[std::string(s)] = kit.back().id;
            }
            const Loadout full = real.build_loadout(kit_lo, kit, Species::human);
            const CharacterStats st = stats_for(full);
            const ArmorBudget& mb = armor_budget("medium");
            CHECK(full.armor_class == "medium");
            CHECK(near(st.mitigation, mb.mitigation) && near(st.mitigation_by_type[size_t(DamageType::laser)], mb.typed));
            CHECK(near(st.max_health, CharacterStats{}.max_health + mb.health));
            CHECK(near(st.move.run_speed, MoveParams{}.run_speed * mb.run_speed));
            // How armored, for a weapon's armor_factor: a medium kit's health over a heavy one's.
            CHECK(near(full.armor_weight, mb.health / armor_budget("heavy").health));

            // A bodysuit gives nothing, wherever it's put (and changes
            // nothing about the kit). In the cosmetic override, nothing counts.
            kit.push_back({100, 1, "suit_imp_stormtrooper"});
            kit_lo.gear_ids["full_body"] = 100;
            const Loadout suited = real.build_loadout(kit_lo, kit, Species::human);
            CHECK(suited.armor_class == "medium" &&
                  near(stats_for(suited).mitigation, mb.mitigation) &&
                  near(stats_for(suited).max_health, st.max_health));
            CharacterLoadout look_lo;
            look_lo.appearance_ids = kit_lo.gear_ids;
            const CharacterStats looks = stats_for(real.build_loadout(look_lo, kit, Species::human));
            CHECK(looks.mitigation == 0 && near(looks.max_health, CharacterStats{}.max_health));

            // Clothes are worn (unarmored); a loadout mostly in them is too.
            std::vector<ItemInstance> mixed{{1, 1, "cloth_shirt_tunic"}, {2, 1, "cloth_pants_cargo"},
                                            {3, 1, "armor_composite_helmet"}};
            CharacterLoadout mixed_lo;
            mixed_lo.gear_ids = {{"chest", 1}, {"leggings", 2}, {"helmet", 3}};
            CHECK(real.build_loadout(mixed_lo, mixed, Species::human).armor_class == "none");
            mixed_lo.gear_ids.erase("leggings");
            CHECK(real.build_loadout(mixed_lo, mixed, Species::human).armor_class == "heavy");  // a tie: the heavier
            CHECK(near(real.build_loadout(mixed_lo, mixed, Species::human).armor_weight, armor_slot_share("helmet")));

            // What goes where: worn things in either panel, the rest in the gear.
            const ItemDef* helm = real.find("armor_ubese_helmet");
            const ItemDef* tunic = real.find("cloth_shirt_tunic");
            const ItemDef* e11r = real.find("wp_rifle_e11");
            CHECK(item_fits_slot(*helm, "helmet", false) && item_fits_slot(*helm, "helmet", true) &&
                  !item_fits_slot(*helm, "chest", true));
            CHECK(item_fits_slot(*tunic, "chest", false) && item_fits_slot(*tunic, "chest", true));
            CHECK(item_fits_slot(*e11r, "primary", false) && !item_fits_slot(*e11r, "primary", true) &&
                  !item_fits_slot(*e11r, "sidearm", false));
            const ItemDef* b1 = real.find("suit_cis_bdroid");
            CHECK(b1 && b1->kind == ItemKind::bodysuit && item_fits_slot(*b1, "full_body", true) &&
                  !item_fits_slot(*b1, "full_body", false) && !item_fits_slot(*helm, "full_body", true));
            // Instruments: the gear's Instrument slot only; their Perform clip,
            // a placed one standing on the floor, and their bonuses.
            const ItemDef* mandoviol = real.find("instrument_mandoviol");
            const ItemDef* nalargon = real.find("instrument_nalargon");
            CHECK(mandoviol && mandoviol->kind == ItemKind::instrument && mandoviol->slot == instrument_slot &&
                  item_fits_slot(*mandoviol, "instrument", false) && !item_fits_slot(*mandoviol, "instrument", true) &&
                  !item_fits_slot(*mandoviol, "primary", false) && mandoviol->perform_clip == "guitar" &&
                  !mandoviol->placed && mandoviol->model_path == "instruments/instrument_mandoviol/instrument_mandoviol.gltf" &&
                  mandoviol->inspire_mult > 1.0 && mandoviol->tips_mult > 1.0 && mandoviol->drop_level == 20);
            CHECK(nalargon && nalargon->placed && nalargon->perform_clip == "organ" && nalargon->audience_radius == 5);
            // Jewelry: the gear's neck, wrist and two ring slots (a ring in
            // either), never the override; its modifiers count as worn.
            const ItemDef* ring = real.find("jw_corsec_guard_ring");
            const ItemDef* crest = real.find("jw_theed_crest");
            const ItemDef* bracelet = real.find("jw_ornate_bracelet");
            CHECK(ring && ring->kind == ItemKind::jewelry && item_fits_slot(*ring, "ring1", false) &&
                  item_fits_slot(*ring, "ring2", false) && !item_fits_slot(*ring, "ring1", true) &&
                  !item_fits_slot(*ring, "neck", false));
            CHECK(crest && item_fits_slot(*crest, "neck", false) && !item_fits_slot(*crest, "wrist", false));
            CHECK(bracelet && item_fits_slot(*bracelet, "wrist", false));
            {
                std::vector<ItemInstance> worn{{1, 1, "jw_corsec_guard_ring"}, {2, 1, "jw_stolen_ring"},
                                               {3, 1, "jw_ornate_bracelet"}};
                CharacterLoadout jewel_lo;
                jewel_lo.gear_ids = {{"ring1", 1}, {"ring2", 2}, {"wrist", 3}};
                const CharacterStats js = stats_for(real.build_loadout(jewel_lo, worn, Species::human));
                CHECK(near(js.mitigation, 0.02 + 0.01 + 0.03) && near(js.stagger_resist, 0.16) &&
                      near(js.effect_resistance, 0.12));
                CHECK(real.build_loadout(jewel_lo, worn, Species::human).armor_class == "none");  // (not armor)
            }
            {
                // The Heroism set (docs/DUNGEONS.md, E5): bought for heroic
                // tokens, No Trade, its bonuses by the different pieces worn.
                const ItemDef* token = real.find("heroic_token_axkva_min");
                const ItemDef* necklace = real.find("jw_heroism_necklace");
                CHECK(token && token->kind == ItemKind::quest && item_no_trade(*token));
                CHECK(necklace && necklace->no_trade && item_no_trade(*necklace) && necklace->item_set == "heroism" &&
                      is_token_vendor(necklace->town) && necklace->town == "tokens:heroism" &&
                      necklace->cost_tokens.size() == 3 &&
                      necklace->cost_tokens[0].first == "heroic_token_axkva_min" && necklace->cost_tokens[0].second == 2);
                CHECK(ring && !item_no_trade(*ring));
                const ItemSet* heroism = real.item_set("heroism");
                CHECK(heroism && heroism->name == "Heroism" && heroism->bonuses.size() == 4);
                const std::vector<ItemInstance> owned{{1, 1, "jw_heroism_necklace"}, {2, 1, "jw_heroism_bracelet"},
                                                      {3, 1, "jw_heroism_ring"}, {4, 1, "jw_heroism_band"},
                                                      {5, 1, "jw_heroism_ring"}};
                const auto stats_with = [&](std::map<std::string, uint64_t> ids) {
                    CharacterLoadout lo;
                    lo.gear_ids = std::move(ids);
                    return stats_for(real.build_loadout(lo, owned, Species::human));
                };
                const CharacterStats none = stats_with({});
                const CharacterStats one = stats_with({{"neck", 1}});
                const CharacterStats same_twice = stats_with({{"ring1", 3}, {"ring2", 5}});
                const CharacterStats two = stats_with({{"neck", 1}, {"wrist", 2}});
                const CharacterStats four = stats_with({{"neck", 1}, {"wrist", 2}, {"ring1", 3}, {"ring2", 4}});
                // Each piece: debuff resist +13% and ability cooldowns -7% (2026-12-21).
                CHECK(near(one.move.max_energy, none.move.max_energy) &&
                      near(one.effect_resistance, none.effect_resistance + 0.13) &&
                      near(one.ability_cooldown, none.ability_cooldown * 0.93));
                CHECK(near(same_twice.move.max_energy, none.move.max_energy));  // (the same piece twice is one)
                CHECK(near(two.move.max_energy, none.move.max_energy * 1.09, 1e-4));
                CHECK(near(four.move.max_energy, none.move.max_energy * 1.09 * 1.09 * 1.09, 1e-3) &&
                      near(four.mitigation, none.mitigation + 0.02) &&
                      near(four.effect_resistance, none.effect_resistance + 0.52));
                // Worth its heroic runs next to Corusca, but not far past it: each
                // piece's stats a little better than Corusca's best of each (the
                // Fortune necklace's debuff resist, the Precision necklace's
                // cooldowns), by at most 2 points.
                const ItemDef* fortune = real.find("jw_corusca_necklace_fortune");
                const ItemDef* precision = real.find("jw_corusca_necklace_precision");
                CHECK(fortune && precision);
                if (fortune && precision) {
                    const auto stat_of = [&](const ItemDef& d, Stat s, bool add) {
                        for (const StatModifier& m : d.modifiers) {
                            if (m.stat == s) return add ? m.add : m.multiply;
                        }
                        return add ? 0.0 : 1.0;
                    };
                    for (const char* id : {"jw_heroism_necklace", "jw_heroism_bracelet", "jw_heroism_ring", "jw_heroism_band"}) {
                        const ItemDef* piece = real.find(id);
                        CHECK(piece != nullptr);
                        if (piece == nullptr) continue;
                        const double resist = stat_of(*piece, Stat::effect_resistance, true);
                        const double corusca_resist = stat_of(*fortune, Stat::effect_resistance, true);
                        const double cooldown = stat_of(*piece, Stat::ability_cooldown, false);
                        const double corusca_cooldown = stat_of(*precision, Stat::ability_cooldown, false);
                        CHECK(resist > corusca_resist + 1e-9 && resist <= corusca_resist + 0.02 + 1e-9);
                        CHECK(cooldown < corusca_cooldown - 1e-9 && cooldown >= corusca_cooldown - 0.02 - 1e-9);
                    }
                }
            }
            // A stim's buff has its own slot; a meal's is Well Fed.
            const ItemDef* scope = real.find("q_multi_scope");
            const ItemDef* pie = real.find("q_angelas_meat_pie");
            CHECK(scope && pie && is_meal(*scope) && scope->buff_id == "scope" && pie->buff_id.empty());
            if (scope && pie) {
                CHECK(meal_effect(*scope, ItemInstance{1, 1, scope->id}).id == "buff:scope" &&
                      meal_effect(*scope, ItemInstance{1, 1, scope->id}).name == "Multi-Scope");
                CHECK(meal_effect(*pie, ItemInstance{1, 1, pie->id}).id == meal_effect_id);
            }
            // Every one of Battlefront's character models is a bodysuit, each
            // its faction quartermaster's for Faction Points; a native's
            // (neutral) its town's quartermaster's, for credits ([offer]).
            // The themeparks' four are their quests' rewards alone
            // (docs/BLUEPRINT_SOURCES.md: one source each).
            const std::set<std::string> themepark_suits{"suit_all_pilot", "suit_all_fleet_trooper", "suit_imp_pilot",
                                                        "suit_imp_atat_driver"};
            std::map<std::string, int> suits;
            for (const ItemDef& d : real.all()) {
                if (d.kind != ItemKind::bodysuit) continue;
                CHECK(d.cost_credits == 0 && d.model_path.starts_with("characters/"));
                if (themepark_suits.contains(d.id)) {
                    CHECK(d.cost_faction_points == 0 && d.offers.empty());
                } else if (d.faction == "neutral") {
                    CHECK(d.cost_faction_points == 0 && !d.offers.empty() && d.offers[0].cost > 0);
                } else {
                    CHECK(d.cost_faction_points > 0 && d.offers.empty());
                }
                ++suits[d.faction];
            }
            const ItemDef* jawa = real.find("suit_nat_jawa");
            CHECK(jawa && find_offer(*jawa, "mos_taike") != nullptr && find_offer(*jawa, "anchorhead") == nullptr &&
                  find_offer(*jawa, "mos_taike")->rank == RepTier::exalted &&
                  find_offer(*jawa, "mos_taike")->cost == city_offer_cost(RepTier::exalted) &&
                  find_offer(*jawa, "mos_taike")->cost == 20000);  // (a look: not x5 with the blueprints, 2026-12-28)
            CHECK(suits["empire"] >= 14 && suits["rebellion"] >= 19 && suits["republic"] >= 25 &&
                  suits["separatists"] >= 9 && suits["neutral"] >= 4);
            const ItemDef* vader = real.find("suit_imp_vader");
            CHECK(vader && vader->faction == "empire" && vader->required_rank == RepTier::exalted);
        }

        // Species armor (docs/ARMOR.md): a Wookiee or an Ithorian shows its
        // own set's piece of the class of what it wears; nothing for clothing,
        // or where its species has no piece (a Wookiee's helmet).
        {
            size_t wookiee = 0, ithorian = 0;
            for (const SpeciesArmorLook& l : real.species_looks()) {
                (l.species == Species::wookiee ? wookiee : ithorian) += 1;
            }
            CHECK(wookiee == 9 && ithorian == 21);
            const std::vector<ItemInstance> worn{{1, 1, "armor_composite_chest"}, {2, 1, "armor_ubese_helmet"},
                                                 {3, 1, "cloth_pants_cargo"}, {4, 1, "armor_stormtrooper_bracers"}};
            CharacterLoadout wl;
            wl.gear_ids = {{"chest", 1}, {"helmet", 2}, {"leggings", 3}, {"bracers", 4}};
            CHECK(resolve_worn_models(real, wl, worn, Species::wookiee, Gender::male) ==
                  "armor/kashyyykian_black_mountain/bracer_l_m.gltf,armor/kashyyykian_black_mountain/bracer_r_m.gltf,"
                  "armor/kashyyykian_hunting/chest_m.gltf");
            CHECK(resolve_worn_models(real, wl, worn, Species::ithorian, Gender::female) ==
                  "armor/ithorian_guardian/bracer_l_f.gltf,armor/ithorian_guardian/bracer_r_f.gltf,"
                  "armor/ithorian_defender/chest_f.gltf,armor/ithorian_sentinel/helmet_f.gltf");
            // The cosmetic override's piece decides, as it shows in place of the gear's.
            CharacterLoadout ol = wl;
            ol.appearance_ids = {{"chest", 2}};  // (a helmet: doesn't fit the chest, so no change)
            CHECK(resolve_worn_models(real, ol, worn, Species::wookiee, Gender::male) ==
                  resolve_worn_models(real, wl, worn, Species::wookiee, Gender::male));
            ol.appearance_ids = {{"chest", 5}};
            std::vector<ItemInstance> both = worn;
            both.push_back({5, 1, "armor_ubese_shirt"});
            CHECK(resolve_worn_models(real, ol, both, Species::wookiee, Gender::male).ends_with(
                "armor/kashyyykian_ceremonial/chest_m.gltf"));
        }

        // Paint (docs/ARMOR.md): a Katarn piece is drawn in its owner's
        // scheme, from its color_json (a quartermaster's faction's), else
        // its neutral one; an item without schemes takes none.
        {
            const ItemDef* chest = real.find("armor_katarn_chest");
            CHECK(chest && chest->paints.size() == 3);
            CHECK(painted_color_json(*chest, "Imperial") == R"({"paint":"empire"})" &&
                  painted_color_json(*chest, "republic") == "{}" &&
                  painted_color_json(*real.find("armor_ubese_helmet"), "empire") == "{}");
            std::vector<ItemInstance> kit{{1, 1, "armor_katarn_chest", ItemGrade::standard, "", painted_color_json(*chest, "empire")},
                                          {2, 1, "armor_katarn_chest"}};
            CHECK(item_paint(kit[0]) == "empire" && item_paint(kit[1]).empty());
            CharacterLoadout pl;
            pl.gear_ids["chest"] = 1;
            CHECK(resolve_worn_models(real, pl, kit, Species::human, Gender::male) ==
                  "armor/katarn/chest_m.gltf?index_color_1=1&index_color_2=5&index_texture_1=0");
            pl.gear_ids["chest"] = 2;
            CHECK(resolve_worn_models(real, pl, kit, Species::human, Gender::male) ==
                  "armor/katarn/chest_m.gltf?index_color_1=0&index_color_2=4&index_texture_1=0");
            const std::vector<ItemInstance> arms{{1, 1, "armor_katarn_biceps", ItemGrade::standard, "", R"({"paint":"rebellion"})"}};
            CharacterLoadout al;
            al.gear_ids["biceps"] = 1;
            CHECK(resolve_worn_models(real, al, arms, Species::human, Gender::female) ==
                  "armor/katarn/bicep_l_f.gltf?index_color_1=0&index_color_2=6&index_texture_1=1,"
                  "armor/katarn/bicep_r_f.gltf?index_color_1=0&index_color_2=6&index_texture_1=1");
        }

        // A species weapon works only in its species' hands.
        ItemCatalog sp_cat;
        {
            std::ofstream out(ini_path);
            out << "[item]\nId = bow\nKind = weapon\nArchetype = rifle_auto\nSpecies = wookiee\n";
        }
        sp_cat.load(ini_path);
        std::filesystem::remove(ini_path);
        CHECK(sp_cat.find("bow")->species == std::vector<Species>{Species::wookiee});
        const std::vector<ItemInstance> bow_inv{{1, 1, "bow", ItemGrade::standard, "", "{}"}};
        CharacterLoadout bow_lo;
        bow_lo.primary_id = 1;
        CHECK(sp_cat.build_loadout(bow_lo, bow_inv, Species::wookiee).weapons[primary_slot]->name == "bow");
        CHECK(sp_cat.build_loadout(bow_lo, bow_inv, Species::human).weapons[primary_slot]->name != "bow");

        // Sidearms (docs/WEAPONS.md): the scatter pistol is a pistol-sized
        // spread on heat; one-handed melee is carried as a sidearm.
        const ItemDef* sp = real.find("wp_pistol_scatter");
        CHECK(sp && sp->slot == "sidearm" && sp->anim_set == "pistol");
        if (sp) {
            const WeaponDef w = real.resolve_weapon(*sp);
            CHECK(w.shots_per_salvo > 1 && w.rounds_per_clip == 0 && w.heat_per_shot > 0);
            CHECK(w.archetype == "scatter_pistol" && w.ammo_class == AmmoClass::standard);
        }
        // Bug report 227: a client, sent a weapon without what it fires,
        // gives every catalog weapon back the ammo the server's has.
        for (const ItemDef& d : real.all()) {
            if (d.kind != ItemKind::weapon) continue;
            Loadout wired;
            wired.weapons[primary_slot] = real.resolve_weapon(d);
            const AmmoClass want = wired.weapons[primary_slot]->ammo_class;
            wired.weapons[primary_slot]->ammo_class = AmmoClass::none;
            restore_ammo_classes(wired);
            if (wired.weapons[primary_slot]->ammo_class != want) {
                std::printf("FAIL  %s: ammo class %d sent back as %d\n", d.id.c_str(), int(want),
                            int(wired.weapons[primary_slot]->ammo_class));
                CHECK(false);
            }
        }
        for (const char* id : {"wp_melee_vibroblade", "wp_melee_sword", "wp_melee_vibroknuckler"}) {
            const ItemDef* m = real.find(id);
            CHECK(m && m->archetype == WeaponArchetype::melee && m->slot == "sidearm");
        }

        // Two-handed melee is a primary, and outweighs one-handed: more
        // damage a second, more reach, more stagger.
        const ItemDef* lance = real.find("wp_melee_vibrolance");
        CHECK(lance && lance->archetype == WeaponArchetype::melee_2h && lance->slot == "primary");
        CHECK(is_melee_archetype(WeaponArchetype::melee_2h) && !is_melee_archetype(WeaponArchetype::pistol));
        ItemDef one, two;
        one.archetype = WeaponArchetype::melee;
        two.archetype = WeaponArchetype::melee_2h;
        const WeaponDef w1 = real.resolve_weapon(one), w2 = real.resolve_weapon(two);
        CHECK(w2.damage / w2.shot_delay > 1.15 * (w1.damage / w1.shot_delay));
        CHECK(w2.melee_range > w1.melee_range && w2.melee_stagger > w1.melee_stagger);
        CHECK(w2.projectile == Projectile::melee && lance && lance->anim_set == "melee_2h");

        // Lightsabers (docs/JEDI.md, J3): a primary on its hero's combo, its
        // blade's colour on the weapon; stronger than a one-handed sword.
        const ItemDef* dbl = real.find("ls_bf2_double");
        CHECK(dbl && dbl->archetype == WeaponArchetype::lightsaber && dbl->slot == "primary" &&
              dbl->model_path == "weapons/bf2/cis_weap_inf_doublesabre.gltf");
        if (dbl) {
            const WeaponDef ws = real.resolve_weapon(*dbl);
            CHECK(ws.archetype == "lightsaber" && ws.saber_color == "red" &&
                  ws.combo == "cis_hero_darthmaul.human_doublesabre" && ws.projectile == Projectile::melee);
            CHECK(ws.damage / ws.shot_delay > 1.3 * (w1.damage / w1.shot_delay) && ws.melee_range > w1.melee_range);
            CHECK(ws.fire_sound.empty() && ws.weapon_change_sound == "com_inf_saber_on");
        }
        for (const char* id : {"ls_bf2_rebel", "ls_bf2_rebel_blue", "ls_bf2_republic", "ls_bf2_imperial"}) {
            const ItemDef* s = real.find(id);
            CHECK(s && s->archetype == WeaponArchetype::lightsaber && !s->blade_color.empty() && !s->combo.empty());
        }
        CHECK(is_melee_archetype(WeaponArchetype::lightsaber) &&
              weapon_archetype_from_name("lightsaber") == WeaponArchetype::lightsaber &&
              weapon_archetype_info(WeaponArchetype::lightsaber).id == "lightsaber");
        // A saber with no colour named: blue.
        ItemDef bare;
        bare.archetype = WeaponArchetype::lightsaber;
        CHECK(real.resolve_weapon(bare).combo == "all_hero_luke_jedi");
        // The Force profession levels it (J4).
        ProfessionBook book;
        book.load("game/professions/professions.ini");
        CHECK(book.for_archetype("lightsaber") && book.for_archetype("lightsaber")->id == "force");
    }

    {
        // The weapon knobs (weapon_knobs): one list every layer works from.
        std::set<std::string_view> keys;
        for (const WeaponKnob& k : weapon_knobs()) CHECK(keys.insert(k.key).second && !k.label.empty() && k.apply);
        ItemDef plain;
        for (const WeaponKnob& k : weapon_knobs()) CHECK(!knob_set(plain, k));  // an item's defaults change nothing
        CHECK(&weapon_knob("ArmorMult") != nullptr);
        bool threw = false;
        try {
            (void)weapon_knob("NoSuchKnob");
        } catch (const std::exception&) {
            threw = true;
        }
        CHECK(threw);

        // Modules and ammo fold in by each knob's Combine: multipliers
        // multiply, chances add, what's set outright is the later layer's.
        ItemDef gun, module;
        gun.damage_mult = 1.1;
        gun.crit_chance = 0.05;
        gun.recoil = 2;
        module.damage_mult = 1.2;
        module.crit_chance = 0.1;
        module.spread = 0.3;
        combine_knobs(gun, module);
        CHECK(near(gun.damage_mult, 1.32) && near(gun.crit_chance, 0.15) && near(gun.recoil, 2) && near(gun.spread, 0.3));

        // Spread set outright before SpreadMult scales it (the droideka's
        // repeater has none to scale); a perk's spread is the item knob's.
        WeaponDef w;
        w.yaw_spread = w.pitch_spread = w.spread_per_shot = 0;
        ItemDef tuned;
        tuned.spread = 0.5;
        tuned.spread_mult = 2;
        apply_knobs(w, tuned);
        CHECK(near(w.yaw_spread, 1.0) && near(w.pitch_spread, 1.0) && w.spread_per_shot == 0);
        apply_weapon_modifier(w, WeaponModifier{WeaponModifier::spread, 0.5});
        CHECK(near(w.yaw_spread, 0.5));
        const double delay = w.shot_delay;
        apply_weapon_modifier(w, WeaponModifier{WeaponModifier::speed, 0.8});  // 20% less time between shots
        CHECK(near(w.shot_delay, delay * 0.8));

        // Battlefront II's ShieldScale 0.25 (its shotguns, chaingun and
        // bowcasters): half against Deflector Shields, x1.6 against heavy armor.
        WeaponDef z6;
        shield_trade(z6, 0.25);
        CHECK(near(z6.shield_factor, 0.5) && near(z6.armor_factor, 1.6));
        shield_trade(z6, 1.0);
        CHECK(z6.shield_factor == 1.0 && z6.armor_factor == 1.0);
        shield_trade(z6, 4.0);  // (an arccaster's: strong on shields, nothing on armor)
        CHECK(z6.shield_factor == 4.0 && z6.armor_factor == 1.0);
        std::filesystem::path root = std::filesystem::current_path();
        ItemCatalog real;
        real.load(root / "game" / "items" / "swg_catalog.ini", root / "game" / "imported_assets" / "items");
        if (const ItemDef* chaingun = real.find("wp_bf2_rep_chaingun")) {
            const WeaponDef cw = real.resolve_weapon(*chaingun);
            CHECK(near(cw.shield_factor, 0.5) && near(cw.armor_factor, 1.6));
        } else {
            CHECK(false);
        }
    }

    // docs/TAILORING.md: the three lines of clothing.
    {
        const std::filesystem::path root = std::filesystem::current_path();
        ItemCatalog real;
        real.load(root / "game" / "items" / "swg_catalog.ini");
        std::map<std::string, int> garb_count;
        int doctor = 0, force = 0;
        for (const ItemDef& def : real.all()) {
            if (def.kind != ItemKind::clothing) continue;
            // No clothing gives health or general mitigation.
            for (const StatModifier& m : def.modifiers) {
                CHECK(m.stat != Stat::max_health && m.stat != Stat::mitigation && m.stat != Stat::damage_taken);
            }
            if (!def.garb.empty()) {
                ++garb_count[def.garb];
                CHECK(def.garb_line.empty() && !is_line_garb(def) && !item_takes_marks(def));
            }
            if (def.garb_line == "doctor") ++doctor;
            if (def.garb_line == "force") ++force;
            if (is_line_garb(def)) CHECK(item_takes_marks(def));
        }
        // Each of the 14 trade garb effects on one piece.
        CHECK(garb_effects().size() == 14);
        for (const GarbEffect& g : garb_effects()) {
            CHECK(garb_count[std::string(g.id)] == 1);
            CHECK(garb_effect(g.id) != nullptr && !g.text.empty());
        }
        CHECK(garb_effect("nonsense") == nullptr);
        CHECK(doctor == 6 && force == 15);

        // Force blueprints only drop: none sold anywhere, every Force piece taught.
        int drop_blueprints = 0;
        std::set<std::string> taught;
        for (const ItemDef& def : real.all()) {
            if (!is_force_garb_blueprint(def)) continue;
            ++drop_blueprints;
            CHECK(def.cost_credits == 0 && def.cost_faction_points == 0 && def.town.empty());
            std::stringstream parts(def.teaches);
            for (std::string t; std::getline(parts, t, ',');) taught.insert(t);
        }
        CHECK(drop_blueprints == 7);
        for (const ItemDef& def : real.all()) {
            if (def.garb_line == "force") CHECK(taught.contains("sch_" + def.id));
        }

        // A line piece grows with its Mk and grade; the trade garb doesn't
        // count a Mk, and is named in the loadout.
        const ItemDef* robe = real.find("garb_force_light_s03");
        CHECK(robe != nullptr);
        if (robe != nullptr) {
            const Gear g0 = real.resolve_gear(*robe, ItemGrade::standard, 0);
            const Gear g10 = real.resolve_gear(*robe, ItemGrade::standard, 10);
            const Gear gfine = real.resolve_gear(*robe, ItemGrade::fine, 0);
            const auto mult = [](const Gear& g, Stat s) {
                for (const StatModifier& m : g.modifiers) {
                    if (m.stat == s) return m.multiply;
                }
                return 1.0;
            };
            CHECK(near(mult(g0, Stat::force_regen), 1.08));
            CHECK(near(mult(g10, Stat::force_regen), 1.16));  // Mk X doubles the gain
            CHECK(mult(gfine, Stat::force_regen) > 1.08);
        }
        std::vector<ItemInstance> worn{
            {1, 10, "garb_force_light_s03", ItemGrade::standard, "", "{}", 1, 5},
            {2, 10, "cloth_belt_s04", ItemGrade::standard, "", "{}", 1, 0},
            {3, 10, "garb_doc_gloves", ItemGrade::standard, "", "{}", 1, 0},
        };
        CharacterLoadout garb_cl;
        garb_cl.gear_ids["chest"] = 1;
        garb_cl.gear_ids["belt"] = 2;
        garb_cl.gear_ids["gloves"] = 3;
        const Loadout lo = real.build_loadout(garb_cl, worn, Species::human);
        CHECK(lo.garb == std::vector<std::string>{"field_workshop"});
        CHECK(std::count_if(lo.gear.begin(), lo.gear.end(),
                            [](const Gear& g) { return g.name.starts_with(force_garb_gear); }) == 1);
        const CharacterStats st = stats_for(lo);
        CHECK(st.heal_given > 1.0 && st.doctor_cooldown < 1.0);  // (Force regen: per second, once the Force is open)
        CHECK(st.mitigation_by_type[size_t(DamageType::electro)] > 0.0);
        CHECK(near(st.max_health, CharacterStats{}.max_health));

        // Drops: about 2% a Force user's kill, twice a boss's, none from others.
        uint64_t rng = 12345;
        int got = 0, boss = 0;
        for (int i = 0; i < 100000; ++i) {
            if (auto d = roll_force_garb_drop(real, 85, false, rng)) {
                ++got;
                const ItemDef* bp = real.find(d->def_id);
                CHECK(bp != nullptr && is_force_garb_blueprint(*bp));
            }
            if (roll_force_garb_drop(real, 90, true, rng)) ++boss;
            CHECK(!roll_force_garb_drop(real, 0, true, rng));
        }
        std::printf("force garb blueprints: %d / 100000 (boss %d)\n", got, boss);
        CHECK(got > 1700 && got < 2300 && boss > 3500 && boss < 4500);

        // What the catalog refuses: health on clothing, an unknown garb, the
        // wrong line's resistance, a garb on armor, a sold Drop blueprint.
        const auto refused = [&](const std::string& body) {
            const auto path = std::filesystem::temp_directory_path() / "swbfo_garb_test.ini";
            {
                std::ofstream out(path);
                out << body;
            }
            ItemCatalog c;
            bool threw = false;
            try {
                c.load(path);
            } catch (const std::exception&) {
                threw = true;
            }
            std::filesystem::remove(path);
            return threw;
        };
        const std::string cloth = "[item]\nId = t_cloth\nName = T\nKind = clothing\nSlot = belt\n";
        CHECK(!refused(cloth + "Garb = courier\n"));
        CHECK(!refused(cloth + "GarbLine = doctor\nModifier = mitigation_bio + 0.03\n"));
        CHECK(refused(cloth + "Modifier = max_health + 10\n"));
        CHECK(refused(cloth + "Garb = nonsense\n"));
        CHECK(refused(cloth + "GarbLine = pilot\n"));
        CHECK(refused(cloth + "GarbLine = doctor\nModifier = mitigation_laser + 0.03\n"));
        CHECK(refused(cloth + "GarbLine = force\nGarb = courier\n"));
        CHECK(refused(cloth + "GarbLine = force\n[blueprint]\nDrop = yes\nTown = mos_eisley\nItems = t_cloth\n"));
        CHECK(!refused(cloth + "GarbLine = force\n[blueprint]\nId = bp_t\nDrop = yes\nItems = t_cloth\n"));
    }

    test_starter_choices();
    test_shipped_ids(argc > 1 && std::string(argv[1]) == "--add-shipped-ids");

    return swbfo::test::finish("items_test");
}
