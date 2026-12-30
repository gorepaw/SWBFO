// NPC special attacks (core/npc_special.h, docs/NPC_ABILITIES.md): the book
// game/hubs/npc_specials.ini is read into, every Specials / Spit the spawn
// files name found in it, and the specials' states as the server lands them
// (knockdown and stun with their rests, dizzy stumbles, damage over time,
// intimidation, spits) and the population using them (a creature's tell and
// blow, a bandit's armed shot). And crowd control as AIs read it (bug report
// 260): a flashbang's blinding, a stun and dizziness on creatures, outlaws
// and bots.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>

#include "swbfo/core/bot.h"
#include "swbfo/core/client.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/npc_special.h"
#include "swbfo/core/server.h"
#include "swbfo/core/specialist.h"
#include "swbfo/core/wildlife.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;
using swbfo::core::net::LoopbackHub;
using swbfo::core::net::LoopbackLink;

namespace {

std::filesystem::path find_game_dir() {
    for (const char* candidate : {"game", "../game", "../../game", "../../../game"}) {
        if (std::filesystem::exists(std::filesystem::path(candidate) / "hubs" / "npc_specials.ini")) return candidate;
    }
    return {};
}

WeaponDef test_rifle() {
    WeaponDef w;
    w.name = "test_rifle";
    w.damage_type = DamageType::laser;
    w.projectile = Projectile::bolt;
    w.damage = 60;
    w.shot_delay = 0.2;
    w.rounds_per_clip = 30;
    w.reload_time = 1.0;
    w.bolt_speed = 120;
    w.bolt_life = 2.0;
    return w;
}

constexpr const char* test_book = R"(
[spit]
Id = spit_test
Bolt = appearance/pt_spit_green_sm.prt
Hit = appearance/pt_slg_1_hit_creature.prt

[spit]
Id = spit_other
Bolt = appearance/pt_spit_red_sm.prt

[npc_special]
Id = knockdownattack
Name = Knockdown
Delivery = melee
Clip = special_1
Cooldown = 16
Chance = 1
Knockback = 7
Stagger = 1.4

[npc_special]
Id = stunattack
Delivery = melee
Chance = 1
Stagger = 1.5

[npc_special]
Id = dizzyattack
Delivery = melee
Chance = 1
Dizzy = 6

[npc_special]
Id = intimidationattack
Delivery = melee
Chance = 1
Intimidate = 6

[npc_special]
Id = mildpoison
Delivery = melee
Dot = poison
DotDamage = 0.2
DotTime = 6

[npc_special]
Id = creaturerangedattack
Delivery = ranged
Clip = ranged
Speed = 25
Reach = 30

[npc_special]
Id = headshot
Delivery = shot
Damage = 1.5
RankDamage = 0.2

[npc_special]
Id = melee1hstun
Also = unarmedstun, polearmstun
Delivery = shot
Chance = 1
Stagger = 1.2

[npc_special]
Id = knockdownfire
Delivery = shot
Windup = 4
Cooldown = 3
Chance = 1
Knockback = 5
Stagger = 1
)";

void test_book_parsing() {
    const NpcSpecialBook book = NpcSpecialBook::parse(test_book, "test");
    CHECK(book.spits().size() == 2);
    CHECK(book.spit_index("spit_other") == 1u);
    CHECK(!book.spit_index("spit_none"));

    const NpcSpecial* kd = book.find("knockdownattack");
    CHECK(kd != nullptr && kd->name == "Knockdown" && kd->delivery == SpecialDelivery::melee);
    CHECK(kd && kd->clip == pose_special_1 && swbfo::test::near(kd->knockback, 7) && swbfo::test::near(kd->stagger, 1.4));
    CHECK(kd && swbfo::test::near(kd->windup, 0.6));  // (a blow's default)
    const NpcSpecial* spit = book.find("creaturerangedattack");
    CHECK(spit && spit->delivery == SpecialDelivery::ranged && spit->clip == pose_ranged && swbfo::test::near(spit->speed, 25));
    const NpcSpecial* head = book.find("headshot");
    CHECK(head && swbfo::test::near(head->windup, 3.0));  // (a shot's: armed that long)
    const NpcSpecial* poison = book.find("mildpoison");
    CHECK(poison && poison->dot == "poison" && poison->dot_type == DamageType::bio);

    // Ranks: headshot2 is headshot, harder; an alias is the special it stands for.
    const auto h2 = book.resolve("headshot2");
    CHECK(h2 && book.specials()[h2->special].id == "headshot" && h2->rank == 2);
    CHECK(swbfo::test::near(special_damage(book.specials()[h2->special], 2), 1.5 * 1.2));
    const auto polearm = book.resolve("polearmstun1");
    CHECK(polearm && book.specials()[polearm->special].id == "melee1hstun");
    CHECK(!book.resolve("pistolmeleedefense"));
    const std::vector<std::string> entries{"headshot1", "headshot3", "pistolmeleedefense", "unarmedstun"};
    const auto all = book.resolve_all(entries);
    CHECK(all.size() == 2);  // (the highest headshot only; a stance left out)
    for (const SpecialUse& u : all) {
        if (book.specials()[u.special].id == "headshot") CHECK(u.rank == 3);
    }

    // The state looks clients draw them by.
    CHECK(state_look_bits("npc:knockdown") == state_look::knocked_down);
    CHECK(state_look_bits("npc:poison") == state_look::poisoned && state_look_bits("hit:burning") == state_look::burning);
    CHECK(state_look_bits("taunt") == 0);

    bool threw = false;
    try {
        NpcSpecialBook::parse("[npc_special]\nId = x\nDelivery = sideways\n");
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
}

// The real book, and every Specials / Spit the spawn files name in it.
void test_real_data_resolves() {
    const std::filesystem::path game = find_game_dir();
    CHECK(!game.empty());
    if (game.empty()) return;
    const NpcSpecialBook book = NpcSpecialBook::load(game / "hubs" / "npc_specials.ini");
    CHECK(book.spits().size() >= 13 && book.spits().size() <= max_spits);
    CHECK(book.specials().size() >= 70);
    for (const NpcSpecial& s : book.specials()) {
        if (s.delivery == SpecialDelivery::ranged) CHECK(s.speed > 0);
        if (!s.dot.empty()) CHECK(s.dot_damage > 0 && s.dot_time > 0);
    }
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(game / "hubs")) {
        if (entry.path().filename().string().ends_with("_spawns.ini") ||
            entry.path().filename() == "faction_troops.ini") {
            files.push_back(entry.path());
        }
    }
    for (const auto& entry : std::filesystem::directory_iterator(game / "hubs" / "legacy" / "spawns")) {
        if (entry.path().extension() == ".ini") files.push_back(entry.path());
    }
    CHECK(files.size() >= 15);
    const std::regex key(R"(^\s*(Specials|Spit)\s*=\s*(.*?)\s*$)");
    int specials = 0, spits = 0, unknown = 0;
    for (const auto& path : files) {
        std::ifstream in(path);
        std::string line;
        while (std::getline(in, line)) {
            std::smatch m;
            if (!std::regex_match(line, m, key)) continue;
            std::stringstream list(m[2].str());
            std::string item;
            while (std::getline(list, item, ',')) {
                while (!item.empty() && item.front() == ' ') item.erase(item.begin());
                while (!item.empty() && (item.back() == ' ' || item.back() == '\r')) item.pop_back();
                if (item.empty()) continue;
                const bool found = m[1] == "Spit" ? book.spit_index(item).has_value() : book.resolve(item).has_value();
                if (!found) {
                    std::printf("%s: unknown %s %s\n", path.filename().string().c_str(), m[1].str().c_str(),
                                item.c_str());
                    ++unknown;
                }
                ++(m[1] == "Spit" ? spits : specials);
            }
        }
    }
    CHECK(unknown == 0);
    CHECK(specials >= 500 && spits >= 20);
}

struct Arena {
    Heightfield ground{101, 4.0, -200.0, -200.0, std::vector<float>(101 * 101, 0.0f)};
    World world{ground};
    LoopbackHub hub;
    LoopbackLink srv_link{hub, {1, 1}};
    LoopbackLink cli_link{hub, {2, 1}};
    ServerConfig scfg = [] {
        ServerConfig c;
        c.spawn = {0, 0, 0};
        c.loadout.weapons[primary_slot] = test_rifle();
        c.pvp_enabled = false;
        return c;
    }();
    GameServer server{srv_link, world, scfg};
    GameClient client{cli_link, world, ClientConfig{.server = {1, 1}, .name = "Hunter", .loadout = scfg.loadout}};
    double now = 0;

    void step(double secs, WorldPopulation* pop = nullptr) {
        for (const double end = now + secs; now < end; now += 1.0 / 60.0) {
            client.update(now);
            server.update(now);
            if (pop) pop->update(now);
        }
    }
    uint32_t me() const { return client.entity_id(); }
};

// The states as the server lands them on a player.
void test_states_on_a_player() {
    const NpcSpecialBook book = NpcSpecialBook::parse(test_book, "test");
    Arena a;
    GameServer::NpcCombatSpec spec;
    spec.actor_kind = 2;
    spec.max_health = 500;
    const uint32_t beast = a.server.add_combat_npc("Beast", {0, 0, -2}, 0, 1, spec);
    a.step(0.6);
    CHECK(a.client.spawned());
    const uint32_t me = a.me();

    // Knocked down: thrown away from it, staggered, then spared another for 8 s.
    const double hp = a.server.health_of(me);
    a.server.npc_special_hit(beast, me, *book.find("knockdownattack"), 1, 2);
    CHECK(a.server.health_of(me) < hp);
    CHECK(a.server.has_special_state(me, "npc:knockdown"));
    a.step(0.3);
    CHECK(a.server.state_of(me)->position.z > 0.3);  // (away from it, at -z)
    a.step(2.0);
    CHECK(!a.server.has_special_state(me, "npc:knockdown"));
    a.server.npc_special_hit(beast, me, *book.find("knockdownattack"), 1, 2);
    CHECK(!a.server.has_special_state(me, "npc:knockdown"));  // (resting from the last)
    a.step(6.5);
    a.server.npc_special_hit(beast, me, *book.find("knockdownattack"), 1, 2);
    CHECK(a.server.has_special_state(me, "npc:knockdown"));

    // Stunned, then spared another for 4 s.
    a.step(2.5);
    a.server.npc_special_hit(beast, me, *book.find("stunattack"), 1, 2);
    CHECK(a.server.has_special_state(me, "npc:stun"));
    a.step(2.0);
    CHECK(!a.server.has_special_state(me, "npc:stun"));
    a.server.npc_special_hit(beast, me, *book.find("stunattack"), 1, 2);
    CHECK(!a.server.has_special_state(me, "npc:stun"));
    a.step(2.5);
    a.server.npc_special_hit(beast, me, *book.find("stunattack"), 1, 2);
    CHECK(a.server.has_special_state(me, "npc:stun"));

    // Poisoned: its damage over time, a share of the plain hit a second.
    a.step(2.0);
    a.server.npc_special_hit(beast, me, *book.find("mildpoison"), 1, 5);
    CHECK(a.server.has_special_state(me, "npc:poison"));
    const double bitten = a.server.health_of(me);
    a.step(2.0);
    CHECK(a.server.health_of(me) < bitten - 1.0);  // (1 a second: 0.2 of 5)
    a.step(4.5);
    CHECK(!a.server.has_special_state(me, "npc:poison"));

    // Dizzy, intimidated: their effects, on the field's flair for clients.
    a.server.npc_special_hit(beast, me, *book.find("dizzyattack"), 1, 0);
    a.server.npc_special_hit(beast, me, *book.find("intimidationattack"), 1, 0);
    CHECK(a.server.has_special_state(me, "npc:dizzy") && a.server.has_special_state(me, "npc:intimidate"));
    a.step(0.3);
    const auto& flair = a.client.field().flair;
    bool seen = false;
    for (const auto& [entity, bits] : flair) {
        if (entity == me) seen = (bits & state_look::dizzy) && (bits & state_look::intimidated);
    }
    CHECK(seen);

    // A spit: a bolt clients are told of as its [spit], hurting what it meets.
    a.step(6.5);
    const double whole = a.server.health_of(me);
    const Vec3 at = a.server.state_of(me)->position + Vec3{0, 1.0, 0};
    a.server.npc_special_spit(beast, at + Vec3{0, 0, -12}, at, *book.find("creaturerangedattack"), 1, 30, 1);
    bool told = false;
    for (int i = 0; i < 40 && !told; ++i) {
        a.step(1.0 / 60.0);
        for (const auto& b : a.client.bolts(a.now)) told |= b.weapon == spit_weapon_base + 1;
    }
    CHECK(told);
    a.step(1.0);
    // (30: the spit's plain hit, Damage 1, half of it in the open world: bug report 206)
    CHECK(whole - a.server.health_of(me) > 12 && whole - a.server.health_of(me) < 18);
}

// The population using them: a creature's knockdown (its tell first, its
// special clip), a bandit's armed shot.
void test_population_uses_specials() {
    Arena a;
    WorldSpawns spawns;
    spawns.specials = NpcSpecialBook::parse(test_book, "test");
    CreatureArchetype beast;
    beast.id = "rancor_test";
    beast.name = "Test Beast";
    beast.template_path = "object/mobile/shared_test_beast.iff";
    beast.behavior = CreatureBehavior::aggressive;
    beast.health = 5000;
    beast.damage = 1;  // (alive the whole while)
    beast.aggro_radius = 25;
    beast.leash_radius = 60;
    beast.specials = {"knockdownattack"};
    spawns.creatures.push_back(beast);
    spawns.lairs.push_back({"rancor_test", {0, 0, -10}, 1.0, 1});
    std::map<std::string, uint16_t> looks{{beast.template_path, uint16_t(1)}};
    WorldPopulation pop(a.server, a.world, nullptr, spawns, nullptr, looks);
    pop.spawn_all();
    a.step(0.6, &pop);
    const uint32_t me = a.me();
    const uint32_t mob = pop.mob_entities()[0];
    bool told = false, posed = false, knocked = false;
    for (int i = 0; i < 60 * 25 && !knocked; ++i) {
        a.step(1.0 / 60.0, &pop);
        for (const net::FieldAction& action : a.client.field().actions) {
            if (action.entity == mob && action.action == "npc:knockdownattack") told = true;
        }
        for (const auto& remote : a.client.remotes()) {
            if (remote.id == mob && remote.pose == pose_special_1) posed = true;
        }
        knocked = a.server.has_special_state(me, "npc:knockdown");
    }
    CHECK(told && posed && knocked);
}

// docs/DUNGEONS.md, E3: a boss's circles and heals. A marker bursts after its
// delay on whoever's in it (not on whoever isn't); a field burns a pulse a
// second for its Duration, then it's gone; a heal mends the most hurt of its
// side near it.
void test_boss_specials() {
    const NpcSpecialBook book = NpcSpecialBook::parse(R"(
[npc_special]
Id = orbitalstrike
Delivery = marker
Radius = 4
Damage = 1
Windup = 1.5
Each = yes
Reach = 40

[npc_special]
Id = firering
Delivery = field
Radius = 3
Damage = 0.25
Duration = 3
Look = zone_fire

[npc_special]
Id = nightsisterheal
Delivery = heal
Heal = 0.3
Radius = 15
)", "test");
    const NpcSpecial* strike = book.find("orbitalstrike");
    const NpcSpecial* ring = book.find("firering");
    const NpcSpecial* heal = book.find("nightsisterheal");
    CHECK(strike && strike->delivery == SpecialDelivery::marker && strike->each && strike->look == "strike");
    CHECK(ring && ring->delivery == SpecialDelivery::field && ring->duration == 3 && ring->look == "zone_fire");
    CHECK(heal && heal->delivery == SpecialDelivery::heal && heal->heal == 0.3 && heal->radius == 15);
    if (!strike || !ring || !heal) return;
    Arena a;
    GameServer::NpcCombatSpec spec;
    spec.actor_kind = 3;
    spec.max_health = 1000;
    const uint32_t kimaru = a.server.add_combat_npc("Kimaru", {0, 0, -12}, 0, 1, spec);
    const uint32_t gorvo = a.server.add_combat_npc("Gorvo", {4, 0, -12}, 0, 1, spec);
    a.step(0.6);
    CHECK(a.client.spawned());
    const uint32_t me = a.me();
    const Vec3 here = a.server.state_of(me)->position;

    // A marker on me and one well off: only mine hurts, and only once it bursts.
    const double hp = a.server.health_of(me);
    a.server.npc_special_marker(kimaru, *strike, 1, 40, here, 1.0);
    a.server.npc_special_marker(kimaru, *strike, 1, 40, here + Vec3{20, 0, 20}, 1.0);
    CHECK(a.server.boss_hazard_count() == 2);
    a.step(0.5);
    CHECK(a.server.health_of(me) == hp);
    a.step(0.8);
    CHECK(a.server.health_of(me) < hp - 20);
    CHECK(a.server.boss_hazard_count() == 0);

    // A field: a pulse a second while it burns, then gone.
    const double before = a.server.health_of(me);
    a.server.npc_special_field(kimaru, *ring, 1, 40, here, 0.0);
    a.step(0.2);
    const double one = a.server.health_of(me);
    CHECK(one < before);
    a.step(2.2);
    CHECK(a.server.health_of(me) < one);
    a.step(1.5);
    CHECK(a.server.boss_hazard_count() == 0);

    // The heal: Gorvo the most hurt (Kimaru whole).
    a.server.npc_melee(me, gorvo, 600, DamageType::laser);
    const double hurt = a.server.npc_info(gorvo)->health;
    CHECK(hurt < 1000);
    CHECK(a.server.npc_special_heal(kimaru, *heal, 1) == gorvo);
    CHECK(a.server.npc_info(gorvo)->health > hurt + 250);
    // Its tell, aimed at me as it began, turned to Gorvo (seen mended); with
    // no one hurt, no tell at all.
    const auto told = [&]() -> uint32_t {  // (whom its tell's aimed at; 0: none)
        for (const net::FieldAction& f : a.server.field_state_for(me).actions) {
            if (f.entity == kimaru && f.action == "npc:nightsisterheal") return f.target;
        }
        return 0;
    };
    a.server.npc_special_tell(kimaru, *heal, me, 1.0);
    CHECK(told() == me);
    CHECK(a.server.npc_special_heal(kimaru, *heal, 1) == gorvo);
    CHECK(told() == gorvo);
    a.server.heal_npc(gorvo, 1000);
    a.server.npc_special_tell(kimaru, *heal, me, 1.0);
    CHECK(a.server.npc_special_heal(kimaru, *heal, 1) == 0);
    CHECK(told() == 0);
}

// docs/DUNGEONS.md, E3: a trap (its crystal broken frees its victim; left,
// its damage lands), Shared Pain sending harm back, a cloak wearing off, a
// type's Resists, and a burn spreading to a player near.
void test_boss_traps_and_buffs() {
    const NpcSpecialBook book = NpcSpecialBook::parse(R"(
[npc_special]
Id = banishment
Name = Banishment Crystal
Delivery = trap
TrapHealth = 300
TrapTime = 2
Damage = 2

[npc_special]
Id = sharedpain
Delivery = buff
Reflect = 0.5
Duration = 5

[npc_special]
Id = vanish
Delivery = buff
Cloak = yes
Duration = 1

[npc_special]
Id = greenfire
Delivery = melee
Damage = 0
Dot = fire
DotDamage = 0.1
DotTime = 10
Spread = 6
)", "test");
    const NpcSpecial* trap = book.find("banishment");
    const NpcSpecial* pain = book.find("sharedpain");
    const NpcSpecial* vanish = book.find("vanish");
    const NpcSpecial* fire = book.find("greenfire");
    CHECK(trap && trap->delivery == SpecialDelivery::trap && trap->trap_health == 300 && trap->trap_time == 2);
    CHECK(pain && pain->delivery == SpecialDelivery::buff && pain->reflect == 0.5 && pain->duration == 5);
    CHECK(vanish && vanish->cloak && fire && fire->spread == 6);
    if (!trap || !pain || !vanish || !fire) return;
    Arena a;
    LoopbackLink cli2{a.hub, {3, 1}};
    GameClient other{cli2, a.world, ClientConfig{.server = {1, 1}, .name = "Friend", .loadout = a.scfg.loadout}};
    const auto step = [&](double secs) {
        for (const double end = a.now + secs; a.now < end; a.now += 1.0 / 60.0) {
            a.client.update(a.now);
            other.update(a.now);
            a.server.update(a.now);
        }
    };
    GameServer::NpcCombatSpec spec;
    spec.actor_kind = 3;
    spec.max_health = 5000;
    const uint32_t axkva = a.server.add_combat_npc("Axkva Min", {0, 0, -12}, 0, 1, spec);
    step(0.6);
    CHECK(a.client.spawned() && other.spawned());
    const uint32_t me = a.me();

    // A trap, its crystal broken: freed, unhurt.
    double hp = a.server.health_of(me);
    const uint32_t crystal = a.server.npc_special_trap(axkva, *trap, 1, 60, me);
    CHECK(crystal != 0 && a.server.boss_trap_count() == 1);
    CHECK(a.server.has_special_state(me, "npc:trapped"));
    CHECK(a.server.npc_special_trap(axkva, *trap, 1, 60, me) == 0);  // (one at a time)
    a.server.npc_melee(me, crystal, 1e6, DamageType::laser);
    step(0.3);
    CHECK(a.server.boss_trap_count() == 0 && !a.server.npc_info(crystal));
    CHECK(a.server.health_of(me) == hp);
    step(0.2);
    CHECK(!a.server.has_special_state(me, "npc:trapped"));
    // ...left: its damage once its time's up.
    a.server.npc_special_trap(axkva, *trap, 1, 60, me);
    step(1.0);
    CHECK(a.server.health_of(me) == hp);
    step(1.3);
    CHECK(a.server.health_of(me) < hp - 60);
    CHECK(a.server.boss_trap_count() == 0);

    // Shared Pain: a hit on it sends half back.
    step(3.0);
    hp = a.server.health_of(me);
    a.server.npc_special_buff(axkva, *pain);
    a.server.npc_melee(me, axkva, 40, DamageType::laser);
    CHECK(a.server.health_of(me) < hp);
    // A cloak: out of sight, then back.
    a.server.npc_special_buff(axkva, *vanish);
    CHECK(a.server.npc_info(axkva)->hidden);
    step(1.3);
    CHECK(!a.server.npc_info(axkva)->hidden);

    // Resists: a quarter from lasers, twice from electro.
    GameServer::NpcCombatSpec ward = spec;
    ward.taken[size_t(DamageType::laser)] = 0.25;
    ward.taken[size_t(DamageType::electro)] = 2.0;
    const uint32_t elemental = a.server.add_combat_npc("Elemental", {6, 0, -12}, 0, 1, ward);
    step(0.1);
    a.server.npc_melee(me, elemental, 100, DamageType::laser);
    const double after_laser = 5000 - a.server.npc_info(elemental)->health;
    a.server.npc_melee(me, elemental, 100, DamageType::electro);
    const double after_electro = 5000 - a.server.npc_info(elemental)->health - after_laser;
    CHECK(after_laser > 0 && after_electro > after_laser * 6);

    // Green Fire: on me, it spreads to my friend by me.
    MoveState by = *a.server.state_of(other.entity_id());
    by.position = a.server.state_of(me)->position + Vec3{2, 0, 0};
    a.server.set_state(other.entity_id(), by);
    a.server.npc_special_hit(axkva, me, *fire, 1, 50);
    CHECK(a.server.has_special_state(me, "npc:fire"));
    bool spread = false;
    for (int i = 0; i < 8 && !spread; ++i) {
        step(1.0);
        spread = a.server.has_special_state(other.entity_id(), "npc:fire");
    }
    CHECK(spread);
}

// Steps until the Arena's player is hurt (true) or `seconds` pass (false).
bool hurt_within(Arena& a, WorldPopulation& pop, double seconds) {
    double last = a.server.health_of(a.me());
    for (const double end = a.now + seconds; a.now < end;) {
        a.step(1.0 / 60.0, &pop);
        const double h = a.server.health_of(a.me());
        if (h < last - 1e-6) return true;
        last = h;
    }
    return false;
}

// Bug report 260: crowd control on a creature. Dizzy, it stumbles at a
// sprint; blinded (a flashbang's) it stops biting and reels, and is back on
// its target after; stunned, it can't bite either (before, it bit on through
// all three). A boss shakes a blinding off in half the time.
void test_crowd_control_on_creatures() {
    const NpcSpecialBook book = NpcSpecialBook::parse(test_book, "test");
    const auto rat_kind = [](const std::string& id, bool boss) {
        CreatureArchetype c;
        c.id = id;
        c.name = boss ? "Boss Rat" : "Womp Rat";
        c.template_path = "object/mobile/shared_" + id + ".iff";
        c.behavior = CreatureBehavior::aggressive;
        c.pack = false;
        c.health = 5000;
        c.damage = 1;  // (we live the whole while)
        c.attack_cooldown = 0.5;
        c.aggro_radius = 40;
        c.leash_radius = 100;
        c.boss = boss;
        return c;
    };
    // One at a time: a creature 25 m off, after the player at once.
    const auto with_rat = [&](bool boss, const auto& body) {
        Arena a;
        WorldSpawns spawns;
        spawns.creatures.push_back(rat_kind(boss ? "boss_rat" : "womp_rat", boss));
        spawns.lairs.push_back({spawns.creatures[0].id, {0, 0, -25}, 1.0, 1, std::nullopt, false});
        std::map<std::string, uint16_t> looks{{spawns.creatures[0].template_path, uint16_t(1)}};
        WorldPopulation pop(a.server, a.world, nullptr, spawns, nullptr, looks);
        pop.spawn_all();
        a.step(0.6, &pop);
        CHECK(a.client.spawned() && pop.mob_entities().size() == 1);
        if (!a.client.spawned() || pop.mob_entities().size() != 1) return;
        // (Someone for its specials to come from: they need an NPC's.)
        GameServer::NpcCombatSpec spec;
        spec.actor_kind = 3;
        const uint32_t foe = a.server.add_combat_npc("Foe", {60, 0, 60}, 0, 1, spec);
        body(a, pop, pop.mob_entities()[0], foe);
    };

    with_rat(false, [&](Arena& a, WorldPopulation& pop, uint32_t rat, uint32_t foe) {
        // Dizzy while it runs at us: a stumble (staggered a moment).
        a.step(0.4, &pop);
        a.server.npc_special_hit(foe, rat, *book.find("dizzyattack"), 1, 0);
        CHECK(a.server.has_special_state(rat, "npc:dizzy"));
        bool stumbled = false;
        for (int i = 0; i < 30 && !stumbled; ++i) {
            a.step(1.0 / 60.0, &pop);
            stumbled = a.server.impairment(rat).stunned > 0;
        }
        CHECK(stumbled);
        // There, biting (its dizziness worn off).
        a.step(6.0, &pop);
        CHECK(hurt_within(a, pop, 2.0));
        // Blinded: no bites for its 3 s, then back on us.
        CHECK(a.server.blind(rat, 3.0, a.me()));
        CHECK(a.server.impairment(rat).blind > 2.9 && a.server.has_special_state(rat, "npc:blind"));
        CHECK(!hurt_within(a, pop, 2.8));
        a.step(0.3, &pop);
        CHECK(a.server.impairment(rat).blind <= 0);
        CHECK(hurt_within(a, pop, 2.5));
        // Stunned (1.5 s): no bites, then back at it.
        a.server.npc_special_hit(foe, rat, *book.find("stunattack"), 1, 0);
        CHECK(a.server.impairment(rat).stunned > 1.4);
        CHECK(!hurt_within(a, pop, 1.4));
        CHECK(hurt_within(a, pop, 2.5));
    });

    // A boss: back on us at half the blinding (1.5 s of 3).
    with_rat(true, [&](Arena& a, WorldPopulation& pop, uint32_t rat, uint32_t) {
        a.step(6.0, &pop);
        CHECK(hurt_within(a, pop, 2.0));
        a.server.blind(rat, 3.0, a.me());
        CHECK(!hurt_within(a, pop, 1.3));
        a.step(0.3, &pop);
        CHECK(a.server.impairment(rat).blind > 1.0);  // (blinded still, as a player would be)
        CHECK(hurt_within(a, pop, 1.1));             // (but biting: before the 3 s are out)
    });
}

// Bug report 260: a blinded outlaw doesn't see anyone new, and doesn't shoot
// at whom it was after; it's back on them once it can see.
void test_flashbang_on_outlaws() {
    Arena a;
    WorldSpawns spawns;
    BanditArchetype thug;
    thug.id = "thug";
    thug.name = "Valarian Thug";
    thug.template_path = "object/mobile/shared_dressed_tatooine_valarian_thug.iff";
    thug.health = 5000;
    thug.aggro_radius = 45;
    thug.leash_radius = 80;
    spawns.bandits.push_back(thug);
    spawns.camps.push_back({"Camp", {-18, 0, 0}, 4.0, {"thug"}});
    std::map<std::string, uint16_t> looks{{thug.template_path, uint16_t(1)}};
    WorldPopulation pop(a.server, a.world, nullptr, spawns, nullptr, looks);
    PopulationActivity always;
    always.wake_radius = 0;  // (awake from the start: blinded before anyone comes)
    pop.set_activity(always);
    pop.spawn_all();
    CHECK(pop.mob_entities().size() == 1);
    if (pop.mob_entities().size() != 1) return;
    const uint32_t outlaw = pop.mob_entities()[0];

    // Blinded before it saw us: it doesn't take us on till it can see.
    CHECK(a.server.blind(outlaw, 3.0, 0));
    a.step(0.6, &pop);
    CHECK(a.client.spawned());
    CHECK(!hurt_within(a, pop, 2.2));
    a.step(0.4, &pop);
    CHECK(hurt_within(a, pop, 3.0));

    // Blinded mid-fight: no more shots (those in the air aside) till it sees again.
    a.server.blind(outlaw, 3.0, 0);
    a.step(0.4, &pop);
    CHECK(!hurt_within(a, pop, 2.2));
    a.step(0.4, &pop);
    CHECK(hurt_within(a, pop, 3.0));
}

// Bug report 260: a blinded bot doesn't shoot at the player in front of it
// (before, a flashbang only whited out a screen it never looks at), and is
// back at them once it can see. Its blinding comes to it as a player's does
// (SpecialistSync), so the server here has the real specialists.
void test_flashbang_on_bots() {
    const std::filesystem::path game = find_game_dir();
    CHECK(!game.empty());
    if (game.empty()) return;
    SpecialistBook book;
    book.load(game / "professions" / "specialists.ini");
    Heightfield ground{101, 4.0, -200.0, -200.0, std::vector<float>(101 * 101, 0.0f)};
    World world{ground};
    LoopbackHub hub;
    LoopbackLink srv_link{hub, {1, 1}};
    LoopbackLink a_link{hub, {2, 1}};
    LoopbackLink b_link{hub, {3, 1}};
    WeaponDef pea = test_rifle();
    pea.damage = 3;  // (its target lives the whole while)
    ServerConfig scfg;
    scfg.spawn = {0, 0, 0};
    scfg.spawn_spacing = 12;
    scfg.loadout.weapons[primary_slot] = pea;
    scfg.specialists = &book;
    GameServer server{srv_link, world, scfg};
    GameClient a{a_link, world, ClientConfig{.server = {1, 1}, .name = "Bot", .loadout = scfg.loadout}};
    GameClient b{b_link, world, ClientConfig{.server = {1, 1}, .name = "Target", .loadout = scfg.loadout}};
    Bot bot(3, BotSkill::preset());
    double now = 0;
    const auto tick = [&] {
        bot.update(a, world, now);
        b.set_input({});
        server.update(now);
        a.update(now);
        b.update(now);
        now += 1.0 / 60.0;
    };
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end;) tick();
    };
    // Whether B is hit within `seconds` (stepping till then, or till it is).
    const auto hit_within = [&](double seconds) {
        double last = server.health_of(b.entity_id());
        for (const double end = now + seconds; now < end;) {
            tick();
            const double h = server.health_of(b.entity_id());
            if (h < last - 1e-6) return true;
            last = h;
        }
        return false;
    };
    run(1.0);
    CHECK(a.spawned() && b.spawned());
    CHECK(hit_within(4.0));
    CHECK(server.blind(a.entity_id(), 3.0, b.entity_id(), "smg_flashbang", "Flashbang"));
    run(0.4);
    const auto& effects = a.specialist().effects;
    CHECK(std::any_of(effects.begin(), effects.end(), [](const net::EffectStatus& e) {
        return e.id == "smg_flashbang" && (e.flags & effect_flag::blinded) != 0;
    }));
    CHECK(!hit_within(2.2));
    run(0.8);
    CHECK(hit_within(3.0));
}

}  // namespace

int main() {
    test_book_parsing();
    test_real_data_resolves();
    test_states_on_a_player();
    test_population_uses_specials();
    test_boss_specials();
    test_boss_traps_and_buffs();
    test_crowd_control_on_creatures();
    test_flashbang_on_outlaws();
    test_flashbang_on_bots();
    return swbfo::test::finish("npc_special_test");
}
