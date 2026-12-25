// Vendors (docs/HOUSING.md, Part 7, H9): vendor counts and stock by Merchant
// level and grade, the structure items' vendor fields in both stores, the
// wire, and a vendor through a server: put in a house by a Merchant on its
// Vendor list (not by its non-Merchant owner, nor past the Merchant's
// count), stocked, closed until its pool is paid, found through the
// bazaar's search with its place, bought at the vendor (the price to the
// seller), named, its maintenance drawn hourly, saved, and back with its
// owner, stock and pool, when the house's owner picks it up or the house
// packs up.
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "swbfo/core/client.h"
#include "swbfo/core/heightfield.h"
#include "swbfo/core/items.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/persistence.h"
#include "swbfo/core/profession.h"
#include "swbfo/core/server.h"
#include "swbfo/core/specialist.h"
#include "swbfo/core/sqlite_store.h"
#include "swbfo/core/structures.h"
#include "swbfo/core/world.h"
#include "test.h"

using namespace swbfo::core;
using swbfo::test::near;

namespace {

void test_rules() {
    CHECK(vendor_count(0) == 1 && vendor_count(1) == 1 && vendor_count(24) == 1 && vendor_count(25) == 2);
    CHECK(vendor_count(50) == 3 && vendor_count(75) == 4 && vendor_count(100) == 5 && vendor_count(120) == 5);
    CHECK(vendor_capacity(int(ItemGrade::standard)) == vendor_stock);
    CHECK(vendor_capacity(int(ItemGrade::exceptional)) > vendor_stock && vendor_capacity(int(ItemGrade::flawed)) < vendor_stock);
}

void check_store(StructureStore& store) {
    StructureRecord house;
    house.planet = "Tatooine";
    house.type = "house";
    house.placed.owner = 7;
    house.placed.vendors = {"Lyra", "Kell"};
    house = store.create_structure(house);
    store.save_structure(house);
    StructureItem vendor;
    vendor.structure = house.placed.id;
    vendor.item.def_id = "decor_vendor_terminal";
    vendor.owner = 9;
    vendor.pool = 123.5;
    vendor = store.add_structure_item(vendor);
    StructureItem stock;
    stock.structure = house.placed.id;
    stock.container = vendor.id;
    stock.item.def_id = "meal";
    stock.owner = 9;
    stock.price = 4500;
    stock.tier = 5;  // (H12: a quartermaster's, Revered)
    stock = store.add_structure_item(stock);
    std::vector<StructureItem> items = store.list_structure_items(house.placed.id);
    CHECK(items.size() == 2);
    if (items.size() != 2) return;
    CHECK(items[0].owner == 9 && near(items[0].pool, 123.5) && items[0].price == 0);
    CHECK(items[1].container == vendor.id && items[1].owner == 9 && items[1].price == 4500 && items[1].tier == 5);
    vendor.pool = 50;
    store.save_structure_item(vendor);
    CHECK(near(store.list_structure_items(house.placed.id)[0].pool, 50));
    stock.tier = 0;
    store.save_structure_item(stock);
    CHECK(store.list_structure_items(house.placed.id)[1].tier == 0);
    bool found = false;
    for (const StructureRecord& r : store.list_structures("Tatooine")) {
        if (r.placed.id != house.placed.id) continue;
        found = true;
        CHECK((r.placed.vendors == std::vector<std::string>{"Lyra", "Kell"}));
    }
    CHECK(found);
}

void test_store() {
    MemoryCharacterStore memory;
    check_store(*memory.structures());
    const std::filesystem::path db = std::filesystem::temp_directory_path() / "swbfo_vendor_test.db";
    std::filesystem::remove(db);
    {
        SqliteCharacterStore sqlite(db);
        check_store(*sqlite.structures());
    }
    std::filesystem::remove(db);
}

template <class T>
void round_trip(const T& message) {
    const auto bytes = net::encode(message);
    const net::Message back = net::decode(bytes);
    const T* same = std::get_if<T>(&back);
    CHECK(same != nullptr && *same == message);
}

void test_wire() {
    round_trip(net::VendorRequest{3, 42, 9, net::VendorRequest::stock, 1234, 4500, ""});
    round_trip(net::VendorRequest{4, 42, 9, net::VendorRequest::rename, 0, 0, "Lyra's Wares"});
    net::VendorRequest tiered{5, 42, 9, net::VendorRequest::set_tier, 1234, 0, ""};
    tiered.tier = uint8_t(RepTier::revered);  // (H12)
    round_trip(tiered);
    net::VendorSync sync;
    sync.serial = 3;
    sync.structure = 42;
    sync.piece = 9;
    sync.ok = true;
    sync.message = "Meal stocked at 4500 credits.";
    sync.name = "Lyra's Vendor";
    sync.owner = "Lyra";
    sync.mine = true;
    sync.selling = true;
    sync.sales_tax = 5;
    sync.pool = 980;
    sync.upkeep = 4;
    sync.capacity = 25;
    sync.stock.push_back({{5, 0, "meal", ItemGrade::standard, "", "{}", 4, 0}, 4500});
    sync.stock.push_back({{6, 0, "wp_pistol_d18", ItemGrade::exceptional, "Old Faithful", "{\"a\":1}", 1, 3}, 90000});
    round_trip(sync);
    sync.quartermaster = true;  // (H12)
    sync.city = "Dune Sea Haven";
    sync.my_standing = uint8_t(RepTier::friendly);
    sync.stock[1].tier = uint8_t(RepTier::honored);
    round_trip(sync);
    net::SpecialistSync spec;
    BazaarListing l;
    l.id = 6;
    l.seller = 9;
    l.seller_name = "Lyra";
    l.shop = "Lyra's Vendor";
    l.item.id = 6;
    l.item.def_id = "meal";
    l.price = 4500;
    l.vendor = 5;
    l.place = "Lyra's Vendor, Dune Sea Haven, Tatooine";
    l.position = {1, 2, 3};
    l.other_planet = true;
    spec.bazaar.push_back(l);
    const net::Message back = net::decode(net::encode(spec));
    const auto* same = std::get_if<net::SpecialistSync>(&back);
    CHECK(same != nullptr && same->bazaar.size() == 1 && same->bazaar[0].vendor == 5 &&
          same->bazaar[0].place == l.place && near(same->bazaar[0].position.z, 3) && same->bazaar[0].other_planet);
}

Heightfield flat(double height) { return Heightfield(129, 2, 0, 0, std::vector<float>(129 * 129, float(height))); }

void test_vendor() {
    const std::filesystem::path root = ".";
    if (!std::filesystem::exists(root / "game/items/swg_catalog.ini")) return;
    ItemCatalog catalog;
    catalog.load(root / "game/items/swg_catalog.ini");
    const ItemDef* terminal = catalog.find("decor_vendor_terminal");
    CHECK(terminal != nullptr && terminal->kind == ItemKind::decor && terminal->decor_terminal == "vendor");
    if (terminal == nullptr) return;
    ProfessionBook professions;
    professions.load(root / "game/professions/professions.ini");
    SpecialistBook specialists;
    specialists.load(root / "game/professions/specialists.ini");
    StructureType house;
    house.id = "house_generic_small_1";
    house.name = "Small House";
    house.template_name = "t.iff";
    house.exported = true;
    house.building = true;
    house.min_x = -5, house.max_x = 5, house.min_z = -5, house.max_z = 5;
    house.clear_radius = 8;
    house.lots = 2;
    house.build_seconds = 10;
    house.decor_limit = 10;
    StructureType::Room foyer{1, "foyer", {}};
    foyer.floor.push_back({Vec3{-4, 0, -4}, Vec3{4, 0, -4}, Vec3{4, 0, 4}});
    foyer.floor.push_back({Vec3{-4, 0, -4}, Vec3{4, 0, 4}, Vec3{-4, 0, 4}});
    house.rooms = {foyer};
    auto book = std::make_shared<StructureBook>();
    book->add(house);
    StructureType factory_type;
    factory_type.id = "factory_weapon";
    factory_type.name = "Weapon Factory";
    factory_type.kind = StructureKind::factory;
    factory_type.template_name = "f.iff";
    factory_type.exported = true;
    factory_type.min_x = -4, factory_type.max_x = 4, factory_type.min_z = -4, factory_type.max_z = 4;
    factory_type.hopper = 50;
    factory_type.station = "weapon";
    book->add(factory_type);
    const Heightfield ground = flat(5), a_ground = flat(5), l_ground = flat(5);
    const World world(ground), a_world(a_ground), l_world(l_ground);
    MemoryCharacterStore store;
    // Ann owns the house (no Merchant); Lyra is a level 30 Merchant: two vendors.
    const CharacterRecord ann_rec = store.create("Ann", {-128, 5, 100}, 0);
    store.update_economy(ann_rec.id, 20'000, 0, 0, 0);
    const CharacterRecord lyra_rec = store.create("Lyra", {-128, 5, 100}, 0);
    store.save_professions(lyra_rec.id, std::vector<ProfessionProgress>{{"merchant", professions.xp_for_level(30), 0}});
    store.update_economy(lyra_rec.id, 1'000, 0, 0, 0);
    // Lyra's factory, its run done: thirty statues waiting (after H9).
    uint64_t lyras_factory = 0;
    {
        PlacedStructure f;
        f.owner = lyra_rec.id;
        f.owner_name = "Lyra";
        f.pool = 1e6;
        f.placement.position = {-40, 5, 40};
        f.output = {{"decor_all_bestine_quest_statue", 1, 0, 1, "{}", 30}};
        lyras_factory = store.structures()->create_structure({"Tatooine", "factory_weapon", f}).placed.id;
    }
    int64_t clock = 1'000'000;
    net::LoopbackHub hub;
    net::LoopbackLink server_link(hub, {1, 1});
    net::LoopbackLink a_link(hub, {2, 1});
    net::LoopbackLink l_link(hub, {3, 1});
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &specialists;
    config.planet = "Tatooine";
    config.spawn = {-128, 5, 100};
    GameServer server(server_link, world, config, &store);
    server.set_unix_clock([&] { return clock; });
    server.set_structure_book(book);
    // (Its 30 m kept clear of houses: 45 m off, in its 50 m of the spawn.)
    server.set_vendors({{"Bazaar Terminal", "bazaar", {-128, 5, 55}, 50, ""}});
    GameClient a(a_link, a_world, ClientConfig{.server = {1, 1}, .name = "Ann", .structures = book});
    GameClient l(l_link, l_world, ClientConfig{.server = {1, 1}, .name = "Lyra", .structures = book});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            a.update(now);
            l.update(now);
            server.update(now);
        }
    };
    const auto item_of = [&](const GameClient& who, const std::string& def) -> uint64_t {
        for (const ItemInstance& i : who.items()) {
            if (i.def_id == def) return i.id;
        }
        return 0;
    };
    const auto count_of = [&](const GameClient& who, const std::string& def) {
        return std::count_if(who.items().begin(), who.items().end(), [&](const ItemInstance& i) { return i.def_id == def; });
    };
    run(1.0);
    CHECK(a.status() == GameClient::Status::connected && l.status() == GameClient::Status::connected);
    const Vec3 me = a.predicted().position;
    a.send_chat("/deed house_generic_small_1");
    a.send_chat("/decor decor_vendor_terminal");
    a.send_chat("/decor decor_vendor_terminal");
    l.send_chat("/decor decor_vendor_terminal");
    l.send_chat("/decor decor_vendor_terminal");
    l.send_chat("/decor decor_vendor_terminal");
    l.send_chat("/decor decor_all_bestine_quest_statue");
    run(1.0);
    // (Lyra steps aside while it goes up: nobody else may stand where a
    // structure goes, docs/HOUSING.md, Placement overhaul.)
    const MoveState lyra_was = *server.state_of(l.entity_id());
    {
        MoveState aside = lyra_was;
        aside.position.x += 25;
        server.set_state(l.entity_id(), aside);
        run(0.5);
    }
    a.place_structure(item_of(a, "deed_house_generic_small_1"), {me.x, 0, me.z}, 0, false);
    run(1.0);
    server.set_state(l.entity_id(), lyra_was);  // (and back)
    run(0.5);
    clock += 11;
    run(1.5);
    CHECK(server.structures().size() == 2);  // (and Lyra's factory)
    const auto house_it = std::find_if(server.structures().begin(), server.structures().end(),
                                       [&](const PlacedStructure& p) { return p.owner == ann_rec.id; });
    if (house_it == server.structures().end()) return;
    const uint64_t id = house_it->id;
    CHECK(count_of(l, "decor_vendor_terminal") == 3 && count_of(l, "decor_all_bestine_quest_statue") == 1);

    const auto edit = [&](GameClient& who, uint8_t action, uint64_t what, Vec3 at) {
        (void)who.take_decor_reply();
        const uint16_t serial = who.decor_edit({0, id, action, what, at, 0, 0, 0});
        std::optional<net::DecorReply> reply;
        for (int i = 0; i < 60 && !reply; ++i) {
            run(1.0 / 30.0);
            reply = who.take_decor_reply();
        }
        CHECK(reply && reply->serial == serial);
        return reply.value_or(net::DecorReply{});
    };
    const auto manage = [&](GameClient& who, uint8_t action, const std::string& text) {
        (void)who.take_structure_reply();
        who.structure_request(id, action, text);
        std::optional<net::StructureReply> reply;
        for (int i = 0; i < 60 && !reply; ++i) {
            run(1.0 / 30.0);
            reply = who.take_structure_reply();
        }
        CHECK(reply.has_value());
        return reply.value_or(net::StructureReply{});
    };
    const auto vendor = [&](GameClient& who, uint64_t piece, uint8_t action, uint64_t item = 0, int64_t amount = 0,
                            const std::string& text = "") {
        (void)who.take_vendor_sync();
        const uint16_t serial = who.vendor_request({0, id, piece, action, item, amount, text});
        std::optional<net::VendorSync> reply;
        for (int i = 0; i < 60 && !reply; ++i) {
            run(1.0 / 30.0);
            reply = who.take_vendor_sync();
        }
        CHECK(reply && reply->serial == serial);
        return reply.value_or(net::VendorSync{});
    };
    using E = net::DecorEdit;
    using V = net::VendorRequest;
    using S = net::StructureRequest;

    // Ann's own house: her one vendor (no Merchant levels), picked up again
    // as her other decor. Lyra isn't on its Vendor list yet.
    net::DecorReply r = edit(a, E::place, item_of(a, "decor_vendor_terminal"), {3, 0, 3});
    CHECK(r.ok && server.vendors_owned(ann_rec.id) == 1);
    const uint64_t anns = r.piece;
    r = edit(a, E::place, item_of(a, "decor_vendor_terminal"), {3, 0, -3});
    CHECK(!r.ok && r.message == "You have 1 vendor out, as many as a level 1 Merchant may.");
    r = edit(a, E::pickup, anns, {});
    CHECK(r.ok && r.message == "Ann's Vendor picked up, its stock with it." && server.vendors_owned(ann_rec.id) == 0);
    r = edit(l, E::place, item_of(l, "decor_vendor_terminal"), {1, 0, 1});
    CHECK(!r.ok && r.message == "Only its owner, admins and its Vendor list put a vendor in it.");
    // Only a vendor: other decor still takes an admin.
    r = edit(l, E::place, item_of(l, "decor_all_bestine_quest_statue"), {1, 0, 1});
    CHECK(!r.ok && r.message == "Only its owner and admins decorate it.");
    net::StructureReply sr = manage(a, S::vendor_add, "Lyra");
    CHECK(sr.ok);
    CHECK(server.find_structure(id)->vendors == std::vector<std::string>{"Lyra"});
    sr = manage(a, S::info, "");
    CHECK(sr.ok && sr.structures.size() == 1 && sr.structures[0].vendors == std::vector<std::string>{"Lyra"});
    // Lyra's two (a level 30 Merchant's), and no third.
    r = edit(l, E::place, item_of(l, "decor_vendor_terminal"), {1, 0, 1});
    CHECK(r.ok);
    const uint64_t piece = r.piece;
    r = edit(l, E::place, item_of(l, "decor_vendor_terminal"), {-2, 0, 2});
    CHECK(r.ok);
    const uint64_t second = r.piece;
    r = edit(l, E::place, item_of(l, "decor_vendor_terminal"), {-2, 0, -2});
    CHECK(!r.ok && r.message == "You have 2 vendors out, as many as a level 30 Merchant may.");
    CHECK(server.vendors_owned(lyra_rec.id) == 2);
    // Named for her on the decor sent round; Ann may move it (her house), not stock it.
    run(1.2);
    CHECK(a.decor().contains(id));
    if (!a.decor().contains(id)) return;
    CHECK(std::any_of(a.decor().at(id).pieces.begin(), a.decor().at(id).pieces.end(),
                      [&](const net::DecorPiece& p) { return p.id == piece && p.name == "Lyra's Vendor"; }));

    // Stocked: her statue at 4,500 credits.
    net::VendorSync v = vendor(l, piece, V::open);
    CHECK(v.ok && v.mine && v.name == "Lyra's Vendor" && v.owner == "Lyra" && !v.selling && v.pool == 0 &&
          v.capacity == vendor_stock && v.stock.empty() && near(v.upkeep, vendor_upkeep));
    v = vendor(a, piece, V::stock, item_of(a, "decor_vendor_terminal"), 100);
    CHECK(!v.ok && v.message == "Only its owner stocks it.");
    v = vendor(l, piece, V::stock, item_of(l, "decor_all_bestine_quest_statue"), 0);
    CHECK(!v.ok && v.message == "Set a price first.");
    v = vendor(l, piece, V::stock, item_of(l, "decor_all_bestine_quest_statue"), 4500);
    CHECK(v.ok && v.stock.size() == 1 && v.stock[0].price == 4500 &&
          v.stock[0].item.def_id == "decor_all_bestine_quest_statue");
    run(0.3);
    CHECK(count_of(l, "decor_all_bestine_quest_statue") == 0);
    const uint64_t stock_id = v.stock.empty() ? 0 : v.stock[0].item.id;

    // Closed while its pool is empty: not in the bazaar, not sold.
    net::SpecialistRequest browse;
    browse.action = net::SpecialistRequest::bazaar_browse;
    browse.text = "statue";
    a.specialist_request(browse);
    run(0.5);
    CHECK(std::none_of(a.specialist().bazaar.begin(), a.specialist().bazaar.end(),
                       [](const BazaarListing& x) { return x.vendor != 0; }));
    v = vendor(a, piece, V::buy, stock_id);
    CHECK(!v.ok && v.message == "This vendor is closed: its maintenance has run out.");
    v = vendor(a, piece, V::pay, 0, 100);
    CHECK(!v.ok && v.message == "Only its owner pays its maintenance.");
    v = vendor(l, piece, V::pay, 0, 400);
    CHECK(v.ok && v.selling && v.pool == 400 && v.message.find("about 100 hours") != std::string::npos);
    // Not her own vendor's buyer; Ann sees no pool.
    v = vendor(l, piece, V::buy, stock_id);
    CHECK(!v.ok && v.message == "That's your own vendor.");
    v = vendor(a, piece, V::open);
    CHECK(v.ok && !v.mine && v.selling && v.pool == 0 && v.stock.size() == 1);

    // Found at the bazaar, with its place; it's bought at the vendor.
    a.specialist_request(browse);
    run(0.5);
    const auto found = std::find_if(a.specialist().bazaar.begin(), a.specialist().bazaar.end(),
                                    [](const BazaarListing& x) { return x.vendor != 0; });
    CHECK(found != a.specialist().bazaar.end());
    if (found != a.specialist().bazaar.end()) {
        CHECK(found->id == stock_id && found->vendor == piece && found->price == 4500 && found->seller_name == "Lyra");
        CHECK(found->place == "Lyra's Vendor, Small House, Tatooine" && !found->other_planet);
        const Vec3 at = place_point(server.find_structure(id)->placement, {1, 0, 1});
        CHECK(near(found->position.x, at.x, 1e-3) && near(found->position.z, at.z, 1e-3));
    }
    browse.text = "nothing like it";
    a.specialist_request(browse);
    run(0.5);
    CHECK(std::none_of(a.specialist().bazaar.begin(), a.specialist().bazaar.end(),
                       [](const BazaarListing& x) { return x.vendor != 0; }));
    v = vendor(a, piece, V::buy, stock_id);
    CHECK(v.ok && v.message == "Bought Decorative Statue for 4500 credits." && v.stock.empty());
    run(0.3);
    CHECK(count_of(a, "decor_all_bestine_quest_statue") == 1);
    CHECK(a.player_status().credits == 20'000 - 4'500);
    CHECK(l.player_status().credits == 1'000 - 400 + 4'500);
    v = vendor(a, piece, V::buy, stock_id);
    CHECK(!v.ok && v.message == "That's been sold.");

    // Named; its maintenance drawn by the hour at each sweep: 11 hours of it, and
    // a little more (Lyra's factory has the sweeps running from the start).
    v = vendor(l, piece, V::rename, 0, 0, "  Lyra's Wares ");
    CHECK(v.ok && v.name == "Lyra's Wares");
    clock += 3600;
    run(1.2);
    clock += 10 * 3600;
    run(1.2);
    v = vendor(l, piece, V::open);
    CHECK(v.pool <= 400 - 44 && v.pool >= 400 - 48);
    const int64_t left = v.pool;
    // Lyra takes back what she stocks, and stocks again.
    v = vendor(l, second, V::stock, item_of(l, "decor_vendor_terminal"), 10);
    CHECK(v.ok && v.stock.size() == 1);
    v = vendor(l, second, V::unstock, v.stock[0].item.id);
    CHECK(v.ok && v.stock.empty());
    run(0.3);
    CHECK(count_of(l, "decor_vendor_terminal") == 1);
    v = vendor(l, second, V::stock, item_of(l, "decor_vendor_terminal"), 10);
    CHECK(v.ok && v.stock.size() == 1);

    // Its look (after H9): its owner gives it another vendor item's, nobody
    // else; nor a look that isn't a vendor's.
    v = vendor(a, second, V::look, 0, 0, "decor_vendor_terminal_fancy");
    CHECK(!v.ok && v.message == "Only its owner chooses its look.");
    v = vendor(l, second, V::look, 0, 0, "decor_all_bestine_quest_statue");
    CHECK(!v.ok && v.message == "That isn't a vendor's look.");
    v = vendor(l, second, V::look, 0, 0, "decor_vendor_terminal_fancy");
    CHECK(v.ok && v.message == "It's a Fancy Vendor Terminal now." && v.look == "decor_vendor_terminal_fancy");
    CHECK(v.stock.size() == 1);  // (what it holds stays)
    v = vendor(l, second, V::look, 0, 0, "decor_vendor_terminal_fancy");
    CHECK(!v.ok);
    CHECK(vendor(l, second, V::look, 0, 0, "decor_vendor_terminal").ok);

    // Saved: a new server on the store has them, owner, price and pool.
    net::LoopbackLink server_link2(hub, {1, 2});
    {
        GameServer again(server_link2, world, config, &store);
        again.set_structure_book(book);
        const std::vector<StructureItem> items = again.structure_items(id);
        CHECK(items.size() == 3);
        CHECK(std::any_of(items.begin(), items.end(), [&](const StructureItem& i) {
            return i.id == piece && i.owner == lyra_rec.id && std::abs(i.pool - double(left)) < 1 && i.item.custom_name == "Lyra's Wares";
        }));
        CHECK(std::any_of(items.begin(), items.end(),
                          [&](const StructureItem& i) { return i.container == second && i.price == 10; }));
        CHECK(again.vendors_owned(lyra_rec.id) == 2);
    }

    // Stocked from her factory (after H9): as many as it holds, each at the
    // price; the rest stay in the factory. Not Ann's to do; nor without a price.
    CHECK(!vendor(a, second, V::stock_factory, 0, 100).ok);
    CHECK(!vendor(l, second, V::stock_factory, 0, 0).ok);
    v = vendor(l, second, V::stock_factory, 0, 250);
    const int room = int(v.capacity) - 1;  // (one stocked already)
    CHECK(v.ok && v.message == std::format("{} pieces from your factories stocked at 250 credits each (it's full).", room));
    CHECK(int(v.stock.size()) == room + 1 && v.stock.back().price == 250 &&
          v.stock.back().item.def_id == "decor_all_bestine_quest_statue");
    const PlacedStructure* f = server.find_structure(lyras_factory);
    CHECK(f != nullptr && f->output.size() == 1 && f->output[0].count == 30 - room);
    CHECK(store.structures()->list_structures("Tatooine").size() == 2);
    v = vendor(l, second, V::stock_factory, 0, 250);
    CHECK(!v.ok && v.message == std::format("It holds {} items, no more.", v.capacity));

    // Ann (its owner) picks up Lyra's first: it and its pool back with Lyra.
    const int64_t before = l.player_status().credits;
    r = edit(a, E::pickup, piece, {});
    CHECK(r.ok && r.message == "Lyra's Wares picked up: it and its stock are back with Lyra.");
    run(0.3);
    CHECK(count_of(l, "decor_vendor_terminal") == 1 && l.player_status().credits == before + left);
    // The house packs up: the second, and its stock, back with Lyra too.
    CHECK(server.remove_structure(id));
    run(0.5);
    CHECK(count_of(l, "decor_vendor_terminal") == 3 && count_of(a, "decor_vendor_terminal") == 2);
    CHECK(server.vendors_owned(lyra_rec.id) == 0);
}

// The bazaar is the galaxy's: every planet's server reads and writes the one
// kept by the first (bazaar_home), so a planet that loaded it before another's
// listing can't undo that listing when it saves.
void test_galaxy_bazaar() {
    const std::filesystem::path root = ".";
    if (!std::filesystem::exists(root / "game/items/swg_catalog.ini")) return;
    ItemCatalog catalog;
    catalog.load(root / "game/items/swg_catalog.ini");
    ProfessionBook professions;
    professions.load(root / "game/professions/professions.ini");
    SpecialistBook specialists;
    specialists.load(root / "game/professions/specialists.ini");
    const Heightfield t_ground = flat(5), n_ground = flat(5), a_ground = flat(5), l_ground = flat(5);
    const World t_world(t_ground), n_world(n_ground), a_world(a_ground), l_world(l_ground);
    MemoryCharacterStore store;
    store.create("Ann", {-128, 5, 100}, 0);
    store.create("Lyra", {-128, 5, 100}, 0);
    net::LoopbackHub hub;
    net::LoopbackLink t_link(hub, {1, 1}), n_link(hub, {4, 1}), a_link(hub, {2, 1}), l_link(hub, {3, 1});
    ServerConfig config;
    config.catalog = &catalog;
    config.professions = &professions;
    config.specialists = &specialists;
    config.spawn = {-128, 5, 100};
    config.planet = "Tatooine";
    GameServer tatooine(t_link, t_world, config, &store);
    config.planet = "Naboo";
    GameServer naboo(n_link, n_world, config, &store);
    for (GameServer* s : {&tatooine, &naboo}) {
        s->set_vendors({{"Bazaar Terminal", "bazaar", {-128, 5, 100}, 50, ""}});
        s->galaxy_servers = [&] { return std::vector<GameServer*>{&tatooine, &naboo}; };
    }
    GameClient a(a_link, a_world, ClientConfig{.server = {1, 1}, .name = "Ann"});
    GameClient l(l_link, l_world, ClientConfig{.server = {4, 1}, .name = "Lyra"});
    double now = 0;
    const auto run = [&](double seconds) {
        for (const double end = now + seconds; now < end; now += 1.0 / 30.0) {
            a.update(now);
            l.update(now);
            tatooine.update(now);
            naboo.update(now);
        }
    };
    const auto item_of = [](const GameClient& who, const std::string& def) -> uint64_t {
        for (const ItemInstance& i : who.items()) {
            if (i.def_id == def) return i.id;
        }
        return 0;
    };
    const auto ask = [&](GameClient& who, uint8_t action, uint64_t item = 0, int64_t amount = 0, std::string text = {}) {
        net::SpecialistRequest request;
        request.action = action;
        request.item_id = item;
        request.amount = amount;
        request.text = std::move(text);
        who.specialist_request(request);
        run(0.5);
    };
    run(1.0);
    CHECK(a.status() == GameClient::Status::connected && l.status() == GameClient::Status::connected);
    a.send_chat("/decor decor_vendor_terminal");
    l.send_chat("/decor decor_all_bestine_quest_statue");
    run(1.0);
    // Lyra browses on Naboo first: Naboo's server has looked at the bazaar.
    ask(l, net::SpecialistRequest::bazaar_browse);
    // Ann lists on Tatooine, then Lyra on Naboo: both stay listed.
    ask(a, net::SpecialistRequest::bazaar_list, item_of(a, "decor_vendor_terminal"), 700);
    ask(l, net::SpecialistRequest::bazaar_list, item_of(l, "decor_all_bestine_quest_statue"), 900);
    CHECK(tatooine.bazaar_listings().size() == 2 && naboo.bazaar_listings().size() == 2);
    CHECK(&tatooine.bazaar_listings() == &naboo.bazaar_listings());
    CHECK(a.specialist().my_listings.size() == 1 && l.specialist().my_listings.size() == 1);
    // Lyra, on Naboo, finds Ann's listing (Tatooine's) and buys it.
    ask(l, net::SpecialistRequest::bazaar_browse, 0, 0, "Vendor Terminal");
    uint64_t anns = 0;
    for (const BazaarListing& x : l.specialist().bazaar) {
        if (x.item.def_id == "decor_vendor_terminal" && x.vendor == 0) anns = x.id;
    }
    CHECK(anns != 0);
    naboo.award_credits(l.entity_id(), 5'000);
    run(0.2);
    ask(l, net::SpecialistRequest::bazaar_buy, 0, int64_t(anns));
    run(0.5);
    CHECK(tatooine.bazaar_listings().size() == 1);
    // Saved once: a new server on the store has the one left, Lyra's.
    net::LoopbackLink again_link(hub, {5, 1});
    GameServer again(again_link, t_world, config, &store);
    CHECK(again.bazaar_listings().size() == 1 &&
          again.bazaar_listings()[0].item.def_id == "decor_all_bestine_quest_statue");
}

} // namespace

int main() {
    test_rules();
    test_store();
    test_wire();
    test_vendor();
    test_galaxy_bazaar();
    return swbfo::test::finish("vendor_test");
}
