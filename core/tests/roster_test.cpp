// The bot roster file (game/items/bot_roster.ini): read, checked, built, and
// drafted from.
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <random>
#include <regex>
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

// A small roster: one side's worth, the other three empty of bots.
std::string small_roster(const std::string& extra) {
    std::string text = R"([rules]
GearTier = 0.4 0.6
[armor]
Id = padded
Pieces = armor_padded_helmet armor_padded_chest
[list]
Id = first
Words = Ann Bo Cy
[names]
Id = plain
Pattern = {first} {1-9}
[names]
Id = mixed
Pattern = 25% X-{1000-9999}
Pattern = Y-{1000-9999}
[names]
Id = few
Pattern = Z-{001-009}
Pattern = W-{a|b}
)";
    for (const char* f : {"rebellion", "empire", "republic", "separatists"}) {
        text += std::format("[side]\nFaction = {}\nBots = {}\nFallback = characters/x/x.gltf\n", f,
                            std::string_view(f) == "republic" ? 12 : 0);
        for (const char* role : {"soldier", "heavy", "sniper", "engineer", "officer", "special"}) {
            text += std::format("Armor = {} padded\nShield = {} psg_mark1\n", role, role);
        }
        text += "[kit]\nName = Rifleman\nWeapons = a b c\nRole = soldier\nWeight = 3\n";
        text += "[kit]\nName = Gunner\nWeapons = d e f\nRole = heavy\nWeight = 1\n";
        for (const char* kit : {"Scout", "Medic", "Sapper"}) {
            text += std::format("[kit]\nName = {}\nWeapons = g h i\nRole = sniper\nWeight = 1\n", kit);
        }
        text += "[look]\nSuit = suit_one\nWeight = 2\nSignature = Rifleman\nNames = plain\n";
        if (std::string_view(f) == "republic") text += extra;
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
        const RosterDef from_file = parse_bot_roster(file);
        const RosterDef& built = stock_roster_def();
        CHECK(from_file.sides.size() == built.sides.size());
        for (size_t i = 0; i < built.sides.size() && i < from_file.sides.size(); ++i) {
            CHECK(from_file.sides[i].kits.size() == built.sides[i].kits.size());
            CHECK(from_file.sides[i].looks.size() == built.sides[i].looks.size());
            CHECK(from_file.sides[i].hand.size() == built.sides[i].hand.size());
        }
        const auto problems = check_bot_roster(built, &catalog);
        for (const std::string& p : problems) std::printf("  roster: %s\n", p.c_str());
        CHECK(problems.empty());
        CHECK(built.sides.size() == playable_factions.size());
    }

    // Names: each style's patterns, words, choices and padded numbers.
    {
        const RosterDef def = parse_bot_roster(small_roster(""));
        CHECK(check_bot_roster(def, nullptr).empty());
        const auto bots = build_bot_roster(def, 3);
        CHECK(bots.size() == 12);
        const std::regex plain("(Ann|Bo|Cy) [1-9]");
        std::set<std::string> names;
        for (const BotProfileEntry& b : bots) {
            CHECK(b.faction == "republic");
            CHECK(std::regex_match(b.name, plain));
            names.insert(b.name);
            CHECK(b.plans.size() == size_t(max_character_loadouts));
            CHECK(b.plans[0].name == "Rifleman");
            CHECK(b.gear_tier >= 0.4 && b.gear_tier <= 0.6);
            CHECK(b.fallback == "override:characters/x/x.gltf");
            CHECK(!b.hand_made && !b.every_match);
        }
        CHECK(names.size() == bots.size());

        RosterDef mixed = def;
        mixed.sides[2].looks[0].names = "mixed";
        mixed.sides[2].bots = 400;
        const std::regex either("X-[0-9]{4}|Y-[0-9]{4}");
        size_t xs = 0;
        for (const BotProfileEntry& b : build_bot_roster(mixed, 5)) {
            CHECK(std::regex_match(b.name, either));
            xs += b.name.starts_with("X-");
        }
        CHECK(xs > 60 && xs < 140);  // its 25%
        // A style that can't name them all: numbered past it, and the check says so.
        RosterDef few = def;
        few.sides[2].looks[0].names = "few";
        few.sides[2].bots = 30;
        const auto padded = build_bot_roster(few, 5);
        std::set<std::string> distinct;
        for (const BotProfileEntry& b : padded) {
            CHECK(std::regex_match(b.name, std::regex("(Z-00[1-9]|W-[ab])( [0-9]+)?")));
            distinct.insert(b.name);
        }
        CHECK(distinct.size() == padded.size());
        bool short_of_names = false;
        for (const std::string& p : check_bot_roster(few, nullptr)) short_of_names |= p.find("names few can make 11 names") != std::string::npos;
        CHECK(short_of_names);
    }

    // Hand-made bots: as written, always there, their names never generated.
    {
        const std::string hand = R"([bot]
Name = Bo 4
Look = suit_one
Species = wookiee
Height = 0.9
Muscle = 0.2
GearTier = 0.8
Rotation = every_match
[loadout]
Kit = Gunner
[loadout]
Name = Own kit
Weapons = x y z
Role = sniper
Shield = psg_mark2_energy
Armor = padded
[loadout]
Kit = Scout
[loadout]
Kit = Medic
[loadout]
Kit = Sapper
[bot]
Name = Cy 9
Look = suit_one
[loadout]
Kit = Rifleman
[loadout]
Kit = Gunner
[loadout]
Kit = Scout
[loadout]
Kit = Medic
[loadout]
Kit = Sapper
)";
        const RosterDef def = parse_bot_roster(small_roster(hand));
        CHECK(check_bot_roster(def, nullptr).empty());
        CHECK(def.side("republic")->hand.size() == 2);
        const auto bots = build_bot_roster(def, 3);
        CHECK(bots.size() == 14);
        const BotProfileEntry& bo = bots[12];
        CHECK(bo.name == "Bo 4" && bo.hand_made && bo.every_match);
        CHECK(bo.species == Species::wookiee && bo.gear_tier == 0.8);
        CHECK(bo.appearance == "{\"height\":0.90,\"muscle\":0.20}");
        CHECK(bo.plans.size() == 5 && bo.plans[0].name == "Gunner" && bo.plans[0].weapons[0] == "d");
        CHECK(bo.plans[1].name == "Own kit" && bo.plans[1].weapons[2] == "z" && bo.plans[1].shield == "psg_mark2_energy");
        CHECK(bo.plans[1].armor.size() == 2);
        CHECK(!bots[13].every_match && bots[13].hand_made);
        for (size_t i = 0; i < 12; ++i) CHECK(bots[i].name != "Bo 4" && bots[i].name != "Cy 9");
        // Its gear stays put whatever else changes: seeded by its name.
        RosterDef more = def;
        more.sides[2].bots = 40;
        const auto again = build_bot_roster(more, 99);
        CHECK(again[40].name == "Bo 4" && again[40].gear_seed == bo.gear_seed);

        // The check finds what's wrong with one.
        RosterDef bad = def;
        bad.sides[2].hand[0].loadouts[0].kit = "Nobody's";
        bad.sides[2].hand[1].name = "Bo 4";
        bad.sides[2].hand[1].loadouts[4].kit = "Rifleman";  // the same kit twice
        RosterHandBot short_one = bad.sides[2].hand[1];
        short_one.name = "Ann 1";
        short_one.loadouts.resize(3);
        bad.sides[2].hand.push_back(short_one);
        const auto problems = check_bot_roster(bad, nullptr);
        bool kit = false, twice = false, same_kit = false, three = false;
        for (const std::string& p : problems) {
            kit |= p.find("Nobody's") != std::string::npos;
            twice |= p.find("two hand-made bots are called Bo 4") != std::string::npos;
            same_kit |= p.find("two of its loadouts are the same (Rifleman)") != std::string::npos;
            three |= p.find("\"Ann 1\" has 3 loadouts; a bot has 5") != std::string::npos;
        }
        CHECK(kit && twice && same_kit && three);

        // Drafting: every-match bots first, then everyone else, each member at
        // random (any one can come first or last).
        const auto pool = roster_for_faction(bots, "republic");
        std::mt19937_64 random(11);
        std::map<std::string, int> first_counts;
        std::set<std::string> lasts;
        for (int trial = 0; trial < 3000; ++trial) {
            const auto order = draft_order(pool, random);
            CHECK(order.size() == pool.size());
            CHECK(order[0]->name == "Bo 4");
            ++first_counts[order[1]->name];
            lasts.insert(order.back()->name);
            std::set<const BotProfileEntry*> unique(order.begin(), order.end());
            CHECK(unique.size() == pool.size());
        }
        CHECK(first_counts.size() == 13);  // every non-every-match bot, sometimes first
        for (const auto& [name, n] : first_counts) CHECK(n > 120 && n < 360);
        CHECK(lasts.size() == 13);
    }

    // What a roster file can't say.
    CHECK(throws("[kit]\nName = x\n"));                         // a kit outside a side
    CHECK(throws("[side]\nFaction = empire\nBots = many\n"));     // not a number
    CHECK(throws("[side]\nFaction = empire\nArmor = pilot x\n"));  // no such role
    CHECK(throws("[side]\nFaction = empire\n[loadout]\nKit = x\n"));  // a loadout outside a bot
    CHECK(throws("[rules]\nSpeed = 3\n"));                      // no such key
    CHECK(throws("[weather]\n"));                               // no such section
    CHECK(!throws(small_roster("")));

    // A look nothing fits, a signature that's another look's, an unknown style.
    {
        RosterDef def = parse_bot_roster(small_roster(""));
        RosterSide& rep = def.sides[2];
        for (RosterKit& kit : rep.kits) kit.only = {"suit_two"};
        rep.looks[0].names = "nobody";
        const auto problems = check_bot_roster(def, nullptr);
        bool fits = false, sig = false, style = false, only = false;
        for (const std::string& p : problems) {
            fits |= p.find("no kit fits it") != std::string::npos;
            sig |= p.find("is only for other looks") != std::string::npos;
            style |= p.find("no [names] style nobody") != std::string::npos;
            only |= p.find("Only names suit_two") != std::string::npos;
        }
        CHECK(fits && sig && style && only);

        // Every look needs five kits that fit it; a special unit, five of its own.
        RosterDef few = parse_bot_roster(small_roster(""));
        few.sides[2].kits.resize(4);
        bool four = false;
        for (const std::string& p : check_bot_roster(few, nullptr)) four |= p.find("only 4 kits fit it") != std::string::npos;
        CHECK(four);
        RosterDef special = parse_bot_roster(small_roster(""));
        special.sides[2].looks[0].special = true;
        special.sides[2].kits[0].only = {"suit_one"};  // its signature, its only own kit
        bool own = false;
        for (const std::string& p : check_bot_roster(special, nullptr)) {
            own |= p.find("only 1 kit fits it") != std::string::npos && p.find("special unit") != std::string::npos;
        }
        CHECK(own);
        // ... and with five of its own, its bots carry only those.
        for (RosterKit& kit : special.sides[2].kits) kit.only = {"suit_one"};
        RosterKit stranger = special.sides[2].kits[0];
        stranger.name = "Anyone's";
        stranger.only.clear();
        stranger.weight = 1000;
        special.sides[2].kits.push_back(stranger);
        CHECK(check_bot_roster(special, nullptr).empty());
        for (const BotProfileEntry& b : build_bot_roster(special, 2)) {
            std::set<std::string> names;
            for (const BotLoadoutPlan& plan : b.plans) {
                CHECK(plan.name != "Anyone's");
                names.insert(plan.name);
            }
            CHECK(names.size() == 5);
        }
    }

    return swbfo::test::finish("roster_test");
}
