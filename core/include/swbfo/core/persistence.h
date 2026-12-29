#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "swbfo/core/cities.h"
#include "swbfo/core/crafting.h"
#include "swbfo/core/groups.h"
#include "swbfo/core/items.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/quest.h"
#include "swbfo/core/structures.h"
#include "swbfo/core/telemetry.h"
#include "swbfo/core/vec3.h"

namespace swbfo::core {

// Identifies anything that's saved (characters now; items, structures and
// resource spawns later). Never reused, and never 0.
using PersistentId = uint64_t;

// A saved character.
struct CharacterRecord {
    PersistentId id = 0;
    std::string name;  // unique; stands in for an account login until there are accounts
    Vec3 position;     // game space
    float yaw = 0;
    std::string species = "human";
    std::string gender = "male";
    std::string location = "Mos Eisley";
    std::string appearance = "{}";
    int64_t credits = 0;
    int64_t faction_points = 0;
    int64_t experience = 0;
    int active_loadout = 0;

    friend bool operator==(const CharacterRecord&, const CharacterRecord&) = default;
};

// A player's bug report (the pause menu's Report Bug): what they wrote, what
// their game said about itself, and who and where the server knew them as.
struct BugReport {
    int64_t id = 0;
    int64_t reported_at = 0;   // unix seconds; set by the store when 0
    std::string reporter;      // the character's name
    uint64_t account = 0;      // with accounts: theirs (0: none)
    std::string server;        // the server's id, else "local"
    std::string location;      // the planet, or "battle <name>"
    Vec3 position;             // game space, where the server had them
    std::string text;          // what they wrote
    std::string context;       // what their client added: build, map, graphics, ...

    friend bool operator==(const BugReport&, const BugReport&) = default;
};

// Most reports a store keeps: past it, new ones are refused until some are
// cleared (swbfo_server --bugs <db> --clear), so a flood can't fill the disk.
inline constexpr int64_t max_bug_reports = 5000;

// A player's report on another player (the pause menu's Report Player): who
// and why, what the reporter wrote (untrusted text: kept and printed, never
// run or fed to anything), and the target's last chat lines the server still
// had, as evidence.
struct PlayerReport {
    int64_t id = 0;
    int64_t reported_at = 0;   // unix seconds; set by the store when 0
    std::string reporter;      // the reporting character's name
    uint64_t account = 0;      // the reporter's account (0: none)
    std::string target;        // the reported character's name, as the server knows it
    uint64_t target_account = 0;  // theirs, if the server knows it (0: not known)
    std::string server;        // the server's id, else "local"
    std::string location;      // the planet, or "battle <name>"
    std::string reason;        // net::report_reason_name
    std::string text;          // what the reporter wrote
    std::string evidence;      // the target's last chat lines, oldest first, one per line

    friend bool operator==(const PlayerReport&, const PlayerReport&) = default;
};

// Report text from a player, made safe to keep and print: control characters
// (escape sequences) and bidirectional overrides out, tabs and carriage
// returns as spaces, newlines kept only with `keep_newlines` (else a space),
// cut to `max_chars` characters. It is only ever stored and shown, never run.
std::string clean_report_text(const std::string& text, size_t max_chars, bool keep_newlines);

// Most player reports a store keeps (as max_bug_reports: refused until cleared,
// swbfo_server --player-reports <db> --clear).
inline constexpr int64_t max_player_reports = 5000;
// A bug report's screenshot (bug report 40): a JPEG of at most this many
// bytes, kept as a file beside the store; at most this many bytes of them in
// all, refusing more until some are cleared (no disk filled by reports). An
// upload not finished within bug_shot_time s is dropped. The client resends
// a part unacknowledged after bug_shot_resend s and gives up after
// bug_shot_give_up s.
inline constexpr uint32_t max_bug_shot = 512 * 1024;
inline constexpr uint64_t max_bug_shots_total = 1024ull * 1024 * 1024;
inline constexpr double bug_shot_time = 120;
inline constexpr double bug_shot_resend = 1.0;
inline constexpr double bug_shot_give_up = 90;
// A screenshot for the website (F11, admins only): a WebP at the screen's
// full size of at most max_site_shot bytes, kept beside the store in its own
// folder with a note of where it was taken; at most max_site_shots_total
// bytes of them (notes included) in all, refusing more until some are
// cleared. One every site_shot_gap s a player. It goes up as a bug report's
// screenshot does (the same parts, acknowledgements and times).
inline constexpr uint32_t max_site_shot = 12 * 1024 * 1024;
inline constexpr uint64_t max_site_shots_total = 2048ull * 1024 * 1024;
inline constexpr double site_shot_gap = 3;

// A saved player structure (docs/HOUSING.md, Persistence): which planet,
// its type by id (StructureBook indices move as the file grows), and the
// rest as it stands. `placed.type` isn't kept.
struct StructureRecord {
    std::string planet;
    std::string type;  // StructureType::id
    PlacedStructure placed;
};

// Player structures, every planet's (docs/HOUSING.md). Housing moves behind
// the backend service later (docs/ARCHITECTURE.md): this is what moves.
class StructureStore {
public:
    virtual ~StructureStore() = default;
    virtual std::vector<StructureRecord> list_structures(const std::string& planet) = 0;
    // A character's, on every planet (their lots).
    virtual std::vector<StructureRecord> list_owned(PersistentId owner) = 0;
    // Saves a new one, giving it its id (never reused, never 0).
    virtual StructureRecord create_structure(const StructureRecord& record) = 0;
    virtual void save_structure(const StructureRecord& record) = 0;
    // Removes its decor and stored items too.
    virtual bool remove_structure(PersistentId id) = 0;
    // Its decor and the items in its containers (docs/HOUSING.md, Part 2).
    virtual std::vector<StructureItem> list_structure_items(PersistentId structure) = 0;
    // Saves a new one, giving it its id (never reused, never 0).
    virtual StructureItem add_structure_item(const StructureItem& item) = 0;
    virtual void save_structure_item(const StructureItem& item) = 0;
    virtual bool remove_structure_item(PersistentId id) = 0;
    // Player cities (docs/HOUSING.md, Part 6; H8): a planet's.
    virtual std::vector<City> list_cities(const std::string& planet) = 0;
    // Saves a new one, giving it its id (never reused, never 0).
    virtual City create_city(const City& city) = 0;
    virtual void save_city(const City& city) = 0;
    virtual bool remove_city(PersistentId id) = 0;
};

// Keeps structures in memory, for tests.
class MemoryStructureStore : public StructureStore {
public:
    std::vector<StructureRecord> list_structures(const std::string& planet) override;
    std::vector<StructureRecord> list_owned(PersistentId owner) override;
    StructureRecord create_structure(const StructureRecord& record) override;
    void save_structure(const StructureRecord& record) override;
    bool remove_structure(PersistentId id) override;
    std::vector<StructureItem> list_structure_items(PersistentId structure) override;
    StructureItem add_structure_item(const StructureItem& item) override;
    void save_structure_item(const StructureItem& item) override;
    bool remove_structure_item(PersistentId id) override;
    std::vector<City> list_cities(const std::string& planet) override;
    City create_city(const City& city) override;
    void save_city(const City& city) override;
    bool remove_city(PersistentId id) override;

private:
    std::map<PersistentId, StructureRecord> structures_;
    std::map<PersistentId, StructureItem> items_;
    std::map<PersistentId, City> cities_;
    PersistentId next_id_ = 1;
    PersistentId next_item_ = 1;
    PersistentId next_city_ = 1;
};

// An hour's experience for one character in one profession from one source
// (docs/XP_BALANCE.md, Part 9 step 9): how fast the live game levels each
// profession, and from what. `source`: kill, armor, vehicle, battle, quest,
// mission_<its kind>, ability, sample, companion, performance, trade, civic,
// craft, salvage, gather, riding, slice; "other" for anything not yet named.
struct XpLedgerEntry {
    PersistentId character = 0;
    int64_t hour = 0;  // unix seconds / 3600
    std::string profession;
    std::string source;
    int64_t xp = 0;

    bool operator==(const XpLedgerEntry&) const = default;
};

// Durable storage for characters. Game code talks only to this interface,
// never to a database (see docs/ARCHITECTURE.md#persistence). Calls are
// synchronous for now. Implementations throw std::runtime_error on storage
// failures.
class CharacterStore {
public:
    virtual ~CharacterStore() = default;

    virtual std::optional<CharacterRecord> find(PersistentId id) = 0;
    virtual std::optional<CharacterRecord> find_by_name(const std::string& name) = 0;
    virtual std::vector<CharacterRecord> list_all() = 0;
    // Saves a new character and returns it with its newly assigned id.
    // Throws std::runtime_error if the name is taken.
    virtual CharacterRecord create_character(const CharacterRecord& record) = 0;
    virtual CharacterRecord create(const std::string& name, Vec3 position, float yaw) {
        return create_character({.name = name, .position = position, .yaw = yaw});
    }
    // Updates existing characters, all or none.
    virtual void save(std::span<const CharacterRecord> characters) = 0;
    virtual bool remove(PersistentId id) = 0;

    // Small per-character facts that need no table of their own (milestones
    // learned from trainers, the bank, where the character's clone is kept):
    // "" when there's none.
    virtual std::string get_extra(PersistentId, const std::string&) { return {}; }
    virtual void set_extra(PersistentId, const std::string&, const std::string&) {}
    // Stage 12: an item's color JSON rewritten in place (a slice, a dye). False if there's no such item.
    virtual bool update_item_colors(PersistentId, const std::string&) { return false; }
    // An item's def id rewritten in place (a retired id's replacement,
    // migrate_retired_items). False if there's no such item.
    virtual bool update_item_def(PersistentId, const std::string&) { return false; }
    // A character's friends and ignored players (docs/SOCIAL.md: /friend,
    // /ignore), by character name as written, in the order added; saved
    // whole (every entry replaced). By default, not kept.
    virtual SocialLists load_social(PersistentId) { return {}; }
    virtual void save_social(PersistentId, const SocialLists&) {}
    // The saved character named `name` in any case: their name as written
    // (an exact match first); "" if there's none.
    virtual std::string character_name(const std::string& name) {
        const std::optional<CharacterRecord> found = find_by_name(name);
        return found ? found->name : std::string();
    }

    // Inventory, loadouts, and character economy.
    virtual std::vector<ItemInstance> list_items(PersistentId owner_id) = 0;
    virtual ItemInstance grant_item(const ItemInstance& item) = 0;
    virtual bool remove_item(PersistentId item_id) = 0;
    virtual bool update_item_quantity(PersistentId item_id, int quantity) = 0;
    virtual std::vector<CharacterLoadout> list_loadouts(PersistentId owner_id) = 0;
    virtual void save_loadout(PersistentId owner_id, const CharacterLoadout& loadout) = 0;
    virtual void update_economy(PersistentId id, int64_t credits, int64_t faction_points, int64_t experience,
                                int active_loadout) = 0;
    // The character's quest journal: what it has taken and finished.
    virtual std::vector<QuestProgress> list_quests(PersistentId owner_id) = 0;
    // Replaces the character's journal.
    virtual void save_quests(PersistentId owner_id, std::span<const QuestProgress> quests) = 0;
    // The character's experience in each profession it has any in.
    virtual std::vector<ProfessionProgress> list_professions(PersistentId owner_id) = 0;
    // Replaces it.
    virtual void save_professions(PersistentId owner_id, std::span<const ProfessionProgress> professions) = 0;
    // Dedicated Material Vault & Recipe Presets.
    virtual std::vector<MaterialStack> list_materials(PersistentId owner_id) = 0;
    virtual void save_materials(PersistentId owner_id, std::span<const MaterialStack> materials) = 0;
    virtual std::vector<RecipePreset> list_presets(PersistentId owner_id) = 0;
    virtual void save_preset(PersistentId owner_id, const RecipePreset& preset) = 0;
    virtual bool delete_preset(PersistentId owner_id, const std::string& name) = 0;
    // Per-character faction reputation standing across all 4 playable factions.
    virtual std::map<std::string, int64_t> list_reputation(PersistentId owner_id) = 0;
    virtual void save_reputation(PersistentId owner_id, const std::map<std::string, int64_t>& reputation) = 0;
    // Stage 11: match telemetry, one record per finished battle (id and
    // ended_at set by the store when 0), and the newest `limit` back,
    // newest first. By default, not kept.
    virtual int64_t record_match(const MatchTelemetry&) { return 0; }
    virtual std::vector<MatchTelemetry> list_matches(size_t /*limit*/) { return {}; }
    // The experience ledger (docs/XP_BALANCE.md, Part 9 step 9): rows added
    // to what's kept for the same character, hour, profession and source; a
    // character's back, oldest hour first. By default, not kept.
    virtual void add_xp_ledger(std::span<const XpLedgerEntry>) {}
    virtual std::vector<XpLedgerEntry> list_xp_ledger(PersistentId /*character*/) { return {}; }
    // Bug reports: one recorded (its id; 0 when refused: max_bug_reports kept
    // already, or not kept by this store), the newest `limit` back newest
    // first, and all of them cleared (how many were).
    virtual int64_t record_bug(const BugReport&) { return 0; }
    virtual std::vector<BugReport> list_bugs(size_t /*limit*/) { return {}; }
    virtual int64_t clear_bugs() { return 0; }
    // Player reports (PlayerReport), likewise: recorded (its id; 0 when
    // refused), newest first, cleared. The accounts' day counts (how many each
    // account has made since `since` unix seconds) bound what one can send.
    virtual int64_t record_player_report(const PlayerReport&) { return 0; }
    virtual std::vector<PlayerReport> list_player_reports(size_t /*limit*/) { return {}; }
    virtual int64_t clear_player_reports() { return 0; }
    virtual int64_t count_player_reports_by(uint64_t /*account*/, int64_t /*since*/) { return 0; }

    // Player structures (docs/HOUSING.md), kept beside the characters; none:
    // structures last only while the server runs.
    virtual StructureStore* structures() { return nullptr; }

    // Resource spawns (docs/HOUSING.md, Part 3): every one there's been, for
    // the registry (vault stacks outlive their spawns). Adding one with an id
    // already kept changes nothing. By default, not kept.
    virtual std::vector<ResourceDef> list_resource_spawns() { return {}; }
    virtual void add_resource_spawn(const ResourceDef&) {}
};

// Keeps everything in memory, for tests.
class MemoryCharacterStore : public CharacterStore {
public:
    std::optional<CharacterRecord> find(PersistentId id) override;
    std::optional<CharacterRecord> find_by_name(const std::string& name) override;
    std::vector<CharacterRecord> list_all() override;
    CharacterRecord create_character(const CharacterRecord& record) override;
    void save(std::span<const CharacterRecord> characters) override;
    bool remove(PersistentId id) override;

    std::vector<ItemInstance> list_items(PersistentId owner_id) override;
    ItemInstance grant_item(const ItemInstance& item) override;
    bool remove_item(PersistentId item_id) override;
    bool update_item_quantity(PersistentId item_id, int quantity) override;
    std::vector<CharacterLoadout> list_loadouts(PersistentId owner_id) override;
    void save_loadout(PersistentId owner_id, const CharacterLoadout& loadout) override;
    void update_economy(PersistentId id, int64_t credits, int64_t faction_points, int64_t experience,
                        int active_loadout) override;
    std::vector<QuestProgress> list_quests(PersistentId owner_id) override;
    void save_quests(PersistentId owner_id, std::span<const QuestProgress> quests) override;
    std::vector<ProfessionProgress> list_professions(PersistentId owner_id) override;
    void save_professions(PersistentId owner_id, std::span<const ProfessionProgress> professions) override;
    std::vector<MaterialStack> list_materials(PersistentId owner_id) override;
    void save_materials(PersistentId owner_id, std::span<const MaterialStack> materials) override;
    std::vector<RecipePreset> list_presets(PersistentId owner_id) override;
    void save_preset(PersistentId owner_id, const RecipePreset& preset) override;
    bool delete_preset(PersistentId owner_id, const std::string& name) override;
    std::map<std::string, int64_t> list_reputation(PersistentId owner_id) override;
    void save_reputation(PersistentId owner_id, const std::map<std::string, int64_t>& reputation) override;
    std::string get_extra(PersistentId owner_id, const std::string& key) override;
    void set_extra(PersistentId owner_id, const std::string& key, const std::string& value) override;
    bool update_item_colors(PersistentId item_id, const std::string& color_json) override;
    bool update_item_def(PersistentId item_id, const std::string& def_id) override;
    SocialLists load_social(PersistentId owner_id) override;
    void save_social(PersistentId owner_id, const SocialLists& lists) override;
    std::string character_name(const std::string& name) override;
    int64_t record_match(const MatchTelemetry& match) override;
    std::vector<MatchTelemetry> list_matches(size_t limit) override;
    void add_xp_ledger(std::span<const XpLedgerEntry> rows) override;
    std::vector<XpLedgerEntry> list_xp_ledger(PersistentId character) override;
    int64_t record_bug(const BugReport& report) override;
    std::vector<BugReport> list_bugs(size_t limit) override;
    int64_t clear_bugs() override;
    int64_t record_player_report(const PlayerReport& report) override;
    std::vector<PlayerReport> list_player_reports(size_t limit) override;
    int64_t clear_player_reports() override;
    int64_t count_player_reports_by(uint64_t account, int64_t since) override;
    StructureStore* structures() override { return &structures_; }
    std::vector<ResourceDef> list_resource_spawns() override { return resource_spawns_; }
    void add_resource_spawn(const ResourceDef& def) override;

private:
    MemoryStructureStore structures_;
    std::vector<ResourceDef> resource_spawns_;
    std::vector<MatchTelemetry> matches_;  // Stage 11, oldest first
    std::vector<XpLedgerEntry> xp_ledger_;
    std::vector<BugReport> bugs_;          // oldest first
    int64_t next_bug_ = 1;
    std::vector<PlayerReport> player_reports_;  // oldest first
    int64_t next_player_report_ = 1;
    std::map<PersistentId, std::map<std::string, std::string>> extras_;
    std::map<PersistentId, SocialLists> social_;
    std::map<PersistentId, CharacterRecord> characters_;
    PersistentId next_id_ = 1;
    std::map<PersistentId, ItemInstance> items_;
    PersistentId next_item_id_ = 1;
    std::map<PersistentId, std::map<int, CharacterLoadout>> loadouts_;
    std::map<PersistentId, std::vector<QuestProgress>> quests_;
    std::map<PersistentId, std::vector<ProfessionProgress>> professions_;
    std::map<PersistentId, std::vector<MaterialStack>> materials_;
    std::map<PersistentId, std::vector<RecipePreset>> presets_;
    std::map<PersistentId, std::map<std::string, int64_t>> reputation_;
};

// Grants the standard-issue starter kit and Loadout 0 if the character has no items yet:
// the starting gear picked in the creator (items.h StarterChoice), kept in
// the character's extra starter_kit_key when the server made it, else the
// default kit (a carbine, a pistol, plain clothes).
void ensure_starter_kit(CharacterStore& store, PersistentId char_id);
inline constexpr const char* starter_kit_key = "starter_kit";

// A character's max_character_loadouts loadouts, each at its slot_index: a
// slot never saved is an empty loadout ("Loadout N", empty hands), so every
// slot can be equipped and a slot number is always its place in the list.
std::vector<CharacterLoadout> loadout_slots(CharacterStore& store, PersistentId char_id);

// The rescue beacon everyone carries: used, it takes its owner to their
// bound starport (starports.h: Mos Eisley's until they bind it elsewhere),
// once every rescue_beacon_cooldown seconds; never used up, sold or listed.
inline constexpr const char* rescue_beacon_item = "rescue_beacon";
inline constexpr int64_t rescue_beacon_cooldown = 600;
// Gives a character a rescue beacon if they have none (a new one, and every
// character made before there were any).
void ensure_rescue_beacon(CharacterStore& store, PersistentId char_id);

// Bug report 189: standard ammo is needed again, so every character made
// before then is given starting_standard_ammo plain rounds once (the extra
// standard_ammo_grant_key says it's done; a new character's starter kit sets
// it), added to a plain stack they have or a new one, and put in every
// loadout whose Std Ammo slot is empty. Returns whether it gave them.
inline constexpr const char* standard_ammo_grant_key = "standard_ammo_189";
bool ensure_standard_ammo_grant(CharacterStore& store, PersistentId char_id);
// The notice a character is shown once, on the join that gave them the grant:
// "You've been issued 2,000 Standard Tibanna Cells: ...".
std::string standard_ammo_grant_notice();

// An ammo stack holds max_ammo_for its class (9,999 standard, 99 heavy). One
// saved bigger (grown under the old "+10% ammunition carried" bonuses before
// ed8f0295, 2026-12-27: 10,998 with Corellian Munitions; the owner, 2026-12-28,
// report 343) is cut to that on join, the rest new stacks of the same item
// and grade, none bigger, so no round is lost; loadouts keep the first (now
// full) stack. Returns how many stacks it split.
int split_oversized_ammo_stacks(CharacterStore& store, PersistentId char_id, const ItemCatalog& catalog);

// Saved items of ids no longer in the catalog (items.h RetiredItem; the
// owner, 2026-12-29, report 349: a "bp armor chitin" shown as a weapon that
// he couldn't get rid of). What a migration did, by retired id: how many
// items, and what was given back for them; and the ids it kept because
// they're neither in the catalog nor retired.
struct RetiredTally {
    int count = 0;  // items (a stack counts its quantity)
    int64_t credits = 0;
    int64_t faction_points = 0;
};
struct RetiredMigration {
    std::map<std::string, RetiredTally> retired;
    std::vector<std::string> unknown;  // each once
    int64_t credits() const;
    int64_t faction_points() const;
    void count_unknown(const std::string& def_id);
};
// What becomes of one saved item of `def_id`: kept (in the catalog, or
// unknown: counted in `out.unknown`), given ReplacedBy's id (returned,
// counted), or refunded (`refund` set, its RefundCredits and
// RefundFactionPoints times `quantity` counted in `out`). The caller rewrites or
// removes it.
std::string retired_replacement(const ItemCatalog& catalog, const std::string& def_id, int quantity,
                                RetiredMigration& out, bool* refund = nullptr);
// A character's items (CharacterStore::list_items) of retired ids: a
// replaced one keeps its row (update_item_def), so loadouts holding it keep
// it; a refunded one is removed, taken out of every saved loadout and ship
// loadout, and its refund added to the character's credits and Faction
// Points (update_economy). Run on join, before the character is loaded.
void migrate_retired_items(CharacterStore& store, PersistentId char_id, const ItemCatalog& catalog,
                           RetiredMigration& out);
// The same for items kept in a list of their own (the bank's): rewritten in
// place or erased; the refunds are only counted in `out` (the caller pays them).
// Whether anything changed.
bool migrate_retired_list(std::vector<ItemInstance>& items, const ItemCatalog& catalog, RetiredMigration& out);
// A line for each retired id a migration touched, for the player's chat:
// "Blueprint: Chitin Armor is no longer in the game (Chitin Armor is a basic
// heavy set now, ...): refunded 8,000 credits."
std::vector<std::string> retired_notices(const RetiredMigration& migration, const ItemCatalog& catalog);

} // namespace swbfo::core
