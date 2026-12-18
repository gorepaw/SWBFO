#include "swbfo/core/bot_roster.h"

#include <algorithm>
#include <array>
#include <format>
#include <set>
#include <span>

namespace swbfo::core {
namespace {

uint64_t next_rng(uint64_t& state) {
    uint64_t z = (state += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

double rand_unit(uint64_t& state) {
    return double(next_rng(state) >> 11) / double(1ull << 53);
}

size_t rand_index(uint64_t& state, size_t n) {
    return n == 0 ? 0 : size_t(next_rng(state) % n);
}

int rand_int(uint64_t& state, int lo, int hi) {  // [lo, hi]
    return lo + int(next_rng(state) % uint64_t(hi - lo + 1));
}

// What a kit is for: its armor and shield.
enum class Role : uint8_t { soldier, heavy, sniper, engineer, officer, special };

// A kit: Battlefront II's weapons for one of its classes, as a bot can use
// them. A bot fires its primary at whatever range it sees someone and throws
// its secondary, so no weapon to charge (mortars, bowcasters, arc casters:
// held down, they never fire), no flamer or melee weapon (in reach only), and
// no gadget in the secondary (only grenades and mines get used). A melee
// kit (docs/JEDI.md: the user wants bots fighting with melee weapons, now and
// then as their main one) carries a two-handed blade and a pistol: the
// pistol at range, the blade once a foe is near (Bot's blade_main).
struct Kit {
    const char* name;
    const char* primary;
    const char* sidearm;
    const char* secondary;
    Role role;
    int weight;               // how often a bot carries it
    const char* only = nullptr;  // the bodysuits it's for (comma-separated), their own weapons; null: any of its side's
    const char* shield = nullptr;  // its own deflector shield; null: its role's
};

enum class Names : uint8_t {
    rebel, wookiee, bothan,                                              // the Rebellion
    trooper, scout, enlisted, officer, tie_pilot, dark_trooper, general,  // the Empire
    clone, arc, commander, naboo, gungan,                                // the Republic
    b1, b2, magnaguard, geonosian, droideka,                             // the Separatists
};

// A look: one of its side's Battlefront II bodysuits (no heroes), how
// common among its bots, the kit it carries most (its first loadout, which a
// bot spawns with half the time and more) and what it's called.
struct Skin {
    const char* suit;
    int weight;
    const char* signature;
    Names names;
    Species species = Species::human;
    bool own_kits_only = false;  // only the kits made for it (a droideka never carries a B1's rifle)
};

struct Side {
    const char* faction;
    std::span<const Kit> kits;
    std::span<const Skin> skins;
    const char* fallback;  // its look with no catalog (or the suit missing from it)
};

// --- The Rebellion ---

constexpr Kit rebel_kits[] = {
    {"Rebel Soldier", "wp_bf2_all_rifle", "wp_pistol_dl44", "wp_grenade_thermal", Role::soldier, 10},
    {"Rebel Veteran", "wp_bf2_all_award_rifle", "wp_bf2_all_award_pistol", "wp_grenade_thermal", Role::soldier, 3},
    {"Rebel Vanguard", "wp_bf2_all_rocket_launcher", "wp_pistol_dl44", "wp_bf2_all_mines", Role::heavy, 6},
    {"Vanguard Elite", "wp_bf2_all_award_rocket_launcher", "wp_pistol_dl44", "wp_bf2_all_mines", Role::heavy, 2},
    {"Rebel Marksman", "wp_bf2_all_sniper_rifle", "wp_pistol_dl44", "wp_grenade_thermal", Role::sniper, 6},
    {"Marksman Elite", "wp_bf2_all_award_sniper_rifle", "wp_bf2_all_award_pistol", "wp_grenade_thermal", Role::sniper,
     2},
    {"Rebel Engineer", "wp_bf2_all_shotgun", "wp_pistol_dl44", "wp_bf2_all_mines", Role::engineer, 6},
    {"Engineer Veteran", "wp_bf2_all_award_shotgun", "wp_pistol_dl44", "wp_bf2_all_mines", Role::engineer, 2},
    {"Rebel Commando", "wp_bf2_all_rifle", "wp_bf2_all_commando_pistol", "wp_grenade_thermal", Role::officer, 4},
    {"Wookiee Warrior", "wp_bf2_wok_torpedo_launcher", "wp_pistol_dl44", "wp_bf2_wok_thermal", Role::special, 4,
     "suit_all_wookiee"},
    {"Rebel Brawler", "wp_melee_vibro_axe", "wp_pistol_dl44", "wp_grenade_thermal", Role::soldier, 3},
    {"Wookiee Berserker", "wp_melee_kashyyyk_bladestick", "wp_pistol_dl44", "wp_bf2_wok_thermal", Role::special, 3,
     "suit_all_wookiee"},
};

constexpr Skin rebel_skins[] = {
    {"suit_all_soldier", 30, "Rebel Soldier", Names::rebel},
    {"suit_all_fleet_trooper", 12, "Rebel Soldier", Names::rebel},
    {"suit_all_vanguard", 12, "Rebel Vanguard", Names::rebel},
    {"suit_all_engineer", 12, "Rebel Engineer", Names::rebel},
    {"suit_all_marksman", 12, "Rebel Marksman", Names::rebel},
    {"suit_all_hoth_trooper", 8, "Rebel Soldier", Names::rebel},
    {"suit_all_hoth_marksman", 5, "Rebel Marksman", Names::rebel},
    {"suit_all_pilot", 4, "Rebel Engineer", Names::rebel},
    {"suit_all_bothan_spy", 3, "Rebel Commando", Names::bothan, Species::bothan},
    {"suit_all_wookiee", 4, "Wookiee Warrior", Names::wookiee, Species::wookiee},
};

// --- The Empire ---

constexpr Kit empire_kits[] = {
    {"Stormtrooper", "wp_rifle_e11", "wp_bf2_imp_pistol", "wp_bf2_imp_thermal", Role::soldier, 10},
    {"Stormtrooper Veteran", "wp_bf2_imp_award_rifle", "wp_bf2_imp_award_pistol", "wp_bf2_imp_thermal",
     Role::soldier, 3},
    {"Shock Trooper", "wp_bf2_imp_rocket_launcher", "wp_bf2_imp_pistol", "wp_bf2_imp_mines", Role::heavy, 6},
    {"Shock Trooper Elite", "wp_bf2_imp_award_rocket_launcher", "wp_bf2_imp_pistol", "wp_bf2_imp_mines", Role::heavy,
     2},
    {"Scout Trooper", "wp_bf2_imp_sniper_rifle", "wp_bf2_imp_pistol", "wp_bf2_imp_thermal", Role::sniper, 6},
    {"Scout Trooper Elite", "wp_bf2_imp_award_sniper_rifle", "wp_bf2_imp_award_pistol", "wp_bf2_imp_thermal",
     Role::sniper, 2},
    {"Imperial Engineer", "wp_bf2_imp_shotgun", "wp_bf2_imp_pistol", "wp_bf2_imp_mines", Role::engineer, 6},
    {"Engineer Veteran", "wp_bf2_imp_award_shotgun", "wp_bf2_imp_pistol", "wp_bf2_imp_mines", Role::engineer, 2},
    {"Imperial Officer", "wp_rifle_e11", "wp_bf2_imp_sonic_blaster", "wp_bf2_imp_thermal", Role::officer, 4},
    {"Storm Commando", "wp_rifle_e11", "wp_bf2_imp_commando_pistol", "wp_bf2_imp_thermal", Role::special, 3},
    {"Imperial Enforcer", "wp_melee_electric_polearm", "wp_bf2_imp_pistol", "wp_bf2_imp_thermal", Role::soldier, 3},
};

constexpr Skin empire_skins[] = {
    {"suit_imp_bf_stormtrooper", 30, "Stormtrooper", Names::trooper},
    {"suit_imp_stormtrooper", 15, "Stormtrooper", Names::trooper},
    {"suit_imp_shocktrooper", 12, "Shock Trooper", Names::trooper},
    {"suit_imp_scout_trooper", 12, "Scout Trooper", Names::scout},
    {"suit_imp_snowtrooper", 8, "Stormtrooper", Names::trooper},
    {"suit_imp_gunner", 6, "Imperial Engineer", Names::enlisted},
    {"suit_imp_officer", 5, "Imperial Officer", Names::officer},
    {"suit_imp_pilot", 4, "Imperial Engineer", Names::tie_pilot},
    {"suit_imp_atat_driver", 3, "Imperial Engineer", Names::enlisted},
    {"suit_imp_atat_commander", 2, "Imperial Officer", Names::general},
    {"suit_imp_dark_trooper", 3, "Storm Commando", Names::dark_trooper},
};

// --- The Republic ---

constexpr const char* naboo_suits = "suit_rep_naboo_guard,suit_rep_naboo_guard_blue,suit_rep_gungan";

constexpr Kit republic_kits[] = {
    {"Clone Trooper", "wp_rifle_dc15", "wp_bf2_rep_pistol", "wp_bf2_rep_thermal", Role::soldier, 10},
    {"Clone Veteran", "wp_bf2_rep_award_rifle", "wp_bf2_rep_award_pistol", "wp_bf2_rep_thermal", Role::soldier, 3},
    {"Heavy Trooper", "wp_heavy_rocket_launcher", "wp_bf2_rep_pistol", "wp_bf2_rep_mines", Role::heavy, 6},
    {"Heavy Trooper Elite", "wp_bf2_rep_award_rocket_launcher", "wp_bf2_rep_pistol", "wp_bf2_rep_mines", Role::heavy,
     2},
    {"Clone Sharpshooter", "wp_bf2_rep_sniper_rifle", "wp_bf2_rep_pistol", "wp_bf2_rep_thermal", Role::sniper, 6},
    {"Sharpshooter Elite", "wp_bf2_rep_award_sniper_rifle", "wp_bf2_rep_award_pistol", "wp_bf2_rep_thermal",
     Role::sniper, 2},
    {"Clone Engineer", "wp_bf2_rep_shotgun", "wp_bf2_rep_pistol", "wp_bf2_rep_mines", Role::engineer, 6},
    {"Engineer Veteran", "wp_bf2_rep_award_shotgun", "wp_bf2_rep_pistol", "wp_bf2_rep_mines", Role::engineer, 2},
    {"Clone Commander", "wp_bf2_rep_chaingun", "wp_bf2_rep_commando_pistol", "wp_bf2_rep_thermal", Role::officer, 4},
    {"Jet Trooper", "wp_bf2_rep_emp_launcher", "wp_bf2_rep_commando_pistol", "wp_bf2_rep_thermal", Role::special, 3},
    {"ARC Trooper", "wp_rifle_dc15", "wp_bf2_rep_commando_pistol", "wp_bf2_rep_thermal", Role::special, 3},
    {"Naboo Guard", "wp_bf2_gar_rifle", "wp_bf2_gar_pistol", "wp_bf2_gar_thermal", Role::soldier, 6, naboo_suits},
    {"Naboo Heavy", "wp_bf2_gar_torpedo_launcher", "wp_bf2_gar_targetpistol", "wp_bf2_gar_thermal", Role::heavy, 3,
     naboo_suits},
    {"Gungan Warrior", "wp_bf2_gar_rifle", "wp_bf2_gar_pistol", "wp_bf2_gun_booma", Role::soldier, 6,
     "suit_rep_gungan"},
    {"Wookiee Warrior", "wp_bf2_wok_torpedo_launcher", "wp_bf2_rep_pistol", "wp_bf2_wok_thermal", Role::special, 4,
     "suit_rep_kashyyyk_wookiee"},
    // (A Gungan's electropole; a Wookiee's bladestick.)
    {"Gungan Guard", "wp_melee_electric_polearm", "wp_bf2_gar_pistol", "wp_bf2_gun_booma", Role::soldier, 4,
     "suit_rep_gungan"},
    {"Wookiee Berserker", "wp_melee_kashyyyk_bladestick", "wp_bf2_rep_pistol", "wp_bf2_wok_thermal", Role::special, 3,
     "suit_rep_kashyyyk_wookiee"},
};

constexpr Skin republic_skins[] = {
    {"suit_rep_clone_p2", 25, "Clone Trooper", Names::clone},
    {"suit_rep_clone_p1", 15, "Clone Trooper", Names::clone},
    {"suit_rep_heavy_trooper", 10, "Heavy Trooper", Names::clone},
    {"suit_rep_sharpshooter", 10, "Clone Sharpshooter", Names::clone},
    {"suit_rep_felucia_trooper", 6, "Clone Trooper", Names::clone},
    {"suit_rep_jet_trooper", 4, "Jet Trooper", Names::clone},
    {"suit_rep_ep3_jet_trooper", 4, "Jet Trooper", Names::clone},
    {"suit_rep_arc_trooper", 4, "ARC Trooper", Names::arc},
    {"suit_rep_commander", 3, "Clone Commander", Names::commander},
    {"suit_rep_clone_pilot", 3, "Clone Engineer", Names::clone},
    {"suit_rep_armored_pilot", 3, "Clone Engineer", Names::clone},
    {"suit_rep_naboo_guard", 3, "Naboo Guard", Names::naboo},
    {"suit_rep_naboo_guard_blue", 3, "Naboo Guard", Names::naboo},
    {"suit_rep_gungan", 2, "Gungan Warrior", Names::gungan},
    {"suit_rep_kashyyyk_wookiee", 3, "Wookiee Warrior", Names::wookiee, Species::wookiee},
};

// --- The Separatists ---

constexpr Kit separatist_kits[] = {
    {"B1 Battle Droid", "wp_carbine_e5", "wp_bf2_cis_pistol", "wp_bf2_cis_thermal", Role::soldier, 10},
    {"B1 Veteran", "wp_bf2_cis_award_rifle", "wp_bf2_cis_award_pistol", "wp_bf2_cis_thermal", Role::soldier, 3},
    {"Rocket Droid", "wp_bf2_cis_rocket_launcher", "wp_bf2_cis_pistol", "wp_bf2_cis_mines", Role::heavy, 6},
    {"Rocket Droid Elite", "wp_bf2_cis_award_rocket_launcher", "wp_bf2_cis_pistol", "wp_bf2_cis_mines", Role::heavy,
     2},
    {"Assassin Droid", "wp_bf2_cis_sniper_rifle", "wp_bf2_cis_pistol", "wp_bf2_cis_thermal", Role::sniper, 6},
    {"Assassin Droid Elite", "wp_bf2_cis_award_sniper_rifle", "wp_bf2_cis_award_pistol", "wp_bf2_cis_thermal",
     Role::sniper, 2},
    {"Engineer Droid", "wp_bf2_cis_shotgun", "wp_bf2_cis_pistol", "wp_bf2_cis_mines", Role::engineer, 6},
    {"Engineer Droid Veteran", "wp_bf2_cis_award_shotgun", "wp_bf2_cis_pistol", "wp_bf2_cis_mines", Role::engineer,
     2},
    {"Super Battle Droid", "wp_bf2_cis_wrist_blaster", "wp_bf2_cis_wrist_trishot", "wp_bf2_cis_thermal",
     Role::special, 8, "suit_cis_sbdroid"},
    {"Super Battle Droid Elite", "wp_bf2_cis_award_wrist_blaster", "wp_bf2_cis_wrist_trishot", "wp_bf2_cis_thermal",
     Role::special, 3, "suit_cis_sbdroid"},
    {"Rocket Super Battle Droid", "wp_bf2_cis_wrist_rocket", "wp_bf2_cis_wrist_trishot", "wp_bf2_cis_mines",
     Role::heavy, 3, "suit_cis_sbdroid"},
    {"MagnaGuard", "wp_bf2_cis_bulldog", "wp_bf2_cis_commando_pistol", "wp_bf2_cis_thermal", Role::officer, 6,
     "suit_cis_magnaguard"},
    {"MagnaGuard Electrostaff", "wp_melee_electric_polearm", "wp_bf2_cis_commando_pistol", "wp_bf2_cis_thermal",
     Role::officer, 6, "suit_cis_magnaguard"},
    {"Geonosian Warrior", "wp_carbine_e5", "wp_pistol_geonosian", "wp_bf2_cis_thermal", Role::soldier, 6,
     "suit_cis_geonosian"},
    // Battlefront II's special unit: its twin blasters and its own shield
    // (cis_weap_walk_droideka_shield, as the Deflector Shield slot has it).
    {"Droideka", "wp_bf2_cis_droideka_repeater", "wp_bf2_cis_pistol", "wp_bf2_cis_thermal", Role::special, 6,
     "suit_cis_droideka", "psg_droideka"},
};

// The B1s in Battlefront's class markings (side/cis.lvl's OverrideTexture),
// each its class's kit first: the assault droid's red with rockets, the
// assassin droid's camouflage with a sniper rifle, the engineer droid's
// orange with a shotgun and mines. (The pilot's blue and the marine's green
// have no kit of their own here.)
constexpr Skin separatist_skins[] = {
    {"suit_cis_bdroid", 30, "B1 Battle Droid", Names::b1},
    {"suit_cis_assault_droid", 10, "Rocket Droid", Names::b1},
    {"suit_cis_assassin_droid", 10, "Assassin Droid", Names::b1},
    {"suit_cis_engineer_droid", 10, "Engineer Droid", Names::b1},
    {"suit_cis_sbdroid", 25, "Super Battle Droid", Names::b2},
    {"suit_cis_magnaguard", 8, "MagnaGuard", Names::magnaguard},
    {"suit_cis_geonosian", 7, "Geonosian Warrior", Names::geonosian},
    {"suit_cis_droideka", 12, "Droideka", Names::droideka, Species::human, true},
};

constexpr std::array<Side, 4> sides{{
    {"rebellion", rebel_kits, rebel_skins, "override:characters/all_inf_soldier/all_inf_soldier.gltf"},
    {"empire", empire_kits, empire_skins, "override:characters/imp_inf_stormtrooper/imp_inf_stormtrooper.gltf"},
    {"republic", republic_kits, republic_skins, "override:characters/rep_inf_ep3trooper/rep_inf_ep3trooper.gltf"},
    {"separatists", separatist_kits, separatist_skins, "override:characters/cis_inf_bdroid/cis_inf_bdroid.gltf"},
}};

// --- Names (all invented) ---

constexpr const char* given_names[] = {
    "Aric",  "Bren",  "Cade",  "Davin", "Eron",  "Fenn",  "Galen", "Hobb",  "Ivo",   "Jaren", "Kael",  "Lorn",
    "Marek", "Nash",  "Orin",  "Pell",  "Quill", "Rhet",  "Soren", "Tav",   "Ulric", "Varr",  "Wes",   "Yorr",
    "Zane",  "Adan",  "Brask", "Corin", "Dario", "Edric", "Falk",  "Gared", "Halen", "Jory",  "Kesh",  "Lyle",
    "Moro",  "Niles", "Oskar", "Pryor", "Ronan", "Silas", "Tobin", "Vance", "Willem", "Xan",  "Yann",  "Dex",
    "Rook",  "Teague", "Bram", "Cael",  "Darr",  "Emmet", "Garrick", "Hale", "Jon",   "Kip",   "Mace",  "Ned",
};

constexpr const char* surnames[] = {
    "Abrin",  "Balor",  "Carrow", "Dorne",  "Elsk",   "Farro",  "Gaskin", "Harlan", "Iver",   "Jessop", "Kavar",
    "Lusk",   "Morrow", "Nehl",   "Orrin",  "Pask",   "Quarne", "Rusk",   "Selby",  "Tarrow", "Ulvan",  "Vesk",
    "Wynne",  "Yarrow", "Zorn",   "Ansel",  "Brakke", "Corvin", "Dask",   "Ebbe",   "Fallon", "Grell",  "Hask",
    "Ivers",  "Jarro",  "Kell",   "Lanner", "Merrin", "Norcross", "Oddo", "Prell",  "Ravik",  "Stavin", "Tolle",
    "Uhl",    "Varn",   "Wexley", "Brannock", "Cray", "Dunmore", "Esker", "Fennick", "Gorran", "Holt",  "Jensk",
    "Karst",  "Lomax",  "Marlo",  "Nask",   "Orlan",  "Pyke",   "Rhone",  "Sarne",  "Thrane", "Venner", "Wold",
};

constexpr const char* wookiee_heads[] = {"Gral", "Rrow", "Kitch", "Lohr", "Shyr", "Tarf", "Wul", "Mahr", "Gorr",
                                         "Chor", "Hrrn", "Snoor", "Ooroo", "Kerr", "Barr", "Vyrr", "Drahh", "Tyyr"};
constexpr const char* wookiee_tails[] = {"bacca", "rrak", "yyk", "wook", "arr", "ooa", "raa", "kka", "shyyk", "roo",
                                         "hhan", "ivv"};

constexpr const char* bothan_given[] = {"Borl", "Koth", "Tavik", "Asra", "Kerl", "Brey", "Feyn", "Melk",
                                        "Sorn", "Dravel", "Ilt", "Vosk", "Tryn", "Pesh"};
constexpr const char* bothan_clans[] = {"Var'tel", "Dosh'mar", "Kel'vor", "Ral'eth", "Tor'sa", "Mek'lan",
                                        "Vey'dra", "Sor'ul", "Bel'kat", "Hor'esk"};

constexpr const char* gungan_given[] = {"Roos", "Bimba", "Dulo", "Mosa", "Tibbo", "Gonga", "Peppa", "Weezo",
                                        "Neebo", "Sulla", "Moopa", "Kubba", "Lobo", "Fassa"};
constexpr const char* gungan_family[] = {"Tarpo", "Binko", "Waddo", "Nooba", "Gubbo", "Fimba", "Lompa", "Jibba",
                                         "Mekka", "Sappa", "Doomba", "Rilla"};

constexpr const char* geonosian_heads[] = {"Tik", "Zhar", "Klik", "Vrex", "Sizz", "Krr", "Dzak", "Xith",
                                           "Trrk", "Zekk", "Chak", "Vizz"};
constexpr const char* geonosian_tails[] = {"'ka", "'zix", "nar", "'tik", "ezz", "'vor", "ix", "'chak", "'zz", "uk"};

template <size_t N>
const char* pick(uint64_t& rng, const char* const (&list)[N]) {
    return list[rand_index(rng, N)];
}

std::string make_name(Names style, uint64_t& rng) {
    switch (style) {
    case Names::rebel:
        return std::format("{} {}", pick(rng, given_names), pick(rng, surnames));
    case Names::wookiee:
        return std::format("{}{}", pick(rng, wookiee_heads), pick(rng, wookiee_tails));
    case Names::bothan:
        return std::format("{} {}", pick(rng, bothan_given), pick(rng, bothan_clans));
    case Names::trooper:
        return std::format("TK-{}", rand_int(rng, 100, 9999));
    case Names::scout:
        return std::format("Scout-{}", rand_int(rng, 10, 999));
    case Names::enlisted: {
        constexpr const char* ranks[] = {"Pvt.", "Cpl.", "Sgt.", "Spc."};
        return std::format("{} {}", pick(rng, ranks), pick(rng, surnames));
    }
    case Names::officer: {
        constexpr const char* ranks[] = {"Lt.", "Capt.", "Cmdr.", "Maj."};
        return std::format("{} {}", pick(rng, ranks), pick(rng, surnames));
    }
    case Names::tie_pilot:
        return std::format("DS-{}-{}", rand_int(rng, 1, 99), rand_int(rng, 1, 9));
    case Names::dark_trooper:
        return std::format("DT-{}", rand_int(rng, 10, 999));
    case Names::general: {
        constexpr const char* ranks[] = {"Col.", "Gen.", "Maj."};
        return std::format("{} {}", pick(rng, ranks), pick(rng, surnames));
    }
    case Names::clone:
        return std::format("CT-{}", rand_int(rng, 1000, 9999));
    case Names::arc:
        return std::format("ARC-{}", rand_int(rng, 10, 9999));
    case Names::commander:
        return std::format("CC-{}", rand_int(rng, 1000, 9999));
    case Names::naboo: {
        constexpr const char* ranks[] = {"Gd.", "Sgt.", "Lt.", "Capt."};
        return std::format("{} {}", pick(rng, ranks), pick(rng, surnames));
    }
    case Names::gungan:
        return std::format("{} {}", pick(rng, gungan_given), pick(rng, gungan_family));
    case Names::b1:
        return rand_unit(rng) < 0.15 ? std::format("OOM-{}", rand_int(rng, 10, 999))
                                     : std::format("B1-{:03}", rand_int(rng, 1, 999));
    case Names::b2:
        return std::format("B2-{:03}", rand_int(rng, 1, 999));
    case Names::magnaguard:
        return std::format("IG-{}", rand_int(rng, 101, 999));
    case Names::geonosian:
        return std::format("{}{}", pick(rng, geonosian_heads), pick(rng, geonosian_tails));
    case Names::droideka:
        return std::format("DK-{:03}", rand_int(rng, 1, 999));
    }
    return "Bot";
}

// A name no other bot has (the hub keeps names unique in a battle).
std::string unique_name(Names style, uint64_t& rng, std::set<std::string>& used) {
    for (int attempt = 0; attempt < 1000; ++attempt) {
        std::string name = make_name(style, rng);
        if (used.insert(name).second) return name;
    }
    const std::string base = make_name(style, rng);  // (a style run out of names: numbered)
    for (int n = 2;; ++n) {
        std::string name = std::format("{} {}", base, n);
        if (used.insert(name).second) return name;
    }
}

// --- Gear ---

// Its armor by its side and role (under its bodysuit: what it's worth, not
// how it looks): helmet, chest, gloves, leggings, boots.
using ArmorSet = std::array<const char*, 5>;
constexpr ArmorSet stormtrooper_armor{"armor_stormtrooper_helmet", "armor_stormtrooper_chest",
                                      "armor_stormtrooper_gloves", "armor_stormtrooper_leggings",
                                      "armor_stormtrooper_boots"};
constexpr ArmorSet rebel_battle_armor{"armor_rebel_battle_helmet", "armor_rebel_battle_chest",
                                      "armor_rebel_battle_gloves", "armor_rebel_battle_leggings",
                                      "armor_rebel_battle_boots"};
constexpr ArmorSet rebel_assault_armor{"armor_rebel_assault_helmet", "armor_rebel_assault_chest",
                                       "armor_rebel_assault_gloves", "armor_rebel_assault_leggings",
                                       "armor_rebel_assault_boots"};
constexpr ArmorSet rebel_camo_armor{"armor_rebel_forest_camo_helmet", "armor_rebel_forest_camo_chest",
                                    "armor_rebel_forest_camo_gloves", "armor_rebel_forest_camo_leggings",
                                    "armor_rebel_forest_camo_boots"};
constexpr ArmorSet composite_armor{"armor_composite_helmet", "armor_composite_chest", "armor_composite_gloves",
                                   "armor_composite_leggings", "armor_composite_boots"};
constexpr ArmorSet padded_armor{"armor_padded_helmet", "armor_padded_chest", "armor_padded_gloves",
                                "armor_padded_leggings", "armor_padded_boots"};
constexpr ArmorSet ubese_armor{"armor_ubese_helmet", "armor_ubese_shirt", "armor_ubese_gloves",
                               "armor_ubese_leggings", "armor_ubese_boots"};

// Each Galactic Civil War side wears its own faction's armor, the Rebellion's
// by role as the Empire's stormtroopers wear theirs (their resists lean to
// laser, what blasters deal: in neutral armor, which has none, the Rebellion
// lost most Galactic Civil War maps); the Clone Wars' sides wear neutral armor.
const ArmorSet& armor_for(std::string_view faction, Role role) {
    if (faction == "empire") return stormtrooper_armor;
    if (faction == "rebellion") {
        switch (role) {
        case Role::heavy:
        case Role::officer:
        case Role::special:
            return rebel_assault_armor;
        case Role::sniper:
            return rebel_camo_armor;
        default:
            return rebel_battle_armor;
        }
    }
    switch (role) {
    case Role::heavy:
    case Role::officer:
    case Role::special:
        return composite_armor;
    case Role::sniper:
        return ubese_armor;
    default:
        return padded_armor;
    }
}

const char* shield_for(std::string_view faction, Role role) {
    switch (role) {
    case Role::heavy:
    case Role::engineer:
        return "psg_mark2_kinetic";
    case Role::sniper:
    case Role::special:
        return "psg_mark2_energy";
    case Role::officer:
        return faction == "empire" ? "psg_mark3_imperial" : faction == "rebellion" ? "psg_mark3_rebel" : "psg_mark2_energy";
    default:
        return "psg_mark1";
    }
}

bool kit_fits(const Kit& kit, std::string_view suit) {
    if (kit.only == nullptr) return true;
    std::string_view list = kit.only;
    while (!list.empty()) {
        const size_t comma = list.find(',');
        if (list.substr(0, comma) == suit) return true;
        if (comma == std::string_view::npos) break;
        list.remove_prefix(comma + 1);
    }
    return false;
}

// A kit for vehicles: a launcher whose rockets (or torpedoes) home on them
// (the MagnaGuard's Bulldog: a rapid one).
bool rocket_kit(const Kit& kit) {
    const std::string_view primary = kit.primary;
    return primary.find("rocket") != std::string_view::npos ||
           primary.find("torpedo_launcher") != std::string_view::npos || primary == "wp_bf2_cis_bulldog";
}

// Its five kits: its look's own first, then four more of its side's, drawn by
// how common each is (a look's own weapons three times as likely), none twice
// while there are others. One of them a rocket launcher (bug report 65: the
// owner wants nearly every bot to have one), the second drawn from its side's
// launchers unless its own is one; only a look with none of its own (a
// droideka) goes without.
std::array<const Kit*, max_character_loadouts> choose_kits(const Side& side, const Skin& skin, uint64_t& rng) {
    std::array<const Kit*, max_character_loadouts> out{};
    const Kit* signature = &side.kits.front();
    for (const Kit& kit : side.kits) {
        if (std::string_view(kit.name) == skin.signature) signature = &kit;
    }
    out[0] = signature;
    std::vector<const Kit*> all;
    for (const Kit& kit : side.kits) {
        if (kit_fits(kit, skin.suit) && (!skin.own_kits_only || kit.only != nullptr)) all.push_back(&kit);
    }
    std::vector<const Kit*> left;
    for (const Kit* kit : all) {
        if (kit != signature) left.push_back(kit);
    }
    const auto weight = [](const Kit* kit) { return double(kit->weight) * (kit->only ? 3.0 : 1.0); };
    const bool rockets_wanted =
        !rocket_kit(*signature) && std::any_of(left.begin(), left.end(), [](const Kit* kit) { return rocket_kit(*kit); });
    for (size_t s = 1; s < out.size(); ++s) {
        if (left.empty()) left = all;
        const bool rockets_only = s == 1 && rockets_wanted;
        const auto drawn = [&](const Kit* kit) { return !rockets_only || rocket_kit(*kit); };
        double total = 0;
        for (const Kit* kit : left) total += drawn(kit) ? weight(kit) : 0.0;
        double roll = rand_unit(rng) * total;
        size_t chosen = left.size();
        for (size_t i = 0; i < left.size(); ++i) {
            if (!drawn(left[i])) continue;
            chosen = i;  // (the last drawable, should the roll run past them all)
            roll -= weight(left[i]);
            if (roll < 0) break;
        }
        out[s] = left[chosen];
        left.erase(left.begin() + std::ptrdiff_t(chosen));
    }
    return out;
}

std::string make_appearance(uint64_t& rng) {
    const double h = 0.35 + rand_unit(rng) * 0.40;
    const double m = 0.35 + rand_unit(rng) * 0.45;
    return std::format("{{\"height\":{:.2f},\"muscle\":{:.2f}}}", h, m);
}

BotProfileEntry plan_bot(std::string name, const Side& side, const Skin& skin, uint64_t& rng) {
    BotProfileEntry out;
    out.name = std::move(name);
    out.faction = side.faction;
    out.species = skin.species;
    out.gender = Gender::male;  // (Battlefront's soldiers' models are)
    out.appearance = make_appearance(rng);
    out.look = skin.suit;
    // Each bot's gear centers on a grade of its own (mostly Standard and Fine).
    out.gear_tier = 0.38 + rand_unit(rng) * 0.48;
    out.gear_seed = next_rng(rng);
    out.plans.reserve(max_character_loadouts);
    for (const Kit* kit : choose_kits(side, skin, rng)) {
        BotLoadoutPlan plan;
        plan.name = kit->name;
        plan.weapons = {kit->primary, kit->sidearm, kit->secondary};
        plan.shield = kit->shield != nullptr ? kit->shield : shield_for(out.faction, kit->role);
        const ArmorSet& armor = armor_for(out.faction, kit->role);
        plan.armor.assign(armor.begin(), armor.end());
        // The arms: Galaxies' chest plates have no sleeves, so the chest's
        // set's biceps and bracers too (its worth, as a player's set has it;
        // what the set hasn't got is left out when built).
        const std::string chest = armor[1];
        const std::string set = chest.substr(0, chest.rfind('_'));
        plan.armor.push_back(set + "_biceps");
        plan.armor.push_back(set + "_bracers");
        out.plans.push_back(std::move(plan));
    }
    return out;
}

const Side& side_of(std::string_view faction) {
    for (const Side& side : sides) {
        if (faction == side.faction) return side;
    }
    return sides.front();
}

// How many of a side's bots wear each look: by its weight, at least one each.
std::vector<size_t> look_counts(std::span<const Skin> skins, size_t total) {
    double weights = 0;
    for (const Skin& skin : skins) weights += skin.weight;
    std::vector<size_t> counts(skins.size(), 1);
    size_t given = skins.size();
    std::vector<std::pair<double, size_t>> remainders;
    for (size_t i = 0; i < skins.size(); ++i) {
        const double share = double(total - skins.size()) * skins[i].weight / weights;
        counts[i] += size_t(share);
        given += size_t(share);
        remainders.push_back({share - double(size_t(share)), i});
    }
    std::sort(remainders.begin(), remainders.end(), [](const auto& a, const auto& b) {
        return a.first != b.first ? a.first > b.first : a.second < b.second;
    });
    for (size_t i = 0; given < total; ++i, ++given) ++counts[remainders[i % remainders.size()].second];
    return counts;
}

} // namespace

std::vector<BotProfileEntry> build_stock_bot_roster(uint32_t seed) {
    uint64_t rng = uint64_t(seed) * 0x9E3779B97F4A7C15ull + 1337;
    std::vector<BotProfileEntry> roster;
    roster.reserve(sides.size() * stock_bots_per_faction);
    std::set<std::string> used;
    for (const Side& side : sides) {
        // Its looks, shuffled: a run of the side's bots (as a battle takes
        // them) is a mix.
        const auto counts = look_counts(side.skins, stock_bots_per_faction);
        std::vector<size_t> looks;
        for (size_t i = 0; i < counts.size(); ++i) looks.insert(looks.end(), counts[i], i);
        for (size_t i = looks.size(); i > 1; --i) std::swap(looks[i - 1], looks[rand_index(rng, i)]);
        for (const size_t look : looks) {
            const Skin& skin = side.skins[look];
            roster.push_back(plan_bot(unique_name(skin.names, rng, used), side, skin, rng));
        }
    }
    return roster;
}

BotLoadouts build_bot_loadouts(const BotProfileEntry& bot, const ItemCatalog* catalog) {
    const Side& side = side_of(bot.faction);
    BotLoadouts out;
    out.loadouts.reserve(bot.plans.size());
    out.worn.reserve(bot.plans.size());
    uint64_t rng = bot.gear_seed;
    for (size_t s = 0; s < bot.plans.size(); ++s) {
        const BotLoadoutPlan& plan = bot.plans[s];
        if (catalog == nullptr) {
            Loadout lo;
            lo.name = plan.name;
            out.loadouts.push_back(std::move(lo));
            out.worn.emplace_back(side.fallback);
            continue;
        }

        std::vector<ItemInstance> inv;
        uint64_t next_id = 1;
        // Each piece a little either side of its grade.
        const auto add_item = [&](const std::string& id) -> std::pair<uint64_t, const ItemDef*> {
            const ItemDef* def = catalog->find(id);
            if (def == nullptr) return {0, nullptr};
            const double tier = std::clamp(bot.gear_tier + (rand_unit(rng) - 0.5) * 0.14, 0.25, 0.95);
            const ItemGrade grade = tier < 0.4   ? ItemGrade::flawed
                                    : tier < 0.6 ? ItemGrade::standard
                                    : tier < 0.8 ? ItemGrade::fine
                                                 : ItemGrade::exceptional;
            inv.push_back({next_id, 1, id, grade, "", painted_color_json(*def, bot.faction), 1});
            return {next_id++, def};
        };

        CharacterLoadout cl;
        cl.slot_index = int(s);
        cl.name = plan.name;
        cl.primary_id = add_item(plan.weapons[0]).first;
        cl.sidearm_id = add_item(plan.weapons[1]).first;
        cl.secondary_id = add_item(plan.weapons[2]).first;
        if (const uint64_t shield = add_item(plan.shield).first) {
            cl.gear_ids["deflector_shield"] = shield;
        }
        for (const std::string& piece : plan.armor) {
            const ItemDef* def = catalog->find(piece);
            if (def == nullptr || def->slot.empty() || cl.gear_ids.contains(def->slot)) continue;
            if (const uint64_t id = add_item(piece).first) cl.gear_ids[def->slot] = id;
        }
        // The same look on every loadout: its bodysuit, over everything.
        if (const uint64_t suit = add_item(bot.look).first) {
            cl.appearance_ids[std::string(full_body_slot)] = suit;
        }

        Loadout built = catalog->build_loadout(cl, inv, bot.species);
        // Bots never exhaust standard or heavy ammo during BF2 conquest matches.
        built.unified_standard_ammo = -1;
        built.unified_heavy_ammo = -1;
        std::string worn = resolve_worn_models(*catalog, cl, inv, bot.species, bot.gender);
        if (!worn.starts_with("override:")) {
            worn = side.fallback;  // (never its armor or plain clothes: its side's soldier)
        }
        out.loadouts.push_back(std::move(built));
        out.worn.push_back(std::move(worn));
    }
    return out;
}

std::vector<const BotProfileEntry*> roster_for_faction(const std::vector<BotProfileEntry>& roster,
                                                       std::string_view faction) {
    const std::string norm = normalize_faction(faction);
    std::vector<const BotProfileEntry*> out;
    for (const BotProfileEntry& e : roster) {
        if (e.faction == norm) {
            out.push_back(&e);
        }
    }
    return out;
}

} // namespace swbfo::core
