// Professions: the shipped roster and its level curve, trainer perks and
// milestones under the cap (docs/PERKS.md), perks applied to a loadout, armor
// classes, and experience earned through a server (weapon kills, hits taken,
// quests) and saved with the character.

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <numbers>
#include <vector>

#include "swbfo/core/client.h"
#include "swbfo/core/combat.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/persistence.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/items.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/xp_help.h"
#include "swbfo/core/quest.h"
#include "swbfo/core/server.h"
#include "swbfo/core/specialist.h"
#include "swbfo/core/sqlite_store.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;
using swbfo::test::near;

namespace {

std::filesystem::path repo_root() {
    auto p = std::filesystem::current_path();
    while (!p.empty() && !std::filesystem::exists(p / "game" / "professions" / "professions.ini")) {
        auto parent = p.parent_path();
        if (parent == p) break;
        p = parent;
    }
    return p;
}

double stat_after(const Loadout& lo, Stat stat) {
    double add = 0, mult = 1;
    for (const Gear& g : lo.gear) {
        for (const StatModifier& m : g.modifiers) {
            if (m.stat == stat) {
                add += m.add;
                mult *= m.multiply;
            }
        }
    }
    return stat == Stat::run_speed ? mult : add;
}

void test_roster() {
    ProfessionBook book;
    book.load(repo_root() / "game" / "professions" / "professions.ini");
    CHECK(book.all().size() == 33);  // Image Designer is gone (an NPC one day), and Combat Medic (into Doctor); Tactician, Shipwright, Politician and the Force new
    CHECK(book.find("image_designer") == nullptr && book.find("combat_medic") == nullptr);
    const auto in_wave = [&](const char* wave) {
        return std::count_if(book.all().begin(), book.all().end(), [&](const ProfessionDef& d) { return d.wave == wave; });
    };
    CHECK(in_wave("7A") == 19);
    CHECK(in_wave("7B") == 9);
    CHECK(in_wave("7C") == 4);
    CHECK(in_wave("8") == 1);  // the Force (docs/JEDI.md, J4)
    int perks = 0, waiting = 0, triggered = 0;
    for (const ProfessionDef& def : book.all()) {
        CHECK(def.available);  // all of them are in play since Stage 12
        CHECK(!def.name.empty() && !def.description.empty());
        const bool combat = def.category == ProfessionCategory::weapon || def.category == ProfessionCategory::armor;
        // Every profession teaches perks, two at each tier (5, or 1 for a
        // licence, then 25/45/65/85): milestones are gone.
        if (combat) CHECK(def.chooses() && def.first_perk_level == 5 && def.pool == PerkPool::combat);
        CHECK(def.chooses());
        if (def.chooses()) {
            CHECK(def.perks.size() == 10);
            const auto tiers = def.perk_tiers();
            for (size_t i = 0; i < def.perks.size(); ++i) {
                const ProfessionPerkDef& perk = def.perks[i];
                CHECK(perk.level == tiers[i / 2] && perk.choice == (i % 2 == 0 ? 'A' : 'B'));
                CHECK(!perk.name.empty() && !perk.description.empty());
                if (!combat) {
                    // An advanced, gathering or crafting profession's: an
                    // ability, a flag, a modifier or a bonus.
                    CHECK(!perk.abilities.empty() || !perk.grants.empty() || !perk.perk.empty() ||
                          !perk.bonuses.empty());
                    continue;
                }
                // One that works changes something, always or on its trigger;
                // one that waits (for a new mechanic) changes nothing yet.
                if (perk.needs.empty()) {
                    CHECK(!perk.perk.empty() || perk.trigger.has_value() || !perk.abilities.empty());
                } else {
                    CHECK(perk.perk.empty() && !perk.trigger && perk.needs == "mechanic");
                }
                triggered += perk.trigger ? 1 : 0;
                ++perks;
                waiting += perk.needs.empty() ? 0 : 1;
            }
        }
    }
    CHECK(perks == 110);
    CHECK(triggered == 34);
    // The advanced trees so far, and their pools.
    const ProfessionDef* sl = book.find("squad_leader");
    const ProfessionDef* doc = book.find("doctor");
    const ProfessionDef* ent = book.find("entertainer");
    CHECK(sl && sl->chooses() && sl->first_perk_level == 1 && sl->pool == PerkPool::combat);
    CHECK(doc && doc->chooses() && doc->first_perk_level == 1 && doc->pool == PerkPool::combat);
    CHECK(ent && ent->chooses() && ent->first_perk_level == 1 && ent->pool == PerkPool::noncombat);
    CHECK(book.find("surveying") && book.find("surveying")->pool == PerkPool::noncombat);
    CHECK(book.find("merchant") && book.find("merchant")->pool == PerkPool::noncombat);
    CHECK(book.find("ranger") && book.find("ranger")->pool == PerkPool::combat);
    CHECK(waiting == 0);  // every combat perk works (the Force's last, Saber Throw, since docs/JEDI.md J5c)
    for (const auto& a : {"pistol", "carbine_burst", "scatter", "rifle_auto", "sniper", "heavy_launcher", "melee"}) {
        CHECK(book.for_archetype(a) != nullptr);
    }
    // Tacticals are the Tactician's (2026-12-05); medpacks and jump packs no one's.
    for (const auto& a : {"grenade", "placed", "utility", "gadget"}) {
        CHECK(book.for_archetype(a) && book.for_archetype(a)->id == "tactician");
    }
    CHECK(book.for_archetype("medpack") == nullptr && book.for_archetype("jump_pack") == nullptr);
    CHECK(book.for_archetype("pistol") && book.for_archetype("pistol")->id == "pistols");
    CHECK(book.for_armor("none") && book.for_armor("none")->id == "unarmored");
    CHECK(book.for_armor("heavy") && book.for_armor("heavy")->id == "heavy_armor");

    // The curve (docs/XP_BALANCE.md, Part 3): 500 + 16 L^2 + 2^((L - 18) / 4)
    // from L to L+1, each step rounded; 13,140,597 to 100, level 93 half of it.
    CHECK(book.xp_for_level(1) == 0);
    CHECK(book.xp_for_level(2) == 516);   // (500 + 16 + 0.05)
    CHECK(book.xp_to_next(10) == 2100);
    CHECK(book.xp_for_level(10) == 9060);
    CHECK(book.xp_for_level(50) == 672652);
    CHECK(book.xp_to_next(99) == 1404290);
    CHECK(book.xp_for_level(100) == 13140597);
    CHECK(book.xp_for_level(93) * 2 > book.xp_for_level(100) && book.xp_for_level(92) * 2 < book.xp_for_level(100));
    CHECK(book.level_for(0) == 1);
    CHECK(book.level_for(515) == 1);
    CHECK(book.level_for(516) == 2);
    CHECK(book.level_for(13140596) == 99);
    CHECK(book.level_for(13140597) == 100);
    CHECK(book.level_for(100'000'000) == 100);
    CHECK(book.xp_to_next(100) == 0);
    CHECK(book.curve().square == 16 && book.curve().doubles_every == 4);
    // The data's curve is the one schema 12 maps to.
    for (int l = 1; l <= profession_max_level; ++l) {
        CHECK(book.xp_for_level(l) == xp_curve_2026_12.total(l));
    }
    // Saved experience mapped level for level (schema 12): the old curve's
    // level 30 and a half is the new curve's level 30 and a half; level 100
    // exactly is 100 exactly; past it, the excess grows with the totals.
    CHECK(xp_curve_2026_11.total(100) == 661320 && xp_curve_2026_11.step(2) == 920);
    CHECK(map_xp_level_for_level(0, xp_curve_2026_11, xp_curve_2026_12) == 0);
    for (int l : {1, 2, 10, 30, 65, 99}) {
        const int64_t start = xp_curve_2026_11.total(l);
        const int64_t half = start + xp_curve_2026_11.step(l) / 2;
        CHECK(map_xp_level_for_level(start, xp_curve_2026_11, xp_curve_2026_12) == xp_curve_2026_12.total(l));
        const int64_t mapped = map_xp_level_for_level(half, xp_curve_2026_11, xp_curve_2026_12);
        CHECK(book.level_for(mapped) == l);
        CHECK(std::abs(double(mapped - xp_curve_2026_12.total(l)) / double(xp_curve_2026_12.step(l)) - 0.5) < 0.01);
        CHECK(book.level_for(map_xp_level_for_level(start - 1, xp_curve_2026_11, xp_curve_2026_12)) == std::max(1, l - 1));
    }
    // u: a level-appropriate planet kill, its level at most 90.
    CHECK(level_unit_xp(1) == 47 && level_unit_xp(50) == 576);
    CHECK(level_unit_xp(95) == level_unit_xp(90) && level_unit_xp(0) == level_unit_xp(1));
    // The level gap: full to 5 above, 90% at 6, 50% at 10, the floor at 14 and
    // past; a level over 90 counts as 90; no content level, always full.
    CHECK(level_gap_xp(1000, 25, 20) == 1000 && level_gap_xp(1000, 26, 20) == 900);
    CHECK(level_gap_xp(1000, 30, 20) == 500 && level_gap_xp(1000, 34, 20) == 100 && level_gap_xp(1000, 60, 20) == 100);
    CHECK(level_gap_xp(1000, 99, 85) == 1000 && level_gap_xp(1000, 100, 80) == 500);
    CHECK(level_gap_xp(1000, 100, 0) == 1000 && level_gap_xp(5, 60, 1) == 1 && level_gap_xp(1000, 1, 50) == 1000);
    CHECK(level_gap_share(30, 20) == 0.5 && level_gap_share(60, 20) == 0.1 && level_gap_share(25, 20) == 1.0);
    CHECK(map_xp_level_for_level(661320, xp_curve_2026_11, xp_curve_2026_12) == 13140597);
    CHECK(map_xp_level_for_level(661320 * 2, xp_curve_2026_11, xp_curve_2026_12) == 13140597 * 2);
    // How experience works (/help xp, the wiki): the rules' numbers, read
    // from the rules.
    const LevelGapShape gap = level_gap_shape();
    CHECK(gap.full_until == 5 && std::abs(gap.step - 0.1) < 1e-9);
    CHECK(std::abs(gap.floor - 0.1) < 1e-9 && gap.floor_from == 14);
    CHECK(repeat_share() == 0.1);
    const std::vector<XpHelpLine> help = experience_help(&book);
    CHECK(help.size() == 11 && help.front().topic == "levels");
    CHECK(help.front().text.find("13,140,597") != std::string::npos);
    CHECK(experience_help(nullptr).size() == 10);
    for (const XpHelpLine& line : help) {
        CHECK(!line.text.empty() && line.text.find('{') == std::string::npos);
        if (line.topic == "gap") CHECK(line.text.find("up to 5 levels below it, then 10% less") != std::string::npos);
        if (line.topic == "armor") CHECK(line.text.find("6 experience a point") != std::string::npos);
        // (Experimentation Focus pays by the materials: the owner, 2027-01-01.)
        if (line.topic == "craft") CHECK(line.text.find("25% more a Mk") != std::string::npos);
    }

}

// Trainers: perks to choose, milestones in order, ten in all, giving up free
// and learning again free (docs/PERKS.md).
void test_training() {
    ProfessionBook book;
    book.load(repo_root() / "game" / "professions" / "professions.ini");
    std::vector<ProfessionProgress> me{{"rifles", book.xp_for_level(30)}, {"pistols", book.xp_for_level(4)}};

    // A perk needs its level, and credits.
    CHECK(!learn_perk(book, me, "pistols_quick_draw", 10'000).ok);       // Pistols 4: not yet
    CHECK(!learn_perk(book, me, "rifles_long_barrel", 100).ok);          // 500 Cr
    CHECK(!learn_perk(book, me, "nothing", 10'000).ok);
    TrainResult r = learn_perk(book, me, "rifles_long_barrel", 1000);
    CHECK(r.ok && r.cost == perk_cost(5) && r.cost == 500);
    CHECK(!learn_perk(book, me, "rifles_long_barrel", 1000).ok);         // known already
    // A or B: the other at its level must be given up first.
    CHECK(!learn_perk(book, me, "rifles_high_velocity", 1000).ok);
    r = forget(book, me, "rifles_long_barrel");
    CHECK(r.ok && r.cost == 0);
    CHECK(learn_perk(book, me, "rifles_high_velocity", 1000).ok);
    CHECK(forget(book, me, "rifles_high_velocity").ok);
    // Paid for once: free again.
    r = learn_perk(book, me, "rifles_long_barrel", 0);
    CHECK(r.ok && r.cost == 0);
    CHECK(!forget(book, me, "rifles_high_velocity").ok);  // not known
    CHECK(learn_perk(book, me, "rifles_braced", 10'000).ok);  // level 25, waits for triggers: learnable all the same
    CHECK(!learn_perk(book, me, "rifles_spotter", 10'000).ok);  // level 45
    CHECK(perks_learned(book, me, PerkPool::combat) == 2);

    // A licence: the level-1 perk, free; fighting needs none.
    me.push_back({"droid_operations", book.xp_for_level(60)});
    CHECK(!licensed(book, me, "droid_operations"));
    CHECK(licensed(book, me, "rifles") && licensed(book, me, "heavy_armor"));
    CHECK(learn_perk(book, me, "do_perk_overcharge", 10'000).ok);  // learnable, but no licence yet
    CHECK(!licensed(book, me, "droid_operations"));
    r = learn_perk(book, me, "do_perk_repair", 0);
    CHECK(r.ok && r.cost == 0);
    CHECK(licensed(book, me, "droid_operations"));
    CHECK(learn_perk(book, me, "do_perk_frame", 2500).ok);
    CHECK(!learn_perk(book, me, "do_perk_sensor", 10'000).ok);  // Droid Operations 60: not 65
    CHECK(!forget(book, me, "droid_operations").ok);            // a perk is given up by name
    CHECK(perks_learned(book, me, PerkPool::combat) == 5);

    // Ten at most in a pool: Rifles, Droid Operations and Pilot all fight.
    me.push_back({"pilot", book.xp_for_level(100)});
    for (const char* perk : {"pl_perk_hotshot", "pl_perk_evasive", "pl_perk_reactor", "pl_perk_flare", "pl_perk_ace"}) {
        CHECK(learn_perk(book, me, perk, 100'000).ok);
    }
    CHECK(perks_learned(book, me, PerkPool::combat) == 10);
    r = learn_perk(book, me, "rifles_spotter", 100'000);
    CHECK(!r.ok);
    me[0].xp = book.xp_for_level(100);
    r = learn_perk(book, me, "rifles_spotter", 100'000);
    CHECK(!r.ok && r.message.find("give one up") != std::string::npos);
    CHECK(!learn_perk(book, me, "do_perk_reboot", 100'000).ok);  // (60 still)
    // ...but the non-combat ten are their own: an Entertainer's licence still fits.
    me.push_back({"entertainer", book.xp_for_level(30)});
    CHECK(!licensed(book, me, "entertainer"));
    r = learn_perk(book, me, "ent_perk_dancer", 0);
    CHECK(r.ok && r.cost == 0);  // a level-1 perk is free
    CHECK(licensed(book, me, "entertainer") && has_grant(book, me, "entertainer", "dancer"));
    CHECK(!has_grant(book, me, "entertainer", "musician"));
    CHECK(perks_learned(book, me, PerkPool::noncombat) == 1 && perks_learned(book, me, PerkPool::combat) == 10);
    CHECK(forget(book, me, "pl_perk_ace").ok);  // (a perk is given up by name)
    CHECK(learn_perk(book, me, "rifles_spotter", 100'000).ok);
    CHECK(perks_learned(book, me, PerkPool::combat) == 10);
    // Giving up the licence perk takes the licence.
    CHECK(forget(book, me, "do_perk_repair").ok);
    CHECK(!licensed(book, me, "droid_operations") && !forget(book, me, "do_perk_repair").ok);

    // Gathering and crafting teach perks from level 1: either level-1 perk is
    // the licence, and their Bonus lines add up by name.
    {
        const ProfessionDef* survey = book.find("surveying");
        const ProfessionDef* smith = book.find("weaponsmith");
        CHECK(survey && survey->chooses() && survey->first_perk_level == 1 && survey->pool == PerkPool::noncombat);
        CHECK(smith && smith->chooses() && smith->first_perk_level == 1 && smith->pool == PerkPool::noncombat);
        std::vector<ProfessionProgress> gatherer{{"surveying", book.xp_for_level(90)}};
        CHECK(!licensed(book, gatherer, "surveying"));
        CHECK(learn_perk(book, gatherer, "survey_rich_veins", 100'000).ok);  // learnable, but no licence
        CHECK(!licensed(book, gatherer, "surveying"));
        const TrainResult lic = learn_perk(book, gatherer, "survey_prospectors_scanner", 0);
        CHECK(lic.ok && lic.cost == 0 && licensed(book, gatherer, "surveying"));
        CHECK(learn_perk(book, gatherer, "survey_twin_seams", 100'000).ok);
        CHECK(std::abs(perk_bonus(book, gatherer, "surveying", "yield") - 0.15) < 1e-9);
        CHECK(std::abs(perk_bonus(book, gatherer, "surveying", "double_haul") - 0.15) < 1e-9);
        CHECK(has_grant(book, gatherer, "surveying", "rich_veins"));
        CHECK(perk_bonus(book, gatherer, "foraging", "yield") == 0.0);
        CHECK(perks_learned(book, gatherer, PerkPool::noncombat) == 3 && perks_learned(book, gatherer, PerkPool::combat) == 0);
        const std::vector<std::string> ids{"wsmith_weapon_experimentation", "asmith_armor_experimentation"};
        CHECK(std::abs(perk_bonus(book, std::span<const std::string>(ids), "grade") - 0.3) < 1e-9);
        // Doctor's first tier is its licence too.
        const ProfessionDef* doc = book.find("doctor");
        CHECK(doc && doc->first_perk_level == 1);
        std::vector<ProfessionProgress> medic{{"doctor", book.xp_for_level(10)}};
        CHECK(!licensed(book, medic, "doctor"));
        CHECK(learn_perk(book, medic, "doc_perk_field_dressing", 0).ok && licensed(book, medic, "doctor"));
    }
    // An advanced profession of perks: a level-1 perk is its licence (Squad
    // Leader, Doctor); its later tiers wait for the level.
    std::vector<ProfessionProgress> sl{{"squad_leader", book.xp_for_level(30)}, {"doctor", 0}};
    CHECK(!licensed(book, sl, "squad_leader") && !licensed(book, sl, "doctor"));
    CHECK(!learn_perk(book, sl, "doc_perk_cleanse", 10'000).ok);  // Doctor 1: not yet 25
    CHECK(learn_perk(book, sl, "sl_perk_steady_rally", 0).ok);
    CHECK(licensed(book, sl, "squad_leader"));
    CHECK(!learn_perk(book, sl, "sl_perk_rally", 0).ok);  // the other kind of rally
    CHECK(learn_perk(book, sl, "sl_perk_shields_up", 500).ok);
}

void test_perks() {
    ProfessionBook book;
    book.load(repo_root() / "game" / "professions" / "professions.ini");
    Loadout lo;
    WeaponDef pistol;
    pistol.archetype = "pistol";
    pistol.yaw_spread = 1.0;
    pistol.reload_time = 2.0;
    WeaponDef rifle;
    rifle.archetype = "rifle_auto";
    rifle.yaw_spread = 1.0;
    lo.weapons = {rifle, pistol, std::nullopt};
    lo.armor_class = "light";
    const auto known = [](const char* id, int64_t xp, std::vector<std::string> perks) {
        ProfessionProgress p{id, xp};
        p.perks = std::move(perks);
        return p;
    };
    // Pistols 25 with Quick Draw and Snap Shot (which waits for triggers),
    // Light Armor 5 with Insulated Weave, Heavy Armor's Blast Padding (not
    // worn: nothing from it), and no slots: what's learned is what applies.
    const double swap = pistol.swap_time;
    const std::vector<ProfessionProgress> progress{
        known("pistols", book.xp_for_level(25), {"pistols_quick_draw", "pistols_snap_shot"}),
        known("light_armor", book.xp_for_level(5), {"light_insulated_weave"}),
        known("heavy_armor", book.xp_for_level(100), {"heavy_blast_padding"})};
    apply_profession_perks(lo, book, progress);
    CHECK(near(lo.weapons[1]->swap_time, swap * 0.6));
    CHECK(near(lo.weapons[1]->yaw_spread, 1.0));        // no ranks, and Snap Shot does nothing yet
    CHECK(near(lo.weapons[1]->reload_time, 2.0));       // no certification
    CHECK(near(lo.weapons[0]->swap_time, swap));        // the rifle isn't a pistol
    CHECK(lo.gear.size() == 1 && lo.gear[0].slot == "specialization");
    CHECK(near(stat_after(lo, Stat::mitigation_electro), 0.05));
    CHECK(near(stat_after(lo, Stat::mitigation_explosive), 0.0));
    // A perk for some of its profession's weapons: Tight Choke tightens
    // scatter guns, not burst carbines.
    {
        Loadout guns;
        WeaponDef scatter;
        scatter.archetype = "scatter";
        scatter.yaw_spread = 1.0;
        WeaponDef burst;
        burst.archetype = "carbine_burst";
        burst.yaw_spread = 1.0;
        guns.weapons = {scatter, burst, std::nullopt};
        const std::vector<ProfessionProgress> carbines{known("carbines", book.xp_for_level(5), {"carbines_tight_choke"})};
        apply_profession_perks(guns, book, carbines);
        CHECK(near(guns.weapons[0]->yaw_spread, 0.85) && near(guns.weapons[1]->yaw_spread, 1.0));
    }
    // Nothing learned, nothing applied; a level lost (it can't be, but a
    // perk above the level) doesn't apply.
    Loadout plain;
    apply_profession_perks(plain, book, {});
    CHECK(plain.gear.empty());
    Loadout under;
    under.armor_class = "light";
    const std::vector<ProfessionProgress> low{known("light_armor", book.xp_for_level(4), {"light_insulated_weave"})};
    apply_profession_perks(under, book, low);
    CHECK(under.gear.empty());

    // Routed experience: the weapon's and the armor's, slotted or not.
    CHECK((routed_professions(book, lo) == std::vector<std::string>{"rifles", "light_armor"}));
    // The combat level: the average of the two, halves rounded up.
    std::vector<ProfessionProgress> levels{{"rifles", book.xp_for_level(12)}, {"light_armor", book.xp_for_level(30)}};
    CHECK(combat_level(book, lo, levels) == 21);
    levels = {{"rifles", book.xp_for_level(12)}, {"light_armor", book.xp_for_level(31)}};
    CHECK(combat_level(book, lo, levels) == 22);
    levels = {{"rifles", book.xp_for_level(12)}};
    CHECK(combat_level(book, lo, levels) == 7);  // (12 + 1) / 2, up
    CHECK(combat_level(book, lo, {}) == 1);

    // The open world's damage by the level difference: 5% a level, never under 10%.
    CHECK(level_damage_factor(20, 20) == 1.0);
    CHECK(std::abs(level_damage_factor(25, 20) - 1.25) < 1e-9);
    CHECK(std::abs(level_damage_factor(20, 25) - 0.75) < 1e-9);
    CHECK(std::abs(level_damage_factor(1, 100) - level_damage_floor) < 1e-9);
    CHECK(std::abs(level_damage_factor(100, 1) - 5.95) < 1e-9);

    // The combat level against NPCs (docs/OPEN_WORLD_SCALING.md): x1 to level
    // 10, then the world's growth over gear's: x2.43 at 90, x2.53 at 100.
    CHECK(combat_level_bonus(1) == 1.0 && combat_level_bonus(10) == 1.0);
    CHECK(std::abs(world_growth(90) - 4.2) < 1e-9 && std::abs(gear_growth(90) - 1.9 / 1.1) < 1e-9);
    CHECK(std::abs(combat_level_bonus(30) - 1.8 / (1.3 / 1.1)) < 1e-9);
    CHECK(std::abs(combat_level_bonus(90) - 2.43) < 0.01);
    CHECK(std::abs(combat_level_bonus(100) - 2.53) < 0.01);
    for (int l = 10; l < 100; ++l) CHECK(combat_level_bonus(l + 1) > combat_level_bonus(l));

    // A marked item asks for its own profession's level: a rifle Rifles', light
    // armor Light Armor's; a Deflector Shield the character's highest.
    {
        ItemDef rifle_item;
        rifle_item.kind = ItemKind::weapon;
        rifle_item.archetype = WeaponArchetype::rifle_auto;
        ItemDef light_item;
        light_item.kind = ItemKind::armor;
        light_item.armor_class = "light";
        ItemDef shield_item;
        shield_item.kind = ItemKind::deflector_shield;
        const std::vector<ProfessionProgress> mine{{"rifles", book.xp_for_level(42)},
                                                   {"light_armor", book.xp_for_level(9)},
                                                   {"pistols", book.xp_for_level(61)}};
        CHECK(mark_profession(book, rifle_item) && mark_profession(book, rifle_item)->id == "rifles");
        CHECK(mark_profession(book, shield_item) == nullptr);
        CHECK(level_for_item(book, rifle_item, mine) == 42 && level_for_item(book, shield_item, mine) == 61);
        CHECK(can_use_mark(book, rifle_item, 4, mine) && !can_use_mark(book, rifle_item, 5, mine));
        CHECK(can_use_mark(book, light_item, 0, mine) && !can_use_mark(book, light_item, 1, mine));
        CHECK(can_use_mark(book, shield_item, 6, mine) && !can_use_mark(book, shield_item, 7, mine));
        CHECK(can_use_mark(book, shield_item, 0, {}) && !can_use_mark(book, shield_item, 1, {}));
        // A ship part asks for Pilot's (docs/SHIPS.md, Part 2).
        ItemDef part_item;
        part_item.kind = ItemKind::ship_part;
        CHECK(mark_profession(book, part_item) && mark_profession(book, part_item)->id == "pilot");
        const std::vector<ProfessionProgress> pilot{{"pilot", book.xp_for_level(25)}, {"rifles", book.xp_for_level(80)}};
        CHECK(can_use_mark(book, part_item, 2, pilot) && !can_use_mark(book, part_item, 3, pilot));
    }

    // Armor classes: the most pieces, the heavier on a tie.
    CHECK(loadout_armor_class(std::vector<std::string>{}) == "none");
    CHECK(loadout_armor_class(std::vector<std::string>{"light", "medium"}) == "medium");
    CHECK(loadout_armor_class(std::vector<std::string>{"light", "light", "heavy"}) == "light");
    CHECK(loadout_armor_class(std::vector<std::string>{"medium", "heavy", "heavy", "light"}) == "heavy");
    // Hits' experience, shared by the pieces worn (docs/notes.md): two light
    // and three clothing, two fifths to Light Armor and three to Unarmored.
    {
        Loadout mixed;
        mixed.armor_class = "none";
        mixed.armor_pieces = {"light", "none", "light", "none", "none"};
        const auto shares = armor_xp_shares(book, mixed);
        CHECK(shares.size() == 2);
        for (const auto& [id, share] : shares) {
            CHECK((id == "light_armor" && std::abs(share - 0.4) < 1e-9) ||
                  (id == "unarmored" && std::abs(share - 0.6) < 1e-9));
        }
        Loadout bare;
        bare.armor_class = "none";
        CHECK(armor_xp_shares(book, bare).size() == 1 && armor_xp_shares(book, bare)[0].first == "unarmored");
        CHECK(armor_xp_shares(book, Loadout{}).empty());  // Battlefront's own soldier
    }

    // The catalog's armor says its class; a loadout of it is that class.
    ItemCatalog catalog;
    catalog.load(repo_root() / "game" / "items" / "swg_catalog.ini");
    for (const ItemDef& def : catalog.all()) {
        if (def.kind == ItemKind::armor) {
            CHECK(!def.armor_class.empty());
        }
    }
    CHECK(catalog.find("armor_ubese_shirt") && catalog.find("armor_ubese_shirt")->armor_class == "light");
    CHECK(catalog.find("armor_composite_chest") && catalog.find("armor_composite_chest")->armor_class == "heavy");
    std::vector<ItemInstance> inventory{{1, 7, "armor_ubese_shirt"}, {2, 7, "armor_ubese_boots"},
                                        {3, 7, "armor_padded_chest"}, {4, 7, "wp_pistol_dh17"}};
    CharacterLoadout cl;
    cl.sidearm_id = 4;
    cl.gear_ids = {{"chest", 1}, {"boots", 2}};
    const Loadout built = catalog.build_loadout(cl, inventory, Species::human);
    CHECK(built.armor_class == "light");
    CHECK(built.weapons[1] && built.weapons[1]->archetype == "pistol");
    CHECK(catalog.build_loadout(CharacterLoadout{}, inventory, Species::human).armor_class == "none");
}

// Triggered perks (docs/PERKS.md, Triggers) in the shared simulation: what a
// loadout carries, stances, a roll and an overheat starting timers, and
// active perks' statistics; and on the wire.
void test_triggers() {
    ProfessionBook book;
    book.load(repo_root() / "game" / "professions" / "professions.ini");
    const auto known = [](const char* id, int64_t xp, std::vector<std::string> perks) {
        ProfessionProgress p{id, xp};
        p.perks = std::move(perks);
        return p;
    };
    const int64_t master = book.xp_for_level(100);
    WeaponDef rifle;
    rifle.archetype = "rifle_auto";
    rifle.yaw_spread = rifle.pitch_spread = 1.0;
    rifle.spread_per_shot = 0.5;
    rifle.heat_per_shot = 0.1;
    rifle.rounds_per_clip = 0;
    WeaponDef pistol;
    pistol.archetype = "pistol";
    pistol.shot_delay = 0.3;
    pistol.yaw_spread = pistol.pitch_spread = 0.5;
    Loadout lo;
    lo.weapons = {rifle, pistol, std::nullopt};
    lo.armor_class = "light";
    const std::vector<ProfessionProgress> progress{
        known("rifles", master, {"rifles_braced", "rifles_rhythm", "rifles_overwatch", "rifles_one_shot"}),
        known("pistols", master, {"pistols_snap_shot", "pistols_fan_the_hammer", "pistols_execution", "pistols_deadeye"}),
        known("light_armor", master, {"light_pathfinder"}),
        known("heavy_armor", master, {"heavy_anchor"}),      // not worn
        known("carbines", master, {"carbines_overclock"})};  // none carried
    apply_profession_perks(lo, book, progress);
    const auto index = [&](std::string_view id) -> int {
        for (size_t i = 0; i < lo.triggered.size(); ++i) {
            if (lo.triggered[i].id == id) return int(i);
        }
        return -1;
    };
    // One Shot is a sniper's (an automatic rifle is carried); Anchor heavy
    // armor's; Overclock a carbine's.
    CHECK(lo.triggered.size() == 8);
    CHECK(index("rifles_one_shot") < 0 && index("heavy_anchor") < 0 && index("carbines_overclock") < 0);
    const int braced = index("rifles_braced"), overwatch = index("rifles_overwatch"), snap = index("pistols_snap_shot");
    const int fan = index("pistols_fan_the_hammer"), pathfinder = index("light_pathfinder");
    CHECK(braced >= 0 && overwatch >= 0 && snap >= 0 && fan >= 0 && pathfinder >= 0);
    CHECK(lo.triggered[size_t(braced)].slots == 1 && lo.triggered[size_t(snap)].slots == 2);
    CHECK(lo.triggered[size_t(pathfinder)].slots == 0);  // armor: every weapon
    // Triggered perks' modifiers aren't always on: nothing in the gear for Pathfinder.
    CHECK(stats_for(lo).move.run_speed == CharacterStats{}.move.run_speed);

    // Stances: Braced crouched (the rifle only), Overwatch after 2 s crouched
    // and still, Snap Shot after a second's pause.
    MoveState st;
    CHECK(near(perk_handling(lo, st, 0).spread, 1.0));
    st.crouched = true;
    CHECK(near(perk_handling(lo, st, 0).spread, 0.78) && near(perk_handling(lo, st, 1).spread, 1.0));
    CHECK(near(perk_handling(lo, st, 0).heat, 1.0));
    st.still = 2.5f;
    CHECK(near(perk_handling(lo, st, 0).heat, 0.7) && near(perk_handling(lo, st, 0).bloom, 0.0));
    st = {};
    CHECK(near(perk_handling(lo, st, 1).spread, 1.0));
    st.combat.idle = 1.5f;
    CHECK(near(perk_handling(lo, st, 1).spread, 0.0));

    Heightfield ground{101, 2.0, -100, -100, std::vector<float>(101 * 101, 0.0f)};
    World world{ground};
    const CharacterStats base;
    uint32_t seq = 0;
    const auto tick = [&](MoveState& s, MoveInput in) {
        in.sequence = ++seq;
        return simulate_character(s, in, true, world, lo, base, 1.0 / 30.0);
    };
    // Crouched and still: the simulation counts it.
    MoveState sim;
    reset_loadout(sim, lo, base);
    MoveInput crouch;
    crouch.buttons = MoveInput::crouch;
    tick(sim, crouch);
    for (int i = 0; i < 70; ++i) tick(sim, MoveInput{});
    CHECK(sim.crouched && sim.still > 2.0f && perk_active(lo, sim, size_t(overwatch)));
    // A paused pistol fires its first shot true; the next has its spread again.
    reset_loadout(sim, lo, base);
    MoveInput fire;
    fire.buttons = MoveInput::fire;
    fire.weapon = 1;
    MoveInput hold_pistol;
    hold_pistol.weapon = 1;
    for (int i = 0; i < 45; ++i) tick(sim, hold_pistol);
    CHECK(sim.combat.weapon == 1 && sim.combat.idle >= 1.0f);
    const auto first = tick(sim, fire);
    CHECK(first.has_value() && first->directions.size() == 1);
    CHECK(first && near(first->directions[0].x, aim_direction(0, 0).x, 1e-9) &&
          near(first->directions[0].y, aim_direction(0, 0).y, 1e-9));
    CHECK(sim.combat.idle == 0.0f && !perk_active(lo, sim, size_t(snap)));

    // A roll starts Fan the Hammer and Pathfinder: faster shots, faster feet.
    reset_loadout(sim, lo, base);
    MoveInput run;
    run.forward = 127;
    for (int i = 0; i < 20; ++i) tick(sim, run);
    MoveInput roll = run;
    roll.buttons = MoveInput::crouch;
    tick(sim, roll);
    CHECK(sim.rolling());
    CHECK(sim.perk_time[size_t(fan)] > 3.5f && sim.perk_time[size_t(pathfinder)] > 2.5f);
    CHECK(near(perk_handling(lo, sim, 1).speed, 0.77) && near(perk_handling(lo, sim, 0).speed, 1.0));
    CHECK(near(perk_stats(base, lo, sim).move.run_speed, base.move.run_speed * 1.2));
    for (int i = 0; i < 120; ++i) tick(sim, MoveInput{});
    CHECK(!perk_active(lo, sim, size_t(fan)) && near(perk_stats(base, lo, sim).move.run_speed, base.move.run_speed));

    // Overclock: an overheat vents at once, then not again for 20 s.
    {
        WeaponDef carbine;
        carbine.archetype = "carbine_burst";
        carbine.rounds_per_clip = 0;
        carbine.heat_per_shot = 0.6;
        carbine.heat_recover_rate = 0;
        carbine.heat_threshold = 0.2;
        carbine.shot_delay = 0.1;
        Loadout hot;
        hot.weapons = {carbine, std::nullopt, std::nullopt};
        apply_profession_perks(hot, book, std::vector<ProfessionProgress>{known("carbines", master, {"carbines_overclock"})});
        CHECK(hot.triggered.size() == 1 && hot.triggered[0].timer_is_cooldown());
        MoveState h;
        reset_loadout(h, hot, base);
        MoveInput shoot;
        shoot.buttons = MoveInput::fire;
        for (int i = 0; i < 9; ++i) {
            shoot.sequence = ++seq;
            simulate_weapons(h, shoot, hot, 1.0 / 30.0);
        }
        CHECK(!h.combat.weapons[0].overheated && h.perk_time[0] > 19.0f);  // vented on the second shot
        for (int i = 0; i < 9; ++i) {
            shoot.sequence = ++seq;
            simulate_weapons(h, shoot, hot, 1.0 / 30.0);
        }
        CHECK(h.combat.weapons[0].overheated);  // cooling down: no vent
    }

    // On the wire: the timers with the character's state, the perks with its loadouts.
    {
        net::Snapshot snap_msg;
        net::EntityState self{7, sim};
        self.state.perk_time[2] = 1.25f;
        self.state.still = 0.5f;
        self.state.combat.idle = 3.0f;
        snap_msg.entities.push_back(self);
        const auto decoded = std::get<net::Snapshot>(net::decode(net::encode(snap_msg)));
        CHECK(decoded.entities.size() == 1 && decoded.entities[0].state == self.state);
        net::InventorySync sync;
        sync.resolved_loadouts = {lo};
        const auto inv = std::get<net::InventorySync>(net::decode(net::encode(sync)));
        CHECK(inv.resolved_loadouts.size() == 1 && inv.resolved_loadouts[0].triggered.size() == lo.triggered.size());
        if (inv.resolved_loadouts.size() == 1 && inv.resolved_loadouts[0].triggered.size() == lo.triggered.size()) {
            for (size_t i = 0; i < lo.triggered.size(); ++i) {
                const TriggeredPerk& a = lo.triggered[i];
                const TriggeredPerk& b = inv.resolved_loadouts[0].triggered[i];
                CHECK(a.id == b.id && a.trigger == b.trigger && a.slots == b.slots && a.weapons == b.weapons &&
                      near(a.duration, b.duration, 1e-6) && a.stats.size() == b.stats.size());
            }
        }
    }
}

// Triggered perks on a server: a while unhurt (held), a shield broken, a
// killing blow, and kills in a chain with a carbine.
void test_server_triggers() {
    const auto root = repo_root();
    const auto db_path = std::filesystem::temp_directory_path() / "swbfo_perk_trigger_test.sqlite";
    std::filesystem::remove(db_path);
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    ProfessionBook book;
    book.load(root / "game" / "professions" / "professions.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    SqliteCharacterStore store(db_path);
    // A veteran: unarmored (the starter clothes) with Untouchable and Ghost
    // Step, a carbine with Chain Breach, and Second Chance (medium armor's:
    // not worn, so it won't save them).
    const CharacterRecord vet = store.create("Veteran", {0, 0, 0}, 0);
    ensure_starter_kit(store, vet.id);
    const int64_t master = book.xp_for_level(100);
    const std::vector<ProfessionProgress> levels{{"unarmored", master}, {"carbines", master}, {"medium_armor", master}};
    store.save_professions(vet.id, levels);
    store.set_extra(vet.id, "perks:unarmored", "unarmored_untouchable,unarmored_ghost_step");
    store.set_extra(vet.id, "perks:carbines", "carbines_chain_breach");
    store.set_extra(vet.id, "perks:medium_armor", "medium_second_chance");
    const ItemInstance carbine = store.grant_item({0, vet.id, "wp_carbine_dh17", ItemGrade::standard, "", "{}"});
    std::vector<CharacterLoadout> los = store.list_loadouts(vet.id);
    CHECK(!los.empty());
    if (los.empty()) return;
    los[0].primary_id = carbine.id;
    store.save_loadout(vet.id, los[0]);

    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1}, client_ep{2, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink cli_link{links, client_ep};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &book;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config, &store);
    server.set_looks({"object/mobile/shared_womp_rat.iff"});
    GameServer::NpcCombatSpec frail;
    frail.actor_kind = 2;
    frail.passive = true;
    frail.max_health = 1;
    const uint32_t rat = server.add_combat_npc("Womp Rat", {30, 0, 30}, 0, 0, frail);
    GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Veteran"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            client.update(now);
        }
    };
    run(0.6);
    CHECK(client.status() == GameClient::Status::connected);
    const uint32_t me = client.entity_id();
    const auto& lo = client.custom_loadouts();
    CHECK(!lo.empty() && lo[0].triggered.size() == 3);  // Second Chance isn't this armor's
    const auto index = [&](std::string_view id) -> int {
        if (lo.empty()) return -1;
        for (size_t i = 0; i < lo[0].triggered.size(); ++i) {
            if (lo[0].triggered[i].id == id) return int(i);
        }
        return -1;
    };
    const int untouchable = index("unarmored_untouchable"), ghost = index("unarmored_ghost_step");
    const int chain = index("carbines_chain_breach");
    CHECK(untouchable >= 0 && ghost >= 0 && chain >= 0);
    if (untouchable < 0 || ghost < 0 || chain < 0) return;
    const auto timer = [&](int i) {
        const MoveState* s = server.state_of(me);
        return s ? s->perk_time[size_t(i)] : -1.0f;
    };

    // Untouchable: four seconds unhurt, and it holds (on the client too) until a hit.
    run(4.5);
    CHECK(timer(untouchable) > 0);
    CHECK(client.predicted().perk_time[size_t(untouchable)] > 0);
    const double shield = server.shield_of(me);
    CHECK(shield > 0);
    server.npc_melee(rat, me, 10, DamageType::laser);
    run(0.05);
    CHECK(timer(untouchable) == 0);
    CHECK(timer(ghost) == 0);  // the shield held
    // A shield broken: Ghost Step for 2 s.
    server.npc_melee(rat, me, shield + 20, DamageType::laser);
    run(0.05);
    CHECK(server.shield_of(me) == 0 && timer(ghost) > 1.8f);
    // A killing blow: Second Chance isn't worn, so it doesn't save them.
    // (Below, after the chain.)

    // Chain Breach: the second of two kills within 5 s restores 15% of the shield.
    const double capacity = shield;  // (it was full)
    CHECK(capacity > 0);
    const uint32_t first = server.add_combat_npc("Womp Rat", {0, 0, -6}, 0, 0, frail);
    const uint32_t second = server.add_combat_npc("Womp Rat", {0, 0, -9}, 0, 0, frail);
    GameClient::Controls aim;
    aim.yaw = 0;  // facing -Z
    aim.pitch = -0.05;
    aim.fire = true;
    double shield_after_first = -1;
    const auto npc_alive = [&](uint32_t id) { const auto info = server.npc_info(id); return info && info->life == Life::alive; };
    for (int i = 0; i < 90 && npc_alive(second); ++i) {
        client.set_input(aim);
        run(1.0 / 30.0);
        if (shield_after_first < 0 && !npc_alive(first)) {
            shield_after_first = server.shield_of(me);
        }
    }
    client.set_input({});
    CHECK(!npc_alive(first) && !npc_alive(second));
    CHECK(shield_after_first >= 0 && near(server.shield_of(me), shield_after_first + 0.15 * capacity, 1.0));

    // A killing blow without Second Chance worn: dead.
    server.npc_melee(rat, me, 5000, DamageType::laser);
    run(0.05);
    CHECK(!server.alive(me));
    client.disconnect();
    run(0.1);

    // A guard in bone (medium) armor: Adaptive Plating and Second Chance.
    const CharacterRecord guard = store.create("Guard", {0, 0, 0}, 0);
    ensure_starter_kit(store, guard.id);
    const std::vector<ProfessionProgress> guard_levels{{"medium_armor", master}};
    store.save_professions(guard.id, guard_levels);
    store.set_extra(guard.id, "perks:medium_armor", "medium_adaptive_plating,medium_second_chance");
    std::vector<CharacterLoadout> guard_los = store.list_loadouts(guard.id);
    CHECK(!guard_los.empty());
    if (guard_los.empty()) return;
    for (const char* piece : {"chest", "leggings", "boots", "helmet"}) {
        const ItemInstance item = store.grant_item({0, guard.id, std::string("armor_bone_") + piece, ItemGrade::standard, "", "{}"});
        guard_los[0].gear_ids[piece] = item.id;
    }
    store.save_loadout(guard.id, guard_los[0]);
    net::LoopbackLink guard_link{links, {3, 1}};
    GameClient guard_client(guard_link, world, ClientConfig{.server = server_ep, .name = "Guard"});
    const auto run_guard = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            guard_client.update(now);
        }
    };
    run_guard(0.6);
    CHECK(guard_client.status() == GameClient::Status::connected);
    const uint32_t g = guard_client.entity_id();
    CHECK(!guard_client.custom_loadouts().empty() && guard_client.custom_loadouts()[0].armor_class == "medium" &&
          guard_client.custom_loadouts()[0].triggered.size() == 2);
    const auto taken = [&](double raw) {
        const double before = server.health_of(g) + server.shield_of(g);
        server.npc_melee(rat, g, raw, DamageType::laser);
        return before - (server.health_of(g) + server.shield_of(g));
    };
    // Adaptive Plating: struck by lasers, 10% more resistance to them for 6 s.
    const double first_hit = taken(40);
    const double second_hit = taken(40);
    CHECK(first_hit > 0 && second_hit < first_hit * 0.95);
    // Second Chance: once a life, a killing blow leaves them at 1 health.
    server.npc_melee(rat, g, 5000, DamageType::laser);
    run_guard(0.05);
    CHECK(server.alive(g) && near(server.health_of(g), 1.0, 1e-9));
    run_guard(1.5);
    server.npc_melee(rat, g, 5000, DamageType::laser);
    run_guard(0.05);
    CHECK(!server.alive(g));
    guard_client.disconnect();
    run_guard(0.1);
}

// The open world's level difference: a fresh character (combat level 1)
// against creatures of other levels, both ways; none for one without a level.
void test_server_level_damage() {
    const auto root = repo_root();
    const auto db_path = std::filesystem::temp_directory_path() / "swbfo_level_damage_test.sqlite";
    std::filesystem::remove(db_path);
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    ProfessionBook book;
    book.load(root / "game" / "professions" / "professions.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    {
        SqliteCharacterStore store(db_path);
        const CharacterRecord rookie = store.create("Rookie", {0, 0, 0}, 0);
        ensure_starter_kit(store, rookie.id);
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1}, client_ep{2, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink cli_link{links, client_ep};
        ServerConfig config;
        config.catalog = &catalog;
        config.professions = &book;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        GameServer server(srv_link, world, config, &store);
        server.set_looks({"object/mobile/shared_womp_rat.iff"});
        const auto rat_of = [&](int level, Vec3 at) {
            GameServer::NpcCombatSpec spec;
            spec.actor_kind = 2;
            spec.passive = true;
            spec.max_health = 1000;
            spec.level = level;
            return server.add_combat_npc("Womp Rat", at, 0, 0, spec);
        };
        const uint32_t even = rat_of(1, {30, 0, 30}), tough = rat_of(11, {32, 0, 30}), elder = rat_of(40, {34, 0, 30});
        const uint32_t unlevelled = rat_of(0, {36, 0, 30});
        GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Rookie"});
        double now = 0;
        for (const double end = now + 0.6; now < end; now += 1.0 / 30.0) {
            server.update(now);
            client.update(now);
        }
        CHECK(client.status() == GameClient::Status::connected);
        CHECK(client.player_status().combat_level == 1);
        const uint32_t me = client.entity_id();
        // Their losses: 5% less a level they're above me, never under 10%.
        const auto lost = [&](uint32_t rat) {
            server.npc_melee(me, rat, 100, DamageType::melee);
            const auto info = server.npc_info(rat);
            return info ? info->max_health - info->health : -1.0;
        };
        CHECK(near(lost(even), 100));
        CHECK(near(lost(tough), 50));
        CHECK(near(lost(elder), 100 * level_damage_floor));
        CHECK(near(lost(unlevelled), 100));
        // Mine: 5% more a level they're above me.
        const auto taken = [&](uint32_t rat) {
            const double before = server.health_of(me) + server.shield_of(me);
            server.npc_melee(rat, me, 20, DamageType::melee);
            return before - (server.health_of(me) + server.shield_of(me));
        };
        const double base = taken(even);
        CHECK(base > 0);
        CHECK(near(taken(tough), base * 1.5, 1e-6 * base + 1e-9));
        CHECK(near(taken(unlevelled), base, 1e-6 * base + 1e-9));
        client.disconnect();
        server.update(now += 0.1);
    }
    std::filesystem::remove(db_path);
}

// The combat level against NPCs (docs/OPEN_WORLD_SCALING.md): a level-90
// character hits a level-90 NPC x combat_level_bonus(90) and takes its hits
// divided by it; an unlevelled NPC (a city battle's bots) neither.
void test_server_npc_bonus() {
    const auto root = repo_root();
    const auto db_path = std::filesystem::temp_directory_path() / "swbfo_npc_bonus_test.sqlite";
    std::filesystem::remove(db_path);
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    ProfessionBook book;
    book.load(root / "game" / "professions" / "professions.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    {
        SqliteCharacterStore store(db_path);
        const CharacterRecord vet = store.create("Veteran", {0, 0, 0}, 0);
        ensure_starter_kit(store, vet.id);
        std::vector<ProfessionProgress> all;
        for (const ProfessionDef& def : book.all()) all.push_back({def.id, book.xp_for_level(90)});
        store.save_professions(vet.id, all);
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1}, client_ep{2, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink cli_link{links, client_ep};
        ServerConfig config;
        config.catalog = &catalog;
        config.professions = &book;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        GameServer server(srv_link, world, config, &store);
        server.set_looks({"object/mobile/shared_womp_rat.iff"});
        const auto rat_of = [&](int level, Vec3 at) {
            GameServer::NpcCombatSpec spec;
            spec.actor_kind = 2;
            spec.passive = true;
            spec.max_health = 1000;
            spec.level = level;
            return server.add_combat_npc("Womp Rat", at, 0, 0, spec);
        };
        const uint32_t even = rat_of(90, {30, 0, 30}), unlevelled = rat_of(0, {32, 0, 30});
        GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Veteran"});
        double now = 0;
        for (const double end = now + 0.6; now < end; now += 1.0 / 30.0) {
            server.update(now);
            client.update(now);
        }
        CHECK(client.status() == GameClient::Status::connected);
        CHECK(client.player_status().combat_level == 90);
        const uint32_t me = client.entity_id();
        const auto lost = [&](uint32_t rat) {
            server.npc_melee(me, rat, 100, DamageType::melee);
            const auto info = server.npc_info(rat);
            return info ? info->max_health - info->health : -1.0;
        };
        CHECK(near(lost(even), 100 * combat_level_bonus(90), 1e-6));
        CHECK(near(lost(unlevelled), 100));
        const auto taken = [&](uint32_t rat) {
            const double before = server.health_of(me) + server.shield_of(me);
            server.npc_melee(rat, me, 20, DamageType::melee);
            return before - (server.health_of(me) + server.shield_of(me));
        };
        const double base = taken(unlevelled);
        CHECK(base > 0);
        CHECK(near(taken(even), base / combat_level_bonus(90), 1e-6 * base + 1e-9));
        client.disconnect();
        server.update(now += 0.1);
    }
    std::filesystem::remove(db_path);
}

// Bug report 165: a kill's assists (assists.h). Anyone but the killer who
// dealt the foe a tenth of its most health or more, the last of it within
// assist_window_seconds of its death, has one, for their last hit's
// profession; it earns half the kill's experience.
void test_kill_assists() {
    CHECK(assist_xp_share == 0.5 && assist_xp(50) == 25 && assist_xp(1) == 1 && assist_xp(0) == 0);
    const uint32_t window = 450;  // 15 s at 30 ticks a second
    AssistTally tally;
    tally.hit(7, 60, 100, "rifles", window);   // 6% of 1000: too little...
    tally.hit(7, 50, 200, "pistols", window);  // ...till now (11%), with a pistol last
    tally.hit(8, 300, 100, "carbines", window);
    tally.hit(9, 500, 300, "rifles", window);  // the killer
    tally.hit(10, 40, 300, "rifles", window);  // 4%: not enough
    tally.hit(0, 900, 300, "rifles", window);  // (no one: ignored)
    auto got = tally.assists(9, 300, window, 1000);
    CHECK(got.size() == 2);
    const auto has = [&](uint32_t e, const char* profession) {
        return std::any_of(got.begin(), got.end(),
                           [&](const KillAssist& a) { return a.entity == e && a.profession == profession; });
    };
    CHECK(has(7, "pistols") && has(8, "carbines"));
    // Long enough after its last hit, an attacker's hurt no longer counts.
    got = tally.assists(9, 100 + window + 1, window, 1000);
    CHECK(got.size() == 1 && got[0].entity == 7);
    // A hit forgets those not heard from in the window (not the hitter).
    tally.hit(10, 10, 100 + window + 1, "rifles", window);
    CHECK(tally.size() == 3);  // 8 gone: 7, 9 and 10 left
    tally.clear();
    CHECK(tally.size() == 0 && tally.assists(9, 300, window, 1000).empty());

    // On a server: a combat NPC remembers who hurt it (npc_assists).
    const auto root = repo_root();
    const auto db_path = std::filesystem::temp_directory_path() / "swbfo_kill_assists_test.sqlite";
    std::filesystem::remove(db_path);
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    ProfessionBook book;
    book.load(root / "game" / "professions" / "professions.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    {
        SqliteCharacterStore store(db_path);
        for (const char* name : {"Rookie", "Helper", "Tagger"}) {
            ensure_starter_kit(store, store.create(name, {0, 0, 0}, 0).id);
        }
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink rookie_link{links, {2, 1}}, helper_link{links, {3, 1}}, tagger_link{links, {4, 1}};
        ServerConfig config;
        config.catalog = &catalog;
        config.professions = &book;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        GameServer server(srv_link, world, config, &store);
        server.set_looks({"object/mobile/shared_womp_rat.iff"});
        GameServer::NpcCombatSpec spec;
        spec.actor_kind = 2;
        spec.passive = true;
        spec.max_health = 1000;
        const uint32_t rat = server.add_combat_npc("Womp Rat", {30, 0, 30}, 0, 0, spec);
        GameClient rookie(rookie_link, world, ClientConfig{.server = server_ep, .name = "Rookie"});
        GameClient helper(helper_link, world, ClientConfig{.server = server_ep, .name = "Helper"});
        GameClient tagger(tagger_link, world, ClientConfig{.server = server_ep, .name = "Tagger"});
        double now = 0;
        for (const double end = now + 0.6; now < end; now += 1.0 / 30.0) {
            server.update(now);
            rookie.update(now);
            helper.update(now);
            tagger.update(now);
        }
        CHECK(rookie.status() == GameClient::Status::connected && helper.status() == GameClient::Status::connected &&
              tagger.status() == GameClient::Status::connected);
        server.npc_melee(helper.entity_id(), rat, 150, DamageType::melee);  // 15%
        server.npc_melee(tagger.entity_id(), rat, 50, DamageType::melee);   // 5%
        server.npc_melee(rookie.entity_id(), rat, 900, DamageType::melee);  // the killing blow
        const auto info = server.npc_info(rat);
        CHECK(info && info->life != Life::alive);
        const std::vector<KillAssist> assists = server.npc_assists(rat, rookie.entity_id());
        CHECK(assists.size() == 1 && assists[0].entity == helper.entity_id());
        for (GameClient* c : {&rookie, &helper, &tagger}) c->disconnect();
        server.update(now += 0.1);
    }
    std::filesystem::remove(db_path);
}

// Step 3's mechanics (docs/PERKS.md) without a server: the data, the weapon
// fields, the wire, and the shared simulation's (a slide, a second roll,
// firing while rolling, a reload held up by sprinting, holstered cooling and
// reloading, a block's cost and parry window, an ammo saving).
void test_mechanics() {
    const auto root = repo_root();
    ProfessionBook book;
    book.load(root / "game" / "professions" / "professions.ini");
    const auto perk_of = [&](const char* profession, std::string_view id) -> const ProfessionPerkDef* {
        const ProfessionDef* def = book.find(profession);
        if (def == nullptr) return nullptr;
        for (const ProfessionPerkDef& p : def->perks) {
            if (p.id == id) return &p;
        }
        return nullptr;
    };
    const ProfessionPerkDef* piercing = perk_of("rifles", "rifles_piercing_round");
    CHECK(piercing != nullptr && piercing->archetypes == std::vector<std::string>{"sniper"} &&
          piercing->perk.weapons.size() == 1 && piercing->perk.weapons[0].field == WeaponModifier::pierce &&
          piercing->perk.weapons[0].multiply == 1);
    const ProfessionPerkDef* stun = perk_of("pistols", "pistols_stun_rounds");
    CHECK(stun != nullptr && stun->trigger && stun->trigger->chance == 0.15 && stun->trigger->target.size() == 2);
    const ProfessionPerkDef* spotter = perk_of("rifles", "rifles_spotter");
    CHECK(spotter != nullptr && spotter->trigger && spotter->trigger->aimed && spotter->trigger->mark == 4);

    // The weapon fields.
    WeaponDef w;
    w.explosion_inner = 2;
    w.explosion_outer = 5;
    w.push_inner = 1;
    w.push_outer = 4;
    w.explosion_damage = 100;
    w.hit_effect = HitEffect{"burning", "Burning", 1, 4, 10, DamageType::bio, {}};
    w.modifiers = {{Stat::run_speed, 0, 0.8}, {Stat::sprint_factor, -0.2, 1}, {Stat::mitigation_laser, 0.1, 1}};
    for (const WeaponModifier& m : std::vector<WeaponModifier>{
             {WeaponModifier::blast, 1.2}, {WeaponModifier::blast_damage, 0.9}, {WeaponModifier::effect, 1.5},
             {WeaponModifier::carry, 0.5}, {WeaponModifier::ricochet, 1}, {WeaponModifier::guard, 0.6667},
             {WeaponModifier::sprint_reload, 1}, {WeaponModifier::body, 0.9}}) {
        apply_weapon_modifier(w, m);
    }
    CHECK(near(w.explosion_outer, 6.0, 1e-9) && near(w.push_inner, 1.2, 1e-9) && near(w.explosion_damage, 90, 1e-9));
    CHECK(near(w.hit_effect->duration, 6, 1e-9));
    // Heavy Lifter: its movement penalties halved, nothing else.
    CHECK(near(w.modifiers[0].multiply, 0.9, 1e-9) && near(w.modifiers[1].add, -0.1, 1e-9) &&
          near(w.modifiers[2].add, 0.1, 1e-9));
    CHECK(w.ricochets == 1 && w.reload_sprinting && near(w.block_leak, 0.3, 1e-3));
    // Headhunter's body shots.
    CHECK(near(hit_damage(w, 100, false, 1.0), 90, 1e-9) && near(hit_damage(w, 100, true, 1.0), 200, 1e-9));

    // On the wire: the weapon's perk fields, the state's, the input's aim.
    {
        net::InventorySync sync;
        Loadout wired;
        WeaponDef sent;
        sent.pierces = 2;
        sent.ricochets = 1;
        sent.deflect = 10;
        sent.riposte = true;
        sent.unblockable = true;
        sent.parry_window = 1.6;
        sent.body_multiplier = 0.9;
        sent.holster_cooling = 2;
        wired.weapons[0] = sent;
        sync.resolved_loadouts = {wired};
        const auto got = std::get<net::InventorySync>(net::decode(net::encode(sync)));
        CHECK(got.resolved_loadouts.size() == 1 && got.resolved_loadouts[0].weapons[0].has_value());
        if (got.resolved_loadouts.size() == 1 && got.resolved_loadouts[0].weapons[0]) {
            const WeaponDef& g = *got.resolved_loadouts[0].weapons[0];
            CHECK(g.pierces == 2 && g.ricochets == 1 && g.deflect == 10 && g.riposte && g.unblockable && !g.fire_rolling &&
                  g.parry_window == 1.6 && g.body_multiplier == 0.9 && g.holster_cooling == 2);
        }
        net::InputBatch batch;
        MoveInput aimed;
        aimed.weapon = 1;
        aimed.aiming = true;
        batch.inputs = {aimed};
        const auto inputs = std::get<net::InputBatch>(net::decode(net::encode(batch)));
        CHECK(inputs.inputs.size() == 1 && inputs.inputs[0].weapon == 1 && inputs.inputs[0].aiming);
    }

    // The simulation.
    Heightfield ground{101, 2.0, -100, -100, std::vector<float>(101 * 101, 0.0f)};
    World world{ground};
    constexpr double dt = 1.0 / 30.0;
    WeaponDef pistol;
    pistol.archetype = "pistol";
    pistol.rounds_per_clip = 10;
    pistol.ammo = 4;
    pistol.reload_time = 1.0;
    pistol.shot_delay = 0.1;
    pistol.yaw_spread = pistol.pitch_spread = pistol.spread_per_shot = 0;
    pistol.swap_time = 0.1;
    WeaponDef rifle = pistol;
    rifle.heat_recover_rate = 0.5;
    rifle.holster_cooling = 2;
    Loadout lo;
    lo.weapons[primary_slot] = pistol;
    lo.weapons[sidearm_slot] = rifle;
    const CharacterStats stats;
    MoveState st;
    reset_loadout(st, lo, stats);
    uint32_t seq = 0;
    const auto step = [&](MoveInput in, int ticks, const CharacterStats& with) {
        int shots = 0;
        for (int i = 0; i < ticks; ++i) {
            in.sequence = ++seq;
            if (simulate_character(st, in, true, world, lo, with, dt)) ++shots;
        }
        return shots;
    };
    MoveInput run;
    run.forward = 127;
    const auto with = [&](uint8_t buttons, uint8_t weapon = 0) {
        MoveInput in = run;
        in.buttons = buttons;
        in.weapon = weapon;
        return in;
    };

    // Slide: crouching out of a sprint slides, low and fast, still shooting.
    CharacterStats slider = stats;
    slider.move.slide_time = 0.8;
    step(with(MoveInput::sprint), 10, slider);
    CHECK(st.sprinting);
    step(with(MoveInput::sprint | MoveInput::crouch), 1, slider);
    CHECK(st.slide > 0 && st.crouched && !st.rolling() && std::hypot(st.velocity.x, st.velocity.z) > 9.0);
    CHECK(step(with(MoveInput::sprint | MoveInput::crouch | MoveInput::fire), 1, slider) == 1);
    step(run, 30, slider);
    CHECK(st.slide == 0);
    // Without it, the same is a roll.
    step(with(MoveInput::sprint), 10, stats);
    step(with(MoveInput::sprint | MoveInput::crouch), 1, stats);
    CHECK(st.rolling() && st.slide == 0);
    step(run, 30, stats);

    // Double Roll: a roll can follow a roll, once, in its second half.
    CharacterStats roller = stats;
    roller.move.roll_chain = 1;
    st.energy = 100;
    step(with(MoveInput::crouch), 1, roller);
    CHECK(st.rolling() && st.rolls == 1);
    step(run, 12, roller);
    CHECK(st.rolling() && st.roll < 0.375f);
    step(with(MoveInput::crouch), 1, roller);
    CHECK(st.rolling() && st.rolls == 2 && st.roll > 0.7f);
    step(run, 12, roller);
    step(with(MoveInput::crouch), 1, roller);
    CHECK(st.rolls == 2 && st.roll < 0.375f);  // only the one
    step(run, 30, roller);
    CHECK(!st.rolling() && st.rolls == 0);
    st.energy = 100;
    step(with(MoveInput::crouch), 1, stats);
    step(run, 12, stats);
    step(with(MoveInput::crouch), 1, stats);
    CHECK(st.rolls == 1 && st.roll < 0.375f);  // without it: none
    step(run, 30, stats);

    // Roll Shot: only a weapon that may fires while rolling.
    st.energy = 100;
    step(with(MoveInput::crouch), 1, stats);
    CHECK(st.rolling() && step(with(MoveInput::fire), 5, stats) == 0);
    step(run, 30, stats);
    lo.weapons[primary_slot]->fire_rolling = true;
    st.energy = 100;
    step(with(MoveInput::crouch), 1, stats);
    CHECK(st.rolling() && step(with(MoveInput::fire), 5, stats) >= 1);
    step(run, 30, stats);
    lo.weapons[primary_slot]->fire_rolling = false;

    // Sprinting holds a reload where it is (Combat Reload: it carries on).
    st.energy = 100;
    step(with(MoveInput::sprint | MoveInput::reload), 1, stats);
    const double started = st.combat.reload;
    CHECK(started > 0 && st.sprinting);
    step(with(MoveInput::sprint), 10, stats);
    CHECK(st.sprinting && near(st.combat.reload, started, 1e-9));
    lo.weapons[primary_slot]->reload_sprinting = true;
    step(with(MoveInput::sprint), 10, stats);
    CHECK(st.combat.reload < started - 0.3);
    lo.weapons[primary_slot]->reload_sprinting = false;
    step(run, 40, stats);
    CHECK(st.combat.reload == 0 && st.combat.weapons[primary_slot].rounds == 10);

    // Cool Holster: holstered, it cools twice as fast.
    st.combat.weapons[sidearm_slot].heat = 0.8f;
    step(run, 6, stats);
    CHECK(near(st.combat.weapons[sidearm_slot].heat, 0.8 - 0.5 * 2 * 0.2, 1e-4));

    // Tactical Swap: holstered, it reloads itself; brought back first, it
    // finishes in the hand.
    lo.weapons[primary_slot]->holster_reload = true;
    step(with(MoveInput::fire), 6, stats);
    CHECK(st.combat.weapons[primary_slot].rounds < 10);
    step(with(0, sidearm_slot), 1, stats);
    CHECK(st.combat.weapon == sidearm_slot && near(st.combat.weapons[primary_slot].reload, 1.0, 1e-4));
    step(with(0, sidearm_slot), 33, stats);
    CHECK(st.combat.weapons[primary_slot].rounds == 10 && st.combat.weapons[primary_slot].reload == 0);
    step(run, 6, stats);
    step(with(MoveInput::fire), 3, stats);
    CHECK(st.combat.weapon == primary_slot && st.combat.weapons[primary_slot].rounds < 10);
    step(with(0, sidearm_slot), 15, stats);
    step(run, 1, stats);
    CHECK(st.combat.weapon == primary_slot && st.combat.reload > 0.4 && st.combat.reload < 0.6 &&
          st.combat.weapons[primary_slot].reload == 0);

    // Iron Guard and Riposte: a block's cost and parry window are the held
    // melee weapon's.
    WeaponDef staff;
    staff.projectile = Projectile::melee;
    staff.archetype = "melee";
    staff.block_cost = 0.5;
    staff.parry_window = 1.6;
    Loadout melee;
    melee.weapons[primary_slot] = staff;
    MoveState guard;
    reset_loadout(guard, melee, stats);
    MoveInput block;
    block.buttons = MoveInput::block;
    simulate_character(guard, block, true, world, melee, stats, dt);
    CHECK(guard.blocking && near(guard.parry_window, 0.4, 1e-5));
    const double rested = guard.energy;
    simulate_character(guard, block, true, world, melee, stats, dt);
    CHECK(near(rested - guard.energy, 8.0 * 0.5 * dt, 1e-6));

    // Ammo Webbing and Bandolier: -25% and -20% ammo use, not more carried
    // (the owner, 2026-12-27): a loadout with both carries its 4 clips of
    // 10 and saves 45% of its charges.
    const ProfessionPerkDef* webbing = perk_of("medium_armor", "medium_ammo_webbing");
    const ProfessionPerkDef* bandolier = perk_of("tactician", "tactician_bandolier");
    CHECK(webbing != nullptr && webbing->perk.stats.size() == 1 && webbing->perk.stats[0].stat == Stat::ammo_saving &&
          near(webbing->perk.stats[0].add, 0.25, 1e-9) && webbing->perk.stats[0].multiply == 1);
    CHECK(bandolier != nullptr && bandolier->perk.stats.size() == 1 &&
          bandolier->perk.stats[0].stat == Stat::ammo_saving && near(bandolier->perk.stats[0].add, 0.2, 1e-9));
    Loadout webbed = lo;
    if (webbing && bandolier) webbed.gear.push_back({"perks", "specialization", {webbing->perk.stats[0], bandolier->perk.stats[0]}});
    CHECK(ammo_saving_permille(webbed) == 450 && near(stats_for(webbed).ammo_saving, 0.45, 1e-9));
    MoveState full;
    reset_loadout(full, webbed, stats_for(webbed));
    CHECK(full.combat.weapons[primary_slot].reserve == 30);  // 4 clips of 10, less the one loaded
}

// Step 3's mechanics on a live server: bolts that go through bodies,
// ricochet off the ground and burst near enemies; hits from behind; one's
// own blast; a block that turns bolts aside; a combo's stagger and a
// knockback; a shoulder charge; an overcharged shield; a blast that refills
// it; Spotter's mark; Low Profile; Quiet Step.
void test_server_mechanics() {
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1}, client_ep{2, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink cli_link{links, client_ep};
    ServerConfig config;
    config.pvp_enabled = false;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config);
    server.set_looks({"object/mobile/shared_womp_rat.iff"});
    GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Tester"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            client.update(now);
        }
    };
    run(0.6);
    CHECK(client.status() == GameClient::Status::connected);
    const uint32_t me = client.entity_id();
    const auto health = [&](uint32_t npc) {
        const auto info = server.npc_info(npc);
        return info ? info->health : -1.0;
    };
    GameServer::NpcCombatSpec dummy;
    dummy.actor_kind = 2;
    dummy.passive = true;
    dummy.max_health = 100;
    // Where a target stands `distance` m from the player along a yaw (0: -Z).
    const auto along = [&](double yaw, double distance, double aside = 0) {
        const Vec3 at = server.state_of(me)->position;
        return Vec3{at.x - std::sin(yaw) * distance + std::cos(yaw) * aside, at.y,
                    at.z - std::cos(yaw) * distance - std::sin(yaw) * aside};
    };
    // One shot at a yaw and pitch, then a pause.
    const auto fire_once = [&](double yaw, double pitch, bool aimed = false) {
        GameClient::Controls c;
        c.yaw = yaw;
        c.pitch = pitch;
        c.fire = true;
        c.aim = aimed;
        client.set_input(c);
        run(2.0 / 30.0);
        GameClient::Controls rest;
        rest.yaw = yaw;
        client.set_input(rest);
        run(1.0);  // (the gun's shot delay)
    };
    WeaponDef gun;
    gun.archetype = "rifle_auto";
    gun.damage = 30;
    gun.shot_delay = 1.0;
    gun.yaw_spread = gun.pitch_spread = gun.spread_per_shot = 0;
    gun.bolt_gravity = 0;
    const auto arm = [&](const WeaponDef& weapon, std::vector<StatModifier> perks = {},
                         std::vector<TriggeredPerk> triggered = {}) {
        Loadout lo;
        lo.name = "Test";
        lo.weapons[primary_slot] = weapon;
        if (!perks.empty()) lo.gear.push_back({"perks", "", std::move(perks)});
        lo.triggered = std::move(triggered);
        server.set_player_loadouts(me, {lo});
        run(0.2);
    };

    // Piercing Round: through the first body into the second.
    {
        WeaponDef piercing = gun;
        piercing.pierces = 1;
        arm(piercing);
        const double yaw = 0.5;
        const uint32_t a = server.add_combat_npc("Front", along(yaw, 6), 0, 0, dummy);
        const uint32_t b = server.add_combat_npc("Back", along(yaw, 9), 0, 0, dummy);
        fire_once(yaw, -0.05);
        CHECK(near(health(a), 70, 1e-6) && near(health(b), 70, 1e-6));
        arm(gun);
        fire_once(yaw, -0.05);
        CHECK(near(health(a), 40, 1e-6) && near(health(b), 70, 1e-6));  // without it, only the first
    }
    // Flanker: harder from behind (a creature faces -Z unless steered).
    {
        WeaponDef flanking = gun;
        flanking.flank_multiplier = 1.5;
        arm(flanking);
        const double yaw = -0.4;
        const uint32_t back = server.add_combat_npc("Turned", along(yaw, 6), 0, 0, dummy);
        fire_once(yaw, -0.05);
        CHECK(near(health(back), 55, 1e-6));
        MoveInput face;
        face.yaw = float(std::numbers::pi);
        server.steer_npc(back, face);
        run(0.1);
        fire_once(yaw, -0.05);
        CHECK(near(health(back), 25, 1e-6));  // from the front: the usual
    }
    // Ricochet: off the ground into what's beyond.
    {
        const double yaw = 1.2;
        const uint32_t past = server.add_combat_npc("Past", along(yaw, 8), 0, 0, dummy);
        arm(gun);
        fire_once(yaw, -0.3);
        CHECK(near(health(past), 100, 1e-6));  // into the ground
        WeaponDef bouncing = gun;
        bouncing.ricochets = 1;
        arm(bouncing);
        fire_once(yaw, -0.3);
        CHECK(near(health(past), 70, 1e-6));
    }
    // Proximity Fuse: a rocket bursts passing near an enemy.
    {
        WeaponDef rocket = gun;
        rocket.archetype = "heavy_launcher";
        rocket.projectile = Projectile::missile;
        rocket.damage = 100;
        rocket.explosion_damage = 50;
        rocket.explosion_inner = 0.5;
        rocket.explosion_outer = 2.0;
        rocket.bolt_speed = 60;
        rocket.bolt_life = 1.0;
        const double yaw = -1.2;
        const uint32_t near_miss = server.add_combat_npc("Near Miss", along(yaw, 10, 1.2), 0, 0, dummy);
        arm(rocket);
        fire_once(yaw, 0);
        CHECK(near(health(near_miss), 100, 1e-6));  // it flies by
        rocket.proximity_fuse = 1.5;
        arm(rocket);
        fire_once(yaw, 0);
        CHECK(health(near_miss) < 80 && health(near_miss) > 0);

        // Danger Close: its own blast, 60% less.
        rocket.proximity_fuse = 0;
        rocket.explosion_damage = 100;
        rocket.explosion_inner = 2.0;
        rocket.explosion_outer = 4.0;
        arm(rocket);
        const double whole = server.health_of(me);
        fire_once(0, -1.2);
        const double taken = whole - server.health_of(me);
        CHECK(near(taken, 100, 1.0));
        arm(rocket, {{Stat::self_blast, 0, 0.4}});
        const double before = server.health_of(me);
        fire_once(0, -1.2);
        CHECK(near(before - server.health_of(me), 40, 1.0));
    }
    // Teras Kasi Master: the third blow in a row staggers twice as long
    // (creatures only stagger then); Sweeping Blows' knockback.
    {
        WeaponDef staff;
        staff.archetype = "melee";
        staff.projectile = Projectile::melee;
        staff.damage = 1;
        staff.shot_delay = 0.5;
        staff.melee_lunge = 0;
        staff.combo_stagger = 2;
        arm(staff);
        GameServer::NpcCombatSpec tough = dummy;
        tough.max_health = 1000;
        const double yaw = 2.4;
        const uint32_t sparring = server.add_combat_npc("Sparring", along(yaw, 1.8), 0, 0, tough);
        GameClient::Controls swing;
        swing.yaw = yaw;
        swing.fire = true;
        float most = 0;
        int blows = 0;
        double last = health(sparring);
        float before_third = 0;
        for (int i = 0; i < 50; ++i) {
            client.set_input(swing);
            run(1.0 / 30.0);
            if (health(sparring) < last) {
                ++blows;
                last = health(sparring);
            }
            const auto info = server.npc_info(sparring);
            const float stagger = info ? info->state.stagger : 0.0f;
            if (blows < 3) before_third = std::max(before_third, stagger);
            most = std::max(most, stagger);
        }
        GameClient::Controls rest;
        rest.yaw = yaw;
        client.set_input(rest);
        run(0.6);
        CHECK(blows >= 3 && before_third == 0 && most > 0.6f);
        staff.knockback = 6;
        arm(staff);
        const Vec3 from = server.npc_info(sparring)->state.position;
        client.set_input(swing);
        run(2.0 / 30.0);
        client.set_input(rest);
        run(0.5);
        const Vec3 to = server.npc_info(sparring)->state.position;
        CHECK(std::hypot(to.x - from.x, to.z - from.z) > 0.5);
    }
    // Shoulder Charge: sprinting into a creature staggers it.
    {
        const double yaw = -2.4;
        const uint32_t charged = server.add_combat_npc("Charged", along(yaw, 3), 0, 0, dummy);
        arm(gun, {{Stat::charge, 0.8, 1}});
        GameClient::Controls dash;
        dash.yaw = yaw;
        dash.forward = 1;
        dash.sprint = true;
        float most = 0;
        for (int i = 0; i < 15; ++i) {
            client.set_input(dash);
            run(1.0 / 30.0);
            const auto info = server.npc_info(charged);
            most = std::max(most, info ? info->state.stagger : 0.0f);
        }
        GameClient::Controls rest;
        rest.yaw = yaw;
        client.set_input(rest);
        run(0.5);
        CHECK(most > 0.7f);
    }
    // Deflect: a block turns an outlaw's bolts aside from the front, for stamina.
    {
        WeaponDef staff;
        staff.archetype = "melee";
        staff.projectile = Projectile::melee;
        staff.deflect = 10;
        arm(staff);
        GameServer::NpcCombatSpec outlaw;
        outlaw.actor_kind = 3;
        outlaw.max_health = 1000;
        WeaponDef blaster = gun;
        blaster.damage = 20;
        blaster.shot_delay = 0.5;
        outlaw.loadout.weapons[primary_slot] = blaster;
        const Vec3 me_at = server.state_of(me)->position;
        const uint32_t shooter = server.add_combat_npc("Outlaw", me_at + Vec3{0, 0, 8}, 0, 0, outlaw);
        GameClient::Controls guard;
        guard.yaw = std::numbers::pi;  // facing +Z, at the outlaw
        guard.block = true;
        client.set_input(guard);
        run(0.4);
        const double whole = server.health_of(me);
        MoveInput shoot;
        shoot.yaw = 0;  // at the player
        shoot.buttons = MoveInput::fire;
        server.steer_npc(shooter, shoot);
        double least_energy = 1e9;
        for (int i = 0; i < 36; ++i) {
            client.set_input(guard);
            run(1.0 / 30.0);
            least_energy = std::min(least_energy, server.state_of(me)->energy);
        }
        server.steer_npc(shooter, MoveInput{});
        CHECK(near(server.health_of(me), whole, 1e-6));
        CHECK(least_energy < 100 - 8.0 * 1.2 - 15);  // a block's drain, and at least two bolts turned aside
        client.set_input({});
        run(0.6);
        server.remove_npc(shooter);
    }
    // Overcharge: a full recharge goes 20% over, then drains back.
    {
        arm(gun, {{Stat::shield_capacity, 100, 1}, {Stat::shield_recharge, 50, 1}, {Stat::shield_delay, 0, 0.2},
                  {Stat::shield_overcharge, 0.2, 1}});
        const uint32_t brute = server.add_combat_npc("Brute", along(3.0, 30), 0, 0, dummy);
        run(8);  // (it starts empty: recharged, over, and back)
        CHECK(near(server.shield_of(me), 100, 1e-6));
        server.npc_melee(brute, me, 50, DamageType::laser);
        double most = 0;
        for (int i = 0; i < 90; ++i) {
            run(1.0 / 30.0);
            most = std::max(most, server.shield_of(me));
        }
        CHECK(most > 119 && most <= 120 + 1e-6);
        run(6.5);
        CHECK(near(server.shield_of(me), 100, 1e-6));
        // Reactive Plating: a quarter of a blast refills it.
        arm(gun, {{Stat::shield_capacity, 100, 1}, {Stat::blast_shield, 0.25, 1}});
        run(0.1);
        server.npc_melee(brute, me, 200, DamageType::explosive);
        CHECK(near(server.shield_of(me), 50, 1e-6));
    }
    // Spotter: a hit from a shot aimed down the sights marks the target.
    {
        TriggeredPerk spot;
        spot.id = "rifles_spotter";
        spot.name = "Spotter";
        spot.trigger = PerkTrigger::hit;
        spot.aimed = true;
        spot.mark = 4;
        spot.slots = 1;
        arm(gun, {}, {spot});
        const double yaw = -0.8;
        const uint32_t spotted = server.add_combat_npc("Spotted", along(yaw, 6), 0, 0, dummy);
        const auto marked = [&] {
            const net::FieldState field = server.field_state_for(me);
            return std::any_of(field.marks.begin(), field.marks.end(),
                               [&](const net::FieldMark& m) { return m.entity == spotted; });
        };
        fire_once(yaw, -0.05);
        CHECK(health(spotted) < 100 && !marked());  // from the hip: no
        client.take_events();
        fire_once(yaw, -0.05, true);
        CHECK(marked());
        // The HUD's: the perk's name with the loadout, and the server's word that it fired.
        CHECK(!client.custom_loadouts().empty() && client.custom_loadouts()[0].triggered.size() == 1 &&
              client.custom_loadouts()[0].triggered[0].name == "Spotter");
        const auto events = client.take_events();
        CHECK(std::any_of(events.begin(), events.end(), [&](const net::CombatEvent& e) {
            return e.kind == net::CombatEvent::perk && e.attacker == me && e.victim == 0;
        }));
    }
    // Low Profile: snapshots say its shots don't show on radar. Quiet Step:
    // creatures notice it from closer.
    arm(gun, {{Stat::radar_quiet, 1, 1}, {Stat::notice, 0, 0.6}});
    CHECK(server.describe(me) && server.describe(me)->quiet && near(server.notice_of(me), 0.6, 1e-9));
    arm(gun);
    CHECK(server.describe(me) && !server.describe(me)->quiet && server.notice_of(me) == 1);
    client.disconnect();
    run(0.1);
}

// The melee perks between two players: a block's leak and cost (Iron Guard),
// a blow through a block (Sweeping Blows), a parry's riposte (Riposte),
// stagger shrugged off (Steady Stance, Juggernaut), and a slow (Juggernaut).
void test_server_melee() {
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    net::LoopbackHub links;
    net::Endpoint server_ep{1, 1};
    net::LoopbackLink srv_link{links, server_ep};
    net::LoopbackLink a_link{links, {2, 1}};
    net::LoopbackLink b_link{links, {3, 1}};
    ServerConfig config;
    config.pvp_enabled = true;
    config.spawn = {0, 0, 0};
    GameServer server(srv_link, world, config);
    GameClient attacker(a_link, world, ClientConfig{.server = server_ep, .name = "Attacker"});
    GameClient defender(b_link, world, ClientConfig{.server = server_ep, .name = "Defender"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            attacker.update(now);
            defender.update(now);
        }
    };
    run(0.6);
    CHECK(attacker.status() == GameClient::Status::connected && defender.status() == GameClient::Status::connected);
    const uint32_t a = attacker.entity_id(), b = defender.entity_id();
    WeaponDef staff;
    staff.archetype = "melee";
    staff.projectile = Projectile::melee;
    staff.damage = 100;
    staff.shot_delay = 0.5;
    staff.melee_lunge = 0;
    const auto arm = [&](uint32_t who, const WeaponDef& weapon, std::vector<StatModifier> perks = {}) {
        Loadout lo;
        lo.name = "Melee";
        lo.weapons[primary_slot] = weapon;
        if (!perks.empty()) lo.gear.push_back({"perks", "", std::move(perks)});
        server.set_player_loadouts(who, {lo});
    };
    // Face to face, 1.5 m apart, fresh.
    const auto square_off = [&] {
        for (const uint32_t who : {a, b}) {
            MoveState st = *server.state_of(who);
            st.position = who == a ? Vec3{0, 0, 0} : Vec3{0, 0, -1.5};
            st.velocity = {};
            st.yaw = who == a ? 0.0f : float(std::numbers::pi);
            st.stagger = 0;
            st.energy = 100;
            server.set_state(who, st);
        }
        run(0.2);
    };
    GameClient::Controls a_rest, a_swing, b_rest, b_guard;
    a_swing.fire = true;
    b_rest.yaw = b_guard.yaw = std::numbers::pi;
    b_guard.block = true;
    const auto swing = [&] {
        attacker.set_input(a_swing);
        run(2.0 / 30.0);
        attacker.set_input(a_rest);
        run(0.5);
    };
    const auto lost = [&](uint32_t who, auto&& what) {
        const double before = server.health_of(who);
        what();
        return before - server.health_of(who);
    };

    // Iron Guard: a block lets 30% through, for half the stamina.
    WeaponDef guard = staff;
    guard.block_leak = 0.3;
    guard.block_cost = 0.5;
    guard.riposte = true;
    arm(a, staff);
    arm(b, guard);
    square_off();
    defender.set_input(b_guard);
    run(0.5);  // (past the parry window)
    const double energy_before = server.state_of(b)->energy;
    CHECK(near(lost(b, swing), 30, 1e-6));
    // A swing's 15 stamina, halved, and the block's own drain (4/s) over the swing's 0.57 s.
    CHECK(near(energy_before - server.state_of(b)->energy, 7.5 + 4.0 * (2.0 / 30.0 + 0.5), 0.3));
    // Sweeping Blows: through the block.
    WeaponDef sweeping = staff;
    sweeping.unblockable = true;
    sweeping.knockback = 6;
    arm(a, sweeping);
    square_off();
    defender.set_input(b_guard);
    run(0.5);
    CHECK(near(lost(b, swing), 100, 1e-6));
    defender.set_input(b_rest);
    run(0.5);

    // Riposte: a parry staggers the attacker, and the parrier's next blow crits.
    arm(a, staff);
    arm(b, guard);
    square_off();
    defender.set_input(b_guard);
    run(2.0 / 30.0);  // (inside the parry window)
    CHECK(server.state_of(b)->parry_window > 0);
    float parried = 0;
    for (int i = 0; i < 5; ++i) {  // (the swing lands a tick or two on)
        attacker.set_input(i < 2 ? a_swing : a_rest);
        run(1.0 / 30.0);
        parried = std::max(parried, server.state_of(a)->stagger);
    }
    CHECK(parried > 0.4f);
    GameClient::Controls b_strike = b_rest;
    b_strike.fire = true;
    defender.set_input(b_strike);
    const double a_before = server.health_of(a);
    run(2.0 / 30.0);
    defender.set_input(b_rest);
    run(0.3);
    CHECK(near(a_before - server.health_of(a), 100 * staff.crit_multiplier, 1e-6));

    // Steady Stance and Juggernaut: a blow staggers less, or not at all.
    const auto stagger_from_blow = [&](std::vector<StatModifier> perks) {
        arm(b, staff, std::move(perks));
        arm(a, staff);
        square_off();
        defender.set_input(b_rest);
        attacker.set_input(a_swing);
        run(2.0 / 30.0);
        attacker.set_input(a_rest);
        const float st = server.state_of(b)->stagger;
        run(0.6);
        return st;
    };
    CHECK(stagger_from_blow({}) > 0.25f);
    const float steady = stagger_from_blow({{Stat::stagger_resist, 0.5, 1}});
    CHECK(steady > 0.1f && steady < 0.2f);
    CHECK(stagger_from_blow({{Stat::stagger_resist, 1, 1}}) == 0);

    // Juggernaut: a slow (a blow's hit effect) doesn't slow it.
    WeaponDef slowing = staff;
    slowing.damage = 1;
    slowing.hit_effect = HitEffect{"slowed", "Slowed", 1, 5, 0, DamageType::melee, {{Stat::run_speed, 0, 0.5}}};
    const auto run_after_slow = [&](std::vector<StatModifier> perks) {
        arm(b, staff, std::move(perks));
        arm(a, slowing);
        square_off();
        swing();
        const Vec3 from = server.state_of(b)->position;
        GameClient::Controls go = b_rest;
        go.forward = 1;
        defender.set_input(go);
        run(0.5);
        defender.set_input(b_rest);
        const Vec3 to = server.state_of(b)->position;
        run(5.5);  // (the slow wears off)
        return std::hypot(to.x - from.x, to.z - from.z);
    };
    CHECK(run_after_slow({}) < 2.2);
    CHECK(run_after_slow({{Stat::slow_resist, 1, 1}}) > 2.9);
    attacker.disconnect();
    defender.disconnect();
    run(0.1);
}

void test_server_professions() {
    const auto root = repo_root();
    const auto db_path = std::filesystem::temp_directory_path() / "swbfo_profession_test.sqlite";
    std::filesystem::remove(db_path);
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    ProfessionBook book;
    book.load(root / "game" / "professions" / "professions.ini");
    SpecialistBook specialists;
    specialists.load(root / "game" / "professions" / "specialists.ini");
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    int64_t reported_extra = 0;  // Carbines experience the kill-report check (bug report 226) adds
    {
        SqliteCharacterStore store(db_path);
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1}, client_ep{2, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink cli_link{links, client_ep};
        ServerConfig config;
        config.catalog = &catalog;
        config.professions = &book;
        config.specialists = &specialists;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        GameServer server(srv_link, world, config, &store);
        server.set_looks({"object/mobile/shared_dressed_commoner_tatooine_rodian_male_01.iff"});
        const uint32_t rat = server.add_npc("Womp Rat", {5, 0, 5}, 0, 0);
        GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Trainee"});
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
        };
        run(0.5);
        CHECK(client.status() == GameClient::Status::connected);
        const uint32_t me = client.entity_id();

        // Experience with the starter E-11 in hand trains Carbines (a
        // contract's, say, 1200), as an open-world kill's does.
        server.award_xp(me, 1200);
        run(0.3);
        const auto* mine = server.professions_of(me);
        CHECK(mine && profession_xp(*mine, "carbines") == 1200);
        CHECK(client.professions().professions.size() == 1 &&
              client.professions().professions[0].id == "carbines" && client.professions().professions[0].xp == 1200);
        CHECK(client.player_status().notice.find("Carbines reached level 3") != std::string::npos);  // (516, 1,080)
        server.award_xp(me, 30);  // a womp rat's, out in the world
        run(0.2);
        CHECK(mine && profession_xp(*mine, "carbines") == 1230);
        // A kill made from a vehicle (a starfighter's guns) trains Pilot, not
        // the carbine on the loadout (bug report 20).
        {
            const MoveState afoot = *server.state_of(me);
            MoveState seated = afoot;
            seated.vehicle = 0;
            server.set_state(me, seated);
            server.award_xp(me, 30);
            CHECK(profession_xp(*mine, "pilot") == 30 && profession_xp(*mine, "carbines") == 1230);
            server.set_state(me, afoot);
            run(0.2);
        }

        // Hits taken in no armor train Unarmored: 6 for each point of damage,
        // up to what the enemy's kill teaches in a life (docs/XP_BALANCE.md
        // 4.3): a rat with no level, 1 u (47), though 110 would be 660.
        server.npc_melee(rat, me, 55, DamageType::melee);
        server.npc_melee(rat, me, 55, DamageType::melee);
        run(0.2);
        CHECK(mine && profession_xp(*mine, "unarmored") == 47);

        // The experience ledger (docs/XP_BALANCE.md, Part 9 step 9): each point
        // by hour, profession and source, written at the save, once.
        {
            const auto saved = store.find_by_name("Trainee");
            const auto ledger = [&](const std::string& profession, const std::string& source) {
                int64_t sum = 0;
                for (const XpLedgerEntry& e : store.list_xp_ledger(saved ? saved->id : 0)) {
                    if ((profession.empty() || e.profession == profession) && (source.empty() || e.source == source)) {
                        sum += e.xp;
                    }
                }
                return sum;
            };
            server.save_all();
            CHECK(ledger("carbines", "kill") == 1230 && ledger("pilot", "kill") == 30 &&
                  ledger("unarmored", "armor") == 47 && ledger("", "") == 1307);
            server.save_all();
            CHECK(ledger("", "") == 1307);
        }

        // The Companion Slot keeps only a companion from their datapad.
        CharacterLoadout lo = client.char_loadouts().at(0);
        lo.companion = "a rancor";
        client.save_loadout(lo);
        run(0.3);
        CHECK(client.char_loadouts().size() == size_t(max_character_loadouts) &&
              client.char_loadouts()[0].companion.empty());
        const auto& resolved = client.custom_loadouts();
        CHECK(!resolved.empty() && resolved[0].weapons[0] && resolved[0].weapons[0]->archetype == "carbine_burst");
        const WeaponDef e11 = catalog.resolve_weapon(*catalog.find("wp_rifle_e11"));
        const auto bloom_now = [&] {
            return client.custom_loadouts().empty() || !client.custom_loadouts()[0].weapons[0]
                       ? -1.0 : client.custom_loadouts()[0].weapons[0]->spread_per_shot;
        };
        CHECK(e11.spread_per_shot > 0 && near(bloom_now(), e11.spread_per_shot, 1e-6));  // nothing learned yet

        // A trainer teaches a perk, for its level and credits; it counts from then.
        server.set_vendors({{"Carbine Trainer", "trainer", {0, 0, 0}, 4, "carbines"}});
        client.service(net::ServiceRequest::learn_perk, "carbines_burst_control", 0, 0);  // Carbines 2: not yet
        run(0.3);
        CHECK(client.professions().professions[0].perks.empty());
        server.award_xp(me, 3200);  // Carbines 5
        server.award_credits(me, 600);
        run(0.3);
        const int64_t credits = client.player_status().credits;
        CHECK(credits >= 500);
        client.service(net::ServiceRequest::learn_perk, "pistols_quick_draw", 0, 0);  // not this trainer's
        client.service(net::ServiceRequest::learn_perk, "carbines_burst_control", 0, 0);
        run(0.4);
        const auto carbines_progress = [&]() -> ProfessionProgress {
            for (const ProfessionProgress& p : client.professions().professions) {
                if (p.id == "carbines") return p;
            }
            return {};
        };
        CHECK((carbines_progress().perks == std::vector<std::string>{"carbines_burst_control"}));
        CHECK(client.player_status().credits == credits - 500);
        CHECK(near(bloom_now(), e11.spread_per_shot * 0.65, 1e-6));  // Burst Control
        // Given up for free, and learned again for free.
        client.service(net::ServiceRequest::forget, "carbines_burst_control", 0, 0);
        run(0.4);
        CHECK(carbines_progress().perks.empty() && near(bloom_now(), e11.spread_per_shot, 1e-6));
        client.service(net::ServiceRequest::learn_perk, "carbines_burst_control", 0, 0);
        run(0.4);
        CHECK(carbines_progress().perks.size() == 1 && client.player_status().credits == credits - 500);

        // A grenade's kill is the Tactician's though the rifle's in hand (a
        // new character's C-22, thrown with the grenade key): the kill is the
        // weapon's that dealt it (credit_profession), not the one held.
        {
            server.on_npc_killed = [&](uint32_t, uint32_t killer) { server.award_xp(killer, 30); };
            GameServer::NpcCombatSpec frail;
            frail.actor_kind = 2;
            frail.passive = true;
            frail.max_health = 1;
            // (Where a level throw lands: 25 m/s from eye height, about 13 m out.)
            const uint32_t target = server.add_combat_npc("Womp Rat", {0, 0, -13.5}, 0, 0, frail);
            const auto target_alive = [&] { const auto info = server.npc_info(target); return info && info->life == Life::alive; };
            const int64_t carbines_before = profession_xp(*mine, "carbines");
            GameClient::Controls toss;
            toss.yaw = 0;  // facing -Z
            toss.pitch = -0.21;  // level, less the throw's own lift (shot_elevate)
            toss.secondary = true;
            for (int i = 0; i < 150 && target_alive(); ++i) {
                // (Held until it's thrown: the loadout changes above left a swap's wait.)
                client.set_input(i < 60 ? toss : GameClient::Controls{});
                run(1.0 / 30.0);
            }
            client.set_input({});
            run(0.2);
            CHECK(!target_alive());
            // (A Tactician's kills pay 125%: docs/XP_BALANCE.md 4.5.)
            CHECK(profession_xp(*mine, "tactician") == 30 * 5 / 4 && profession_xp(*mine, "carbines") == carbines_before);
            server.on_npc_killed = nullptr;
        }

        // Not licensed: no gathering, and none of its experience.
        server.award_profession_xp("Trainee", {{"foraging", 50}}, 0);
        run(0.2);
        CHECK(mine && profession_xp(*mine, "foraging") == 0);

        // Quest and mission experience goes to the carried weapon's and the worn armor's professions.
        server.award_profession_xp("Trainee", {{"pistols", 320}}, 480);
        run(0.3);
        CHECK(mine && profession_xp(*mine, "pistols") == 320);
        CHECK(mine && profession_xp(*mine, "carbines") == 4670);  // (+ 3200 for Carbines 5) + 480's half
        CHECK(mine && profession_xp(*mine, "unarmored") == 287);  // the world's hits (47) + 240
        // A battle's, as given.
        CHECK(server.award_profession_xp("Trainee", {{"pistols", 100}}, 0, true) == 100);  // (the match line's figure)
        run(0.2);
        CHECK(mine && profession_xp(*mine, "pistols") == 420);
        // Studious (10% more) back from the battle: the match applied it to
        // what it sends, so the hub doesn't again; elsewhere it does.
        server.apply_match_inspiration("Trainee", "insp_studious 3600 1.000");
        run(0.3);
        server.award_profession_xp("Trainee", {{"pistols", 100}}, 0, true);
        run(0.2);
        CHECK(mine && profession_xp(*mine, "pistols") == 520);  // 100, not x 1.1
        server.award_profession_xp("Trainee", {{"pistols", 320}}, 0);
        run(0.2);
        CHECK(mine && profession_xp(*mine, "pistols") == 872);  // 320 x 1.1
        server.apply_match_inspiration("Trainee", "");
        run(0.3);

        // What a kill reports is what it paid (bug report 226): a level-1 foe
        // for a Carbines 7 is 90% (the level gap), not the kill's 1000.
        {
            CHECK(mine && book.level_for(profession_xp(*mine, "carbines")) == 7);
            const int64_t paid_full = server.award_xp(me, 100, "carbines", 6);  // within 5 levels: in full
            const int64_t paid_low = server.award_xp(me, 1000, "carbines", 1);
            run(0.2);
            CHECK(paid_full == 100);
            CHECK(paid_low == level_gap_xp(1000, 7, 1) && paid_low == 900);
            CHECK(server.award_xp(me, 1000, "carbines", 0) == 1000);  // no level: in full
            reported_extra = paid_full + paid_low + 1000;
            CHECK(mine && profession_xp(*mine, "carbines") == 4670 + reported_extra);
        }

        // A killing blow counts only the health it took, not its overkill (a
        // level-90 brute's, so its cap of 1,008 is no limit for a level-1's health).
        {
            GameServer::NpcCombatSpec brute_spec;
            brute_spec.level = 90;
            const uint32_t brute = server.add_combat_npc("Brute", {6, 0, 6}, 0, 0, brute_spec);
            const double health = server.health_of(me);
            CHECK(health > 0);
            server.npc_melee(brute, me, 5000, DamageType::melee);
            run(0.2);
            CHECK(!server.alive(me));
            const int64_t gained = mine ? profession_xp(*mine, "unarmored") - 287 : -1;
            const int64_t due = std::min<int64_t>(int64_t(health * 6), level_unit_xp(90));
            CHECK(gained >= due - 1 && gained <= due + 1);  // not 30,000
        }
        client.disconnect();
        run(0.1);
    }
    {
        SqliteCharacterStore store(db_path);
        const auto saved = store.find_by_name("Trainee");
        CHECK(saved.has_value());
        const auto progress = saved ? store.list_professions(saved->id) : std::vector<ProfessionProgress>{};
        CHECK(profession_xp(progress, "carbines") == 4670 + reported_extra);
        CHECK(saved && store.get_extra(saved->id, "perks:carbines") == "carbines_burst_control");
        CHECK(saved && store.get_extra(saved->id, "paid_perks:carbines") == "carbines_burst_control");
        CHECK(profession_xp(progress, "pistols") == 872);

        // Rewarded while away (on a battle's server): saved for when they're back.
        net::LoopbackHub links;
        net::LoopbackLink srv_link{links, {1, 1}};
        ServerConfig config;
        config.catalog = &catalog;
        config.professions = &book;
        GameServer server(srv_link, world, config, &store);
        server.award_profession_xp("Trainee", {{"carbines", 200}, {"bounty_hunter", 792}}, 240);
        const auto later = saved ? store.list_professions(saved->id) : std::vector<ProfessionProgress>{};
        CHECK(profession_xp(later, "carbines") == 4990 + reported_extra);  // + 200 + 120: away too
        CHECK(profession_xp(later, "bounty_hunter") == 0);  // no licence: none, as here (bug report 76)
        CHECK(profession_xp(later, "rifles") == 0);
        CHECK(profession_xp(later, "unarmored") >= 393);  // 262 + 120 (+ the killing blow's above)
        // A battle's while away, as given.
        CHECK(server.award_profession_xp("Trainee", {{"carbines", 25}}, 0, true) == 25);
        CHECK(profession_xp(saved ? store.list_professions(saved->id) : std::vector<ProfessionProgress>{}, "carbines") ==
              5015 + reported_extra);
    }
    std::filesystem::remove(db_path);
}

// The Force (docs/JEDI.md, J4): any two professions at 100 call a quest over
// the comm; until it's done the profession's shut (no saber in a loadout, no
// Force pool, no trainer); done, it opens: the pool, the saber, its perks.
void test_server_force() {
    const auto root = repo_root();
    const auto db_path = std::filesystem::temp_directory_path() / "swbfo_force_test.sqlite";
    std::filesystem::remove(db_path);
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    ProfessionBook book;
    book.load(root / "game" / "professions" / "professions.ini");
    SpecialistBook specialists;
    specialists.load(root / "game" / "professions" / "specialists.ini");
    const ProfessionDef* force = book.find("force");
    CHECK(force && force->unlock == "force_awakening" && force->category == ProfessionCategory::weapon);
    CHECK(book.for_archetype("lightsaber") && book.for_archetype("lightsaber")->id == "force");
    CHECK(book.for_archetype("melee") && book.for_archetype("melee")->id == "melee");
    CHECK(catalog.find("ls_temple") && catalog.find("quest_temple_kyber"));
    QuestBook quests;
    {
        QuestDef call;
        call.id = "force_awakening";
        call.title = "The Call";
        call.giver = "A Voice in the Force";
        call.calls_any = {2, 100};
        QuestStep go;
        go.kind = QuestStepKind::go_to;
        go.text = "Go to the ruins";
        go.where = Vec3{0, 0, 0};
        go.radius = 50;
        call.steps.push_back(go);
        quests.add(call);
    }
    Heightfield ground{201, 2.0, -200, -200, std::vector<float>(201 * 201, 0.0f)};
    World world{ground};
    {
        SqliteCharacterStore store(db_path);
        uint64_t saber = 0;
        {
            const CharacterRecord seeker = store.create("Seeker", {0, 0, 0}, 0);
            ensure_starter_kit(store, seeker.id);
            const std::vector<ProfessionProgress> progress{{.id = "unarmored", .xp = book.xp_for_level(100)},
                                                           {.id = "melee", .xp = book.xp_for_level(99)}};
            store.save_professions(seeker.id, progress);
            ItemInstance item;
            item.owner_id = seeker.id;
            item.def_id = "ls_temple";
            saber = store.grant_item(item).id;
        }
        net::LoopbackHub links;
        net::Endpoint server_ep{1, 1}, client_ep{2, 1};
        net::LoopbackLink srv_link{links, server_ep};
        net::LoopbackLink cli_link{links, client_ep};
        ServerConfig config;
        config.catalog = &catalog;
        config.professions = &book;
        config.specialists = &specialists;
        config.pvp_enabled = false;
        config.spawn = {0, 0, 0};
        GameServer server(srv_link, world, config, &store);
        server.set_quests(&quests, {}, {});
        server.set_vendors({{"Keeper", "trainer", {0, 0, 0}, 4, "force"}});
        GameClient client(cli_link, world, ClientConfig{.server = server_ep, .name = "Seeker"});
        double now = 0;
        const auto run = [&](double seconds) {
            for (const double end = now + seconds; now < end; now += 1.0 / 60.0) {
                server.update(now);
                client.update(now);
            }
        };
        run(0.5);
        CHECK(client.status() == GameClient::Status::connected);
        const uint32_t me = client.entity_id();
        const auto quest_state = [&]() -> const QuestProgress* {
            const auto* journal = server.quests_of(me);
            if (journal == nullptr) return nullptr;
            for (const QuestProgress& q : *journal) {
                if (q.id == "force_awakening") return &q;
            }
            return nullptr;
        };
        const auto save_saber = [&] {
            CharacterLoadout lo = client.char_loadouts().at(0);
            lo.primary_id = saber;
            client.save_loadout(lo);
            run(0.3);
            return client.char_loadouts().at(0).primary_id == saber;
        };
        const auto force_perks = [&]() -> std::vector<std::string> {
            for (const ProfessionProgress& p : client.professions().professions) {
                if (p.id == "force") return p.perks;
            }
            return {};
        };

        // One profession at 100 (Melee at 99): not called; shut.
        CHECK(quest_state() == nullptr);
        CHECK(!save_saber());
        CHECK(client.player_status().notice.find("needs the Force profession") != std::string::npos);
        CHECK(client.character_stats().move.max_force == 0 && server.state_of(me)->force == 0);
        server.award_profession_xp("Seeker", {{"force", 1000}}, 0);  // no experience while shut
        run(0.2);
        CHECK(profession_xp(*server.professions_of(me), "force") == 0);
        server.award_credits(me, 5000);
        run(0.2);
        client.service(net::ServiceRequest::learn_perk, "force_push", 0, 0);
        run(0.3);
        CHECK(force_perks().empty());

        // Melee to 100, a second: the Force calls; standing at the ruins, it's done at once.
        const int64_t to_100 = book.xp_for_level(100) - book.xp_for_level(99) + 1;
        server.award_profession_xp("Seeker", {{"melee", to_100}}, 0);
        run(0.5);
        CHECK(quest_state() != nullptr && quest_state()->done);
        CHECK(near(client.character_stats().move.max_force, force_pool_size, 1e-9));
        CHECK(server.state_of(me)->force > 0);
        CHECK(save_saber());
        // Its experience counts now; at 5 the trainer teaches Push.
        server.award_profession_xp("Seeker", {{"force", book.xp_for_level(5)}}, 0);
        run(0.3);
        CHECK(book.level_for(profession_xp(*server.professions_of(me), "force")) == 5);
        client.service(net::ServiceRequest::learn_perk, "force_push", 0, 0);
        run(0.4);
        CHECK((force_perks() == std::vector<std::string>{"force_push"}));

        // Its powers (J5). Push: a beast 6 m ahead (in its 120 degree cone,
        // facing -Z) is thrown back and knocked down, one off to the side
        // isn't; 50 of the pool spent, and with less it's refused.
        GameServer::NpcCombatSpec beast;
        beast.actor_kind = 2;
        beast.passive = true;
        beast.max_health = 5000;
        const uint32_t ahead = server.add_combat_npc("Womp Rat", {0, 0, -6}, 0, 0, beast);
        const uint32_t aside = server.add_combat_npc("Womp Rat", {8, 0, 2}, 0, 0, beast);
        const auto use = [&](const char* id) {
            net::SpecialistRequest r;
            r.action = net::SpecialistRequest::use_ability;
            r.id = id;
            r.position = {0, 1, -6};  // (the crosshair on the one ahead)
            client.specialist_request(r);
            run(0.6);  // (past its cooldown)
        };
        run(8.0);  // (the pool full: 15 a second)
        CHECK(near(server.state_of(me)->force, force_pool_size, 1e-6));
        use("frc_push");
        const auto ahead_now = server.npc_info(ahead);
        const auto aside_now = server.npc_info(aside);
        CHECK(ahead_now && ahead_now->state.position.z < -9 && ahead_now->state.stagger > 0.2);
        CHECK(ahead_now && ahead_now->health < ahead_now->max_health);  // (its 5)
        CHECK(aside_now && aside_now->state.velocity.length() < 0.5);
        CHECK(server.state_of(me)->force > 50 && server.state_of(me)->force < 50 + 0.65 * force_pool_regen);
        use("frc_push");
        use("frc_push");  // (not 50 left for a third)
        CHECK(server.state_of(me)->force < 50);
        CHECK(client.player_status().notice.find("not enough Force") != std::string::npos);
        // Pull (its pair: Push given up, for free): one 20 m off (where the
        // crosshair is) brought to the user's feet. (The one pushed ran off,
        // hurt: a passive beast flees.)
        client.service(net::ServiceRequest::forget, "force_push", 0, 0);
        client.service(net::ServiceRequest::learn_perk, "force_pull", 0, 0);
        run(8.0);
        const uint32_t far_one = server.add_combat_npc("Womp Rat", {0, 0, -20}, 0, 0, beast);
        run(0.1);
        use("frc_pull");
        run(0.7);  // (its arc's 1.2 s)
        const auto pulled = server.npc_info(far_one);
        CHECK(pulled && std::hypot(pulled->state.position.x, pulled->state.position.z) < 4.5);
        // Heal (85): 250 health back, for 60 of the pool.
        server.award_profession_xp("Seeker", {{"force", book.xp_for_level(85)}}, 0);
        server.award_credits(me, 500000);
        run(0.3);
        client.service(net::ServiceRequest::learn_perk, "force_heal", 0, 0);
        server.npc_melee(far_one, me, 400, DamageType::melee);
        run(8.0);
        const double wounded = server.health_of(me);
        CHECK(wounded > 0 && wounded < server.health_of(me) + 1);
        use("frc_heal");
        CHECK(server.health_of(me) > wounded + 200);
        CHECK(server.state_of(me)->force < force_pool_size - 50);
        // Choke (45, held): the one ahead lifted off the ground by the
        // throat, helpless and hurt while the key's down, 40 of the pool and
        // then 15 a second; let go, it drops. (The others out of the way.)
        server.remove_npc(ahead);
        server.remove_npc(aside);
        server.remove_npc(far_one);
        client.service(net::ServiceRequest::learn_perk, "force_choke", 0, 0);
        run(8.0);
        const uint32_t choked = server.add_combat_npc("Womp Rat", {0, 0, -8}, 0, 0, beast);
        run(0.1);
        use("frc_choke");
        const auto lifted = server.npc_info(choked);
        CHECK(lifted && lifted->state.position.y > 0.5 && lifted->state.stagger > 0.1);
        CHECK(lifted && lifted->health < lifted->max_health - 50);  // (150 a second)
        const double choking = server.state_of(me)->force;
        CHECK(choking < force_pool_size - 40 - 5 && choking > force_pool_size - 40 - 15);
        net::SpecialistRequest let_go;
        let_go.action = net::SpecialistRequest::cancel_action;
        client.specialist_request(let_go);
        run(1.5);
        const auto dropped = server.npc_info(choked);
        CHECK(dropped && dropped->state.position.y < 0.3);
        CHECK(server.state_of(me)->force > choking + 10);  // (refilling again)
        // Lightning (85, Heal's pair): every enemy in its cone hurt, more up
        // close, 20 of the pool a second; held till the pool's out.
        server.remove_npc(choked);
        client.service(net::ServiceRequest::forget, "force_heal", 0, 0);
        client.service(net::ServiceRequest::learn_perk, "force_lightning", 0, 0);
        run(8.0);
        const uint32_t near_one = server.add_combat_npc("Womp Rat", {-2, 0, -4}, 0, 0, beast);
        const uint32_t far_two = server.add_combat_npc("Womp Rat", {3, 0, -12}, 0, 0, beast);
        const uint32_t behind = server.add_combat_npc("Womp Rat", {0, 0, 6}, 0, 0, beast);
        run(0.1);
        use("frc_lightning");
        run(0.4);
        const auto struck_near = server.npc_info(near_one);
        const auto struck_far = server.npc_info(far_two);
        const auto spared = server.npc_info(behind);
        CHECK(struck_near && struck_near->health < struck_near->max_health);
        CHECK(struck_far && struck_far->health < struck_far->max_health);
        CHECK(struck_near && struck_far &&
              struck_near->max_health - struck_near->health > struck_far->max_health - struck_far->health);
        CHECK(spared && spared->health == spared->max_health);
        CHECK(server.state_of(me)->force < force_pool_size - 15 && server.state_of(me)->force > force_pool_size - 25);
        run(5.0);  // (100 at 20 a second)
        CHECK(client.player_status().notice.find("Out of Force") != std::string::npos);
        const double spent = server.state_of(me)->force;
        run(1.0);
        CHECK(server.state_of(me)->force > spent + 10);
        // Saber Throw (45, Choke's pair): the saber in hand flies at the
        // crosshair, through the one in its path (400) and back; one off its
        // path isn't touched; no swing or guard while it's out; 60 Force.
        server.remove_npc(near_one);
        server.remove_npc(far_two);
        server.remove_npc(behind);
        client.service(net::ServiceRequest::forget, "force_choke", 0, 0);
        client.service(net::ServiceRequest::learn_perk, "force_saber_throw", 0, 0);
        run(8.0);
        const uint32_t in_path = server.add_combat_npc("Womp Rat", {0, 0, -6}, 0, 0, beast);
        const uint32_t off_path = server.add_combat_npc("Womp Rat", {6, 0, -6}, 0, 0, beast);
        run(0.1);
        const auto saber_bolt = [&]() -> std::optional<net::BoltState> {  // (as the client has it)
            for (const net::BoltState& b : client.bolts(now)) {
                if (b.kind == Projectile::saber && b.owner == me) return b;
            }
            return std::nullopt;
        };
        use("frc_saber_throw");  // (0.6 s: 18 m out)
        CHECK(server.state_of(me)->force < force_pool_size - 50);
        const auto cut = server.npc_info(in_path);
        const auto missed = server.npc_info(off_path);
        CHECK(cut && cut->max_health - cut->health > 399);
        CHECK(missed && missed->health == missed->max_health);
        const auto flying = saber_bolt();
        CHECK(flying && flying->position.z < -12);
        run(1.0);  // (out to 40 m at 1.33 s, then back in 0.8)
        CHECK(saber_bolt().has_value());
        run(0.8);
        CHECK(!saber_bolt());  // caught
        CHECK(cut && server.npc_info(in_path)->health >= cut->health - 1);  // (once a throw)
        client.disconnect();
        run(0.1);
    }
    std::filesystem::remove(db_path);
}

} // namespace

int main() {
    try {
        test_roster();
        test_training();
        test_perks();
        test_triggers();
        test_server_triggers();
        test_server_level_damage();
    test_server_npc_bonus();
        test_kill_assists();
        test_mechanics();
        test_server_mechanics();
        test_server_melee();
        test_server_professions();
        test_server_force();
    } catch (const std::exception& error) {
        std::printf("FAIL: %s\n", error.what());
        return 1;
    }
    return swbfo::test::finish("profession_test");
}
