#pragma once

#include <filesystem>

#include "swbfo/core/persistence.h"

struct sqlite3;
struct sqlite3_stmt;

namespace swbfo::core {

// CharacterStore in a SQLite database file, created if missing. Lives in its
// own library (swbfo_sqlite_store) so core/ itself doesn't depend on SQLite; a
// Postgres store would sit beside it. Not thread-safe: one per thread.
class SqliteCharacterStore : public CharacterStore, public StructureStore {
public:
    explicit SqliteCharacterStore(const std::filesystem::path& path);
    ~SqliteCharacterStore() override;
    SqliteCharacterStore(const SqliteCharacterStore&) = delete;
    SqliteCharacterStore& operator=(const SqliteCharacterStore&) = delete;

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
    std::string get_extra(PersistentId owner_id, const std::string& key) override;
    void set_extra(PersistentId owner_id, const std::string& key, const std::string& value) override;
    bool update_item_colors(PersistentId item_id, const std::string& color_json) override;
    bool update_item_def(PersistentId item_id, const std::string& def_id) override;
    SocialLists load_social(PersistentId owner_id) override;
    void save_social(PersistentId owner_id, const SocialLists& lists) override;
    std::string character_name(const std::string& name) override;
    std::vector<MaterialStack> list_materials(PersistentId owner_id) override;
    void save_materials(PersistentId owner_id, std::span<const MaterialStack> materials) override;
    std::vector<RecipePreset> list_presets(PersistentId owner_id) override;
    void save_preset(PersistentId owner_id, const RecipePreset& preset) override;
    bool delete_preset(PersistentId owner_id, const std::string& name) override;
    std::map<std::string, int64_t> list_reputation(PersistentId owner_id) override;
    void save_reputation(PersistentId owner_id, const std::map<std::string, int64_t>& reputation) override;
    int64_t record_match(const MatchTelemetry& match) override;       // Stage 11
    std::vector<MatchTelemetry> list_matches(size_t limit) override;  // Stage 11
    void add_xp_ledger(std::span<const XpLedgerEntry> rows) override;
    std::vector<XpLedgerEntry> list_xp_ledger(PersistentId character) override;
    int64_t record_bug(const BugReport& report) override;
    std::vector<BugReport> list_bugs(size_t limit) override;
    int64_t clear_bugs() override;
    int64_t record_player_report(const PlayerReport& report) override;
    std::vector<PlayerReport> list_player_reports(size_t limit) override;
    int64_t clear_player_reports() override;
    int64_t count_player_reports_by(uint64_t account, int64_t since) override;

    // Player structures (docs/HOUSING.md), in the same database.
    StructureStore* structures() override { return this; }
    std::vector<ResourceDef> list_resource_spawns() override;
    void add_resource_spawn(const ResourceDef& def) override;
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
    // A city's candidates, votes, militia and bans (H8d): its city_people rows.
    void load_city_people(City& city);
    void save_city_people(const City& city);

    // The schema version this build writes (PRAGMA user_version).
    // 11: profession experience times 8, for the 8x curve (2026-11-28):
    // everyone keeps the levels they had.
    static constexpr int schema_version = 12;

private:
    void close();
    void exec(const char* sql);
    // Stacks kept under a resource spawn's id go under its class's (merged):
    // vaults, hoppers and recipe presets. Nothing to do once done.
    void stack_materials_by_class();
    std::vector<StructureRecord> list_where(const char* where, const std::string& text, int64_t number);
    void save_permissions(const StructureRecord& record);
    std::optional<CharacterRecord> find_one(sqlite3_stmt* statement);
    static CharacterRecord read_row(sqlite3_stmt* statement);

    sqlite3* db_ = nullptr;
    sqlite3_stmt* find_ = nullptr;
    sqlite3_stmt* find_by_name_ = nullptr;
    sqlite3_stmt* list_all_ = nullptr;
    sqlite3_stmt* insert_ = nullptr;
    sqlite3_stmt* update_ = nullptr;
    sqlite3_stmt* delete_ = nullptr;
    sqlite3_stmt* list_items_ = nullptr;
    sqlite3_stmt* grant_item_ = nullptr;
    sqlite3_stmt* remove_item_ = nullptr;
    sqlite3_stmt* update_item_quantity_ = nullptr;
    sqlite3_stmt* remove_items_by_owner_ = nullptr;
    sqlite3_stmt* list_loadouts_ = nullptr;
    sqlite3_stmt* save_loadout_ = nullptr;
    sqlite3_stmt* remove_loadouts_by_owner_ = nullptr;
    sqlite3_stmt* update_economy_ = nullptr;
    sqlite3_stmt* list_quests_ = nullptr;
    sqlite3_stmt* insert_quest_ = nullptr;
    sqlite3_stmt* remove_quests_by_owner_ = nullptr;
    sqlite3_stmt* list_professions_ = nullptr;
    sqlite3_stmt* insert_profession_ = nullptr;
    sqlite3_stmt* remove_professions_by_owner_ = nullptr;
    sqlite3_stmt* list_materials_ = nullptr;
    sqlite3_stmt* insert_material_ = nullptr;
    sqlite3_stmt* remove_materials_by_owner_ = nullptr;
    sqlite3_stmt* list_presets_ = nullptr;
    sqlite3_stmt* save_preset_ = nullptr;
    sqlite3_stmt* delete_preset_ = nullptr;
    sqlite3_stmt* remove_presets_by_owner_ = nullptr;
    sqlite3_stmt* list_reputation_ = nullptr;
    sqlite3_stmt* insert_reputation_ = nullptr;
    sqlite3_stmt* remove_reputation_by_owner_ = nullptr;
};

} // namespace swbfo::core
