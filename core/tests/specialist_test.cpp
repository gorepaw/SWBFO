// Stage 12: the Wave 7B and 7C professions. The shipped data (abilities,
// companions, modules, slices), the rules (effects, eggs, droids, the
// bazaar, slicing), the wire, and a server playing them: abilities from
// what's learned, a bio grenade, a performance, fielding a companion, DNA
// and eggs, the bazaar between two players. (No taming: admin request 241.)

#include <algorithm>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <memory>
#include <numbers>
#include <set>
#include <vector>

#include "swbfo/core/client.h"
#include "swbfo/core/crafting.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/items.h"
#include "swbfo/core/loot.h"
#include "swbfo/core/nav.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/npc_special.h"
#include "swbfo/core/performance.h"
#include "swbfo/core/persistence.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/server.h"
#include "swbfo/core/specialist.h"
#include "swbfo/core/vehicle.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;
using swbfo::test::near;

namespace {

// A hub with mission terminals but no quests of its own: its profession
// terminals' jobs are the journal's only missions.
const QuestBook no_quests;

std::filesystem::path repo_root() {
    auto p = std::filesystem::current_path();
    while (!p.empty() && !std::filesystem::exists(p / "game" / "professions" / "specialists.ini")) {
        auto parent = p.parent_path();
        if (parent == p) break;
        p = parent;
    }
    return p;
}

bool has(const std::vector<std::string>& list, std::string_view id) {
    return std::find(list.begin(), list.end(), id) != list.end();
}

void test_shipped_data(const SpecialistBook& book, const ProfessionBook& professions, const ItemCatalog& catalog) {
    CHECK(book.abilities().size() >= 30);
    // The Force's powers (docs/JEDI.md, J5): Battlefront II's push and pull,
    // on the Force pool.
    const AbilityDef* push = book.ability("frc_push");
    const AbilityDef* pull = book.ability("frc_pull");
    CHECK(push && push->effect == AbilityEffect::force_push && push->force == 50 && push->range == 20 &&
          push->arc == 120 && push->targets == 4 && push->knockback == 15 && push->stagger > 0 && !push->hold);
    CHECK(pull && pull->effect == AbilityEffect::force_pull && pull->force == 50 && pull->range == 40 &&
          pull->arc == 50 && pull->targets == 1);
    CHECK(book.ability("frc_heal") && book.ability("frc_heal")->force == 60);
    // Choke and Lightning are held: a drain a second while the key's down.
    const AbilityDef* choke = book.ability("frc_choke");
    const AbilityDef* lightning = book.ability("frc_lightning");
    CHECK(choke && choke->effect == AbilityEffect::choke && choke->hold && choke->force == 40 &&
          choke->force_rate == 15 && choke->range == 20 && choke->targets == 1);
    CHECK(lightning && lightning->effect == AbilityEffect::lightning && lightning->hold && lightning->force_rate == 20 &&
          lightning->range == 15 && lightning->arc == 80 && lightning->targets == 10 && lightning->amount == 150 &&
          lightning->amount_far == 100);
    // Saber Throw flies out and back (Battlefront II's ordnance).
    const AbilityDef* thrown = book.ability("frc_saber_throw");
    CHECK(thrown && thrown->effect == AbilityEffect::saber_throw && thrown->force == 60 && thrown->range == 40 &&
          thrown->speed == 30 && thrown->return_time > 0.7 && thrown->amount == 400 && !thrown->hold);
    // Every ability belongs to a real, available profession, taught by one
    // of its perks (at the perk's level).
    for (const AbilityDef& a : book.abilities()) {
        const ProfessionDef* def = professions.find(a.profession);
        CHECK(def != nullptr && def->available);
        if (def == nullptr) continue;
        CHECK(std::any_of(def->perks.begin(), def->perks.end(), [&](const ProfessionPerkDef& p) {
            return p.level == a.level && std::find(p.abilities.begin(), p.abilities.end(), a.id) != p.abilities.end();
        }));
    }
    // ...and every perk's ability is one.
    for (const ProfessionDef& def : professions.all()) {
        for (const ProfessionPerkDef& p : def.perks) {
            for (const std::string& id : p.abilities) CHECK(book.ability(id) != nullptr);
        }
    }
    // All 13 Wave 7B/7C professions are live (Image Designer and Combat Medic are gone; the Politician came with H8a).
    int live = 0;
    for (const ProfessionDef& def : professions.all()) {
        if (def.wave == "7B" || def.wave == "7C") {
            CHECK(def.available);
            ++live;
        }
    }
    CHECK(live == 13);
    CHECK(professions.all().size() == 33);  // (the Force since J4)
    // Companions: creatures by their wildlife look, droids; mounts with items in the catalog.
    const CompanionTemplate* dewback = book.companion_for_look("object/mobile/shared_dewback.iff");
    CHECK(dewback && dewback->id == "dewback" && dewback->mountable && !dewback->tactical());
    CHECK(dewback && catalog.find(dewback->mount_item) && catalog.find(dewback->mount_item)->kind == ItemKind::vehicle);
    const CompanionTemplate* rat = book.companion("womp_rat");
    CHECK(rat && rat->tactical() && rat->kind == CompanionKind::creature);
    const CompanionTemplate* b1 = book.companion("droid_battle");
    CHECK(b1 && b1->kind == CompanionKind::droid);
    // Every planet's and the Legacy's wildlife, not just Tatooine's first ten: a
    // tempest rill samples as a Rill; the apex beasts take Creature Handler 100;
    // a one-of-a-kind boss's own body is none.
    const CompanionTemplate* rill = book.companion_for_look("object/mobile/shared_rill.iff");
    CHECK(rill && rill->id == "rill" && rill->tier == 2 && rill->level == 25 && rill->tactical());
    const CompanionTemplate* rancor = book.companion_for_look("object/mobile/shared_rancor.iff");
    CHECK(rancor && rancor->tier == 5 && rancor->level == 100 && !rancor->tactical());
    CHECK(book.companion_for_look("object/mobile/shared_kaadu.iff") != nullptr);
    CHECK(book.companion_for_look("object/mobile/shared_queen_arachne.iff") == nullptr);
    int creatures = 0;
    for (const CompanionTemplate& c : book.companions()) {
        if (c.kind != CompanionKind::creature) continue;
        ++creatures;
        CHECK(c.level == (c.tier == 1 ? 1 : (c.tier - 1) * 25));
    }
    CHECK(creatures == 127);
    for (const char* item : {"bio_creature_egg", "companion_droid", "bio_tissue_organic", "bio_stim_additive",
                             "droid_repair_kit", "droid_repair_kit_advanced", "doc_antidote", "doc_performance_stim"}) {
        CHECK(catalog.find(item) != nullptr);
    }
    CHECK(book.slice("slice_overclock") && book.slice("slice_featherweight")->applies == "armor");
}

void test_rules(const SpecialistBook& book, const ProfessionBook& professions) {
    // Abilities: every profession's in every loadout (no slots), each once a
    // perk teaching it is learned (docs/PERKS.md).
    const int64_t master = professions.xp_for_level(100);
    std::vector<ProfessionProgress> progress{
        {"bounty_hunter", master, 0, 0, {"bh_perk_seeker", "bh_perk_toxin_dart"}},
        {"entertainer", master, 0, 0, {"ent_perk_dancer", "ent_perk_flourish"}},
        {"doctor", master, 0},
        {"squad_leader", master, 0, 0, {"sl_perk_steady_rally", "sl_perk_shields_up", "sl_perk_supply"}}};
    auto world = unlocked_abilities(book, professions, progress, false);
    CHECK(has(world, "ent_perform") && has(world, "ent_flourish") && !has(world, "ent_holo_emitter"));
    // Perks teach their abilities: this Squad Leader's order and supply drop
    // (Shields Up is no button: it rides on the order), not the other rally.
    CHECK(has(world, "sl_steady_rally") && has(world, "sl_supply") && !has(world, "sl_rally"));
    CHECK(!has(world, "sl_shields_up") && !has(world, "sl_strike"));
    // Two buttons at most, whatever a character learns in a profession.
    for (const ProfessionDef& def : professions.all()) {
        if (!def.chooses() || def.category == ProfessionCategory::weapon || def.category == ProfessionCategory::armor) continue;
        std::vector<int> tiers_with_buttons;
        for (const ProfessionPerkDef& perk : def.perks) {
            if (!perk.abilities.empty() && std::find(tiers_with_buttons.begin(), tiers_with_buttons.end(), perk.level) ==
                                               tiers_with_buttons.end()) {
                tiers_with_buttons.push_back(perk.level);
            }
        }
        CHECK(tiers_with_buttons.size() <= 2);
    }
    // A Bounty Hunter's two buttons: the probe (the world's or a battle's) and the dart.
    CHECK(has(world, "bh_seeker_probe") && !has(world, "bh_recon_probe") && has(world, "bh_toxin_dart"));
    CHECK(!has(world, "bh_hvt_world") && !has(world, "bh_marked_for_death"));
    CHECK(!has(world, "doc_heal_dart"));  // not learned
    auto match = unlocked_abilities(book, professions, progress, true);
    CHECK(has(match, "bh_recon_probe") && !has(match, "bh_hvt") && !has(match, "bh_seeker_probe") && !has(match, "ent_perform"));

    // Effects: the same id refreshes; modifiers become gear; time runs out.
    std::vector<TimedEffect> effects;
    TimedEffect rally{"sl_rally", "Rally", 1, 10, 10, {{Stat::run_speed, 0, 1.05}}};
    CHECK(add_effect(effects, rally));
    rally.remaining = 4;
    CHECK(!add_effect(effects, rally));
    CHECK(effects.size() == 1 && near(effects[0].remaining, 10));
    TimedEffect toxin{"bh_toxin_dart", "Toxin", 2, 3, 3, {}, 0, 14, DamageType::bio, effect_flag::debuff};
    CHECK(!add_effect(effects, toxin));
    CHECK(has_effect_flag(effects, effect_flag::debuff));
    const auto gear = effects_gear(effects);
    CHECK(gear && gear->slot == "effects" && gear->modifiers.size() == 1);
    CHECK(!tick_effects(effects, 3.5) && effects.size() == 1);  // the toxin ran out
    CHECK(tick_effects(effects, 7) && effects.empty());
    effects.push_back(toxin);
    CHECK(!remove_effects(effects, effect_flag::debuff) && effects.empty());

    // (No taming since admin request 241: no Tame ability, no tranquilizer.)
    CHECK(book.ability("ch_tame") == nullptr && !ability_effect_from_name("tame") && !ability_effect_from_name("tranquilize"));

    // Eggs: grade and sockets from samples; a second creature's DNA makes it hardier.
    const DnaSample a{1, "womp_rat", 0.8};
    const DnaSample b{2, "bantha", 0.6};
    const CompanionRecord plain = engineer_egg(a, nullptr, 50, 7);
    const CompanionRecord spliced = engineer_egg(a, &b, 50, 7);
    // (A middling roll: at 0.8 Fine is the likeliest, and no sockets.)
    CHECK(plain.template_id == "womp_rat" && plain.origin == "hatched" && plain.grade == ItemGrade::fine);
    CHECK(plain.sockets == 0 && plain.lean == CompanionLean::balanced);
    CHECK(spliced.health > plain.health && plain.health == 1 && plain.mark == 0);
    CHECK(dna_quality(100, 1) > dna_quality(1, 1) && dna_quality(1, 0) >= 0.2);
    // The best rolls: Exceptional, three sockets; the worst, Flawed and none.
    const CompanionRecord lucky = engineer_egg(a, nullptr, 50, 7, {0.0, 0.0, 0.99});
    CHECK(lucky.grade == ItemGrade::exceptional && lucky.sockets == 3 && lucky.lean == CompanionLean::swift);
    const CompanionRecord unlucky = engineer_egg(a, nullptr, 50, 7, {0.9999, 0.9999, 0.3});
    CHECK(unlucky.grade == ItemGrade::flawed && unlucky.sockets == 0 && unlucky.lean == CompanionLean::sturdy);
    // Hybrid Vigor's spliced egg hardier and harder-hitting still.
    const CompanionRecord vigor = engineer_egg(a, &b, 50, 7, {}, 1.0, 0.1);
    CHECK(vigor.health > spliced.health && vigor.damage > spliced.damage);
    CompanionRecord bred = plain;
    bred.tactical = true;
    const auto bred_back = parse_companion(format_companion(bred));
    CHECK(bred_back && bred_back->tactical && !parse_companion(format_companion(plain))->tactical);

    // Records survive saving, names with separators too.
    CompanionRecord r{42, "droid_battle", "Rex|One, 100%", "assembled", 1.1, 1.2, 1, 99, {"dmod_blaster"}, true};
    r.mark = 6;
    r.mark_xp = 12.5;
    r.grade = ItemGrade::exceptional;
    r.lean = CompanionLean::swift;
    r.sockets = 2;
    r.augments = {"", "aug_x"};
    r.perks[0] = 2;
    r.perks[5] = 3;
    r.behaviors_off = 4;
    const auto back = parse_companion(format_companion(r));
    CHECK(back && back->name == r.name && back->modules == r.modules && back->mount && near(back->damage, 1.2, 1e-3));
    CHECK(!back->extra_bay && !back->hardened);
    // docs/COMPANIONS.md: Mk, progress, grade, lean, sockets, perks and switches survive saving.
    CHECK(back && back->mark == 6 && near(back->mark_xp, 12.5, 1e-3) && back->grade == ItemGrade::exceptional);
    CHECK(back && back->lean == CompanionLean::swift && back->sockets == 2 && back->augments == r.augments);
    CHECK(back && back->perks == r.perks && back->behaviors_off == 4 && companion_filled_sockets(*back) == 1);
    // A companion saved before Mks: its quality becomes its grade, what its
    // traits had over that quality's stays, and its Mk waits for its owner (-1).
    const auto old_tame = parse_companion("5|womp_rat|Biter|tamed|0.5000|1.0000|1.0000|1.0000|0||0|0|0|0");
    CHECK(old_tame && old_tame->mark == -1 && old_tame->grade == ItemGrade::standard && near(old_tame->health, 1, 1e-3));
    // (A quality-1 egg spliced with Hybrid Vigor: 1.4 health, over 1.2 from its quality.)
    const auto old_egg = parse_companion("6|womp_rat|Pup|hatched|1.0000|1.4000|1.2500|1.0200|3||0|1|0|0");
    CHECK(old_egg && old_egg->grade == ItemGrade::exceptional && near(old_egg->health, 1.4 / 1.2, 1e-3));
    CHECK(old_egg && near(old_egg->damage, 1.25 / 1.15, 1e-3) && old_egg->tactical);
    CHECK(companion_grade_from_quality(0.39) == ItemGrade::flawed && companion_grade_from_quality(0.69) == ItemGrade::standard);
    CHECK(companion_grade_from_quality(0.89) == ItemGrade::fine && companion_grade_from_quality(0.9) == ItemGrade::exceptional);
    CHECK(companion_mark_for_level(0) == 0 && companion_mark_for_level(59) == 5 && companion_mark_for_level(100) == 10);
    CHECK(companion_mark_level(0) == 0 && companion_mark_level(6) == 60);
    // Earning Mks (docs/COMPANIONS.md, 1): 30 x (N + 1) units from Mk N.
    CHECK(companion_mark_cost(0) == 30 && companion_mark_cost(4) == 150 && companion_mark_cost(10) == 0);
    int to_x = 0;
    for (int m = 0; m < companion_max_mark; ++m) to_x += companion_mark_cost(m);
    CHECK(to_x == 1650);
    // The level-gap rule: in full to 5 below its owner, 10% less a level past it, never under 10%.
    CHECK(near(companion_kill_units(50, 45), 1) && near(companion_kill_units(50, 44), 0.9) &&
          near(companion_kill_units(50, 10), 0.1) && near(companion_kill_units(50, 60, 3), 3));
    CHECK(near(companion_kill_units(100, 85), 1));  // (its owner counted at most 90)
    CompanionRecord pup{9, "womp_rat", "Pup", "hatched", 1, 1, 1, 0, {}, false};
    CHECK(add_companion_progress(pup, 29, 100) == 0 && pup.mark == 0 && near(pup.mark_xp, 29));
    CHECK(add_companion_progress(pup, 100, 100) == 2 && pup.mark == 2 && near(pup.mark_xp, 39));  // (30, then 60)
    // Not beyond its owner: a Mk V companion gains nothing toward Mk VI below
    // level 60, and what's left on reaching its owner's last Mk is dropped.
    CompanionRecord held = pup;
    held.mark = 5;
    held.mark_xp = 0;
    CHECK(add_companion_progress(held, 500, 59) == 0 && held.mark == 5 && held.mark_xp == 0);
    CHECK(add_companion_progress(held, 500, 60) == 1 && held.mark == 6 && held.mark_xp == 0);
    CHECK(add_companion_progress(held, 1100, 100) == 4 && held.mark == 10 && held.mark_xp == 0);
    CompanionRecord built = r;
    built.extra_bay = built.hardened = true;
    const auto built_back = parse_companion(format_companion(built));
    CHECK(built_back && built_back->extra_bay && built_back->hardened);
    CHECK(parse_samples(format_samples(std::vector<DnaSample>{a, b})).size() == 2);

    // Droid modules: one bay, its primary function (docs/COMPANIONS.md, 4).
    const CompanionTemplate& b1 = *book.companion("droid_battle");
    const std::vector<std::string> fit{"dmod_blaster"};
    CHECK(check_droid_modules(book, b1, fit, 50).empty());
    const std::vector<std::string> two_primaries{"dmod_blaster", "dmod_repeater"};
    CHECK(check_droid_modules(book, b1, two_primaries, 100) == "one primary function per droid");
    const std::vector<std::string> augment_in_bay{"dmod_blaster", "dmod_armor_plating"};
    CHECK(check_droid_modules(book, b1, augment_in_bay, 100) ==
          "Armor Plating is an enhancement now: fit it into an enhancement slot from the datapad");
    const std::vector<std::string> above{"dmod_repeater"};
    CHECK(!check_droid_modules(book, b1, above, 30).empty());
    // An old droid's core and utility modules become filled sockets.
    CompanionRecord old_droid{5, "droid_battle", "Old", "assembled", 1, 1, 1, 0,
                              {"dmod_blaster", "dmod_armor_plating", "dmod_scanner"}};
    const auto migrated = parse_companion(format_companion(old_droid));
    CHECK(migrated && migrated->modules == std::vector<std::string>{"dmod_blaster"} && migrated->sockets == 2 &&
          migrated->augments == (std::vector<std::string>{"dmod_armor_plating", "dmod_scanner"}));
    CompanionRecord droid{1, "droid_battle", "B1", "assembled", 1, 1, 1, 0, {"dmod_blaster", "dmod_bacta_sprayer"}};
    const CompanionStats st0 = companion_stats(book, b1, droid);
    CHECK(near(st0.max_health, b1.health) && st0.role == CompanionRole::support && near(st0.damage, b1.damage));
    // docs/COMPANIONS.md: its Mk (x2 at Mk X), grade, and 2.5% a filled socket.
    droid.mark = 10;
    droid.grade = ItemGrade::exceptional;
    droid.sockets = 2;
    droid.augments = {"aug_a", ""};
    const CompanionStats st = companion_stats(book, b1, droid);
    CHECK(near(st.max_health, b1.health * 2 * 1.16 * 1.025) && near(st.damage, b1.damage * 2 * 1.16 * 1.025));
    // A lean is a sidegrade: what it gains, it gives up.
    droid.lean = CompanionLean::sturdy;
    const CompanionStats sturdy = companion_stats(book, b1, droid);
    CHECK(sturdy.max_health > st.max_health && sturdy.damage < st.damage && near(sturdy.speed, st.speed));
    // Augments (docs/COMPANIONS.md, 4): sixteen sidegrades, each within the budget.
    CHECK(book.augments().size() == 16);
    // The species budget (docs/COMPANIONS.md, 5): every kind on its role's,
    // and a droid's primary function a sidegrade.
    for (const CompanionTemplate& t : book.companions()) {
        const double off = companion_template_score(t) / companion_template_budget(t) - 1;
        if (std::abs(off) > companion_budget_slack) {
            std::cerr << t.id << ": " << companion_template_score(t) << " against a budget of "
                      << companion_template_budget(t) << "\n";
        }
        CHECK(std::abs(off) <= companion_budget_slack);
    }
    for (const DroidModule& m : book.modules()) {
        CHECK(std::abs(m.health * m.damage - 1) <= companion_budget_slack);
    }
    const CompanionTemplate* worrt = book.companion("worrt");
    const CompanionTemplate* rancor = book.companion("rancor");
    CHECK(worrt && rancor && near(companion_template_budget(*rancor), companion_template_budget(*worrt) * 1.1));
    for (const CompanionAugment& a : book.augments()) {
        CHECK(std::abs(companion_augment_score(a)) <= companion_augment_budget);
    }
    CompanionRecord plated{6, "droid_battle", "Plated", "assembled", 1, 1, 1, 0, {"dmod_blaster"}};
    plated.sockets = 3;
    const CompanionStats bare = companion_stats(book, b1, plated);
    CHECK(bare.spot == 0 && near(bare.ion_taken, 1) && near(bare.healing, 25));
    plated.augments = {"dmod_armor_plating", "dmod_scanner", "caug_ion_baffles"};
    const CompanionStats fitted = companion_stats(book, b1, plated);
    const double socketed = 1 + 3 * augment_socket_bonus;
    CHECK(near(fitted.max_health, bare.max_health * 1.08 * socketed, 1e-6) && near(fitted.speed, bare.speed * 0.93, 1e-6));
    CHECK(near(fitted.damage, bare.damage * socketed * 0.94 * 0.96, 1e-6) && near(fitted.spot, 25) &&
          near(fitted.ion_taken, 0.75) && near(fitted.healing, 25 * socketed, 1e-6));
    // A creature's on a droid count for nothing; a creature's on a creature do.
    plated.augments = {"caug_adrenal_graft", "", ""};
    CHECK(near(companion_stats(book, b1, plated).attack_cooldown, bare.attack_cooldown, 1e-9));
    const CompanionTemplate& rat_tpl = *book.companion("womp_rat");
    CompanionRecord biter{7, "womp_rat", "Biter", "tamed", 1, 1, 1, 0, {}};
    biter.sockets = 2;
    const CompanionStats plain_rat = companion_stats(book, rat_tpl, biter);
    biter.augments = {"caug_adrenal_graft", "caug_venom_sac"};
    const CompanionStats grafted = companion_stats(book, rat_tpl, biter);
    CHECK(near(grafted.attack_cooldown, plain_rat.attack_cooldown / 1.06, 1e-9) && grafted.damage_type == DamageType::bio);
    // Fitting: a socket it has, of its kind; over a filled one, the old destroyed.
    const CompanionAugment& hide = *book.augment("caug_thickened_hide");
    CHECK(companion_augment_fit_problem(hide, rat_tpl, biter, 1).empty());
    CHECK(companion_augment_fit_problem(hide, rat_tpl, biter, 2) == "no such slot");
    CHECK(companion_augment_fit_problem(*book.augment("dmod_servo_motors"), rat_tpl, biter, 0) ==
          "Servo Motors fits droids, not Biter");
    CHECK(fit_companion_augment(biter, "caug_thickened_hide", 1) == "caug_venom_sac" && biter.augments[1] == "caug_thickened_hide");
    CompanionRecord bare_rat{8, "womp_rat", "Bare", "tamed", 1, 1, 1, 0, {}};
    CHECK(companion_augment_fit_problem(hide, rat_tpl, bare_rat, 0) == "Bare has no enhancement slots");
    CHECK(fit_companion_augment(bare_rat, "caug_thickened_hide", 0).empty() && bare_rat.augments.empty());

    // The bazaar: shop slots and fees by Merchant level; price trends.
    // Anyone's 10 listings, more with Merchant levels; a Trader's 2 points off, a Tycoon's half.
    CHECK(bazaar_listing_limit(0) == 10 && bazaar_listing_limit(100) == 30);
    CHECK(bazaar_fee(1000, 0) == 60 && bazaar_fee(1000, 100) == 20 && bazaar_fee(1, 0) == 1);
    CHECK(bazaar_fee(1000, 0, 0.02) == 40 && bazaar_fee(1000, 0, 0, true) == 30 && bazaar_fee(1000, 100, 0.02, true) == 1);
    const std::vector<BazaarSale> sales{{"x", 100, 1}, {"y", 5, 2}, {"x", 300, 3}};
    const PriceStats ps = price_stats(sales, "x");
    CHECK(ps.count == 2 && ps.low == 100 && ps.high == 300 && ps.average == 200 && ps.last == 300);
    BazaarListing l{7, 3, "Seller", "Seller's Shop", {11, 3, "wp_rifle_e11", ItemGrade::fine, "My \"Rifle\"|", "{\"slice\":\"slice_overclock\"}", 1},
                    500, 123};
    const auto listings = parse_listings(format_listings(std::vector<BazaarListing>{l}));
    CHECK(listings.size() == 1 && listings[0] == l);
    CHECK(listing_matches(l, "E-11 Carbine", "e11 shop") && !listing_matches(l, "E-11 Carbine", "bowcaster"));

    // Slicing: on an item's color JSON, one at a time; applied to what it resolves to.
    ItemInstance item{1, 1, "wp_rifle_e11", ItemGrade::standard, "", "{\"primary\":3}"};
    set_item_slice(item, "slice_overclock");
    CHECK(item_slice(item) == "slice_overclock" && item.color_json.find("\"primary\":3") != std::string::npos);
    set_item_slice(item, "slice_hot_shot");
    CHECK(item_slice(item) == "slice_hot_shot" && item.color_json.find("overclock") == std::string::npos);
    set_item_slice(item, "");
    CHECK(item_slice(item).empty() && item.color_json == "{\"primary\":3}");
    set_item_slice(item, "slice_long_coil", 1.5);
    CHECK(item_slice(item) == "slice_long_coil" && std::abs(item_slice_power(item) - 1.5) < 1e-9);
    set_item_slice(item, "slice_long_coil");
    CHECK(item_slice_power(item) == 1.0);
    set_item_slice(item, "");
    WeaponDef w;  // (a pistol's heat: the slice's heat is on what a shot adds net of cooling)
    w.shot_delay = 0.2;
    w.heat_per_shot = 0.175;
    w.heat_recover_rate = 0.3;
    const double delay = w.shot_delay;
    apply_slice(w, *book.slice("slice_overclock"));
    CHECK(near(w.shot_delay, delay / 1.12) && near(net_heat_per_shot(w), (0.175 - 0.3 * full_rate_shot_time(w)) * 1.2));

    // Inspiration: 5 minutes watched is an hour; a band and a flourish build
    // faster; a novice's is 60% as strong; saved as text; shown as an effect.
    CHECK(near(inspiration_gain(300, 1, false, false), 3600));
    CHECK(near(inspiration_gain(5, 3, false, false), 90) && near(inspiration_gain(5, 3, true, true), 240));
    CHECK(near(inspiration_strength(1), 0.604) && near(inspiration_strength(100), 1.0));
    CHECK(book.inspirations().size() == 7);
    const InspirationDef* wind = book.inspiration("insp_second_wind");
    const InspirationDef* studious = book.inspiration("insp_studious");
    CHECK(wind && wind->kind == "combat" && wind->level == 1);
    CHECK(studious && studious->kind == "progression" && studious->modifiers[0].stat == Stat::xp_gain);
    const Inspiration half{"insp_second_wind", 600, 0.5};
    CHECK(parse_inspiration(format_inspiration(half)) == half);
    CHECK(!parse_inspiration("") && format_inspiration(Inspiration{}).empty());
    const std::vector<PostedBounty> posted{{7, "Poster", "Mark", 500, 1234}, {9, "Other", "Mark Two", 2500, 99}};
    CHECK(parse_posted_bounties(format_posted_bounties(posted)) == posted);
    CHECK(parse_posted_bounties("junk\n1\tA\tB\tnope\t3\n").empty());
    CHECK(!bounty_mark_name(0.0, 0.99).empty() && bounty_mark_name(0.5, 0.5) == bounty_mark_name(0.5, 0.5));
    if (wind != nullptr) {
        const TimedEffect e = inspiration_effect(*wind, half);
        CHECK(e.id == "inspiration" && near(e.remaining, 600) && (e.flags & effect_flag::inspired) != 0);
        CHECK(e.modifiers.size() == 1 && near(e.modifiers[0].multiply, 1.04));
    }
}

void test_wire() {
    net::SpecialistSync sync;
    sync.revision = 9;
    sync.abilities = {{"bh_toxin_dart", 3.5f}};
    sync.effects = {{"inspired", "Inspired", 12, 20, effect_flag::inspired}};
    sync.companions = {{3, "womp_rat", "Biter", "tamed", 1, 1, 1, 4, {}, false}};
    sync.companions[0].mark = 7;
    sync.companions[0].mark_xp = 33.5;
    sync.companions[0].grade = ItemGrade::fine;
    sync.companions[0].lean = CompanionLean::fierce;
    sync.companions[0].sockets = 3;
    sync.companions[0].augments = {"aug_a", "", "aug_b"};
    sync.companions[0].perks[9] = 3;
    sync.companions[0].behaviors_off = 2;
    sync.active_companion = 3;
    sync.companion_entity = 77;
    sync.samples = {{1, "dewback", 0.75}};
    sync.prices = {{"wp_rifle_e11", PriceStats{2, 100, 300, 200, 300}}};
    sync.performing = true;
    sync.inspiration_choice = "insp_fleet";
    const auto decoded = std::get<net::SpecialistSync>(net::decode(net::encode(sync)));
    CHECK(decoded.revision == 9 && decoded.abilities == sync.abilities && decoded.effects == sync.effects);
    CHECK(decoded.companions.size() == 1 && decoded.companions[0].name == "Biter");
    // docs/COMPANIONS.md (protocol 153): the whole record crosses.
    CHECK(decoded.companions.size() == 1 && decoded.companions[0] == sync.companions[0]);
    CHECK(decoded.prices.size() == 1 && decoded.prices[0].second.average == 200);
    CHECK(decoded.performing && decoded.inspiration_choice == "insp_fleet");

    // A profession terminal's job is a quest: a bounty terminal's player
    // mark names whose head it is (for posting on it), and its id the job.
    net::QuestSync quests;
    net::QuestInfo mark;
    mark.id = job_quest_id(42);
    mark.title = "Bounty: Mark";
    mark.mission = true;
    mark.bounty_target = "Mark";
    quests.offers = {mark};
    const auto journal = std::get<net::QuestSync>(net::decode(net::encode(quests)));
    CHECK(journal.offers.size() == 1 && journal.offers[0] == mark);
    CHECK(job_of_quest(journal.offers[0].id) == 42 && job_of_quest("mission:lair:3") == 0 && job_of_quest("mission:job:x") == 0);

    net::SpecialistRequest request;
    request.action = net::SpecialistRequest::bazaar_list;
    request.item_id = 12;
    request.amount = 999;
    request.text = std::string(600, 'x');
    const auto req = std::get<net::SpecialistRequest>(net::decode(net::encode(request)));
    CHECK(req.action == request.action && req.item_id == 12 && req.amount == 999 && req.text.size() == 600);

    net::Snapshot snap;
    snap.field.marks = {{4, 2.5f, net::FieldMark::bounty}};
    snap.field.cloaked = {6};
    snap.field.companions = {{8, 4}, {9, 5}};
    snap.field.hostile_companions = {9};
    snap.field.deployables = {{1, uint8_t(DeployKind::spawn_beacon), 4, true, {1, 2, 3}, 3, 80}};
    snap.field.hazards = {{2, "bio", {0, 0, 0}, 5, 9}};
    snap.field.flair = {{4u, uint8_t(1)}};
    snap.field.actions = {{4, "doc_heal_dart", 6, {1, 2, 3}, 7, false}, {5, "survey_mineral", 0, {}, 1, true}};
    const auto back = std::get<net::Snapshot>(net::decode(net::encode(snap)));
    CHECK(back.field == snap.field);
}

void test_server(const std::filesystem::path& root, const SpecialistBook& book, const ProfessionBook& professions,
                 const ItemCatalog& catalog) {
    CraftingBook crafting;
    crafting.load_resources(root / "game" / "crafting" / "resources.ini");
    crafting.load_schematics(root / "game" / "crafting" / "schematics.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    // A seasoned specialist and a buyer.
    const int64_t master = professions.xp_for_level(100);
    const CharacterRecord vet = store.create("Veteran", {0, 0, 0}, 0);
    std::vector<ProfessionProgress> progress;
    for (const char* id : {"bounty_hunter", "creature_handler", "entertainer", "bio_engineer", "merchant", "smuggler"}) {
        progress.push_back({id, master, 0});
        if (std::string(id) != "entertainer" && std::string(id) != "bounty_hunter") {
            store.set_extra(vet.id, std::string("trained:") + id, "100");
        }
    }
    // Bounty Hunter teaches perks: a probe, a dart that holds two charges.
    store.set_extra(vet.id, "perks:bounty_hunter", "bh_perk_seeker,bh_perk_toxin_dart,bh_perk_twin_charges");
    // Entertainer teaches perks: a musician who leads bands and holo-records.
    store.set_extra(vet.id, "perks:entertainer",
                    "ent_perk_musician,ent_perk_flourish,ent_perk_holo_emitter,ent_perk_band_leader,ent_perk_virtuoso");
    // ...who plays a Fanfar (carried, not slotted: a Musician plays the first
    // instrument they carry), its 4 m more reach. (After the starter kit,
    // which a character owning anything already doesn't get.)
    ensure_starter_kit(store, vet.id);
    store.grant_item({0, vet.id, "instrument_fanfar"});
    // Bio-Engineer's licence: the sampling button.
    store.set_extra(vet.id, "perks:bio_engineer", "bio_perk_sampling");
    // Creature Handler's: the licence, saved under Beast Tamer's old id (it's
    // Imprinting now, learned and paid for), with Steady Hand's (Hardy
    // Stock's), and a womp rat in the datapad (hatched: there's no taming).
    store.set_extra(vet.id, "perks:creature_handler", "ch_perk_tamer,ch_perk_steady");
    store.set_extra(vet.id, "datapad", format_companion({1, "womp_rat", "Womp Rat", "hatched", 1, 1, 1, 0, {}, false}) + "\n");
    store.save_professions(vet.id, progress);
    store.create("Buyer", {3, 0, 3}, 0);

    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink vet_link{links, {2, 1}};
    net::LoopbackLink buyer_link{links, {3, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.crafting = &crafting;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    server.set_looks({"object/mobile/shared_womp_rat.iff"});
    server.set_vendors({{"Bazaar Terminal", "bazaar", {0, 0, 0}, 6, ""}});
    GameServer::NpcCombatSpec rat_spec;
    rat_spec.actor_kind = 2;
    rat_spec.max_health = 135;
    const uint32_t rat = server.add_combat_npc("Womp Rat", {4, 0, 0}, 0, 1, rat_spec);
    const uint32_t target = server.add_combat_npc("Womp Rat", {-12, 0, 0}, 0, 1, rat_spec);
    GameClient vet_client(vet_link, world, ClientConfig{.server = server_ep, .name = "Veteran"});
    GameClient buyer(buyer_link, world, ClientConfig{.server = server_ep, .name = "Buyer"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            vet_client.update(now);
            buyer.update(now);
        }
    };
    run(0.6);
    CHECK(vet_client.status() == GameClient::Status::connected && buyer.status() == GameClient::Status::connected);
    const uint32_t me = vet_client.entity_id();
    const auto use = [&](const char* ability, uint32_t at_entity, Vec3 at) {
        net::SpecialistRequest r;
        r.action = net::SpecialistRequest::use_ability;
        r.id = ability;
        r.target = at_entity;
        r.position = at;
        vet_client.specialist_request(r);
    };
    const auto act = [&](GameClient& who, uint8_t action, int64_t amount, uint64_t item = 0, std::string text = {}) {
        net::SpecialistRequest r;
        r.action = action;
        r.amount = amount;
        r.item_id = item;
        r.text = std::move(text);
        who.specialist_request(r);
    };

    // What's learned is there from the start, in every loadout (no slots).
    run(1.0);
    const auto& kit = vet_client.specialist().abilities;
    const auto in_kit = [&](std::string_view id) {
        return std::any_of(kit.begin(), kit.end(), [&](const net::AbilityStatus& a) { return a.id == id; });
    };
    CHECK(in_kit("ent_perform") && in_kit("bio_sample") && in_kit("bh_toxin_dart") && !in_kit("ch_tame"));
    // The taming perks' old ids came back as their replacements.
    const std::vector<ProfessionProgress>* learned = server.professions_of(me);
    const ProfessionProgress* handler = learned ? find_progress(*learned, "creature_handler") : nullptr;
    CHECK(handler && std::find(handler->perks.begin(), handler->perks.end(), "ch_perk_imprint") != handler->perks.end() &&
          std::find(handler->perks.begin(), handler->perks.end(), "ch_perk_hardy") != handler->perks.end());
    CHECK(!in_kit("doc_heal_dart") && !in_kit("doc_cleanse"));  // never learned

    // A toxin dart: it poisons the creature, not us.
    use("bh_toxin_dart", target, {-12, 0, 0});
    run(2.0);
    const auto hurt = server.npc_info(target);
    CHECK(hurt && hurt->health < 135 && hurt->health > 50);
    CHECK(server.health_of(me) >= 399);
    const auto* mine = server.professions_of(me);
    CHECK(mine && profession_xp(*mine, "bounty_hunter") > master);
    // Twin Charges: a second dart is ready (the cooldown shows none), a third isn't.
    const auto dart_cooldown = [&] {
        for (const net::AbilityStatus& a : vet_client.specialist().abilities) {
            if (a.id == "bh_toxin_dart") return double(a.cooldown);
        }
        return -1.0;
    };
    CHECK(dart_cooldown() == 0.0);
    use("bh_toxin_dart", target, {-12, 0, 0});
    run(0.5);
    CHECK(dart_cooldown() > 10.0);
    // Those near see it thrown (net::FieldAction: Galaxies' animation and
    // effect), a new one counted apart from the last; then it's over.
    const auto action_of = [&](GameClient& who) -> std::optional<net::FieldAction> {
        for (const net::FieldAction& a : who.field().actions) {
            if (a.entity == me) return a;
        }
        return std::nullopt;
    };
    const auto seen_dart = action_of(buyer);
    CHECK(seen_dart && seen_dart->action == "bh_toxin_dart" && seen_dart->target == target && !seen_dart->ongoing &&
          seen_dart->serial >= 2);
    CHECK(action_of(vet_client).has_value());
    run(2.0);
    CHECK(!action_of(buyer).has_value());
    // A loadout carries its perks' switches into a match.
    const std::vector<Loadout> carried = server.build_player_loadouts(me);
    CHECK(!carried.empty() && std::find(carried[0].grants.begin(), carried[0].grants.end(),
                                        "bounty_hunter:twin_charges") != carried[0].grants.end());

    // A performance: the audience (the buyer, near) builds Inspiration, a
    // master's at full strength; the performer doesn't, but is tipped.
    CHECK(performance_tips(1, 0) == 1 && performance_tips(50, 0) == 2 && performance_tips(100, 12) == 11);
    const int64_t before_tips = vet_client.player_status().credits;
    use("ent_perform", 0, {});
    run(1.5);
    const SpecialistState* spec = server.specialist_state(me);
    const SpecialistState* fan = server.specialist_state(buyer.entity_id());
    CHECK(spec && spec->performing && spec->inspiration.id.empty());
    CHECK(fan && fan->inspiration.id == "insp_second_wind" && fan->inspiration.remaining > 50 &&
          near(fan->inspiration.strength, 1.0));
    CHECK(fan && has_effect_flag(fan->effects, effect_flag::inspired));
    CHECK(std::any_of(vet_client.field().performers.begin(), vet_client.field().performers.end(),
                      [&](const net::FieldPerformer& p) {
                          return p.entity == me && p.style == net::FieldPerformer::music && near(p.radius, 24.0) &&
                                 p.instrument == "instrument_fanfar" && p.choice == default_song;
                      }));
    // The buyer chooses Composure (a Band Leader's, which a master offers): it's built instead.
    net::SpecialistRequest choose;
    choose.action = net::SpecialistRequest::choose_inspiration;
    choose.id = "insp_composure";
    buyer.specialist_request(choose);
    run(5.5);
    CHECK(fan && fan->inspiration.id == "insp_composure" && fan->inspiration.remaining > 50 &&
          fan->inspiration.remaining < 70);
    CHECK(buyer.specialist().inspiration_choice == "insp_composure");
    CHECK(vet_client.player_status().credits == before_tips + 2 * performance_tips(100, 1));  // two pulses, one watching
    // Perform again plays on (its taper's clock starts over); Cancel Action stops it.
    run(0.6);  // its cooldown
    CHECK(spec && spec->perform_elapsed > 6.5);
    use("ent_perform", 0, {});
    run(0.5);
    CHECK(spec && spec->performing && spec->perform_elapsed < 1.0);
    net::SpecialistRequest cancel;
    cancel.action = net::SpecialistRequest::cancel_action;
    vet_client.specialist_request(cancel);
    run(0.5);
    CHECK(spec && !spec->performing);

    // DNA from the wounded rat (the datapad's womp rat was seeded: there's no taming).
    use("bio_sample", rat, {});
    run(3.5);
    CHECK(spec && spec->samples.size() == 1 && spec->samples[0].template_id == "womp_rat");
    CHECK(spec && spec->companions.size() == 1 && spec->companions[0].template_id == "womp_rat");
    run(1.5);  // Sample DNA's cooldown (the tame used to fill it)
    // A creature that wanders out of reach mid-sample ends it then and there, not when the bar fills.
    server.respawn_npc(target, {4, 0, 0}, 0);
    use("bio_sample", target, {});
    run(1.0);
    CHECK(spec && spec->channel == "bio_sample");
    server.respawn_npc(target, {20, 0, 0}, 0);
    run(0.1);
    CHECK(spec && spec->channel.empty() && spec->samples.size() == 1);
    run(2.5);
    CHECK(spec && spec->samples.size() == 1);
    // Samples aren't items: one is destroyed from the datapad (an id not held does nothing).
    server.respawn_npc(target, {4, 0, 0}, 0);
    run(1.5);  // Sample DNA's cooldown
    use("bio_sample", target, {});
    run(3.5);
    CHECK(spec && spec->samples.size() == 2);
    if (spec && spec->samples.size() == 2) {
        const uint64_t kept = spec->samples[0].id, spare = spec->samples[1].id;
        act(vet_client, net::SpecialistRequest::discard_sample, int64_t(spare + 100));
        run(0.3);
        CHECK(spec->samples.size() == 2);
        act(vet_client, net::SpecialistRequest::discard_sample, int64_t(spare));
        run(0.3);
        CHECK(spec->samples.size() == 1 && spec->samples[0].id == kept);
        CHECK(vet_client.player_status().notice == "Destroyed the Womp Rat DNA sample");
    }

    // Fielded: one companion, an NPC at our side; our own shots don't hurt it.
    act(vet_client, net::SpecialistRequest::companion_summon, int64_t(spec ? spec->companions[0].id : 0));
    run(0.5);
    const auto companion = server.companion_of(me);
    CHECK(companion.has_value());
    const auto pet = companion ? server.npc_info(companion->entity) : std::nullopt;
    CHECK(pet && pet->actor_kind == 4 && pet->life == Life::alive);
    CHECK(vet_client.specialist().active_companion == (spec ? spec->companions[0].id : 0));
    CHECK(std::any_of(vet_client.field().companions.begin(), vet_client.field().companions.end(),
                      [&](const auto& c) { return c.second == me; }));
    // Named while out: the creature at our side takes the name (what pointing at it shows).
    act(vet_client, net::SpecialistRequest::companion_rename, int64_t(spec ? spec->companions[0].id : 0), 0, "Nibbles");
    run(0.3);
    CHECK(spec && spec->companions[0].name == "Nibbles");
    const auto named = companion ? server.npc_info(companion->entity) : std::nullopt;
    CHECK(named && named->name == "Nibbles");
    act(vet_client, net::SpecialistRequest::companion_dismiss, 0);
    run(0.3);
    CHECK(!server.companion_of(me));

    // An egg from the sample; hatched into the datapad.
    act(vet_client, net::SpecialistRequest::engineer_egg, int64_t(spec->samples[0].id));
    run(0.5);
    const auto egg = std::find_if(vet_client.items().begin(), vet_client.items().end(),
                                  [](const ItemInstance& i) { return i.def_id == "bio_creature_egg"; });
    CHECK(egg != vet_client.items().end() && spec->samples.empty());
    if (egg != vet_client.items().end()) {
        act(vet_client, net::SpecialistRequest::hatch_egg, 0, egg->id);
        run(0.5);
        CHECK(spec->companions.size() == 2 && spec->companions[1].origin == "hatched");
    }
    // Into a queued match with no Companion Slot set (the owner's report: a
    // companion couldn't be called there at all): the loadout takes the one
    // out at their side, else the datapad's first that can go; the slot,
    // once set, wins. (A match fields only what its loadout brought.)
    {
        const auto carried_companion = [&]() -> uint64_t {
            const std::vector<Loadout> los = server.build_player_loadouts(me);
            if (los.empty() || los[0].companion.empty()) return 0;
            const auto r = parse_companion(los[0].companion);
            return r ? r->id : 0;
        };
        CHECK(spec && spec->companions.size() == 2);
        if (spec && spec->companions.size() == 2) {
            const uint64_t first = spec->companions[0].id, second = spec->companions[1].id;
            CHECK(carried_companion() == first);  // none out: the datapad's first
            act(vet_client, net::SpecialistRequest::companion_summon, int64_t(second));
            run(0.5);
            CHECK(server.companion_of(me).has_value());
            CHECK(carried_companion() == second);  // the one out
            act(vet_client, net::SpecialistRequest::set_companion_slot, int64_t(first));
            run(0.3);
            CHECK(carried_companion() == first);  // the Companion Slot's
            act(vet_client, net::SpecialistRequest::set_companion_slot, 0);
            act(vet_client, net::SpecialistRequest::companion_dismiss, 0);
            run(0.3);
            CHECK(!server.companion_of(me));
        }
    }

    // The bazaar: the veteran lists a spare item; the buyer buys it.
    server.award_credits(buyer.entity_id(), 5000);
    run(0.2);
    const int64_t buyer_before = buyer.player_status().credits;
    const auto spare = std::find_if(vet_client.items().begin(), vet_client.items().end(), [](const ItemInstance& i) {
        return i.def_id == "bio_creature_egg" || i.def_id.starts_with("supply");
    });
    const ItemInstance* listed = nullptr;
    for (const ItemInstance& i : vet_client.items()) {
        bool equipped = false;
        for (const CharacterLoadout& cl : vet_client.char_loadouts()) {
            equipped = equipped || cl.primary_id == i.id || cl.sidearm_id == i.id || cl.secondary_id == i.id;
            for (const auto& [slot, id] : cl.gear_ids) equipped = equipped || id == i.id;
        }
        if (!equipped) {
            listed = &i;
            break;
        }
    }
    (void)spare;
    CHECK(listed != nullptr);
    if (listed != nullptr) {
        const std::string def_id = listed->def_id;
        const int64_t seller_before = vet_client.player_status().credits;
        const ItemInstance listed_item = *listed;
        const auto seller_merchant_xp = [&] {
            const auto* p = server.professions_of(me);
            return p ? profession_xp(*p, "merchant") : 0;
        };
        const int64_t seller_xp_before = seller_merchant_xp();
        act(vet_client, net::SpecialistRequest::bazaar_list, 1000, listed->id);
        run(0.5);
        CHECK(server.bazaar_listings().size() == 1);
        CHECK(vet_client.specialist().my_listings.size() == 1);
        act(buyer, net::SpecialistRequest::bazaar_browse, 0, 0, "");
        run(0.5);
        // The player's listing, among the general store's (the basics).
        uint64_t id = 0;
        size_t players = 0;
        for (const BazaarListing& l : buyer.specialist().bazaar) {
            if (l.id >= general_store_listing_base) {
                CHECK(l.seller_name == general_store_seller);
                continue;
            }
            id = l.id;
            ++players;
        }
        CHECK(players == 1);
        act(buyer, net::SpecialistRequest::bazaar_buy, int64_t(id));
        run(0.5);
        CHECK(server.bazaar_listings().empty());
        CHECK(buyer.player_status().credits == buyer_before - 1000);
        CHECK(vet_client.player_status().credits == seller_before + 1000 - bazaar_fee(1000, 100));
        CHECK(std::any_of(buyer.items().begin(), buyer.items().end(), [&](const ItemInstance& i) { return i.def_id == def_id; }));
        CHECK(!store.get_extra(0, "bazaar_sales").empty());
        // The seller's Merchant experience counts the price only up to twice
        // the item's reference value (docs/XP_BALANCE.md, Merchant).
        if (const ItemDef* sold_def = catalog.find(def_id); sold_def != nullptr) {
            const int64_t counted = trade_counted_price(*sold_def, listed_item, 1000);
            CHECK(counted <= 1000);
            CHECK(seller_merchant_xp() - seller_xp_before == std::max<int64_t>(80, counted));  // (1 a credit)
        }
    }

    // The general store: a basic at its price, never sold out, nobody paid,
    // and not a sale for the price trends. (The basic pistol is the CDEF.)
    const ItemDef* basic_pistol = catalog.find("wp_pistol_cdef");
    CHECK(basic_pistol != nullptr && basic_pistol->basic);
    if (basic_pistol != nullptr && basic_pistol->basic) {
        act(buyer, net::SpecialistRequest::bazaar_browse, 0, 0, "CDEF");
        run(0.5);
        const auto stocked = [&]() -> const BazaarListing* {
            for (const BazaarListing& l : buyer.specialist().bazaar) {
                if (l.id >= general_store_listing_base && l.item.def_id == "wp_pistol_cdef") return &l;
            }
            return nullptr;
        };
        CHECK(stocked() != nullptr && stocked()->price == basic_pistol->cost_credits);
        if (stocked() != nullptr) {
            const int64_t credits_before = buyer.player_status().credits;
            const std::string sales_before = store.get_extra(0, "bazaar_sales");
            const auto held = [&]() {
                return std::count_if(buyer.items().begin(), buyer.items().end(),
                                     [](const ItemInstance& i) { return i.def_id == "wp_pistol_cdef"; });
            };
            const auto held_before = held();
            const auto buyer_merchant_xp = [&] {
                const auto* p = server.professions_of(buyer.entity_id());
                return p ? profession_xp(*p, "merchant") : 0;
            };
            const int64_t xp_before = buyer_merchant_xp();
            const uint64_t store_id = stocked()->id;
            act(buyer, net::SpecialistRequest::bazaar_buy, int64_t(store_id));
            run(0.5);
            CHECK(buyer.player_status().credits == credits_before - basic_pistol->cost_credits);
            CHECK(buyer_merchant_xp() > xp_before);  // a vendor's buy: Merchant experience
            CHECK(held() == held_before + 1);
            CHECK(server.bazaar_listings().empty() && store.get_extra(0, "bazaar_sales") == sales_before);
            act(buyer, net::SpecialistRequest::bazaar_browse, 0, 0, "CDEF");
            run(0.5);
            CHECK(stocked() != nullptr);  // still there
        }
    }

    // Opting in to bounty hunters is saved with the character.
    act(buyer, net::SpecialistRequest::bounty_flag, 1);
    run(0.3);
    CHECK(buyer.specialist().bounty_flag);
    vet_client.disconnect();
    buyer.disconnect();
    run(0.3);
    const auto saved = store.find_by_name("Veteran");
    CHECK(saved && !store.get_extra(saved->id, "datapad").empty());
    const auto saved_buyer = store.find_by_name("Buyer");
    CHECK(saved_buyer && store.get_extra(saved_buyer->id, "bounty_flag") == "1");
    // Its Inspiration is kept, counting down only while it played.
    const auto kept = saved_buyer ? parse_inspiration(store.get_extra(saved_buyer->id, "inspiration")) : std::nullopt;
    CHECK(kept && kept->id == "insp_composure" && kept->remaining > 20 && kept->remaining < 70);
}

// Crafting orders at an artisan terminal (docs/PROFESSIONS.md): a Doctor
// takes one, and standing at the terminal with what it asks for (not in a
// loadout), hands it in for credits and Doctor experience.
void test_craft_orders(const std::filesystem::path& root, const SpecialistBook& book,
                       const ProfessionBook& professions, const ItemCatalog& catalog) {
    CraftingBook crafting;
    crafting.load_resources(root / "game" / "crafting" / "resources.ini");
    crafting.load_schematics(root / "game" / "crafting" / "schematics.ini");
    Heightfield ground{101, 2.0, -100, -100, std::vector<float>(101 * 101, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord medic = store.create("Medic", {0, 0, 0}, 0);
    const int64_t xp = professions.xp_for_level(60);
    store.save_professions(medic.id, std::vector<ProfessionProgress>{{"doctor", xp, 0}});
    store.set_extra(medic.id, "trained:doctor", "50");
    // Three of everything a Doctor makes, whatever the order asks for: their
    // own, and as many bought or looted (no crafter) and made by someone
    // else, which don't count (docs/XP_BALANCE.md, Part 6).
    const std::string own = with_item_json_field("{}", "crafter", std::to_string(medic.id));
    const std::string others = with_item_json_field("{}", "crafter", std::to_string(medic.id + 100));
    for (const SchematicDef& s : crafting.schematics()) {
        if (s.profession != "doctor") continue;
        for (int i = 0; i < 3; ++i) {
            for (const std::string& json : {own, std::string("{}"), others}) {
                store.grant_item(ItemInstance{0, medic.id, s.output_item, ItemGrade::standard, "", json});
            }
        }
    }
    const size_t held_before = store.list_items(medic.id).size();

    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink link{links, {2, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.crafting = &crafting;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    server.set_quests(&no_quests, {}, {{"Artisan Terminal", {2, 0, 0}, 3, "artisan"}});
    GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Medic"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            client.update(now);
        }
    };
    const auto act = [&](uint8_t action, int64_t amount, uint32_t target = 0) {
        net::SpecialistRequest r;
        r.action = action;
        r.amount = amount;
        r.target = target;
        client.specialist_request(r);
    };
    run(1.0);
    CHECK(client.status() == GameClient::Status::connected);
    client.use_mission_terminal(0);
    run(0.5);
    const auto& offers = server.job_offers_of(client.entity_id());
    const auto order = std::find_if(offers.begin(), offers.end(),
                                    [](const Job& c) { return c.kind == JobKind::craft_order; });
    CHECK(order != offers.end());
    if (order == offers.end()) return;
    CHECK(order->profession == "doctor" && order->needed >= 1 && order->needed <= 3 && order->quest.reward.credits > 0);
    const int needed = int(order->needed);
    const std::string ordered = order->item;
    const int64_t credits = client.player_status().credits;
    client.accept_quest(job_quest_id(order->id));
    run(1.0);
    // At the terminal, holding them: handed in at once.
    CHECK(server.jobs_of(client.entity_id()).empty());
    CHECK(client.player_status().credits > credits);
    // (Plus the rescue beacon everyone's given on joining, and the 2,000
    // standard rounds a character made before bug report 189 is given once.)
    CHECK(store.list_items(medic.id).size() == held_before + 2 - size_t(needed));
    // Only their own were handed in.
    const auto held = [&](const std::string& json) {
        int n = 0;
        for (const ItemInstance& i : store.list_items(medic.id)) {
            if (i.def_id == ordered && i.color_json == json) n += std::max(1, i.quantity);
        }
        return n;
    };
    CHECK(held(own) == 3 - needed && held("{}") == 3 && held(others) == 3);
    CHECK(store.get_extra(medic.id, standard_ammo_grant_key) == "1");
    const auto* mine = server.professions_of(client.entity_id());
    CHECK(mine && profession_xp(*mine, "doctor") > xp);
}

// Admin request 315: a crafting order's first step is making its items, its
// waypoint the nearest crafting station that makes them (of the right kind,
// following the player); once they hold them all (made ones carried
// already count), bringing them to the terminal. An order saved with the
// bringing alone still plays and pays.
void test_craft_order_making(const std::filesystem::path& root, const SpecialistBook& book,
                             const ProfessionBook& professions, const ItemCatalog& catalog) {
    CraftingBook crafting;
    crafting.load_resources(root / "game" / "crafting" / "resources.ini");
    crafting.load_schematics(root / "game" / "crafting" / "schematics.ini");
    Heightfield ground{101, 2.0, -100, -100, std::vector<float>(101 * 101, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const int64_t xp = professions.xp_for_level(100);
    const CharacterRecord medic = store.create("Maker", {0, 0, 0}, 0);
    store.save_professions(medic.id, std::vector<ProfessionProgress>{{"doctor", xp, 0}});
    store.set_extra(medic.id, "trained:doctor", "100");
    std::vector<MaterialStack> stocked;
    for (const ResourceDef& r : crafting.resources()) stocked.push_back({r.id, 100000});
    for (const ResourceDef& r : crafting.materials()) stocked.push_back({r.id, 100000});
    store.save_materials(medic.id, stocked);
    const CharacterRecord old_hand = store.create("Oldhand", {0, 0, 0}, 0);
    store.save_professions(old_hand.id, std::vector<ProfessionProgress>{{"doctor", xp, 0}});
    store.set_extra(old_hand.id, "trained:doctor", "100");

    const Vec3 terminal{60, 0, 0};
    const Vec3 food{-40, 0, 0}, far_food{-90, 0, -90};
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.crafting = &crafting;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    // (The weapon station's nearest, but a Doctor's work is done at a Food & Chemical one.)
    server.set_crafting(&crafting, {{"Weapon Station", {5, 0, 0}, 4, "weapon"},
                                    {"Food Station", food, 4, "food"},
                                    {"Far Food Station", far_food, 4, "food"}});
    server.set_quests(&no_quests, {}, {{"Artisan Terminal", terminal, 3, "artisan"}});
    double now = 0;
    const auto run = [&](GameClient& client, double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            client.update(now);
        }
    };
    const auto put = [&](const GameClient& who, Vec3 at) {
        MoveState s = *server.state_of(who.entity_id());
        s.position = at;
        server.set_state(who.entity_id(), s);
    };
    const auto info_of = [](const GameClient& client) -> std::optional<net::QuestInfo> {
        for (const net::QuestInfo& q : client.quests().active) {
            if (job_of_quest(q.id) != 0) return q;
        }
        return std::nullopt;
    };
    const auto flat = [](Vec3 a, Vec3 b) { return std::hypot(a.x - b.x, a.z - b.z); };

    std::string ordered;
    int needed = 0;
    {
        net::LoopbackLink link{links, {2, 1}};
        GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Maker"});
        run(client, 1.0);
        CHECK(client.status() == GameClient::Status::connected);
        // An order with no Mk or grade asked, for something the test can make.
        put(client, terminal);
        run(client, 0.3);
        std::optional<Job> order;
        for (int i = 0; i < 40 && !order; ++i) {
            client.use_mission_terminal(0);
            run(client, 0.3);
            for (const Job& j : server.job_offers_of(client.entity_id())) {
                const SchematicDef* sch = nullptr;
                for (const SchematicDef& s : crafting.schematics()) {
                    if (s.output_item == j.item && s.profession == j.profession && !s.blueprint) sch = &s;
                }
                if (j.kind == JobKind::craft_order && j.min_mark == 0 && j.min_grade == 0 && sch != nullptr &&
                    sch->droid.empty() && sch->component.empty() && !order) {
                    order = j;
                }
            }
        }
        CHECK(order.has_value());
        if (!order) return;
        needed = int(order->needed);
        ordered = order->item;
        // Two steps: the making, then the bringing.
        CHECK(order->quest.steps.size() == 2);
        if (order->quest.steps.size() != 2) return;
        CHECK(order->quest.steps[0].text.starts_with("Craft ") && order->quest.steps[0].count == needed &&
              !order->quest.steps[0].where);
        CHECK(order->quest.steps[1].text.starts_with("Bring ") && order->quest.steps[1].where &&
              flat(*order->quest.steps[1].where, terminal) < 0.01);
        const int64_t credits = client.player_status().credits;
        client.accept_quest(order->quest.id);
        run(client, 1.0);
        // The making shown, its waypoint the nearest Food & Chemical station (not the weapon one).
        std::optional<net::QuestInfo> q = info_of(client);
        CHECK(q && q->steps.size() == 1 && q->steps[0].starts_with("Craft ") && q->needed == needed && q->count == 0);
        CHECK(q && q->has_waypoint && flat(q->waypoint, food) < 0.01);
        // It follows them: by the far one, that's the nearest.
        put(client, far_food + Vec3{3, 0, 3});
        run(client, 1.0);
        q = info_of(client);
        CHECK(q && q->has_waypoint && flat(q->waypoint, far_food) < 0.01);
        // Made at the station: the bringing, to the terminal.
        put(client, food);
        run(client, 0.5);
        const SchematicDef* sch = nullptr;
        for (const SchematicDef& s : crafting.schematics()) {
            if (s.output_item == ordered && s.profession == "doctor" && !s.blueprint) sch = &s;
        }
        for (int i = 0; i < 10 && sch != nullptr; ++i) {
            const auto& jobs = server.jobs_of(client.entity_id());
            if (jobs.empty() || jobs.front().step == 1) break;
            client.craft_item(sch->id, crafting.auto_fill(*sch, stocked, AutoFillMode::best_stat), {}, 0, 1);
            run(client, 0.5);
        }
        CHECK(server.jobs_of(client.entity_id()).size() == 1);
        if (server.jobs_of(client.entity_id()).empty()) return;
        CHECK(server.jobs_of(client.entity_id()).front().step == 1);
        run(client, 0.5);
        q = info_of(client);
        CHECK(q && q->steps.size() == 2 && q->steps[1].starts_with("Bring ") && q->count == needed);
        CHECK(q && q->has_waypoint && flat(q->waypoint, terminal) < 0.01);
        CHECK(client.player_status().credits == credits);  // (not handed in away from the terminal)
        put(client, terminal);
        run(client, 1.0);
        CHECK(server.jobs_of(client.entity_id()).empty());
        CHECK(client.player_status().credits > credits);
        client.disconnect();
        run(client, 0.5);
    }
    // One saved before (the bringing alone), with the items made already.
    {
        Job old;
        old.kind = JobKind::craft_order;
        old.profession = "doctor";
        old.item = ordered;
        old.needed = needed;
        old.target_name = "Artisan Terminal";
        old.waypoint = terminal;
        old.radius = 5;
        old.quest.title = "Crafting Order: Old";
        old.quest.reward.credits = 100;
        QuestStep bring;
        bring.kind = QuestStepKind::event;
        bring.text = "Bring them to Artisan Terminal";
        bring.where = terminal;
        bring.radius = 5;
        bring.count = needed;
        old.quest.steps = {bring};
        store.set_extra(old_hand.id, std::string(job_extra), format_jobs(std::vector<Job>{old}));
        const std::string own = with_item_json_field("{}", "crafter", std::to_string(old_hand.id));
        for (int i = 0; i < needed; ++i) {
            store.grant_item(ItemInstance{0, old_hand.id, ordered, ItemGrade::standard, "", own});
        }
        net::LoopbackLink link{links, {3, 1}};
        GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Oldhand"});
        run(client, 1.0);
        CHECK(client.status() == GameClient::Status::connected);
        CHECK(server.jobs_of(client.entity_id()).size() == 1);
        if (server.jobs_of(client.entity_id()).empty()) return;
        CHECK(server.jobs_of(client.entity_id()).front().quest.steps.size() == 1 &&
              server.jobs_of(client.entity_id()).front().step == 0);
        const std::optional<net::QuestInfo> q = info_of(client);
        CHECK(q && q->has_waypoint && flat(q->waypoint, terminal) < 0.01 && q->count == needed);
        const int64_t credits = client.player_status().credits;
        put(client, terminal);
        run(client, 1.0);
        CHECK(server.jobs_of(client.entity_id()).empty());
        CHECK(client.player_status().credits > credits);
    }
}

// A Surveyor with Quick Extraction, Close Spacing, Twin Seams, Core Sample
// and Mother Lode: extractions in 4 s, 10 m apart; an artisan terminal's
// survey mission done at a far peak, with a second resource from the core.
void test_surveying(const std::filesystem::path& root, const SpecialistBook& book, const ProfessionBook& professions,
                    const ItemCatalog& catalog) {
    CraftingBook crafting;
    crafting.load_resources(root / "game" / "crafting" / "resources.ini");
    crafting.load_schematics(root / "game" / "crafting" / "schematics.ini");
    // Big enough for Tatooine's resource peaks.
    Heightfield ground{2001, 8.0, -8000, -8000, std::vector<float>(2001 * 2001, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord rec = store.create("Surveyor", {0, 0, 0}, 0);
    const int64_t master = professions.xp_for_level(100);
    store.save_professions(rec.id, std::vector<ProfessionProgress>{{"surveying", master, 0}});
    store.set_extra(rec.id, "perks:surveying",
                    "survey_quick_extraction,survey_close_spacing,survey_twin_seams,survey_core_sample,survey_mother_lode");
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink link{links, {2, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.crafting = &crafting;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    server.set_crafting(&crafting, {});
    server.set_quests(&no_quests, {}, {{"Artisan Terminal", {2, 0, 0}, 3, "artisan"}});
    GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Surveyor"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            client.update(now);
        }
    };
    const auto total = [&] {
        int64_t sum = 0;
        if (const auto* m = server.materials_of(client.entity_id())) {
            for (const MaterialStack& st : *m) sum += st.amount;
        }
        return sum;
    };
    const auto move_to = [&](double x, double z) {
        MoveState s = *server.state_of(client.entity_id());
        s.position = {x, 0, z};
        server.set_state(client.entity_id(), s);
        run(0.5);
    };
    run(1.0);
    CHECK(client.status() == GameClient::Status::connected);
    // A survey mission from the terminal: a master's asks for 85% (less if
    // the kind's richest peak is poorer).
    client.use_mission_terminal(0);
    run(0.5);
    std::vector<Job> surveys;
    for (const Job& c : server.job_offers_of(client.entity_id())) {
        if (c.kind == JobKind::survey && c.profession == "surveying") surveys.push_back(c);
    }
    CHECK(surveys.size() == 2);
    if (surveys.empty()) return;
    const Job mission = surveys[0];
    CHECK(mission.profession == "surveying" && mission.needed <= 0.85 + 1e-4 && mission.needed >= 0.2 - 1e-4 && mission.quest.reward.credits > 0);
    const auto cat = resource_category_from_name(mission.item);
    CHECK(cat.has_value() && *cat != ResourceCategory::flora);
    if (!cat) return;
    client.accept_quest(job_quest_id(mission.id));
    run(0.5);
    CHECK(server.jobs_of(client.entity_id()).size() == 1);

    // Quick Extraction: done in 4 s (not 6), out past the town's edge. It's
    // seen under way (surveying: Galaxies' survey animation, over and over),
    // and not after.
    move_to(60, 0);
    client.gather_extract(*cat);
    run(1.0);
    const auto surveying = [&] {
        for (const net::FieldAction& a : client.field().actions) {
            if (a.entity == client.entity_id()) return a.ongoing ? a.action : "(over)";
        }
        return std::string();
    };
    CHECK(surveying() == "survey_" + std::string(resource_category_name(*cat)));
    run(3.4);
    CHECK(surveying() != "survey_" + std::string(resource_category_name(*cat)));
    const int64_t first = total();
    CHECK(first > 0);
    // Close Spacing: 12 m on is fresh ground.
    move_to(72, 0);
    client.gather_extract(*cat);
    run(4.4);
    CHECK(total() > first);
    CHECK(server.jobs_of(client.entity_id()).size() == 1);  // (not rich enough here)

    // At the richest peak of its kind, far from the terminal: the mission's done.
    const ResourceDef* peak = nullptr;
    double best = 0;
    for (const ResourceDef& r : crafting.resources()) {
        if (r.category != *cat) continue;
        const double c = crafting.concentration_at(r, r.peak_x, r.peak_z);
        if (c > best) {
            best = c;
            peak = &r;
        }
    }
    CHECK(peak != nullptr && best >= mission.needed);
    if (peak == nullptr) return;
    move_to(peak->peak_x, peak->peak_z);
    const int64_t credits = client.player_status().credits;
    std::set<std::string> kinds_before;
    for (const MaterialStack& st : *server.materials_of(client.entity_id())) kinds_before.insert(st.resource_id);
    client.gather_extract(*cat);
    run(4.4);
    run(1.0);
    CHECK(server.jobs_of(client.entity_id()).empty());
    CHECK(client.player_status().credits > credits);
    // Core Sample: another kind with it, where there's any.
    bool other_here = false;
    for (const ResourceCategory c2 : {ResourceCategory::mineral, ResourceCategory::chemical, ResourceCategory::gas,
                                      ResourceCategory::water}) {
        if (c2 == *cat) continue;
        const auto [r2, conc2] = crafting.best_resource_at(c2, peak->peak_x, peak->peak_z);
        other_here = other_here || (r2 != nullptr && conc2 > 0);
    }
    std::set<std::string> kinds_after;
    for (const MaterialStack& st : *server.materials_of(client.entity_id())) kinds_after.insert(st.resource_id);
    CHECK(!other_here || kinds_after.size() >= kinds_before.size() + 1);
}

// A Forager with Quick Hands, Big Game, Harvest Contracts, Lush Patches and
// Field Dresser: flora in 4 s; kills harvested where they fall, twice from a
// big one; a body harvested held still; a harvest mission counting only
// what's harvested after taking it.
void test_foraging(const std::filesystem::path& root, const SpecialistBook& book, const ProfessionBook& professions,
                   const ItemCatalog& catalog) {
    CraftingBook crafting;
    crafting.load_resources(root / "game" / "crafting" / "resources.ini");
    crafting.load_schematics(root / "game" / "crafting" / "schematics.ini");
    Heightfield ground{401, 2.0, -400, -400, std::vector<float>(401 * 401, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord rec = store.create("Forager", {0, 0, 0}, 0);
    store.save_professions(rec.id, std::vector<ProfessionProgress>{{"foraging", professions.xp_for_level(100), 0}});
    store.set_extra(rec.id, "perks:foraging",
                    "forage_quick_hands,forage_big_game,forage_harvest_contracts,forage_lush_patches,forage_field_dresser");
    // A vault already full of organics (every creature class): none of it
    // counts for a harvest mission.
    std::vector<MaterialStack> vault;
    for (const ResourceDef& r : crafting.materials()) {
        if (r.category == ResourceCategory::organic) vault.push_back({r.id, 100});
    }
    store.save_materials(rec.id, vault);
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink link{links, {2, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.crafting = &crafting;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    server.set_crafting(&crafting, {});
    server.set_quests(&no_quests, {}, {{"Artisan Terminal", {2, 0, 0}, 3, "artisan"}});
    GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Forager"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            client.update(now);
        }
    };
    // (By id, or by type: a harvest mission asks for "hide", docs/MATERIALS.md.)
    const auto held = [&](const std::string& id) {
        int64_t n = 0;
        if (const auto* m = server.materials_of(client.entity_id())) {
            for (const MaterialStack& st : *m) {
                const ResourceDef* r = crafting.find_resource(st.resource_id);
                if (id.empty() || st.resource_id == id || (r != nullptr && crafting.resource_has_type(*r, id))) n += st.amount;
            }
        }
        return n;
    };
    // A creature of so much health, killed by the forager.
    const auto hunt = [&](double health) {
        GameServer::NpcCombatSpec beast;
        beast.actor_kind = 2;
        beast.max_health = health;
        beast.hit_radius = 1.0;
        beast.hit_height = 2.0;
        const uint32_t e = server.add_combat_npc("Beast", {4, 0, 4}, 0, 1, beast);
        server.npc_melee(client.entity_id(), e, 1e6, DamageType::laser);
        run(0.3);
    };
    run(1.0);
    CHECK(client.status() == GameClient::Status::connected);
    // Quick Hands: flora in 4 s.
    const int64_t before_flora = held("");
    client.gather_extract(ResourceCategory::flora);
    run(4.4);
    CHECK(held("") > before_flora);

    // Field Dresser and Big Game: harvested where they fall, twice from a big one.
    int64_t total = held("");
    hunt(500);
    const int64_t small = held("") - total;
    total = held("");
    hunt(1200);
    const int64_t big = held("") - total;
    CHECK(small > 0 && big == 2 * small);

    // One harvest gives all a body has, split by how much of each, the total
    // what one harvest gave before (admin report 367: a Tempest Rill gave only
    // carnivore meat). A master Forager without Field Skinning: 4 + 100 / 12.
    {
        const int64_t one_harvest = std::max<int64_t>(3, 4 + 100 / 12);
        CHECK(small == one_harvest);
        CHECK((split_harvest(5, {35, 20, 15}) == std::vector<int64_t>{3, 1, 1}));
        CHECK((split_harvest(12, {35, 20, 15}) == std::vector<int64_t>{6, 3, 3}));
        CHECK((split_harvest(3, {50, 1, 1}) == std::vector<int64_t>{1, 1, 1}));     // one of each at least
        CHECK((split_harvest(2, {50, 1, 1}) == std::vector<int64_t>{2, 0, 0}));     // not enough to go round
        CHECK((split_harvest(7, {50}) == std::vector<int64_t>{7}));                 // insect meat only: all of it
        CHECK((split_harvest(0, {35, 20}) == std::vector<int64_t>{0, 0}));
        server.npc_body = [](uint32_t) {
            return std::vector<BodyResource>{{"meat_carnivore", 35}, {"hide_bristley", 20}, {"bone_mammal", 15}};
        };
        const int64_t meat = held("meat_carnivore"), hide = held("hide_bristley"), bone = held("bone_mammal");
        total = held("");
        hunt(500);
        CHECK(held("meat_carnivore") - meat == 6 && held("hide_bristley") - hide == 3 && held("bone_mammal") - bone == 3);
        CHECK(held("") - total == one_harvest);
        // Insects: their meat, all of it.
        server.npc_body = [](uint32_t) { return std::vector<BodyResource>{{"meat_insect", 50}}; };
        const int64_t insect = held("meat_insect");
        total = held("");
        hunt(500);
        CHECK(held("meat_insect") - insect == one_harvest && held("") - total == one_harvest);
        server.npc_body = nullptr;
    }

    // A creature's remains harvested from its body: the droid's salvage
    // channel (bug report 157), held still, nothing till it's done, then the haul.
    {
        const auto flat = [](Vec3 a, Vec3 b) { return std::hypot(a.x - b.x, a.z - b.z); };
        GameServer::NpcCombatSpec beast;
        beast.actor_kind = 2;
        beast.max_health = 500;
        const uint32_t rat = server.add_combat_npc("Womp Rat", {150, 0, 150}, 0, 1, beast);
        const Vec3 here = server.state_of(client.entity_id())->position;
        server.set_corpse_loot(rat, client.entity_id(), "Womp Rat", here + Vec3{1, 0, 0}, {{0, "wp_rifle_e11"}});
        run(0.2);
        total = held("");
        client.harvest_corpse(rat);
        run(0.5);
        CHECK(client.specialist().channel == creature_channel && held("") == total);
        GameClient::Controls go;
        go.forward = 1;
        go.sprint = true;
        client.set_input(go);
        run(1.5);
        CHECK(flat(server.state_of(client.entity_id())->position, here) < 0.5 &&
              client.specialist().channel == creature_channel);
        CHECK(held("") == total);
        run(corpse_channel_time);
        CHECK(client.specialist().channel.empty() && held("") > total);
        client.set_input({});
        run(0.5);
        MoveState back = *server.state_of(client.entity_id());  // (back by the terminal)
        back.position = here;
        back.velocity = {};
        server.set_state(client.entity_id(), back);
        run(0.5);
    }

    // The terminal's missions: a flora survey and a harvest, both Foraging's.
    client.use_mission_terminal(0);
    run(0.5);
    std::optional<Job> harvest;
    bool flora_survey = false;
    for (const Job& c : server.job_offers_of(client.entity_id())) {
        if (c.kind == JobKind::harvest) harvest = c;
        flora_survey = flora_survey || (c.kind == JobKind::survey && c.item == "flora" && c.profession == "foraging");
    }
    CHECK(flora_survey && harvest.has_value());
    if (!harvest) return;
    CHECK(harvest->profession == "foraging" && near(harvest->needed, 65, 1e-6));  // (a master's: tier 5)
    client.accept_quest(job_quest_id(harvest->id));
    run(1.0);
    // At the terminal with a vault full of it: not done (it's from before).
    CHECK(server.jobs_of(client.entity_id()).size() == 1 && held(harvest->item) >= 100);
    const int64_t credits = client.player_status().credits;
    for (int i = 0; i < 40 && !server.jobs_of(client.entity_id()).empty(); ++i) hunt(1200);
    CHECK(server.jobs_of(client.entity_id()).empty());
    CHECK(client.player_status().credits > credits);
}

// A Salvager with Tinkerer, Reclaimer, Salvage Contracts, Wreck Diver and
// Battlefield Scavenger: a Mk V Fine rifle breaks down into more than a
// plain one and gives its module back; a droid salvaged where it falls, a
// corsair not at all; a droid's remains salvaged held still; a guarded wreck
// salvaged once its gang is down, held still at it.
void test_salvaging(const std::filesystem::path& root, const SpecialistBook& book, const ProfessionBook& professions,
                    const ItemCatalog& catalog) {
    CraftingBook crafting;
    crafting.load_resources(root / "game" / "crafting" / "resources.ini");
    crafting.load_schematics(root / "game" / "crafting" / "schematics.ini");
    Heightfield ground{801, 2.0, -800, -800, std::vector<float>(801 * 801, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord rec = store.create("Salvager", {0, 0, 0}, 0);
    store.save_professions(rec.id, std::vector<ProfessionProgress>{{"salvaging", professions.xp_for_level(100), 0}});
    store.set_extra(rec.id, "perks:salvaging",
                    "salvage_tinkerer,salvage_reclaimer,salvage_contracts,salvage_wreck_diver,salvage_battlefield_scavenger");
    const ItemInstance plain = store.grant_item({0, rec.id, "wp_rifle_e11"});
    const ItemInstance fine = store.grant_item(
        {0, rec.id, "wp_rifle_e11", ItemGrade::fine, "", "{\"mods\":\"mod_precision_barrel\"}", 1, 5});
    const ItemInstance anothers = store.grant_item(
        {0, rec.id, "wp_rifle_e11", ItemGrade::standard, "", with_item_json_field("{}", "crafter", std::to_string(rec.id + 7))});
    const ItemInstance own = store.grant_item(
        {0, rec.id, "wp_rifle_e11", ItemGrade::standard, "", with_item_json_field("{}", "crafter", std::to_string(rec.id))});
    const ItemInstance bought =
        store.grant_item({0, rec.id, "wp_rifle_e11", ItemGrade::standard, "", with_item_json_field("{}", "bought", "1")});
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink link{links, {2, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.crafting = &crafting;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    server.set_crafting(&crafting, {});
    server.set_quests(&no_quests, {}, {{"Artisan Terminal", {2, 0, 0}, 3, "artisan"}});
    GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Salvager"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            client.update(now);
        }
    };
    const auto vault = [&] {
        int64_t n = 0;
        if (const auto* m = server.materials_of(client.entity_id())) {
            for (const MaterialStack& st : *m) n += st.amount;
        }
        return n;
    };
    const auto holds = [&](const char* def_id) {
        return std::any_of(client.items().begin(), client.items().end(), [&](const ItemInstance& i) { return i.def_id == def_id; });
    };
    run(1.0);
    CHECK(client.status() == GameClient::Status::connected);
    // Reclaimer: Mk V and Fine count (1.75 x 1.5); Tinkerer: the barrel back.
    int64_t before = vault();
    client.salvage_item(plain.id);
    run(0.5);
    const int64_t from_plain = vault() - before;
    before = vault();
    CHECK(!holds("mod_precision_barrel"));
    client.salvage_item(fine.id);
    run(0.5);
    const int64_t from_fine = vault() - before;
    CHECK(from_plain > 0 && from_fine >= from_plain * 2);
    CHECK(holds("mod_precision_barrel"));
    // Its experience: in full for what dropped or someone else made; the 10%
    // floor for your own craft or what a vendor sold (docs/XP_BALANCE.md, Part 6).
    const auto salvage_xp = [&](uint64_t id) {
        const auto* p = server.professions_of(client.entity_id());
        const int64_t xp_before = p ? profession_xp(*p, "salvaging") : 0;
        client.salvage_item(id);
        run(0.5);
        p = server.professions_of(client.entity_id());
        return (p ? profession_xp(*p, "salvaging") : 0) - xp_before;
    };
    const int64_t full = salvage_xp(anothers.id);
    CHECK(full > 0);
    CHECK(salvage_xp(own.id) == xp_floor(full));
    CHECK(salvage_xp(bought.id) == xp_floor(full));
    // The notice doesn't say so (report 327: an unneeded line in the left rail).
    CHECK(client.player_status().notice.find("little experience") == std::string::npos);

    const auto flat_distance = [](Vec3 a, Vec3 b) { return std::hypot(a.x - b.x, a.z - b.z); };
    // Droids' remains are Salvaging's (by their template); people's are no one's.
    CHECK(mechanical_look("object/mobile/shared_battle_droid.iff") && mechanical_look("object/mobile/shared_probot.iff") &&
          mechanical_look("object/mobile/shared_r2.iff") && mechanical_look("object/mobile/shared_dark_trooper.iff") &&
          mechanical_look("override:characters/cis_inf_bdroid/cis_inf_bdroid.gltf?index_texture_1=3"));
    CHECK(!mechanical_look("object/mobile/shared_dressed_droidengineer_trainer_human_male_01.iff") &&
          !mechanical_look("object/mobile/shared_rancor.iff") && !mechanical_look("object/mobile/shared_ronto.iff") &&
          !mechanical_look("object/mobile/shared_stormtrooper.iff"));
    server.set_looks({"object/mobile/shared_battle_droid.iff"});  // (look 1)

    // Battlefield Scavenger: a droid salvaged where it falls; a corsair isn't salvaged at all.
    GameServer::NpcCombatSpec outlaw;
    outlaw.actor_kind = 3;
    outlaw.max_health = 200;
    before = vault();
    const uint32_t corsair = server.add_combat_npc("Canyon Corsair", {4, 0, 4}, 0, 0, outlaw);
    server.npc_melee(client.entity_id(), corsair, 1e6, DamageType::laser);
    run(0.5);
    CHECK(vault() == before);
    const uint32_t b1 = server.add_combat_npc("Battle Droid", {4, 0, -4}, 0, 1, outlaw);
    server.npc_melee(client.entity_id(), b1, 1e6, DamageType::laser);
    run(0.5);
    CHECK(vault() > before);

    // A humanoid's body: nothing to salvage (its gear is its salvage).
    const Vec3 here = server.state_of(client.entity_id())->position;
    server.set_corpse_loot(corsair, client.entity_id(), "Canyon Corsair", here, {{0, "wp_rifle_e11"}});
    run(0.2);
    CHECK(std::any_of(client.corpses().begin(), client.corpses().end(), [&](const net::CorpseLootState& c) {
        return c.entity_id == corsair && c.remains == net::Remains::none;
    }));
    before = vault();
    client.harvest_corpse(corsair);
    run(0.5);
    CHECK(vault() == before && client.specialist().channel.empty());

    // A droid's remains: a channel that holds the salvager still, then the haul.
    const uint32_t b2 = server.add_combat_npc("Battle Droid", here + Vec3{1, 0, 0}, 0, 1, outlaw);
    server.set_corpse_loot(b2, client.entity_id(), "Battle Droid", here + Vec3{1, 0, 0}, {{0, "wp_rifle_e11"}});
    run(0.2);
    client.harvest_corpse(b2);
    run(0.5);
    CHECK(client.specialist().channel == droid_channel);
    GameClient::Controls go;
    go.forward = 1;
    go.sprint = true;
    client.set_input(go);
    run(1.5);
    const Vec3 held = server.state_of(client.entity_id())->position;
    CHECK(flat_distance(held, here) < 0.5 && client.specialist().channel == droid_channel);
    CHECK(vault() == before);
    run(corpse_channel_time);
    CHECK(client.specialist().channel.empty() && vault() > before);
    client.set_input({});
    run(0.5);
    // Free again once it's done.
    client.set_input(go);
    run(1.0);
    CHECK(flat_distance(server.state_of(client.entity_id())->position, held) > 1.0);
    client.set_input({});
    run(0.5);
    {
        MoveState back = *server.state_of(client.entity_id());  // (back by the terminal)
        back.position = here;
        server.set_state(client.entity_id(), back);
        run(0.5);
    }

    // A wreck mission: its gang first, then 5 s at the wreck (Wreck Diver).
    client.use_mission_terminal(0);
    run(0.5);
    std::optional<Job> wreck;
    for (const Job& c : server.job_offers_of(client.entity_id())) {
        if (c.kind == JobKind::salvage_site) wreck = c;
    }
    CHECK(wreck.has_value());
    if (!wreck) return;
    CHECK(wreck->profession == "salvaging" && wreck->quest.reward.credits > 0);
    client.accept_quest(job_quest_id(wreck->id));
    run(0.5);
    std::vector<uint32_t> gang;
    for (const uint32_t e : server.npcs()) {
        const auto info = server.npc_info(e);
        if (info && info->life == Life::alive && info->actor_kind == 3) gang.push_back(e);
    }
    CHECK(gang.size() >= 3);
    MoveState s = *server.state_of(client.entity_id());
    s.position = {wreck->waypoint.x, 0, wreck->waypoint.z};
    server.set_state(client.entity_id(), s);
    run(0.5);
    // In the journal: its gang first (their names marked, about the wreck).
    const auto salvage_quest = [&]() -> std::optional<net::QuestInfo> {
        for (const net::QuestInfo& q : client.quests().active) {
            if (q.id == job_quest_id(wreck->id)) return q;
        }
        return std::nullopt;
    };
    auto shown = salvage_quest();
    CHECK(shown && shown->step == 0 && shown->has_waypoint && shown->area_radius > 0 && !shown->targets.empty() &&
          shown->objects.empty());
    // The wreck is the quest's second step's object: no use before its gang's down.
    client.use_quest_object(job_quest_id(wreck->id), 0);
    run(0.5);
    CHECK(client.specialist().channel.empty());  // (the gang's still up)
    for (const uint32_t e : gang) server.npc_melee(client.entity_id(), e, 1e6, DamageType::laser);
    run(0.5);
    shown = salvage_quest();
    CHECK(shown && shown->step == 1 && shown->objects.size() == 1 && shown->objects[0].look == wreck_looks &&
          shown->has_waypoint);
    const int64_t credits = client.player_status().credits;
    before = vault();
    client.use_quest_object(job_quest_id(wreck->id), 0);
    run(1.0);
    CHECK(client.specialist().channel == "salvage_site");
    // Held at the wreck the while.
    const Vec3 at_wreck = server.state_of(client.entity_id())->position;
    client.set_input(go);
    run(1.0);
    CHECK(flat_distance(server.state_of(client.entity_id())->position, at_wreck) < 0.5);
    client.set_input({});
    run(4.0);
    CHECK(server.jobs_of(client.entity_id()).empty());
    CHECK(client.player_status().credits > credits && vault() > before);
}

// Bug report 193: a wreck mission's wreck inside a city battle's area while
// the battle forms. The server used to drop every quest request from in the
// area without a word, so "Press E to use the wreck" did nothing. Now the
// town's terminal says it's closed, the wreck says its guards come first,
// then salvages once they're down, and a second press says it's under way.
void test_wreck_in_city_battle(const std::filesystem::path& root, const SpecialistBook& book,
                               const ProfessionBook& professions, const ItemCatalog& catalog) {
    CraftingBook crafting;
    crafting.load_resources(root / "game" / "crafting" / "resources.ini");
    crafting.load_schematics(root / "game" / "crafting" / "schematics.ini");
    Heightfield ground{801, 2.0, -800, -800, std::vector<float>(801 * 801, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord rec = store.create("Diver", {0, 0, 0}, 0);
    store.save_professions(rec.id, std::vector<ProfessionProgress>{{"salvaging", professions.xp_for_level(100), 0}});
    store.set_extra(rec.id, "perks:salvaging",
                    "salvage_tinkerer,salvage_reclaimer,salvage_contracts,salvage_wreck_diver,salvage_battlefield_scavenger");
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink link{links, {2, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.crafting = &crafting;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    server.set_crafting(&crafting, {});
    server.set_quests(&no_quests, {}, {{"Artisan Terminal", {2, 0, 0}, 3, "artisan"}});
    GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Diver"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            client.update(now);
        }
    };
    const auto vault = [&] {
        int64_t n = 0;
        if (const auto* m = server.materials_of(client.entity_id())) {
            for (const MaterialStack& st : *m) n += st.amount;
        }
        return n;
    };
    const auto put = [&](Vec3 at) {
        MoveState s = *server.state_of(client.entity_id());
        s.position = at;
        server.set_state(client.entity_id(), s);
    };
    const auto notice = [&] { return client.player_status().notice; };
    run(1.0);
    CHECK(client.status() == GameClient::Status::connected);
    // The wreck mission, taken before the battle (its gang about the wreck).
    client.use_mission_terminal(0);
    run(0.5);
    std::optional<Job> wreck;
    for (const Job& c : server.job_offers_of(client.entity_id())) {
        if (c.kind == JobKind::salvage_site) wreck = c;
    }
    CHECK(wreck.has_value());
    if (!wreck) return;
    client.accept_quest(job_quest_id(wreck->id));
    run(0.5);
    CHECK(server.jobs_of(client.entity_id()).size() == 1);
    std::vector<uint32_t> gang;
    for (const uint32_t e : server.npcs()) {
        const auto info = server.npc_info(e);
        if (info && info->life == Life::alive && info->actor_kind == 3) gang.push_back(e);
    }
    CHECK(gang.size() >= 3);
    // A city battle forming round the wreck, its area out past the terminal.
    const Vec3 at_wreck{wreck->waypoint.x, 0, wreck->waypoint.z};
    CityBattleSetup setup;
    setup.town_name = "Testville";
    setup.center = at_wreck;
    setup.area_radius = std::hypot(at_wreck.x - 2.0, at_wreck.z) + 20;
    CommandPost post;
    post.name = "cp";
    post.label = "Post";
    post.position = at_wreck + Vec3{30, 0, 0};
    post.radius = 8;
    setup.posts = {post};
    for (size_t i = 0; i < setup.staging.size(); ++i) setup.staging[i] = at_wreck + Vec3{double(i) * 10.0, 0, 40};
    setup.tickets = 50;
    setup.warning = 600;  // (forming all through)
    server.start_city_battle(setup);
    run(0.5);
    CHECK(server.city_battle() && server.city_battle()->state().phase == CityPhase::forming);
    CHECK(server.war_zone({0, 0, 0}) && server.war_zone(at_wreck));
    // The town's terminal is closed, and says so.
    client.use_mission_terminal(0);
    run(0.5);
    CHECK(notice() == "The town's services are closed during the battle.");
    // At the wreck, its gang still up: said, no salvage.
    put(at_wreck);
    run(0.5);
    const auto salvage_step = [&]() -> int {
        for (const net::QuestInfo& q : client.quests().active) {
            if (q.id == job_quest_id(wreck->id)) return int(q.step);
        }
        return -1;
    };
    CHECK(salvage_step() == 0);
    client.use_quest_object(job_quest_id(wreck->id), 0);
    run(0.5);
    CHECK(client.specialist().channel.empty() && notice() == "Deal with the wreck's guards first");
    // Its gang down: the wreck's step, and E at it salvages.
    for (const uint32_t e : gang) server.npc_melee(client.entity_id(), e, 1e6, DamageType::laser);
    run(0.5);
    CHECK(salvage_step() == 1);
    CHECK(server.city_battle() && server.city_battle()->state().phase == CityPhase::forming);
    const int64_t credits = client.player_status().credits;
    const int64_t before = vault();
    client.use_quest_object(job_quest_id(wreck->id), 0);
    run(0.5);
    CHECK(client.specialist().channel == "salvage_site" && notice() == "Salvaging the wreck: hold still");
    // Pressed again while it's under way: said, and still salvaging.
    const uint16_t said = client.player_status().notice_id;
    client.use_quest_object(job_quest_id(wreck->id), 0);
    run(0.5);
    CHECK(client.specialist().channel == "salvage_site" && notice() == "Salvaging the wreck: hold still" &&
          client.player_status().notice_id != said);
    // (Wreck Diver: half the time.)
    run(wreck_salvage_time / 2 + 1.0);
    CHECK(client.specialist().channel.empty());
    CHECK(server.jobs_of(client.entity_id()).empty());
    CHECK(client.player_status().credits > credits && vault() > before);
}

// A Weaponsmith (docs/PERKS.md): the crafting keys' arithmetic; Ammo Press
// (a C-22 and ammunition doubled), Focused Experimentation and Ahead of the
// Curve (Mk IX at 85) at a crafting station; a crafting order at a Mk or grade
// only taking what meets it; a supply run handed in at the far terminal.
void test_weaponsmith(const std::filesystem::path& root, const SpecialistBook& book, const ProfessionBook& professions,
                      const ItemCatalog& catalog) {
    CHECK(craft_material_amount(10, 4, 0) == 20 && craft_material_amount(10, 4, 0, 0.15) == 16);
    CHECK(std::abs(focus_material_mult(100, 0.5) - 5.5) < 1e-9 && std::abs(focus_material_mult(100) - 10.0) < 1e-9);
    CHECK(craft_max_mark(85) == 8 && craft_max_mark(85, 1) == 9 && craft_max_mark(100, 1) == max_mark);
    const std::vector<std::string> ids{"wsmith_ammo_press", "wsmith_gunsmiths_modules", "wsmith_efficient_tooling",
                                       "wsmith_focused_experimentation", "wsmith_ahead_of_the_curve"};
    const std::span<const std::string> known(ids);
    CHECK(perk_bonus(professions, known, "ammo_batch") == 1.0 &&
          std::abs(perk_bonus(professions, known, "socket_extra") - 0.15) < 1e-9);
    CHECK(std::abs(perk_bonus(professions, known, "mark_cost") - 0.1) < 1e-9);
    CHECK(perk_bonus(professions, known, "focus_cost") == 0.5 && perk_bonus(professions, known, "mark_above") == 1.0);
    // Socket Craft (docs/AUGMENTS.md): one more socket, sometimes: 3 sockets
    // 1.75% at no focus (1% without).
    CHECK(std::abs(socket_odds(0, 0.15)[3] - 0.0175) < 1e-9 && std::abs(socket_odds(0)[3] - 0.01) < 1e-9);

    CraftingBook crafting;
    crafting.load_resources(root / "game" / "crafting" / "resources.ini");
    crafting.load_schematics(root / "game" / "crafting" / "schematics.ini");
    Heightfield ground{801, 2.0, -800, -800, std::vector<float>(801 * 801, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord rec = store.create("Gunsmith", {0, 0, 0}, 0);
    store.save_professions(rec.id, std::vector<ProfessionProgress>{{"weaponsmith", professions.xp_for_level(85), 0}});
    store.set_extra(rec.id, "perks:weaponsmith",
                    "wsmith_thrifty_gunsmith,wsmith_ammo_press,wsmith_gunsmiths_modules,wsmith_focused_experimentation,"
                    "wsmith_ahead_of_the_curve");
    std::vector<MaterialStack> stocked;
    for (const ResourceDef& r : crafting.resources()) stocked.push_back({r.id, 5000});
    for (const ResourceDef& r : crafting.materials()) stocked.push_back({r.id, 5000});  // (creature classes, component batches)
    store.save_materials(rec.id, stocked);
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink link{links, {2, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.crafting = &crafting;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    config.job_offer_window = 0;  // (offers drawn afresh: it looks through many)
    GameServer server(srv_link, world, config, &store);
    server.set_crafting(&crafting, {{"Crafting Station", {0, 0, 0}, 6.0, "general"}});
    server.set_quests(&no_quests, {},
                      {{"Artisan Terminal", {2, 0, 0}, 3, "artisan"}, {"Far Artisan Terminal", {600, 0, 0}, 3, "artisan"}});
    GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Gunsmith"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            client.update(now);
        }
    };
    const auto held = [&](std::string_view def_id) {
        int n = 0;
        for (const ItemInstance& i : client.items()) {
            if (i.def_id == def_id) n += std::max(1, i.quantity);
        }
        return n;
    };
    const auto vault = [&] {
        int64_t n = 0;
        for (const MaterialStack& st : client.crafting().materials) n += st.amount;
        return n;
    };
    run(1.0);
    CHECK(client.status() == GameClient::Status::connected);

    // Ammo Press: a C-22 comes out two, 100 cells come out 200.
    const auto craft = [&](const char* id, int focus, int mark) {
        const SchematicDef* sch = crafting.find_schematic(id);
        CHECK(sch != nullptr);
        if (sch == nullptr) return;
        client.craft_item(sch->id, crafting.auto_fill(*sch, stocked, AutoFillMode::best_stat), {}, focus, 1, mark);
        run(0.5);
    };
    const int grenades = held("wp_grenade_c22");  // (a new character's own)
    craft("sch_wp_grenade_c22", 0, 0);
    CHECK(held("wp_grenade_c22") == grenades + 2);
    craft("sch_ammo_tibanna_burning", 0, 0);
    {
        const SchematicDef* cells = crafting.find_schematic("sch_ammo_tibanna_burning");
        const auto filled = crafting.auto_fill(*cells, stocked, AutoFillMode::best_stat);
        const int rounds = ammo_yield(200, crafting.preview_craft(*cells, filled, 0, 1, 0).material_score);
        CHECK(rounds >= 160 && rounds <= 240 && held("ammo_tibanna_burning") == rounds);
    }
    // Ahead of the Curve: Mk IX at 85, not Mk X. Full focus at half the
    // extra (5.5x), Thrifty's 20% off: a CDEF's 3 metal at Mk IX are 44, and
    // its reactive gas, power handler and barrel 18 each. (The CDEF is the
    // basic pistol every Weaponsmith knows; the D-18 is a blueprint now.)
    craft("sch_wp_pistol_cdef", 0, 10);
    CHECK(held("wp_pistol_cdef") == 0);
    const int64_t before = vault();
    craft("sch_wp_pistol_cdef", 100, 9);
    CHECK(held("wp_pistol_cdef") == 1);
    CHECK(std::any_of(client.items().begin(), client.items().end(),
                      [](const ItemInstance& i) { return i.def_id == "wp_pistol_cdef" && i.mark == 9; }));
    CHECK(before - vault() == 44 + 3 * 18);

    // Orders: one asking a Mk (and no grade) or better, asked for again until one does.
    const auto ask = [&] {
        client.use_mission_terminal(0);
        run(0.3);
    };
    const auto accept = [&](const Job& c) {
        client.accept_quest(job_quest_id(c.id));
        run(0.5);
    };
    // (Offers are drawn afresh each time they're asked for: one is taken from
    // the batch it came in.)
    const auto find_offer = [&](const auto& wanted) -> std::optional<Job> {
        for (int i = 0; i < 80; ++i) {
            ask();
            for (const Job& c : server.job_offers_of(client.entity_id())) {
                if (c.kind == JobKind::craft_order || c.kind == JobKind::supply_run) {
                    CHECK(c.profession == "weaponsmith");  // (the one it's trained in)
                }
                if (wanted(c)) return c;
            }
        }
        return std::nullopt;
    };
    // (Not the CDEF: the Mk IX one above would count.)
    const std::optional<Job> order = find_offer([](const Job& c) {
        return c.kind == JobKind::craft_order && c.quest.summary.find("Mk") != std::string::npos &&
               c.quest.summary.find("Fine") == std::string::npos && c.item != "wp_pistol_cdef";
    });
    CHECK(order.has_value());
    if (!order) return;
    // Making enough of an order's item, at a Mk.
    const auto make = [&](const Job& c, int mark) {
        const auto sch = std::find_if(crafting.schematics().begin(), crafting.schematics().end(),
                                      [&](const SchematicDef& s) { return s.output_item == c.item && !s.blueprint; });
        CHECK(sch != crafting.schematics().end());
        if (sch == crafting.schematics().end()) return;
        const ItemDef* def = catalog.find(c.item);
        const bool ordnance = def && (def->kind == ItemKind::ammo || def->archetype == WeaponArchetype::grenade);
        const int per = std::max(1, sch->output_count) * (ordnance ? 2 : 1);
        const int batch = (int(c.needed) + per - 1) / per;
        client.craft_item(sch->id, crafting.auto_fill(*sch, stocked, AutoFillMode::best_stat), {}, 0, batch, mark);
        run(0.5);
    };
    // Mk 0 ones don't count toward a Mk order...
    accept(*order);
    make(*order, 0);
    CHECK(server.jobs_of(client.entity_id()).size() == 1 && server.jobs_of(client.entity_id())[0].progress == 0);
    // ... Mk IX ones do (an order asks at most the crafter's own top, Mk VIII).
    int64_t credits = client.player_status().credits;
    make(*order, 9);
    run(1.0);
    CHECK(server.jobs_of(client.entity_id()).empty() && client.player_status().credits > credits);

    // The supply run: held at the near terminal isn't enough; at the far one, handed over.
    const std::optional<Job> supply =
        find_offer([](const Job& c) { return c.kind == JobKind::supply_run; });
    CHECK(supply.has_value());
    if (!supply) return;
    CHECK(supply->target_name == "Far Artisan Terminal" && supply->quest.reward.credits > 0);
    // Its experience: the schematic's for each item, and the trip by mount
    // time, 1.25 u a minute at 25 m/s at the crafter's level in the band
    // (docs/XP_BALANCE.md 4.4: the Weaponsmith's 85, u 954; 598 m is 475; 8
    // for every 20 m until 2026-12-22).
    {
        const auto sch = std::find_if(crafting.schematics().begin(), crafting.schematics().end(),
                                      [&](const SchematicDef& s) { return s.output_item == supply->item && !s.blueprint; });
        CHECK(sch != crafting.schematics().end());
        if (sch != crafting.schematics().end()) {
            CHECK(supply->quest.reward.experience == sch->base_xp * int64_t(supply->needed) + 475);
        }
    }
    accept(*supply);
    make(*supply, -1);
    run(0.5);
    CHECK(server.jobs_of(client.entity_id()).size() == 1);
    CHECK(server.jobs_of(client.entity_id())[0].progress >= server.jobs_of(client.entity_id())[0].needed);
    credits = client.player_status().credits;
    MoveState s = *server.state_of(client.entity_id());
    s.position = {600, 0, 0};
    server.set_state(client.entity_id(), s);
    run(1.0);
    CHECK(server.jobs_of(client.entity_id()).empty() && client.player_status().credits > credits);
}

// An Armorsmith (docs/PERKS.md): Shield Specialist's odds a grade up, and
// twenty Personal Shield Generators from a level-25 crafter with none Flawed;
// orders only an Armorsmith's (the one it's trained in); a supply run of armor
// or a shield to an Imperial terminal, the only other terminal there is.
void test_armorsmith(const std::filesystem::path& root, const SpecialistBook& book, const ProfessionBook& professions,
                     const ItemCatalog& catalog) {
    const ExperimentOdds up = raise_grade_odds({0.25, 0.5, 0.2, 0.05}, 1);
    CHECK(up.flawed == 0.0 && near(up.standard, 0.25, 1e-12) && near(up.fine, 0.5, 1e-12) && near(up.exceptional, 0.25, 1e-12));
    CHECK(raise_grade_odds({0.25, 0.5, 0.2, 0.05}, 3).exceptional == 1.0);

    CraftingBook crafting;
    crafting.load_resources(root / "game" / "crafting" / "resources.ini");
    crafting.load_schematics(root / "game" / "crafting" / "schematics.ini");
    Heightfield ground{801, 2.0, -800, -800, std::vector<float>(801 * 801, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord rec = store.create("Armorer", {0, 0, 0}, 0);
    store.save_professions(rec.id, std::vector<ProfessionProgress>{{"armorsmith", professions.xp_for_level(25), 0}});
    store.set_extra(rec.id, "perks:armorsmith", "asmith_thrifty_plating,asmith_shield_specialist");
    std::vector<MaterialStack> stocked;
    for (const ResourceDef& r : crafting.resources()) stocked.push_back({r.id, 5000});
    for (const ResourceDef& r : crafting.materials()) stocked.push_back({r.id, 5000});  // (creature classes, component batches)
    store.save_materials(rec.id, stocked);
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink link{links, {2, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.crafting = &crafting;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    server.set_crafting(&crafting, {{"Crafting Station", {0, 0, 0}, 6.0, "general"}});
    server.set_quests(&no_quests, {},
                      {{"Artisan Terminal", {2, 0, 0}, 3, "artisan"}, {"Imperial Terminal", {600, 0, 0}, 3, "imperial"}});
    GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Armorer"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            client.update(now);
        }
    };
    run(1.0);
    CHECK(client.status() == GameClient::Status::connected);

    const SchematicDef* psg = crafting.find_schematic("sch_psg_mark1");
    CHECK(psg != nullptr && !psg->blueprint);
    if (psg == nullptr) return;
    for (int i = 0; i < 2; ++i) {
        client.craft_item(psg->id, crafting.auto_fill(*psg, stocked, AutoFillMode::best_stat), {}, 0, 10, 0);
        run(0.5);
    }
    int made = 0, flawed = 0;
    for (const ItemInstance& i : client.items()) {
        if (i.def_id != "psg_mark1") continue;
        ++made;
        if (i.grade == ItemGrade::flawed) ++flawed;
    }
    CHECK(made >= 20 && flawed == 0);

    const auto ask = [&] {
        client.use_mission_terminal(0);
        run(0.3);
    };
    bool ordered = false;
    std::optional<Job> supply;
    for (int i = 0; i < 80 && (!ordered || !supply); ++i) {
        ask();
        for (const Job& c : server.job_offers_of(client.entity_id())) {
            if (c.kind == JobKind::craft_order) {
                CHECK(c.profession == "armorsmith");
                ordered = true;
            }
            if (c.kind == JobKind::supply_run && !supply) supply = c;
        }
    }
    CHECK(ordered && supply.has_value());
    if (!supply) return;
    const ItemDef* what = catalog.find(supply->item);
    CHECK(supply->target_name == "Imperial Terminal" && supply->profession == "armorsmith");
    CHECK(what != nullptr && (what->kind == ItemKind::armor || what->kind == ItemKind::deflector_shield ||
                              what->kind == ItemKind::weapon));
}

// docs/TAILORING.md: a Doctor's and the Force's garb moves their powers; a
// Field Workshop belt crafts with no station near (no better than Standard),
// and Steady Hands' gloves never leave a Flawed piece.
void test_trade_garb(const std::filesystem::path& root, const ProfessionBook& professions,
                     const ItemCatalog& catalog) {
    CharacterStats st;
    st.heal_given = 1.1;
    st.doctor_cooldown = 0.9;
    st.force_power = 1.2;
    AbilityDef heal;
    heal.profession = "doctor";
    heal.effect = AbilityEffect::heal;
    heal.cooldown = 10;
    CHECK(near(ability_potency(heal, st), 1.1) && near(ability_cooldown_for(heal, st), 9.0));
    AbilityDef lightning;
    lightning.profession = "force";
    lightning.effect = AbilityEffect::lightning;
    lightning.force = 30;
    lightning.cooldown = 10;
    CHECK(near(ability_potency(lightning, st), 1.2) && near(ability_cooldown_for(lightning, st), 10.0));
    AbilityDef other;
    other.profession = "commando";
    other.effect = AbilityEffect::heal;
    other.cooldown = 10;
    CHECK(near(ability_potency(other, st), 1.0) && near(ability_cooldown_for(other, st), 10.0));

    CraftingBook crafting;
    crafting.load_resources(root / "game" / "crafting" / "resources.ini");
    crafting.load_schematics(root / "game" / "crafting" / "schematics.ini");
    // Force garb is learned from a dropped blueprint; Doctor's starters (slacks,
    // shoes) are default-known while specialist pieces sit on town quartermasters.
    for (const SchematicDef& s : crafting.schematics()) {
        if (s.output_item.starts_with("garb_force_")) CHECK(s.blueprint && s.profession == "tailor");
        if (s.output_item == "garb_doc_slacks" || s.output_item == "garb_doc_shoes") {
            CHECK(!s.blueprint && s.profession == "tailor");
        } else if (s.output_item.starts_with("garb_doc_")) {
            CHECK(s.blueprint && s.profession == "tailor");
        }
    }
    Heightfield ground{801, 2.0, -800, -800, std::vector<float>(801 * 801, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord rec = store.create("Fieldhand", {0, 0, 0}, 0);
    store.save_professions(rec.id, std::vector<ProfessionProgress>{{"tailor", professions.xp_for_level(85), 0}});
    store.set_extra(rec.id, "perks:tailor", "tailor_fine_stitching");  // (the licence)
    std::vector<MaterialStack> stocked;
    for (const ResourceDef& r : crafting.resources()) stocked.push_back({r.id, 20000});
    for (const ResourceDef& r : crafting.materials()) stocked.push_back({r.id, 20000});  // (creature classes, component batches)
    store.save_materials(rec.id, stocked);
    const ItemInstance belt = store.grant_item({0, rec.id, "cloth_belt_s04", ItemGrade::standard, "", "{}", 1, 0});
    const ItemInstance gloves = store.grant_item({0, rec.id, "cloth_gloves_s11", ItemGrade::standard, "", "{}", 1, 0});
    CharacterLoadout worn;
    worn.gear_ids["belt"] = belt.id;
    worn.gear_ids["gloves"] = gloves.id;
    store.save_loadout(rec.id, worn);
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink link{links, {2, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.crafting = &crafting;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    server.set_crafting(&crafting, {{"Crafting Station", {400, 0, 400}, 6.0, "general"}});  // (far off)
    GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Fieldhand"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            client.update(now);
        }
    };
    run(1.0);
    CHECK(client.status() == GameClient::Status::connected);
    const SchematicDef* sch = crafting.find_schematic("sch_cloth_shirt_tunic");
    CHECK(sch != nullptr);
    if (sch == nullptr) return;
    for (int i = 0; i < 6; ++i) {
        client.craft_item(sch->id, crafting.auto_fill(*sch, stocked, AutoFillMode::best_stat), {}, 100, 5, -1);
        run(0.5);
    }
    int made = 0;
    for (const ItemInstance& i : client.items()) {
        if (i.def_id != "cloth_shirt_tunic") continue;
        made += std::max(1, i.quantity);
        CHECK(i.grade <= ItemGrade::standard);  // (a field craft: no better than Standard)
    }
    CHECK(made >= 5);
}

// A Tailor (docs/PERKS.md): graded clothing's stamina; Lining Specialist's
// two Armor-Weave Linings a craft; full-focus clothing until an Exceptional
// piece, a Couturier's mark on it; a Master Dyer's dye costing nothing;
// orders only a Tailor's, and no supply run to the Imperial terminal (clothing
// and linings aren't military).
void test_tailor(const std::filesystem::path& root, const SpecialistBook& book, const ProfessionBook& professions,
                 const ItemCatalog& catalog) {
    CHECK(near(clothing_stamina_mult(ItemGrade::flawed, false), 0.98, 1e-12));
    CHECK(clothing_stamina_mult(ItemGrade::standard, true) == 1.0);
    CHECK(near(clothing_stamina_mult(ItemGrade::fine, true), 1.02, 1e-12));
    CHECK(near(clothing_stamina_mult(ItemGrade::exceptional, false), 1.04, 1e-12));
    CHECK(near(clothing_stamina_mult(ItemGrade::exceptional, true), 1.08, 1e-12));
    const ItemDef* tunic = catalog.find("cloth_shirt_tunic");
    CHECK(tunic != nullptr && item_takes_grade(*tunic) && !item_takes_marks(*tunic));

    CraftingBook crafting;
    crafting.load_resources(root / "game" / "crafting" / "resources.ini");
    crafting.load_schematics(root / "game" / "crafting" / "schematics.ini");
    Heightfield ground{801, 2.0, -800, -800, std::vector<float>(801 * 801, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord rec = store.create("Tailor", {0, 0, 0}, 0);
    store.save_professions(rec.id, std::vector<ProfessionProgress>{{"tailor", professions.xp_for_level(85), 0}});
    store.set_extra(rec.id, "perks:tailor",
                    "tailor_fine_stitching,tailor_lining_specialist,tailor_master_dyer,tailor_focused_experimentation,"
                    "tailor_couturier");
    std::vector<MaterialStack> stocked;
    for (const ResourceDef& r : crafting.resources()) stocked.push_back({r.id, 20000});
    for (const ResourceDef& r : crafting.materials()) stocked.push_back({r.id, 20000});  // (creature classes, component batches)
    store.save_materials(rec.id, stocked);
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink link{links, {2, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.crafting = &crafting;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    server.set_crafting(&crafting, {{"Crafting Station", {0, 0, 0}, 6.0, "general"}});
    server.set_quests(&no_quests, {},
                      {{"Artisan Terminal", {2, 0, 0}, 3, "artisan"}, {"Imperial Terminal", {600, 0, 0}, 3, "imperial"}});
    GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Tailor"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            client.update(now);
        }
    };
    const auto held = [&](std::string_view def_id) {
        int n = 0;
        for (const ItemInstance& i : client.items()) n += i.def_id == def_id ? std::max(1, i.quantity) : 0;
        return n;
    };
    const auto vault = [&] {
        int64_t n = 0;
        for (const MaterialStack& st : client.crafting().materials) n += st.amount;
        return n;
    };
    const auto craft = [&](const char* id, int focus, int batch) {
        const SchematicDef* sch = crafting.find_schematic(id);
        CHECK(sch != nullptr);
        if (sch == nullptr) return;
        client.craft_item(sch->id, crafting.auto_fill(*sch, stocked, AutoFillMode::best_stat), {}, focus, batch, -1);
        run(0.5);
    };
    run(1.0);
    CHECK(client.status() == GameClient::Status::connected);

    craft("sch_mod_armor_weave", 0, 1);
    CHECK(held("mod_armor_weave") == 2);

    // Full focus, ten at a time, until an Exceptional tunic.
    const auto exceptional = [&]() -> const ItemInstance* {
        for (const ItemInstance& i : client.items()) {
            if (i.def_id == "cloth_shirt_tunic" && i.grade == ItemGrade::exceptional) return &i;
        }
        return nullptr;
    };
    for (int i = 0; i < 6 && exceptional() == nullptr; ++i) craft("sch_cloth_shirt_tunic", 100, 10);
    const ItemInstance* best = exceptional();
    CHECK(best != nullptr);
    if (best == nullptr) return;
    CHECK(item_json_field(best->color_json, "couture") == "1");

    // Master Dyer: dyed, nothing spent.
    const int64_t before = vault();
    const uint64_t dyed = best->id;
    client.dye_item(dyed, "index_color_1=3");  // (Slate: every dyer knows it)
    run(0.5);
    CHECK(vault() == before);
    const auto it = std::find_if(client.items().begin(), client.items().end(),
                                 [&](const ItemInstance& i) { return i.id == dyed; });
    CHECK(it != client.items().end() && item_json_field(it->color_json, "dye") == "index_color_1=3" &&
          item_json_field(it->color_json, "couture") == "1");

    bool ordered = false, supplied = false;
    for (int i = 0; i < 40; ++i) {
        client.use_mission_terminal(0);
        run(0.3);
        for (const Job& c : server.job_offers_of(client.entity_id())) {
            if (c.kind == JobKind::craft_order) {
                CHECK(c.profession == "tailor");
                ordered = true;
            }
            supplied = supplied || c.kind == JobKind::supply_run;
        }
    }
    CHECK(ordered && !supplied);
}

// A Chef (docs/PERKS.md): meals' Well Fed by grade, a Slow Simmer and a
// Signature Dish cook's marks; Hearty Portions' two Artisan's Stews a recipe,
// one eaten (Well Fed: its experience, 1.5x as long), then a field ration
// eaten in its place (one meal's at a time); orders only a Chef's.
void test_chef(const std::filesystem::path& root, const SpecialistBook& book, const ProfessionBook& professions,
               const ItemCatalog& catalog) {
    CHECK(food_grade_duration(ItemGrade::flawed) == 0.75 && food_grade_duration(ItemGrade::exceptional) == 1.5);
    const ItemDef* rations = catalog.find("supply_field_rations");
    const ItemDef* stew = catalog.find("supply_artisan_stew");
    CHECK(rations && stew && is_meal(*rations) && is_meal(*stew) && item_takes_grade(*stew) && crafted_grade_only(*stew));
    CHECK(!is_meal(*catalog.find("doc_performance_stim")));
    // Remedies: graded by their crafter (Standard bought or found).
    for (const char* id : {"doc_antidote", "doc_performance_stim", "droid_repair_kit", "droid_repair_kit_advanced"}) {
        CHECK(item_takes_grade(*catalog.find(id)) && crafted_grade_only(*catalog.find(id)));
    }
    CHECK(remedy_grade_mult(ItemGrade::standard) == 1.0 && remedy_grade_mult(ItemGrade::exceptional) == 1.5);
    CHECK(antidote_resistance_seconds(ItemGrade::flawed) == 0 && antidote_resistance_seconds(ItemGrade::exceptional) == 15);
    if (!rations || !stew) return;
    ItemInstance best{0, 0, "supply_field_rations", ItemGrade::exceptional, "", "{\"simmer\":\"1.5\",\"signature\":\"1.5\"}"};
    const TimedEffect fed = meal_effect(*rations, best);
    CHECK(fed.id == meal_effect_id && near(fed.duration, 10 * 60 * 1.5 * 1.5, 1e-9));
    CHECK(fed.modifiers.size() == 1 && fed.modifiers[0].stat == Stat::max_energy &&
          near(fed.modifiers[0].multiply, 1.075, 1e-12));
    best.grade = ItemGrade::fine;  // (a Signature Dish only on an Exceptional one)
    CHECK(near(meal_effect(*rations, best).modifiers[0].multiply, 1.05, 1e-12));

    CraftingBook crafting;
    crafting.load_resources(root / "game" / "crafting" / "resources.ini");
    crafting.load_schematics(root / "game" / "crafting" / "schematics.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord rec = store.create("Chef", {0, 0, 0}, 0);
    store.save_professions(rec.id, std::vector<ProfessionProgress>{{"chef", professions.xp_for_level(85), 0}});
    store.set_extra(rec.id, "perks:chef",
                    "chef_fine_cooking,chef_hearty_portions,chef_slow_simmer,chef_focused_experimentation,chef_signature_dish");
    std::vector<MaterialStack> stocked;
    for (const ResourceDef& r : crafting.resources()) stocked.push_back({r.id, 5000});
    for (const ResourceDef& r : crafting.materials()) stocked.push_back({r.id, 5000});  // (creature classes, component batches)
    store.save_materials(rec.id, stocked);
    const ItemInstance ration = store.grant_item({0, rec.id, "supply_field_rations"});
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink link{links, {2, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.crafting = &crafting;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    server.set_crafting(&crafting, {{"Crafting Station", {0, 0, 0}, 6.0, "general"}});
    server.set_quests(&no_quests, {}, {{"Artisan Terminal", {2, 0, 0}, 3, "artisan"}});
    GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Chef"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            client.update(now);
        }
    };
    const auto meal = [&]() -> std::optional<net::EffectStatus> {
        for (const net::EffectStatus& e : client.specialist().effects) {
            if (e.id == meal_effect_id) return e;
        }
        return std::nullopt;
    };
    run(1.0);
    CHECK(client.status() == GameClient::Status::connected);

    const SchematicDef* sch = crafting.find_schematic("sch_supply_artisan_stew");
    CHECK(sch != nullptr && sch->required_level == 75);
    if (sch == nullptr) return;
    client.craft_item(sch->id, crafting.auto_fill(*sch, stocked, AutoFillMode::best_stat), {}, 0, 1, -1);
    run(0.5);
    std::vector<ItemInstance> stews;
    for (const ItemInstance& i : client.items()) {
        if (i.def_id == "supply_artisan_stew") stews.push_back(i);
    }
    CHECK(stews.size() == 2);
    if (stews.empty()) return;
    CHECK(item_json_field(stews[0].color_json, "simmer") == "1.5");

    client.use_item(stews[0].id);
    run(0.5);
    const auto after_stew = meal();
    CHECK(after_stew.has_value());
    if (!after_stew) return;
    CHECK(after_stew->name == "Well Fed: Artisan's Stew");
    CHECK(near(after_stew->duration, 20 * 60 * food_grade_duration(stews[0].grade) * 1.5, 1.0));
    // A ration in its place: one meal's Well Fed at a time.
    client.use_item(ration.id);
    run(0.5);
    const auto after_ration = meal();
    CHECK(after_ration && after_ration->name == "Well Fed: Field Rations");
    CHECK(std::count_if(client.specialist().effects.begin(), client.specialist().effects.end(),
                        [](const net::EffectStatus& e) { return e.id == meal_effect_id; }) == 1);

    bool ordered = false;
    for (int i = 0; i < 20; ++i) {
        client.use_mission_terminal(0);
        run(0.3);
        for (const Job& c : server.job_offers_of(client.entity_id())) {
            if (c.kind == JobKind::craft_order || c.kind == JobKind::supply_run) {
                CHECK(c.profession == "chef");
                ordered = ordered || c.kind == JobKind::craft_order;
            }
        }
    }
    CHECK(ordered);
}

// An Architect (docs/PERKS.md): a kit's structure by its grade (the old
// Wide Perimeter, Long Encampment and Fortified Camp marks are every kit's
// own numbers since H6, and left unread); a field camp built pitched (12 m,
// 7.5 minutes at Standard, its cover on you) and carrying no marks; a bought
// barricade and seating kit placed (Standard: 6 m, cover; a rest spot);
// orders only an Architect's.
void test_architect(const std::filesystem::path& root, const SpecialistBook& book, const ProfessionBook& professions,
                    const ItemCatalog& catalog) {
    const ItemDef* camp = catalog.find("arch_field_camp");
    const ItemDef* cover = catalog.find("arch_portable_cover");
    const ItemDef* seats = catalog.find("arch_camp_furniture");
    CHECK(camp && cover && seats && is_structure_kit(*camp) && is_structure_kit(*cover) && is_structure_kit(*seats));
    if (!camp || !cover || !seats) return;
    CHECK(item_takes_grade(*camp) && crafted_grade_only(*camp) && camp->heal_amount == 0 && cover->heal_amount == 0);
    // (An old kit's marks: not counted twice.)
    ItemInstance built{0, 0, "arch_field_camp", ItemGrade::exceptional, "",
                       "{\"perimeter\":\"1.5\",\"encampment\":\"1.5\",\"fortified\":\"1\"}"};
    const Deployable d = structure_of(*camp, built);
    CHECK(d.kind == DeployKind::camp && near(d.radius, 12, 1e-9) && near(d.remaining, 450 * 1.5, 1e-9));
    CHECK(near(d.amount, 6 * 1.5, 1e-9) && near(d.cover, fortified_camp_cover, 1e-12));
    const Deployable plain = structure_of(*cover, ItemInstance{0, 0, "arch_portable_cover"});
    CHECK(plain.kind == DeployKind::barricade && plain.radius == 6 && near(plain.remaining, 180, 1e-9) &&
          plain.amount == 0 && near(plain.cover, 0.15, 1e-12));
    CHECK(structure_of(*seats, ItemInstance{0, 0, "arch_camp_furniture", ItemGrade::flawed}).kind == DeployKind::rest);
    CHECK(near(structure_of(*seats, ItemInstance{0, 0, "arch_camp_furniture", ItemGrade::flawed}).amount, 3 * 0.75, 1e-9));
    CHECK(deploy_kind_name(DeployKind::barricade) == "barricade" && deploy_kind_name(DeployKind::rest) == "rest");

    CraftingBook crafting;
    crafting.load_resources(root / "game" / "crafting" / "resources.ini");
    crafting.load_schematics(root / "game" / "crafting" / "schematics.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord rec = store.create("Architect", {0, 0, 0}, 0);
    store.save_professions(rec.id, std::vector<ProfessionProgress>{{"architect", professions.xp_for_level(85), 0}});
    store.set_extra(rec.id, "perks:architect",
                    "arch_structural_experimentation,arch_wide_perimeter,arch_long_encampment,"
                    "arch_focused_experimentation,arch_fortified_camp");
    std::vector<MaterialStack> stocked;
    for (const ResourceDef& r : crafting.resources()) stocked.push_back({r.id, 5000});
    for (const ResourceDef& r : crafting.materials()) stocked.push_back({r.id, 5000});  // (creature classes, component batches)
    store.save_materials(rec.id, stocked);
    const ItemInstance bought_cover = store.grant_item({0, rec.id, "arch_portable_cover"});
    const ItemInstance bought_seats = store.grant_item({0, rec.id, "arch_camp_furniture"});
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink link{links, {2, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.crafting = &crafting;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    server.set_crafting(&crafting, {{"Crafting Station", {0, 0, 0}, 6.0, "general"}});
    server.set_quests(&no_quests, {}, {{"Artisan Terminal", {2, 0, 0}, 3, "artisan"}});
    GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Architect"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            client.update(now);
        }
    };
    const auto placed = [&](DeployKind kind) -> std::optional<net::FieldDeployable> {
        for (const net::FieldDeployable& f : client.field().deployables) {
            if (f.kind == uint8_t(kind)) return f;
        }
        return std::nullopt;
    };
    const auto covered = [&] {
        return std::any_of(client.specialist().effects.begin(), client.specialist().effects.end(),
                           [](const net::EffectStatus& e) { return e.id == structure_cover_effect; });
    };
    run(1.0);
    CHECK(client.status() == GameClient::Status::connected);

    const SchematicDef* sch = crafting.find_schematic("sch_arch_field_camp");
    CHECK(sch != nullptr);
    if (sch == nullptr) return;
    client.craft_item(sch->id, crafting.auto_fill(*sch, stocked, AutoFillMode::best_stat), {}, 0, 1, -1);
    run(0.5);
    std::optional<ItemInstance> kit;
    for (const ItemInstance& i : client.items()) {
        if (i.def_id == "arch_field_camp") kit = i;
    }
    CHECK(kit.has_value());
    if (!kit) return;
    CHECK(item_json_field(kit->color_json, "perimeter").empty() && item_json_field(kit->color_json, "fortified").empty());
    client.use_item(kit->id);
    run(1.5);
    const auto pitched = placed(DeployKind::camp);
    CHECK(pitched.has_value());
    if (pitched) {
        CHECK(near(pitched->radius, 12, 1e-3));
        CHECK(near(pitched->remaining, 450 * food_grade_duration(kit->grade), 3.0));
    }
    CHECK(covered());  // (a field camp's cover: a barricade's)

    client.use_item(bought_cover.id);
    client.use_item(bought_seats.id);
    run(1.5);
    const auto barricade = placed(DeployKind::barricade);
    const auto rest = placed(DeployKind::rest);
    CHECK(barricade && near(barricade->radius, 6, 1e-3) && rest && near(rest->radius, 6, 1e-3));

    bool ordered = false;
    for (int i = 0; i < 20; ++i) {
        client.use_mission_terminal(0);
        run(0.3);
        for (const Job& c : server.job_offers_of(client.entity_id())) {
            if (c.kind == JobKind::craft_order || c.kind == JobKind::supply_run) {
                CHECK(c.profession == "architect");
                ordered = ordered || c.kind == JobKind::craft_order;
            }
        }
    }
    CHECK(ordered);
}

// Admin requests 247 and 248 ("there should be an indicator ... how much
// longer before it does"; "i dont think im getting a buff at all from the
// campsite"): a rest spot heals from the moment it's placed, with no wait,
// but at full health nothing showed it. Now whoever stands in its reach has a
// "Rest Spot" effect in the buff strip: its heal a second, the camp's time
// left (counted down on the client), shown_only (the camp heals, not the
// effect). Stepping out takes it off; back in, it's there again with the
// camp's time, not a fresh one.
void test_camp_shown(const SpecialistBook& book, const ProfessionBook& professions, const ItemCatalog& catalog) {
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord rec = store.create("Camper", {0, 0, 0}, 0);
    store.save_professions(rec.id, std::vector<ProfessionProgress>{{"architect", professions.xp_for_level(1), 0}});
    const ItemInstance seats = store.grant_item({0, rec.id, "arch_camp_furniture"});
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink link{links, {2, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Camper"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            client.update(now);
        }
    };
    const auto shown = [&]() -> std::optional<net::EffectStatus> {
        for (const net::EffectStatus& e : client.specialist().effects) {
            if (e.id == structure_rest_effect) return e;
        }
        return std::nullopt;
    };
    const auto rest = [&]() -> std::optional<net::FieldDeployable> {
        for (const net::FieldDeployable& f : client.field().deployables) {
            if (f.kind == uint8_t(DeployKind::rest)) return f;
        }
        return std::nullopt;
    };
    const auto stand = [&](Vec3 at) {
        if (const MoveState* s = server.state_of(client.entity_id())) {
            MoveState moved = *s;
            moved.position = at;
            server.set_state(client.entity_id(), moved);
        }
    };
    run(1.0);
    CHECK(client.status() == GameClient::Status::connected);
    CHECK(!shown().has_value());

    // Placed where they stand: shown at once (no wait), its heal and time.
    client.use_item(seats.id);
    run(0.5);
    const auto spot = rest();
    const auto first = shown();
    CHECK(spot.has_value() && first.has_value());
    if (!spot || !first) return;
    CHECK(first->name == "Rest Spot");
    CHECK((first->flags & effect_flag::shown_only) != 0 && (first->flags & effect_flag::debuff) == 0);
    CHECK(near(first->heal_per_second, 3.0, 1e-3));  // (a Standard kit's: docs/PERKS.md)
    CHECK(near(first->remaining, spot->remaining, 1.0));
    CHECK(first->remaining > 4.0 * 60.0);

    // On the crate, a metre up: still in it (its reach is flat).
    stand({0.5, 1.0, 0.3});
    run(0.2);
    CHECK(shown().has_value());

    // Not resent each tick: its time counts down on the client.
    const uint32_t revision = client.specialist().revision;
    run(2.0);
    CHECK(client.specialist().revision == revision);

    // Out of its 6 m: gone.
    stand({20, 0, 0});
    run(0.5);
    CHECK(!shown().has_value());
    CHECK(rest().has_value());  // (the spot still stands)

    // Back in: there again, with the camp's time left, not a fresh one.
    stand({1, 0, 1});
    run(0.5);
    const auto again = shown();
    const auto later = rest();
    CHECK(again.has_value() && later.has_value());
    if (again && later) {
        CHECK(near(again->remaining, later->remaining, 1.0));
        CHECK(again->remaining < first->remaining - 2.0);
    }
}

// An Imperial terminal's missions (docs/PROFESSIONS.md, Faction terminals):
// a dispatch to the other Imperial terminal, a recon held for 10 s, a Rebel
// squad destroyed; standing with the Empire up, the Rebellion's down. A
// character the Empire hates is turned away.
void test_faction_missions(const SpecialistBook& book, const ProfessionBook& professions, const ItemCatalog& catalog) {
    Heightfield ground{801, 2.0, -800, -800, std::vector<float>(801 * 801, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord rec = store.create("Loyalist", {0, 0, 0}, 0);
    const CharacterRecord traitor = store.create("Traitor", {0, 0, 0}, 0);
    store.save_reputation(traitor.id, {{"empire", -5000}});
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink link{links, {2, 1}};
    net::LoopbackLink link2{links, {3, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    server.set_quests(&no_quests, {}, {{"Imperial Terminal", {2, 0, 0}, 3, "imperial"},
                                    {"Outpost Imperial Terminal", {0, 0, 400}, 3, "imperial"}});
    GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Loyalist"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            client.update(now);
        }
    };
    const auto move_to = [&](Vec3 p) {
        MoveState s = *server.state_of(client.entity_id());
        s.position = {p.x, 0, p.z};
        server.set_state(client.entity_id(), s);
        run(0.5);
    };
    const auto ask = [&](GameClient& who) {
        who.use_mission_terminal(0);
        run(0.5);
    };
    const auto take = [&](JobKind kind) -> std::optional<Job> {
        for (const Job& c : server.job_offers_of(client.entity_id())) {
            if (c.kind != kind) continue;
            client.accept_quest(job_quest_id(c.id));
            const Job taken = c;
            run(0.5);
            return taken;
        }
        return std::nullopt;
    };
    const auto standing = [&](const char* side) {
        const auto& rep = client.reputation();
        const auto it = rep.find(side);
        return it == rep.end() ? int64_t(0) : it->second;
    };
    run(1.0);
    CHECK(client.status() == GameClient::Status::connected);
    ask(client);
    const auto& offers = server.job_offers_of(client.entity_id());
    CHECK(offers.size() == 3);
    // Offered as quests, with the terminal's missions.
    CHECK(client.quests().offers.size() == 3 && client.quests().offer_source == "Imperial Terminal");
    CHECK(std::all_of(client.quests().offers.begin(), client.quests().offers.end(), [](const net::QuestInfo& q) {
        return q.mission && q.giver == "Imperial Terminal" && job_of_quest(q.id) != 0 && q.credits > 0;
    }));
    for (const JobKind k : {JobKind::faction_destroy, JobKind::faction_recon, JobKind::faction_dispatch}) {
        CHECK(std::any_of(offers.begin(), offers.end(), [&](const Job& c) { return c.kind == k && c.item == "imperial"; }));
    }
    // A dispatch to the outpost's terminal.
    const int64_t credits = client.player_status().credits;
    const auto dispatch = take(JobKind::faction_dispatch);
    CHECK(dispatch.has_value() && server.jobs_of(client.entity_id()).size() == 1);
    if (!dispatch) return;
    move_to(dispatch->waypoint);
    run(1.0);
    CHECK(server.jobs_of(client.entity_id()).empty());
    CHECK(client.player_status().credits > credits);
    CHECK(standing("empire") > 0 && standing("rebellion") < 0);
    const int64_t after_dispatch = standing("empire");
    // A recon: 10 s at the site.
    move_to({2, 0, 0});
    ask(client);
    const auto recon = take(JobKind::faction_recon);
    CHECK(recon.has_value());
    if (!recon) return;
    move_to(recon->waypoint);
    run(5.0);
    CHECK(server.jobs_of(client.entity_id()).size() == 1);  // (not yet)
    run(6.5);
    CHECK(server.jobs_of(client.entity_id()).empty() && standing("empire") > after_dispatch);
    // A Rebel squad: every one of them down.
    move_to({2, 0, 0});
    ask(client);
    const auto destroy = take(JobKind::faction_destroy);
    CHECK(destroy.has_value());
    if (!destroy) return;
    std::vector<uint32_t> squad;
    for (const uint32_t e : server.npcs()) {
        const auto info = server.npc_info(e);
        if (info && info->name == "Rebel Trooper" && info->life == Life::alive) squad.push_back(e);
    }
    CHECK(squad.size() == 3);  // (tier 1: two and their leader)
    for (size_t i = 0; i + 1 < squad.size(); ++i) server.npc_melee(client.entity_id(), squad[i], 100000, DamageType::laser);
    run(1.0);
    CHECK(server.jobs_of(client.entity_id()).size() == 1);  // (one left standing)
    if (!squad.empty()) server.npc_melee(client.entity_id(), squad.back(), 100000, DamageType::laser);
    run(1.0);
    CHECK(server.jobs_of(client.entity_id()).empty());
    // All three taken, the terminal has no more until its window turns
    // (docs/XP_BALANCE.md, 4.4); then new ones.
    move_to({2, 0, 0});
    ask(client);
    CHECK(server.job_offers_of(client.entity_id()).empty() &&
          client.quests().offer_note == "Imperial Terminal has no more work for you for now.");
    run(config.job_offer_window);
    ask(client);
    CHECK(server.job_offers_of(client.entity_id()).size() == 3);
    // One dispatch to a terminal at a time: the next window's to the same
    // outpost is refused while the first is carried.
    const auto carried = take(JobKind::faction_dispatch);
    CHECK(carried.has_value() && server.jobs_of(client.entity_id()).size() == 1);
    run(config.job_offer_window);
    ask(client);
    const auto second = take(JobKind::faction_dispatch);
    CHECK(second.has_value() && server.jobs_of(client.entity_id()).size() == 1);
    CHECK(client.player_status().notice == "You already carry a dispatch to Outpost Imperial Terminal");
    if (carried) client.abandon_quest(job_quest_id(carried->id));
    run(0.5);
    // Hated by the Empire: nothing offered.
    GameClient other(link2, world, ClientConfig{.server = server_ep, .name = "Traitor"});
    for (int i = 0; i < 30; ++i) {
        server.update(now);
        other.update(now);
        now += 1.0 / 30.0;
    }
    other.use_mission_terminal(0);
    for (int i = 0; i < 15; ++i) {
        server.update(now);
        other.update(now);
        now += 1.0 / 30.0;
    }
    CHECK(other.status() == GameClient::Status::connected && other.quests().offers.empty() &&
          other.quests().offer_note.find("won't deal with you") != std::string::npos);
}

// Every one of the war's four sides' terminals (admin request 267: the
// Republic's and the Separatists' beside the Empire's and the Rebellion's):
// the same three missions, named for the side; a dispatch paying credits,
// Faction Points and its standing (half that off the side it fights); a
// destroy mission's squad of that other side's men; and anyone the side
// hates turned away in its name.
void test_faction_missions_four_sides(const SpecialistBook& book, const ProfessionBook& professions,
                                      const ItemCatalog& catalog) {
    for (const FactionTerminalSide& side : faction_terminal_sides) {
        const FactionTerminalSide* foe = faction_terminal_side(side.enemy);
        CHECK(foe != nullptr && foe->enemy == side.kind);  // (each the other's)
        if (foe == nullptr) continue;
        CHECK(normalize_faction(side.kind) == side.side && opposing_faction(side.side) == foe->side);
        Heightfield ground{801, 2.0, -800, -800, std::vector<float>(801 * 801, 0.0f)};
        World world{ground};
        MemoryCharacterStore store;
        store.create("Recruit", {0, 0, 0}, 0);
        const CharacterRecord hated = store.create("Outcast", {0, 0, 0}, 0);
        store.save_reputation(hated.id, {{std::string(side.side), -5000}});
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink link{links, {2, 1}};
        net::LoopbackLink link2{links, {3, 1}};
        ServerConfig config;
        config.catalog = &catalog;
        config.professions = &professions;
        config.specialists = &book;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        GameServer server(srv_link, world, config, &store);
        const std::string terminal = std::string(side.adjective) + " Mission Terminal";
        server.set_quests(&no_quests, {}, {{terminal, {2, 0, 0}, 3, std::string(side.kind)},
                                        {"Outpost " + terminal, {0, 0, 400}, 3, std::string(side.kind)}});
        GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Recruit"});
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
                server.update(now);
                client.update(now);
            }
        };
        const auto move_to = [&](Vec3 p) {
            MoveState s = *server.state_of(client.entity_id());
            s.position = {p.x, 0, p.z};
            server.set_state(client.entity_id(), s);
            run(0.5);
        };
        const auto take = [&](JobKind kind) -> std::optional<Job> {
            for (const Job& c : server.job_offers_of(client.entity_id())) {
                if (c.kind != kind) continue;
                client.accept_quest(job_quest_id(c.id));
                const Job taken = c;
                run(0.5);
                return taken;
            }
            return std::nullopt;
        };
        const auto standing = [&](std::string_view of) {
            const auto it = client.reputation().find(std::string(of));
            return it == client.reputation().end() ? int64_t(0) : it->second;
        };
        run(1.0);
        CHECK(client.status() == GameClient::Status::connected);
        client.use_mission_terminal(0);
        run(0.5);
        const auto& offers = server.job_offers_of(client.entity_id());
        CHECK(offers.size() == 3);
        const std::string orders = std::string(side.adjective) + " Orders: ";
        for (const JobKind k : {JobKind::faction_destroy, JobKind::faction_recon, JobKind::faction_dispatch}) {
            CHECK(std::any_of(offers.begin(), offers.end(), [&](const Job& c) {
                return c.kind == k && c.item == side.kind && c.quest.title.starts_with(orders) &&
                       c.quest.summary.find(std::string(side.name)) != std::string::npos;
            }));
        }
        CHECK(std::all_of(client.quests().offers.begin(), client.quests().offers.end(), [&](const net::QuestInfo& q) {
            return q.mission && q.giver == terminal && q.credits > 0;
        }));
        // A dispatch: credits, Faction Points, the side's standing up and its foe's down.
        const int64_t credits = client.player_status().credits;
        const int64_t points = client.player_status().faction_points;
        const auto dispatch = take(JobKind::faction_dispatch);
        CHECK(dispatch.has_value());
        if (!dispatch) continue;
        move_to(dispatch->waypoint);
        run(1.0);
        CHECK(server.jobs_of(client.entity_id()).empty());
        CHECK(client.player_status().credits > credits && client.player_status().faction_points > points);
        CHECK(standing(side.side) == faction_mission_points * dispatch->tier);
        CHECK(standing(foe->side) == -faction_mission_points * dispatch->tier / 2);
        CHECK(client.player_status().notice.find(std::string(side.adjective) + " standing") != std::string::npos);
        // A destroy mission: the other side's men, every one down.
        move_to({2, 0, 0});
        client.use_mission_terminal(0);
        run(0.5);
        const auto destroy = take(JobKind::faction_destroy);
        CHECK(destroy.has_value() && destroy->target_name == side.target);
        if (!destroy) continue;
        std::vector<uint32_t> squad;
        for (const uint32_t e : server.npcs()) {
            const auto info = server.npc_info(e);
            if (info && info->name == side.trooper && info->life == Life::alive) squad.push_back(e);
        }
        CHECK(squad.size() == 3);  // (tier 1: two and their leader)
        for (const uint32_t e : squad) server.npc_melee(client.entity_id(), e, 100000, DamageType::laser);
        run(1.0);
        CHECK(server.jobs_of(client.entity_id()).empty());
        // Hated: nothing, in the side's name.
        GameClient other(link2, world, ClientConfig{.server = server_ep, .name = "Outcast"});
        for (int i = 0; i < 30; ++i) {
            server.update(now);
            other.update(now);
            now += 1.0 / 30.0;
        }
        other.use_mission_terminal(0);
        for (int i = 0; i < 15; ++i) {
            server.update(now);
            other.update(now);
            now += 1.0 / 30.0;
        }
        CHECK(other.quests().offers.empty() &&
              other.quests().offer_note == std::format("The {} won't deal with you.", side.name));
    }
}

// A Doctor's heals: Field Triage reaching everyone near, Lingering Bacta
// after, and the Defibrillator bringing back the just-fallen; never one
// flagged for another side (a city battle's foe).
void test_doctor_heals(const SpecialistBook& book, const ProfessionBook& professions, const ItemCatalog& catalog) {
    Heightfield ground{101, 2.0, -100, -100, std::vector<float>(101 * 101, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord medic = store.create("Medic", {0, 0, 0}, 0);
    store.save_professions(medic.id, std::vector<ProfessionProgress>{{"doctor", professions.xp_for_level(90), 0}});
    store.set_extra(medic.id, "perks:doctor",
                    "doc_perk_heal_dart,doc_perk_lingering_bacta,doc_perk_defibrillator,doc_perk_triage");
    store.create("Left", {6, 0, 0}, 0);
    store.create("Right", {6, 0, 4}, 0);
    // The medic flagged for the Empire, a foe for the Republic (out of Triage's reach of the others).
    const CharacterRecord foe_rec = store.create("Foe", {-6, 0, 0}, 0);
    PvpFlag flag;
    pvp_request_flag(flag, 1, 0);
    store.set_extra(medic.id, "pvp_flag", encode_pvp_flag(flag));
    flag = {};
    pvp_request_flag(flag, 2, 0);
    store.set_extra(foe_rec.id, "pvp_flag", encode_pvp_flag(flag));
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink m_link{links, {2, 1}}, l_link{links, {3, 1}}, r_link{links, {4, 1}}, f_link{links, {5, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.spawn = {0, 0, 0};
    config.respawn_delay = 8;
    GameServer server(srv_link, world, config, &store);
    GameClient m(m_link, world, ClientConfig{.server = server_ep, .name = "Medic"});
    GameClient l(l_link, world, ClientConfig{.server = server_ep, .name = "Left"});
    GameClient r(r_link, world, ClientConfig{.server = server_ep, .name = "Right"});
    GameClient f(f_link, world, ClientConfig{.server = server_ep, .name = "Foe"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            m.update(now);
            l.update(now);
            r.update(now);
            f.update(now);
        }
    };
    run(1.0);
    CHECK(m.status() == GameClient::Status::connected && l.status() == GameClient::Status::connected &&
          r.status() == GameClient::Status::connected && f.status() == GameClient::Status::connected);
    const uint32_t el = l.entity_id(), er = r.entity_id(), ef = f.entity_id();
    CHECK(server.may_hurt(m.entity_id(), ef) && !server.may_hurt(m.entity_id(), el));
    // A foe out in the world to do the hurting (a heal teaches for whatever
    // it restores, bug report 246; docs/XP_BALANCE.md, Doctor).
    GameServer::NpcCombatSpec brute_spec;
    brute_spec.actor_kind = 2;
    brute_spec.passive = true;
    brute_spec.max_health = 1000;
    const uint32_t brute = server.add_combat_npc("Brute", {0, 0, -30}, 0, 1, brute_spec);
    const auto dart = [&](uint32_t at) {
        net::SpecialistRequest q;
        q.action = net::SpecialistRequest::use_ability;
        q.id = "doc_heal_dart";
        q.target = at;
        m.specialist_request(q);
    };
    // The Doctor experience the open world pays for a heal (bug report 192:
    // a queued battle's goes by the same rules; unchanged here).
    const auto doctor_xp = [&] {
        const std::vector<ProfessionProgress>* p = server.professions_of(m.entity_id());
        return p ? profession_xp(*p, "doctor") : int64_t(-1);
    };
    const int64_t xp_start = doctor_xp();
    CHECK(xp_start >= 0);
    // Everyone at full health: refused, and no cooldown spent on it (nor experience earned).
    dart(el);
    run(0.5);
    const SpecialistState* ms = server.specialist_state(m.entity_id());
    CHECK(ms && !ms->cooldowns.contains("doc_heal_dart"));
    CHECK(doctor_xp() == xp_start);
    const double full_l = server.health_of(el);
    // 300: the base deflector (130 since 67f1307c) takes most of a 200 hit.
    server.npc_melee(brute, el, 300, DamageType::ballistic);
    server.npc_melee(brute, er, 300, DamageType::ballistic);
    run(0.5);
    const double hurt_l = server.health_of(el), hurt_r = server.health_of(er);
    CHECK(hurt_l < 350 && hurt_r < 350);
    dart(el);
    run(0.5);
    // Triage: both healed, though only one was aimed at; Lingering Bacta: and still healing.
    CHECK(server.health_of(el) > hurt_l + 80 && server.health_of(er) > hurt_r + 80);
    // Each heal 8 u a full health bar given back of what the brute took (4
    // until request 335, 2026-12-28), at the Doctor's own 90, whatever the healed one's level (1), with no gap
    // (docs/XP_BALANCE.md 4.5; the owner, 2026-12-25, after admin report 288):
    // something for each, never more than the 300.
    std::printf("open-world dart: +%lld Doctor XP\n", (long long)(doctor_xp() - xp_start));
    const int64_t most_each = std::llround(use_doctor_heal_bar_units * 300 / full_l * double(level_unit_xp(90)));
    CHECK(doctor_xp() >= xp_start + 2 * level_unit_xp(90) / 10 && doctor_xp() <= xp_start + 2 * (most_each + 1));
    const SpecialistState* ls = server.specialist_state(el);
    CHECK(ls && std::any_of(ls->effects.begin(), ls->effects.end(), [](const TimedEffect& e) { return e.id == "doc_lingering_bacta"; }));
    run(7.0);  // the dart's cooldown
    // Fallen: the next dart brings them back, with a third of their health.
    server.npc_melee(0, el, 5000, DamageType::ballistic);
    run(0.5);
    CHECK(!server.alive(el));
    dart(el);
    run(0.5);
    CHECK(server.alive(el) && server.health_of(el) > 100);
    run(7.0);
    // The foe: hurt, then fallen, neither healed nor brought back (and no experience for trying).
    server.npc_melee(0, ef, 300, DamageType::ballistic);
    run(0.5);
    const double hurt_f = server.health_of(ef);
    const int64_t xp_before_foe = doctor_xp();
    dart(ef);
    run(0.5);
    CHECK(hurt_f < 350 && server.health_of(ef) < hurt_f + 40);  // (a dart heals 80 and more)
    server.npc_melee(0, ef, 5000, DamageType::ballistic);
    run(0.5);
    dart(ef);
    run(0.5);
    CHECK(!server.alive(ef));
    CHECK(doctor_xp() == xp_before_foe);
}

// Bug report 192: a Doctor's heals in a queued battle earn Doctor experience
// as the open world's do (the dart's XP and a fifth of the health restored,
// then the hub's BattlePace): an ally hurt, yes; an ally at full health or
// an enemy, nothing. And the hub, which saves it while they're away, knows
// their licence from their extras (where a real store keeps perks), so it
// isn't dropped there as it was.
void test_match_doctor_xp(const SpecialistBook& book, const ProfessionBook& professions) {
    Battlefield field;
    field.name = "Test Field";
    field.teams[0] = {"Rebellion", {Loadout{}}};
    field.teams[1] = {"Empire", {Loadout{}}};
    field.min_x = -100;
    field.max_x = 100;
    field.min_z = -60;
    field.max_z = 60;
    // (The Empire's near post within a dart's reach of the Rebellion's, 25 m, outside its capture region.)
    field.posts = {{.name = "West", .position = {-40, 0, 0}, .owner = 0},
                   {.name = "Near", .position = {-15, 0, 0}, .owner = 1},
                   {.name = "East", .position = {40, 0, 0}, .owner = 1}};
    field.tickets = 50;
    field.warmup = 0.5;
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink m_link{links, {2, 1}}, a_link{links, {3, 1}}, e_link{links, {4, 1}};
    ServerConfig config;
    config.battlefield = field;
    config.professions = &professions;
    config.specialists = &book;
    config.respawn_delay = 0.5;
    GameServer server(srv_link, world, config);
    // What the battle tells its hub each second: each player's profession experience so far.
    std::map<std::string, std::map<std::string, int64_t>> figures;
    server.on_match_progress = [&](const PlayerResult& p) { figures[p.name] = p.profession_xp; };
    GameClient m(m_link, world, ClientConfig{.server = server_ep, .name = "Medic", .battlefield = field, .team = 0});
    GameClient a(a_link, world, ClientConfig{.server = server_ep, .name = "Ally", .battlefield = field, .team = 0});
    GameClient e(e_link, world, ClientConfig{.server = server_ep, .name = "Enemy", .battlefield = field, .team = 1});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            m.update(now);
            e.update(now);
            a.update(now);
        }
    };
    run(0.6);
    CHECK(m.status() == GameClient::Status::connected && a.status() == GameClient::Status::connected &&
          e.status() == GameClient::Status::connected);
    const uint32_t em = m.entity_id(), ea = a.entity_id(), ee = e.entity_id();
    // (A player without a hub's ticket joins the smaller side, whatever they
    // asked for: so the Medic, then the Enemy, then the Ally, who evens it.)
    CHECK(m.self().team == 0 && e.self().team == 1 && a.self().team == 0);
    // The hub's kit: the Healing Dart (the Doctor's licence perk's), no other perks.
    Loadout kit;
    kit.abilities = {"doc_heal_dart"};
    kit.specialist_levels = {{"doctor", 50}};
    server.set_player_loadouts(em, {kit});
    m.request_spawn(0, 0);
    a.request_spawn(0, 0);
    e.request_spawn(0, 1);
    run(1.5);
    CHECK(server.alive(em) && server.alive(ea) && server.alive(ee));
    const auto doctor_xp = [&] {
        const auto it = figures.find("Medic");
        if (it == figures.end()) return int64_t(0);
        const auto xp = it->second.find("doctor");
        return xp == it->second.end() ? int64_t(0) : xp->second;
    };
    const auto dart = [&](uint32_t at) {
        net::SpecialistRequest q;
        q.action = net::SpecialistRequest::use_ability;
        q.id = "doc_heal_dart";
        q.target = at;
        m.specialist_request(q);
    };
    // The ally at full health: refused, no cooldown, no experience.
    dart(ea);
    run(1.5);
    const SpecialistState* ms = server.specialist_state(em);
    CHECK(ms && !ms->cooldowns.contains("doc_heal_dart"));
    CHECK(doctor_xp() == 0);
    // Hurt by the enemy: healed, and the Doctor earns it.
    const double full_a = server.health_of(ea);
    server.npc_melee(ee, ea, 200, DamageType::ballistic);
    run(0.5);
    const double hurt = server.health_of(ea);
    dart(ea);
    run(1.5);
    const double healed = server.health_of(ea) - hurt;
    const int64_t earned = doctor_xp();
    std::printf("match dart: healed %.0f, +%lld Doctor XP\n", healed, (long long)earned);
    CHECK(healed > 50);
    CHECK(earned >= 30);  // (the dart's XP, and a fifth of what it healed)
    // Request 335 (2026-12-28): a queued battle's Doctor heal pays 8 u a full
    // bar given back at the Doctor's own 50, twice the 4 it paid before.
    const int64_t match_due = std::llround(use_doctor_heal_bar_units * healed / full_a * double(level_unit_xp(50)));
    const int64_t match_was = std::llround(use_heal_bar_units * healed / full_a * double(level_unit_xp(50)));
    std::printf("request 335: match dart +%lld Doctor XP (due %lld; before %lld)\n", (long long)earned,
                (long long)match_due, (long long)match_was);
    CHECK(std::llabs(earned - match_due) <= 1 && std::llabs(earned - 2 * match_was) <= 2);
    // An enemy, hurt and within reach: not healed, nothing more earned.
    run(6.5);  // the dart's cooldown
    server.npc_melee(0, ee, 200, DamageType::ballistic);
    run(0.5);
    const double hurt_enemy = server.health_of(ee);
    dart(ee);
    run(1.5);
    CHECK(server.health_of(ee) < hurt_enemy + 40);
    CHECK(doctor_xp() == earned);

    // The hub saving it while they're away (as a real store keeps them:
    // their experience apart from their perks, which are in the extras).
    MemoryCharacterStore store;
    const CharacterRecord medic = store.create("Medic", {0, 0, 0}, 0);
    store.save_professions(medic.id, std::vector<ProfessionProgress>{{.id = "doctor", .xp = 0}});
    store.set_extra(medic.id, "perks:doctor", "doc_perk_heal_dart");
    net::LoopbackLink hub_link{links, {9, 1}};
    ServerConfig hub_config;
    hub_config.professions = &professions;
    hub_config.specialists = &book;
    GameServer hub(hub_link, world, hub_config, &store);
    const int64_t paid = hub.award_profession_xp("Medic", figures["Medic"], 0, true);
    const int64_t due = earned;
    std::printf("match dart at the hub: +%lld Doctor XP (due %lld)\n", (long long)paid, (long long)due);
    CHECK(paid == due && profession_xp(store.list_professions(medic.id), "doctor") == due);

    // 2026-12-23 (a quarter from 2026-12-21): the same dart on the Doctor
    // themselves earns half of what it earned on the ally (both hurt by 200,
    // so both healed in full).
    run(6.5);  // the dart's cooldown
    server.npc_melee(ee, em, 200, DamageType::ballistic);
    run(0.5);
    const double hurt_self = server.health_of(em);
    const int64_t before_self = doctor_xp();
    dart(em);
    run(1.5);
    const int64_t self_earned = doctor_xp() - before_self;
    std::printf("match self dart: healed %.0f, +%lld Doctor XP (an ally's: %lld)\n", server.health_of(em) - hurt_self,
                (long long)self_earned, (long long)earned);
    CHECK(server.health_of(em) > hurt_self + 50);
    CHECK(self_earned > 0 && std::abs(self_earned * 2 - earned) <= 2);
}

// Admin report 285 (2026-12-25, "why so low xp from healing ally?"): a
// Doctor of 30 darting a bot of their side in a queued battle earned +3. The
// heal paid 4 u a full bar at the healed one's combat level, and a bot's is
// 1 (it has no professions), then the level gap cut it to a tenth, though a
// queued battle has no content level (docs/XP_BALANCE.md 4.2). Now a
// battle's heal pays u at the healer's own Doctor level, ungapped, as a
// battle's kill does: still only for health given back (never an overheal),
// the same every time a partner hurts them again, half on yourself.
void test_match_heal_xp_report_285(const SpecialistBook& book, const ProfessionBook& professions) {
    Battlefield field;
    field.name = "Test Field";
    field.teams[0] = {"Rebellion", {Loadout{}}};
    field.teams[1] = {"Empire", {Loadout{}}};
    field.min_x = -100;
    field.max_x = 100;
    field.min_z = -60;
    field.max_z = 60;
    field.posts = {{.name = "West", .position = {-40, 0, 0}, .owner = 0},
                   {.name = "Near", .position = {-15, 0, 0}, .owner = 1},
                   {.name = "East", .position = {40, 0, 0}, .owner = 1}};
    field.tickets = 50;
    field.warmup = 0.5;
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink m_link{links, {2, 1}}, b_link{links, {3, 1}}, e_link{links, {4, 1}};
    ServerConfig config;
    config.battlefield = field;
    config.professions = &professions;
    config.specialists = &book;
    config.respawn_delay = 0.5;
    GameServer server(srv_link, world, config);
    server.bot_ticket = 77;
    std::map<std::string, std::map<std::string, int64_t>> figures;
    server.on_match_progress = [&](const PlayerResult& p) { figures[p.name] = p.profession_xp; };
    GameClient m(m_link, world, ClientConfig{.server = server_ep, .name = "Medic", .battlefield = field, .team = 0});
    GameClient e(e_link, world, ClientConfig{.server = server_ep, .name = "Enemy", .battlefield = field, .team = 1});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            m.update(now);
            e.update(now);
        }
    };
    run(0.3);
    // A bot of the hub's (its ticket), joining the smaller side: the Medic's.
    GameClient b(b_link, world, ClientConfig{.server = server_ep, .name = "CT-285", .battlefield = field, .ticket = 77});
    const auto run_all = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            m.update(now);
            e.update(now);
            b.update(now);
        }
    };
    run_all(0.6);
    CHECK(m.status() == GameClient::Status::connected && b.status() == GameClient::Status::connected &&
          e.status() == GameClient::Status::connected);
    const uint32_t em = m.entity_id(), eb = b.entity_id(), ee = e.entity_id();
    CHECK(m.self().team == 0 && b.self().team == 0 && e.self().team == 1);
    // The owner's Doctor: level 30 learned (their hub's progress) and in the kit.
    constexpr int doctor_level = 30;
    server.set_player_progress(em, PlayerProgress{0, 0, 0, {{"doctor", professions.xp_for_level(doctor_level), 0}}});
    Loadout kit;
    kit.abilities = {"doc_heal_dart"};
    kit.specialist_levels = {{"doctor", doctor_level}};
    server.set_player_loadouts(em, {kit});
    m.request_spawn(0, 0);
    b.request_spawn(0, 0);
    e.request_spawn(0, 1);
    run_all(1.5);
    CHECK(server.alive(em) && server.alive(eb) && server.alive(ee));
    const auto doctor_xp = [&] {
        const auto it = figures.find("Medic");
        if (it == figures.end()) return int64_t(0);
        const auto xp = it->second.find("doctor");
        return xp == it->second.end() ? int64_t(0) : xp->second;
    };
    const auto dart = [&](uint32_t at) {
        net::SpecialistRequest q;
        q.action = net::SpecialistRequest::use_ability;
        q.id = "doc_heal_dart";
        q.target = at;
        m.specialist_request(q);
    };
    const double full = server.health_of(eb);
    const double unit = double(level_unit_xp(doctor_level));
    // A dart on the bot, hurt by the enemy (no more than a dart's 90, so it's
    // whole again after): 8 u a full bar of what it gave back (4 until request
    // 335, 2026-12-28), at the Doctor's 30.
    const auto heal_bot = [&](double hurt_by) {
        server.npc_melee(ee, eb, hurt_by, DamageType::ballistic);
        run_all(0.5);
        const double hurt = server.health_of(eb);
        const int64_t before = doctor_xp();
        dart(eb);
        run_all(1.5);
        return std::pair{server.health_of(eb) - hurt, doctor_xp() - before};
    };
    const auto [healed, earned] = heal_bot(90);
    const int64_t due = std::llround(use_doctor_heal_bar_units * healed / full * unit);
    const int64_t old = level_gap_xp(std::llround(use_heal_bar_units * healed / full * double(level_unit_xp(1))), doctor_level, 1);
    std::printf("report 285: a battle dart on a bot healed %.0f of %.0f: +%lld Doctor XP (due %lld; before the fix %lld)\n",
                healed, full, (long long)earned, (long long)due, (long long)old);
    CHECK(healed > 80 && std::llabs(earned - due) <= 1 && near(server.health_of(eb), full, 0.5));
    CHECK(earned >= 20 * old);
    // A partner hurting them again and again: each heal pays the same, nothing more.
    run_all(5.0);  // the dart's cooldown
    const auto [healed_again, earned_again] = heal_bot(90);
    CHECK(near(healed_again, healed, 1.0) && std::llabs(earned_again - earned) <= 1);
    // Barely hurt: only what's given back pays, never the rest of the dart (no overheal).
    run_all(5.0);
    const auto [healed_little, earned_little] = heal_bot(20);
    std::printf("report 285: the bot hurt by 20: healed %.0f, +%lld Doctor XP\n", healed_little, (long long)earned_little);
    CHECK(healed_little <= 20.5 &&
          std::llabs(earned_little - std::llround(use_doctor_heal_bar_units * healed_little / full * unit)) <= 1);
    CHECK(earned_little * 3 < earned);
    // At full health: refused, nothing.
    run_all(5.0);
    const int64_t at_full = doctor_xp();
    dart(eb);
    run_all(1.5);
    CHECK(doctor_xp() == at_full);
    // On themselves: half of the same heal on an ally (2026-12-23), at the same level.
    const double full_self = server.health_of(em);  // (never hurt yet)
    server.npc_melee(ee, em, 200, DamageType::ballistic);
    run_all(0.5);
    const double hurt_self = server.health_of(em);
    const int64_t before_self = doctor_xp();
    dart(em);
    run_all(1.5);
    const double healed_self = server.health_of(em) - hurt_self;
    const int64_t self_earned = doctor_xp() - before_self;
    CHECK(healed_self > 50 &&
          std::llabs(self_earned - std::llround(use_doctor_heal_bar_units * use_self_heal_share * healed_self / full_self * unit)) <= 1);
}

// 2026-12-23 (a quarter from 2026-12-21): in the open world too, a Doctor's
// heal on themselves earns half the experience the same heal earns on an
// ally. The owner, 2026-12-25, after admin report 288 ("i never intended
// combat level differential to effect healing exp"): every heal pays at the
// Doctor's own level, ungapped, whoever's healed; before, u at the healed
// one's combat level cut by the gap to the Doctor level (a tenth for a
// Doctor of 30 healing a combat level 14 ally or themselves).
void test_doctor_self_heal_xp(const SpecialistBook& book, const ProfessionBook& professions, const ItemCatalog& catalog) {
    Heightfield ground{101, 2.0, -100, -100, std::vector<float>(101 * 101, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord medic = store.create("Medic", {0, 0, 0}, 0);
    store.save_professions(medic.id, std::vector<ProfessionProgress>{{"doctor", professions.xp_for_level(50), 0}});
    store.set_extra(medic.id, "perks:doctor", "doc_perk_heal_dart");
    store.create("Pal", {6, 0, 0}, 0);
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink m_link{links, {2, 1}}, p_link{links, {3, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    GameClient m(m_link, world, ClientConfig{.server = server_ep, .name = "Medic"});
    GameClient p(p_link, world, ClientConfig{.server = server_ep, .name = "Pal"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            m.update(now);
            p.update(now);
        }
    };
    run(1.0);
    CHECK(m.status() == GameClient::Status::connected && p.status() == GameClient::Status::connected);
    const uint32_t em = m.entity_id(), ep = p.entity_id();
    const auto dart = [&](uint32_t at) {
        net::SpecialistRequest q;
        q.action = net::SpecialistRequest::use_ability;
        q.id = "doc_heal_dart";
        q.target = at;
        m.specialist_request(q);
    };
    const auto doctor_xp = [&] {
        const std::vector<ProfessionProgress>* pr = server.professions_of(em);
        return pr ? profession_xp(*pr, "doctor") : int64_t(-1);
    };
    // A foe out in the world to do the hurting (a heal teaches for whatever
    // it restores, bug report 246; docs/XP_BALANCE.md, Doctor).
    GameServer::NpcCombatSpec brute_spec;
    brute_spec.actor_kind = 2;
    brute_spec.passive = true;
    brute_spec.max_health = 1000;
    const uint32_t brute = server.add_combat_npc("Brute", {0, 0, -30}, 0, 1, brute_spec);
    // On the ally, hurt by 200: 8 u a full health bar of what's healed (4
    // until request 335, 2026-12-28), at the Doctor's 50, though the ally is
    // level 1 (4.5).
    const double full_pal = server.health_of(ep);
    server.npc_melee(brute, ep, 200, DamageType::ballistic);
    run(0.5);
    const double hurt_pal = server.health_of(ep);
    int64_t before = doctor_xp();
    dart(ep);
    run(0.5);
    const double healed_pal = server.health_of(ep) - hurt_pal;
    const int64_t on_ally = doctor_xp() - before;
    const double unit_self = double(level_unit_xp(50));
    const int64_t heal_due = std::llround(use_doctor_heal_bar_units * healed_pal / full_pal * unit_self);
    const int64_t ally_old =
        level_gap_xp(int64_t(std::llround(4.0 * healed_pal / full_pal * double(level_unit_xp(1)))), 50, 1);
    std::printf("report 288: open-world dart on a level-1 ally +%lld Doctor XP (due %lld; before %lld)\n",
                (long long)on_ally, (long long)heal_due, (long long)ally_old);
    CHECK(healed_pal > 50 && on_ally > 0 && std::llabs(on_ally - heal_due) <= 2);
    CHECK(on_ally >= 20 * ally_old);
    run(7.0);  // the dart's cooldown
    // On themselves, hurt by as much: half of that.
    server.npc_melee(brute, em, 200, DamageType::ballistic);
    run(0.5);
    const double hurt_self = server.health_of(em);
    before = doctor_xp();
    dart(em);
    run(0.5);
    const double healed_self = server.health_of(em) - hurt_self;
    const int64_t on_self = doctor_xp() - before;
    std::printf("open-world dart: on an ally +%lld Doctor XP (healed %.0f), on themselves +%lld (healed %.0f)\n",
                (long long)on_ally, healed_pal, (long long)on_self, healed_self);
    const int64_t self_due = std::llround(use_doctor_heal_bar_units * use_self_heal_share * healed_self / full_pal * unit_self);
    const int64_t self_old = level_gap_xp(
        int64_t(std::llround(use_heal_bar_units * use_self_heal_share * healed_self / full_pal * double(level_unit_xp(1)))), 50, 1);
    // A heal of as much on an ally pays twice that.
    const int64_t at_level_ally = std::llround(use_doctor_heal_bar_units * healed_self / full_pal * unit_self);
    std::printf("report 288: open-world self-heal +%lld Doctor XP (due %lld, as much on an ally %lld; before the fix %lld)\n",
                (long long)on_self, (long long)self_due, (long long)at_level_ally, (long long)self_old);
    CHECK(healed_self > 50);
    CHECK(std::llabs(on_self - self_due) <= 1 && std::llabs(on_self * 2 - at_level_ally) <= 2);
    CHECK(on_self >= 20 * self_old);
    run(7.0);
    // And the ally's again: unchanged.
    server.npc_melee(brute, ep, 200, DamageType::ballistic);
    run(0.5);
    before = doctor_xp();
    dart(ep);
    run(0.5);
    CHECK(doctor_xp() - before == on_ally);
    run(7.0);
    // Hurt by no enemy (a fall's hurt has no attacker; so has a death
    // region's): healed, and it teaches as any heal does (bug report 246,
    // 2026-12-23; it taught nothing from bug report 216, a friend jumping off
    // a cliff to be healed being a loop the owner doesn't mind).
    server.npc_melee(0, ep, 200, DamageType::ballistic);
    run(0.5);
    const double hurt_fall = server.health_of(ep);
    before = doctor_xp();
    dart(ep);
    run(0.5);
    const double healed_fall = server.health_of(ep) - hurt_fall;
    const int64_t on_fall = doctor_xp() - before;
    const int64_t fall_due = std::llround(use_doctor_heal_bar_units * healed_fall / full_pal * unit_self);
    std::printf("open-world dart on a fall's hurt: healed %.0f, +%lld Doctor XP (due %lld)\n", healed_fall,
                (long long)on_fall, (long long)fall_due);
    CHECK(healed_fall > 50 && on_fall > 0 && std::llabs(on_fall - fall_due) <= 2);
    run(7.0);
    // Their own doing (a grenade of their own: the attacker is themselves):
    // it teaches too, at the half a heal on yourself pays, at their own level.
    server.npc_melee(em, em, 200, DamageType::ballistic);
    run(0.5);
    const double hurt_own = server.health_of(em);
    before = doctor_xp();
    dart(em);
    run(0.5);
    const double healed_own = server.health_of(em) - hurt_own;
    const int64_t on_own = doctor_xp() - before;
    const int64_t own_due = std::llround(use_doctor_heal_bar_units * use_self_heal_share * healed_own / full_pal * unit_self);
    std::printf("open-world dart on their own hurt: healed %.0f, +%lld Doctor XP (due %lld)\n", healed_own,
                (long long)on_own, (long long)own_due);
    CHECK(healed_own > 50 && on_own > 0 && std::llabs(on_own - own_due) <= 2);
}

// Request 335 (the owner, 2026-12-28, "double doctoring exp from active
// abilities. at the source"): a Doctor's Bio Cleanse pays 2 u at their own
// level for an ally freed of something (1 u before), a quarter of that on
// themselves, and nothing with nothing to remove. (Its heals' 8 u a bar:
// the dart tests above.)
void test_doctor_cleanse_xp(const SpecialistBook& book, const ProfessionBook& professions, const ItemCatalog& catalog) {
    static_assert(use_doctor_heal_bar_units == 2 * use_heal_bar_units && use_cleanse_units == 2.0);
    static_assert(heal_bar_units("doctor") == 8.0 && heal_bar_units("force") == use_heal_bar_units);
    const NpcSpecialBook specials = NpcSpecialBook::parse(R"(
[npc_special]
Id = mildpoison
Delivery = melee
Dot = poison
DotDamage = 0.2
DotTime = 20
)");
    Heightfield ground{101, 2.0, -100, -100, std::vector<float>(101 * 101, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord medic = store.create("Medic", {0, 0, 0}, 0);
    store.save_professions(medic.id, std::vector<ProfessionProgress>{{"doctor", professions.xp_for_level(50), 0}});
    store.set_extra(medic.id, "perks:doctor", "doc_perk_heal_dart,doc_perk_cleanse");
    store.create("Pal", {2, 0, 0}, 0);  // (within Bio Cleanse's 4 m)
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink m_link{links, {2, 1}}, p_link{links, {3, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    GameClient m(m_link, world, ClientConfig{.server = server_ep, .name = "Medic"});
    GameClient p(p_link, world, ClientConfig{.server = server_ep, .name = "Pal"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            m.update(now);
            p.update(now);
        }
    };
    run(1.0);
    CHECK(m.status() == GameClient::Status::connected && p.status() == GameClient::Status::connected);
    const uint32_t em = m.entity_id(), ep = p.entity_id();
    const auto cleanse = [&](uint32_t at) {
        net::SpecialistRequest q;
        q.action = net::SpecialistRequest::use_ability;
        q.id = "doc_cleanse";
        q.target = at;
        m.specialist_request(q);
    };
    const auto doctor_xp = [&] {
        const std::vector<ProfessionProgress>* pr = server.professions_of(em);
        return pr ? profession_xp(*pr, "doctor") : int64_t(-1);
    };
    GameServer::NpcCombatSpec brute_spec;
    brute_spec.actor_kind = 2;
    brute_spec.passive = true;
    brute_spec.max_health = 1000;
    const uint32_t brute = server.add_combat_npc("Brute", {0, 0, -30}, 0, 1, brute_spec);
    const double unit = double(level_unit_xp(50));
    // Nothing to remove: nothing earned.
    int64_t before = doctor_xp();
    CHECK(before >= 0);
    cleanse(ep);
    run(0.5);
    CHECK(doctor_xp() == before);
    run(16.0);  // (its cooldown, if one was spent)
    // The ally poisoned: freed, 2 u at the Doctor's 50.
    server.npc_special_hit(brute, ep, *specials.find("mildpoison"), 1, 5);
    CHECK(server.has_special_state(ep, "npc:poison"));
    before = doctor_xp();
    cleanse(ep);
    run(0.5);
    const int64_t on_ally = doctor_xp() - before;
    const int64_t ally_due = std::llround(use_cleanse_units * unit);
    std::printf("request 335: Bio Cleanse on a poisoned ally +%lld Doctor XP (due %lld; before %lld)\n",
                (long long)on_ally, (long long)ally_due, (long long)std::llround(unit));
    CHECK(!server.has_special_state(ep, "npc:poison"));
    CHECK(std::llabs(on_ally - ally_due) <= 1);
    run(16.0);
    // Themselves poisoned: a quarter of that.
    server.npc_special_hit(brute, em, *specials.find("mildpoison"), 1, 5);
    CHECK(server.has_special_state(em, "npc:poison"));
    before = doctor_xp();
    cleanse(em);
    run(0.5);
    const int64_t on_self = doctor_xp() - before;
    const int64_t self_due = std::llround(use_cleanse_units * use_self_cleanse_share * unit);
    std::printf("request 335: Bio Cleanse on themselves +%lld Doctor XP (due %lld)\n", (long long)on_self,
                (long long)self_due);
    CHECK(!server.has_special_state(em, "npc:poison"));
    CHECK(std::llabs(on_self - self_due) <= 1);
}

// Bug report 249 (2026-12-23): a Squad Leader's order earns on themselves
// too, half of what an ally in a fight earns (use_self_buff_share), but only
// while they're in a fight; so a solo player can level the profession.
void test_squad_leader_self_order_xp(const SpecialistBook& book, const ProfessionBook& professions,
                                     const ItemCatalog& catalog) {
    Heightfield ground{101, 2.0, -100, -100, std::vector<float>(101 * 101, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord leader = store.create("Leader", {0, 0, 0}, 0);
    // Level 5: an order pays u at their own 5, on an ally (level 1) or
    // themselves, ungapped (the owner, 2026-12-25, after admin report 288).
    store.save_professions(leader.id, std::vector<ProfessionProgress>{{"squad_leader", professions.xp_for_level(5), 0}});
    store.set_extra(leader.id, "perks:squad_leader", "sl_perk_rally");
    store.create("Pal", {6, 0, 0}, 0);
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink l_link{links, {2, 1}}, p_link{links, {3, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    GameClient l(l_link, world, ClientConfig{.server = server_ep, .name = "Leader"});
    GameClient p(p_link, world, ClientConfig{.server = server_ep, .name = "Pal"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            l.update(now);
            p.update(now);
        }
    };
    run(1.0);
    CHECK(l.status() == GameClient::Status::connected && p.status() == GameClient::Status::connected);
    const uint32_t el = l.entity_id(), ep = p.entity_id();
    const auto rally = [&] {
        net::SpecialistRequest q;
        q.action = net::SpecialistRequest::use_ability;
        q.id = "sl_rally";
        l.specialist_request(q);
    };
    const auto squad_xp = [&] {
        const std::vector<ProfessionProgress>* pr = server.professions_of(el);
        return pr ? profession_xp(*pr, "squad_leader") : int64_t(-1);
    };
    GameServer::NpcCombatSpec brute_spec;
    brute_spec.actor_kind = 2;
    brute_spec.passive = true;
    brute_spec.max_health = 1000;
    const uint32_t brute = server.add_combat_npc("Brute", {0, 0, -30}, 0, 1, brute_spec);
    const int64_t ally_due = int64_t(std::llround(use_ally_units * double(level_unit_xp(5))));
    const int64_t self_due = int64_t(std::llround(use_ally_units * use_self_buff_share * double(level_unit_xp(5))));
    CHECK(ally_due > 0 && self_due > 0 && self_due < ally_due);
    // Nobody in a fight: the order pays nothing, on anyone.
    int64_t before = squad_xp();
    CHECK(before >= 0);
    rally();
    run(0.5);
    CHECK(squad_xp() == before);
    run(46.0);  // the order's cooldown
    // Only the leader in a fight (a solo player): the order pays on themselves.
    server.npc_melee(brute, el, 20, DamageType::ballistic);
    run(0.5);
    before = squad_xp();
    rally();
    run(0.5);
    const int64_t solo = squad_xp() - before;
    std::printf("solo Rally in a fight: +%lld Squad Leader XP (due %lld)\n", (long long)solo, (long long)self_due);
    CHECK(solo > 0 && std::llabs(solo - self_due) <= 1);
    run(46.0);
    // The ally in a fight too: theirs in full, and the leader's own half.
    server.npc_melee(brute, el, 20, DamageType::ballistic);
    server.npc_melee(brute, ep, 20, DamageType::ballistic);
    run(0.5);
    before = squad_xp();
    rally();
    run(0.5);
    const int64_t with_ally = squad_xp() - before;
    std::printf("Rally with an ally in the fight: +%lld Squad Leader XP (due %lld)\n", (long long)with_ally,
                (long long)(ally_due + self_due));
    CHECK(std::llabs(with_ally - (ally_due + self_due)) <= 2);
}

// Marked for Death (a Bounty Hunter's 25B, which was the Wrist Rocket): a
// saved Wrist Rocket pick loads as it; on an outlaw, a fifth more damage from
// anyone for 10 s; on a player, a debuff that does the same and halves heals.
void test_marked_for_death(const SpecialistBook& book, const ProfessionBook& professions, const ItemCatalog& catalog) {
    // The player's side: the debuff's modifiers on their stats.
    const AbilityDef* mark = book.ability("bh_marked_for_death");
    CHECK(mark && mark->effect == AbilityEffect::mark && mark->target == AbilityTarget::enemy);
    if (mark) {
        const CharacterStats marked = with_modifiers(CharacterStats{}, mark->modifiers);
        CHECK(std::abs(marked.damage_taken - 1.2) < 1e-9 && std::abs(marked.healing_received - 0.5) < 1e-9);
        CHECK(std::abs(mitigated_damage(marked, 100, DamageType::laser) - 120) < 1e-9);
    }
    CHECK(std::abs(mitigated_damage(CharacterStats{}, 100, DamageType::laser) - 100) < 1e-9);

    Heightfield ground{101, 2.0, -100, -100, std::vector<float>(101 * 101, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord hunter_rec = store.create("Hunter", {0, 0, 0}, 0);
    store.save_professions(hunter_rec.id, std::vector<ProfessionProgress>{{"bounty_hunter", professions.xp_for_level(30), 0},
                                                                          {"smuggler", professions.xp_for_level(30), 0}});
    store.set_extra(hunter_rec.id, "perks:bounty_hunter", "bh_perk_seeker,bh_perk_wrist_rocket");
    store.set_extra(hunter_rec.id, "paid_perks:bounty_hunter", "bh_perk_seeker,bh_perk_wrist_rocket");
    store.set_extra(hunter_rec.id, "perks:smuggler", "smg_perk_smoke,smg_perk_emp");  // (the EMP to hurt it with)
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink h_link{links, {2, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    GameServer::NpcCombatSpec spec;
    spec.actor_kind = 3;
    spec.passive = true;
    spec.max_health = 2000;
    const uint32_t outlaw = server.add_combat_npc("Outlaw", {10, 0, 0}, 0, 0, spec);
    GameClient hunter(h_link, world, ClientConfig{.server = server_ep, .name = "Hunter"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            hunter.update(now);
        }
    };
    run(1.0);
    CHECK(hunter.status() == GameClient::Status::connected);
    const auto& kit = hunter.specialist().abilities;
    const auto in_kit = [&](std::string_view id) {
        return std::any_of(kit.begin(), kit.end(), [&](const net::AbilityStatus& a) { return a.id == id; });
    };
    CHECK(in_kit("bh_marked_for_death") && in_kit("smg_emp"));
    const auto use = [&](const char* ability, uint32_t at_entity) {
        net::SpecialistRequest r;
        r.action = net::SpecialistRequest::use_ability;
        r.id = ability;
        r.target = at_entity;
        if (const auto info = server.npc_info(outlaw)) r.position = info->state.position;
        hunter.specialist_request(r);
    };
    const auto health = [&] { return server.npc_info(outlaw) ? server.npc_info(outlaw)->health : -1.0; };
    // An EMP on it unmarked, then (its cooldown over) marked.
    double before = health();
    use("smg_emp", 0);
    run(0.5);
    const double plain = before - health();
    CHECK(plain > 100);
    run(46.0);
    use("bh_marked_for_death", outlaw);
    run(0.5);
    before = health();
    use("smg_emp", 0);
    run(0.5);
    const double marked = before - health();
    CHECK(std::abs(marked - plain * 1.2) < 1.0);
    // Ten seconds on, it's worn off (and the EMP ready again).
    run(46.0);
    before = health();
    use("smg_emp", 0);
    run(0.5);
    CHECK(std::abs((before - health()) - plain) < 1.0);
}

// Bounties: marks of their own, spawned on accepting and gone after; Big
// Game's harder one; players' posted bounties paid out on top, or given back
// when the mark opts out or nobody collects in time.
void test_bounties(const SpecialistBook& book, const ProfessionBook& professions, const ItemCatalog& catalog) {
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord hunter_rec = store.create("Hunter", {0, 0, 0}, 0);
    store.save_professions(hunter_rec.id, std::vector<ProfessionProgress>{{"bounty_hunter", professions.xp_for_level(60), 0}});
    store.set_extra(hunter_rec.id, "perks:bounty_hunter", "bh_perk_seeker,bh_perk_toxin_dart,bh_perk_big_game");
    // ...and a Smuggler's flashbang, for the player mark.
    store.save_professions(hunter_rec.id, std::vector<ProfessionProgress>{{"bounty_hunter", professions.xp_for_level(60), 0},
                                                                          {"smuggler", professions.xp_for_level(10), 0}});
    store.set_extra(hunter_rec.id, "perks:smuggler", "smg_perk_flashbang");
    // The mark keeps a womp rat, to field once hunted.
    const CharacterRecord mark_rec = store.create("Mark", {3, 0, 0}, 0);
    store.save_professions(mark_rec.id, std::vector<ProfessionProgress>{{"creature_handler", professions.xp_for_level(100), 0}});
    store.set_extra(mark_rec.id, "perks:creature_handler", "ch_perk_breeder");
    store.set_extra(mark_rec.id, "datapad", format_companion({1, "womp_rat", "Biter", "tamed", 1, 1, 1, 0, {}, false}) + "\n");
    const CharacterRecord poster_rec = store.create("Poster", {0, 0, 3}, 0);
    store.update_economy(poster_rec.id, 5000, 0, 0, 0);

    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink hunter_link{links, {2, 1}};
    net::LoopbackLink mark_link{links, {3, 1}};
    net::LoopbackLink poster_link{links, {4, 1}};
    int64_t wall = 1'000'000;
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.spawn = {0, 0, 0};
    config.bounty_post_seconds = 100;
    config.wall_clock = [&] { return wall; };
    config.bounty_opt_in_seconds = 0;  // (test_pvp_mark_once_a_day has the wait)
    GameServer server(srv_link, world, config, &store);
    server.set_quests(&no_quests, {}, {{"Bounty Terminal", {0, 0, 0}, 8, "bounty"}});
    // The test's population: a frail outlaw beside the terminal, and two guards.
    std::vector<std::vector<uint32_t>> spawned, retired;
    server.on_spawn_mark = [&](const std::string& name, Vec3, int, int guards) {
        GameServer::NpcCombatSpec spec;
        spec.actor_kind = 3;
        spec.max_health = 1;
        std::vector<uint32_t> gang{server.add_combat_npc(name, {8, 0, 0}, 0, 0, spec)};
        for (int g = 0; g < guards; ++g) gang.push_back(server.add_combat_npc("Guard", {9, 0, double(g)}, 0, 0, spec));
        spawned.push_back(gang);
        return gang;
    };
    server.on_retire_mark = [&](const std::vector<uint32_t>& gang) {
        retired.push_back(gang);
        for (const uint32_t e : gang) server.remove_npc(e);
    };
    GameClient hunter(hunter_link, world, ClientConfig{.server = server_ep, .name = "Hunter"});
    GameClient mark(mark_link, world, ClientConfig{.server = server_ep, .name = "Mark"});
    GameClient poster(poster_link, world, ClientConfig{.server = server_ep, .name = "Poster"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            hunter.update(now);
            mark.update(now);
            poster.update(now);
        }
    };
    const auto act = [&](GameClient& who, uint8_t action, int64_t amount, std::string id = {}, uint32_t target = 0) {
        net::SpecialistRequest r;
        r.action = action;
        r.amount = amount;
        r.id = std::move(id);
        r.target = target;
        who.specialist_request(r);
    };
    using R = net::SpecialistRequest;
    run(1.0);
    CHECK(hunter.status() == GameClient::Status::connected && mark.status() == GameClient::Status::connected &&
          poster.status() == GameClient::Status::connected);

    // Posting: on an opted-in player, at least 500, held from the poster.
    act(poster, R::post_bounty, 500, "Mark");
    run(0.3);
    CHECK(server.posted_bounties().empty());  // not opted in yet
    act(mark, R::bounty_flag, 1);
    run(0.3);
    act(poster, R::post_bounty, 100, "Mark");
    act(poster, R::post_bounty, 500, "Poster");
    run(0.3);
    CHECK(server.posted_bounties().empty());  // too little; yourself
    act(poster, R::post_bounty, 500, "Mark");
    run(0.3);
    CHECK(server.posted_bounties().size() == 1 && poster.player_status().credits == 4500);
    CHECK(parse_posted_bounties(store.get_extra(0, "posted_bounties")) == server.posted_bounties());

    // The terminal: three tier-3 marks (Hunter 60), Big Game's tier 4 at double pay, and the player.
    hunter.use_mission_terminal(0);
    run(0.5);
    std::vector<Job> offers = server.job_offers_of(hunter.entity_id());
    // Asked again in the same 10 minutes: the same offers, not a re-roll
    // (docs/XP_BALANCE.md, 4.4).
    hunter.use_mission_terminal(0);
    run(0.5);
    {
        const std::vector<Job>& again = server.job_offers_of(hunter.entity_id());
        CHECK(again.size() == offers.size());
        for (size_t i = 0; i < std::min(again.size(), offers.size()); ++i) {
            CHECK(again[i].id == offers[i].id && again[i].target_name == offers[i].target_name);
        }
    }
    const auto count_kind = [&](JobKind k) {
        return std::count_if(offers.begin(), offers.end(), [&](const Job& c) { return c.kind == k; });
    };
    CHECK(count_kind(JobKind::npc_mark) == 4 && count_kind(JobKind::pvp_mark) == 1);
    const auto player = std::find_if(offers.begin(), offers.end(), [](const Job& c) { return c.kind == JobKind::pvp_mark; });
    CHECK(player != offers.end() && player->quest.reward.credits == 1500 && player->target_name == "Mark");
    CHECK(std::any_of(offers.begin(), offers.end(), [](const Job& c) {
        return c.kind == JobKind::npc_mark && c.quest.summary.find("tier 4 mark, 3 guards") != std::string::npos;
    }));
    const auto first = std::find_if(offers.begin(), offers.end(), [](const Job& c) {
        return c.kind == JobKind::npc_mark && c.quest.summary.find("tier 3 mark, 2 guards") != std::string::npos;
    });
    CHECK(first != offers.end() && first->target_entity == 0);
    if (first == offers.end() || player == offers.end()) return;

    // Taken: its outlaw and two guards spawn; abandoned: they go.
    hunter.accept_quest(job_quest_id(first->id));
    run(0.5);
    CHECK(spawned.size() == 1 && spawned[0].size() == 3);
    CHECK(server.jobs_of(hunter.entity_id()).size() == 1 && server.jobs_of(hunter.entity_id())[0].target_entity == spawned[0][0]);
    CHECK(server.npc_info(spawned[0][0]) && server.npc_info(spawned[0][0])->name == first->target_name);
    // In the quest journal, a mission: its waypoint where the mark was last
    // seen, and the mark and their guards marked as its targets.
    const auto active = [](const GameClient& who, uint64_t job) -> std::optional<net::QuestInfo> {
        for (const net::QuestInfo& q : who.quests().active) {
            if (q.id == job_quest_id(job)) return q;
        }
        return std::nullopt;
    };
    const auto bounty = active(hunter, first->id);
    CHECK(bounty && bounty->mission && bounty->title == first->quest.title && bounty->giver == "Bounty Terminal");
    CHECK(bounty && bounty->has_waypoint && near(bounty->waypoint.x, first->waypoint.x, 1e-3) &&
          near(bounty->waypoint.z, first->waypoint.z, 1e-3));
    CHECK(bounty && std::find(bounty->targets.begin(), bounty->targets.end(), first->target_name) != bounty->targets.end() &&
          std::find(bounty->targets.begin(), bounty->targets.end(), "Guard") != bounty->targets.end());
    hunter.abandon_quest(job_quest_id(first->id));
    run(0.5);
    CHECK(retired.size() == 1 && !server.npc_info(spawned[0][0]));
    CHECK(!active(hunter, first->id) && server.jobs_of(hunter.entity_id()).empty());

    // Another, killed with a toxin dart: paid, and his body lies a while before going.
    hunter.use_mission_terminal(0);
    run(0.5);
    offers = server.job_offers_of(hunter.entity_id());
    const auto second = std::find_if(offers.begin(), offers.end(), [](const Job& c) { return c.kind == JobKind::npc_mark; });
    CHECK(second != offers.end());
    if (second == offers.end()) return;
    const int64_t before = hunter.player_status().credits;
    hunter.accept_quest(job_quest_id(second->id));
    run(0.5);
    CHECK(spawned.size() == 2);
    if (spawned.size() != 2) return;
    net::SpecialistRequest dart;
    dart.action = R::use_ability;
    dart.id = "bh_toxin_dart";
    dart.target = spawned[1][0];
    dart.position = {8, 0, 0};
    hunter.specialist_request(dart);
    run(2.0);
    CHECK(server.jobs_of(hunter.entity_id()).empty());
    CHECK(hunter.player_status().credits == before + second->quest.reward.credits);
    CHECK(retired.size() == 1 && server.npc_info(spawned[1][0]));
    run(31.0);
    CHECK(retired.size() == 2 && !server.npc_info(spawned[1][0]));

    // The player mark: what's posted paid out on top of the base, and gone.
    hunter.use_mission_terminal(0);
    run(0.5);
    offers = server.job_offers_of(hunter.entity_id());
    const auto pvp = std::find_if(offers.begin(), offers.end(), [](const Job& c) { return c.kind == JobKind::pvp_mark; });
    CHECK(pvp != offers.end());
    if (pvp == offers.end()) return;
    const int64_t before_pvp = hunter.player_status().credits;
    hunter.accept_quest(job_quest_id(pvp->id));
    run(0.5);
    // The mark's companion: red to their hunter (they may fight), an ally's to anyone else.
    act(mark, R::companion_summon, 1);
    run(0.5);
    const auto rat = server.companion_of(mark.entity_id());
    CHECK(rat.has_value());
    const auto hostile_to = [&](const GameClient& who) {
        const auto& list = who.field().hostile_companions;
        return rat && std::find(list.begin(), list.end(), rat->entity) != list.end();
    };
    CHECK(hostile_to(hunter) && !hostile_to(poster) && !hostile_to(mark));
    act(mark, R::companion_dismiss, 0);
    run(0.3);
    // Hunted, they're an enemy: a flashbang blinds them (no slow), not the poster beside them.
    net::SpecialistRequest bang;
    bang.action = R::use_ability;
    bang.id = "smg_flashbang";
    bang.position = server.state_of(mark.entity_id()) ? server.state_of(mark.entity_id())->position : Vec3{};
    // (Bug report 260: an outlaw beside the mark is blinded too, its sight
    // gone; before, a flashbang touched players alone.)
    GameServer::NpcCombatSpec thug_spec;
    thug_spec.actor_kind = 3;
    const uint32_t thug = server.add_combat_npc("Thug", bang.position + Vec3{2, 0, 0}, 0, 0, thug_spec);
    hunter.specialist_request(bang);
    run(0.3);
    CHECK(server.impairment(thug).blind > 2.0 && server.impairment(thug).blind_for >= 2.9);
    const auto& flair = hunter.field().flair;
    CHECK(std::any_of(flair.begin(), flair.end(), [&](const auto& f) {
        return f.first == thug && (f.second & state_look::blinded) != 0;
    }));
    server.remove_npc(thug);
    const auto blinded = [&](uint32_t e) {
        const SpecialistState* st = server.specialist_state(e);
        return st && std::any_of(st->effects.begin(), st->effects.end(), [](const TimedEffect& x) {
            return (x.flags & effect_flag::blinded) != 0 && x.modifiers.empty();
        });
    };
    CHECK(blinded(mark.entity_id()) && !blinded(poster.entity_id()) && !blinded(hunter.entity_id()));
    server.npc_melee(hunter.entity_id(), mark.entity_id(), 1e6, DamageType::ballistic);
    run(0.5);
    CHECK(hunter.player_status().credits == before_pvp + 1500);
    CHECK(server.posted_bounties().empty());

    // Given back: when the mark opts out, and when nobody collects in time.
    run(6.0);  // (the mark back on their feet)
    act(poster, R::post_bounty, 700, "Mark");
    run(0.3);
    CHECK(poster.player_status().credits == 3800);
    act(mark, R::bounty_flag, 0);
    run(0.5);
    CHECK(server.posted_bounties().empty() && poster.player_status().credits == 4500);
    act(mark, R::bounty_flag, 1);
    act(poster, R::post_bounty, 600, "Mark");
    run(0.5);
    CHECK(poster.player_status().credits == 3900);
    wall += 101;
    run(1.5);
    CHECK(server.posted_bounties().empty() && poster.player_status().credits == 4500);
}

// A player mark pays its hunter in full once a day, and only once it's been
// open to hunters a while (docs/XP_BALANCE.md: two friends cycled opting in
// and killing); otherwise only what was posted, and a tenth of the experience.
void test_pvp_mark_once_a_day(const SpecialistBook& book, const ProfessionBook& professions, const ItemCatalog& catalog) {
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord hunter_rec = store.create("Hunter", {0, 0, 0}, 0);
    store.save_professions(hunter_rec.id, std::vector<ProfessionProgress>{{"bounty_hunter", professions.xp_for_level(60), 0}});
    store.set_extra(hunter_rec.id, "perks:bounty_hunter", "bh_perk_seeker");
    // (The mark's weapon and armor at 60, as the hunter is: no level gap.)
    const CharacterRecord mark_rec = store.create("Mark", {3, 0, 0}, 0);
    store.save_professions(mark_rec.id, std::vector<ProfessionProgress>{{"carbines", professions.xp_for_level(60), 0},
                                                                         {"unarmored", professions.xp_for_level(60), 0}});
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink hunter_link{links, {2, 1}};
    net::LoopbackLink mark_link{links, {3, 1}};
    int64_t wall = 1'000'000;
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.spawn = {0, 0, 0};
    config.respawn_delay = 1;
    config.wall_clock = [&] { return wall; };
    GameServer server(srv_link, world, config, &store);
    server.set_quests(&no_quests, {}, {{"Bounty Terminal", {0, 0, 0}, 8, "bounty"}});
    server.on_spawn_mark = [&](const std::string& name, Vec3 at, int, int) {
        GameServer::NpcCombatSpec spec;
        spec.actor_kind = 3;
        spec.max_health = 50;
        return std::vector<uint32_t>{server.add_combat_npc(name, at, 0, 0, spec)};
    };
    GameClient hunter(hunter_link, world, ClientConfig{.server = server_ep, .name = "Hunter"});
    GameClient mark(mark_link, world, ClientConfig{.server = server_ep, .name = "Mark"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            hunter.update(now);
            mark.update(now);
        }
    };
    run(1.0);
    CHECK(hunter.status() == GameClient::Status::connected && mark.status() == GameClient::Status::connected);
    net::SpecialistRequest flag;
    flag.action = net::SpecialistRequest::bounty_flag;
    flag.amount = 1;
    mark.specialist_request(flag);
    run(0.5);
    const auto bh_xp = [&] {
        const auto* p = server.professions_of(hunter.entity_id());
        return p ? profession_xp(*p, "bounty_hunter") : 0;
    };
    // Hunted and collected (a new offer window each time): what it paid.
    using Pay = std::pair<int64_t, int64_t>;  // (credits, experience)
    const auto collect = [&]() -> Pay {
        run(config.job_offer_window);
        hunter.use_mission_terminal(0);
        run(0.5);
        std::optional<Job> pvp;
        for (const Job& c : server.job_offers_of(hunter.entity_id())) {
            if (c.kind == JobKind::pvp_mark) pvp = c;
        }
        CHECK(pvp.has_value());
        if (!pvp) return {-1, -1};
        CHECK(pvp->quest.level == 60 && pvp->quest.reward.experience == 3 * level_unit_xp(60));
        hunter.accept_quest(job_quest_id(pvp->id));
        run(0.5);
        const int64_t credits = hunter.player_status().credits;
        const int64_t xp = bh_xp();
        server.npc_melee(hunter.entity_id(), mark.entity_id(), 1e6, DamageType::ballistic);
        run(3.0);  // (and back on their feet)
        CHECK(server.jobs_of(hunter.entity_id()).empty());
        return {hunter.player_status().credits - credits, bh_xp() - xp};
    };
    // 3 u at the mark's combat level (docs/XP_BALANCE.md, Bounty Hunter;
    // 6,400 until 2026-12-22).
    const int64_t full_xp = 3 * level_unit_xp(60);
    const int64_t floor_xp = xp_floor(full_xp);
    // Opened to hunters just now: only what's posted (nothing).
    CHECK(collect() == Pay(0, floor_xp));
    CHECK(hunter.player_status().notice.find("opened to hunters too lately") != std::string::npos ||
          hunter.player_status().notice.starts_with("Mission complete"));
    // Half an hour on: in full.
    wall += config.bounty_opt_in_seconds;
    CHECK(collect() == Pay(pvp_bounty_base, full_xp));
    // Again the same day: only what's posted.
    wall += 3600;
    CHECK(collect() == Pay(0, floor_xp));
    // A day after the first in full: in full again.
    wall += pvp_mark_repeat;
    CHECK(collect() == Pay(pvp_bounty_base, full_xp));
}

// A Smuggler: slicing another's rifle for a fee (a Master Slicer's, half
// again as strong), Lucky, and a contraband run: one package at a time,
// pirates at the drop, the package lost with its runner.
void test_smuggler(const SpecialistBook& book, const ProfessionBook& professions, const ItemCatalog& catalog) {
    Heightfield ground{401, 2.0, -400, -400, std::vector<float>(401 * 401, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord runner_rec = store.create("Runner", {0, 0, 0}, 0);
    store.save_professions(runner_rec.id, std::vector<ProfessionProgress>{{"smuggler", professions.xp_for_level(80), 0}});
    store.set_extra(runner_rec.id, "perks:smuggler", "smg_perk_smoke,smg_perk_getaway,smg_perk_master_slicer,smg_perk_lucky");
    store.update_economy(runner_rec.id, 1000, 0, 0, 0);
    const CharacterRecord owner_rec = store.create("Owner", {3, 0, 0}, 0);
    store.update_economy(owner_rec.id, 2000, 0, 0, 0);
    const ItemInstance rifle = store.grant_item({0, owner_rec.id, "wp_rifle_e11"});

    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink r_link{links, {2, 1}}, o_link{links, {3, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.spawn = {0, 0, 0};
    config.respawn_delay = 1;
    GameServer server(srv_link, world, config, &store);
    // (Contraband is the underworld's: a bounty terminal's.)
    server.set_quests(&no_quests, {}, {{"Bounty Terminal", {0, 0, 0}, 8, "bounty"}});
    int ambushes = 0;
    server.on_spawn_mark = [&](const std::string& name, Vec3 at, int, int guards) {
        ++ambushes;
        GameServer::NpcCombatSpec spec;
        spec.actor_kind = 3;
        spec.max_health = 100;
        std::vector<uint32_t> gang{server.add_combat_npc(name, at, 0, 0, spec)};
        for (int g = 0; g < guards; ++g) gang.push_back(server.add_combat_npc("Pirate", at + Vec3{3, 0, double(g)}, 0, 0, spec));
        return gang;
    };
    GameClient runner(r_link, world, ClientConfig{.server = server_ep, .name = "Runner"});
    GameClient owner(o_link, world, ClientConfig{.server = server_ep, .name = "Owner"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            runner.update(now);
            owner.update(now);
        }
    };
    using R = net::SpecialistRequest;
    const auto act = [&](GameClient& who, uint8_t action, int64_t amount, uint64_t item = 0, std::string id = {},
                         std::string text = {}, uint32_t target = 0) {
        net::SpecialistRequest r;
        r.action = action;
        r.amount = amount;
        r.item_id = item;
        r.id = std::move(id);
        r.text = std::move(text);
        r.target = target;
        who.specialist_request(r);
    };
    run(1.0);
    CHECK(runner.status() == GameClient::Status::connected && owner.status() == GameClient::Status::connected);

    const auto smuggler_xp = [&] {
        const auto* p = server.professions_of(runner.entity_id());
        return p ? profession_xp(*p, "smuggler") : 0;
    };
    const int64_t smuggler_before = smuggler_xp();
    // Asked, and done: the fee to the Smuggler (less the parts), the slice half again as strong.
    act(owner, R::slice_request, 0, rifle.id, "slice_overclock", "Runner");
    run(0.5);
    CHECK(runner.specialist().slice_jobs.size() == 1);
    if (runner.specialist().slice_jobs.empty()) return;
    act(runner, R::slice_answer, int64_t(runner.specialist().slice_jobs[0].id), 0, {}, {}, 1);
    run(0.5);
    CHECK(runner.specialist().slice_jobs.empty());
    CHECK(owner.player_status().credits == 2000 - slice_job_fee);
    CHECK(runner.player_status().credits == 1000 + slice_job_fee - 250);
    const std::vector<ItemInstance> held = store.list_items(owner_rec.id);
    const auto sliced = std::find_if(held.begin(), held.end(), [&](const ItemInstance& i) { return i.id == rifle.id; });
    CHECK(sliced != held.end() && item_slice(*sliced) == "slice_overclock" && std::abs(item_slice_power(*sliced) - 1.5) < 1e-9);
    const SliceDef strong = scaled_slice(*book.slice("slice_overclock"), 1.5);
    CHECK(std::abs(strong.rate - 1.18) < 1e-9 && std::abs(strong.heat - 1.3) < 1e-9);
    // The first slice of a piece teaches in full (960 + 16 a slice level);
    // slicing it again, a tenth (docs/XP_BALANCE.md: re-slicing was a loop).
    {
        const int64_t full = 960 + 16 * int64_t(book.slice("slice_overclock")->level);
        const int64_t first_gain = smuggler_xp() - smuggler_before;
        CHECK(first_gain == full);
        const int64_t before_again = smuggler_xp();
        act(owner, R::slice_request, 0, rifle.id, "slice_overclock", "Runner");
        run(0.5);
        CHECK(runner.specialist().slice_jobs.size() == 1);
        if (!runner.specialist().slice_jobs.empty()) {
            act(runner, R::slice_answer, int64_t(runner.specialist().slice_jobs[0].id), 0, {}, {}, 1);
            run(0.5);
        }
        CHECK(owner.player_status().credits == 2000 - 2 * slice_job_fee);
        CHECK(smuggler_xp() - before_again == full / 10);
    }

    // Lucky: the first killing blow leaves 1 health; the next kills.
    const uint32_t er = runner.entity_id();
    server.npc_melee(0, er, 1e6, DamageType::ballistic);
    run(0.2);
    CHECK(server.alive(er) && server.health_of(er) <= 1.0);
    server.npc_melee(0, er, 1e6, DamageType::ballistic);
    run(0.2);
    CHECK(!server.alive(er));
    run(3.0);
    CHECK(server.alive(er));

    // Contraband: one package at a time.
    runner.use_mission_terminal(0);
    run(0.5);
    std::vector<Job> runs;
    for (const Job& c : server.job_offers_of(runner.entity_id())) {
        if (c.kind == JobKind::contraband) runs.push_back(c);
    }
    CHECK(runs.size() == 2);
    if (runs.size() < 2) return;
    // A short title naming the goods; where and how far in the description.
    CHECK(runs[0].quest.title.starts_with("Contraband Run: ") && runs[0].quest.title.size() < 40);
    CHECK(runs[0].quest.summary.find("drop point") != std::string::npos);
    runner.accept_quest(job_quest_id(runs[0].id));
    runner.accept_quest(job_quest_id(runs[1].id));
    run(0.5);
    CHECK(server.jobs_of(runner.entity_id()).size() == 1);
    // Near the drop, pirates wait.
    MoveState near = *server.state_of(er);
    near.position = runs[0].waypoint + Vec3{60, 0, 0};
    server.set_state(er, near);
    run(0.5);
    CHECK(ambushes == 1);
    // Fallen (Lucky spent first: it's back each life), the package is lost.
    server.npc_melee(0, er, 1e6, DamageType::ballistic);
    run(0.2);
    CHECK(server.alive(er) && server.jobs_of(runner.entity_id()).size() == 1);
    server.npc_melee(0, er, 1e6, DamageType::ballistic);
    run(0.3);
    CHECK(!server.alive(er) && server.jobs_of(runner.entity_id()).empty());
}

// A Ranger: a hunt from a scout terminal (its named quarry spawned, brought
// down by a snare trap), a Trapper's two traps, Survivalist, and an
// Architect's field camp kit pitching a camp.
void test_ranger(const SpecialistBook& book, const ProfessionBook& professions, const ItemCatalog& catalog) {
    Heightfield ground{401, 2.0, -400, -400, std::vector<float>(401 * 401, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord rec = store.create("Scout", {0, 0, 0}, 0);
    store.save_professions(rec.id, std::vector<ProfessionProgress>{{"ranger", professions.xp_for_level(80), 0}});
    store.set_extra(rec.id, "perks:ranger", "rg_perk_tracking,rg_perk_snare_trap,rg_perk_keen_senses,rg_perk_trapper,rg_perk_survivalist");
    ensure_starter_kit(store, rec.id);  // (a loadout to carry the kit in, before the camp kit below)
    const ItemInstance kit = store.grant_item({0, rec.id, "arch_field_camp"});
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink link{links, {2, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    server.set_quests(&no_quests, {}, {{"Scout Terminal", {0, 0, 0}, 8, "scout"}});
    std::vector<std::vector<uint32_t>> retired;
    uint32_t quarry = 0;
    int quarry_level = 0;
    server.on_spawn_quarry = [&](const std::string& name, Vec3, int level) {
        quarry_level = level;
        GameServer::NpcCombatSpec spec;
        spec.actor_kind = 2;
        // The hunt sets it to the hunt's level (Ranger 80), and this hunter's
        // combat level is 1: a trap's 80 lands as a tenth (level_factor).
        spec.max_health = 5;
        quarry = server.add_combat_npc(name + " the Kreetle", {5, 0, 0}, 0, 0, spec);
        return quarry;
    };
    server.on_retire_mark = [&](const std::vector<uint32_t>& gone) {
        retired.push_back(gone);
        for (const uint32_t e : gone) server.remove_npc(e);
    };
    GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Scout"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            client.update(now);
        }
    };
    using R = net::SpecialistRequest;
    const auto act = [&](uint8_t action, int64_t amount) {
        net::SpecialistRequest r;
        r.action = action;
        r.amount = amount;
        client.specialist_request(r);
    };
    const auto trap = [&](Vec3 at) {
        net::SpecialistRequest r;
        r.action = R::use_ability;
        r.id = "rg_trip_trap";
        r.position = at;
        client.specialist_request(r);
    };
    run(1.0);
    CHECK(client.status() == GameClient::Status::connected);
    const uint32_t me = client.entity_id();

    // Survivalist: hurt, then out of the fight, it comes back.
    const double full = server.health_of(me);
    server.npc_melee(0, me, 300, DamageType::ballistic);
    run(0.5);
    const double hurt = server.health_of(me);
    CHECK(hurt > 0 && hurt < full - 50);
    run(12.0);
    CHECK(server.health_of(me) > hurt + 30);

    // A hunt: two offered (tier 4 at Ranger 80); taken, its quarry spawns,
    // an elite of the Ranger's level, not the combat level (bug report 170).
    client.use_mission_terminal(0);
    run(0.5);
    const std::vector<Job> offers = server.job_offers_of(client.entity_id());
    const auto hunt = std::find_if(offers.begin(), offers.end(), [](const Job& c) { return c.kind == JobKind::track; });
    CHECK(std::count_if(offers.begin(), offers.end(), [](const Job& c) { return c.kind == JobKind::track; }) == 2);
    CHECK(hunt != offers.end() && hunt->quest.summary.find("tier 4") != std::string::npos && hunt->target_entity == 0);
    if (hunt == offers.end()) return;
    CHECK(hunt->quest.level == 80 && hunt->quest.summary.find("level 80 elite") != std::string::npos);
    client.accept_quest(job_quest_id(hunt->id));
    run(0.5);
    CHECK(quarry != 0 && server.jobs_of(client.entity_id()).size() == 1 && server.jobs_of(client.entity_id())[0].target_entity == quarry);
    CHECK(quarry_level == 80);
    // The job keeps the bare name; its step names the kind (bug report 325).
    CHECK(server.jobs_of(client.entity_id())[0].target_name == hunt->target_name &&
          hunt->target_name.find(" the ") == std::string::npos);
    CHECK(server.jobs_of(client.entity_id())[0].quest.steps[0].text ==
          "Track down and kill " + hunt->target_name + " the Kreetle");
    // A Trapper's first trap, out of the way; the second, under the quarry, brings it down.
    trap({-5, 0, 0});
    run(0.5);
    CHECK(server.deployable_count() == 1);
    run(30.5);  // the trap's cooldown
    const int64_t before = client.player_status().credits;
    trap({5, 0, 0});
    run(1.5);
    CHECK(server.jobs_of(client.entity_id()).empty() && client.player_status().credits == before + hunt->quest.reward.credits);
    CHECK(server.deployable_count() == 1);  // the first trap's still set (the second sprang)
    run(31.0);
    CHECK(retired.size() == 1);

    // The Architect's camp kit: used, a camp.
    client.use_item(kit.id);
    run(0.5);
    CHECK(server.deployable_count() == 2);
    const std::vector<ItemInstance> left = store.list_items(rec.id);
    CHECK(std::none_of(left.begin(), left.end(), [&](const ItemInstance& i) { return i.id == kit.id; }));
}

// Bug report 325 (the owner, 2026-12-27: "se the like neverending name of the
// quest target? thats a bug"): a hunt's quarry is spawned again at every
// relog, battle and restart, and the job kept its spawned name ("Nightstalker
// the Bull Ronto"), so each spawn added another " the <kind>" to it, saved
// with it. Now the job keeps the bare name and only its step names the kind
// it spawned as: taken, then the terminal used again and again (its offers
// rolled anew), and logged out and in ten times, its kind changing as it
// may, the hunt reads "<Name> the <kind>" every time; and one saved grown
// already is put right when it's taken up again.
void test_hunt_name_kept(const SpecialistBook& book, const ProfessionBook& professions, const ItemCatalog& catalog) {
    // The bare name from any grown one, the Widowmaker's "the" kept.
    CHECK(quarry_base_name("Nightstalker") == "Nightstalker");
    CHECK(quarry_base_name("Nightstalker the Bull Ronto") == "Nightstalker");
    CHECK(quarry_base_name("Nightstalker the Bull Ronto the Canyon Krayt Dragon the Canyon Krayt Dragon the Canyon "
                           "Krayt Dragon the Bull Ronto") == "Nightstalker");
    CHECK(quarry_base_name("the Widowmaker") == "the Widowmaker");
    CHECK(quarry_base_name("the Widowmaker the Kreetle the Kreetle") == "the Widowmaker");
    CHECK(quarry_base_name("Someone Else the Womp Rat the Womp Rat") == "Someone Else");
    CHECK(quarry_base_name(quarry_base_name("Old Scar the Worrt")) == "Old Scar");  // (as often as it's done)

    Heightfield ground{401, 2.0, -400, -400, std::vector<float>(401 * 401, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord rec = store.create("Tracker", {0, 0, 0}, 0);
    store.save_professions(rec.id, std::vector<ProfessionProgress>{{"ranger", professions.xp_for_level(20), 0}});
    store.set_extra(rec.id, "perks:ranger", "rg_perk_tracking");  // (licensed: a trained Ranger)
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    config.planet = "Tatooine";
    GameServer server(srv_link, world, config, &store);
    server.set_quests(&no_quests, {}, {{"Scout Terminal", {0, 0, 0}, 8, "scout"}});
    // A population that turns up a different kind each time (as it could:
    // the kind it's of is the population's), titling it as spawn_quarry does.
    static constexpr const char* kinds[] = {"Bull Ronto", "Canyon Krayt Dragon", "Kreetle"};
    int spawns = 0;
    std::string last_kind;
    std::vector<std::string> asked;
    server.on_spawn_quarry = [&](const std::string& name, Vec3 at, int) {
        asked.push_back(name);
        last_kind = kinds[size_t(spawns++) % std::size(kinds)];
        GameServer::NpcCombatSpec spec;
        spec.actor_kind = 2;
        spec.max_health = 500;
        return server.add_combat_npc(std::format("{} the {}", name, last_kind), at, 0, 0, spec);
    };
    server.on_retire_mark = [&](const std::vector<uint32_t>& gone) {
        for (const uint32_t e : gone) server.remove_npc(e);
    };
    double now = 0;
    const auto run = [&](GameServer& on, GameClient& client, double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            on.update(now);
            client.update(now);
        }
    };
    const auto hunt_shown = [](const GameClient& client) -> const net::QuestInfo* {
        for (const net::QuestInfo& q : client.quests().active) {
            if (job_of_quest(q.id) != 0 && q.title.starts_with("Hunt: ")) return &q;
        }
        return nullptr;
    };
    const auto count_the = [](std::string_view text) {
        int n = 0;
        for (size_t at = text.find(" the "); at != std::string_view::npos; at = text.find(" the ", at + 1)) ++n;
        return n;
    };

    std::string base;
    uint16_t port = 2;
    {
        net::LoopbackLink link{links, {port++, 1}};
        GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Tracker"});
        run(server, client, 1.0);
        CHECK(client.status() == GameClient::Status::connected);
        client.use_mission_terminal(0);
        run(server, client, 0.5);
        for (const Job& j : server.job_offers_of(client.entity_id())) {
            if (j.kind == JobKind::track && base.empty()) {
                base = j.target_name;
                client.accept_quest(j.quest.id);
            }
        }
        run(server, client, 0.5);
        CHECK(!base.empty() && server.jobs_of(client.entity_id()).size() == 1);
        client.disconnect();
        run(server, client, 0.5);
    }
    for (int round = 0; round < 10; ++round) {
        net::LoopbackLink link{links, {port++, 1}};
        GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Tracker"});
        run(server, client, 1.0);
        CHECK(client.status() == GameClient::Status::connected);
        // The terminal's offers rolled again (the hunt taken stays as it is).
        client.use_mission_terminal(0);
        run(server, client, 0.5);
        const std::vector<Job>& jobs = server.jobs_of(client.entity_id());
        CHECK(jobs.size() == 1);
        if (jobs.size() != 1) break;
        const Job& j = jobs[0];
        const std::string titled = base + " the " + last_kind;
        CHECK(j.target_name == base && j.quest.title == "Hunt: " + base);
        CHECK(j.quest.steps[0].text == "Track down and kill " + titled && j.quest.steps[0].target == titled);
        const auto npc = server.npc_info(j.target_entity);
        CHECK(npc && npc->name == titled);
        const net::QuestInfo* shown = hunt_shown(client);
        CHECK(shown != nullptr && shown->title == "Hunt: " + base && !shown->steps.empty() &&
              shown->steps.back() == "Track down and kill " + titled);
        client.disconnect();
        run(server, client, 0.5);
        // What's saved has the bare name, never one grown.
        const std::vector<Job> saved = parse_jobs(store.get_extra(rec.id, "jobs"));
        CHECK(saved.size() == 1 && saved[0].target_name == base);
        CHECK(saved.size() == 1 && count_the(saved[0].quest.steps[0].text) <= 1);
    }
    CHECK(spawns == 11);
    CHECK(std::all_of(asked.begin(), asked.end(), [&](const std::string& n) { return n == base; }));

    // One saved grown before the fix (the owner's, as stored): taken up
    // again, it reads "Nightstalker the <kind>" (here, spawned), or just
    // "Nightstalker" (waiting on another planet).
    const std::string grown = "Nightstalker the Bull Ronto the Canyon Krayt Dragon the Canyon Krayt Dragon the Canyon "
                              "Krayt Dragon the Bull Ronto";
    const auto grown_job = [&] {
        Job j;
        j.kind = JobKind::track;
        j.profession = "ranger";
        j.target_name = grown;
        j.planet = "tatooine";
        j.waypoint = {30, 0, 30};
        j.radius = 100;
        j.tier = 1;
        j.quest.title = "Hunt: Nightstalker";
        j.quest.level = 12;
        QuestStep kill;
        kill.kind = QuestStepKind::kill;
        kill.text = "Track down and kill " + grown;
        kill.target = grown;
        kill.where = j.waypoint;
        kill.radius = 100;
        j.quest.steps = {kill};
        return j;
    };
    {
        const CharacterRecord old = store.create("Old Tracker", {0, 0, 0}, 0);
        store.save_professions(old.id, std::vector<ProfessionProgress>{{"ranger", professions.xp_for_level(20), 0}});
        store.set_extra(old.id, "perks:ranger", "rg_perk_tracking");
        store.set_extra(old.id, "jobs", format_jobs(std::vector<Job>{grown_job()}));
        // On Naboo first: waiting, with the bare name.
        {
            net::LoopbackHub naboo_links;
            net::LoopbackLink naboo_srv{naboo_links, server_ep};
            ServerConfig naboo_config = config;
            naboo_config.planet = "Naboo";
            GameServer naboo(naboo_srv, world, naboo_config, &store);
            naboo.set_quests(&no_quests, {}, {});
            net::LoopbackLink link{naboo_links, {2, 1}};
            GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Old Tracker"});
            run(naboo, client, 1.5);
            CHECK(client.status() == GameClient::Status::connected);
            const std::vector<Job>& jobs = naboo.jobs_of(client.entity_id());
            CHECK(jobs.size() == 1 && jobs[0].target_name == "Nightstalker" &&
                  jobs[0].quest.steps[0].text == "Track down and kill Nightstalker" && jobs[0].target_entity == 0);
            client.disconnect();
            run(naboo, client, 0.5);
        }
        const std::vector<Job> after_naboo = parse_jobs(store.get_extra(old.id, "jobs"));
        CHECK(after_naboo.size() == 1 && after_naboo[0].target_name == "Nightstalker");
        // Back on Tatooine: spawned, and read with its one kind.
        store.set_extra(old.id, "jobs", format_jobs(std::vector<Job>{grown_job()}));
        net::LoopbackLink link{links, {port++, 1}};
        GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Old Tracker"});
        run(server, client, 1.0);
        const std::vector<Job>& jobs = server.jobs_of(client.entity_id());
        CHECK(jobs.size() == 1);
        if (!jobs.empty()) {
            CHECK(asked.back() == "Nightstalker");
            CHECK(jobs[0].target_name == "Nightstalker" &&
                  jobs[0].quest.steps[0].text == "Track down and kill Nightstalker the " + last_kind);
            const net::QuestInfo* shown = hunt_shown(client);
            CHECK(shown != nullptr && !shown->steps.empty() &&
                  shown->steps.back() == "Track down and kill Nightstalker the " + last_kind);
        }
        client.disconnect();
        run(server, client, 0.5);
        const std::vector<Job> saved = parse_jobs(store.get_extra(old.id, "jobs"));
        CHECK(saved.size() == 1 && saved[0].target_name == "Nightstalker");
    }
}

// Admin request 259 ("give ranger scouting ability ... immobilization and a
// progress bar like harvesting and salvaging"): a Ranger's Track, a Bounty
// Hunter's Seeker Probe and HVT Spotting (the world's) and a Bio-Engineer's
// Sample DNA are channels, as a harvest is: held still under a progress bar
// named for it, its pose shown while it lasts, broken off by being moved off
// it or Cancel Action (its cooldown back), and its effect and experience
// only when the bar fills. Their numbers are as they were.
void test_task_channels(const SpecialistBook& book, const ProfessionBook& professions, const ItemCatalog& catalog) {
    // The data: each a channel, its bar's name; Track's numbers unchanged.
    for (const auto& [id, name] : std::initializer_list<std::pair<const char*, const char*>>{
             {"rg_track", "Scouting"}, {"bh_seeker_probe", "Launching seeker"}, {"bh_hvt_world", "Spotting"},
             {"bio_sample", "Sampling"}}) {
        const AbilityDef* a = book.ability(id);
        CHECK(a != nullptr && a->channel > 0 && a->channel <= 3 && a->channel_name == name);
    }
    const AbilityDef* track = book.ability("rg_track");
    CHECK(track && track->cooldown == 30 && track->radius == 250 && track->duration == 30 && track->channel == 3);
    CHECK(held_channel("rg_track") && held_channel(creature_channel) && !held_channel(""));

    Heightfield ground{401, 2.0, -400, -400, std::vector<float>(401 * 401, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const int64_t master = professions.xp_for_level(100);
    const CharacterRecord rec = store.create("Scout", {0, 0, 0}, 0);
    store.save_professions(rec.id, std::vector<ProfessionProgress>{
                                       {"ranger", master, 0}, {"bounty_hunter", master, 0}, {"bio_engineer", master, 0}});
    for (const char* id : {"ranger", "bounty_hunter", "bio_engineer"}) store.set_extra(rec.id, std::string("trained:") + id, "100");
    store.set_extra(rec.id, "perks:ranger", "rg_perk_tracking");
    store.set_extra(rec.id, "perks:bounty_hunter", "bh_perk_seeker");
    store.set_extra(rec.id, "perks:bio_engineer", "bio_perk_sampling");
    ensure_starter_kit(store, rec.id);
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink link{links, {2, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    server.set_quests(&no_quests, {}, {{"Bounty Terminal", {0, 0, 0}, 8, "bounty"}});
    server.set_looks({"object/mobile/shared_womp_rat.iff"});
    // A bounty's mark, far off (alone: no guards).
    std::vector<uint32_t> gang;
    server.on_spawn_mark = [&](const std::string& name, Vec3, int, int) {
        GameServer::NpcCombatSpec spec;
        spec.actor_kind = 3;
        spec.max_health = 1000;
        gang = {server.add_combat_npc(name, {150, 0, 150}, 0, 0, spec)};
        return gang;
    };
    server.on_retire_mark = [&](const std::vector<uint32_t>& g) {
        for (const uint32_t e : g) server.remove_npc(e);
    };
    // A womp rat, to track and to sample.
    GameServer::NpcCombatSpec beast;
    beast.actor_kind = 2;
    beast.max_health = 135;
    const uint32_t rat = server.add_combat_npc("Womp Rat", {3, 0, 0}, 0, 1, beast);
    GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Scout"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            client.update(now);
        }
    };
    run(1.0);
    CHECK(client.status() == GameClient::Status::connected);
    const uint32_t me = client.entity_id();
    const SpecialistState* spec = server.specialist_state(me);
    CHECK(spec != nullptr);
    if (spec == nullptr) return;
    const auto use = [&](const char* id, uint32_t target) {
        net::SpecialistRequest r;
        r.action = net::SpecialistRequest::use_ability;
        r.id = id;
        r.target = target;
        client.specialist_request(r);
    };
    const auto xp_of = [&](const char* id) {
        const auto* p = server.professions_of(me);
        return p ? profession_xp(*p, id) : 0;
    };
    const auto marked = [&](uint32_t e, uint8_t kind) {
        for (const net::FieldMark& m : server.field_state_for(me).marks) {
            if (m.entity == e && m.kind == kind) return true;
        }
        return false;
    };
    const auto posing = [&](const std::string& action) {  // its pose, under way
        for (const net::FieldAction& f : server.field_state_for(me).actions) {
            if (f.entity == me && f.action == action) return f.ongoing;
        }
        return false;
    };
    const auto cooldown = [&](const char* id) {
        const auto it = spec->cooldowns.find(id);
        return it == spec->cooldowns.end() ? 0.0 : it->second;
    };
    const auto flat_distance = [](Vec3 a, Vec3 b) { return std::hypot(a.x - b.x, a.z - b.z); };
    const auto here = [&] { return server.state_of(me)->position; };
    const auto notice = [&] { return client.player_status().notice; };

    // Track: a channel, held still under the bar, scouting's pose the while;
    // no trails and no experience yet.
    const int64_t ranger_xp = xp_of("ranger");
    const Vec3 start = here();
    use("rg_track", 0);
    run(0.5);
    CHECK(spec->channel == "rg_track" && client.specialist().channel == "rg_track");
    CHECK(posing("rg_track"));
    GameClient::Controls go;
    go.forward = 1;
    go.sprint = true;
    client.set_input(go);
    run(1.0);
    CHECK(flat_distance(here(), start) < 0.5 && spec->channel == "rg_track");
    CHECK(!marked(rat, net::FieldMark::tracked) && xp_of("ranger") == ranger_xp);
    client.set_input({});
    run(0.2);
    // Moved off it (a blow's shove): broken off, nothing found, its cooldown back.
    MoveState shoved = *server.state_of(me);
    shoved.position.z += 3;
    server.set_state(me, shoved);
    run(0.3);
    CHECK(spec->channel.empty() && notice() == "Interrupted");
    run(3.0);
    CHECK(!marked(rat, net::FieldMark::tracked) && xp_of("ranger") == ranger_xp);
    CHECK(cooldown("rg_track") < 1e-6);
    // Again, kept still to the end: the trails, the experience, the cooldown.
    use("rg_track", 0);
    run(2.5);
    CHECK(spec->channel == "rg_track" && !marked(rat, net::FieldMark::tracked) && xp_of("ranger") == ranger_xp);
    run(1.0);
    CHECK(spec->channel.empty() && client.specialist().channel.empty());
    CHECK(marked(rat, net::FieldMark::tracked) && notice() == "You pick up 1 trail(s)");
    CHECK(xp_of("ranger") > ranger_xp);
    CHECK(cooldown("rg_track") > 20);
    // Free to move again.
    const Vec3 done_at = here();
    client.set_input(go);
    run(1.0);
    client.set_input({});
    CHECK(flat_distance(here(), done_at) > 2);
    shoved = *server.state_of(me);
    shoved.position = {1, 0, 2};  // (back beside the rat)
    server.set_state(me, shoved);
    run(0.5);

    // Sample DNA: held still the same way now, and Cancel Action ends it with
    // no sample and its cooldown back; kept still, the sample.
    use("bio_sample", rat);
    run(0.5);
    CHECK(spec->channel == "bio_sample" && posing("bio_sample"));
    const Vec3 sampling_at = here();
    client.set_input(go);
    run(1.0);
    client.set_input({});
    CHECK(flat_distance(here(), sampling_at) < 0.5 && spec->channel == "bio_sample");
    net::SpecialistRequest cancel;
    cancel.action = net::SpecialistRequest::cancel_action;
    client.specialist_request(cancel);
    run(0.3);
    CHECK(spec->channel.empty() && spec->samples.empty() && cooldown("bio_sample") < 1e-6);
    use("bio_sample", rat);
    run(3.5);
    CHECK(spec->channel.empty() && spec->samples.size() == 1);

    // Seeker Probe: nothing to seek, refused at once (no channel); with a
    // mark, a channel, and the mark shown (and its experience) when it's done.
    use("bh_seeker_probe", 0);
    run(0.3);
    CHECK(spec->channel.empty() && notice() == "No marks to seek");
    client.use_mission_terminal(0);
    run(0.5);
    const std::vector<Job> offers = server.job_offers_of(me);
    const auto bounty = std::find_if(offers.begin(), offers.end(), [](const Job& j) { return j.kind == JobKind::npc_mark; });
    CHECK(bounty != offers.end());
    if (bounty == offers.end()) return;
    client.accept_quest(job_quest_id(bounty->id));
    run(0.5);
    CHECK(gang.size() == 1 && server.jobs_of(me).size() == 1 && server.jobs_of(me)[0].target_entity == gang[0]);
    const int64_t hunter_xp = xp_of("bounty_hunter");
    use("bh_seeker_probe", 0);
    run(1.0);
    CHECK(spec->channel == "bh_seeker_probe" && posing("bh_seeker_probe") && xp_of("bounty_hunter") == hunter_xp);
    run(1.5);
    CHECK(spec->channel.empty() && !gang.empty() && marked(gang[0], net::FieldMark::bounty));
    CHECK(xp_of("bounty_hunter") > hunter_xp && cooldown("bh_seeker_probe") > 20);
}

// An Entertainer's terminal gigs play only for safe audiences (bug report
// 182: a gig for Feinu, a quest escort held by a camp of swoopers out on the
// palace road). Quest people count only inside a town's bounds, never one a
// quest escorts, and nothing within 40 m of a lair's or camp's edge; with no
// safe audience, the gig is at the terminal's own town.
void test_gigs(const ProfessionBook& professions, const ItemCatalog& catalog) {
    // Where the gigs are offered, for a hub with these people, towns and hostile groups.
    const auto offered = [&](const QuestBook& book, std::vector<net::QuestNpc> people,
                             std::vector<PlacementKeepout> hostile) {
        Heightfield ground{401, 2.0, -400, -400, std::vector<float>(401 * 401, 0.0f)};
        World world{ground};
        MemoryCharacterStore store;
        store.create("Dancer", {0, 0, 0}, 0);
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink link{links, {2, 1}};
        ServerConfig config;
        config.catalog = &catalog;
        config.professions = &professions;
        config.spawn = {0, 0, 0};
        GameServer server(srv_link, world, config, &store);
        server.set_towns({{"home", "Home", {0, 0, 0}, 200}});
        server.set_hostile_groups(std::move(hostile));
        server.set_quests(&book, std::move(people), {{"Entertainer Terminal", {0, 0, 0}, 8, "entertainer"}});
        GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Dancer"});
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
                server.update(now);
                client.update(now);
            }
        };
        run(1.0);
        client.use_mission_terminal(0);
        run(0.5);
        std::vector<Job> gigs;
        for (const Job& j : server.job_offers_of(client.entity_id())) {
            if (j.kind == JobKind::gig) gigs.push_back(j);
        }
        return gigs;
    };
    const auto names = [](const std::vector<Job>& gigs) {
        std::vector<std::string> out;
        for (const Job& j : gigs) out.push_back(j.target_name);
        std::sort(out.begin(), out.end());
        return out;
    };

    QuestBook book;
    QuestDef rescue;
    rescue.id = "rescue";
    rescue.giver = "Dancer";
    QuestStep escort;
    escort.kind = QuestStepKind::escort;
    escort.npc = "Escort Girl";
    escort.where = Vec3{0, 0, 0};
    escort.radius = 12;
    rescue.steps = {escort};
    book.add(rescue);
    const net::QuestNpc dancer{1, "Cantina Dancer", {50, 0, 0}, false};   // in town, no camp near: fine
    const net::QuestNpc rider{2, "Outrider", {300, 0, 0}, false};         // past the town's 200 m
    const net::QuestNpc girl{3, "Escort Girl", {60, 0, 10}, false};       // a quest's escort
    const net::QuestNpc cook{4, "Camp Cook", {-80, 0, 0}, false};         // 24 m off a camp's edge
    const PlacementKeepout camp{"Swoopers", {-110, 0, 0}, 6};

    // Only the one safe person is offered, though four people are about.
    std::vector<Job> gigs = offered(book, {dancer, rider, girl, cook}, {camp});
    CHECK(names(gigs) == std::vector<std::string>{"Cantina Dancer"});
    CHECK(!gigs.empty() && gigs[0].waypoint.x == 50 && gigs[0].radius == 15);
    // Move the camp 35 m further off (59 m from the cook's spot to its edge): the cook is fine too.
    gigs = offered(book, {dancer, cook}, {{"Swoopers", {-145, 0, 0}, 6}});
    CHECK(names(gigs) == std::vector<std::string>({"Camp Cook", "Cantina Dancer"}));
    // A lair next to the dancer takes him off the list too; the gig falls back
    // to the terminal's town, at the terminal.
    gigs = offered(book, {dancer, rider, girl}, {{"a creature lair", {50, 0, 30}, 25}});
    CHECK(names(gigs) == std::vector<std::string>{"Home"});
    CHECK(gigs.size() == 1 && gigs[0].waypoint.x == 0 && gigs[0].waypoint.z == 0 && gigs[0].radius == 15);
    // Without a quest book's escort the girl is as good as the dancer.
    gigs = offered(no_quests, {girl}, {});
    CHECK(names(gigs) == std::vector<std::string>{"Escort Girl"});
}

// A Merchant at a gear vendor: a Haggler pays 10% less, and buying there and
// selling junk to a junk dealer earn Merchant experience (gear isn't bought
// back); anyone sells on the bazaar.
// Bio-Engineering on one creature (docs/XP_BALANCE.md): a creature gives one
// DNA sample (respawned, it's another creature). (Taming, and its floor for a
// kind tamed before, went with admin request 241.)
void test_once_per_creature(const SpecialistBook& book, const ProfessionBook& professions, const ItemCatalog& catalog) {
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const int64_t master = professions.xp_for_level(100);
    const CharacterRecord vet = store.create("Veteran", {0, 0, 0}, 0);
    store.save_professions(vet.id, std::vector<ProfessionProgress>{{"creature_handler", master, 0}, {"bio_engineer", master, 0}});
    for (const char* id : {"creature_handler", "bio_engineer"}) store.set_extra(vet.id, std::string("trained:") + id, "100");
    store.set_extra(vet.id, "perks:bio_engineer", "bio_perk_sampling");
    ensure_starter_kit(store, vet.id);
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink vet_link{links, {2, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    server.set_looks({"object/mobile/shared_womp_rat.iff"});
    GameServer::NpcCombatSpec rat_spec;
    rat_spec.actor_kind = 2;
    rat_spec.max_health = 135;
    const uint32_t rat = server.add_combat_npc("Womp Rat", {4, 0, 0}, 0, 1, rat_spec);
    GameClient vet_client(vet_link, world, ClientConfig{.server = server_ep, .name = "Veteran"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            vet_client.update(now);
        }
    };
    run(1.6);
    CHECK(vet_client.status() == GameClient::Status::connected);
    const uint32_t me = vet_client.entity_id();
    const auto use = [&](const char* ability) {
        net::SpecialistRequest r;
        r.action = net::SpecialistRequest::use_ability;
        r.id = ability;
        r.target = rat;
        vet_client.specialist_request(r);
    };
    const auto xp_of = [&](const char* id) {
        const auto* p = server.professions_of(me);
        return p ? profession_xp(*p, id) : 0;
    };
    const SpecialistState* spec = server.specialist_state(me);
    CHECK(spec != nullptr);
    if (spec == nullptr) return;

    // Sampled once; again, refused, with no sample and no experience; respawned, a new creature.
    use("bio_sample");
    run(3.5);
    CHECK(spec->samples.size() == 1);
    const int64_t bio_after_one = xp_of("bio_engineer");
    CHECK(bio_after_one > master);
    run(1.5);  // (Sample DNA's cooldown)
    use("bio_sample");
    run(3.5);
    CHECK(spec->samples.size() == 1 && spec->channel.empty());
    CHECK(vet_client.player_status().notice == "You've already taken a sample from this Womp Rat");
    CHECK(xp_of("bio_engineer") == bio_after_one);
    server.respawn_npc(rat, {4, 0, 0}, 0);
    run(1.5);
    use("bio_sample");
    run(3.5);
    CHECK(spec->samples.size() == 2 && xp_of("bio_engineer") > bio_after_one);
}

// Training a mount: the first of each kind pays in full, another of a kind
// trained before the floor (hatch, train, release would be a loop: docs/XP_BALANCE.md).
void test_mount_training(const SpecialistBook& book, const ProfessionBook& professions, const ItemCatalog& catalog) {
    Heightfield ground{101, 2.0, -100, -100, std::vector<float>(101 * 101, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord rec = store.create("Wrangler", {0, 0, 0}, 0);
    store.save_professions(rec.id, std::vector<ProfessionProgress>{{"creature_handler", professions.xp_for_level(100), 0}});
    store.set_extra(rec.id, "perks:creature_handler", "ch_perk_breeder");
    std::string datapad;
    datapad += format_companion({1, "bantha", "Big", "tamed", 1, 1, 1, 0, {}, false}) + "\n";
    datapad += format_companion({2, "bantha", "Bigger", "tamed", 1, 1, 1, 0, {}, false}) + "\n";
    datapad += format_companion({3, "eopie", "Slow", "tamed", 1, 1, 1, 0, {}, false}) + "\n";
    store.set_extra(rec.id, "datapad", datapad);
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink link{links, {2, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Wrangler"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            client.update(now);
        }
    };
    run(1.0);
    CHECK(client.status() == GameClient::Status::connected);
    const auto ch_xp = [&] {
        const auto* p = server.professions_of(client.entity_id());
        return p ? profession_xp(*p, "creature_handler") : 0;
    };
    const auto train = [&](int64_t record) {
        const int64_t before = ch_xp();
        net::SpecialistRequest r;
        r.action = net::SpecialistRequest::companion_mount;
        r.amount = record;
        client.specialist_request(r);
        run(0.4);
        return ch_xp() - before;
    };
    const int64_t full = 2400;
    CHECK(train(1) == full);
    CHECK(train(2) == xp_floor(2400));
    CHECK(train(3) == full);  // another kind
    CHECK(xp_floor(0) == 0 && xp_floor(5) == 1 && xp_floor(300) == 30);
}

// docs/COMPANIONS.md: a companion saved before Mks takes its owner's
// handling level's Mk on login, and one above its owner's Mk is refused.
// docs/COMPANIONS.md, Phase 3: where grades and sockets come from.
void test_companion_sources(const SpecialistBook& book) {
    const auto sums_to_one = [](const auto& odds) {
        double t = 0;
        for (const double v : odds) t += v;
        return near(t, 1, 1e-9);
    };
    // Eggs: the sample's quality the main thing. The doc's table, pinned.
    const CompanionGradeOdds low = egg_grade_odds(0.3, 10);
    const CompanionGradeOdds mid = egg_grade_odds(0.6, 50);
    const CompanionGradeOdds high = egg_grade_odds(0.95, 100);
    CHECK(sums_to_one(low) && sums_to_one(mid) && sums_to_one(high));
    CHECK(near(low[0], 0.319, 1e-3) && near(low[1], 0.525, 1e-3) && near(low[2], 0.146, 1e-3) && near(low[3], 0.0102, 1e-4));
    CHECK(near(mid[0], 0.109, 1e-3) && near(mid[1], 0.492, 1e-3) && near(mid[2], 0.377, 1e-3) && near(mid[3], 0.0231, 1e-4));
    CHECK(near(high[0], 0.034, 1e-3) && near(high[1], 0.340, 1e-3) && near(high[2], 0.580, 1e-3) &&
          near(high[3], 0.0465, 1e-4) && near(egg_grade_odds(0.95, 100, 2)[3], 0.093, 1e-3));
    // (The level moves the bell, not Exceptional.)
    CHECK(egg_grade_odds(0.5, 100)[2] > egg_grade_odds(0.5, 1)[2] && near(egg_grade_odds(0.5, 100)[3], egg_grade_odds(0.5, 1)[3]));
    // Sockets: a master's best sample 9 / 21.5 / 17.7%.
    const auto best = egg_socket_odds(0.95);
    CHECK(near(best[1], 0.091, 2e-3) && near(best[2], 0.215, 2e-3) && near(best[3], 0.177, 2e-3));
    CHECK(egg_socket_odds(0.3)[3] < 0.025 && sums_to_one(egg_socket_odds(0.3)));
    CHECK(near(egg_sample_quality(DnaSample{1, "a", 0.8}, nullptr), 0.8));
    const DnaSample sb{2, "b", 0.3};
    CHECK(near(egg_sample_quality(DnaSample{1, "a", 0.8}, &sb), 0.6));
    // Rolls: the best on the lowest (the old wild tame's odds, 25 / 55 / 18 / 2).
    const CompanionGradeOdds wild{0.25, 0.55, 0.18, 0.02};
    CHECK(roll_companion_grade(wild, 0.0) == ItemGrade::exceptional && roll_companion_grade(wild, 0.05) == ItemGrade::fine &&
          roll_companion_grade(wild, 0.5) == ItemGrade::standard && roll_companion_grade(wild, 0.9) == ItemGrade::flawed);
    CHECK(roll_companion_lean(0) == CompanionLean::balanced && roll_companion_lean(1) == CompanionLean::swift);
    // A spliced egg leans toward the second creature.
    const CompanionTemplate& rat = *book.companion("womp_rat");
    const CompanionTemplate& bantha = *book.companion("bantha");
    CHECK(spliced_lean(rat, bantha, 0) == CompanionLean::sturdy);
    CHECK(spliced_lean(rat, rat, 0.99) == CompanionLean::swift);  // (nothing to lean toward: rolled)
    CHECK(companion_sockets_note(0).empty() && companion_sockets_note(1) == ", 1 enhancement slot" &&
          companion_sockets_note(2) == ", 2 enhancement slots");
}

void test_companion_marks(const SpecialistBook& book, const ProfessionBook& professions, const ItemCatalog& catalog) {
    Heightfield ground{101, 2.0, -100, -100, std::vector<float>(101 * 101, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord rec = store.create("Handler", {0, 0, 0}, 0);
    store.save_professions(rec.id, std::vector<ProfessionProgress>{{"creature_handler", professions.xp_for_level(50), 0}});
    store.set_extra(rec.id, "perks:creature_handler", "ch_perk_breeder");
    CompanionRecord proud{2, "womp_rat", "Proud", "tamed", 1, 1, 1, 0, {}, false};
    proud.mark = 6;
    CompanionRecord young{3, "womp_rat", "Young", "tamed", 1, 1, 1, 0, {}, false};
    young.mark = 2;
    young.sockets = 2;
    // Augments to fit (docs/COMPANIONS.md, 4).
    const ItemInstance graft = store.grant_item({0, rec.id, "caug_adrenal_graft"});
    const ItemInstance sinew = store.grant_item({0, rec.id, "caug_fleet_sinew"});
    const ItemInstance plating = store.grant_item({0, rec.id, "dmod_armor_plating"});
    std::string datapad = "1|womp_rat|Old|tamed|0.9500|1.0000|1.0000|1.0000|0||0|0|0|0\n";
    datapad += format_companion(proud) + "\n";
    datapad += format_companion(young) + "\n";
    store.set_extra(rec.id, "datapad", datapad);
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink link{links, {2, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Handler"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            client.update(now);
        }
    };
    run(1.0);
    CHECK(client.status() == GameClient::Status::connected);
    const auto& spec = client.specialist();
    CHECK(spec.companions.size() == 3);
    if (spec.companions.size() != 3) return;
    // Creature Handler 50: Mk V; its quality 0.95, Exceptional.
    CHECK(spec.companions[0].mark == 5 && spec.companions[0].grade == ItemGrade::exceptional);
    CHECK(spec.companions[1].mark == 6);
    const auto summon = [&](int64_t id) {
        net::SpecialistRequest r;
        r.action = net::SpecialistRequest::companion_summon;
        r.amount = id;
        client.specialist_request(r);
        run(0.5);
    };
    summon(2);
    CHECK(client.specialist().active_companion == 0);
    CHECK(client.player_status().notice == "Proud is Mk VI: fielding it needs Creature Handler 60");
    summon(1);
    CHECK(client.specialist().active_companion == 1);
    // Kills toward Mks (docs/COMPANIONS.md, 1): Old is Mk V, and Mk VI needs
    // Creature Handler 60, so nothing counts.
    const SpecialistState* state = server.specialist_state(client.entity_id());
    CHECK(state != nullptr);
    if (state == nullptr) return;
    for (int i = 0; i < 40; ++i) server.award_companion_kill(client.entity_id(), 50);
    run(0.3);
    CHECK(state->companions[0].mark == 5 && state->companions[0].mark_xp == 0);
    // Young, Mk II: 90 units to Mk III (a dungeon boss's 25 four times: 100).
    summon(3);
    CHECK(client.specialist().active_companion == 3);
    for (int i = 0; i < 4; ++i) server.award_companion_kill(client.entity_id(), 50, companion_dungeon_boss_units);
    run(0.5);
    CHECK(state->companions[2].mark == 3 && near(state->companions[2].mark_xp, 10, 1e-6));
    CHECK(client.player_status().notice == "Young is Mk III now");
    // Out, it's stronger at once (Mk II's x1.2 to Mk III's x1.3).
    const auto mk3 = server.companion_of(client.entity_id());
    CHECK(mk3 && near(mk3->stats.max_health, book.companion("womp_rat")->health * 1.3, 1e-6));
    CHECK(client.specialist().companions.size() == 3 && client.specialist().companions[2].mark == 3);
    // Not out, no progress: Old's datapad record stays as it was.
    CHECK(state->companions[1].mark == 6 && state->companions[1].mark_xp == 0);
    // A battle's units: here, at once.
    server.award_companion_battle("Handler", 3, 20);
    CHECK(near(state->companions[2].mark_xp, 30, 1e-6));

    // Fitting augments (docs/COMPANIONS.md, 4), from the datapad, Young out.
    const auto fit = [&](int64_t companion, uint64_t item, uint32_t socket) {
        net::SpecialistRequest r;
        r.action = net::SpecialistRequest::fit_companion_augment;
        r.amount = companion;
        r.item_id = item;
        r.target = socket;
        client.specialist_request(r);
        run(0.4);
    };
    const auto carried = [&](const std::string& def) {
        for (const ItemInstance& i : store.list_items(rec.id)) {
            if (i.def_id == def) return true;
        }
        return false;
    };
    const auto out_before = server.companion_of(client.entity_id());
    CHECK(out_before && out_before->record == 3);
    fit(3, plating.id, 0);
    CHECK(client.player_status().notice == "Armor Plating fits droids, not Young" && carried("dmod_armor_plating"));
    fit(1, graft.id, 0);
    CHECK(client.player_status().notice == "Old has no enhancement slots" && carried("caug_adrenal_graft"));
    fit(3, graft.id, 2);
    CHECK(client.player_status().notice == "no such slot" && carried("caug_adrenal_graft"));
    fit(3, graft.id, 0);
    CHECK(client.player_status().notice == "Fitted Adrenal Graft into Young." && !carried("caug_adrenal_graft"));
    CHECK(state->companions[2].augments.size() == 2 && state->companions[2].augments[0] == "caug_adrenal_graft");
    // Out now, it fights as fitted: quicker, and its health in proportion.
    const auto out_after = server.companion_of(client.entity_id());
    CHECK(out_before && out_after && near(out_after->stats.attack_cooldown, out_before->stats.attack_cooldown / 1.06, 1e-9));
    CHECK(out_after && near(out_after->stats.max_health, out_before->stats.max_health * 0.95 * 1.025, 1e-6));
    // Over a filled socket: the old one destroyed.
    fit(3, sinew.id, 0);
    CHECK(client.player_status().notice == "Fitted Fleet Sinew into Young; the Adrenal Graft in that slot is destroyed.");
    CHECK(state->companions[2].augments[0] == "caug_fleet_sinew" && !carried("caug_fleet_sinew"));
    CHECK(client.specialist().companions.size() == 3 && client.specialist().companions[2].augments[0] == "caug_fleet_sinew");
}

// Companion perks (docs/COMPANIONS.md, 3): the thirty, what picks do to a
// companion's stats, the pick rules, and a raised companion's behaviors on
// a live server.
void test_companion_perks(const SpecialistBook& book, const ProfessionBook& professions, const ItemCatalog& catalog) {
    CHECK(book.companion_perks().size() == 30);
    for (int mk = 1; mk <= 10; ++mk) {
        for (int col = 0; col < 3; ++col) CHECK(book.companion_perk(mk, col) != nullptr);
    }
    CHECK(book.companion_perk(3, 0) && book.companion_perk(3, 0)->behavior == CompanionBehavior::signature);
    CHECK(book.companion_perk(10, 2) && book.companion_perk(10, 2)->name == "Second Wind");
    CHECK(book.companion_perk(1, 0) && book.companion_perk(1, 0)->behavior == CompanionBehavior::none);
    // A creature's Signature: its wild kind's specials, from the hubs' spawns.
    const CompanionTemplate* rat = book.companion("womp_rat");
    CHECK(rat != nullptr);
    if (rat == nullptr) return;
    const CompanionSignature* sig = book.signature(rat->look);
    CHECK(sig != nullptr && !sig->uses.empty());
    if (sig != nullptr && !sig->uses.empty()) {
        CHECK(book.npc_specials().specials()[sig->uses[0].special].id == "intimidationattack");
    }

    // Stats: a pick at each Mk reached, none above it; one switched off.
    CompanionRecord r{1, "womp_rat", "Rex", "tamed", 1, 1, 1, 0, {}, false};
    r.mark = 5;
    const CompanionStats plain = companion_stats(book, *rat, r);
    r.perks = {1, 2, 3, 2, 1, 0, 1, 0, 0, 0};  // Ferocity, Thick Skin, Sniff, Bodyguard, Ferocity II; Rend at Mk VII
    CompanionStats picked = companion_stats(book, *rat, r);
    CHECK(near(picked.damage, plain.damage * 1.04 * 1.04, 1e-9));
    CHECK(near(picked.mitigation, plain.mitigation + 0.04, 1e-9));
    CHECK(near(picked.max_health, plain.max_health, 1e-9));
    CHECK(picked.has(CompanionBehavior::sniff) && picked.has(CompanionBehavior::bodyguard));
    CHECK(!picked.has(CompanionBehavior::rend));  // (Mk VII not reached)
    r.behaviors_off = 1u << 3;                    // Bodyguard off
    picked = companion_stats(book, *rat, r);
    CHECK(picked.has(CompanionBehavior::sniff) && !picked.has(CompanionBehavior::bodyguard));
    // Fleet and Keen Senses: speed, its sprint, reach and notice.
    r.perks = {3, 3, 0, 0, 3, 0, 0, 0, 0, 0};
    picked = companion_stats(book, *rat, r);
    CHECK(near(picked.speed, plain.speed * 1.08 * 1.08, 1e-9) && near(picked.sprint_drain, 0.8, 1e-9));
    CHECK(near(picked.reach, 3, 1e-9) && near(picked.notice, 5, 1e-9));
    // A support droid reads damage and attack rate as healing.
    CompanionRecord medic{2, "droid_surgical", "Medic", "assembled", 1, 1, 1, 0, {"dmod_bacta_sprayer"}, false};
    medic.mark = 2;
    if (const CompanionTemplate* surgical = book.companion("droid_surgical")) {
        const CompanionStats before = companion_stats(book, *surgical, medic);
        medic.perks = {1, 1, 0, 0, 0, 0, 0, 0, 0, 0};  // Ferocity, Quick Strikes
        const CompanionStats after = companion_stats(book, *surgical, medic);
        CHECK(before.role == CompanionRole::support);
        CHECK(near(after.healing, before.healing * 1.04 * 1.05, 1e-9));
        CHECK(near(after.damage, before.damage, 1e-9) && near(after.attack_cooldown, before.attack_cooldown, 1e-9));
    } else {
        CHECK(false);
    }
    // The pick rules.
    CHECK(companion_perk_pick_problem(r, 6, 1) == "Rex isn't Mk VI yet");
    CHECK(companion_perk_pick_problem(r, 6, 0).empty());
    CHECK(companion_perk_pick_problem(r, 5, 2).empty());
    CHECK(companion_perk_pick_problem(r, 11, 1) == "no such Mk");
    CHECK(companion_perk_pick_problem(r, 1, 4) == "no such companion perk");
    // Saved and read back.
    r.behaviors_off = 0x2A;
    const auto back = parse_companion(format_companion(r));
    CHECK(back && back->perks == r.perks && back->behaviors_off == 0x2A);

    // Live: a Creature Handler 100 with a Mk X womp rat and a Mk II one.
    Heightfield ground{101, 2.0, -100, -100, std::vector<float>(101 * 101, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord rec = store.create("Keeper", {0, 0, 0}, 0);
    store.save_professions(rec.id, std::vector<ProfessionProgress>{{"creature_handler", professions.xp_for_level(100), 0}});
    store.set_extra(rec.id, "perks:creature_handler", "ch_perk_breeder");
    CompanionRecord rex{2, "womp_rat", "Rex", "tamed", 1, 1, 1, 0, {}, false};
    rex.mark = 10;
    CompanionRecord pup{3, "womp_rat", "Pup", "tamed", 1, 1, 1, 0, {}, false};
    pup.mark = 2;
    store.set_extra(rec.id, "datapad", format_companion(rex) + "\n" + format_companion(pup) + "\n");
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink link{links, {2, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Keeper"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            client.update(now);
        }
    };
    run(1.0);
    CHECK(client.status() == GameClient::Status::connected);
    const SpecialistState* state = server.specialist_state(client.entity_id());
    CHECK(state != nullptr && state->companions.size() == 2);
    if (state == nullptr || state->companions.size() != 2) return;
    const auto request = [&](uint8_t action, int64_t amount, uint32_t target, const std::string& id = {}) {
        net::SpecialistRequest q;
        q.action = action;
        q.amount = amount;
        q.target = target;
        q.id = id;
        client.specialist_request(q);
        run(0.4);
    };
    const auto pick = [&](int64_t companion, int mk, int choice) {
        request(net::SpecialistRequest::pick_companion_perk, companion, uint32_t(mk * 4 + choice));
    };
    const auto turn = [&](int64_t companion, int mk, bool on) {
        request(net::SpecialistRequest::switch_companion_behavior, companion, uint32_t(mk), on ? "on" : "off");
    };
    const auto said = [&] { return client.player_status().notice; };
    const double full = server.health_of(client.entity_id());  // (at full health: its max)
    request(net::SpecialistRequest::companion_summon, 2, 0);
    CHECK(client.specialist().active_companion == 2);
    const auto out = [&] { return server.companion_of(client.entity_id()); };
    const auto base = out();
    CHECK(base.has_value());
    if (!base) return;
    pick(3, 3, 1);
    CHECK(said() == "Pup isn't Mk III yet" && state->companions[1].perks[2] == 0);
    pick(2, 1, 1);  // Ferocity
    CHECK(said() == "Rex knows Ferocity (Mk I).");
    pick(2, 2, 2);   // Thick Skin
    pick(2, 3, 2);   // Taunt
    pick(2, 4, 3);   // Fetch
    pick(2, 7, 2);   // Rally
    pick(2, 10, 3);  // Second Wind
    CHECK(said() == "Rex knows Second Wind (Mk X).");
    CHECK(state->companions[0].perks == (std::array<uint8_t, 10>{1, 2, 2, 3, 0, 0, 2, 0, 0, 3}));
    CHECK(client.specialist().companions.size() == 2 && client.specialist().companions[0].perks[9] == 3);
    // Out, it fights with them at once.
    const auto picked_out = out();
    CHECK(picked_out && near(picked_out->stats.damage, base->stats.damage * 1.04, 1e-9));
    CHECK(picked_out && near(picked_out->stats.mitigation, base->stats.mitigation + 0.04, 1e-9));
    CHECK(picked_out && picked_out->stats.has(CompanionBehavior::fetch) && picked_out->stats.has(CompanionBehavior::taunt));
    turn(2, 1, false);
    CHECK(said() == "That pick isn't something it does itself: nothing to switch.");

    // Fetch: out of a fight, its owner's own loot in from 10 m.
    const auto carried = [&](const std::string& def) {
        for (const ItemInstance& i : store.list_items(rec.id)) {
            if (i.def_id == def) return true;
        }
        return false;
    };
    server.set_corpse_loot(0xF1000001u, client.entity_id(), "a womp rat", {10, 0, 0},
                           {net::LootItemEntry{0, "caug_venom_sac", ItemGrade::standard, 0, 0}});
    server.set_corpse_loot(0xF1000002u, 0, "a free one", {6, 0, 0},
                           {net::LootItemEntry{0, "caug_shock_organ", ItemGrade::standard, 0, 0}});
    run(2.0);
    CHECK(carried("caug_venom_sac") && !carried("caug_shock_organ"));  // (not a body anyone may loot)
    CHECK(said().starts_with("Rex fetches"));

    // Bodyguard and Rally: a foe 3 m off hits its owner.
    pick(2, 4, 2);  // Bodyguard, for Fetch
    GameServer::NpcCombatSpec foe_spec;
    foe_spec.actor_kind = 2;
    foe_spec.max_health = 100000;
    const uint32_t foe = server.add_combat_npc("Foe", {3, 0, 0}, 0, 0, foe_spec);
    const uint32_t me = client.entity_id();
    const uint32_t rex_entity = out() ? out()->entity : 0;
    turn(2, 4, false);
    CHECK(said() == "Rex: Bodyguard off.");
    turn(2, 7, false);
    double h0 = server.health_of(me);
    server.npc_melee(foe, me, 100, DamageType::melee);
    const double plain_loss = h0 - server.health_of(me);
    turn(2, 4, true);
    turn(2, 7, true);
    CHECK(said() == "Rex: Rally on.");
    const double rex_before = server.npc_info(rex_entity) ? server.npc_info(rex_entity)->health : 0;
    h0 = server.health_of(me);
    server.npc_melee(foe, me, 100, DamageType::melee);
    const double guarded_loss = h0 - server.health_of(me);
    const double rex_loss = rex_before - (server.npc_info(rex_entity) ? server.npc_info(rex_entity)->health : 0);
    const double rex_mit = out() ? out()->stats.mitigation : 0;
    std::printf("companion perks: owner took %.1f, guarded %.1f, Rex %.2f\n", plain_loss, guarded_loss, rex_loss);
    CHECK(plain_loss > 0 && near(guarded_loss, plain_loss * 0.95 * 0.85, plain_loss * 0.02));
    CHECK(near(rex_loss, 100 * 0.95 * 0.15 * (1 - rex_mit), 0.01));
    // Taunt: the foe hitting its owner, near it, turns on it.
    run(0.2);
    CHECK(server.taunted_by(foe) == rex_entity);
    // Second Wind: dropped under 25%, its owner gets 15% back, once. (Small
    // hits: a hit of 20 takes at most 20, so the one it answers ends 40 up.)
    double before_hit = 0, after_hit = 0;
    for (int i = 0; i < 200 && server.health_of(me) > 0; ++i) {
        before_hit = server.health_of(me);
        server.npc_melee(foe, me, 20, DamageType::melee);
        after_hit = server.health_of(me);
        if (after_hit > before_hit) break;
    }
    CHECK(after_hit > before_hit + 0.15 * full - 20 - 1e-6 && before_hit < 0.25 * full + 20);
    run(0.2);
    CHECK(said() == "Rex gives you a second wind");
    // Once a fielding: under 25% again, nothing.
    while (server.health_of(me) >= 0.25 * full) server.npc_melee(foe, me, 20, DamageType::melee);
    before_hit = server.health_of(me);
    server.npc_melee(foe, me, 5, DamageType::melee);
    CHECK(server.health_of(me) <= before_hit);
    // In a fight, no new pick.
    pick(2, 10, 2);
    CHECK(said() == "Not in a fight: a companion learns a new way of fighting out of one.");
    CHECK(state->companions[0].perks[9] == 3);
    // Out of it (the foe out of sight, so Rex lets it be), Last Stand for Second Wind.
    server.clear_corpse_loot(0xF1000002u);
    server.set_npc_hidden(foe, true);
    run(out_of_combat_delay + 0.5);
    pick(2, 10, 2);
    CHECK(said() == "Rex knows Last Stand (Mk X).");
    // At 20%, it takes half a while.
    const auto rex_health = [&] { return server.npc_info(rex_entity) ? server.npc_info(rex_entity)->health : 0.0; };
    const double rex_max = server.npc_info(rex_entity) ? server.npc_info(rex_entity)->max_health : 1;
    server.npc_melee(foe, rex_entity, (rex_health() - 0.15 * rex_max) / (1 - rex_mit), DamageType::melee);
    run(0.1);
    CHECK(said() == "Rex makes its last stand");
    const double stand_before = rex_health();
    server.npc_melee(foe, rex_entity, 40, DamageType::melee);
    CHECK(near(stand_before - rex_health(), 40 * 0.5 * (1 - rex_mit), 0.01));

    // Signature: out of a fight again, it takes up the foe and uses its
    // wild kind's Intimidation on it.
    run(out_of_combat_delay + 0.5);
    pick(2, 3, 1);
    CHECK(said() == "Rex knows Signature (Mk III).");
    server.heal_npc(rex_entity, 1e6);
    server.set_npc_hidden(foe, false);
    server.npc_melee(foe, me, 1, DamageType::melee);  // (its owner hit: it takes up the foe)
    run(3.0);
    // (Intimidation lands 85% of the time: that it was used is what's sure.)
    const auto signed_out = out();
    CHECK(signed_out && signed_out->special_ready.size() == 1 && signed_out->special_ready[0] > 0);
    CHECK(signed_out && signed_out->signature_ready > 0);
}

// Merchant experience from sales to other players (docs/XP_BALANCE.md,
// Merchant): the price counts up to twice the item's reference value, and a
// buyer and seller pay for 5 sales a day, a buyback the 10% floor.
// docs/COMPANIONS.md, 7 (the owner's decision F, "let tamed creatures be
// traded"): a creature packed into a Creature Carrier, its whole record with
// it; a droid back into its droid item; unpacked by a buyer who can own a Mk
// above them but not field it.
void test_creature_carrier(const SpecialistBook& book, const ProfessionBook& professions, const ItemCatalog& catalog) {
    // The items: an empty carrier gear vendors sell, a full one nobody does.
    const ItemDef* empty_def = catalog.find(std::string(empty_creature_carrier_item));
    const ItemDef* carrier_def = catalog.find(std::string(creature_carrier_item));
    CHECK(empty_def && carrier_def && empty_def->kind == ItemKind::supply && carrier_def->kind == ItemKind::supply);
    if (empty_def == nullptr || carrier_def == nullptr) return;
    CHECK(gear_vendor_sells(*empty_def) && !gear_vendor_sells(*carrier_def));
    CHECK(is_companion_item(*carrier_def) && !is_companion_item(*empty_def));
    CHECK(carrier_def->use_label == "Unpack");
    // The record through an item and back, every field.
    CompanionRecord scar{7, "womp_rat", "Old Scar", "tamed", 1, 1, 1, 321, {}, true};
    scar.mark = 6;
    scar.mark_xp = 12.5;
    scar.grade = ItemGrade::fine;
    scar.lean = CompanionLean::sturdy;
    scar.sockets = 2;
    scar.augments = {"caug_adrenal_graft", ""};
    scar.perks = {1, 2, 3, 2, 1, 3, 0, 0, 0, 0};
    scar.behaviors_off = 0x5;
    ItemInstance held;
    held.def_id = std::string(creature_carrier_item);
    held.color_json = with_item_json_field(with_item_json_field("{}", "companion", format_companion(scar)), "packed", "1");
    const auto back = carried_companion(*carrier_def, held);
    CHECK(back && *back == scar);
    ItemInstance plain;
    CHECK(!carried_companion(*empty_def, plain));

    // Live: a Creature Handler 100 with Old Scar (Mk VI) and a probe droid.
    Heightfield ground{101, 2.0, -100, -100, std::vector<float>(101 * 101, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const int64_t master = professions.xp_for_level(100);
    const CharacterRecord rec = store.create("Keeper", {0, 0, 0}, 0);
    store.save_professions(rec.id, std::vector<ProfessionProgress>{{"creature_handler", master, 0},
                                                                   {"droid_operations", master, 0}});
    store.set_extra(rec.id, "perks:creature_handler", "ch_perk_breeder");
    store.set_extra(rec.id, "perks:droid_operations",
                    "do_perk_self_repair,do_perk_self_destruct,do_perk_frame,do_perk_reboot,do_perk_commander");
    CompanionRecord probe{8, "droid_probe", "Seeker", "assembled", 1, 1, 1, 0, {"dmod_blaster"}, false};
    probe.mark = 3;
    store.set_extra(rec.id, "datapad", format_companion(scar) + "\n" + format_companion(probe) + "\n");
    ensure_starter_kit(store, rec.id);
    store.grant_item({0, rec.id, std::string(empty_creature_carrier_item)});
    // A buyer: Creature Handler 10, 19 companions already.
    const CharacterRecord buyer_rec = store.create("Buyer", {3, 0, 3}, 0);
    store.save_professions(buyer_rec.id,
                           std::vector<ProfessionProgress>{{"creature_handler", professions.xp_for_level(10), 0}});
    store.set_extra(buyer_rec.id, "perks:creature_handler", "ch_perk_breeder");
    std::string full;
    for (uint64_t id = 1; id <= max_companions - 1; ++id) {
        full += format_companion({id, "womp_rat", std::format("Rat {}", id), "tamed", 1, 1, 1, 0, {}, false}) + "\n";
    }
    store.set_extra(buyer_rec.id, "datapad", full);
    ensure_starter_kit(store, buyer_rec.id);

    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink link{links, {2, 1}};
    net::LoopbackLink buyer_link{links, {3, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    server.set_looks({"object/mobile/shared_womp_rat.iff", "object/mobile/shared_probot.iff"});
    GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Keeper"});
    std::optional<GameClient> buyer;
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            client.update(now);
            if (buyer) buyer->update(now);
        }
    };
    run(1.0);
    CHECK(client.status() == GameClient::Status::connected);
    const SpecialistState* spec = server.specialist_state(client.entity_id());
    CHECK(spec && spec->companions.size() == 2);
    if (spec == nullptr || spec->companions.size() != 2) return;
    const auto order = [&](GameClient& who, uint8_t action, int64_t amount, uint64_t item = 0) {
        net::SpecialistRequest r;
        r.action = action;
        r.amount = amount;
        r.item_id = item;
        who.specialist_request(r);
        run(0.4);
    };
    const auto count = [&](const GameClient& who, std::string_view def_id) {
        return std::count_if(who.items().begin(), who.items().end(), [&](const ItemInstance& i) { return i.def_id == def_id; });
    };
    const auto find_item = [&](const GameClient& who, std::string_view def_id) -> const ItemInstance* {
        for (const ItemInstance& i : who.items()) {
            if (i.def_id == def_id) return &i;
        }
        return nullptr;
    };
    const auto xp_of = [&](const GameClient& who, const char* profession) {
        const auto* p = server.professions_of(who.entity_id());
        return p ? profession_xp(*p, profession) : 0;
    };
    // Out at our side: refused.
    order(client, net::SpecialistRequest::companion_summon, 7);
    CHECK(spec->active_companion == 7);
    order(client, net::SpecialistRequest::pack_companion, 7);
    CHECK(spec->companions.size() == 2 && count(client, creature_carrier_item) == 0);
    CHECK(client.player_status().notice == "Store Old Scar first: a companion at your side can't be packed");
    order(client, net::SpecialistRequest::companion_dismiss, 0);
    // Stored: packed, an empty carrier used, the whole record in the carrier.
    order(client, net::SpecialistRequest::pack_companion, 7);
    CHECK(spec->companions.size() == 1 && spec->companions[0].id == 8);
    CHECK(count(client, creature_carrier_item) == 1 && count(client, empty_creature_carrier_item) == 0);
    const ItemInstance* packed = find_item(client, creature_carrier_item);
    CHECK(packed && packed->custom_name == "Creature Carrier: Old Scar");
    const auto inside = packed ? carried_companion(*carrier_def, *packed) : std::nullopt;
    CHECK(inside && *inside == scar && item_json_field(packed->color_json, "packed") == "1");
    const std::string colors = packed ? packed->color_json : std::string();  // (kept: the list changes)
    // A droid packs into its droid item, with no carrier.
    order(client, net::SpecialistRequest::pack_companion, 8);
    CHECK(spec->companions.empty() && count(client, companion_droid_item) == 1);
    // Registered again: its record back, no experience paid twice.
    const int64_t ops_before = xp_of(client, "droid_operations");
    if (const ItemInstance* d = find_item(client, companion_droid_item)) {
        client.use_item(d->id);
        run(0.4);
    }
    CHECK(spec->companions.size() == 1 && spec->companions[0].name == "Seeker" && spec->companions[0].mark == 3 &&
          spec->companions[0].modules == probe.modules && count(client, companion_droid_item) == 0);
    CHECK(xp_of(client, "droid_operations") == ops_before);

    // The buyer holds two carriers of it (traded; the store stands in).
    store.grant_item({0, buyer_rec.id, std::string(creature_carrier_item), ItemGrade::standard, "Creature Carrier: Old Scar", colors});
    store.grant_item({0, buyer_rec.id, std::string(creature_carrier_item), ItemGrade::standard, "Creature Carrier: Old Scar", colors});
    buyer.emplace(buyer_link, world, ClientConfig{.server = server_ep, .name = "Buyer"});
    run(1.0);
    CHECK(buyer->status() == GameClient::Status::connected);
    const SpecialistState* bspec = server.specialist_state(buyer->entity_id());
    CHECK(bspec && bspec->companions.size() == max_companions - 1 && count(*buyer, creature_carrier_item) == 2);
    if (bspec == nullptr) return;
    const int64_t ch_before = xp_of(*buyer, "creature_handler");
    if (const ItemInstance* c = find_item(*buyer, creature_carrier_item)) {
        buyer->use_item(c->id);
        run(0.4);
    }
    // Unpacked: the same companion, a new datapad id, no experience for it.
    CHECK(bspec->companions.size() == max_companions && count(*buyer, creature_carrier_item) == 1);
    const CompanionRecord& got = bspec->companions.back();
    CHECK(got.name == "Old Scar" && got.mark == 6 && near(got.mark_xp, 12.5) && got.grade == ItemGrade::fine &&
          got.lean == CompanionLean::sturdy && got.sockets == 2 && got.augments == scar.augments &&
          got.perks == scar.perks && got.behaviors_off == 0x5 && got.mount && got.colors == 321);
    CHECK(xp_of(*buyer, "creature_handler") == ch_before);
    // Owned, but Mk VI is beyond Creature Handler 10 to field (Decision D).
    order(*buyer, net::SpecialistRequest::companion_summon, int64_t(got.id));
    CHECK(bspec->active_companion == 0);
    CHECK(buyer->player_status().notice == "Old Scar is Mk VI: fielding it needs Creature Handler 60");
    // The datapad's 20: the second carrier stays a carrier.
    order(*buyer, net::SpecialistRequest::hatch_egg, 0, find_item(*buyer, creature_carrier_item)->id);
    CHECK(bspec->companions.size() == max_companions && count(*buyer, creature_carrier_item) == 1);
    CHECK(buyer->player_status().notice == "Your datapad is full");
    // Packing with no Empty Creature Carrier: refused, and it stays.
    order(*buyer, net::SpecialistRequest::pack_companion, int64_t(got.id));
    CHECK(bspec->companions.size() == max_companions);
    CHECK(buyer->player_status().notice == "Packing a creature takes an Empty Creature Carrier (gear vendors sell them)");
}

// docs/COMPANIONS.md, 7 (docs/DUNGEONS.md: boss drops' "familiars
// companions"): a heroic's last boss rarely drops its familiar, Mk 0,
// Exceptional or Legendary with empty sockets, unpacked into the datapad.
void test_familiars(const std::filesystem::path& root, const SpecialistBook& book, const ProfessionBook& professions,
                    const ItemCatalog& catalog) {
    // Every familiar names a real kind (a droid with its primary function),
    // at Exceptional or Legendary, and drops from one dungeon boss's table.
    std::vector<LootTableSet> sets(4);  // (a set loads one file)
    const char* files[] = {"tusken_king_loot.ini", "axkva_loot.ini", "ig88_loot.ini", "lsd_loot.ini"};
    for (size_t i = 0; i < sets.size(); ++i) sets[i].load(root / "game" / "hubs" / "dungeons" / files[i]);
    const LootTableSet& tables = sets[0];  // (the Tusken King's)
    int familiars = 0;
    for (const ItemDef& def : catalog.all()) {
        if (def.companion.empty() || def.use_label == "Hatch") continue;  // (a catalog egg: test_handler_perks)
        ++familiars;
        const CompanionTemplate* tpl = book.companion(def.companion);
        CHECK(tpl != nullptr && def.kind == ItemKind::supply && is_companion_item(def) && def.use_label == "Unpack");
        if (tpl == nullptr) continue;
        CHECK(def.grade == ItemGrade::exceptional || def.grade == ItemGrade::legendary);
        CHECK((tpl->kind == CompanionKind::droid) == !def.companion_module.empty());
        if (!def.companion_module.empty()) CHECK(book.module(def.companion_module) != nullptr);
        int sources = 0;
        for (const LootTableSet& set : sets) {
            for (const char* table : {"loot_tk_king", "loot_axkva_min", "loot_ig_88", "loot_lsd_sait"}) {
                if (const LootTable* t = set.find(table)) {
                    for (const LootEntry& e : t->rare_pool) sources += e.item_id == def.id ? 1 : 0;
                }
            }
        }
        CHECK(sources == 1);
        const CompanionRecord r = familiar_companion(def);
        CHECK(r.mark == 0 && r.origin == "familiar" && r.grade == *def.grade && r.augments.empty() &&
              r.sockets == (def.grade == ItemGrade::legendary ? 3 : 2) && r.lean == CompanionLean::balanced);
    }
    CHECK(familiars == 8);
    // A drop: the Tusken King's, about 3% and 0.5% a kill.
    uint64_t rng = 12345;
    int exceptional = 0, legendary = 0;
    constexpr int kills = 20000;
    for (int i = 0; i < kills; ++i) {
        for (const RolledLootItem& item : tables.roll("loot_tk_king", rng, 90).items) {
            exceptional += item.def_id == "familiar_tk_bantha" ? 1 : 0;
            legendary += item.def_id == "familiar_tk_bantha_legendary" ? 1 : 0;
        }
    }
    CHECK(exceptional > kills * 0.02 && exceptional < kills * 0.04);
    CHECK(legendary > kills * 0.0025 && legendary < kills * 0.0075);
    // Legendary scales as Legendary gear does (grade_stat_mult).
    const CompanionTemplate* bantha = book.companion("bantha");
    const ItemDef* legend = catalog.find("familiar_tk_bantha_legendary");
    CHECK(bantha && legend);
    if (bantha == nullptr || legend == nullptr) return;
    CompanionRecord standard{1, "bantha", "Bantha", "tamed", 1, 1, 1, 0, {}, false};
    CHECK(near(companion_stats(book, *bantha, familiar_companion(*legend)).max_health,
               companion_stats(book, *bantha, standard).max_health * grade_stat_mult(ItemGrade::legendary), 1e-6));

    // Live: unpacked by a Creature Handler, used from the inventory.
    Heightfield ground{101, 2.0, -100, -100, std::vector<float>(101 * 101, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord rec = store.create("Raider", {0, 0, 0}, 0);
    store.save_professions(rec.id, std::vector<ProfessionProgress>{{"creature_handler", professions.xp_for_level(30), 0}});
    store.set_extra(rec.id, "perks:creature_handler", "ch_perk_breeder");
    ensure_starter_kit(store, rec.id);
    store.grant_item({0, rec.id, "familiar_tk_bantha_legendary"});
    store.grant_item({0, rec.id, "familiar_ig88_droideka"});
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink link{links, {2, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    server.set_looks({"object/mobile/shared_bantha.iff"});
    GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Raider"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            client.update(now);
        }
    };
    run(1.0);
    CHECK(client.status() == GameClient::Status::connected);
    const SpecialistState* spec = server.specialist_state(client.entity_id());
    CHECK(spec && spec->companions.empty());
    if (spec == nullptr) return;
    const auto held = [&](std::string_view def_id) -> uint64_t {
        for (const ItemInstance& i : client.items()) {
            if (i.def_id == def_id) return i.id;
        }
        return 0;
    };
    const auto ch_xp = [&] {
        const auto* p = server.professions_of(client.entity_id());
        return p ? profession_xp(*p, "creature_handler") : 0;
    };
    const int64_t before = ch_xp();
    client.use_item(held("familiar_tk_bantha_legendary"));
    run(0.4);
    CHECK(spec->companions.size() == 1 && held("familiar_tk_bantha_legendary") == 0);
    if (spec->companions.size() != 1) return;
    const CompanionRecord& got = spec->companions[0];
    CHECK(got.template_id == "bantha" && got.name == "Bantha" && got.origin == "familiar" && got.mark == 0 &&
          got.grade == ItemGrade::legendary && got.sockets == 3);
    CHECK(ch_xp() > before);  // (a new companion, as an egg hatched)
    // A droid familiar takes Droid Operations: kept as an item without it.
    client.use_item(held("familiar_ig88_droideka"));
    run(0.4);
    CHECK(spec->companions.size() == 1 && held("familiar_ig88_droideka") != 0);
    CHECK(client.player_status().notice == "Registering droids takes Droid Operations training");
    // Fielded: Bantha needs Creature Handler 25 (its kind's level), and has it.
    net::SpecialistRequest summon;
    summon.action = net::SpecialistRequest::companion_summon;
    summon.amount = int64_t(got.id);
    client.specialist_request(summon);
    run(0.5);
    CHECK(spec->active_companion == got.id);
}

// Admin request 241 (no taming; the Creature Handler perks in its place are
// pending the owner's OK): Imprinting's creatures earn their Mks half again as
// fast and Hardy Stock's take 10% less, beside a handler with neither; and
// Beastmaster Yarsa's starter egg hatches as an egg (a Standard Kreetle, no
// sockets, Breeder's 10%).
void test_handler_perks(const SpecialistBook& book, const ProfessionBook& professions, const ItemCatalog& catalog) {
    const ItemDef* starter = catalog.find("ch_starter_egg");
    CHECK(starter != nullptr && starter->companion == "kreetle" && starter->use_label == "Hatch" && is_companion_item(*starter));
    if (starter == nullptr) return;
    const CompanionRecord egg = familiar_companion(*starter);
    CHECK(egg.origin == "hatched" && egg.grade == ItemGrade::standard && egg.sockets == 0 && egg.mark == 0);

    Heightfield ground{101, 2.0, -100, -100, std::vector<float>(101 * 101, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const int64_t master = professions.xp_for_level(100);
    const CharacterRecord hardy_rec = store.create("Hardy", {0, 0, 0}, 0);
    const CharacterRecord plain_rec = store.create("Plain", {6, 0, 0}, 0);
    for (const CharacterRecord* r : {&hardy_rec, &plain_rec}) {
        store.save_professions(r->id, std::vector<ProfessionProgress>{{"creature_handler", master, 0}});
        CompanionRecord young{1, "womp_rat", "Young", "hatched", 1, 1, 1, 0, {}, false};
        young.mark = 2;
        store.set_extra(r->id, "datapad", format_companion(young) + "\n");
    }
    store.set_extra(hardy_rec.id, "perks:creature_handler", "ch_perk_imprint,ch_perk_hardy");
    store.set_extra(plain_rec.id, "perks:creature_handler", "ch_perk_breeder");
    ensure_starter_kit(store, plain_rec.id);
    store.grant_item({0, plain_rec.id, "ch_starter_egg"});
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink hardy_link{links, {2, 1}};
    net::LoopbackLink plain_link{links, {3, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    server.set_looks({"object/mobile/shared_womp_rat.iff"});
    GameClient hardy(hardy_link, world, ClientConfig{.server = server_ep, .name = "Hardy"});
    GameClient plain(plain_link, world, ClientConfig{.server = server_ep, .name = "Plain"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            hardy.update(now);
            plain.update(now);
        }
    };
    run(1.0);
    CHECK(hardy.status() == GameClient::Status::connected && plain.status() == GameClient::Status::connected);
    const SpecialistState* hs = server.specialist_state(hardy.entity_id());
    const SpecialistState* ps = server.specialist_state(plain.entity_id());
    CHECK(hs && ps && hs->companions.size() == 1 && ps->companions.size() == 1);
    if (hs == nullptr || ps == nullptr || hs->companions.size() != 1 || ps->companions.size() != 1) return;
    const auto summon = [&](GameClient& who) {
        net::SpecialistRequest r;
        r.action = net::SpecialistRequest::companion_summon;
        r.amount = 1;
        who.specialist_request(r);
    };
    summon(hardy);
    summon(plain);
    run(0.5);
    CHECK(hs->companion_entity != 0 && ps->companion_entity != 0);
    if (hs->companion_entity == 0 || ps->companion_entity == 0) return;

    // Imprinting: Mk II needs 90 units to Mk III. A dungeon boss's 25, four
    // times, is 150 for Hardy's rat (Mk III and 60 toward Mk IV) and 100 for
    // Plain's (Mk III and 10).
    for (int i = 0; i < 4; ++i) {
        server.award_companion_kill(hardy.entity_id(), 100, companion_dungeon_boss_units);
        server.award_companion_kill(plain.entity_id(), 100, companion_dungeon_boss_units);
    }
    run(0.3);
    CHECK(hs->companions[0].mark == 3 && near(hs->companions[0].mark_xp, 60, 1e-6));
    CHECK(ps->companions[0].mark == 3 && near(ps->companions[0].mark_xp, 10, 1e-6));

    // Hardy Stock: the same blow on two like rats, a tenth less on Hardy's.
    GameServer::NpcCombatSpec brute_spec;
    brute_spec.actor_kind = 2;
    brute_spec.max_health = 500;
    const uint32_t brute = server.add_combat_npc("Brute", {60, 0, 60}, 0, 1, brute_spec);
    const auto health = [&](uint32_t entity) {
        const auto info = server.npc_info(entity);
        return info ? info->health : 0.0;
    };
    const double hardy_before = health(hs->companion_entity), plain_before = health(ps->companion_entity);
    server.npc_melee(brute, hs->companion_entity, 20, DamageType::melee);
    server.npc_melee(brute, ps->companion_entity, 20, DamageType::melee);
    const double hardy_lost = hardy_before - health(hs->companion_entity);
    const double plain_lost = plain_before - health(ps->companion_entity);
    CHECK(plain_lost > 0 && near(hardy_lost, plain_lost * hardy_stock_taken, 1e-6));

    // Yarsa's egg, hatched by a Breeder: a Mk 0 Standard Kreetle with no
    // sockets, 10% stronger.
    uint64_t egg_item = 0;
    for (const ItemInstance& i : plain.items()) {
        if (i.def_id == "ch_starter_egg") egg_item = i.id;
    }
    CHECK(egg_item != 0);
    plain.use_item(egg_item);
    run(0.4);
    CHECK(ps->companions.size() == 2);
    if (ps->companions.size() != 2) return;
    const CompanionRecord& hatched = ps->companions[1];
    CHECK(hatched.template_id == "kreetle" && hatched.origin == "hatched" && hatched.grade == ItemGrade::standard &&
          hatched.sockets == 0 && hatched.mark == 0 && near(hatched.health, 1.1, 1e-9) && near(hatched.damage, 1.1, 1e-9));
}

void test_trade_xp(const ItemCatalog& catalog) {
    // The reference: the catalog price, x Mk and grade.
    const ItemDef* e11 = catalog.find("wp_rifle_e11");
    CHECK(e11 != nullptr && e11->cost_credits == 100);
    if (e11 != nullptr) {
        CHECK(trade_reference_value(*e11, ItemGrade::standard, 0) == 100);
        CHECK(trade_reference_value(*e11, ItemGrade::fine, 5) == std::llround(100 * 1.5 * 1.08));
        ItemInstance rifle;
        rifle.def_id = "wp_rifle_e11";
        CHECK(trade_counted_price(*e11, rifle, 150) == 150);
        CHECK(trade_counted_price(*e11, rifle, 1'000'000) == 200);
    }
    // No catalog price: 3 x what a vendor pays, for each of a stack.
    const ItemDef* womp = catalog.find("junk_womp_rat_hide");
    CHECK(womp != nullptr && womp->cost_credits == 0 && womp->sell_value > 0);
    if (womp != nullptr) {
        ItemInstance hides;
        hides.def_id = "junk_womp_rat_hide";
        hides.quantity = 4;
        CHECK(trade_counted_price(*womp, hides, 1'000'000) == 2 * 3 * womp->sell_value * 4);
    }
    // Neither: trade_value_floor.
    const ItemDef* biceps = catalog.find("armor_stormtrooper_biceps");
    CHECK(biceps != nullptr && biceps->cost_credits == 0 && biceps->sell_value == 0);
    if (biceps != nullptr) CHECK(trade_reference_value(*biceps, ItemGrade::standard, 0) == trade_value_floor);

    // The ledger: 5 sales a day between the same seller and buyer.
    TradeLedger ledger;
    for (int i = 0; i < trade_pair_daily; ++i) CHECK(ledger.record(1, 2, "wp_rifle_e11", 1000 + i));
    CHECK(!ledger.record(1, 2, "wp_rifle_e11", 1100));
    CHECK(ledger.record(1, 3, "junk_womp_rat_hide", 1100));  // another buyer
    // Selling back what the buyer sold today: the floor; something else pays.
    CHECK(!ledger.record(2, 1, "wp_rifle_e11", 1200));
    CHECK(ledger.record(2, 1, "arch_field_camp", 1200));
    // A day on, it pays again; the day-old sales are forgotten.
    CHECK(ledger.record(1, 2, "wp_rifle_e11", 1200 + trade_day));
    CHECK(ledger.sales.size() == 1);
}

void test_merchant(const SpecialistBook& book, const ProfessionBook& professions, const ItemCatalog& catalog) {
    Heightfield ground{101, 2.0, -100, -100, std::vector<float>(101 * 101, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord rec = store.create("Trader", {0, 0, 0}, 0);
    const int64_t xp0 = professions.xp_for_level(30);
    store.save_professions(rec.id, std::vector<ProfessionProgress>{{"merchant", xp0, 0}});
    store.set_extra(rec.id, "perks:merchant", "mer_perk_trader,mer_perk_haggler");
    store.update_economy(rec.id, 1000, 0, 0, 0);
    ItemInstance hide;
    hide.owner_id = rec.id;
    hide.def_id = "junk_womp_rat_hide";
    hide = store.grant_item(hide);
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink link{links, {2, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    server.set_vendors({{"Gear Vendor", "gear_vendor", {0, 0, 0}, 6, ""}, {"Junk Dealer", "junk_dealer", {0, 0, 0}, 6, ""}});
    GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Trader"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            client.update(now);
        }
    };
    run(1.0);
    CHECK(client.status() == GameClient::Status::connected);
    const ItemDef* kit = catalog.find("arch_field_camp");
    CHECK(kit != nullptr && kit->cost_credits == 95 && kit->sell_value == 32);
    const auto merchant_xp = [&] {
        const auto* p = server.professions_of(client.entity_id());
        return p ? profession_xp(*p, "merchant") : 0;
    };
    const int64_t credits = client.player_status().credits;
    client.buy_item("arch_field_camp", false);
    run(0.5);
    CHECK(client.player_status().credits == credits - (95 - 9));  // a Haggler's 10% off
    const int64_t after_buy = merchant_xp();
    CHECK(after_buy > xp0);
    uint64_t bought = 0;
    for (const ItemInstance& i : client.items()) {
        if (i.def_id == "arch_field_camp") bought = i.id;
    }
    CHECK(bought != 0);
    // Gear isn't bought back (even with a junk dealer by); junk is.
    client.sell_item(bought);
    run(0.5);
    CHECK(client.player_status().credits == credits - 86);
    const ItemDef* womp = catalog.find("junk_womp_rat_hide");
    CHECK(womp != nullptr && womp->sell_value > 0);
    client.sell_item(hide.id);
    run(0.5);
    CHECK(client.player_status().credits > credits - 86);
    CHECK(merchant_xp() > after_buy);
}

// The companion record an egg or droid item carries ({"companion":"..."}).
std::string carried_record(const std::string& json) {
    const std::string key = "\"companion\":\"";
    const size_t at = json.find(key);
    std::string out;
    if (at == std::string::npos) return out;
    for (size_t i = at + key.size(); i < json.size() && json[i] != '"'; ++i) {
        if (json[i] == '\\' && i + 1 < json.size()) ++i;
        out += json[i];
    }
    return out;
}

// Droids are schematics (docs/CRAFTING.md, Droids): each chassis's, its level
// and bays the chassis's, and each module a crafted item. A Droid Engineer
// with Extra Bay, Hardened Circuits, Refit and Heavy Industry crafts modules,
// then a probe with three of them in its bays from 35% fewer materials, baked
// with its perks; refits it, fitting a module item and getting the pulled
// one back; fields it, hardened.
void test_droid_engineer(const std::filesystem::path& root, const SpecialistBook& book, const ProfessionBook& professions,
                         const ItemCatalog& catalog) {
    CraftingBook crafting;
    crafting.load_resources(root / "game" / "crafting" / "resources.ini");
    crafting.load_schematics(root / "game" / "crafting" / "schematics.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord rec = store.create("Engineer", {0, 0, 0}, 0);
    const int64_t master = professions.xp_for_level(100);
    store.save_professions(rec.id, std::vector<ProfessionProgress>{{"droid_engineer", master, 0}, {"droid_operations", master, 0}});
    store.set_extra(rec.id, "perks:droid_engineer",
                    "de_perk_precision,de_perk_extra_bay,de_perk_hardened,de_perk_refit,de_perk_industry");
    store.set_extra(rec.id, "perks:droid_operations", "do_perk_repair");
    std::vector<MaterialStack> vault;
    for (const ResourceDef& r : crafting.resources()) vault.push_back({r.id, 200});
    for (const ResourceDef& r : crafting.materials()) vault.push_back({r.id, 200});  // (classes: aluminum, gemstones; component batches)
    store.save_materials(rec.id, vault);
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink link{links, {2, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.crafting = &crafting;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    server.set_looks({"object/mobile/shared_probot.iff"});
    GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Engineer"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            client.update(now);
        }
    };
    run(1.0);
    CHECK(client.status() == GameClient::Status::connected);
    const auto vault_total = [&] {
        int64_t n = 0;
        if (const auto* m = server.materials_of(client.entity_id())) {
            for (const MaterialStack& s : *m) n += s.amount;
        }
        return n;
    };
    const auto cost = [&](const SchematicDef& sch) {
        int64_t n = 0;
        for (const SchematicSlot& slot : sch.slots) n += std::max(1, int(std::ceil(slot.amount * 0.65 - 1e-6)));
        return n;
    };
    const auto request = [&](net::SpecialistRequest::Action action, std::string id, uint64_t item, std::string text) {
        net::SpecialistRequest r;
        r.action = action;
        r.id = std::move(id);
        r.item_id = item;
        r.text = std::move(text);
        client.specialist_request(r);
        run(0.4);
    };
    const auto droid_item = [&]() -> std::optional<ItemInstance> {
        for (const ItemInstance& i : store.list_items(rec.id)) {
            if (i.def_id == "companion_droid") return i;
        }
        return std::nullopt;
    };
    const auto items_of = [&](std::string_view def_id) {
        std::vector<uint64_t> out;
        for (const ItemInstance& i : store.list_items(rec.id)) {
            if (i.def_id == def_id) out.push_back(i.id);
        }
        return out;
    };
    // A schematic crafted with what the vault has most of, and these items in its slots.
    const auto craft = [&](std::string_view id, std::vector<uint64_t> modules) {
        const SchematicDef* sch = crafting.find_schematic(id);
        CHECK(sch != nullptr);
        if (sch == nullptr) return;
        const auto* m = server.materials_of(client.entity_id());
        client.craft_item(sch->id, crafting.auto_fill(*sch, m ? *m : std::vector<MaterialStack>{}, AutoFillMode::cheapest),
                          std::move(modules), 0, 1);
        run(0.4);
    };

    // Every droid chassis has its schematic, at its level, with its one bay;
    // every module is an item (ModuleFor = droid) with its schematic, at its
    // level; every companion augment an item (ModuleFor = companion) with its
    // crafter's schematic (docs/COMPANIONS.md, 4).
    for (const CompanionTemplate& c : book.companions()) {
        if (c.kind != CompanionKind::droid) continue;
        const SchematicDef* sch = crafting.find_schematic("sch_" + c.id);
        CHECK(sch && sch->droid == c.id && sch->profession == "droid_engineer" && sch->output_item == "companion_droid");
        CHECK(sch && sch->required_level == c.build_level && sch->enhancement_slots == 1 && !sch->slots.empty());
    }
    for (const CompanionAugment& a : book.augments()) {
        const ItemDef* def = catalog.find(a.id);
        CHECK(def && def->kind == ItemKind::enhancement && def->module_for == "companion");
        const SchematicDef* sch = crafting.find_schematic("sch_" + a.id);
        CHECK(sch && sch->output_item == a.id && sch->required_level == a.level && sch->profession == a.profession &&
              sch->group == "Companion Enhancements" && sch->droid.empty());
    }
    for (const DroidModule& m : book.modules()) {
        const ItemDef* def = catalog.find(m.id);
        CHECK(def && def->kind == ItemKind::enhancement && def->module_for == "droid");
        const SchematicDef* sch = crafting.find_schematic("sch_" + m.id);
        CHECK(sch && sch->output_item == m.id && sch->required_level == m.level && sch->droid.empty() &&
              sch->profession == "droid_engineer");
    }
    for (const SchematicDef& sch : crafting.schematics()) {
        if (!sch.droid.empty()) CHECK(book.companion(sch.droid) && book.companion(sch.droid)->kind == CompanionKind::droid);
    }
    const CompanionTemplate* probe = book.companion("droid_probe");
    const SchematicDef* probe_sch = crafting.find_schematic("sch_droid_probe");
    CHECK(probe && probe_sch);
    if (probe == nullptr || probe_sch == nullptr) return;
    // The modules first, crafted (at the Weapon & Droid station).
    server.set_crafting(&crafting, {{"Weapon & Droid Crafting Station", {0, 0, 0}, 6.0, "weapon"}});
    for (const char* m : {"sch_dmod_blaster", "sch_dmod_armor_plating", "sch_dmod_scanner", "sch_dmod_servo_motors",
                          "sch_dmod_repeater"}) {
        craft(m, {});
    }
    for (const char* m : {"dmod_blaster", "dmod_armor_plating", "dmod_scanner", "dmod_servo_motors", "dmod_repeater"}) {
        CHECK(items_of(m).size() == 1);
    }
    // Droid repair kits come out two a craft (its OutputCount), each its own
    // item with its crafter: only ammunition stacks. (Until 2026-12-22 a craft
    // of several of anything else gave one.)
    craft("sch_droid_repair_kit", {});
    {
        int kits = 0;
        bool stamped = true;
        for (const ItemInstance& i : store.list_items(rec.id)) {
            if (i.def_id != "droid_repair_kit") continue;
            kits += std::max(1, i.quantity);
            stamped = stamped && item_json_field(i.color_json, "crafter") == std::to_string(rec.id);
        }
        CHECK(kits == 2 && stamped);
    }
    if (items_of("dmod_blaster").empty() || items_of("dmod_armor_plating").empty() || items_of("dmod_scanner").empty() ||
        items_of("dmod_servo_motors").empty() || items_of("dmod_repeater").empty()) {
        return;
    }
    const std::vector<uint64_t> blaster{items_of("dmod_blaster")[0]};
    const int64_t before = vault_total();
    // Droids are built at a Weapon & Droid station: not at another kind, nor away from one.
    server.set_crafting(&crafting, {{"Structure & Machinery Crafting Station", {0, 0, 0}, 6.0, "structure"}});
    craft("sch_droid_probe", blaster);
    CHECK(!droid_item() && vault_total() == before && items_of("dmod_blaster").size() == 1);
    CHECK(client.player_status().notice == "Arakyd Probe Droid is done at a Weapon & Droid Crafting Station.");
    server.set_crafting(&crafting, {{"Weapon & Droid Crafting Station", {60, 0, 60}, 6.0, "weapon"}});
    craft("sch_droid_probe", blaster);
    CHECK(!droid_item() && vault_total() == before);
    server.set_crafting(&crafting, {{"Weapon & Droid Crafting Station", {0, 0, 0}, 6.0, "weapon"}});
    // An augment doesn't go in its bay, and two primary functions don't go in one droid: nothing taken.
    craft("sch_droid_probe", {items_of("dmod_blaster")[0], items_of("dmod_armor_plating")[0]});
    CHECK(!droid_item() && vault_total() == before && items_of("dmod_armor_plating").size() == 1);
    CHECK(client.player_status().notice ==
          "Droid Enhancement: Armor Plating is an enhancement: fit it into a companion's enhancement slot from the datapad.");
    craft("sch_droid_probe", {items_of("dmod_blaster")[0], items_of("dmod_repeater")[0]});
    CHECK(!droid_item() && vault_total() == before && items_of("dmod_repeater").size() == 1);
    CHECK(client.player_status().notice == "one primary function per droid");
    craft("sch_droid_probe", blaster);
    const auto item = droid_item();
    CHECK(item.has_value());
    if (!item) return;
    CHECK(before - vault_total() == cost(*probe_sch));  // (Heavy Industry: 35% fewer)
    CHECK(items_of("dmod_blaster").empty() && items_of("dmod_armor_plating").size() == 1 && items_of("dmod_scanner").size() == 1);
    const auto built = parse_companion(carried_record(item->color_json));
    CHECK(built && built->template_id == "droid_probe" && built->modules == std::vector<std::string>{"dmod_blaster"} &&
          built->hardened);
    // A grade, no quality (docs/COMPANIONS.md); a new droid starts at Mk 0.
    CHECK(built && built->grade != ItemGrade::legendary && built->mark == 0 && built->health == 1);
    // (Its sockets are gear's: 0 to 3, none fitted yet.)
    CHECK(built && built->sockets >= 0 && built->sockets <= companion_max_sockets && built->augments.empty());
    // Refit: its primary function changed, the blaster out, the repeater in.
    // The repeater's item is fitted, the blaster's comes back; no materials.
    const int64_t before_refit = vault_total();
    const auto engineer_xp = [&] {
        const auto* p = server.professions_of(client.entity_id());
        return p ? profession_xp(*p, "droid_engineer") : 0;
    };
    const int64_t xp_before_refit = engineer_xp();
    request(net::SpecialistRequest::refit_droid, "", item->id, "dmod_repeater");
    // A module new to this droid: in full (440 and 220 a module since
    // crafting's x0.55, docs/XP_BALANCE.md).
    CHECK(engineer_xp() - xp_before_refit == 660);
    const auto refitted = droid_item();
    const auto again = refitted ? parse_companion(carried_record(refitted->color_json)) : std::nullopt;
    CHECK(refitted && refitted->id == item->id && again);
    CHECK(again && again->modules == std::vector<std::string>{"dmod_repeater"});
    CHECK(again && again->hardened && again->grade == built->grade && again->mark == built->mark &&
          again->sockets == built->sockets);
    CHECK(vault_total() == before_refit);
    CHECK(items_of("dmod_repeater").empty() && items_of("dmod_blaster").size() == 1);
    // A module not carried can't be fitted.
    request(net::SpecialistRequest::refit_droid, "", item->id, "dmod_stun_emitter");
    const auto unchanged = droid_item() ? parse_companion(carried_record(droid_item()->color_json)) : std::nullopt;
    CHECK(unchanged && unchanged->modules == again->modules);
    CHECK(client.player_status().notice == "Fitting Droid Module: Stun / EMP Emitter takes the module: craft one first");
    // Back and forth: the blaster it was built with, then the repeater again,
    // each a module it has had, so the floor (docs/XP_BALANCE.md).
    for (const char* modules : {"dmod_blaster", "dmod_repeater"}) {
        const int64_t xp_before = engineer_xp();
        request(net::SpecialistRequest::refit_droid, "", item->id, modules);
        CHECK(engineer_xp() - xp_before == xp_floor(440) + xp_floor(220));
    }
    const auto back = droid_item() ? parse_companion(carried_record(droid_item()->color_json)) : std::nullopt;
    CHECK(back && back->modules == again->modules);
    // Registered and fielded: its circuits hardened.
    request(net::SpecialistRequest::register_droid, "", item->id, "");
    const SpecialistState* spec = server.specialist_state(client.entity_id());
    CHECK(spec && spec->companions.size() == 1);
    if (spec == nullptr || spec->companions.empty()) return;
    net::SpecialistRequest summon;
    summon.action = net::SpecialistRequest::companion_summon;
    summon.amount = int64_t(spec->companions[0].id);
    client.specialist_request(summon);
    run(0.4);
    const auto fielded = server.companion_of(client.entity_id());
    CHECK(fielded && fielded->hardened);
}

// A Droid Operator with Self-Repair, Self-Destruct, Reinforced Frame, Quick
// Reboot and Droid Commander: no button at 1; two droids out, or a droid
// beside a creature (without The Pack); a droid mends itself out of a fight;
// both blow up on an enemy, and come back after half the wait.
void test_droid_operations(const SpecialistBook& book, const ProfessionBook& professions, const ItemCatalog& catalog) {
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord rec = store.create("Operator", {0, 0, 0}, 0);
    const int64_t master = professions.xp_for_level(100);
    store.save_professions(rec.id, std::vector<ProfessionProgress>{{"droid_operations", master, 0},
                                                                   {"creature_handler", master, 0}});
    store.set_extra(rec.id, "perks:droid_operations",
                    "do_perk_self_repair,do_perk_self_destruct,do_perk_frame,do_perk_reboot,do_perk_commander");
    store.set_extra(rec.id, "perks:creature_handler", "ch_perk_breeder");
    std::string datapad;
    // Saved before Mks (docs/COMPANIONS.md, 10): Droid Operations and Creature
    // Handler 100 make them Mk X on login.
    datapad += "1|droid_probe|Probe|assembled|0.5000|1.0250|1.0250|1.0000|0||0|0|0|0\n";
    datapad += "2|droid_mse6|Mouse|assembled|0.5000|1.0250|1.0250|1.0000|0||0|0|0|0\n";
    datapad += "3|womp_rat|Biter|tamed|0.5000|1.0000|1.0000|1.0000|0||0|0|0|0\n";
    store.set_extra(rec.id, "datapad", datapad);
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink link{links, {2, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    server.set_looks({"object/mobile/shared_probot.iff", "object/mobile/shared_womp_rat.iff"});
    GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Operator"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            client.update(now);
        }
    };
    run(1.0);
    CHECK(client.status() == GameClient::Status::connected);
    const auto has_button = [&](const char* id) {
        const auto& list = client.specialist().abilities;
        return std::any_of(list.begin(), list.end(), [&](const net::AbilityStatus& s) { return s.id == id; });
    };
    // Self-Repair Routines: licensed, no button; Self-Destruct the one.
    CHECK(!has_button("do_remote_repair") && has_button("do_self_destruct") && !has_button("do_overcharge"));
    const SpecialistState* spec = server.specialist_state(client.entity_id());
    CHECK(spec && spec->companions.size() == 3);
    if (spec == nullptr || spec->companions.size() != 3) return;
    const auto order = [&](net::SpecialistRequest::Action action, int64_t amount) {
        net::SpecialistRequest r;
        r.action = action;
        r.amount = amount;
        client.specialist_request(r);
        run(0.4);
    };
    // Two droids at once: Droid Commander.
    order(net::SpecialistRequest::companion_summon, 1);
    order(net::SpecialistRequest::companion_summon, 2);
    CHECK(spec->active_companion == 1 && spec->second_companion == 2);
    const CompanionTemplate* probe = book.companion("droid_probe");
    const auto first = server.npc_info(spec->companion_entity);
    CHECK(probe && first && near(first->max_health, probe->health * mark_scale(10) * 1.15, 0.5));  // Mk X, Reinforced Frame
    // A creature beside the newer droid (no The Pack needed with Droid Commander).
    order(net::SpecialistRequest::companion_summon, 3);
    CHECK(spec->active_companion == 2 && spec->second_companion == 3);
    // The other way about: a droid beside the creature.
    order(net::SpecialistRequest::companion_summon, 1);
    CHECK(spec->active_companion == 3 && spec->second_companion == 1);
    order(net::SpecialistRequest::companion_dismiss, 0);
    order(net::SpecialistRequest::companion_summon, 1);
    order(net::SpecialistRequest::companion_summon, 2);
    CHECK(spec->active_companion == 1 && spec->second_companion == 2);
    // A bantha hits the probe; out of the fight, it mends itself.
    GameServer::NpcCombatSpec bantha;
    bantha.actor_kind = 2;
    bantha.max_health = 2000;
    bantha.hit_radius = 1.35;
    bantha.hit_height = 2.8;
    const uint32_t beast = server.add_combat_npc("Bantha", {0, 0, 2.5}, 0, 1, bantha);
    server.npc_melee(beast, spec->companion_entity, 200, DamageType::melee);
    const auto hurt = server.npc_info(spec->companion_entity);
    CHECK(hurt && hurt->health < hurt->max_health - 100);
    // (Gone off: the droids would otherwise fight it, and mend only clear of a fight.)
    server.set_npc_hidden(beast, true);
    run(9.0);
    const auto mended = server.npc_info(spec->companion_entity);
    CHECK(hurt && mended && mended->health > hurt->health + 20);
    server.set_npc_hidden(beast, false);
    // Self-Destruct: both droids blow up on the bantha; half the wait after.
    const double before = server.npc_info(beast) ? server.npc_info(beast)->health : 0;
    net::SpecialistRequest boom;
    boom.action = net::SpecialistRequest::use_ability;
    boom.id = "do_self_destruct";
    client.specialist_request(boom);
    run(0.4);
    const auto after = server.npc_info(beast);
    CHECK(after && before - after->health >= 300 - 1e-6);
    CHECK(spec->active_companion == 0 && spec->second_companion == 0);
    CHECK(spec->companion_cooldown > companion_death_cooldown * 0.5 - 1 &&
          spec->companion_cooldown <= companion_death_cooldown * 0.5);  // Quick Reboot
}

// A handler with The Pack fields two creatures at once (a third sends the
// first back); Pack Leader's are tougher; one stored, the other stays out.
void test_creature_handler(const SpecialistBook& book, const ProfessionBook& professions, const ItemCatalog& catalog) {
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord rec = store.create("Handler", {0, 0, 0}, 0);
    store.save_professions(rec.id, std::vector<ProfessionProgress>{{"creature_handler", professions.xp_for_level(100), 0}});
    store.set_extra(rec.id, "perks:creature_handler", "ch_perk_breeder,ch_perk_mend,ch_perk_pack_leader,ch_perk_recovery,ch_perk_pack");
    std::string datapad;
    for (uint64_t id = 1; id <= 3; ++id) {
        // (Saved before Mks: Creature Handler 100 makes it Mk X on login.)
        datapad += std::format("{}|womp_rat|Biter {}|tamed|0.5000|1.0000|1.0000|1.0000|0||0|0|0|0\n", id, id);
    }
    store.set_extra(rec.id, "datapad", datapad);
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink link{links, {2, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    server.set_looks({"object/mobile/shared_womp_rat.iff"});
    GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Handler"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            client.update(now);
        }
    };
    run(1.0);
    CHECK(client.status() == GameClient::Status::connected);
    const SpecialistState* spec = server.specialist_state(client.entity_id());
    CHECK(spec && spec->companions.size() == 3);
    if (spec == nullptr || spec->companions.size() != 3) return;
    const auto order = [&](net::SpecialistRequest::Action action, int64_t amount) {
        net::SpecialistRequest r;
        r.action = action;
        r.amount = amount;
        client.specialist_request(r);
        run(0.4);
    };
    order(net::SpecialistRequest::companion_summon, 1);
    order(net::SpecialistRequest::companion_summon, 2);
    CHECK(spec->active_companion == 1 && spec->second_companion == 2);
    CHECK(spec->companion_entity != 0 && spec->second_entity != 0 && spec->companion_entity != spec->second_entity);
    CHECK(client.specialist().second_companion == 2);  // (sent)
    // Pack Leader's: 15% tougher than its Mk (X) alone makes it.
    const CompanionTemplate* rat = book.companion("womp_rat");
    const auto pet = server.npc_info(spec->companion_entity);
    CHECK(rat && pet && near(pet->max_health, rat->health * mark_scale(10) * 1.15, 0.5));
    // A third: the first goes back to the datapad.
    order(net::SpecialistRequest::companion_summon, 3);
    CHECK(spec->active_companion == 2 && spec->second_companion == 3);
    CHECK(!server.npc_info(pet ? pet->entity : 0) || server.npc_info(pet->entity)->hidden ||
          server.npc_info(pet->entity)->life != Life::alive);
    // Storing one leaves the other out.
    order(net::SpecialistRequest::companion_dismiss, 2);
    CHECK(spec->active_companion == 3 && spec->second_companion == 0 && spec->companion_entity != 0);
    order(net::SpecialistRequest::companion_dismiss, 0);
    CHECK(spec->active_companion == 0 && spec->second_companion == 0);
}

void add_box(MapCollision& collision, Vec3 low, Vec3 high) {
    const auto corner = [&](int i) {
        return Vec3{i & 1 ? high.x : low.x, i & 2 ? high.y : low.y, i & 4 ? high.z : low.z};
    };
    const int faces[6][4] = {{0, 1, 3, 2}, {4, 6, 7, 5}, {0, 4, 5, 1}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 5, 7, 3}};
    for (const auto& f : faces) {
        collision.triangles.push_back({corner(f[0]), corner(f[2]), corner(f[1])});
        collision.triangles.push_back({corner(f[0]), corner(f[3]), corner(f[2])});
    }
}

// Companions find their way round a wall to where they're sent (a hub's
// grid), and go for an enemy player unbidden in the open world (opposing PvP
// flags), leaving one who isn't flagged alone.
void test_companion_ai(const SpecialistBook& book, const ProfessionBook& professions, const ItemCatalog& catalog) {
    const auto flat_distance = [](Vec3 a, Vec3 b) { return std::hypot(a.x - b.x, a.z - b.z); };
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    const int64_t master = professions.xp_for_level(100);
    const std::string datapad =
        format_companion({1, "womp_rat", "Biter", "tamed", 1, 1, 1, 0, {}, false}) + "\n";
    {
        // A wall 30 m wide across the way to its post.
        MapCollision wall;
        add_box(wall, {-15, 0, -10.5}, {15, 3, -9.5});
        World world{ground};
        world.add_map_collision(wall);
        Battlefield streets;
        streets.min_x = streets.min_z = -60;
        streets.max_x = streets.max_z = 60;
        const NavGrid grid(world, streets);
        MemoryCharacterStore store;
        const CharacterRecord rec = store.create("Handler", {0, 0, 0}, 0);
        store.save_professions(rec.id, std::vector<ProfessionProgress>{{"creature_handler", master, 0}});
        store.set_extra(rec.id, "perks:creature_handler", "ch_perk_breeder");
        store.set_extra(rec.id, "datapad", datapad);
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink link{links, {2, 1}};
        ServerConfig config;
        config.catalog = &catalog;
        config.professions = &professions;
        config.specialists = &book;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        GameServer server(srv_link, world, config, &store);
        server.set_looks({"object/mobile/shared_womp_rat.iff"});
        server.set_companion_navigation(&grid);
        GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Handler"});
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
                server.update(now);
                client.update(now);
            }
        };
        run(1.0);
        CHECK(client.status() == GameClient::Status::connected);
        net::SpecialistRequest r;
        r.action = net::SpecialistRequest::companion_summon;
        r.amount = 1;
        client.specialist_request(r);
        run(0.5);
        const auto pet = server.companion_of(client.entity_id());
        CHECK(pet.has_value());
        if (!pet) return;
        const Vec3 post{0, 0, -20};
        r.action = net::SpecialistRequest::companion_command;
        r.amount = int64_t(CompanionMode::guard);
        r.position = post;
        client.specialist_request(r);
        run(15.0);
        const auto at = server.npc_info(pet->entity);
        CHECK(at && flat_distance(at->state.position, post) < 2.0);
        if (at) std::printf("companion round a wall: %.1f m from its post\n", flat_distance(at->state.position, post));
    }
    {
        World world{ground};
        MemoryCharacterStore store;
        const CharacterRecord rec = store.create("Handler", {0, 0, 0}, 0);
        store.save_professions(rec.id, std::vector<ProfessionProgress>{{"creature_handler", master, 0}});
        store.set_extra(rec.id, "perks:creature_handler", "ch_perk_breeder");
        store.set_extra(rec.id, "datapad", datapad);
        const CharacterRecord rival = store.create("Rival", {0, 0, -15}, 0);
        store.create("Bystander", {6, 0, -4}, 0);
        const auto now_s = int64_t(std::time(nullptr));
        PvpFlag ours, theirs;
        pvp_request_flag(ours, 0, now_s);
        pvp_request_flag(theirs, 1, now_s);
        store.set_extra(rec.id, "pvp_flag", encode_pvp_flag(ours));
        store.set_extra(rival.id, "pvp_flag", encode_pvp_flag(theirs));
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink a_link{links, {2, 1}};
        net::LoopbackLink b_link{links, {3, 1}};
        net::LoopbackLink c_link{links, {4, 1}};
        ServerConfig config;
        config.catalog = &catalog;
        config.professions = &professions;
        config.specialists = &book;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        GameServer server(srv_link, world, config, &store);
        server.set_looks({"object/mobile/shared_womp_rat.iff"});
        GameClient a(a_link, world, ClientConfig{.server = server_ep, .name = "Handler"});
        GameClient b(b_link, world, ClientConfig{.server = server_ep, .name = "Rival"});
        GameClient c(c_link, world, ClientConfig{.server = server_ep, .name = "Bystander"});
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
                server.update(now);
                a.update(now);
                b.update(now);
                c.update(now);
            }
        };
        run(1.0);
        CHECK(a.status() == GameClient::Status::connected && b.status() == GameClient::Status::connected &&
              c.status() == GameClient::Status::connected);
        const double rival_full = server.health_of(b.entity_id());
        const double bystander_full = server.health_of(c.entity_id());
        net::SpecialistRequest r;
        r.action = net::SpecialistRequest::companion_summon;
        r.amount = 1;
        a.specialist_request(r);
        run(6.0);
        const auto pet = server.companion_of(a.entity_id());
        CHECK(pet && pet->target == b.entity_id());
        CHECK(server.health_of(b.entity_id()) < rival_full);
        CHECK(near(server.health_of(c.entity_id()), bystander_full));
    }
}

// The player bug report of 2026-12-28 (the owner relaying it): "the
// sepratist auto turret shoots and damages everything including, personal
// ships speeders and companions". In the open world an auto-turret fires only
// at what its owner may hurt: never at a friend's (flagged for its side) or a
// neutral's (not flagged) speeder, ship or companion, ridden or parked, nor
// at its owner's own. A shot at a foe flies past its owner's own ship in the
// way, which takes none of it, and it still shoots an enemy soldier and the
// ship they fly.
void test_auto_turret_spares_friends(const SpecialistBook& book, const ProfessionBook& professions) {
    const auto root = repo_root();
    const std::vector<VehicleClass> classes = load_vehicle_classes(root / "game" / "vehicles");
    const auto ship_class = std::find_if(classes.begin(), classes.end(),
                                         [](const VehicleClass& c) { return c.name == "swg_ship_z95"; });
    CHECK(ship_class != classes.end() && ship_class->kind == VehicleKind::flyer);
    if (ship_class == classes.end()) return;
    const auto dir = std::filesystem::temp_directory_path() / "swbfo_turret_friends_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    {
        // (A ship called as a mount is: any of the world's classes is called alike.)
        std::ofstream f(dir / "catalog.ini");
        f << "[item]\nId = test_bike\nName = Test Bike\nKind = vehicle\nVehicle = swg_speeder_bike\nSlot = mount\n\n"
             "[item]\nId = test_ship\nName = Test Ship\nKind = vehicle\nVehicle = swg_ship_z95\nSlot = mount\n";
    }
    ItemCatalog catalog;
    catalog.load(dir / "catalog.ini");
    const Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    const World world{ground};
    MemoryCharacterStore store;
    const int64_t master = professions.xp_for_level(100);
    const auto now_s = int64_t(std::time(nullptr));
    struct Kit {
        uint64_t bike = 0;
        uint64_t ship = 0;
    };
    // Gunner sets the turret down; Friend is flagged for its side, Neutral
    // for none, Enemy for the other. The first three have a companion out.
    const auto make = [&](const std::string& name, Vec3 at, int side, bool handler) {
        const CharacterRecord rec = store.create(name, at, 0);
        if (handler) {
            store.save_professions(rec.id, std::vector<ProfessionProgress>{{"creature_handler", master, 0}});
            store.set_extra(rec.id, "datapad",
                            format_companion({1, "womp_rat", "Biter", "tamed", 1, 1, 1, 0, {}, false}) + "\n");
        }
        if (side >= 0) {
            PvpFlag flag;
            pvp_request_flag(flag, side, now_s);
            store.set_extra(rec.id, "pvp_flag", encode_pvp_flag(flag));
        }
        return Kit{store.grant_item({0, rec.id, "test_bike"}).id, store.grant_item({0, rec.id, "test_ship"}).id};
    };
    const Kit gunner_kit = make("Gunner", {0, 0, 0}, 0, true);
    const Kit friend_kit = make("Friend", {4, 0, 0}, 0, true);
    const Kit neutral_kit = make("Neutral", {-4, 0, 0}, -1, true);
    const Kit enemy_kit = make("Enemy", {120, 0, 120}, 1, false);
    Loadout carried;  // everyone's: the auto-turret
    carried.weapons[primary_slot] = WeaponDef{};
    carried.weapons[secondary_slot] = gadget_weapon("turret");
    carried.specialist_levels["creature_handler"] = 100;  // (a companion's fielded at its level)
    net::LoopbackHub links;
    const net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    config.world_vehicles = classes;
    config.loadout = carried;
    GameServer server(srv_link, world, config, &store);
    std::vector<std::unique_ptr<net::LoopbackLink>> client_links;
    std::vector<std::unique_ptr<GameClient>> clients;
    const auto join = [&](const std::string& name) -> GameClient& {
        client_links.push_back(
            std::make_unique<net::LoopbackLink>(links, net::Endpoint{uint32_t(10 + client_links.size()), 1}));
        ClientConfig cc{.server = server_ep, .name = name, .loadout = carried};
        cc.world_vehicles = classes;
        clients.push_back(std::make_unique<GameClient>(*client_links.back(), world, cc));
        return *clients.back();
    };
    GameClient& gunner = join("Gunner");
    GameClient& pal = join("Friend");
    GameClient& neutral = join("Neutral");
    GameClient& enemy = join("Enemy");
    double now = 0;
    size_t shots = 0;  // the most bolts in flight at once (only the turret fires)
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
            server.update(now);
            for (auto& c : clients) c->update(now);
            shots = std::max(shots, server.bolt_count());
        }
    };
    run(1.0);
    for (const auto& c : clients) CHECK(c->status() == GameClient::Status::connected);
    const uint32_t g = gunner.entity_id(), f = pal.entity_id(), n = neutral.entity_id(), e = enemy.entity_id();
    CHECK(server.may_hurt(g, e) && !server.may_hurt(g, f) && !server.may_hurt(g, n));
    // (Its owner's loadout the turret's: a character's are their saved ones.)
    for (const uint32_t who : {g, f, n, e}) server.set_player_loadouts(who, {carried});
    run(0.5);
    // (Facing `yaw`: their look, as their input has it, turns them.)
    const auto teleport = [&](GameClient& c, Vec3 to, double yaw = 0) {
        if (const MoveState* s = server.state_of(c.entity_id())) {
            MoveState moved = *s;
            moved.position = to;
            moved.velocity = {};
            moved.yaw = float(yaw);
            server.set_state(c.entity_id(), moved);
        }
        c.set_input({.yaw = yaw});
    };
    const auto press_use = [&](GameClient& c, double yaw) {
        c.set_input({.yaw = yaw, .use = true});
        run(0.15);
        c.set_input({.yaw = yaw});
        run(0.5);
    };
    const auto vehicle_of = [&](uint32_t owner) -> std::optional<net::VehicleState> {
        for (const net::VehicleState& v : server.vehicles()) {
            if (v.owner == owner && v.alive) return v;
        }
        return std::nullopt;
    };
    const auto all_whole = [&] {
        bool whole = true;
        for (const net::VehicleState& v : server.vehicles()) {
            if (v.owner != e && v.health < v.max_health) {
                std::printf("  vehicle %u (owner %u) at %.0f of %.0f\n", v.id, v.owner, v.health, v.max_health);
                whole = false;
            }
        }
        for (const uint32_t owner : {g, f, n}) {
            const auto pet = server.companion_of(owner);
            const auto info = pet ? server.npc_info(pet->entity) : std::nullopt;
            if (!info || info->health < info->max_health) {
                std::printf("  companion of %u hurt or gone\n", owner);
                whole = false;
            }
        }
        return whole;
    };

    // The turret, set down a little ahead of its owner.
    shots = 0;
    gunner.set_input({.yaw = 0, .pitch = -0.3, .secondary = true});
    run(0.1);
    gunner.set_input({});
    run(2.5);
    CHECK(server.mine_count() == 1);
    std::optional<Vec3> turret;
    for (const net::BoltState& b : pal.bolts(now)) {
        if (b.kind == Projectile::grenade && b.owner == g) turret = b.position;
    }
    CHECK(turret.has_value());
    if (!turret) return;
    const Vec3 t{turret->x, 0, turret->z};

    // Within its reach: the friend by their speeder, the neutral riding
    // theirs, all three companions, and its owner by their own ship.
    // (Its owner faces -x: their ship is called on their right, beyond the
    // turret's +z side, clear of it.)
    teleport(pal, t + Vec3{5, 0, 0});
    teleport(neutral, t + Vec3{-5, 0, 0});
    teleport(gunner, t + Vec3{0, 0, 2}, -std::numbers::pi / 2);
    run(0.5);
    pal.use_item(friend_kit.bike);
    neutral.use_item(neutral_kit.bike);
    gunner.use_item(gunner_kit.ship);
    run(0.5);
    press_use(neutral, 0);
    CHECK(server.state_of(n) && server.state_of(n)->vehicle >= 0);
    for (GameClient* c : {&gunner, &pal, &neutral}) {
        net::SpecialistRequest r;
        r.action = net::SpecialistRequest::companion_summon;
        r.amount = 1;
        c->specialist_request(r);
    }
    run(0.5);
    CHECK(server.companion_of(g) && server.companion_of(f) && server.companion_of(n));
    const auto own_ship = vehicle_of(g);
    CHECK(own_ship && vehicle_of(f) && vehicle_of(n) && vehicle_of(n)->driver == n);
    shots = 0;
    run(4.0);
    CHECK(shots == 0);  // not one shot
    CHECK(all_whole());
    // The friend's ship called in place of their speeder: left alone too.
    pal.use_item(friend_kit.bike);  // (put away)
    run(0.3);
    pal.use_item(friend_kit.ship);
    run(0.3);
    CHECK(vehicle_of(f) && size_t(vehicle_of(f)->vehicle) == size_t(ship_class - classes.begin()));
    shots = 0;
    run(4.0);
    CHECK(shots == 0);
    CHECK(all_whole());

    // The enemy past its owner's ship: shot through the gap the ship leaves
    // (its bolts pass the owner's own), the ship untouched.
    if (!own_ship) return;
    Vec3 out = own_ship->position - t;
    out.y = 0;
    out = out * (1.0 / std::max(1e-6, out.length()));
    const Vec3 foe = t + out * 18.0;
    CHECK(segment_hits_vehicle(t + Vec3{0, 1.06, 0}, foe + Vec3{0, 1.2, 0}, own_ship->position, own_ship->yaw,
                               *ship_class)
              .has_value());  // (the ship is in the way)
    const double enemy_full = server.health_of(e);
    teleport(enemy, foe);
    shots = 0;
    for (int i = 0; i < 60 && server.health_of(e) >= enemy_full; ++i) run(0.05);  // (hit once is enough)
    CHECK(shots > 0);
    CHECK(server.health_of(e) < enemy_full);
    CHECK(all_whole());
    std::printf("auto-turret: the enemy at %.0f of %.0f, friends' and its owner's things whole\n", server.health_of(e),
                enemy_full);

    // The enemy in their own ship (called out of its reach, flown in: moved
    // with its pilot), beside the turret: it's shot.
    const double side_yaw = std::atan2(out.z, -out.x);
    teleport(enemy, t + Vec3{-out.z, 0, out.x} * 60.0, side_yaw);
    run(0.5);
    enemy.use_item(enemy_kit.ship);
    run(0.5);
    press_use(enemy, side_yaw);
    const auto theirs = vehicle_of(e);
    CHECK(theirs && theirs->driver == e);
    teleport(enemy, t + Vec3{-out.z, 0, out.x} * 12.0, side_yaw);
    run(3.0);
    const auto hit = vehicle_of(e);
    CHECK(hit && hit->driver == e && hit->health < hit->max_health);
    if (hit) std::printf("auto-turret: the enemy's ship at %.0f of %.0f\n", hit->health, hit->max_health);
    CHECK(all_whole());
    std::filesystem::remove_all(dir);
}

// A tactical's kills are its own profession's whatever its owner holds (the
// owner, 2026-12-28: "autoturret accidentally giving rifles exp instead of
// tactical"): an auto-turret's shot, a utility shot's own hit and the burn it
// leaves, all with a rifle in hand; the rifle's own kill still Rifles'.
void test_gadget_kills_are_tactician(const ProfessionBook& professions) {
    const auto root = repo_root();
    ItemCatalog items;
    items.load(root / "game" / "items" / "swg_catalog.ini");
    const ItemDef* rifle_def = items.find("wp_rifle_t21");
    const ItemDef* turret_def = items.find("wp_bf2_cis_autoturret");
    const ItemDef* flare_def = items.find("wp_tactical_flare");
    CHECK(rifle_def != nullptr && turret_def != nullptr && flare_def != nullptr);
    if (rifle_def == nullptr || turret_def == nullptr || flare_def == nullptr) return;
    const Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    const World world{ground};
    for (const ItemDef* tactical : {turret_def, flare_def}) {
        MemoryCharacterStore store;
        store.create("Sapper", {0, 0, 0}, 0);
        Loadout carried;
        carried.weapons[primary_slot] = items.resolve_weapon(*rifle_def);
        carried.weapons[secondary_slot] = items.resolve_weapon(*tactical);
        net::LoopbackHub links;
        const net::Endpoint server_ep{1, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink link{links, {2, 1}};
        ServerConfig config;
        config.catalog = &items;
        config.professions = &professions;
        config.spawn = {0, 0, 0};
        config.loadout = carried;
        GameServer server(srv_link, world, config, &store);
        GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Sapper", .loadout = carried});
        server.on_npc_killed = [&](uint32_t, uint32_t killer) { server.award_xp(killer, 100); };
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
        };
        run(1.0);
        CHECK(client.status() == GameClient::Status::connected);
        const uint32_t me = client.entity_id();
        server.set_player_loadouts(me, {carried});
        run(0.5);
        const auto xp = [&](const std::string& id) {
            int64_t total = 0;
            if (const auto* all = server.professions_of(me)) {
                for (const ProfessionProgress& p : *all) {
                    if (p.id == id) total += p.xp;
                }
            }
            return total;
        };
        GameServer::NpcCombatSpec outlaw;
        outlaw.actor_kind = 3;
        outlaw.passive = true;
        outlaw.max_health = tactical == turret_def ? 25 : 40;  // (the flare: its burn kills)
        const bool turret = tactical == turret_def;
        if (turret) {
            // Set down a little ahead, then an outlaw within its reach.
            client.set_input({.yaw = 0, .pitch = -0.3, .secondary = true});
            run(0.1);
            client.set_input({});
            run(2.5);
            CHECK(server.mine_count() == 1);
        }
        const uint32_t foe = server.add_combat_npc("Outlaw", {0, 0, -12}, 0, 1, outlaw);
        if (!turret) {
            client.set_input({.yaw = 0, .pitch = -0.05, .secondary = true});
            run(0.1);
            client.set_input({});
        }
        run(8.0);
        const auto info = server.npc_info(foe);
        CHECK(!info || info->health <= 0);
        CHECK(xp("tactician") > 0);
        CHECK(xp("rifles") == 0);
        std::printf("%s kill, rifle in hand: tactician %lld, rifles %lld\n", tactical->id.c_str(),
                    static_cast<long long>(xp("tactician")), static_cast<long long>(xp("rifles")));
        // The rifle's own kill after: Rifles', nothing left over.
        const int64_t before = xp("tactician");
        server.on_npc_killed(0, me);
        CHECK(xp("rifles") > 0);
        CHECK(xp("tactician") == before);
    }
}

// Abilities' kills are their profession's, and a wreck's are whatever
// destroyed the vehicle (the owner, 2026-12-28: "yes fix both to match the
// design doc"; docs/XP_BALANCE.md 4.5): in a match, a trip trap and an orbital
// strike with a rifle in hand, then an auto-turret blowing up a crewed bike
// whose wreck takes a bystander.
void test_ability_and_wreck_kills(const SpecialistBook& book, const ProfessionBook& professions) {
    ItemCatalog items;
    items.load(repo_root() / "game" / "items" / "swg_catalog.ini");
    const ItemDef* rifle_def = items.find("wp_rifle_t21");
    const ItemDef* turret_def = items.find("wp_bf2_cis_autoturret");
    CHECK(rifle_def != nullptr && turret_def != nullptr);
    if (rifle_def == nullptr || turret_def == nullptr) return;
    for (const bool wreck : {false, true}) {
        Battlefield field;
        field.name = "Test Field";
        field.teams[0] = {"Rebellion", {Loadout{}}};
        field.teams[1] = {"Empire", {Loadout{}}};
        field.min_x = field.min_z = -150;
        field.max_x = field.max_z = 150;
        field.posts = {{.name = "West", .position = {-40, 0, 0}, .owner = 0},
                       {.name = "Near", .position = {-25, 0, 0}, .owner = 1},
                       {.name = "East", .position = {40, 0, 0}, .owner = 1}};
        field.tickets = 50;
        field.warmup = 0.5;
        if (wreck) {
            VehicleClass bike;
            bike.name = "test_bike";
            bike.label = "Bike";
            bike.max_health = 1;
            bike.altitude = 0.85;
            bike.gravity_scale = 4;
            bike.bounds_min = {-0.5, 0, -1.5};
            bike.bounds_max = {0.5, 1.6, 1.5};
            bike.explosion_damage = 2000;
            bike.explosion_inner = 100;  // (to the bystander at East, past the turret's reach)
            bike.explosion_outer = 110;
            field.vehicles = {bike};
            VehicleSpawn spawn;
            spawn.name = "bikes";
            spawn.position = {-25, 0, 8};
            spawn.post = 1;
            spawn.vehicle = {-1, 0};
            spawn.respawn_time = 600;
            field.vehicle_spawns = {spawn};
        }
        Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
        World world{ground};
        net::LoopbackHub links;
        const net::Endpoint server_ep{1, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink a_link{links, {2, 1}}, b_link{links, {3, 1}}, c_link{links, {4, 1}}, d_link{links, {5, 1}};
        ServerConfig config;
        config.battlefield = field;
        config.catalog = &items;
        config.professions = &professions;
        config.specialists = &book;
        config.respawn_delay = 0.5;
        GameServer server(srv_link, world, config);
        std::map<std::string, std::map<std::string, int64_t>> figures;
        server.on_match_progress = [&](const PlayerResult& p) { figures[p.name] = p.profession_xp; };
        // (Without a hub's ticket each joins the smaller side: A and D one side, B and C the other.)
        GameClient a(a_link, world, ClientConfig{.server = server_ep, .name = "Sapper", .battlefield = field, .team = 0});
        GameClient b(b_link, world, ClientConfig{.server = server_ep, .name = "Bystander", .battlefield = field, .team = 1});
        GameClient c(c_link, world, ClientConfig{.server = server_ep, .name = "Extra", .battlefield = field, .team = 0});
        GameClient d(d_link, world, ClientConfig{.server = server_ep, .name = "Rider", .battlefield = field, .team = 1});
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
                server.update(now);
                a.update(now);
                b.update(now);
                c.update(now);
                d.update(now);
            }
        };
        run(1.0);
        const uint32_t ea = a.entity_id(), eb = b.entity_id(), ed = d.entity_id();
        CHECK(a.self().team == 0 && b.self().team == 1 && d.self().team == 1);
        Loadout kit;
        kit.weapons[primary_slot] = items.resolve_weapon(*rifle_def);
        kit.weapons[secondary_slot] = items.resolve_weapon(*turret_def);
        kit.abilities = {"rg_trip_trap", "sl_strike"};
        kit.specialist_levels = {{"ranger", 100}, {"squad_leader", 100}};
        server.set_player_loadouts(ea, {kit});
        Loadout frail;
        frail.gear.push_back({"frail", "chest", {{.stat = Stat::max_health, .multiply = 0.1}}});
        server.set_player_loadouts(eb, {frail});
        a.request_spawn(0, 0);
        const auto xp = [&](const std::string& id) {
            const auto it = figures.find("Sapper");
            if (it == figures.end()) return int64_t(0);
            const auto found = it->second.find(id);
            return found == it->second.end() ? int64_t(0) : found->second;
        };
        const auto walk = [&](GameClient& who, Vec3 to, double near) {
            for (int i = 0; i < 300; ++i) {
                const Vec3 gap = to - who.predicted().position;
                if (std::hypot(gap.x, gap.z) <= near) break;
                who.set_input({.forward = 1, .yaw = std::atan2(-gap.x, -gap.z)});
                run(1.0 / 30.0);
            }
            who.set_input({});
            run(0.3);
        };
        const auto use = [&](const char* id, Vec3 at) {
            net::SpecialistRequest q;
            q.action = net::SpecialistRequest::use_ability;
            q.id = id;
            q.position = at;
            a.specialist_request(q);
        };
        if (!wreck) {
            b.request_spawn(0, 1);
            run(1.5);
            CHECK(server.alive(ea) && server.alive(eb));
            walk(a, b.predicted().position, 4.0);
            use("rg_trip_trap", b.predicted().position);
            run(2.0);
            CHECK(!server.alive(eb));
            const int64_t ranger = xp("ranger");
            CHECK(ranger > 0 && xp("rifles") == 0);
            b.request_spawn(0, 1);
            run(2.0);
            CHECK(server.alive(eb));
            use("sl_strike", b.predicted().position);
            run(5.0);
            CHECK(!server.alive(eb));
            CHECK(xp("squad_leader") > 0 && xp("rifles") == 0 && xp("ranger") == ranger);
            std::printf("trap and strike kills, rifle in hand: ranger %lld, squad leader %lld, rifles %lld\n",
                        static_cast<long long>(ranger), static_cast<long long>(xp("squad_leader")),
                        static_cast<long long>(xp("rifles")));
            continue;
        }
        // The rider in the bike, the bystander far off at East, out of the
        // turret's sight and reach, so only the bike's wreck can kill them;
        // then the turret, set down toward the bike.
        d.request_spawn(0, 1);
        b.request_spawn(0, 2);
        run(1.5);
        CHECK(server.alive(ea) && server.alive(eb) && server.alive(ed));
        CHECK(!d.vehicles().empty());
        if (d.vehicles().empty()) return;
        walk(d, d.vehicles()[0].position, 1.5);
        d.set_input({.use = true});
        run(0.2);
        d.set_input({});
        run(0.3);
        CHECK(d.predicted().vehicle == 0);
        const Vec3 to_bike = d.predicted().position - a.predicted().position;
        a.set_input({.yaw = std::atan2(-to_bike.x, -to_bike.z), .pitch = -0.3, .secondary = true});
        run(0.1);
        a.set_input({});
        run(10.0);
        CHECK(!server.alive(ed) && !server.alive(eb));
        CHECK(a.self().kills == 2);
        CHECK(xp("tactician") > 0 && xp("rifles") == 0);
        std::printf("turret-wrecked bike, rifle in hand: %d kills, tactician %lld, rifles %lld\n", int(a.self().kills),
                    static_cast<long long>(xp("tactician")), static_cast<long long>(xp("rifles")));
    }
}

// A Field Harvester shoots banthas for their DNA (half of them give a sample),
// engineers a Tactical Strain egg and hatches a bantha bred small.
void test_bio_engineer(const SpecialistBook& book, const ProfessionBook& professions, const ItemCatalog& catalog) {
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord rec = store.create("Geneticist", {0, 0, 0}, 0);
    store.save_professions(rec.id, std::vector<ProfessionProgress>{{"bio_engineer", professions.xp_for_level(90), 0},
                                                                   {"creature_handler", professions.xp_for_level(100), 0}});
    store.set_extra(rec.id, "perks:creature_handler", "ch_perk_breeder");
    store.set_extra(rec.id, "perks:bio_engineer", "bio_perk_harvester,bio_perk_hybrid,bio_perk_culture,bio_perk_notes,bio_perk_strain");
    ensure_starter_kit(store, rec.id);
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink link{links, {2, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    server.set_looks({"object/mobile/shared_bantha.iff"});
    GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Geneticist"});
    double now = 0;
    const auto run = [&](double seconds, auto steer) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            steer();
            server.update(now);
            client.update(now);
        }
    };
    run(1.0, [] {});
    CHECK(client.status() == GameClient::Status::connected);
    // No sampling button: Field Harvester is passive (the Creature Handler's buttons are its own).
    CHECK(std::none_of(client.specialist().abilities.begin(), client.specialist().abilities.end(),
                       [](const net::AbilityStatus& s) { return s.id == "bio_sample"; }));
    const auto bio_xp = [&] {
        const auto* p = server.professions_of(client.entity_id());
        return p ? profession_xp(*p, "bio_engineer") : 0;
    };
    const int64_t xp0 = bio_xp();
    // Eight banthas round about, shot one by one.
    GameServer::NpcCombatSpec bantha;
    bantha.actor_kind = 2;
    bantha.max_health = 10;
    bantha.hit_radius = 1.35;
    bantha.hit_height = 2.8;
    int killed = 0;
    for (int i = 0; i < 8; ++i) {
        const double angle = i * 0.785;
        const Vec3 at{std::sin(angle) * 7, 0, std::cos(angle) * 7};
        const uint32_t beast = server.add_combat_npc("Bantha", at, 0, 1, bantha);
        for (int t = 0; t < 120; ++t) {
            const auto info = server.npc_info(beast);
            if (!info || info->life != Life::alive) break;
            const Vec3 d = info->state.position + Vec3{0, 1.4, 0} - (client.predicted().position + Vec3{0, 1.6, 0});
            const double yaw = std::atan2(-d.x, -d.z), pitch = std::atan2(d.y, std::hypot(d.x, d.z));
            run(1.0 / 30.0, [&] { client.set_input({.yaw = yaw, .pitch = pitch, .fire = (t % 6) < 3}); });
        }
        const auto info = server.npc_info(beast);
        if (info && info->life != Life::alive) ++killed;
    }
    run(0.3, [&] { client.set_input({}); });
    CHECK(killed == 8);
    const SpecialistState* spec = server.specialist_state(client.entity_id());
    const size_t sampled = spec ? spec->samples.size() : 0;
    CHECK(sampled >= 1 && sampled < 8);  // about half
    CHECK(bio_xp() > xp0);
    if (spec == nullptr || spec->samples.empty()) return;
    CHECK(spec->samples[0].template_id == "bantha");
    // A Tactical Strain egg, hatched: a bantha bred small. Eggs are engineered
    // at a Food & Chemical station: not at a Weapon & Droid one (the sample kept).
    const size_t samples_held = spec->samples.size();
    CraftingBook crafting;
    server.set_crafting(&crafting, {{"Weapon & Droid Crafting Station", client.predicted().position, 6.0, "weapon"}});
    net::SpecialistRequest egg_request;
    egg_request.action = net::SpecialistRequest::engineer_egg;
    egg_request.amount = int64_t(spec->samples[0].id);
    client.specialist_request(egg_request);
    run(0.5, [] {});
    const auto has_egg = [&] {
        return std::any_of(client.items().begin(), client.items().end(),
                           [](const ItemInstance& i) { return i.def_id == "bio_creature_egg"; });
    };
    spec = server.specialist_state(client.entity_id());
    CHECK(!has_egg() && spec && spec->samples.size() == samples_held);
    CHECK(client.player_status().notice == "Engineering an egg is done at a Food & Chemical Crafting Station.");
    server.set_crafting(&crafting, {{"Food & Chemical Crafting Station", client.predicted().position, 6.0, "food"}});
    client.specialist_request(egg_request);
    run(0.5, [] {});
    const auto egg = std::find_if(client.items().begin(), client.items().end(),
                                  [](const ItemInstance& i) { return i.def_id == "bio_creature_egg"; });
    CHECK(egg != client.items().end());
    if (egg == client.items().end()) return;
    net::SpecialistRequest hatch;
    hatch.action = net::SpecialistRequest::hatch_egg;
    hatch.item_id = egg->id;
    client.specialist_request(hatch);
    run(0.5, [] {});
    spec = server.specialist_state(client.entity_id());
    CHECK(spec && !spec->companions.empty() && spec->companions.back().tactical);
    if (spec == nullptr || spec->companions.empty()) return;
    net::SpecialistRequest summon;
    summon.action = net::SpecialistRequest::companion_summon;
    summon.amount = int64_t(spec->companions.back().id);
    client.specialist_request(summon);
    run(0.5, [] {});
    const auto pet = server.companion_of(client.entity_id());
    CHECK(pet.has_value());
    bool small = false;
    for (const net::EntityState& e : client.remotes()) {
        if (pet && e.id == pet->entity) small = e.scale < 100 && e.scale >= 50;
    }
    CHECK(small);
    // Bug report 129: with it out, a kill's weapon experience gives three
    // fifths as much Creature Handler experience too (half until 2026-12-22).
    const auto xp_in = [&](const char* id) {
        const auto* p = server.professions_of(client.entity_id());
        return p ? profession_xp(*p, id) : 0;
    };
    const int64_t handler_before = xp_in("creature_handler");
    server.award_xp(client.entity_id(), 100);
    CHECK(xp_in("creature_handler") - handler_before == 60);
}

// Pilots on speeder bikes: a Hotshot's goes faster, Afterburner boosts on no
// energy, the kit is two buttons, and anyone riding earns Pilot experience.
void test_pilot(const std::filesystem::path& root, const SpecialistBook& book, const ProfessionBook& professions,
                const ItemCatalog& catalog) {
    const std::vector<VehicleClass> classes = load_vehicle_classes(root / "game" / "vehicles");
    Heightfield ground{401, 2.0, -400, -400, std::vector<float>(401 * 401, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord ace = store.create("Ace", {0, 0, 0}, 0);
    const CharacterRecord rookie = store.create("Rookie", {0, 0, 20}, 0);
    store.save_professions(ace.id, std::vector<ProfessionProgress>{{"pilot", professions.xp_for_level(90), 0}});
    store.set_extra(ace.id, "perks:pilot",
                    "pl_perk_hotshot,pl_perk_field_repair,pl_perk_reactor,pl_perk_afterburner,pl_perk_ace");
    ensure_starter_kit(store, ace.id);  // (loadouts to carry the perks in, before the bikes below)
    ensure_starter_kit(store, rookie.id);
    const ItemInstance ace_bike = store.grant_item({0, ace.id, "vehicle_speeder_bike", ItemGrade::standard, "", "{}"});
    const ItemInstance rookie_bike =
        store.grant_item({0, rookie.id, "vehicle_speeder_bike", ItemGrade::standard, "", "{}"});
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink link_a{links, {2, 1}};
    net::LoopbackLink link_b{links, {3, 1}};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.world_vehicles = classes;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    ClientConfig ca{.server = server_ep, .name = "Ace"};
    ca.world_vehicles = classes;
    ClientConfig cb{.server = server_ep, .name = "Rookie"};
    cb.world_vehicles = classes;
    GameClient a(link_a, world, ca);
    GameClient b(link_b, world, cb);
    double now = 0;
    const auto run = [&](double seconds, auto steer) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            steer();
            server.update(now);
            a.update(now);
            b.update(now);
        }
    };
    run(1.0, [] {});
    CHECK(a.status() == GameClient::Status::connected && b.status() == GameClient::Status::connected);
    CHECK(near(a.character_stats().vehicle_speed, 1.1, 1e-9) && near(b.character_stats().vehicle_speed, 1.0, 1e-9));
    // Two buttons: Field Repair and Afterburner.
    std::vector<std::string> kit;
    for (const net::AbilityStatus& s : a.specialist().abilities) kit.push_back(s.id);
    CHECK(kit.size() == 2 && std::find(kit.begin(), kit.end(), "pl_field_repair") != kit.end() &&
          std::find(kit.begin(), kit.end(), "pl_afterburner") != kit.end());
    // On their bikes.
    a.use_item(ace_bike.id);
    b.use_item(rookie_bike.id);
    run(0.5, [] {});
    run(0.1, [&] { a.set_input({.use = true}); b.set_input({.use = true}); });
    run(0.5, [&] { a.set_input({}); b.set_input({}); });
    CHECK(a.predicted().vehicle >= 0 && b.predicted().vehicle >= 0);
    // Flat out for 4 s: the Hotshot's further.
    const Vec3 a0 = a.predicted().position, b0 = b.predicted().position;
    run(4, [&] { a.set_input({.forward = 1, .yaw = 0}); b.set_input({.forward = 1, .yaw = 0}); });
    const double da = (a.predicted().position - a0).length(), db = (b.predicted().position - b0).length();
    CHECK(db > 40 && da > db * 1.06);
    // Afterburner: boosting burns no energy while it lasts; the rookie's runs down.
    const auto pilot_xp = [&](const GameClient& c) {
        const auto* p = server.professions_of(c.entity_id());
        return p ? profession_xp(*p, "pilot") : 0;
    };
    const int64_t before_burn = pilot_xp(a);
    net::SpecialistRequest use;
    use.action = net::SpecialistRequest::use_ability;
    use.id = "pl_afterburner";
    a.specialist_request(use);
    run(0.3, [&] { a.set_input({.forward = 1, .yaw = 0}); b.set_input({.forward = 1, .yaw = 0}); });
    CHECK(pilot_xp(a) == before_burn);  // (an escape pays only under fire: 4.5)
    run(3, [&] { a.set_input({.forward = 1, .yaw = 0, .sprint = true}); b.set_input({.forward = 1, .yaw = 0, .sprint = true}); });
    CHECK(a.predicted().energy > 95 && b.predicted().energy < 60);
    // Riding a minute on the move: Pilot experience, the rookie's too.
    const int64_t a_xp = pilot_xp(a), b_xp = pilot_xp(b);
    run(62, [&] {
        const double turn = now * 0.4;
        a.set_input({.forward = 1, .yaw = turn});
        b.set_input({.forward = 1, .yaw = turn});
    });
    CHECK(pilot_xp(a) > a_xp && pilot_xp(b) > b_xp);
}

// In a match: a loadout from a hub brings its kit and Companion Slot; a
// cloak hides you from the other side (they aren't even sent you); a squad
// beacon is somewhere to spawn; a big creature stays home.
void test_match(const SpecialistBook& book, const ProfessionBook& professions) {
    Battlefield field;
    field.name = "Test Field";
    field.teams[0] = {"Rebellion", {Loadout{}}};
    field.teams[1] = {"Empire", {Loadout{}}};
    field.min_x = -100;
    field.max_x = 100;
    field.min_z = -60;
    field.max_z = 60;
    field.posts = {{.name = "West", .position = {-40, 0, 0}, .owner = 0},
                   {.name = "Middle", .position = {0, 0, 0}},
                   {.name = "East", .position = {40, 0, 0}, .owner = 1}};
    field.tickets = 50;
    field.warmup = 0.5;
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink a_link{links, {2, 1}};
    net::LoopbackLink b_link{links, {3, 1}};
    net::LoopbackLink c_link{links, {4, 1}};
    ServerConfig config;
    config.battlefield = field;
    config.professions = &professions;
    config.specialists = &book;
    config.respawn_delay = 0.5;
    GameServer server(srv_link, world, config);
    GameClient a(a_link, world, ClientConfig{.server = server_ep, .name = "Leader", .battlefield = field, .team = 0});
    GameClient b(b_link, world, ClientConfig{.server = server_ep, .name = "Enemy", .battlefield = field, .team = 1});
    GameClient c(c_link, world, ClientConfig{.server = server_ep, .name = "Trooper", .battlefield = field, .team = 0});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            a.update(now);
            b.update(now);
            c.update(now);
        }
    };
    run(0.6);
    CHECK(a.status() == GameClient::Status::connected && b.status() == GameClient::Status::connected);
    const uint32_t ea = a.entity_id(), eb = b.entity_id(), ec = c.entity_id();
    // What a hub hands over: the kit, the levels, its perks' switches (Squad
    // Spawn Point), a womp rat in the Companion Slot.
    Loadout kit;
    kit.abilities = {"rg_cloak", "sl_strike", "sl_rally", "rg_track"};
    kit.grants = {"squad_leader:spawn_point"};
    kit.specialist_levels = {{"ranger", 100}, {"squad_leader", 100}, {"creature_handler", 60}};
    kit.companion = format_companion({7, "womp_rat", "Biter", "tamed", 1, 1, 1, 0, {}, false});
    kit.inspiration = format_inspiration({"insp_endurance", 600, 1.0});  // built in the hub
    server.set_player_loadouts(ea, {kit});
    a.request_spawn(0, 0);
    b.request_spawn(0, 2);
    run(1.5);
    CHECK(server.alive(ea) && server.alive(eb));
    const bool c_with_a = true;  // (asked for Leader's side)
    run(0.6);  // the kit refreshes
    const auto in_kit = [&](std::string_view id) {
        return std::any_of(a.specialist().abilities.begin(), a.specialist().abilities.end(),
                           [&](const net::AbilityStatus& s) { return s.id == id; });
    };
    CHECK(in_kit("rg_cloak") && in_kit("sl_strike") && !in_kit("rg_track"));  // tracking is world-only
    const auto inspired = [&] {
        const SpecialistState* s = server.specialist_state(ea);
        return s != nullptr && s->inspiration.id == "insp_endurance" && has_effect_flag(s->effects, effect_flag::inspired);
    };
    CHECK(inspired());  // the hub's Inspiration came along
    const auto sees = [&](GameClient& who, uint32_t e) {
        const std::vector<GameClient::Remote> remotes = who.remotes();  // (a copy: once)
        return std::any_of(remotes.begin(), remotes.end(), [&](const GameClient::Remote& r) { return r.id == e; });
    };
    CHECK(sees(b, ea));
    const auto use = [&](const char* id, Vec3 at) {
        net::SpecialistRequest r;
        r.action = net::SpecialistRequest::use_ability;
        r.id = id;
        r.position = at;
        a.specialist_request(r);
    };
    use("rg_cloak", {});
    run(0.5);
    CHECK(server.hidden_from(eb, ea) && !server.hidden_from(ea, eb));
    CHECK(!sees(b, ea));  // not sent at all
    // Their spawn point goes where they go, and the womp rat from the Companion Slot.
    net::SpecialistRequest summon;
    summon.action = net::SpecialistRequest::companion_summon;
    a.specialist_request(summon);
    run(0.5);
    CHECK(server.deployable_count() == 1);
    const auto pet = server.companion_of(ea);
    CHECK(pet && pet->template_id == "womp_rat");
    const auto beacon_seen = [&](GameClient& c, bool friendly) {
        return std::any_of(c.field().deployables.begin(), c.field().deployables.end(), [&](const net::FieldDeployable& d) {
            return d.kind == uint8_t(DeployKind::spawn_beacon) && d.friendly == friendly;
        });
    };
    CHECK(beacon_seen(a, true) && beacon_seen(b, false));
    // A trooper of their side spawns on them.
    const MoveState* leader_at = server.state_of(ea);
    const Vec3 leader = leader_at ? leader_at->position : Vec3{};
    if (c_with_a) {
        c.request_spawn(0, beacon_spawn_post);
        run(1.0);
        const MoveState* by = server.state_of(ec);
        CHECK(server.alive(ec) && by && std::hypot(by->position.x - leader.x, by->position.z - leader.z) < 3);
    }
    // Killed: their spawn point is gone with them.
    server.npc_melee(eb, ea, 5000, DamageType::melee);
    run(1.5);
    CHECK(!server.alive(ea));
    CHECK(!server.companion_of(ea));  // a companion leaves with its owner
    CHECK(server.deployable_count() == 0);
    a.request_spawn(0, 0);
    run(1.0);
    CHECK(server.alive(ea) && server.deployable_count() == 1);
    CHECK(inspired());  // a death in a match doesn't end it
    // A bantha is too big for a battle.
    kit.companion = format_companion({8, "bantha", "Big", "tamed", 1, 1, 1, 0, {}, false});
    server.set_player_loadouts(ea, {kit});
    run(31);  // the womp rat's cooldown, had it fallen (it was only sent home)
    a.specialist_request(summon);
    run(0.5);
    CHECK(!server.companion_of(ea));
}

// Bug report 329 (the owner, 2026-12-28, level 32, performing by the travel
// terminal in the Mos Entha starport's lobby: "this entertainer gig isnt
// making progress"): a gig counted only while 2 or more listeners built
// Inspiration, and a player alone in a town never has them, so it sat at
// 0/180. A gig counts by its venue now, an audience or not, inside a building
// or out; played to nobody it pays a quarter, its listeners more.
void test_gig_progress(const ProfessionBook& professions, const ItemCatalog& catalog, const SpecialistBook& book) {
    // Around the Mos Entha starport (game space, from his saved gig).
    Heightfield ground{2001, 2.0, -2000, 1000, std::vector<float>(2001 * 2001, 7.64f)};
    World world{ground};
    MemoryCharacterStore store;
    const Vec3 starport{-1273.78, 7.64, 3112.46};
    const Vec3 square{400, 7.64, 3400};  // a swoop vendor's, out in the open
    const auto entertainer = [&](const std::string& name, Vec3 at, int level) {
        const CharacterRecord rec = store.create(name, at, 0);
        store.save_professions(rec.id, std::vector<ProfessionProgress>{{"entertainer", professions.xp_for_level(level), 0}});
        store.set_extra(rec.id, "perks:entertainer", "ent_perk_dancer");
        return rec;
    };
    // His gig as it was saved: taken at Mos Entha's terminal, nothing counted.
    const CharacterRecord landon = entertainer("Landon", starport + Vec3{0.8, 0, -0.5}, 32);
    {
        Job j;
        j.kind = JobKind::gig;
        j.quest.title = "Gig: Mos Entha Starport";
        j.quest.summary = "Perform by Mos Entha Starport for three minutes to two or more listeners still building their "
                          "Inspiration (more pay more). It pays Entertainer experience, and takes a trained Entertainer.";
        j.quest.giver = "Entertainer Mission Terminal";
        j.quest.level = 32;
        j.quest.reward.credits = 300;
        j.quest.reward.experience = gig_xp;
        QuestStep perform;
        perform.kind = QuestStepKind::event;
        perform.text = "Perform by Mos Entha Starport (seconds)";
        perform.where = starport;
        perform.radius = 15;
        perform.count = 180;
        j.quest.steps = {perform};
        j.target_name = "Mos Entha Starport";
        j.waypoint = starport;
        j.radius = 15;
        j.needed = 180;
        j.profession = "entertainer";
        j.planet = "tatooine";
        store.set_extra(landon.id, "jobs", format_jobs(std::vector<Job>{j}));
    }
    entertainer("Busker", square + Vec3{1, 0, 0}, 32);
    store.create("Fan", square + Vec3{3, 0, 2}, 0);

    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.pvp_enabled = false;
    config.spawn = starport;
    config.planet = "Tatooine";
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    GameServer server(srv_link, world, config, &store);
    server.set_vendors({{"Mos Entha Starport", "travel", starport, 6, ""}, {"Swoop Vendor", "vendor", square, 4, ""}});
    server.set_quests(&no_quests, {}, {{"Entertainer Mission Terminal", square + Vec3{-3, 0, 0}, 3, "entertainer"}});
    std::vector<GameClient*> clients;
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            for (GameClient* c : clients) c->update(now);
        }
    };
    const auto perform = [&](GameClient& who) {
        net::SpecialistRequest r;
        r.action = net::SpecialistRequest::use_ability;
        r.id = "ent_perform";
        who.specialist_request(r);
    };
    const auto entertainer_xp = [&](uint32_t entity) {
        const std::vector<ProfessionProgress>* p = server.professions_of(entity);
        return p ? profession_xp(*p, "entertainer") : int64_t(-1);
    };
    const auto gig_of = [&](uint32_t entity) -> const Job* {
        for (const Job& j : server.jobs_of(entity)) {
            if (j.kind == JobKind::gig) return &j;
        }
        return nullptr;
    };

    // His case: alone in the starport, by its travel terminal.
    {
        net::LoopbackLink link{links, {2, 1}};
        GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Landon"});
        clients = {&client};
        run(1.0);
        CHECK(client.status() == GameClient::Status::connected);
        const uint32_t me = client.entity_id();
        const Job* gig = gig_of(me);
        CHECK(gig && gig->progress == 0 && gig->quest.summary.find("two or more") == std::string::npos &&
              gig->quest.summary.find(gig_audience_text) != std::string::npos);
        const int64_t xp_before = entertainer_xp(me);
        const int64_t credits_before = client.player_status().credits;
        perform(client);
        run(61.0);
        gig = gig_of(me);
        const SpecialistState* spec = server.specialist_state(me);
        CHECK(spec && spec->performing);
        CHECK(gig && gig->progress >= 55 && gig->progress <= 65 && gig->listeners == 0);
        bool shown = false;
        for (const net::QuestInfo& q : client.quests().active) {
            if (q.title == "Gig: Mos Entha Starport") shown = q.count >= 55 && q.count <= 65 && q.needed == 180;
        }
        CHECK(shown);
        run(125.0);
        CHECK(gig_of(me) == nullptr);  // done at 180, and paid
        CHECK(entertainer_xp(me) >= xp_before + int64_t(double(gig_xp) * gig_alone_share));
        CHECK(client.player_status().credits >= credits_before + 300);
        client.disconnect();
        run(0.5);
    }

    // Outdoors, a fan listening: taken at the terminal, it counts and pays
    // by its audience (2,400 x 1.25).
    {
        net::LoopbackLink busker_link{links, {3, 1}};
        net::LoopbackLink fan_link{links, {4, 1}};
        GameClient busker(busker_link, world, ClientConfig{.server = server_ep, .name = "Busker"});
        GameClient fan(fan_link, world, ClientConfig{.server = server_ep, .name = "Fan"});
        clients = {&busker, &fan};
        run(1.0);
        CHECK(busker.status() == GameClient::Status::connected && fan.status() == GameClient::Status::connected);
        const uint32_t me = busker.entity_id();
        busker.use_mission_terminal(0);
        run(0.5);
        std::string taken;
        for (const Job& j : server.job_offers_of(me)) {
            if (j.kind == JobKind::gig && j.target_name == "Swoop Vendor") taken = j.quest.id;
        }
        CHECK(!taken.empty());
        busker.accept_quest(taken);
        run(0.5);
        const Job* gig = gig_of(me);
        CHECK(gig && gig->quest.summary.find(gig_audience_text) != std::string::npos);
        const int64_t xp_before = entertainer_xp(me);
        perform(busker);
        run(30.0);
        gig = gig_of(me);
        CHECK(gig && gig->progress >= 25 && gig->listeners == 1);
        // Paid what its fan's worth: the gig's 3,000 and the pulses' own.
        run(156.0);
        CHECK(gig_of(me) == nullptr);
        CHECK(entertainer_xp(me) >= xp_before + int64_t(double(gig_xp) * (1.0 + gig_listener_share)));
    }
}

} // namespace

// Bug report 199: a profession terminal's jobs (here a gig, a crafting order
// and a wreck mission) were kept only while their taker stayed on the server,
// so going to a queued battle (leaving the hub, joining it again after),
// relogging or a restart dropped them without a word. They're saved with the
// character and taken up again, their progress and what they put in the
// world with them; another planet's wait, marked; one that can't go on fails
// and says why. They don't expire.
void test_jobs_kept(const std::filesystem::path& root, const SpecialistBook& book, const ProfessionBook& professions,
                    const ItemCatalog& catalog) {
    // Saved and read back as they were (ids aside), odd characters and all.
    {
        Job j;
        j.id = 7;
        j.kind = JobKind::salvage_site;
        j.quest.id = job_quest_id(7);
        j.quest.title = "Salvage: Odd%Name\t;|,'s Wreck";
        j.quest.summary = "Line one\nline two";
        j.quest.giver = "Artisan Terminal";
        j.quest.level = 12;
        j.quest.reward.credits = 345;
        j.quest.reward.experience = 480;
        QuestStep guards;
        guards.kind = QuestStepKind::kill;
        guards.text = "Deal with the gang";
        guards.target = "Odd";
        guards.where = Vec3{10.5, 2, -30.25};
        guards.radius = 30;
        guards.count = 4;
        QuestStep salvage;
        salvage.kind = QuestStepKind::use;
        salvage.text = "Salvage the wreck";
        salvage.target = "wreck";
        salvage.look = std::string(wreck_looks);
        salvage.spots = {Vec3{10.5, 2, -30.25}};
        salvage.radius = wreck_reach;
        j.quest.steps = {guards, salvage};
        j.target_name = "Odd%Name";
        j.target_entity = 99;
        j.waypoint = {10.5, 2, -30.25};
        j.radius = wreck_reach;
        j.step = 0;
        j.progress = 2;
        j.profession = "salvaging";
        j.town = "mos_eisley";
        j.planet = "tatooine";
        j.tier = 3;
        j.guards = 3;
        const std::vector<Job> back = parse_jobs(format_jobs(std::vector<Job>{j}));
        CHECK(back.size() == 1);
        if (back.size() == 1) {
            const Job& k = back[0];
            CHECK(k.kind == j.kind && k.quest.title == j.quest.title && k.quest.summary == j.quest.summary);
            CHECK(k.quest.giver == j.quest.giver && k.quest.level == 12 && k.quest.reward.credits == 345 &&
                  k.quest.reward.experience == 480 && k.quest.mission);
            CHECK(k.target_name == j.target_name && k.target_entity == 0 && k.id == 0);
            CHECK(k.waypoint.x == 10.5 && k.waypoint.z == -30.25 && k.radius == wreck_reach && k.progress == 2);
            CHECK(k.profession == "salvaging" && k.town == "mos_eisley" && k.planet == "tatooine" && k.tier == 3 &&
                  k.guards == 3);
            CHECK(k.quest.steps.size() == 2);
            if (k.quest.steps.size() == 2) {
                CHECK(k.quest.steps[0].kind == QuestStepKind::kill && k.quest.steps[0].count == 4 &&
                      k.quest.steps[0].where && k.quest.steps[0].where->z == -30.25 && k.quest.steps[0].target == "Odd");
                CHECK(k.quest.steps[1].kind == QuestStepKind::use && k.quest.steps[1].look == wreck_looks &&
                      k.quest.steps[1].spots.size() == 1 && !k.quest.steps[1].where);
            }
        }
        // A job of a kind this server doesn't know is left out, the rest kept.
        const std::string mixed = "job\t250\ntitle\tFrom the future\ns\t0\ns.text\tGo\n" + format_jobs(std::vector<Job>{j});
        CHECK(parse_jobs(mixed).size() == 1);
        CHECK(parse_jobs("").empty() && parse_jobs("garbage\nmore").empty());
    }

    CraftingBook crafting;
    crafting.load_resources(root / "game" / "crafting" / "resources.ini");
    crafting.load_schematics(root / "game" / "crafting" / "schematics.ini");
    Heightfield ground{801, 2.0, -800, -800, std::vector<float>(801 * 801, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    const CharacterRecord rec = store.create("Worker", {0, 0, 0}, 0);
    store.save_professions(rec.id, std::vector<ProfessionProgress>{{"salvaging", professions.xp_for_level(100), 0},
                                                                   {"entertainer", professions.xp_for_level(100), 0},
                                                                   {"doctor", professions.xp_for_level(60), 0}});
    store.set_extra(rec.id, "perks:salvaging", "salvage_tinkerer,salvage_reclaimer,salvage_contracts");
    store.set_extra(rec.id, "perks:entertainer", "ent_perk_musician,ent_perk_flourish");
    store.set_extra(rec.id, "trained:doctor", "50");
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;
    config.crafting = &crafting;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    config.planet = "Tatooine";
    const std::vector<net::MissionTerminal> terminals{{"Artisan Terminal", {2, 0, 0}, 3, "artisan"},
                                                      {"Entertainer Terminal", {-2, 0, 0}, 3, "entertainer"}};
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    GameServer server(srv_link, world, config, &store);
    server.set_crafting(&crafting, {});
    server.set_quests(&no_quests, {}, terminals);
    double now = 0;
    const auto run = [&](GameServer& on, GameClient& client, double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            on.update(now);
            client.update(now);
        }
    };
    const auto gang_up = [&](GameServer& on) {
        int n = 0;
        for (const uint32_t e : on.npcs()) {
            const auto info = on.npc_info(e);
            if (info && info->life == Life::alive && info->actor_kind == 3) ++n;
        }
        return n;
    };
    const auto active_jobs = [](const GameClient& client) {
        std::vector<net::QuestInfo> out;
        for (const net::QuestInfo& q : client.quests().active) {
            if (job_of_quest(q.id) != 0) out.push_back(q);
        }
        return out;
    };

    std::string gig_title, order_title, wreck_title;
    int wreck_count = 0;
    {
        net::LoopbackLink link{links, {2, 1}};
        GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Worker"});
        run(server, client, 1.0);
        CHECK(client.status() == GameClient::Status::connected);
        // A gig at the entertainer terminal.
        client.use_mission_terminal(1);
        run(server, client, 0.5);
        for (const Job& j : server.job_offers_of(client.entity_id())) {
            if (j.kind == JobKind::gig && gig_title.empty()) {
                gig_title = j.quest.title;
                client.accept_quest(j.quest.id);
            }
        }
        run(server, client, 0.5);
        // A crafting order (nothing to hand in yet) and a wreck mission at the artisan's.
        client.use_mission_terminal(0);
        run(server, client, 0.5);
        std::string order_id, wreck_id;
        for (const Job& j : server.job_offers_of(client.entity_id())) {
            if (j.kind == JobKind::craft_order && order_id.empty()) {
                order_id = j.quest.id;
                order_title = j.quest.title;
            }
            if (j.kind == JobKind::salvage_site && wreck_id.empty()) {
                wreck_id = j.quest.id;
                wreck_title = j.quest.title;
            }
        }
        client.accept_quest(order_id);
        run(server, client, 0.3);
        client.accept_quest(wreck_id);
        run(server, client, 0.5);
        CHECK(!gig_title.empty() && !order_title.empty() && !wreck_title.empty());
        CHECK(server.jobs_of(client.entity_id()).size() == 3);
        // One of the wreck's guards down.
        const int guards = gang_up(server);
        CHECK(guards >= 3);
        for (const uint32_t e : server.npcs()) {
            const auto info = server.npc_info(e);
            if (info && info->life == Life::alive && info->actor_kind == 3) {
                server.npc_melee(client.entity_id(), e, 1e6, DamageType::laser);
                break;
            }
        }
        run(server, client, 1.0);
        for (const Job& j : server.jobs_of(client.entity_id())) {
            if (j.kind == JobKind::salvage_site) {
                CHECK(j.step == 0 && int(j.progress) == 1);
                wreck_count = j.quest.steps[0].count;
            }
        }
        CHECK(wreck_count == guards);
        CHECK(active_jobs(client).size() == 3);
        // Off to a queued battle (the hub sees them leave).
        client.disconnect();
        run(server, client, 0.5);
    }
    // Saved with the character; the wreck's gang gone with their hunter.
    const std::string saved = store.get_extra(rec.id, "jobs");
    CHECK(saved.find(gig_title) != std::string::npos && saved.find(order_title) != std::string::npos);
    CHECK(parse_jobs(saved).size() == 3);
    {
        net::LoopbackLink idle_link{links, {9, 1}};
        GameClient idle(idle_link, world, ClientConfig{.server = server_ep, .name = "Idler"});
        run(server, idle, 31.0);  // (a gang whose leader fell lies 30 s, then goes)
        CHECK(gang_up(server) == 0);
        idle.disconnect();
        run(server, idle, 0.3);
    }
    // Back from the battle: every job in the journal again, as it was; the
    // wreck's guards still standing are back, the one down stays down.
    {
        net::LoopbackLink link{links, {3, 1}};
        GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Worker"});
        run(server, client, 1.0);
        CHECK(client.status() == GameClient::Status::connected);
        const std::vector<Job>& jobs = server.jobs_of(client.entity_id());
        CHECK(jobs.size() == 3);
        std::set<std::string> titles;
        for (const Job& j : jobs) titles.insert(j.quest.title);
        CHECK(titles == std::set<std::string>({gig_title, order_title, wreck_title}));
        for (const Job& j : jobs) {
            if (j.kind == JobKind::salvage_site) {
                CHECK(j.step == 0 && int(j.progress) == 1 && j.fallen_before == 1 && j.quest.steps[0].count == wreck_count);
            }
        }
        CHECK(gang_up(server) == wreck_count - 1);
        const auto shown = active_jobs(client);
        CHECK(shown.size() == 3);
        for (const net::QuestInfo& q : shown) {
            if (q.title == wreck_title) CHECK(q.count == 1 && q.needed == wreck_count && q.has_waypoint);
        }
        // Its guards dealt with: on to the salvage, as before.
        for (const uint32_t e : server.npcs()) {
            const auto info = server.npc_info(e);
            if (info && info->life == Life::alive && info->actor_kind == 3) {
                server.npc_melee(client.entity_id(), e, 1e6, DamageType::laser);
            }
        }
        run(server, client, 1.0);
        for (const Job& j : server.jobs_of(client.entity_id())) {
            if (j.kind == JobKind::salvage_site) CHECK(j.step == 1);
        }
        // Logged out and in again: still there (the wreck now at its salvage, no guards).
        client.disconnect();
        run(server, client, 0.5);
    }
    {
        net::LoopbackLink link{links, {4, 1}};
        GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Worker"});
        run(server, client, 1.0);
        CHECK(server.jobs_of(client.entity_id()).size() == 3);
        CHECK(gang_up(server) == 0);
        for (const Job& j : server.jobs_of(client.entity_id())) {
            if (j.kind == JobKind::salvage_site) CHECK(j.step == 1);
        }
        client.disconnect();
        run(server, client, 0.5);
    }
    // A restart (a new server over the same store), on another planet: they
    // wait there, saying where, with no waypoint, and nothing's spawned or failed.
    {
        net::LoopbackHub naboo_links;
        net::LoopbackLink naboo_srv{naboo_links, server_ep};
        ServerConfig naboo_config = config;
        naboo_config.planet = "Naboo";
        GameServer naboo(naboo_srv, world, naboo_config, &store);
        naboo.set_crafting(&crafting, {});
        naboo.set_quests(&no_quests, {}, terminals);
        net::LoopbackLink link{naboo_links, {2, 1}};
        GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Worker"});
        run(naboo, client, 2.0);
        CHECK(client.status() == GameClient::Status::connected);
        CHECK(naboo.jobs_of(client.entity_id()).size() == 3);
        CHECK(gang_up(naboo) == 0);
        const auto shown = active_jobs(client);
        CHECK(shown.size() == 3);
        for (const net::QuestInfo& q : shown) {
            CHECK(!q.has_waypoint && q.objects.empty() && !q.steps.empty() && q.steps.back().find(" (") != std::string::npos);
        }
        client.disconnect();
        run(naboo, client, 0.5);
    }
    CHECK(parse_jobs(store.get_extra(rec.id, "jobs")).size() == 3);
    // Back on Tatooine: played again.
    {
        net::LoopbackLink link{links, {5, 1}};
        GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Worker"});
        run(server, client, 1.0);
        CHECK(server.jobs_of(client.entity_id()).size() == 3);
        for (const net::QuestInfo& q : active_jobs(client)) {
            if (q.title == wreck_title) CHECK(q.has_waypoint && q.objects.size() == 1);
        }
        client.disconnect();
        run(server, client, 0.5);
    }

    // A player's bounty whose mark isn't about any more: failed, and said so
    // (nothing vanishes without a word); gone from what's saved.
    {
        const CharacterRecord hunter = store.create("Hunter", {0, 0, 0}, 0);
        store.save_professions(hunter.id, std::vector<ProfessionProgress>{{"bounty_hunter", professions.xp_for_level(50), 0}});
        Job mark;
        mark.kind = JobKind::pvp_mark;
        mark.profession = "bounty_hunter";
        mark.target_name = "Nobody";
        mark.planet = "tatooine";
        mark.quest.title = "Bounty: Nobody";
        QuestStep kill;
        kill.kind = QuestStepKind::kill;
        kill.text = "Defeat Nobody";
        kill.target = "Nobody";
        mark.quest.steps = {kill};
        store.set_extra(hunter.id, "jobs", format_jobs(std::vector<Job>{mark}));
        net::LoopbackLink link{links, {6, 1}};
        GameClient client(link, world, ClientConfig{.server = server_ep, .name = "Hunter"});
        run(server, client, 1.0);
        CHECK(client.status() == GameClient::Status::connected);
        CHECK(server.jobs_of(client.entity_id()).empty());
        CHECK(client.player_status().notice == "Mission failed: Bounty: Nobody (the mark is gone)");
        CHECK(active_jobs(client).empty());
        client.disconnect();
        run(server, client, 0.5);
        CHECK(parse_jobs(store.get_extra(hunter.id, "jobs")).empty());
    }
}

int main() {
    const auto root = repo_root();
    ProfessionBook professions;
    professions.load(root / "game" / "professions" / "professions.ini");
    SpecialistBook book;
    book.load(root / "game" / "professions" / "specialists.ini");
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    test_shipped_data(book, professions, catalog);
    test_rules(book, professions);
    test_wire();
    test_server(root, book, professions, catalog);
    test_craft_orders(root, book, professions, catalog);
    test_craft_order_making(root, book, professions, catalog);
    test_surveying(root, book, professions, catalog);
    test_faction_missions(book, professions, catalog);
    test_faction_missions_four_sides(book, professions, catalog);
    test_foraging(root, book, professions, catalog);
    test_salvaging(root, book, professions, catalog);
    test_wreck_in_city_battle(root, book, professions, catalog);
    test_jobs_kept(root, book, professions, catalog);
    test_weaponsmith(root, book, professions, catalog);
    test_armorsmith(root, book, professions, catalog);
    test_tailor(root, book, professions, catalog);
    test_trade_garb(root, professions, catalog);
    test_chef(root, book, professions, catalog);
    test_architect(root, book, professions, catalog);
    test_camp_shown(book, professions, catalog);
    test_bounties(book, professions, catalog);
    test_doctor_heals(book, professions, catalog);
    test_doctor_self_heal_xp(book, professions, catalog);
    test_doctor_cleanse_xp(book, professions, catalog);
    test_squad_leader_self_order_xp(book, professions, catalog);
    test_marked_for_death(book, professions, catalog);
    test_smuggler(book, professions, catalog);
    test_ranger(book, professions, catalog);
    test_hunt_name_kept(book, professions, catalog);
    test_task_channels(book, professions, catalog);
    test_merchant(book, professions, catalog);
    test_trade_xp(catalog);
    test_mount_training(book, professions, catalog);
    test_companion_sources(book);
    test_companion_marks(book, professions, catalog);
    test_companion_perks(book, professions, catalog);
    test_creature_carrier(book, professions, catalog);
    test_familiars(root, book, professions, catalog);
    test_handler_perks(book, professions, catalog);
    test_once_per_creature(book, professions, catalog);
    test_pvp_mark_once_a_day(book, professions, catalog);
    test_gigs(professions, catalog);
    test_gig_progress(professions, catalog, book);
    test_pilot(root, book, professions, catalog);
    test_bio_engineer(book, professions, catalog);
    test_creature_handler(book, professions, catalog);
    test_companion_ai(book, professions, catalog);
    test_auto_turret_spares_friends(book, professions);
    test_gadget_kills_are_tactician(professions);
    test_ability_and_wreck_kills(book, professions);
    test_droid_engineer(root, book, professions, catalog);
    test_droid_operations(book, professions, catalog);
    test_match(book, professions);
    test_match_doctor_xp(book, professions);
    test_match_heal_xp_report_285(book, professions);
    return swbfo::test::finish("specialist_test");
}
