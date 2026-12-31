#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "swbfo/core/vec3.h"

namespace swbfo::core {

struct WorldSpawns;
struct HubSource;

// What a quest step asks for.
enum class QuestStepKind : uint8_t {
    go_to = 0,    // reach `where` (within `radius`)
    kill = 1,     // kill `count` of `target` (a creature or bandit type id, a gang, "creature", "bandit"
                  // or "any"), inside `where`/`radius` if it has one
    collect = 2,  // carry `count` of item `target` (kept; a later deliver step hands them over)
    talk_to = 3,  // talk to the hub person named `npc`
    deliver = 4,  // talk to `npc` carrying `count` of item `target`: they're handed over
    event = 5,    // do something, `count` times: `target` names it (extract, craft, learn, bank, bind,
                  // heal, sell, buy, mission, ...); `detail`, if set, narrows it (learn: a profession)
    use = 6,      // use `count` of the quest objects at `spots` (a terminal, a datapad, a crate), each once:
                  // `target` is what they're called
    battle = 7,   // fight `count` battles (`target`: "space" or "ground") to the end, won if `win`; the
                  // player may skip it (QuestBook::skip): it passes, or the quest gives way to `skip_to`
    race = 8,     // pass the checkpoints at `spots` in order (each within `radius`), the first being the
                  // start: from it the clock runs (`time`); out of time, back to the start
    apply = 9,    // use item `target` (carried) on `count` of: the hub person `npc`, or creatures or
                  // bandits that kill target `on` stands for (inside `where`/`radius` if it has one);
                  // `consume`: each use takes one; `defeats`: a creature or bandit used on is defeated
    escort = 10,  // bring `npc` (who waits at `spots[0]`, looking like `look`) to `where` (within
                  // `radius`): they follow the player once reached, and must get there alive
                  // and not left behind (docs/THEMEPARKS.md, T1). Progress: 0 waiting, 1 following
    quest = 11,   // quest `target` (or collection) done: a collection's slot that's another quest or
                  // collection (QuestBook::settle looks), as Nym's Content Master's badges
    emote = 12,   // do an emote (a social typed in the chat: /cheer, /bow) to `count` of the hub people
                  // `spot_names`, each once, in any order: each wants one of its `emotes`
                  // (Twelve Angry Meatlumps). Progress: a mask of those done
};

// What happened to an escort step's person (QuestBook::on_escort): the
// player reached them (they follow), they reached the step's place, or
// they were killed or left behind (the step starts over).
enum class EscortEvent : uint8_t { met, arrived, killed, left };
// How far a following escortee may be left behind before the step starts
// over (the server's: after escort_left_seconds out of reach).
inline constexpr double escort_leash = 80.0;
inline constexpr double escort_left_seconds = 10.0;
// How near the player comes to a waiting escortee for them to follow.
inline constexpr double escort_meet_reach = 6.0;

// An ambush a quest springs on the player (Legacy phase 1e): `count` of a
// creature or bandit type (its id) round them, `waves` times (each wave
// when the last is dead). "type count [waves]" in a quest file.
struct QuestAmbush {
    std::string type;
    int count = 0;
    int waves = 1;

    bool empty() const { return type.empty() || count <= 0; }
    friend bool operator==(const QuestAmbush&, const QuestAmbush&) = default;
};

// A use step's most objects (its progress is a mask of those used).
inline constexpr int max_quest_objects = 16;
// A step's Death = no (QuestStep::death_step): dying on it changes nothing.
inline constexpr int quest_no_death_step = -2;

std::optional<QuestStepKind> quest_step_kind_from_name(std::string_view name);
std::string_view quest_step_kind_name(QuestStepKind kind);

struct QuestStep {
    QuestStepKind kind = QuestStepKind::go_to;
    std::string text;    // what the tracker shows, e.g. "Kill Valarian thugs"
    std::string target;  // see QuestStepKind
    // An event step's narrowing (Detail): only the event with this detail
    // counts ("learn" + "pistols": a Pistols perk). Empty: any.
    std::string detail;
    // An event step done at places (EachPlace = yes: "read two of the
    // city's data terminals"): each place counts once, and its progress is
    // a mask of the places done (as a use step's objects), so the waypoint
    // goes to the nearest not done yet (bug report 239). The server says
    // which place an event was at (GameServer::event_place_at).
    bool each_place = false;
    std::string npc;
    int count = 1;
    std::optional<Vec3> where;  // game space (y unused)
    double radius = 0;
    // A collect step's quest drops: while it's the current step, each kill
    // of `drop_from` (as a kill step's target) gives the item, until the
    // player holds `count` (every one carries it: clearing the camp the step
    // sends players to is enough, QuestBook::fit_spawns).
    std::string drop_from;
    // Optional tracking target (e.g. for collect steps whose items drop via loot tables).
    std::string track;
    // The planet it happens on (normalized: "tatooine", "yavin4"), the
    // quest's unless the step names its own; empty: wherever the book is.
    // A step elsewhere doesn't count kills, places or talk here.
    std::string planet;
    // A comm message when the step starts (the Legacy's "Han Solo calls"):
    // who from (CommFrom) and what (Comm).
    std::string comm_from;
    std::string comm;
    // A use step's objects: where each stands (game space; y is a height
    // only if `spot_heights`: the object stands on the floor at or below
    // it; else on the floor there),
    // what they look like (a Galaxies object template; empty: a marker), and
    // the item each use gives (Gives; empty: none). `radius` is the reach.
    // (A talk_to or deliver step's Gives: what the person hands over, the
    // step done: the medical droid's cure, Haldo's battery.)
    std::vector<Vec3> spots;
    bool spot_heights = false;
    std::string look;
    std::string gives;
    // Different objects in one use step, done in any order (the Legacy's
    // Shock Rods: a foot bone, a bag, the Sarlacc): each spot's own name and
    // look (Object and Template repeated, one per Position; empty: `target`,
    // `look`), and what using it takes (Needs = <object> <item> <count>:
    // the Sarlacc eats five eopie livers; empty item: nothing). A use step's
    // DropFrom gives the items its objects need while one still needs them.
    std::vector<std::string> spot_names, spot_looks;
    std::vector<std::pair<std::string, int>> spot_needs;
    // A battle step's: only a victory counts (Win), and the quest skipping it
    // swaps this one for (SkipTo: the Legacy's ground version of a space
    // leg; empty: skipping just passes the step).
    bool win = false;
    std::string skip_to;
    // A talk_to step's person turns on the player once talked to (Turns: a
    // bandit or creature type, the Legacy's Lucien and Balfur): they're
    // hidden from that player and one of that type springs up where they
    // stood (the next step: beat it). Talked to again later, while that step
    // waits, they turn again.
    std::string turns;
    // Against the clock (Legacy phase 1e). Time: seconds from the step's
    // start (a race's: from its first checkpoint) to finish it in. Timed:
    // the step carries on the countdown of the one before (a timer over
    // several steps). Out of time, the quest goes back to step `timeout_step`
    // (Timeout, 1-based in the ini; default: QuestBook::timeout_step's, the
    // talk, use or place before the step whose Time it was, else that step),
    // saying `timeout_text`; a race goes back to its start.
    double time = 0;
    bool timed = false;
    int timeout_step = -1;
    std::string timeout_text;
    // Dying on it (bug report 120): the quest goes back to step `death_step`
    // (Death, 1-based in the ini) to start the fight again, as the Lars
    // Homestead's bomb clock goes back to talking to Zef. -1 (none given):
    // QuestBook::death_step's default; quest_no_death_step (Death = no):
    // dying changes nothing.
    int death_step = -1;
    // An apply step's (Legacy phase 1e: Galaxies' "drag the item onto"):
    // what it's used on when that's creatures or bandits (On), and whether
    // each use takes the item (Consume) or defeats the one used on (Defeats).
    std::string on;
    bool consume = false;
    bool defeats = false;
    // Ambushes: when the step starts (Ambush), and when its clock runs out
    // (TimeoutAmbush, on the step with the Time: the Lars bomb's womp rats).
    QuestAmbush ambush;
    QuestAmbush timeout_ambush;
    // An escort step's person's health (Health; 0: the server's default).
    // Its Ambush springs when they start following, not when the step starts.
    double health = 0;
    // An emote step's: the people (Npc, repeated; in spot_names) and, for
    // each, the socials that please them (Emote, repeated: one for all or
    // one per Npc; each a comma list, "cheer, applaud").
    std::vector<std::vector<std::string>> emotes;
    // An apply step on townspeople (On = citizen: the Meatlump Recruiter's
    // manifestos): one in `caught_chance` turns the player in (Caught =
    // <chance> [<type> <count> [waves]]): the item is spent, the use doesn't
    // count, `caught_text` is said and `caught_ambush` springs.
    double caught_chance = 0;
    std::string caught_text;
    QuestAmbush caught_ambush;
    // An instance it sends the player to, done (Instance = <id>: the
    // galaxy.ini [instance]'s, docs/DUNGEONS.md, E1): the Corvette's pilot.
    // The steps after it happen there, up to its first event "escape" step
    // (the escape pod, QuestBook::rewind_instances).
    std::string instance;
    // The instance this step happens in (QuestBook::instance_of: after a
    // step with an Instance, up to and with its escape step); "" outside
    // any. Filled in by QuestBook::load.
    std::string aboard;
};

// What an apply step's On names to mean the towns' wandering people.
inline constexpr const char* quest_citizens = "citizen";

// Races' most checkpoints.
inline constexpr int max_race_checkpoints = 32;

struct QuestReward {
    int64_t credits = 0;
    int64_t experience = 0;
    int64_t faction_points = 0;
    std::vector<std::string> items;  // item def ids, granted at standard quality
    // Items to choose one of (Choice =, repeated): the quest finishes when
    // the player has chosen.
    std::vector<std::string> choices;
    // Standing with guild factions (Reputation = <group> <amount>, repeated:
    // the catalog's [group]s), and ranks in them (Rank = <group> <rank>: the
    // RSF's badges; never lowers one).
    std::vector<std::pair<std::string, int64_t>> reputation;
    std::vector<std::pair<std::string, std::string>> ranks;
    // A buff on completion (Buff =, repeated: "max_health * 1.05"; for
    // BuffMinutes; called BuffName): Flowers for Shmi's Grace of Shmi.
    std::vector<std::string> buff;
    double buff_minutes = 0;
    std::string buff_name;
    // Themeparks whose quests it takes back out of the journal (Resets =,
    // repeated: a record keeper's "reset your service", docs/THEMEPARKS.md),
    // so the park can be done again.
    std::vector<std::string> resets;
    // A zone it clears (ClearsZone = <minutes> <zone name>: docs/DUNGEONS.md,
    // D1, the technician's vent droid): its hazard and damage stop for that long.
    std::string clears_zone;
    double clears_minutes = 0;
};

// A standing a quest needs (Standing = <who> <tier or amount>, or one of
// RequiresAny's): `key` as the character's standings name it (a playable
// faction's "rebellion", a guild's "group:jabba", a town's "town:theed"),
// at least `amount`.
struct QuestStanding {
    std::string key;
    int64_t amount = 0;
    friend bool operator==(const QuestStanding&, const QuestStanding&) = default;
};
// "jabba honored", "rebel 3000", "town:theed friendly" -> a QuestStanding;
// nullopt if it isn't one.
std::optional<QuestStanding> parse_quest_standing(std::string_view text);

// A character's standings, as CharacterStore::list_reputation keeps them.
using QuestStandings = std::map<std::string, int64_t>;

inline constexpr int max_reward_choices = 8;

// A quest more than this many levels above a character's combat level isn't
// open to them yet, as one whose prerequisites aren't done: no offer, no
// marker, refused if asked for (bug report 44).
inline constexpr int quest_level_reach = 10;

struct QuestDef {
    std::string id;
    std::string title;
    std::string giver;    // a hub person's name, or "Mission Terminal"
    std::string summary;  // the offer's text
    std::string done_text;  // shown on completion: a comm (a quest's), or with the notice (a mission's)
    std::string done_from;  // who says it (DoneFrom; else the last step's CommFrom, else the giver)
    std::vector<std::string> prerequisites;  // quests that must be completed first
    // Standings it needs, all of them (Standing =, repeated).
    std::vector<QuestStanding> standing;
    // Alternatives, one of which must be met (RequiresAny = a, b): a quest
    // completed, or a standing ("jabba honored"). Tracking the Head's: the
    // theme park, or a pilot's Jabba standing.
    std::vector<std::string> any_quests;
    std::vector<QuestStanding> any_standing;
    // Quests it rules out, and that rule it out (both ways): once one of them
    // is taken or done, this one isn't offered (a choice between branches).
    std::vector<std::string> excludes;
    // Quests that rule it out one way (Unless): once one of them is taken or
    // done, this one isn't offered, but it rules none of them out (Squill
    // Diving's breadcrumb to the palace gate, not for one who's started
    // Jabba's Theme Park already).
    std::vector<std::string> unless;
    // Quests completing this one starts by itself (no giver needed).
    std::vector<std::string> next;
    // Given to every new character when it's made (NewCharacter = yes: the
    // breadcrumbs to Getting Started's and the Legacy's first givers,
    // 2026-12-24), no giver needed (GameServer::offer_starting_quests).
    bool start = false;
    // Profession levels that bring it over the comm by itself, no giver
    // needed (CallsAt = rifles 50, melee 100): once all are reached, the
    // server takes it for the character (GameServer::offer_called_quests).
    // Empty, and no calls_any: it isn't called.
    std::vector<std::pair<std::string, int>> calls;
    // Or any so many professions at a level (CallsAt = any 2 at 100: the
    // Force's call, docs/JEDI.md J4), not counting one this quest opens.
    // {0, 0}: none asked.
    std::pair<int, int> calls_any{0, 0};  // (how many, the level)
    // Items handed over with the quest (Grant =, repeated: what the giver
    // gives to do it with, as EV-9D9's datadisc); quest items go back at the end.
    std::vector<std::string> grants;
    std::string planet;  // see QuestStep::planet
    bool repeatable = false;
    // A repeatable quest's wait before it's offered again (Cooldown, hours:
    // the themeparks' dailies). 0: offered again at once.
    double cooldown_hours = 0;
    // The themepark it belongs to (Park: "nym", "imperial"...), for a record
    // keeper's reset (QuestReward::resets). Empty: none.
    std::string park;
    int level = 1;         // how strong a character it suits (their combat level)
    bool mission = false;  // generated by a mission terminal
    // The questline it belongs to (Line): "legacy" (the Legacy Questline),
    // "starter" (Getting Started, the tutorial) or "" (any other quest).
    // The log and the tracker show a line's emblem; Getting Started quests
    // have a journal pool of their own (max_active_starter).
    std::string line;
    std::vector<QuestStep> steps;
    QuestReward reward;
    // A badge it earns (Badge =: "Nym's Badge of Honor"), shown with the
    // collections. Empty: none.
    std::string badge;
    // A collection (Collection = <its category>: docs/THEMEPARKS.md, T6): a
    // set of slots done in any order, all at once, its reward when the last
    // is done. It has no giver: once its Requires (and Standing) are met,
    // QuestBook::settle puts its slots in the journal. Its [step]s become
    // its slots, each a quest of its own (`slots`: their ids, "<id>/1"...,
    // whose `slot_of` is this one), so each keeps its own progress. Both
    // have the line "collection": they're not in the journal's count, log
    // or tracker but in the collections tab.
    std::string collection;
    std::vector<std::string> slots;
    std::string slot_of;
    // A collection's pieces come from objects of these names, used for any
    // quest (PiecesFrom =: the Meatlump safes and lockers): each use gives
    // a piece (a collect slot's item) the player still needs (piece_for).
    std::vector<std::string> pieces_from;
};

// Faction work (bug report 257): a quest that needs a playable faction's
// standing (Standing or RequiresAny: "empire friendly"), a themepark's or a
// war's. A giver in a faction's uniform wears its emblem only for this.
bool faction_work(const QuestDef& def);
// The line a giver's marker is drawn for, of the quests it has for you
// (QuestSync's ready_lines and waiting_lines): the first one's that has a
// line, a Legacy one's first, of those that aren't faction work; "faction"
// (faction_giver_line) if all of them are; "" if none.
inline constexpr std::string_view faction_giver_line = "faction";
std::string giver_marker_line(const std::vector<const QuestDef*>& offered);

// Whether a character of combat level `level` is near enough a quest's
// Level to take it (quest_level_reach; `level` 0: not known, any quest).
// A quest the comm calls them to (CallsAt: its profession levels are its
// gate) and collections aren't held back.
bool quest_level_met(const QuestDef& def, int level);
// The combat level a quest opens at (1 for one never held back).
int quest_open_level(const QuestDef& def);

// A reward item naming a collection ("collection:col_nym_weeds"): a piece
// of it the player still needs (QuestBook::missing_piece), none once done.
inline constexpr std::string_view collection_piece_prefix = "collection:";

// One quest a character has taken: on step `step`, `count` of its steps'
// count done (a use step's: a mask of the objects used); past its last
// step but not done: waiting on the player's reward choice; or done
// (completed; kept for prerequisites and the log). A step against the
// clock has a deadline (server seconds, QuestBook::tick; 0: not running).
// Deadlines aren't saved: back in the game, the clock starts over.
struct QuestProgress {
    std::string id;
    int step = 0;
    int count = 0;
    bool done = false;
    double deadline = 0;
    // When it was completed (Unix seconds, QuestBook's clock): a repeatable
    // quest with a Cooldown is kept done until it's offered again. 0: unknown.
    int64_t finished = 0;
    // Kills already made for the kill step after this one, in the same fight
    // (QuestBook::early): its count starts there. Not saved.
    int ahead = 0;

    friend bool operator==(const QuestProgress&, const QuestProgress&) = default;
};

// What an event did to a journal, for the server to act on.
struct QuestEffects {
    struct Note {
        std::string quest_id;
        std::string text;  // e.g. "Kill Valarian thugs: 3/5", "Quest complete: ..."
    };
    std::vector<Note> notes;
    // Comm messages from steps that just started (QuestStep::comm).
    struct Comm {
        std::string quest_id;
        std::string from;
        std::string text;
    };
    std::vector<Comm> comms;
    std::vector<std::string> completed;  // quest ids just completed: grant their rewards
    std::vector<std::string> grant;      // items to give (quest drops)
    std::vector<std::string> given;      // items to give, handed over (a quest's Grant)
    // Ambushes to spring on the player (QuestStep::ambush, timeout_ambush).
    struct Ambush {
        std::string quest_id;
        QuestAmbush ambush;
        bool timeout = false;  // a TimeoutAmbush: its clock ran out (sprung only near where it started)
    };
    std::vector<Ambush> ambushes;
    std::vector<std::pair<std::string, int>> take;  // items to take (deliveries)
    std::vector<std::pair<std::string, std::string>> chosen;  // (quest id, reward item): a completed quest's choice
    // Instances to send the player to (quest id, instance id): a step with
    // an Instance just done.
    std::vector<std::pair<std::string, std::string>> boarding;
    // Quests sent back to an earlier step by the player's death (on_death):
    // the foes their steps brought (ambushes) are taken away.
    std::vector<std::string> rewound;
    bool changed = false;  // the journal changed (sync and save it)
};

// What a killed creature or bandit counts as: its type id, its gang (a
// bandit's), and "creature" or "bandit".
struct KillTags {
    std::string type_id;
    std::string gang;
    bool bandit = false;
    bool lair = false;  // a creature lair's den (type_id: lair_target): only a step naming it (or "lair") counts it
    // Where it lives: its camp's or lair's center and spread. A step's area
    // counts a kill there, or of one living there (pulled out before it fell).
    std::optional<Vec3> home;
    double home_radius = 0;
    // How many it counts as: a camp's veteran 2 (wildlife.h thin_ranged_packs,
    // admin report 380), so clearing the camp still meets a step's Count.
    int worth = 1;
};

// What a kill step names to destroy a lair of a creature type: "lair:<type id>".
inline std::string lair_target(std::string_view creature_type) { return "lair:" + std::string(creature_type); }

// Whether a kill step's target ("any", "creature", "bandit", "lair", a type
// id, a gang, a lair_target) is met by a kill of what `tags` describe.
bool target_matches(std::string_view target, const KillTags& tags);

// The foes a step takes (clearing where it sends players must be enough):
// whom, a kill step's target, an apply step's On when it defeats them, a
// collect step's DropFrom (else Track: items its loot tables drop), a use
// step's DropFrom (empty: none; a lair's den isn't counted); and how many,
// its Count (a use step's: all its objects need).
const std::string& quest_step_prey(const QuestStep& step);
int quest_step_foes(const QuestStep& step);
// Camps this close (m) are one place to clear for a step with no area (a
// base's yards and rooms: QuestBook::nearest_of, fit_spawns).
inline constexpr double quest_camp_reach = 100.0;

// Quest-only foes (admin report 348: Kleetus, whom the Legacy's Repo Man
// sends players to deal with, stood by Pah's speeder and shot at whoever
// came near, the quest or not). A creature or bandit type is one when a
// story quest's step names it as its foes (quest_step_prey: its type id) and
// it's there for that: a boss (Boss = yes), or no more of it placed on the
// planet than such a step needs. Galaxies spawned them for the player when
// the step began; here they stay put (clearing the waypoint is enough, as
// fit_spawns has it) but only players on one of those steps, and their
// group, see them, fight them and are gone for by them (GameServer::
// gate_open). Left for everyone (`shared`): a dungeon's (a placement read
// from a file under a dungeons folder: docs/DUNGEONS.md, anyone fights its
// bosses, no lockout), one a repeatable quest names, and a gang's own (not
// a boss) in a camp mission terminals send players to (Missions = yes; a
// boss there is gated, and the camp's mission is its other members).
struct QuestGate {
    std::vector<std::pair<std::string, int>> steps;  // (quest id, step index)
};
struct QuestOnlyFoe {
    std::string type_id;
    std::string name;
    std::vector<std::pair<std::string, int>> steps;  // the steps naming it (quest id, step index)
    bool hostile = false;  // it goes for players near it: an outlaw, an aggressive or territorial creature
    bool boss = false;     // Boss = yes: a named one
    int placed = 0;        // how many stand on the planet (camps' members and lairs')
    std::string shared;    // why it's left for everyone ("dungeon", "repeatable", "missions"); "": gated
};

// Whether an event's detail (tags, comma-separated: "pistols,weaponsmith,
// wp_pistol_d18") has a step's Detail among them.
bool detail_matches(std::string_view wanted, std::string_view tags);

inline constexpr int max_active_quests = 12;  // not counting Getting Started's, nor missions
inline constexpr int max_active_starter = 5;   // Getting Started quests under way at once
// Terminal missions under way at once, a pool of their own (bug report 137:
// was 5, and they filled the journal against quests; Galaxies' terminals
// allowed 2).
inline constexpr int max_active_missions = 25;

// The quests a hub offers (game/hubs/*_quests.ini) and the missions its
// terminals generate. Missions are named by what they're about and where
// ("mission:lair:naboo:3", "mission:camp:naboo:1"; without a planet, the
// book's own: a book with none, or a save from before planets were named),
// so a saved one is rebuilt from the hub's spawns rather than stored. One
// from another planet is known only by name there: its steps wait for that
// planet ("Travel to the lair on Naboo").
class QuestBook {
public:
    // Reads [quest] sections, each followed by its [step] sections; a folder:
    // every .ini in it, by name. Throws std::runtime_error on a malformed file.
    // Several loads add up (Prerequisites may name a quest of another file).
    void load(const std::filesystem::path& path);
    void add(QuestDef def);
    // The planet this book's hub is on (a terrain bake's name, "tatooine";
    // compared normalized). Quests and steps on another planet are known
    // (they show in the log, keep their progress) but nothing here advances
    // them and their people aren't looked for here. Empty: one planet only.
    void set_planet(std::string_view planet);
    const std::string& planet() const { return planet_; }
    // The instance this book's hub is (galaxy.ini's [instance] Id, as
    // steps' Instance names it); "": a planet's. A step aboard an instance
    // (QuestStep::aboard) is here in that instance and nowhere else,
    // whatever planet its quest is on (its giver's).
    void set_instance(std::string_view id) { instance_ = std::string(id); }
    const std::string& instance() const { return instance_; }
    // What places are called, for players: galaxy.ini's names ("yavin4" ->
    // "Yavin 4", the instance "corvette_rebel" -> "Corellian Corvette"),
    // keyed as normalize_planet has them. One without a name: its key with
    // a capital, a number at its end set apart ("yavin4" -> "Yavin 4").
    void set_place_names(std::map<std::string, std::string> names) { place_names_ = std::move(names); }
    std::string place_name(std::string_view place) const;
    // Where a step is done, for its hint in the quest log ("(Yavin 4)"):
    // aboard an instance, its name; else its planet's.
    std::string where_name(const QuestStep& step) const;
    // Whether a quest's giver is here, and whether a step can advance here.
    bool local(const QuestDef& def) const;
    bool here(const QuestStep& step) const;
    // Lairs and camps for missions, and where their distances are measured
    // from (the hub).
    void set_world(const WorldSpawns* spawns, Vec3 origin);
    // Stage 13: the planet's towns (name, center): a mission's lair or camp
    // is described from the nearest ("north of Anchorhead").
    void set_towns(std::vector<std::pair<std::string, Vec3>> towns);

    // Quests another planet's hub knows and this one doesn't (bug report
    // 147): a journal carries quests from planet to planet, and each is
    // found (find) wherever its owner is, so it shows in the quest log and
    // counts in its own pool (Getting Started's), with its steps' planets.
    // Never offered here (quests() doesn't list them), and nothing here
    // advances them but steps that are here. elsewhere_of copies `other`'s
    // quests, tagging those that don't say their planet (a planet's own
    // file doesn't) with `planet` ("": left as they are); add_elsewhere
    // adds such a set, those this book has itself left out.
    using Elsewhere = std::map<std::string, QuestDef, std::less<>>;
    static Elsewhere elsewhere_of(const QuestBook& other, std::string_view planet);
    void add_elsewhere(std::shared_ptr<const Elsewhere> quests);
    const std::vector<std::shared_ptr<const Elsewhere>>& elsewhere() const { return elsewhere_; }

    // A quest, or a mission by its id; nullptr if there's none. Another
    // planet's (add_elsewhere) after this book's own.
    const QuestDef* find(std::string_view id) const;
    // Player-made city quests (docs/HOUSING.md, H12): who answers find for
    // "mission:city:<n>" ids (a game server, from its galaxy's board; the
    // pointers it gives stay good until it unbinds or drops them from the
    // journals). Bound by the server the book is set on; `owner` unbinds only its own.
    using CityQuestLookup = std::function<const QuestDef*(std::string_view id)>;
    void bind_city_quests(CityQuestLookup lookup, const void* owner) const;
    void unbind_city_quests(const void* owner) const;
    const std::vector<QuestDef>& quests() const { return quests_; }
    // Names of the people who give quests here (local quests'), and who
    // offer chain quests again (regiver).
    std::vector<std::string> givers() const;
    // Who offers a chain quest again (one with no Giver, started by another's
    // Next) once its hand-off was missed: dropped, or the journal was full
    // when the quest before it was done. The person its first step sends the
    // player to (Lar's Homestead's Zef Ando), else the one the quest before
    // it ends with; "" for any other quest. A breadcrumb (its one step a
    // talk) is offered again by the one the quest before was turned in to,
    // on the same planet (Darklighter Cache's guard, for Find Jem Lavar).
    const std::string& regiver(std::string_view id) const;
    // Whether a quest is on the Legacy's path: a Legacy quest, one whose Next
    // leads on to one, or a breadcrumb to one's Giver (the Meatlump
    // Themepark's First Time and its breadcrumb to the King, before part 18).
    bool on_legacy(std::string_view id) const;
    // Hand-offs on the Legacy's path this journal missed (admin report 296):
    // for each finished quest on it none of whose Next quests was ever taken,
    // nor any quest that requires it (a Next added since, one held back for
    // combat level `level`, a journal that was full), those that can be
    // accepted now: the breadcrumbs to whoever offers the next quest. The game server starts
    // them when a character joins and when they go up a level, so the chain
    // never stops with nothing next. Each at most once, in journal order.
    std::vector<const QuestDef*> missed_hand_offs(const std::vector<QuestProgress>& journal,
                                                  const QuestStandings* standings = nullptr, int level = 0) const;
    // What `giver` offers a character with this journal now. `level`: their
    // combat level, for quest_level_met (0: not known, not held back).
    std::vector<const QuestDef*> offered_by(std::string_view giver, const std::vector<QuestProgress>& journal,
                                            const QuestStandings* standings = nullptr, int level = 0) const;
    // Why `giver` offers nothing now, for the player: the quest of theirs
    // they're already on, the quest to finish first (and whose it is), a
    // full journal, the combat level their work opens at, or that there's
    // no more; "" when they do offer something.
    std::string why_none(std::string_view giver, const std::vector<QuestProgress>& journal,
                         const QuestStandings* standings = nullptr, int level = 0) const;
    // What a mission terminal offers now: up to `count` destroy missions
    // between 300 m and 3 km out (from `from`, the terminal; else the hub's
    // origin), a different set every 10 minutes (`now` in seconds), never
    // one the character already has, nor one too far above combat level
    // `level` (quest_level_met; 0: any).
    std::vector<const QuestDef*> missions(double now, const std::vector<QuestProgress>& journal, size_t count = 6,
                                          const Vec3* from = nullptr, int level = 0) const;
    // `standings`: the character's, for quests that need one (none: every
    // standing 0). `level`: their combat level (quest_level_met; 0: not known).
    // `more_missions`: past max_active_missions (a Courier's: docs/TAILORING.md).
    bool can_accept(const QuestDef& def, const std::vector<QuestProgress>& journal,
                    const QuestStandings* standings = nullptr, int level = 0, int more_missions = 0) const;
    // Whether this journal could take it but for room: not taken, its
    // prerequisites done and standings met, no quest taken ruling it out,
    // and the character's combat level near enough its own (quest_level_met).
    bool open_to(const QuestDef& def, const std::vector<QuestProgress>& journal,
                 const QuestStandings* standings = nullptr, int level = 0) const;
    // Whether its prerequisites, standings and alternatives (RequiresAny) are met.
    bool requirements_met(const QuestDef& def, const std::vector<QuestProgress>& journal,
                          const QuestStandings* standings) const;
    // What standings are called, for why_none ("group:jabba" -> "Jabba the
    // Hutt"); a key without a name is said as it is.
    void set_standing_names(std::map<std::string, std::string> names) { standing_names_ = std::move(names); }
    // The wall clock (Unix seconds) cooldowns are measured by; tests set
    // their own. Default: the system's.
    void set_clock(std::function<int64_t()> clock) { clock_ = std::move(clock); }
    int64_t now_seconds() const;
    // Seconds until a repeatable quest with a Cooldown is offered again to
    // this journal; 0: it's not waiting.
    int64_t cooldown_left(const QuestDef& def, const std::vector<QuestProgress>& journal) const;
    // Whether `giver` has a quest this journal hasn't finished (not yet open to
    // them, or under way): the giver isn't done with them.
    bool has_work_left(std::string_view giver, const std::vector<QuestProgress>& journal,
                       const QuestStandings* standings = nullptr) const;
    // The questline of the work `giver` has left for this journal (as
    // has_work_left, giver_marker_line of those quests: "faction" if all of
    // it is faction work); "" if none or no line.
    std::string giver_line(std::string_view giver, const std::vector<QuestProgress>& journal,
                           const QuestStandings* standings = nullptr) const;
    // The names creatures and bandits go by that a kill target stands for (a
    // type id, a gang, "creature", "bandit" or "any"), for marking them.
    std::vector<std::string> target_names(std::string_view target) const;
    // The nearest lair or camp of a kill target to `from` holding at least
    // `need` of them (a camp with those within quest_camp_reach; else the one
    // holding the most), if the hub's world has one.
    std::optional<Vec3> nearest_of(std::string_view target, Vec3 from, int need = 1) const;
    // The floor height (a camp's or lair's Height, as nearest_of gives it) of
    // the lair or camp of a kill target nearest `at` whose own area meets the
    // `radius` round it, if that one stands on a floor (a cave's, a
    // bunker's); none if it stands on the terrain or none is near. For a
    // step that names its own place (admin report 378).
    std::optional<double> floor_near(std::string_view target, Vec3 at, double radius) const;
    // How many of step `step`'s foes (quest_step_prey) the place it sends
    // players to must hold: its own, and the steps just before it's on the
    // same foes in the same place (killing five for one leaves none for the
    // next), less those an ambush or a turned person brings (`spawns`, for
    // whom they are; none: not counted).
    static int clear_need(const QuestDef& def, size_t step, const WorldSpawns* spawns = nullptr);
    // Clearing where a quest sends players is enough, never a wait on
    // respawns: grows the lairs and camps this planet's quest steps send
    // players to so they hold clear_need of their foes. A step with an area:
    // the largest of them there grows; without one, every lair of its kind,
    // or, if no camp (with those within quest_camp_reach) holds enough, the
    // camps holding the most of them, smallest first (their members of the
    // kind cloned, bosses never). A quest-only foe (gate_spawns, called
    // first) counts only for the steps it's seen on. Call before the world
    // is populated. What it grew, as "camp <name> 5 -> 8", if asked.
    void fit_spawns(WorldSpawns& spawns, std::vector<std::string>* grown = nullptr) const;
    // Gates this planet's quest-only foes (QuestOnlyFoe, QuestGate): each
    // camp's members (CampSpawn::gates) and lair (LairSpawn::gate) of one,
    // unless it's shared. `sources`: where each lair and camp was read
    // (HubConfig::sources), for the dungeons'; none: no placement is a
    // dungeon's. Before fit_spawns (which then counts for each step only
    // those it sees) and before the world is populated. Every
    // quest-only foe found, gated or shared; with `apply` false, only
    // found (nothing gated).
    std::vector<QuestOnlyFoe> gate_spawns(WorldSpawns& spawns, const std::vector<HubSource>* sources = nullptr,
                                          bool apply = true) const;

    // Events. Each advances whatever the journal's quests are waiting on.
    // `held(item)` counts the items of a def the character carries.
    QuestEffects on_kill(std::vector<QuestProgress>& journal, const KillTags& tags, Vec3 at,
                         const std::function<int(std::string_view)>& held = {}) const;
    // Being at `at` (go_to steps, race checkpoints); `from`, if given, is
    // where the player was at the last check: a race checkpoint counts if
    // the way between passed it (a fast swoop doesn't skip one).
    QuestEffects on_position(std::vector<QuestProgress>& journal, Vec3 at, const Vec3* from = nullptr) const;
    // The clock (`now` in server seconds): starts the countdown of steps
    // against it, and sends back those out of time.
    QuestEffects tick(std::vector<QuestProgress>& journal, double now) const;
    // The player died (bug report 120): each quest whose current step
    // death_step sends back goes there, its count and clock cleared, saying
    // so (and its step's comm and ambush again only when the step is
    // started again: a talk, a use or a place reached moves on to it).
    QuestEffects on_death(std::vector<QuestProgress>& journal) const;
    // Where dying on step `step` of `def` sends the quest (0-based; -1:
    // nowhere, nothing changes). Its Death if it has one; else a step
    // against the clock goes where running out of time would (timeout_step),
    // and a step whose own Ambush brought the foes goes back to the step
    // before it when that's a talk, a use or a place to reach (doing it again springs the
    // ambush again); an escort step keeps its own rules (on_escort), and
    // one that would go back to itself stays as it is.
    static int death_step(const QuestDef& def, int step);
    // The step whose Time the current step `step` runs against (itself, or
    // the one a Timed chain started from); -1: no clock.
    static int timer_start(const QuestDef& def, int step);
    // Where running out of the clock that step `start` (a timer_start)
    // set going sends the quest (0-based; -1 if there's no such step): its
    // Timeout if it has one; else the talk, use or place to reach just
    // before it, which starts the clock again only when it's done again
    // (bug report 169), unless that step is against a clock too; else (a
    // race, a clock on a quest's first step) `start` itself, the clock
    // started over. Either way, a step whose own Ambush brought its foes
    // gives way to the talk, use or place before it (springs_again), as a
    // death's does: going back to the very step would bring nobody to
    // fight, and its clock would run out again and again (Teach the
    // Ragtags a Lesson's Timeout named its own step).
    static int timeout_step(const QuestDef& def, int start);
    // Where going back to step `back` starts it properly: a step whose own
    // Ambush springs only as it starts (not an escort's) goes back to the
    // talk, use or place before it (no ambush of its own), so doing that
    // again springs the ambush again; any other step is `back` itself.
    static int springs_again(const QuestDef& def, int back);
    // An event (`name`, with `detail`: what it was about, tags comma-separated,
    // as "pistols,weaponsmith,wp_pistol_d18"): a step naming it counts if its
    // Detail is empty or one of the tags.
    // An EachPlace step counts it only where `place_of` says it happened
    // (an index among the step's places; -1: at none of them), once a place.
    QuestEffects on_event(std::vector<QuestProgress>& journal, std::string_view name,
                          std::string_view detail = {},
                          const std::function<int(const QuestStep&)>& place_of = {}) const;
    // Quests in an instance's steps (after a step with an Instance, before
    // its escape: an event "escape" step done) go back to that step, to be
    // sent in again: the player left the instance without escaping (time
    // ran out, the server went, they logged off). Not those of instance
    // `keep` (the one the player is in). True if any did.
    bool rewind_instances(std::vector<QuestProgress>& journal, std::string_view keep = {}) const;
    // Saved progress past a quest's last step, not done and no reward to
    // choose (a destroy mission saved when it had a step to reach the place
    // first, bug report 139): on its last step again. True if any was.
    bool fit_saved(std::vector<QuestProgress>& journal) const;
    // The instance step `step` of `def` happens in ("" outside any).
    static std::string instance_of(const QuestDef& def, int step);
    QuestEffects on_talk(std::vector<QuestProgress>& journal, std::string_view npc,
                         const std::function<int(const std::string&)>& held) const;
    QuestEffects on_inventory(std::vector<QuestProgress>& journal,
                              const std::function<int(const std::string&)>& held) const;
    // Uses object `index` of quest `id`'s current step (a use step), from
    // `at`: within the step's reach, each object once.
    // `held` as on_kill's: an object that Needs items takes them (none
    // given: the caller checked).
    QuestEffects on_use(std::vector<QuestProgress>& journal, std::string_view id, int index, Vec3 at,
                        const std::function<int(std::string_view)>& held = {}) const;
    // A use step's object's name, look and needs (QuestStep::spot_*).
    static const std::string& object_name(const QuestStep& step, int index);
    static const std::string& object_look(const QuestStep& step, int index);
    static std::pair<std::string, int> object_needs(const QuestStep& step, int index);
    // Uses quest `id`'s current step's item (an apply step) on the hub person
    // `npc`, or on a creature or bandit (`tags`, standing at `at`). The
    // caller checks the item is carried, and that it's in reach.
    // `caught`: a townsperson turned the player in (QuestStep::caught_chance,
    // rolled by the caller): it doesn't count, and the step's Caught springs.
    QuestEffects on_apply(std::vector<QuestProgress>& journal, std::string_view id, std::string_view npc,
                          const KillTags* tags, Vec3 at, bool caught = false) const;
    // An emote (social `emote`, as typed: "cheer") done to the hub person
    // `npc`: emote steps waiting on them count it if it's one they want.
    QuestEffects on_emote(std::vector<QuestProgress>& journal, std::string_view npc, std::string_view emote) const;
    // Whether an emote step's person `index` is pleased by `emote`.
    static bool emote_pleases(const QuestStep& step, int index, std::string_view emote);
    // What happened to quest `id`'s escortee (its current step, an escort
    // step): met, they follow; arrived, the step is done; killed or left,
    // the step starts over (they wait at its start again).
    QuestEffects on_escort(std::vector<QuestProgress>& journal, std::string_view id, EscortEvent event) const;
    // Whether an escort step's progress has its person following.
    static bool escort_following(const QuestProgress& progress) { return progress.count > 0; }
    // Takes every quest of themepark `park` out of the journal (done or
    // under way), for it to be done again; how many it took.
    int reset_park(std::vector<QuestProgress>& journal, std::string_view park) const;
    // A battle fought to its end (space or ground; won or not).
    QuestEffects on_battle(std::vector<QuestProgress>& journal, bool space, bool won) const;
    // Skips quest `id`'s current step, a battle step: it passes, or the quest
    // is dropped for its SkipTo (taken in its place, if it can be).
    QuestEffects skip(std::vector<QuestProgress>& journal, std::string_view id) const;
    // Starts a quest (after can_accept). Its first step may be done already:
    // call on_position and on_inventory after.
    QuestEffects accept(std::vector<QuestProgress>& journal, const QuestDef& def) const;
    // Chooses reward `index` (QuestReward::choices) of quest `id`, waiting
    // on it: that completes it.
    QuestEffects choose(std::vector<QuestProgress>& journal, std::string_view id, int index) const;
    // Whether a quest's steps are done and it waits on a reward choice.
    static bool choosing(const QuestProgress& progress, const QuestDef& def);
    QuestEffects abandon(std::vector<QuestProgress>& journal, std::string_view id) const;

    // Collections (docs/THEMEPARKS.md, T6). Puts the slots of every
    // collection open to this journal into it (its Requires and Standing
    // met), passes quest steps whose quest is done (`done_too`: quests just
    // completed, which a repeatable's tidy may have taken out already), and
    // completes collections whose slots are all done. Call after the
    // journal changes, and once it's loaded.
    QuestEffects settle(std::vector<QuestProgress>& journal, const QuestStandings* standings,
                        const std::vector<std::string>& done_too = {}) const;
    // Whether a quest is a collection or one of its slots.
    static bool collection_part(const QuestDef& def) { return def.line == "collection"; }
    // A piece the player still needs of collection `id` (a collect slot's
    // item, its slot not done and the item not carried), picked by `salt`;
    // "" if none.
    std::string missing_piece(std::string_view id, const std::vector<QuestProgress>& journal,
                              const std::function<int(std::string_view)>& held, uint64_t salt) const;
    // A piece using an object named `object` gives: of the collections
    // under way whose PiecesFrom names it, one still needed; "" if none.
    std::string piece_for(std::string_view object, const std::vector<QuestProgress>& journal,
                          const std::function<int(std::string_view)>& held, uint64_t salt) const;
    // How many of a collection's slots this journal has done.
    int slots_done(const QuestDef& collection, const std::vector<QuestProgress>& journal) const;

    // Whether a kill counts for a step's target.
    static bool matches(const QuestStep& step, const KillTags& tags, Vec3 at);
    // Whether a kill made on go_to step `step` is of the foes guarding its
    // spot (bug reports 110 and 139): the next step's prey (a kill, or a
    // collect's DropFrom), or (that a kill step) the one after's (early),
    // felled within quest_camp_reach of the spot, or living there. Such a
    // kill reaches the spot and counts, as the fight starts before the
    // player gets there.
    static bool guards(const QuestDef& def, int step, const KillTags& tags, Vec3 at);
    // Whether a kill made on kill step `step` is, not its own, but the next
    // kill step's (a camp's boss felled before its gang): banked for that
    // step (QuestProgress::ahead), where the area allows (the next step's,
    // else this one's, with quest_camp_reach; neither: anywhere).
    static bool early(const QuestDef& def, int step, const KillTags& tags, Vec3 at);
    // Whether a kill made on kill step `step` is of what the collect step
    // after it (or after the next kill step) takes its item from (DropFrom):
    // that step, -1 if none. The item is given then, so the collect is done
    // as it starts (its carrier felled in the fight before it). The areas
    // as early's.
    static int drops_early(const QuestDef& def, int step, const KillTags& tags, Vec3 at);
    // Whether a kill at `at` is in a step's area (none: anywhere): it fell
    // there, or its home's spread reaches into it.
    static bool in_area(const QuestStep& step, const KillTags& tags, Vec3 at);
    // How many of a use step's objects a progress count (a mask) has used,
    // and whether it has used object `index`.
    static int objects_used(int count);
    static bool object_used(int count, int index);
    // How much of `step` a progress count has done: the objects, people or
    // places (a mask: a use, an emote, an EachPlace event step), else the count.
    static int step_done(const QuestStep& step, int count);

private:
    const QuestDef* mission(std::string_view id) const;
    // Whether a quest of this journal excludes `def`, or `def` excludes it
    // (or names it in Unless), or `def` is a breadcrumb whose quest was taken.
    bool ruled_out(const QuestDef& def, const std::vector<QuestProgress>& journal) const;
    // Chain quests' regivers (by: who; after: the quests whose Next it is).
    struct Rehand {
        std::string by;
        std::vector<std::string> after;
    };
    const std::map<std::string, Rehand, std::less<>>& rehands() const;
    // Whether `giver` gives `def` to this journal: its Giver, or its regiver
    // while it's out of the journal and a quest before it is done.
    bool gives(const QuestDef& def, std::string_view giver, const std::vector<QuestProgress>& journal) const;
    void advance(QuestProgress& progress, const QuestDef& def, QuestEffects& effects) const;

    std::vector<QuestDef> quests_;
    std::map<std::string, size_t, std::less<>> index_;
    std::vector<std::shared_ptr<const Elsewhere>> elsewhere_;  // add_elsewhere
    std::string planet_;
    std::string instance_;  // set_instance
    std::map<std::string, std::string> place_names_;  // set_place_names
    const WorldSpawns* spawns_ = nullptr;
    Vec3 origin_;
    std::vector<std::pair<std::string, Vec3>> towns_;  // Stage 13
    std::map<std::string, std::string> standing_names_;
    std::function<int64_t()> clock_;
    mutable std::map<std::string, QuestDef, std::less<>> missions_;  // built on demand
    mutable CityQuestLookup city_quests_;          // bind_city_quests
    mutable const void* city_quests_owner_ = nullptr;
    mutable std::map<std::string, Rehand, std::less<>> rehands_;     // built on demand (rehands)
    mutable bool rehands_built_ = false;
    mutable std::set<std::string, std::less<>> legacy_path_;  // built on demand (on_legacy)
    mutable bool legacy_path_built_ = false;
};

// A planet's name as quests compare it: lower case, letters and digits only
// ("Yavin 4" -> "yavin4", the terrain bake's name).
std::string normalize_planet(std::string_view name);

// "1.2 km north-east", from `from` to `to` (game space: +z is north and -x
// east, since Galaxies' x is negated).
std::string describe_direction(Vec3 from, Vec3 to);

} // namespace swbfo::core
