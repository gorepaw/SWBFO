// Vendors (docs/HOUSING.md, Part 7, H9): a Merchant's vendor placed in a
// structure (a piece of decor whose item is Terminal = vendor, put in by the
// structure's owner, admins or Vendor list), stocked by its owner with what
// they carry, each item at a price. Its stock is kept as the structure's
// items (in the vendor, as a container's), so it stays with the structure
// and goes back to the vendor's owner when the structure packs up. The
// bazaar's search finds it with the vendor's place (vendor_listings); it's
// bought at the vendor (VendorRequest), the city's sales tax on top, the
// price to the seller (no bazaar fee). Its maintenance is its own pool's.

#include <algorithm>
#include <cmath>
#include <format>

#include "swbfo/core/persistence.h"
#include "swbfo/core/server.h"

namespace swbfo::core {

namespace {

constexpr double vendor_reach = 4.0;  // meters from a vendor to use it
constexpr size_t vendor_name_length = 40;

bool in_loadout(const std::vector<CharacterLoadout>& loadouts, uint64_t item_id) {
    for (const CharacterLoadout& cl : loadouts) {
        if (cl.primary_id == item_id || cl.sidearm_id == item_id || cl.secondary_id == item_id) return true;
        for (const auto& [slot, id] : cl.gear_ids) {
            if (id == item_id) return true;
        }
        for (const auto& [slot, id] : cl.appearance_ids) {
            if (id == item_id) return true;
        }
    }
    return false;
}

} // namespace

bool GameServer::is_vendor(const StructureItem& piece) const {
    if (piece.container != 0 || config_.catalog == nullptr) return false;
    const ItemDef* def = config_.catalog->find(piece.item.def_id);
    return def != nullptr && def->decor_terminal == "vendor";
}

std::string GameServer::character_name(uint64_t character) const {
    if (character == 0) return {};
    for (const Client& c : clients_) {
        if (!c.bot && c.character == character) return c.name;
    }
    if (store_ != nullptr) {
        try {
            if (const auto record = store_->find(character)) return record->name;
        } catch (const std::exception&) {
        }
    }
    return {};
}

std::string GameServer::vendor_name(const StructureItem& vendor) const {
    if (!vendor.item.custom_name.empty()) return vendor.item.custom_name;
    const std::string owner = character_name(vendor.owner);
    return owner.empty() ? std::string("Vendor") : owner + "'s Vendor";
}

int GameServer::vendors_owned(uint64_t character) const {
    int out = 0;
    for (const auto& [structure, decor] : decor_) {
        for (const StructureItem& i : decor.items) {
            if (i.owner == character && is_vendor(i)) ++out;
        }
    }
    return out;
}

std::vector<BazaarListing> GameServer::vendor_listings(std::string_view query) const {
    std::vector<BazaarListing> out;
    if (config_.catalog == nullptr) return out;
    for (const PlacedStructure& s : structures_) {
        const auto dit = decor_.find(s.id);
        if (dit == decor_.end()) continue;
        const std::vector<StructureItem>& items = dit->second.items;
        for (const StructureItem& v : items) {
            if (v.owner == 0 || v.pool <= 0 || !is_vendor(v)) continue;
            const Vec3 at = place_point(s.placement, v.position);
            std::string where;
            if (const City* city = city_at(at)) {
                where = city->name;
            } else if (!s.name.empty()) {
                where = s.name;
            } else if (config_.structures && s.type >= 0) {
                where = config_.structures->types()[size_t(s.type)].name;
            }
            const std::string name = vendor_name(v);
            const std::string seller = character_name(v.owner);
            std::string place = name;
            if (!where.empty()) place += ", " + where;
            if (!config_.planet.empty()) place += ", " + config_.planet;
            for (const StructureItem& i : items) {
                if (i.container != v.id) continue;
                BazaarListing l;
                l.id = i.id;
                l.seller = v.owner;
                l.seller_name = seller;
                l.shop = name;
                l.item = i.item;
                l.item.id = i.id;
                l.item.owner_id = v.owner;
                l.price = i.price;
                l.vendor = v.id;
                l.place = place;
                l.position = at;
                const std::string item = i.item.custom_name.empty() ? item_name(i.item.def_id) : i.item.custom_name;
                if (listing_matches(l, item, query)) out.push_back(std::move(l));
            }
        }
    }
    return out;
}

void GameServer::accrue_vendors(int64_t now) {
    if (vendors_accrued_at_ == 0 || now <= vendors_accrued_at_) {
        vendors_accrued_at_ = std::max(vendors_accrued_at_, now);
        return;
    }
    const double hours = double(now - vendors_accrued_at_) / 3600.0;
    vendors_accrued_at_ = now;
    StructureStore* store = structure_store();
    for (auto& [structure, decor] : decor_) {
        for (StructureItem& v : decor.items) {
            if (v.owner == 0 || v.pool <= 0 || !is_vendor(v)) continue;
            v.pool = std::max(0.0, v.pool - vendor_upkeep * hours);
            if (v.pool <= 0) say(std::format("vendor {} closed: its maintenance ran out", v.id));
            try {
                if (store != nullptr) store->save_structure_item(v);
            } catch (const std::exception& error) {
                say(std::format("vendor {} save error: {}", v.id, error.what()));
            }
        }
    }
}

bool GameServer::return_vendor(StructureDecor& decor, uint64_t vendor_id) {
    if (store_ == nullptr) return false;
    StructureStore* store = structure_store();
    const auto vit = std::find_if(decor.items.begin(), decor.items.end(),
                                  [&](const StructureItem& i) { return i.id == vendor_id; });
    if (vit == decor.items.end()) return true;
    const uint64_t owner = vit->owner;
    Client* here = nullptr;
    for (Client& c : clients_) {
        if (!c.bot && c.character == owner) here = &c;
    }
    // Its stock first, one by one (a failure part way leaves the rest).
    const auto give = [&](const StructureItem& i) {
        ItemInstance back = i.item;
        back.id = 0;
        back.owner_id = owner;
        store_->grant_item(back);
        if (store != nullptr) store->remove_structure_item(i.id);
    };
    try {
        for (;;) {
            const auto it = std::find_if(decor.items.begin(), decor.items.end(),
                                         [&](const StructureItem& i) { return i.container == vendor_id; });
            if (it == decor.items.end()) break;
            give(*it);
            decor.items.erase(it);
        }
        const auto v = std::find_if(decor.items.begin(), decor.items.end(),
                                    [&](const StructureItem& i) { return i.id == vendor_id; });
        const int64_t refund = int64_t(std::floor(v->pool));
        give(*v);
        decor.items.erase(v);
        if (here != nullptr) {
            here->credits += refund;
            save_economy(*here);
            here->items = store_->list_items(owner);
            ++here->inventory_rev;
            here->last_sync_tick = 0;
        } else if (refund > 0) {
            // Collected at their next login, as a packed-up structure's pool is.
            const int64_t owed = std::atoll(store_->get_extra(owner, "structure_refund").c_str());
            store_->set_extra(owner, "structure_refund", std::to_string(owed + refund));
        }
    } catch (const std::exception& error) {
        say(std::format("vendor {} couldn't be given back: {}", vendor_id, error.what()));
        return false;
    }
    return true;
}

void GameServer::handle_vendor_request(Client& client, const net::VendorRequest& request) {
    const XpSource xp_from(*this, "trade");
    using V = net::VendorRequest;
    if (client.vendor_reply && client.vendor_reply->serial == request.serial && request.serial != 0 &&
        request.action != V::open) {
        link_.send(client.endpoint, net::encode(*client.vendor_reply));  // (our reply was lost)
        return;
    }
    net::VendorSync reply;
    reply.serial = request.serial;
    reply.structure = request.structure;
    reply.piece = request.piece;
    StructureDecor* decor = nullptr;
    const PlacedStructure* where = nullptr;
    const auto vendor = [&]() -> StructureItem* {
        if (decor == nullptr) return nullptr;
        for (StructureItem& i : decor->items) {
            if (i.id == request.piece && is_vendor(i)) return &i;
        }
        return nullptr;
    };
    const auto answer = [&](bool ok, const std::string& message) {
        reply.ok = ok;
        reply.message = message;
        if (const StructureItem* v = vendor(); v != nullptr && where != nullptr) {
            const Vec3 at = place_point(where->placement, v->position);
            reply.name = vendor_name(*v);
            reply.owner = character_name(v->owner);
            reply.mine = v->owner == client.character;
            reply.selling = v->pool > 0;
            const City* city = city_at(at);
            // (None shown to one whose standing meets its mayor's sales perk, H12.)
            reply.sales_tax = uint8_t(city != nullptr && !city_perk_met(client, *city, city->perk_sales)
                                          ? std::clamp(city->sales_tax, 0, 100)
                                          : 0);
            if (city != nullptr && v->owner != 0 && city->mayor == v->owner) {
                reply.quartermaster = true;
                reply.city = city->name;
                const auto rep = client.reputation.find(city_reputation_key(city->id));
                reply.my_standing = uint8_t(reputation_tier(rep == client.reputation.end() ? 0 : rep->second));
            }
            reply.pool = reply.mine ? int32_t(std::clamp(std::floor(v->pool), 0.0, 2e9)) : 0;
            reply.upkeep = float(vendor_upkeep);
            reply.capacity = uint16_t(vendor_capacity(int(v->item.grade)));
            reply.look = v->item.def_id;
            for (const StructureItem& i : decor->items) {
                if (i.container != v->id || reply.stock.size() >= net::max_vendor_stock) continue;
                net::VendorSync::Stock s;
                s.item = i.item;
                s.item.id = i.id;
                s.price = i.price;
                s.tier = reply.quartermaster ? i.tier : 0;
                reply.stock.push_back(std::move(s));
            }
        }
        client.vendor_reply = reply;
        link_.send(client.endpoint, net::encode(reply));
    };
    if (!config_.structures || store_ == nullptr || client.character == 0 || config_.catalog == nullptr) {
        return answer(false, "Vendors need a saved character.");
    }
    if (client.life != Life::alive) return answer(false, "Not while you're down.");
    const auto sit = std::find_if(structures_.begin(), structures_.end(),
                                  [&](const PlacedStructure& s) { return s.id == request.structure; });
    if (sit == structures_.end()) return answer(false, "That structure isn't here.");
    const PlacedStructure& s = *sit;
    const auto dit = decor_.find(s.id);
    if (dit == decor_.end()) return answer(false, "That isn't here.");
    decor = &dit->second;
    where = &s;
    StructureItem* v = vendor();
    if (v == nullptr) return answer(false, "That isn't here.");
    const Vec3 at = place_point(s.placement, v->position);
    const Vec3 d = client.state.position - at;
    if (std::hypot(d.x, d.z) > vendor_reach || std::abs(d.y) > 3) return answer(false, "Stand by it to use it.");
    if (std::find(s.bans.begin(), s.bans.end(), client.name) != s.bans.end()) {
        return answer(false, "You're banned from here.");
    }
    const bool mine = v->owner == client.character;
    if (const City* city = mine ? nullptr : city_banning(s.placement.position, client.character)) {
        return answer(false, std::format("{}'s militia has banned you from its vendors.", city->name));
    }
    const uint64_t vendor_id = v->id;
    StructureStore* store = structure_store();
    // H12: a city quartermaster (its owner the mayor of the city it stands
    // in): its items' standings, and the asker's with the city.
    const City* qm_city = [&]() -> const City* {
        const City* c = city_at(at);
        return c != nullptr && v->owner != 0 && c->mayor == v->owner ? c : nullptr;
    }();
    const auto tier_problem = [&](uint8_t tier) -> std::string {
        if (tier == 0) return {};
        if (qm_city == nullptr) return "Only a city's mayor, at a vendor of theirs in the city, sells by standing.";
        if (tier < uint8_t(RepTier::friendly) || tier > uint8_t(RepTier::exalted)) {
            return "A standing asked is Friendly, Honored, Revered or Exalted, or none.";
        }
        return {};
    };
    const auto refresh_inventory = [&] {
        client.items = store_->list_items(client.character);
        ++client.inventory_rev;
        client.last_sync_tick = 0;
    };
    const auto display = [&](const ItemInstance& item) {
        return item.custom_name.empty() ? item_name(item.def_id) : item.custom_name;
    };

    switch (request.action) {
    case V::open: return answer(true, "");
    case V::stock: {
        if (!mine) return answer(false, "Only its owner stocks it.");
        const auto item = std::find_if(client.items.begin(), client.items.end(),
                                       [&](const ItemInstance& i) { return i.id == request.item; });
        if (item == client.items.end()) return answer(false, "You don't have that.");
        const ItemDef* def = config_.catalog->find(item->def_id);
        if (def == nullptr || item_no_trade(*def) || item->def_id == rescue_beacon_item) {
            return answer(false, "That isn't for sale.");
        }
        if (in_loadout(client.char_loadouts, item->id) || item_in_ship_loadouts(client.ship_loadouts, item->id)) {
            return answer(false, "It's in a loadout: take it out first.");
        }
        const int capacity = vendor_capacity(int(v->item.grade));
        const auto stocked = std::count_if(decor->items.begin(), decor->items.end(),
                                           [&](const StructureItem& i) { return i.container == vendor_id; });
        if (stocked >= capacity) return answer(false, std::format("It holds {} items, no more.", capacity));
        if (request.amount < 1) return answer(false, "Set a price first.");
        if (std::string why = tier_problem(request.tier); !why.empty()) return answer(false, why);
        StructureItem stock;
        stock.structure = s.id;
        stock.container = vendor_id;
        stock.item = *item;
        stock.item.id = 0;
        stock.item.owner_id = 0;
        stock.owner = client.character;
        stock.price = std::clamp<int64_t>(request.amount, 1, bazaar_max_price);
        stock.tier = request.tier;
        try {
            if (store != nullptr) stock = store->add_structure_item(stock);
            else stock.id = next_structure_item_++;
            if (!store_->remove_item(item->id)) {
                if (store != nullptr) store->remove_structure_item(stock.id);
                return answer(false, "That couldn't be stocked.");
            }
        } catch (const std::exception& error) {
            say(std::format("vendor stock error for {}: {}", client.name, error.what()));
            return answer(false, "That couldn't be stocked.");
        }
        decor->items.push_back(stock);
        refresh_inventory();
        return answer(true, std::format("{} stocked at {} credits{}.", display(stock.item), stock.price,
                                        stock.tier == 0 ? std::string()
                                                        : std::format(", for those {} or better with {}",
                                                                      reputation_tier_name(RepTier(stock.tier)),
                                                                      qm_city->name)));
    }
    case V::set_tier: {
        if (!mine) return answer(false, "Only its owner sets who buys.");
        const auto it = std::find_if(decor->items.begin(), decor->items.end(), [&](const StructureItem& i) {
            return i.id == request.item && i.container == vendor_id;
        });
        if (it == decor->items.end()) return answer(false, "That isn't stocked here.");
        if (std::string why = tier_problem(request.tier); !why.empty()) return answer(false, why);
        it->tier = request.tier;
        try {
            if (store != nullptr) store->save_structure_item(*it);
        } catch (const std::exception& error) {
            say(std::format("vendor tier error for {}: {}", client.name, error.what()));
        }
        return answer(true, it->tier == 0 ? std::format("Anyone may buy {}.", display(it->item))
                                          : std::format("{} is for those {} or better with {}.", display(it->item),
                                                        reputation_tier_name(RepTier(it->tier)), qm_city->name));
    }
    case V::unstock: {
        if (!mine) return answer(false, "Only its owner takes its stock back.");
        const auto it = std::find_if(decor->items.begin(), decor->items.end(), [&](const StructureItem& i) {
            return i.id == request.item && i.container == vendor_id;
        });
        if (it == decor->items.end()) return answer(false, "That isn't stocked here.");
        const std::string name = display(it->item);
        try {
            ItemInstance back = it->item;
            back.id = 0;
            back.owner_id = client.character;
            store_->grant_item(back);
            if (store != nullptr) store->remove_structure_item(it->id);
        } catch (const std::exception& error) {
            say(std::format("vendor unstock error for {}: {}", client.name, error.what()));
            return answer(false, "That couldn't be taken back.");
        }
        decor->items.erase(it);
        refresh_inventory();
        return answer(true, name + " taken back.");
    }
    case V::buy: {
        if (mine) return answer(false, "That's your own vendor.");
        if (v->pool <= 0) return answer(false, "This vendor is closed: its maintenance has run out.");
        const auto it = std::find_if(decor->items.begin(), decor->items.end(), [&](const StructureItem& i) {
            return i.id == request.item && i.container == vendor_id;
        });
        if (it == decor->items.end()) return answer(false, "That's been sold.");
        if (qm_city != nullptr && it->tier != 0) {
            const auto rep = client.reputation.find(city_reputation_key(qm_city->id));
            const RepTier mine_tier = reputation_tier(rep == client.reputation.end() ? 0 : rep->second);
            if (uint8_t(mine_tier) < it->tier) {
                return answer(false, std::format("It's for those {} or better with {}: you're {}.",
                                                 reputation_tier_name(RepTier(it->tier)), qm_city->name,
                                                 reputation_tier_name(mine_tier)));
            }
        }
        // (Stocked before the rule: its owner takes it back.)
        if (const ItemDef* def = config_.catalog->find(it->item.def_id); def != nullptr && item_no_trade(*def)) {
            return answer(false, "That isn't for sale.");
        }
        const StructureItem sold = *it;
        const int64_t tax = sales_tax_on(at, sold.price, &client);  // the city's (H8c; H12 its perk)
        const int64_t cost = sold.price + tax;
        if (client.credits < cost) {
            return answer(false, tax > 0 ? std::format("Not enough credits ({} with the city's tax).", cost)
                                         : std::string("Not enough credits."));
        }
        const std::string name = display(sold.item);
        try {
            ItemInstance bought = sold.item;
            bought.id = 0;
            bought.owner_id = client.character;
            store_->grant_item(bought);
            if (store != nullptr) store->remove_structure_item(sold.id);
        } catch (const std::exception& error) {
            say(std::format("vendor sale error for {}: {}", client.name, error.what()));
            return answer(false, "That couldn't be bought.");
        }
        decor->items.erase(it);
        client.credits -= cost;
        save_economy(client);
        city_income(at, tax, "sales_tax", client.name);
        refresh_inventory();
        // The price to the seller: here, or kept for their next login.
        const uint64_t seller_id = v->owner;
        const int64_t xp = player_sale_xp(seller_id, client.character, sold.item, sold.price);
        Client* seller = nullptr;
        for (Client& c : clients_) {
            if (!c.bot && c.character == seller_id) seller = &c;
        }
        if (seller != nullptr) {
            seller->credits += sold.price;
            save_economy(*seller);
            notify(seller->entity, std::format("Your vendor sold {} to {} (+{} credits)", name, client.name, sold.price));
            earn_specialist_xp(*seller, "merchant", xp);
        } else {
            try {
                const int64_t owed = std::atoll(store_->get_extra(seller_id, "vendor_sales").c_str());
                store_->set_extra(seller_id, "vendor_sales", std::to_string(owed + sold.price));
                if (const std::string who = character_name(seller_id); !who.empty()) {
                    award_profession_xp(who, {{"merchant", xp}}, 0);
                }
            } catch (const std::exception& error) {
                say(std::format("vendor payout error: {}", error.what()));
            }
        }
        // (The bazaar's price history counts it.)
        GameServer& home = bazaar_home();
        home.load_bazaar();
        std::vector<BazaarSale>& sales = home.bazaar_sales_;
        sales.push_back({sold.item.def_id, sold.price, unix_now()});
        if (sales.size() > bazaar_history) {
            sales.erase(sales.begin(), sales.begin() + std::ptrdiff_t(sales.size() - bazaar_history));
        }
        home.save_bazaar();
        quest_event(client, "bazaar", "buy,vendor," + sold.item.def_id);
        return answer(true, tax > 0 ? std::format("Bought {} for {} credits ({} of it the city's tax).", name, cost, tax)
                                    : std::format("Bought {} for {} credits.", name, cost));
    }
    case V::pay: {
        if (!mine) return answer(false, "Only its owner pays its maintenance.");
        const int64_t room = int64_t(std::floor(max_vendor_pool - v->pool));
        const int64_t amount = std::min(request.amount, room);
        if (amount < 1) return answer(false, room < 1 ? "Its pool is full." : "Pay something.");
        if (client.credits < amount) return answer(false, "Not enough credits.");
        v->pool += double(amount);
        try {
            if (store != nullptr) store->save_structure_item(*v);
        } catch (const std::exception& error) {
            v->pool -= double(amount);
            say(std::format("vendor pay error for {}: {}", client.name, error.what()));
            return answer(false, "That couldn't be paid.");
        }
        client.credits -= amount;
        save_economy(client);
        return answer(true, std::format("{} credits paid in: about {} hours of maintenance.", amount,
                                        int64_t(std::floor(v->pool / vendor_upkeep))));
    }
    case V::rename: {
        if (!mine) return answer(false, "Only its owner names it.");
        std::string text = request.text;
        text.erase(0, text.find_first_not_of(' '));
        text.erase(text.find_last_not_of(' ') + 1);
        if (text.size() > vendor_name_length) text.resize(vendor_name_length);
        const std::string was = v->item.custom_name;
        v->item.custom_name = text;
        try {
            if (store != nullptr) store->save_structure_item(*v);
        } catch (const std::exception& error) {
            v->item.custom_name = was;
            say(std::format("vendor rename error for {}: {}", client.name, error.what()));
            return answer(false, "That couldn't be renamed.");
        }
        decor_changed(*sit);
        return answer(true, std::format("It's {} now.", vendor_name(*v)));
    }
    case V::stock_factory: {
        // (After H9: what its owner's factories have made, wherever they
        // stand, each piece at the price; as many as it holds.)
        if (!mine) return answer(false, "Only its owner stocks it.");
        if (request.amount < 1) return answer(false, "Set a price first.");
        const int64_t price = std::clamp<int64_t>(request.amount, 1, bazaar_max_price);
        const int capacity = vendor_capacity(int(v->item.grade));
        auto stocked = std::count_if(decor->items.begin(), decor->items.end(),
                                     [&](const StructureItem& i) { return i.container == vendor_id; });
        if (stocked >= capacity) return answer(false, std::format("It holds {} items, no more.", capacity));
        int moved = 0;
        bool had = false;
        try {
            for (GameServer* g : all_servers()) {
                if (g->config_.structures == nullptr) continue;
                for (PlacedStructure& f : g->structures_) {
                    if (f.owner != client.character || f.output.empty() || (request.item != 0 && f.id != request.item) ||
                        g->config_.structures->types()[size_t(f.type)].kind != StructureKind::factory) {
                        continue;
                    }
                    had = true;
                    const int before = moved;
                    for (FactoryOutput& o : f.output) {
                        const ItemDef* def = config_.catalog->find(o.item);
                        if (def == nullptr || def->kind == ItemKind::quest) continue;
                        for (; o.count > 0 && stocked < capacity; --o.count, ++stocked, ++moved) {
                            StructureItem stock;
                            stock.structure = s.id;
                            stock.container = vendor_id;
                            stock.item = {0, 0, o.item, clamp_grade(o.grade), "", o.json, std::max(1, o.quantity), o.mark};
                            stock.owner = client.character;
                            stock.price = price;
                            if (store != nullptr) stock = store->add_structure_item(stock);
                            else stock.id = next_structure_item_++;
                            decor->items.push_back(stock);
                        }
                    }
                    std::erase_if(f.output, [](const FactoryOutput& o) { return o.count <= 0; });
                    if (moved > before) g->save_structure(f);
                }
            }
        } catch (const std::exception& error) {
            say(std::format("vendor factory stock error for {}: {}", client.name, error.what()));
            return answer(false, "Its factories' goods couldn't be stocked.");
        }
        if (moved == 0) {
            return answer(false, had ? "Nothing your factories made can be sold here."
                                     : "Your factories have nothing made to stock.");
        }
        decor_changed(*sit);
        return answer(true, std::format("{} piece{} from your factories stocked at {} credits each{}.", moved,
                                        moved == 1 ? "" : "s", price, stocked >= capacity ? " (it's full)" : ""));
    }
    case V::look: {
        // (After H9: Galaxies' vendor terminals, one item each; its owner
        // chooses. What it holds and its name stay.)
        if (!mine) return answer(false, "Only its owner chooses its look.");
        const ItemDef* look = config_.catalog->find(request.text);
        if (look == nullptr || look->kind != ItemKind::decor || look->decor_terminal != "vendor") {
            return answer(false, "That isn't a vendor's look.");
        }
        if (look->id == v->item.def_id) return answer(false, std::format("It's a {} already.", look->display_name));
        const std::string was = v->item.def_id;
        v->item.def_id = look->id;
        try {
            if (store != nullptr) store->save_structure_item(*v);
        } catch (const std::exception& error) {
            v->item.def_id = was;
            say(std::format("vendor look error for {}: {}", client.name, error.what()));
            return answer(false, "Its look couldn't be changed.");
        }
        decor_changed(*sit);
        return answer(true, std::format("It's a {} now.", look->display_name));
    }
    default:
        return answer(false, "That isn't something a vendor does.");
    }
}

} // namespace swbfo::core
