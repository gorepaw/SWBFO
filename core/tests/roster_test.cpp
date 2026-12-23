// The bot roster file (game/items/bot_roster.ini): read, checked, built, and
// drafted from.
#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <random>
#include <set>
#include <string>

#include "swbfo/core/bot_roster.h"
#include "swbfo/core/items.h"
#include "test.h"

using namespace swbfo::core;

namespace {

std::filesystem::path repo_root() {
    auto root = std::filesystem::current_path();
    while (!root.empty() && !std::filesystem::exists(root / "game" / "items" / "swg_catalog.ini")) {
        auto parent = root.parent_path();
        if (parent == root) break;
        root = parent;
    }
    return root;
}

bool throws(std::string_view text) {
    try {
        (void)parse_bot_roster(text, "test");
    } catch (const std::runtime_error&) {
        return true;
    }
    return false;
}

bool says(const std::vector<std::string>& problems, std::string_view what) {
    for (const std::string& p : problems) {
        if (p.find(what) != std::string::npos) return true;
    }
    std::printf("  no problem saying \"%.*s\" among:\n", int(what.size()), what.data());
    for (const std::string& p : problems) std::printf("    %s\n", p.c_str());
    return false;
}

std::string without_cr(std::string s) {
    std::erase(s, '\r');
    return s;
}

constexpr std::string_view loadout_text = R"(
[loadout]
Name = Rifleman
Primary = wp_bf2_all_rifle Fine
Sidearm = wp_pistol_dl44
Secondary = wp_grenade_thermal
Shield = psg_mark1 Exceptional
Helmet = armor_rebel_battle_helmet
Chest = armor_rebel_battle_chest Flawed
Suit = suit_all_pilot
)";

size_t slot_of(std::string_view slot) {
    return size_t(std::find(worn_slots.begin(), worn_slots.end(), slot) - worn_slots.begin());
}

// Every side, one bot each (the Rebellion's two), five loadouts apiece.
std::string small_roster(const std::string& rebel_extra = "") {
    std::string text;
    int n = 0;
    for (const std::string_view f : playable_factions) {
        text += std::format("[side]\nFaction = {}\nFallback = characters/x_{}/x.gltf\n", f, f);
        const int bots = f == "rebellion" ? 2 : 1;
        for (int b = 0; b < bots; ++b) {
            text += std::format("[bot]\nName = Bot {}\nSpecies = human\nGender = male\nHeight = 40\n"
                                "Shape = muscle 70, jaw 20\nColors = index_color_skin 3, index_style_beard 2\n"
                                "Hair = hum_m_hair_s04\n",
                                ++n);
            if (f == "rebellion" && b == 1) text += rebel_extra;
            for (int i = 0; i < max_character_loadouts; ++i) text += loadout_text;
        }
    }
    return text;
}

} // namespace

int run();
int main() {
    try {
        return run();
    } catch (const std::exception& e) {
        std::printf("FAIL: threw %s\n", e.what());
        return 1;
    }
}

int run() {
    const std::filesystem::path root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");

    // The built-in roster is the file as it stands, and nothing in it is wrong.
    {
        std::ifstream in(root / "game" / "items" / "bot_roster.ini", std::ios::binary);
        const std::string file((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        CHECK(without_cr(file) == without_cr(std::string(stock_roster_text())));
        const RosterDef& built = stock_roster_def();
        CHECK(built.sides.size() == playable_factions.size());
        size_t bots = 0;
        for (const RosterSide& s : built.sides) {
            bots += s.bots.size();
            CHECK(s.bots.size() >= 100);
        }
        CHECK(build_stock_bot_roster().size() == bots);
        const auto problems = check_bot_roster(built, &catalog);
        for (const std::string& p : problems) std::printf("  roster: %s\n", p.c_str());
        CHECK(problems.empty());
    }

    // A bot as it's written: its body, and each loadout's items at their grades.
    {
        const RosterDef def = parse_bot_roster(small_roster("EveryBattle = yes\n"));
        CHECK(check_bot_roster(def, nullptr).empty());
        // (Its Rebel items are wrong for the other sides: only the Rebels' are checked here.)
        for (const std::string& p : check_bot_roster(def, &catalog)) {
            if (p.find("(rebellion)") != std::string::npos) std::printf("  small: %s\n", p.c_str());
            CHECK(p.find("(rebellion)") == std::string::npos);
        }
        CHECK(def.sides.size() == 4 && def.sides[0].bots.size() == 2);
        const RosterBot& b = def.sides[0].bots[0];
        CHECK(b.name == "Bot 1" && b.body.height == 40 && b.body.hair == "hum_m_hair_s04");
        CHECK(b.body.shape.size() == 2 && b.body.shape[0] == std::make_pair(std::string("muscle"), 70));
        CHECK(b.body.colors.size() == 2 && b.body.colors[1].second == 2);
        CHECK(!b.every_battle && def.sides[0].bots[1].every_battle);
        const BotLoadoutPlan& lo = b.loadouts[0];
        CHECK(lo.name == "Rifleman" && lo.suit == "suit_all_pilot" && lo.looks == decltype(lo.looks){});
        CHECK(lo.weapons[0] == (BotItem{"wp_bf2_all_rifle", ItemGrade::fine}));
        CHECK(lo.weapons[1] == (BotItem{"wp_pistol_dl44", ItemGrade::standard}));
        CHECK(lo.shield == (BotItem{"psg_mark1", ItemGrade::exceptional}));
        CHECK(lo.armor[slot_of("helmet")] == (BotItem{"armor_rebel_battle_helmet", ItemGrade::standard}));
        CHECK(lo.armor[slot_of("chest")] == (BotItem{"armor_rebel_battle_chest", ItemGrade::flawed}));
        CHECK(lo.armor[slot_of("boots")].id.empty() && lo.armor[slot_of("back")].id.empty());
        CHECK(bot_appearance_json(b.body) ==
              R"({"height":0.4,"sliders":{"muscle":0.7,"jaw":0.2},"colors":{"index_color_skin":3,"index_style_beard":2},"hair":"hum_m_hair_s04"})");

        const auto roster = build_bot_roster(def);
        CHECK(roster.size() == 5);
        const BotProfileEntry& e = roster[0];
        CHECK(e.faction == "rebellion" && e.plans.size() == 5 && e.appearance == bot_appearance_json(b.body));
        CHECK(e.fallback == "override:characters/x_rebellion/x.gltf");
        CHECK(roster[1].every_match && !roster[0].every_match);

        // Built: in its bodysuit, its weapons at their grades.
        const BotLoadouts built = build_bot_loadouts(e, &catalog);
        const ItemDef* suit = catalog.find("suit_all_pilot");
        CHECK(suit != nullptr && built.worn[0] == "override:" + suit->model_path);
        BotProfileEntry standard = e;
        standard.plans[0].weapons[0].grade = ItemGrade::standard;
        const BotLoadouts plain = build_bot_loadouts(standard, &catalog);
        const WeaponDef* fine_rifle = weapon_in_slot(built.loadouts[0], 0);
        const WeaponDef* rifle = weapon_in_slot(plain.loadouts[0], 0);
        CHECK(fine_rifle != nullptr && rifle != nullptr && fine_rifle->damage > rifle->damage);

        // Its gear's Mk: on its weapons and what it wears, as a player's.
        BotProfileEntry marked = standard;
        marked.mark = 5;
        const BotLoadouts mk5 = build_bot_loadouts(marked, &catalog);
        const WeaponDef* mk5_rifle = weapon_in_slot(mk5.loadouts[0], 0);
        CHECK(mk5_rifle != nullptr && rifle != nullptr && mk5_rifle->damage > rifle->damage * 1.4);
        // (Its armor's and shield's Mk health: flat on each piece.)
        CHECK(stats_for(mk5.loadouts[0]).max_health > stats_for(plain.loadouts[0]).max_health);
        CHECK(mk5.worn[0] == plain.worn[0]);  // (the same look)

        // No bodysuit: its body in what it wears, a look in place of a piece.
        BotProfileEntry bare = e;
        bare.plans[0].suit.clear();
        const std::string armored = build_bot_loadouts(bare, &catalog).worn[0];
        CHECK(!armored.empty() && !armored.starts_with("override:"));
        // (A model's path up to its gender: helmet_{g}.gltf.)
        const auto stem = [&](std::string_view id) {
            const ItemDef* d = catalog.find(id);
            return d == nullptr ? std::string("?") : d->model_path.substr(0, d->model_path.find("{g}"));
        };
        CHECK(armored.find(stem("armor_rebel_battle_helmet")) != std::string::npos);
        bare.plans[0].looks[slot_of("helmet")] = "armor_composite_helmet";
        const std::string shown = build_bot_loadouts(bare, &catalog).worn[0];
        CHECK(shown.find(stem("armor_composite_helmet")) != std::string::npos);
        CHECK(shown.find(stem("armor_rebel_battle_helmet")) == std::string::npos);
        // Nothing worn at all: plain clothes, as a player's.
        bare.plans[0].armor = {};
        bare.plans[0].looks = {};
        CHECK(build_bot_loadouts(bare, &catalog).worn[0] == plain_clothes(catalog, Species::human, Gender::male));
        // With no catalog: named, in its side's soldier's look.
        const BotLoadouts named = build_bot_loadouts(e, nullptr);
        CHECK(named.loadouts.size() == 5 && named.loadouts[0].name == "Rifleman" && named.worn[0] == e.fallback);

        // Drafting: every-battle bots first, then everyone else, each member
        // at random (any one can come first or last).
        RosterDef many = def;
        RosterSide& rebels = many.sides[0];
        const RosterBot model = rebels.bots[0];
        rebels.bots.resize(1);
        rebels.bots[0].every_battle = true;
        for (int i = 0; i < 13; ++i) {
            RosterBot more = model;
            more.name = std::format("Extra {}", i);
            rebels.bots.push_back(more);
        }
        const auto bots = build_bot_roster(many);
        const auto pool = roster_for_faction(bots, "rebellion");
        CHECK(pool.size() == 14);
        std::mt19937_64 random(11);
        std::map<std::string, int> first_counts;
        std::set<std::string> lasts;
        for (int trial = 0; trial < 3000; ++trial) {
            const auto order = draft_order(pool, random);
            CHECK(order.size() == pool.size());
            CHECK(order[0]->name == "Bot 1");
            ++first_counts[order[1]->name];
            lasts.insert(order.back()->name);
            std::set<const BotProfileEntry*> unique(order.begin(), order.end());
            CHECK(unique.size() == pool.size());
        }
        CHECK(first_counts.size() == 13);  // every other bot, sometimes first
        for (const auto& [name, n] : first_counts) CHECK(n > 120 && n < 360);
        CHECK(lasts.size() == 13);
    }

    // What a roster file can't say.
    CHECK(throws("[bot]\nName = x\n"));                                    // a bot outside a side
    CHECK(throws("[side]\nFaction = empire\n[loadout]\nName = x\n"));      // a loadout outside a bot
    CHECK(throws("[side]\nFaction = empire\n[bot]\nHeight = tall\n"));     // not a number
    CHECK(throws("[side]\nFaction = empire\n[bot]\nSpecies = gundark\n"));  // no such species
    CHECK(throws("[side]\nFaction = empire\n[bot]\n[loadout]\nShield = psg_mark1 Shiny\n"));  // no such grade
    CHECK(throws("[side]\nFaction = empire\n[bot]\n[loadout]\nWeapons = a, b, c\n"));  // a key a weapon
    CHECK(throws("[side]\nFaction = empire\n[bot]\n[loadout]\nArmor = armor_x_helmet\n"));  // a key a slot
    CHECK(throws("[side]\nFaction = empire\n[bot]\n[loadout]\nLook = armor_x_helmet\n"));  // a look on its slot
    CHECK(throws("[side]\nFaction = empire\n[bot]\n[loadout]\nLook = tail armor_x_tail\n"));  // a worn slot's
    CHECK(throws("[side]\nFaction = empire\n[bot]\n[loadout]\nSuit = suit_x Fine\n"));  // no grade on a suit
    CHECK(throws("[side]\nFaction = empire\n[bot]\n[loadout]\nPrimary = a Fine Fine\n"));
    CHECK(throws("[side]\nFaction = empire\nBots = 250\n"));               // no such key
    CHECK(throws("[kit]\nName = x\n"));                                   // a named loadout outside a side
    CHECK(throws("[side]\nFaction = empire\n[kit]\nWeight = 60\n"));      // a bot's loadout's, not a named one's
    CHECK(throws("[side]\nFaction = empire\n[kit]\n[loadout]\n"));        // a loadout after a named one: no bot's
    CHECK(throws("[side]\nFaction = empire\n[pool]\n"));                   // no such section
    CHECK(!throws(small_roster()));
    {
        const RosterDef def = parse_bot_roster(
            "[side]\nFaction = empire\n[bot]\nName = x\n[loadout]\nPrimary = wp_a\nSidearm = none\nSuit = none\n");
        const BotLoadoutPlan& lo = def.sides[0].bots[0].loadouts[0];
        CHECK(lo.weapons[0].id == "wp_a" && lo.weapons[1].id.empty() && lo.weapons[2].id.empty() && lo.suit.empty());
        CHECK(def.sides[0].bots[0].mark == 0);
        CHECK(lo.weight == default_loadout_weight);
        const RosterDef weighted = parse_bot_roster(
            "[side]\nFaction = empire\n[bot]\nName = x\n[loadout]\nName = a\nWeight = 60\n[loadout]\nName = b\n"
            "[loadout]\nName = c\nWeight = 0\n");
        CHECK(bot_loadout_weights(build_bot_roster(weighted)[0]) == (std::vector<double>{60, 10, 0}));
        CHECK(parse_bot_roster("[side]\nFaction = empire\n[bot]\nName = x\nMk = 7\n").sides[0].bots[0].mark == 7);
        CHECK(build_bot_roster(parse_bot_roster("[side]\nFaction = empire\n[bot]\nName = x\nMk = 7\n"))[0].mark == 7);
    }

    // What the check finds.
    {
        RosterDef def = parse_bot_roster(small_roster());
        RosterSide& rebels = def.sides[0];
        rebels.bots[1].name = "Bot 1";                  // two of one name
        rebels.bots[1].loadouts.resize(3);              // short of five
        rebels.bots[1].body.height = 120;               // off the slider
        rebels.bots[1].mark = 11;                       // past Mk X
        rebels.bots[0].loadouts[2].weight = 1001;       // past the most
        for (BotLoadoutPlan& l : def.sides[1].bots[0].loadouts) l.weight = 0;  // never any
        BotLoadoutPlan& lo = rebels.bots[0].loadouts[0];
        lo.weapons[0].id = "wp_pistol_dl44";            // a sidearm in the primary's place
        lo.weapons[2].id = "wp_bf2_imp_thermal";        // the Empire's
        lo.suit = "armor_rebel_battle_helmet";          // not a bodysuit
        lo.armor[slot_of("chest")] = {"armor_padded_helmet", ItemGrade::standard};  // a helmet on its chest
        lo.armor[slot_of("back")].grade = ItemGrade::fine;  // a grade on nothing
        lo.looks[slot_of("helmet")] = "wp_bf2_all_rifle";  // nothing to show
        BotLoadoutPlan& other = rebels.bots[0].loadouts[1];
        other.weapons[0].id.clear();                    // no primary
        other.suit = "suit_imp_scout_trooper";          // the Empire's bodysuit
        const auto problems = check_bot_roster(def, &catalog);
        CHECK(says(problems, "two bots are called Bot 1"));
        CHECK(says(problems, "has 3 loadouts; a bot has 5"));
        CHECK(says(problems, "Height runs 0..100"));
        CHECK(says(problems, "Mk runs 0..10"));
        CHECK(says(problems, "Weight runs 0..1000"));
        CHECK(says(problems, "every loadout's Weight is 0"));
        CHECK(says(problems, "its primary wp_pistol_dl44 is a sidearm"));
        CHECK(says(problems, "wp_bf2_imp_thermal is the empire's"));
        CHECK(says(problems, "armor_rebel_battle_helmet isn't a bodysuit"));
        CHECK(says(problems, "its chest armor_padded_helmet goes on the helmet"));
        CHECK(says(problems, "its back is Fine, but it has no back"));
        CHECK(says(problems, "wp_bf2_all_rifle can't be shown as a look"));
        CHECK(says(problems, "loadout 2 (Rifleman) has no primary"));
        CHECK(says(problems, "suit_imp_scout_trooper is the empire's bodysuit"));
        // A fusion cutter is a secondary a bot uses (Bot::choose_mend); a
        // detpack it would never set off.
        RosterDef tools = parse_bot_roster(small_roster());
        tools.sides[0].bots[0].loadouts[0].weapons[2].id = "wp_bf2_all_fusioncutter";
        tools.sides[0].bots[0].loadouts[1].weapons[2].id = "wp_bf2_all_detpack";
        const auto tool_problems = check_bot_roster(tools, &catalog);
        CHECK(!says(tool_problems, "wp_bf2_all_fusioncutter"));
        CHECK(says(tool_problems, "its secondary wp_bf2_all_detpack isn't a grenade"));
        CHECK(bot_uses_secondary(*catalog.find("wp_bf2_all_fusioncutter")) &&
              !bot_uses_secondary(*catalog.find("wp_bf2_all_detpack")));
        for (const char* pack : {"wp_bf2_rep_jetpack", "wp_bf2_imp_dark_jumppack", "wp_bf2_hero_jango_jetpack",
                                 "wp_bf2_hero_boba_jetpack"}) {
            const ItemDef* d = catalog.find(pack);
            CHECK(d != nullptr && bot_uses_secondary(*d) &&
                  catalog.resolve_weapon(*d).projectile == Projectile::jet);
        }
        RosterDef missing = parse_bot_roster(small_roster());
        missing.sides.pop_back();
        CHECK(says(check_bot_roster(missing, nullptr), "no [side] for separatists"));
    }

    // Named loadouts: a bot's loadout named as one has its gear, but for what
    // it writes itself (an item, none, or a grade alone), wherever in its
    // side the named one is written; any other name has only its own.
    {
        const std::string text = R"(
[side]
Faction = rebellion
Fallback = x.gltf
[bot]
Name = Early
[loadout]
Name = Rifleman
Weight = 60
Primary = Fine
Sidearm = none
Boots = armor_rebel_assault_boots Exceptional
Suit = none
Look = helmet armor_composite_helmet, boots none
[loadout]
Name = Own
Primary = wp_bf2_all_rifle
[kit]
Name = Rifleman
Primary = wp_bf2_all_rifle
Sidearm = wp_pistol_dl44 Fine
Secondary = wp_grenade_thermal
Shield = psg_mark1
Helmet = armor_rebel_battle_helmet
Boots = armor_rebel_battle_boots
Suit = suit_all_pilot
Look = boots armor_rebel_assault_boots
[bot]
Name = Late
[loadout]
Name = Rifleman
)";
        const RosterDef def = parse_bot_roster(text);
        const RosterSide& s = def.sides[0];
        CHECK(s.kits.size() == 1 && s.kit("Rifleman") == &s.kits[0] && s.kit("rifleman") == nullptr);
        const BotLoadoutPlan& kit = s.kits[0];
        CHECK(kit.weapons[1] == (BotItem{"wp_pistol_dl44", ItemGrade::fine}) && kit.suit == "suit_all_pilot");
        CHECK(kit.armor[slot_of("helmet")].id == "armor_rebel_battle_helmet" && kit.armor[slot_of("chest")].id.empty());
        // All its named loadout's.
        const BotLoadoutPlan& late = s.bots[1].loadouts[0];
        CHECK(late.name == "Rifleman" && late.weight == default_loadout_weight);
        CHECK(late.weapons == kit.weapons && late.shield == kit.shield && late.armor == kit.armor &&
              late.suit == kit.suit && late.looks == kit.looks);
        // Some of its own.
        const BotLoadoutPlan& early = s.bots[0].loadouts[0];
        CHECK(early.weight == 60);
        CHECK(early.weapons[0] == (BotItem{"wp_bf2_all_rifle", ItemGrade::fine}));  // its grade, their rifle
        CHECK(early.weapons[1].id.empty());                                        // none
        CHECK(early.weapons[2] == kit.weapons[2] && early.shield == kit.shield);
        CHECK(early.armor[slot_of("helmet")] == kit.armor[slot_of("helmet")]);
        CHECK(early.armor[slot_of("boots")] == (BotItem{"armor_rebel_assault_boots", ItemGrade::exceptional}));
        CHECK(early.suit.empty());
        CHECK(early.looks[slot_of("helmet")] == "armor_composite_helmet" && early.looks[slot_of("boots")].empty());
        // No named loadout of its name: only its own.
        const BotLoadoutPlan& own = s.bots[0].loadouts[1];
        CHECK(own.weapons[0].id == "wp_bf2_all_rifle" && own.weapons[1].id.empty() && own.shield.id.empty());
        CHECK(own.armor == decltype(own.armor){} && own.suit.empty());
        // Built as written.
        CHECK(build_bot_roster(def)[1].plans[0] == late);

        // A named loadout's problem is said once, as its own; a bot's own
        // gear's as the bot's.
        std::string broken = text;
        broken.replace(broken.find("Primary = wp_bf2_all_rifle\nSidearm = wp_pistol_dl44"), 26, "Primary = wp_pistol_dl44  ");
        broken.replace(broken.find("Name = Own\nPrimary = wp_bf2_all_rifle"), 37, "Name = Own\nBack = Fine\nPrimary = none");
        broken += "Helmet = armor_rebel_battle_boots\n[kit]\nName = Rifleman\n[kit]\nPrimary = wp_bf2_all_rifle\n";
        const RosterDef bad = parse_bot_roster(broken);
        const auto problems = check_bot_roster(bad, &catalog);
        CHECK(says(problems, "the Rifleman loadout (rebellion): its primary wp_pistol_dl44 is a sidearm"));
        for (const std::string& p : problems) CHECK(p.find("loadout 1 (Rifleman): its primary") == std::string::npos);
        CHECK(says(problems, "Early (rebellion), loadout 2 (Own) has no primary"));
        CHECK(says(problems, "Early (rebellion), loadout 2 (Own): its back is Fine, but it has no back"));
        CHECK(says(problems, "Late (rebellion), loadout 1 (Rifleman): its helmet armor_rebel_battle_boots goes on the boots"));
        CHECK(says(problems, "rebellion: two of its named loadouts are called Rifleman"));
        CHECK(says(problems, "rebellion: a named loadout with no Name"));
        // (Early's loadout 1 has a primary: the named loadout's, at Fine.)
        for (const std::string& p : problems) CHECK(p.find("loadout 1 (Rifleman) has no primary") == std::string::npos);
    }

    return swbfo::test::finish("roster_test");
}
