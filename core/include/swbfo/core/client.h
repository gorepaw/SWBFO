#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "swbfo/core/world.h"
#include "swbfo/core/bot_seat.h"
#include "swbfo/core/structures.h"
#include "swbfo/core/hub_edit.h"
#include "swbfo/core/combat.h"
#include "swbfo/core/conquest.h"
#include "swbfo/core/movement.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/persistence.h"
#include "swbfo/core/ships.h"
#include "swbfo/core/city_ships.h"

namespace swbfo::core {

struct ClientConfig {
    net::Endpoint server;
    std::string name = "player";
    // Seconds other players are shown in the past: four and a half
    // snapshots at 30 a second, so two lost or late in a row still leave one
    // either side of the moment shown (at 0.1 s, three: a second one lost
    // and everyone ran on straight, then was pulled back).
    double interpolation_delay = 0.15;
    double hello_interval = 0.25;
    // Seconds without packets before giving up (of updates: see
    // GameClient::update). 15, as a battle server gives its clients (5 until
    // bug report 332: the server's loop held up 8.6 s as a city battle
    // ended, and every client there gave up and went back to the menu).
    double timeout = 15;
    double smoothing = 10;             // 1/s: how fast a correction's visible jump fades
    Loadout loadout;                   // outside a match; must match the server's
    CharacterStats base_stats;         // before gear; must match the server's
    std::optional<Battlefield> battlefield;  // in a match: the server's, for its loadouts
    double spawn_request_interval = 0.25;
    uint64_t ticket = 0;               // from a hub, for the match it sent us to
    std::string join_token;            // from the accounts API, for a server that wants one (auth.h)
    // The character's look (net::Hello), for a server that hasn't seen it yet.
    std::string species, gender, appearance;
    bool gm = false;                   // made as a Game Master (net::Hello; an admin account's only)
    bool fresh = false;                // just made in the creator (net::Hello); dropped once welcomed
    int team = -1;                     // asked for: -1 any; natives_team, a battlefield's natives (bots)
    // A stock bot's: how often it takes each of its loadouts (bot_roster.h,
    // a [loadout]'s Weight); none: spawn_loadout_weights' own rule.
    std::vector<double> loadout_weights;
    // Outside a match: the world's vehicle classes (the server's, in its order).
    std::vector<VehicleClass> world_vehicles;
    // Player structures' types (the server's structures.ini and export), to
    // put the structures it sends into the world; none: they aren't.
    std::shared_ptr<const StructureBook> structures;
    // Battlefield files by id (ClientSession's finder): a city battle's
    // capital ships come out of space battlefields (docs/CITY_BATTLES.md,
    // Part 6); none: they aren't lifted (not drawn or solid here).
    std::function<std::optional<Battlefield>(const std::string& id)> find_battlefield;
    // A hub's bots, in the server's own world (the ships' collision in it
    // already): its ships, lifted; the world is left alone.
    std::shared_ptr<const std::vector<CityShip>> city_ships;
    // Every planet's towns by its bake's stem (load_galaxy_town_areas, from
    // the server's own hub files), and the planet we're on (its stem;
    // ClientSession keeps it): vehicles aren't solid to us on foot in one,
    // as the server has it (vehicles_block_at). None: solid in every town
    // but the players' cities (a hub not in the galaxy file).
    std::shared_ptr<const std::map<std::string, std::vector<GroundCircle>>> town_areas;
    std::string planet;
};

// Game client. Predicts its own character by running each input locally as
// soon as it's made, and reconciles when a snapshot arrives: it takes the
// server's state for the newest input the server has simulated and replays
// the inputs the server hasn't seen yet. Other characters are shown slightly
// in the past, interpolated between snapshots.
//
// In a match the character starts out waiting: request_spawn() picks a class
// and a command post, and the server spawns it there when it can.
class GameClient {
public:
    // transferring: the server sent us elsewhere (see transfer(); ClientSession follows it).
    enum class Status { connecting, connected, refused, timed_out, disconnected, transferring };

    // Another character as the newest snapshots describe it, its state
    // interpolated.
    using Remote = net::EntityState;

    struct Stats {
        uint32_t ticks = 0;          // inputs made
        uint32_t snapshots = 0;
        uint32_t corrections = 0;    // snapshots whose state differed from the prediction
        double max_correction = 0;   // meters
        double rtt = 0;              // seconds, smoothed
    };

    GameClient(net::Link& link, const World& world, ClientConfig config);
    ~GameClient();
    GameClient(const GameClient&) = delete;
    GameClient& operator=(const GameClient&) = delete;

    // Input for the next ticks: axes -1..1, yaw and pitch in radians, the
    // weapon slot wanted (see MoveInput).
    struct Controls {
        double forward = 0;
        double right = 0;
        double yaw = 0;
        double pitch = 0;
        bool sprint = false;
        bool jump = false;
        bool fire = false;
        bool reload = false;
        bool secondary = false;  // throw a grenade
        bool crouch = false;     // crouch, stand, or roll on the move (see MoveInput::crouch)
        bool use = false;        // get into the vehicle at hand, or out of the one driven (a press)
        bool block = false;      // melee block / timed parry
        bool aim = false;        // aimed down the sights (zoomed in)
        bool stowed = false;     // weapon put away (see MoveInput::stowed)
        int scanner = 0;         // the resource scanner in hand: 0 away, else 1 + its mode (MoveInput::scanner)
        int weapon = 0;
    };
    void set_input(const Controls& controls);
    // Receives packets, runs due ticks and sends inputs. `now` is in seconds.
    void update(double now);
    void disconnect();
    // A bot in the server's own process sits down (BotSeat; once connected):
    // from then on update() takes the server's snapshots from the seat, and
    // set_input() leaves its controls there for the server's next tick. No
    // inputs are sent and nothing is predicted: its character is where the
    // server last had it (predicted() and presented() say that).
    void sit(std::shared_ptr<BotSeat> seat);
    bool seated() const { return seat_ != nullptr; }

    Status status() const { return status_; }
    const ClientConfig& config() const { return config_; }
    // True once the server has placed the character.
    bool spawned() const { return spawned_; }
    uint32_t entity_id() const { return entity_; }
    // The saved character this client plays (0 if the server doesn't save).
    PersistentId character_id() const { return character_; }
    // Why the server refused the connection, if it did.
    const std::string& refusal() const { return refusal_; }
    double tick_rate() const { return tick_rate_; }
    // The newest predicted state.
    const MoveState& predicted() const { return current_; }
    // What to draw: interpolated between the last two ticks, with any
    // correction eased in.
    MoveState presented() const;
    std::vector<Remote> remotes() const;
    // A space battle's starfighter pilot: the enemy ship its guns hold for
    // the aim assist (aim_assist.h; 0: none), as of the last tick.
    uint32_t assist_target() const { return assist_; }
    // The player's Aim Assist option (on by default, as at Battlefront's
    // Normal difficulty): off, no ship is held and no shot bent.
    void set_aim_assist(bool on) { aim_assist_ = on; }
    // For measuring how others move (swbfo_probe --trace): the newest
    // snapshot's tick, the tick they're drawn at, and each one's newest
    // sample as it came (its tick and state).
    uint32_t latest_tick() const { return latest_tick_; }
    double render_tick() const { return render_tick_; }
    std::vector<std::pair<uint32_t, Remote>> newest_samples() const {
        std::vector<std::pair<uint32_t, Remote>> out;
        for (const auto& [id, samples] : history_) {
            if (!samples.empty()) {
                out.emplace_back(samples.back().tick, samples.back().entity);
                out.back().second.id = id;
            }
        }
        return out;
    }
    const Stats& stats() const { return stats_; }

    // Own character as the newest snapshot describes it (health, life, team,
    // loadout, score); its state is the server's, not the prediction.
    const net::EntityState& self() const { return self_; }
    double health() const { return self_.health; }
    double max_shield() const { return character_stats_.shield_capacity; }
    bool alive() const { return self_.life == Life::alive; }
    // What we carry, and our statistics with it.
    const Loadout& loadout() const;
    const CharacterStats& character_stats() const { return character_stats_; }
    // In a match: asks to spawn with one of our team's loadouts at a command
    // post, until the character spawns. Spawning again after dying needs a
    // new request.
    void request_spawn(int loadout, int post);
    // Alive: asks once to spawn again, at `post`. The server grants it only
    // to a bot on foot aboard a capital ship (Orbital Assault, Bot::update):
    // in its own, a pilot no pad came free for, at once; in the enemy's, a
    // boarder done there, as a death. Anyone else, it ignores.
    void redeploy(int loadout, int post);
    // The match as of the newest snapshot, if there is one.
    const std::optional<MatchState>& match() const { return match_; }
    // The open world's city battle on this planet, if one's on (docs/CITY_BATTLES.md).
    const std::optional<CityBattleState>& city_battle() const { return city_battle_; }
    // Its capital ships (Part 6), lifted as the server lifts them: solid in
    // our world while it's on, their hangars' pads in hangar_plan().
    std::span<const CityShip> city_ships() const { return city_ships_; }
    // Their parts as the server last sent them (C9: systems, shields, a
    // ship lost), or null with none lifted.
    const CityFleet* city_fleet() const { return city_fleet_ ? &*city_fleet_ : nullptr; }
    // The next one on this planet (bug report 24), its starts_in counted
    // down to now; none if none's coming.
    std::optional<NextCityBattle> next_city_battle() const;

    // A hub's war terminals and the sides its battles are between.
    const std::vector<net::Recruiter>& recruiters() const { return recruiters_; }
    const std::vector<net::Quartermaster>& quartermasters() const { return quartermasters_; }
    const std::vector<net::Vendor>& vendors() const { return vendors_; }
    const std::vector<net::TargetState>& targets() const { return targets_; }
    // A match's vehicles as of the newest snapshot (ours where we drove it
    // then; predicted() says where it is now).
    const std::vector<net::VehicleState>& vehicles() const { return vehicles_; }
    // The match's vehicle classes (the battlefield's).
    std::span<const VehicleClass> vehicle_classes() const;
    const std::vector<net::CorpseLootState>& corpses() const { return corpses_; }
    const std::vector<std::string>& factions() const { return factions_; }
    const std::map<std::string, int64_t>& reputation() const { return reputation_; }
    // How the server's people look (an entity's look - 1 indexes these).
    const std::vector<std::string>& looks() const { return looks_; }
    // Queue for a battle on a side (0..3) while at a war terminal, or
    // leave the queue (-1). Repeated until the server's status shows it.
    // `mode`: the core::GameMode wanted (Stage 11; net::QueueRequest::any_mode
    // for any); Space Assault queues for a space battle.
    // `battlefield`: an admin's pick of where the next battle is fought (a
    // net::BattleChoice id from battles()); empty: the hub's choice.
    void queue(int team, uint8_t mode = 0, const std::string& battlefield = {});
    // A hub's battlefields, if this is an admin's client (Welcome::battles).
    const std::vector<net::BattleChoice>& battles() const { return battles_; }
    // Authoritative inventory & loadouts synced from the server.
    uint32_t inventory_rev() const { return inventory_rev_; }
    const std::vector<ItemInstance>& items() const { return items_; }
    const std::vector<CharacterLoadout>& char_loadouts() const { return char_loadouts_; }
    const std::vector<Loadout>& custom_loadouts() const { return custom_loadouts_; }
    void save_loadout(const CharacterLoadout& loadout);
    // Loadout `from`'s every slot into loadout `to`, which keeps its name
    // (ServiceRequest::copy_loadout; the server checks it and syncs).
    void copy_loadout(int from, int to);
    // Ships (docs/SHIPS.md): the saved ship loadouts; save one (in a hub);
    // summon one onto the pad you stand on (a space battle's; a bot's flat
    // ship: summon_stock_base + role); a space battle's hangars, as the
    // server plans them, or the open world's landing pads (its starports',
    // docs/CITY_BATTLES.md, Part 3).
    const std::vector<ShipLoadout>& ship_loadouts() const { return ship_loadouts_; }
    void save_ship_loadout(const ShipLoadout& loadout);
    void summon_ship(int64_t which);
    const HangarPlan* hangar_plan();
    // The summoned ships' derived classes, as last applied ({index, base, mods}).
    const std::vector<net::Snapshot::ShipClass>& ship_classes() const { return ship_classes_; }
    void switch_loadout(int slot);
    void buy_item(const std::string& def_id, bool use_faction_points = true);
    void destroy_item(uint64_t item_id);
    void take_loot(uint32_t corpse_entity, int slot = -1);
    void sell_item(uint64_t item_id);
    void sell_all_junk();
    void use_item(uint64_t item_id);
    // Types a line into the server's chat (plain, or a command: /say,
    // /whisper...); `target` the entity aimed at (an emote's, typed without a name).
    void send_chat(const std::string& text, uint32_t target = 0);
    // A space battle's Lock Target key, or Auto Target (net::TargetRequest).
    void send_target_request(net::TargetRequest::Action action, uint32_t vehicle = 0);
    // Sends a bug report (net::BugReportSend): each part cut to 2048 bytes;
    // false when not connected (nothing sent). The server answers with a notice.
    // A screenshot (a JPEG, at most max_bug_shot bytes; bug report 40) goes
    // after it in parts, each sent once the last is acknowledged.
    bool send_bug_report(const std::string& text, const std::string& context, std::vector<uint8_t> shot = {});
    // F11: a screenshot for the website (net::SiteShotSend; a WebP of at most
    // max_site_shot bytes), sent in parts as a bug report's is, in its place
    // (bug_shot_upload follows it); `context` cut to 2048 bytes. False when not
    // connected, or empty or too big (nothing sent). Only an admin's is kept.
    bool send_site_shot(std::vector<uint8_t> shot, const std::string& context);
    // Reports a player (net::PlayerReportSend; `reason` a net::ReportReason): the name cut to
    // 32 bytes, the details to net::max_report_chars characters; false when not connected or
    // no name. The server answers with a notice ("Report sent..." or "Report not sent: why").
    bool send_player_report(const std::string& target, int reason, const std::string& text);
    // The screenshot's upload: what's acknowledged of how much, and how it ended.
    struct BugShotUpload {
        uint32_t token = 0;
        uint32_t size = 0;
        uint32_t acked = 0;
        bool done = false;
        bool failed = false;
    };
    BugShotUpload bug_shot_upload() const {
        return {bug_shot_.token, uint32_t(bug_shot_.bytes.size()), bug_shot_.acked, bug_shot_.done, bug_shot_.failed};
    }
    // Quests: the hub's quest people and mission terminals, our journal and
    // what was last offered (QuestSync), and asking to talk to one of them
    // (by entity), use a terminal (by index), or accept or abandon a quest.
    const std::vector<net::QuestNpc>& quest_npcs() const { return quest_npcs_; }
    const std::vector<net::MissionTerminal>& mission_terminals() const { return mission_terminals_; }
    // A new number whenever vendors(), quest_npcs() or mission_terminals()
    // change (never the same twice, across clients; 0 before any came): what's
    // built from them is good while it's the same (bug report 99).
    uint64_t places_version() const { return places_version_; }
    const net::QuestSync& quests() const { return quests_; }
    // Seconds since the journal last came (QuestInfo::time_left counts down from then).
    double quests_age() const;
    // Our experience in each profession (ProfessionSync).
    const net::ProfessionSync& professions() const { return professions_; }
    // Our character's career: battles, kills, medals (CareerSync; awards.h Career).
    const net::CareerSync& career() const { return career_; }
    // The player structures standing (StructureSync), in the world as the
    // server has them; and the area whose ground they changed since the last
    // call, if any (for whoever draws the terrain).
    const net::StructureSync& structures() const { return structures_; }
    std::optional<Heightfield::Area> take_structure_changes();
    // Seconds since the structures last came (StructureEntry::ready_in counts down from then).
    double structures_age() const;
    // Puts up the structure an owned deed names (or, check_only, asks
    // whether it could stand there): StructurePlaceRequest. Returns its
    // serial (0: not connected). take_place_reply gives the newest
    // request's answer once, when it comes.
    uint16_t place_structure(uint64_t item_id, Vec3 at, int quarter, bool check_only);
    // Any StructurePlaceRequest (docs/HOUSING.md, Placement overhaul: a
    // structure moved, a Game Master's built, at any yaw); its serial is set
    // here and returned, as place_structure's.
    uint16_t send_placement(net::StructurePlaceRequest request);
    std::optional<net::StructurePlaceReply> take_place_reply();
    // The placement editor (docs/HUB_EDITOR.md): a HubEditRequest (its
    // serial set here and returned; 0: not connected), and the newest one's
    // answer, once. A HubPlaceMoved moves the place in our lists.
    uint16_t send_hub_edit(net::HubEditRequest request);
    std::optional<net::HubEditReply> take_hub_edit_reply();
    // A structure's terminal (StructureRequest: an action of its, `text` a
    // name, `amount` credits); false if not connected. take_structure_reply
    // gives the newest StructureReply once.
    // (`note`: a Senate appeal's argument, docs/HOUSING.md H11.)
    bool structure_request(uint64_t structure, uint8_t action, const std::string& text = {}, int64_t amount = 0,
                           const std::string& note = {});
    std::optional<net::StructureReply> take_structure_reply();
    // Decor (docs/HOUSING.md, Part 2): each structure near us's placed
    // pieces (DecorSync, asked for as we come within decor_range and as
    // its StructureEntry::decor_rev moves), and a count that goes up as any
    // changes (for whoever draws them).
    static constexpr double decor_range = 100.0;
    const std::map<uint64_t, net::DecorSync>& decor() const { return decor_; }
    uint32_t decor_version() const { return decor_version_; }
    // Decorating (DecorEdit: its serial filled in, and returned; 0 if not
    // connected). take_decor_reply gives the newest edit's answer once.
    uint16_t decor_edit(net::DecorEdit edit);
    std::optional<net::DecorReply> take_decor_reply();
    // A storage container (ContainerRequest), likewise.
    uint16_t container_request(uint64_t structure, uint64_t piece, uint8_t action, uint64_t item = 0);
    std::optional<net::ContainerSync> take_container_sync();
    // A vendor (VendorRequest, H9), likewise.
    uint16_t vendor_request(net::VendorRequest request);
    std::optional<net::VendorSync> take_vendor_sync();
    // A City Quest Terminal (CityQuestRequest, H12), likewise.
    uint16_t city_quest_request(net::CityQuestRequest request);
    std::optional<net::CityQuestSync> take_city_quest_sync();
    // Stage 12: our kit, effects, datapad and bazaar page
    // (SpecialistSync), what specialists have put in the field (each
    // snapshot's), and asking to do something with them.
    const net::SpecialistSync& specialist() const { return specialist_; }
    const net::FieldState& field() const { return field_; }
    void specialist_request(const net::SpecialistRequest& request);
    const std::vector<net::Workbench>& workbenches() const { return workbenches_; }
    const net::CraftingSync& crafting() const { return crafting_; }
    // `resource_id`: the one pinned on the Multi-Scanner; empty: the best here.
    void gather_extract(ResourceCategory category, const std::string& resource_id = {});
    // Resources (docs/HOUSING.md, Part 3): what's extracted on this planet
    // now, as the server last said (asked for every 10 s), and every
    // resource it's told us of (those our vault and presets name, asked for
    // as they turn up; also put in ResourceRegistry::shared, for crafting's
    // lookups); a count that goes up as either changes.
    const std::vector<ResourceDef>& planet_resources() const { return planet_resources_; }
    const ResourceDef* resource(std::string_view id) const;
    const std::map<std::string, ResourceDef, std::less<>>& known_resources() const { return resources_; }
    uint32_t resources_version() const { return resources_version_; }
    // Service points (a trainer, the bank, a clinic, a cloning terminal) and the bank (InventorySync).
    void service(uint8_t action, const std::string& id, int64_t amount, uint64_t item_id);
    int64_t bank_credits() const { return bank_credits_; }
    const std::vector<ItemInstance>& bank_items() const { return bank_items_; }
    // The last Lugjack spin the server rolled (ServiceRequest::slot_spin).
    const net::SlotSpin& slot_spin() const { return slot_spin_; }
    // The last Jubilee Wheel spin (ServiceRequest::roulette_spin).
    const net::RouletteSpin& roulette_spin() const { return roulette_spin_; }
    // The rescue beacon's starport (its planet and name) and the starport
    // we stand in ("" none: Bind Here is greyed out), from InventorySync.
    const std::string& beacon_planet() const { return beacon_planet_; }
    const std::string& beacon_starport() const { return beacon_starport_; }
    const std::string& beacon_here() const { return beacon_here_; }
    // Bind the rescue beacon to the starport we stand in (the server checks).
    void bind_beacon() { service(net::ServiceRequest::beacon_bind, {}, 0, 0); }
    // The Sabacc table you sit at and your match there (SabaccSync).
    const net::SabaccSync& sabacc() const { return sabacc_; }
    // The arcade cabinets (ArcadeSync): your play there and the high scores.
    // Each step of it you play is told to the server with arcade_step (the
    // game's number, and the next step in turn: core's arcade_step makes
    // one); what the server has made of them comes in arcade_progress.
    const net::ArcadeSync& arcade() const { return arcade_; }
    const net::ArcadeProgress& arcade_progress() const { return arcade_progress_; }
    void arcade_step(uint32_t game, uint16_t step);
    // Our group, an invite waiting and the loot rolls we're in (GroupSync),
    // and seconds since it came (LootRollState::seconds_left counts down
    // from then). Answering an invite, leaving, rolling (GroupRequest).
    const net::GroupSync& group() const { return group_; }
    double group_age() const;
    void group_request(net::GroupRequest::Action action, uint32_t roll = 0,
                       net::GroupRequest::Choice choice = net::GroupRequest::none);
    // Our friends (online, where, those on the map and where) and whom we
    // ignore (SocialSync, docs/SOCIAL.md); changed with the chat's /friend
    // and /ignore commands.
    const net::SocialSync& social() const { return social_; }
    void harvest_corpse(uint32_t corpse_entity);
    void salvage_item(uint64_t item_id);
    // The Salvage tab's "Salvage All Junk" (admin request 269): one request,
    // the server checking each (net::GatherRequest::salvage_junk).
    void salvage_junk(std::vector<uint64_t> item_ids);
    // `mark`: the Mk to make (-1: the highest the crafter may).
    void craft_item(const std::string& schematic_id, std::vector<std::string> resource_ids,
                    std::vector<uint64_t> enhancement_item_ids, int exp_quality_pct, int batch_count, int mark = -1);
    // Dyes an owned piece ("index_color_1=5&..."; "" takes the dye out).
    void dye_item(uint64_t item_id, const std::string& dye);
    // Fits an augment carried into a carried item's socket (0..2; docs/AUGMENTS.md).
    void fit_augment(uint64_t item_id, uint64_t augment_id, int socket);
    // (`mark`: its Mk, -1 for the highest the crafter may make.)
    void save_recipe_preset(const std::string& name, const std::string& schematic_id,
                            std::vector<std::string> resource_ids, std::vector<std::string> enhancement_defs,
                            int exp_quality_pct, int mark = -1);
    void delete_recipe_preset(const std::string& name);
    void talk_to(uint32_t npc_entity);
    // Uses one of a quest's objects (net::QuestObject::index).
    void use_quest_object(const std::string& quest_id, int index);
    // Uses quest `quest_id`'s item (an apply step) on the person, creature or bandit `entity`.
    void apply_quest_item(const std::string& quest_id, uint32_t entity);
    // Chooses a quest's reward (net::QuestInfo::choices index).
    void choose_reward(const std::string& quest_id, int index);
    // Skips a quest's battle step (net::QuestInfo::can_skip).
    void skip_quest_step(const std::string& quest_id);
    // A screen opened (the world map, the datapad, ...): for quests' open steps.
    void report_screen_opened(const std::string& screen);
    // The comm messages heard since the last call, oldest first (each once).
    std::vector<net::QuestComm> take_comms();
    void use_mission_terminal(int index);
    // A player city's mission terminal: a piece of decor in a structure.
    void use_city_mission_terminal(uint64_t structure, uint64_t piece);
    void accept_quest(const std::string& id);
    void abandon_quest(const std::string& id);
    // What the server says about us: queue, notices.
    const net::PlayerStatus& player_status() const { return player_status_; }
    // Where the server sent us (status transferring).
    const std::optional<net::Transfer>& transfer() const { return transfer_; }
    // Other characters' bolts in flight, moved on from the newest snapshot.
    // (Own bolts come from take_shots(), the moment they're fired.)
    std::vector<net::BoltState> bolts(double now) const;
    // The same, where the newest snapshot had them (a beam's start).
    const std::vector<net::BoltState>& sent_bolts() const { return bolts_; }
    // Shots this client fired since the last call, predicted: draw them now.
    std::vector<Shot> take_shots();
    // Hits and kills since the last call.
    std::vector<net::CombatEvent> take_events();
    // Our character's last death, as its kill event told it (whether anyone
    // takes the events or not): who killed it (0: no one), whether they were
    // driving or gunning a vehicle then, and how many deaths that's been.
    struct LastDeath {
        uint32_t killer = 0;
        bool by_vehicle = false;
        uint32_t count = 0;
    };
    const LastDeath& last_death() const { return last_death_; }
    // Explosions since the last call.
    std::vector<net::Explosion> take_explosions();
    // Bolt impacts since the last call (for sparks and scorch marks).
    std::vector<net::Impact> take_impacts();
    // The chat's lines that arrived since the last call, oldest first.
    std::vector<ChatLine> take_chat();
    // Dropped health, ammo, dual and energy canisters from the newest snapshot.
    const std::vector<net::PickupState>& pickups() const { return pickups_; }

private:
    struct Pending {
        MoveInput input;
        MoveState result;  // predicted state after this input
        double sent = 0;
    };
    struct Sample {
        uint32_t tick = 0;
        net::EntityState entity;
    };

    void receive(double now);
    void handle(const net::Datagram& datagram, double now);
    // A snapshot, off the network or out of the seat: the world as of it.
    void take_snapshot(const net::Snapshot& shot, double now);
    // The aim assist (aim_assist.h): the ship our starfighter's guns hold,
    // where it's drawn; and a shot of ours sent to meet it.
    uint32_t held_by_guns(const MoveInput& input) const;
    void assist(Shot& shot) const;
    std::optional<Vec3> drawn_position(uint32_t entity) const;
    void reconcile(uint32_t last_input, const net::EntityState& server, double now);
    // Whether vehicles are solid to us on foot at `at`, as the server has it
    // (GameServer::vehicles_block): never to a bot (our EntityState's bot),
    // else vehicles_block_at with our planet's towns, the players' cities
    // (StructureSync) and the city battle's area (not ended).
    bool vehicles_block(Vec3 at) const;
    // The vehicles in our snapshot solid to us on foot at `at`
    // (add_vehicle_blockers), as the server's (GameServer::vehicle_blockers),
    // into `out`: none where vehicles_block says they aren't.
    void vehicle_blockers(Vec3 at, std::vector<MoveBlocker>& out) const;
    void tick(double now);
    void advance_clocks(double now);

    net::Link& link_;
    const World& world_;
    ClientConfig config_;
    std::shared_ptr<BotSeat> seat_;  // a bot's, in the server's process (sit)
    Status status_ = Status::connecting;
    bool spawned_ = false;
    uint32_t entity_ = 0;
    LastDeath last_death_;
    PersistentId character_ = 0;
    std::string refusal_;
    double tick_rate_ = 30;
    MoveInput next_input_;
    uint32_t sequence_ = 0;
    std::deque<Pending> pending_;
    MoveState previous_;
    MoveState current_;
    Vec3 correction_;  // eased toward zero
    double next_tick_time_ = 0;
    double last_update_ = -1;
    double last_hello_ = -1e9;
    double last_heard_ = 0;
    // The last update's time: a longer gap than unheard_gap between updates
    // isn't counted as the server's silence (update).
    double last_listened_ = 0;
    static constexpr double unheard_gap = 0.5;
    bool started_ = false;
    // Other characters
    uint32_t latest_tick_ = 0;
    // Packed snapshots: the encoded snapshots received lately (baselines the
    // server may pack against), and the newest of them, acknowledged in inputs.
    std::deque<std::pair<uint32_t, std::vector<uint8_t>>> received_snapshots_;
    uint32_t snapshot_ack_ = 0;
    double latest_tick_time_ = 0;
    double render_tick_ = 0;
    std::map<uint32_t, std::deque<Sample>> history_;
    uint32_t assist_ = 0;
    bool aim_assist_ = true;
    // Each entity's rarely changing strings, as last sent in full (Stage 13:
    // snapshots carry them only now and then).
    std::map<uint32_t, net::EntityState> static_cache_;
    // Fills an entity's strings in from the cache (or caches them when it
    // brought them). False: they were never sent, so it can't be drawn yet.
    bool fill_static(net::EntityState& entity);
    Stats stats_;
    // Combat and the match
    net::EntityState self_;
    CharacterStats character_stats_;  // of loadout()
    std::optional<MatchState> match_;
    std::optional<CityBattleState> city_battle_;
    const std::vector<GroundCircle>* towns_ = nullptr;  // our planet's (ClientConfig::town_areas); none in a match
    std::vector<CityShipPlacement> city_ship_placements_;  // the ships lifted (city_ships_), as the snapshot had them
    std::vector<CityShip> city_ships_;                     // (their collision in world_ too: kept for a ship gone, bug report 88)
    std::optional<CityFleet> city_fleet_;                  // their parts (C9)
    void set_city_fleet(const net::Snapshot& snapshot);
    std::map<std::string, Battlefield> city_ship_fields_;  // space battlefields, loaded once
    void set_city_ships(const std::vector<CityShipPlacement>& placed);
    // A knocked-out side's ship gone (bug report 88), off the battle's state.
    void sink_city_ships();
    // The player cities' landing pads standing (StructureSync), as the
    // server's refresh_structure_pads has them, after the starports'.
    void refresh_structure_pads();
    std::optional<NextCityBattle> next_city_;            // as last sent
    std::chrono::steady_clock::time_point next_city_at_;  // when
    std::optional<net::SpawnRequest> spawn_request_;
    double last_spawn_request_ = -1e9;
    // Hubs
    std::vector<net::Recruiter> recruiters_;
    std::vector<net::Quartermaster> quartermasters_;
    std::vector<net::Vendor> vendors_;       // the towns' (Welcome's), then cities' (StructureSync's services)
    std::vector<net::Vendor> town_vendors_;
    int64_t bank_credits_ = 0;
    std::vector<ItemInstance> bank_items_;
    net::SlotSpin slot_spin_;
    net::RouletteSpin roulette_spin_;
    std::string beacon_planet_, beacon_starport_, beacon_here_;
    net::SabaccSync sabacc_;
    net::ArcadeSync arcade_;
    net::ArcadeProgress arcade_progress_;
    std::deque<uint16_t> arcade_steps_;  // not known to be played by the server, from arcade_progress_.steps on
    double arcade_sent_ = -1;            // when they last went (update's clock)
    void send_arcade_steps(double now);
    net::GroupSync group_;
    std::chrono::steady_clock::time_point group_at_ = std::chrono::steady_clock::now();
    net::SocialSync social_;
    std::vector<net::QuestNpc> quest_npcs_;
    std::vector<net::MissionTerminal> mission_terminals_;
    std::vector<net::Workbench> workbenches_;
    net::QuestSync quests_;
    std::chrono::steady_clock::time_point quests_at_ = std::chrono::steady_clock::now();
    uint32_t last_comm_ = 0;  // the newest comm heard (QuestComm::id, this connection's)
    std::vector<net::QuestComm> new_comms_;
    net::ProfessionSync professions_;
    net::CareerSync career_;
    net::StructureSync structures_;
    std::chrono::steady_clock::time_point structures_at_ = std::chrono::steady_clock::now();
    std::optional<Heightfield::Area> structure_changes_;
    std::vector<uint64_t> locked_structures_;  // those StructureSync says are locked to us
    std::vector<net::GateInfo> applied_gates_;  // the gates last put in the world (docs/DUNGEONS.md, E4)
    uint16_t place_serial_ = 0;
    std::optional<net::StructurePlaceReply> place_reply_;
    uint16_t hub_edit_serial_ = 0;
    std::optional<net::HubEditReply> hub_edit_reply_;
    std::optional<net::StructureReply> structure_reply_;
    std::map<uint64_t, net::DecorSync> decor_;
    std::map<uint64_t, double> decor_asked_;  // when we last asked for a structure's (update's clock)
    uint32_t decor_version_ = 0;
    uint16_t decor_serial_ = 0;
    std::optional<net::DecorReply> decor_reply_;
    uint16_t container_serial_ = 0;
    std::optional<net::ContainerSync> container_sync_;
    uint16_t vendor_serial_ = 0;
    std::optional<net::VendorSync> vendor_sync_;
    uint16_t city_quest_serial_ = 0;
    std::optional<net::CityQuestSync> city_quest_sync_;
    // Asks for the decor of structures in range that we haven't, or whose rev moved.
    void request_decor(double now);
    std::vector<ResourceDef> planet_resources_;
    std::map<std::string, ResourceDef, std::less<>> resources_;
    std::map<std::string, double, std::less<>> resource_asked_;  // an unknown id's last ask (update's clock)
    uint32_t resources_rev_ = 0;  // the server's active_rev we hold
    uint32_t resources_version_ = 0;
    uint64_t places_version_ = 0;
    double resources_asked_ = -1e9;
    // Asks for the planet's resources every 10 s, and sooner for ones the
    // vault or presets name that we don't know.
    void request_resources(double now);
    net::SpecialistSync specialist_;
    net::FieldState field_;
    net::CraftingSync crafting_;
    std::vector<net::TargetState> targets_;
    std::vector<net::VehicleState> vehicles_;
    std::vector<net::CorpseLootState> corpses_;
    std::vector<std::string> factions_;
    std::vector<net::BattleChoice> battles_;
    std::map<std::string, int64_t> reputation_;
    std::vector<std::string> looks_;
    net::PlayerStatus player_status_;
    // A loadout change asked for: held still (held_still) from the ask until
    // the server's status shows it over, or, never shown, a grace period on
    // (the server turned it down: dead, the same loadout, a battle).
    bool switch_asked_ = false;
    bool switch_seen_ = false;
    uint32_t switch_asked_at_ = 0;  // the input sequence it was asked at
    int wanted_queue_ = -2;  // -2: no request
    uint8_t wanted_mode_ = 0;
    std::string wanted_battlefield_;
    int queue_attempts_ = 0;  // requests sent: the hub may refuse (no such battle here), so only a few
    double last_queue_request_ = -1e9;
    uint32_t inventory_rev_ = 0;
    std::vector<ItemInstance> items_;
    std::vector<CharacterLoadout> char_loadouts_;
    std::vector<Loadout> custom_loadouts_;
    // Ships (docs/SHIPS.md): the saved ship loadouts, the battle's classes
    // with its ships' derived ones (from the snapshots' list; reserved so
    // they never move), that list as last applied, the hangars' plan.
    std::vector<ShipLoadout> ship_loadouts_;
    std::vector<VehicleClass> match_classes_;
    std::vector<net::Snapshot::ShipClass> ship_classes_;
    std::optional<HangarPlan> hangar_;
    HangarPlan world_hangar_;  // the open world's landing pads, from the Welcome (docs/CITY_BATTLES.md, Part 3)
    // world_hangar_'s first: the Welcome's (town_pads_, the starports'), then
    // the player cities' landing pads (their structures'); then a city
    // battle's ships' (Part 6).
    size_t starport_pads_ = 0;
    size_t town_pads_ = 0;
    std::optional<net::Transfer> transfer_;
    std::vector<net::BoltState> bolts_;  // others', from the newest snapshot
    double bolts_time_ = 0;
    std::vector<Shot> shots_;
    std::vector<net::CombatEvent> events_;
    std::vector<net::Explosion> explosions_;
    std::vector<net::Impact> impacts_;
    std::vector<ChatLine> chat_;
    // A bug report's screenshot going up (send_bug_report).
    struct BugShot {
        uint32_t token = 0;
        std::vector<uint8_t> bytes;
        uint32_t acked = 0;
        double sent_at = -1;     // its last part's (resent after bug_shot_resend s)
        double started_at = -1;  // given up after bug_shot_give_up s
        bool done = false;
        bool failed = false;
    } bug_shot_;
    void send_bug_shot_part(double now);
    uint32_t chat_seen_ = 0;  // the newest chat line's id taken in
    std::vector<net::PickupState> pickups_;
};

// A client that follows the server's transfers, from a hub to a match and
// back. Each server gets a new GameClient: entity ids and everything else
// start over, and generation() counts them. `battlefields` finds a match's
// battlefield by name, for its loadouts, and `worlds` the world it's fought
// in (null, or no `worlds`: the hub's, `world`). Back at the hub, the
// client is in `world` again.
class ClientSession {
public:
    using BattlefieldFinder = std::function<std::optional<Battlefield>(const std::string& name)>;
    using WorldFinder = std::function<std::shared_ptr<const World>(const Battlefield&)>;
    // A planet's world by its bake's name (Stage 13: a transfer to another planet's hub).
    using PlanetFinder = std::function<std::shared_ptr<const World>(const std::string& planet)>;

    ClientSession(net::Link& link, const World& world, ClientConfig config, BattlefieldFinder battlefields,
                  WorldFinder worlds = {}, PlanetFinder planets = {}, std::string home_planet = {});

    // Follows a pending transfer (the new client starts on the next call),
    // or updates the client.
    void update(double now);
    GameClient& client() { return *client_; }
    const GameClient& client() const { return *client_; }
    // The world the client is in now.
    const World& world() const { return battle_world_ ? *battle_world_ : world_; }
    // The planet it's on (its bake's name; empty: the home planet's, or in a battle).
    const std::string& planet() const { return planet_; }
    int generation() const { return generation_; }
    // Why the last transfer couldn't be followed, if it couldn't.
    const std::string& error() const { return error_; }

private:
    net::Link& link_;
    const World& world_;
    ClientConfig config_;
    BattlefieldFinder battlefields_;
    WorldFinder worlds_;
    PlanetFinder planets_;
    std::string home_planet_;
    std::string planet_;  // empty: home
    std::map<std::string, std::shared_ptr<const World>> planet_worlds_;  // loaded once each
    std::shared_ptr<const World> battle_world_;  // outlives client_, which refers to it
    std::unique_ptr<GameClient> client_;
    int generation_ = 0;
    std::string error_;
};

} // namespace swbfo::core
