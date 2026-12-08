// Admin accounts' privileges (docs/GM.md): their characters list on the
// Bazaar without a limit, and as the general store (listed in Galactic
// Supply's name, paid to them in full; bought with the server's credits).
// A Game Master character, made as one by an admin, can't die, buys from NPC
// vendors for nothing whatever its standing, and is marked to everyone. A
// player who isn't an admin gets none of it, whatever they ask for.

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

#include "swbfo/core/auth.h"
#include "swbfo/core/client.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/items.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/persistence.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/server.h"
#include "swbfo/core/specialist.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;

namespace {

std::filesystem::path repo_root() {
    auto p = std::filesystem::current_path();
    while (!p.empty() && !std::filesystem::exists(p / "game" / "items" / "swg_catalog.ini")) {
        auto parent = p.parent_path();
        if (parent == p) break;
        p = parent;
    }
    return p;
}

constexpr const char* hide = "junk_womp_rat_hide";

void test_wire() {
    net::Hello hello{.name = "Mod"};
    hello.gm = true;
    const auto decoded = std::get<net::Hello>(net::decode(net::encode(hello)));
    CHECK(decoded.gm && decoded.name == "Mod");
    CHECK(!std::get<net::Hello>(net::decode(net::encode(net::Hello{.name = "Jan"}))).gm);
}

void request(GameClient& who, uint8_t action, int64_t amount, uint64_t item = 0, std::string text = {}) {
    net::SpecialistRequest r;
    r.action = action;
    r.amount = amount;
    r.item_id = item;
    r.text = std::move(text);
    who.specialist_request(r);
}

size_t held(const GameClient& who, std::string_view def_id) {
    return size_t(std::count_if(who.items().begin(), who.items().end(),
                                [&](const ItemInstance& i) { return i.def_id == def_id; }));
}

// A server without accounts (someone's own machine): everyone is an admin.
void test_admin_and_game_master(const ItemCatalog& catalog, const ProfessionBook& professions,
                                const SpecialistBook& book) {
    Heightfield ground{101, 2.0, -100, -100, std::vector<float>(101 * 101, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    // Boss: an admin's normal character, with hides to sell.
    const CharacterRecord boss_rec = store.create("Boss", {0, 0, 0}, 0);
    for (int i = 0; i < 13; ++i) store.grant_item({0, boss_rec.id, hide, ItemGrade::standard, "", "{}", 1});
    net::LoopbackHub hub;
    const net::Endpoint server_at{1, 1};
    net::LoopbackLink server_link{hub, server_at};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;  // (the Bazaar's requests are a specialist's)
    config.spawn = {0, 0, 0};
    GameServer server{server_link, world, config, &store};
    server.set_vendors({{"Bazaar Terminal", "bazaar", {0, 0, 0}, 6, ""}, {"Gear Vendor", "gear_vendor", {0, 0, 0}, 6, ""}});
    server.set_quartermasters({{"Imperial Quartermaster", "empire", {0, 0, 0}, 6, "", ""}});
    net::LoopbackLink boss_link{hub, {2, 1}};
    GameClient boss{boss_link, world, ClientConfig{.server = server_at, .name = "Boss"}};
    // Mod: made as a Game Master.
    net::LoopbackLink mod_link{hub, {3, 1}};
    ClientConfig mod_config{.server = server_at, .name = "Mod"};
    mod_config.gm = true;
    GameClient mod{mod_link, world, mod_config};
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            boss.update(now);
            mod.update(now);
        }
    };
    run(1.0);
    CHECK(boss.status() == GameClient::Status::connected && mod.status() == GameClient::Status::connected);
    CHECK(boss.player_status().admin && !boss.player_status().gm);
    CHECK(mod.player_status().admin && mod.player_status().gm);
    CHECK(store.get_extra(mod.character_id(), "gm") == "1" && store.get_extra(boss.character_id(), "gm").empty());
    // Everyone sees the Game Master's mark, and only on them.
    const auto marked = [](const GameClient& viewer, uint32_t entity) {
        for (const auto& r : viewer.remotes()) {
            if (r.id == entity) return r.gm;
        }
        return false;
    };
    CHECK(marked(boss, mod.entity_id()) && !marked(mod, boss.entity_id()));

    // No listing limit (a Merchant at 0 has 10 shop slots).
    server.award_credits(boss.entity_id(), 5000);
    server.award_credits(mod.entity_id(), 5000);
    run(0.3);
    CHECK(bazaar_listing_limit(0) == 10);
    std::vector<uint64_t> hides;
    for (const ItemInstance& i : boss.items()) {
        if (i.def_id == hide) hides.push_back(i.id);
    }
    CHECK(hides.size() == 13);
    for (size_t i = 0; i < 12 && i < hides.size(); ++i) {
        request(boss, net::SpecialistRequest::bazaar_list, 100, hides[i]);
        run(0.1);
    }
    run(0.3);
    CHECK(server.bazaar_listings().size() == 12);

    // Listed as the general store: Galactic Supply's to see, never expiring,
    // its sale all Boss's (no fee).
    request(boss, net::SpecialistRequest::bazaar_list, 500, hides.back(), "as_store");
    run(0.5);
    CHECK(server.bazaar_listings().size() == 13);
    if (server.bazaar_listings().size() != 13) return;
    const BazaarListing store_post = server.bazaar_listings().back();
    CHECK(store_post.seller == boss.character_id() && store_post.seller_name == general_store_seller &&
          store_post.shop == general_store_shop && posted_as_store(store_post));
    CHECK(!posted_as_store(server.bazaar_listings().front()));
    const int64_t boss_before = boss.player_status().credits;
    const int64_t mod_before = mod.player_status().credits;
    request(mod, net::SpecialistRequest::bazaar_buy, int64_t(store_post.id));
    run(0.5);
    CHECK(mod.player_status().credits == mod_before - 500);  // (bought as themselves: they pay)
    CHECK(boss.player_status().credits == boss_before + 500);
    CHECK(held(mod, hide) == 1);

    // Bought as the general store: the seller is paid (less their fee), the
    // buyer isn't charged.
    uint64_t mod_hide = 0;
    for (const ItemInstance& i : mod.items()) {
        if (i.def_id == hide) mod_hide = i.id;
    }
    request(mod, net::SpecialistRequest::bazaar_list, 300, mod_hide);
    run(0.5);
    if (server.bazaar_listings().empty()) return;
    const BazaarListing mods = server.bazaar_listings().back();
    CHECK(mods.seller == mod.character_id() && mods.seller_name == "Mod");
    const int64_t boss_mid = boss.player_status().credits;
    const int64_t mod_mid = mod.player_status().credits;
    request(boss, net::SpecialistRequest::bazaar_buy, int64_t(mods.id), 0, "as_store");
    run(0.5);
    CHECK(boss.player_status().credits == boss_mid);
    CHECK(mod.player_status().credits == mod_mid + 300 - bazaar_fee(300, 0));
    CHECK(held(boss, hide) == 1);

    // The general store's own stock: free bought as the store, and to a Game
    // Master; anyone else pays.
    const std::vector<BazaarListing> stocked = general_store_listings(catalog);
    CHECK(!stocked.empty());
    if (!stocked.empty()) {
        const BazaarListing& basic = stocked.front();
        const int64_t b0 = boss.player_status().credits, m0 = mod.player_status().credits;
        const size_t bh = held(boss, basic.item.def_id), mh = held(mod, basic.item.def_id);
        request(boss, net::SpecialistRequest::bazaar_buy, int64_t(basic.id), 0, "as_store");
        request(mod, net::SpecialistRequest::bazaar_buy, int64_t(basic.id));
        run(0.5);
        CHECK(boss.player_status().credits == b0 && held(boss, basic.item.def_id) == bh + 1);
        CHECK(mod.player_status().credits == m0 && held(mod, basic.item.def_id) == mh + 1);
        request(boss, net::SpecialistRequest::bazaar_buy, int64_t(basic.id));
        run(0.5);
        CHECK(boss.player_status().credits == b0 - basic.price);
    }

    // NPC vendors: a Game Master's for nothing, whatever its standing.
    const ItemDef* camp = catalog.find("arch_field_camp");
    CHECK(camp != nullptr && camp->cost_credits > 0 && gear_vendor_sells(*camp));
    const int64_t m1 = mod.player_status().credits, b1 = boss.player_status().credits;
    mod.buy_item("arch_field_camp", false);
    boss.buy_item("arch_field_camp", false);
    run(0.5);
    CHECK(mod.player_status().credits == m1 && held(mod, "arch_field_camp") == 1);
    CHECK(boss.player_status().credits < b1 && held(boss, "arch_field_camp") == 1);
    const ItemDef* ranked = nullptr;
    for (const ItemDef& d : catalog.all()) {
        if (d.faction == "empire" && d.cost_faction_points > 0 && d.required_rank > RepTier::neutral && d.offers.empty() &&
            d.town.empty() && d.kind != ItemKind::junk) {
            ranked = &d;
            break;
        }
    }
    CHECK(ranked != nullptr);
    if (ranked != nullptr) {
        const int64_t fp = mod.player_status().faction_points;
        mod.buy_item(ranked->id, true);
        boss.buy_item(ranked->id, true);
        run(0.5);
        CHECK(held(mod, ranked->id) == 1 && mod.player_status().faction_points == fp);
        CHECK(held(boss, ranked->id) == 0);  // (not Boss: no standing, no points)
    }

    // A Game Master can't die; anyone else can.
    server.npc_melee(0, mod.entity_id(), 1e7, DamageType::explosive);
    server.npc_melee(0, boss.entity_id(), 1e7, DamageType::explosive);
    run(0.2);
    CHECK(server.alive(mod.entity_id()));
    CHECK(!server.alive(boss.entity_id()));

    // Back another day: still a Game Master (its account still an admin's).
    mod.disconnect();
    run(0.3);
    net::LoopbackLink again_link{hub, {4, 1}};
    GameClient again{again_link, world, ClientConfig{.server = server_at, .name = "Mod"}};
    for (const double end = now + 1.0; now < end; now += 1.0 / 30.0) {
        server.update(now);
        again.update(now);
    }
    CHECK(again.status() == GameClient::Status::connected && again.player_status().gm);
}

// A server with accounts: a player who isn't an admin (here one on the
// server's own machine, who needs no token) asks to be a Game Master and to
// act as the store, and is neither.
void test_not_an_admin(const ItemCatalog& catalog, const ProfessionBook& professions, const SpecialistBook& book) {
    Heightfield ground{101, 2.0, -100, -100, std::vector<float>(101 * 101, 0.0f)};
    World world{ground};
    MemoryCharacterStore store;
    net::LoopbackHub hub;
    const net::Endpoint server_at{1, 1};
    net::LoopbackLink server_link{hub, server_at};
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &book;  // (the Bazaar's requests are a specialist's)
    config.spawn = {0, 0, 0};
    config.auth_key = parse_public_key("618bebf2c0c5228bb0935329b71e6c75591e15a8c2e1c10cfd3c9604784966a2");
    config.server_id = "galaxy-1";
    GameServer server{server_link, world, config, &store};
    server.set_vendors({{"Bazaar Terminal", "bazaar", {0, 0, 0}, 6, ""}, {"Gear Vendor", "gear_vendor", {0, 0, 0}, 6, ""}});
    net::LoopbackLink link{hub, {0x7F000001, 9}};
    ClientConfig cc{.server = server_at, .name = "Wannabe"};
    cc.gm = true;
    GameClient guest{link, world, cc};
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            server.update(now);
            guest.update(now);
        }
    };
    run(1.0);
    CHECK(guest.status() == GameClient::Status::connected);
    CHECK(!guest.player_status().admin && !guest.player_status().gm);
    CHECK(store.get_extra(guest.character_id(), "gm").empty());
    server.award_credits(guest.entity_id(), 2000);
    run(0.3);
    const std::vector<BazaarListing> stocked = general_store_listings(catalog);
    if (!stocked.empty()) {
        const int64_t before = guest.player_status().credits;
        request(guest, net::SpecialistRequest::bazaar_buy, int64_t(stocked.front().id), 0, "as_store");
        run(0.5);
        CHECK(guest.player_status().credits == before - stocked.front().price);
    }
    const int64_t before = guest.player_status().credits;
    guest.buy_item("arch_field_camp", false);
    run(0.5);
    CHECK(guest.player_status().credits < before);
    server.npc_melee(0, guest.entity_id(), 1e7, DamageType::explosive);
    run(0.2);
    CHECK(!server.alive(guest.entity_id()));
}

} // namespace

int main() {
    const auto root = repo_root();
    ItemCatalog catalog;
    catalog.load(root / "game" / "items" / "swg_catalog.ini");
    ProfessionBook professions;
    professions.load(root / "game" / "professions" / "professions.ini");
    SpecialistBook book;
    book.load(root / "game" / "professions" / "specialists.ini");
    test_wire();
    test_admin_and_game_master(catalog, professions, book);
    test_not_an_admin(catalog, professions, book);
    return swbfo::test::finish("gm_test");
}
