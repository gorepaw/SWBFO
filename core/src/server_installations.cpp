// Installations (docs/HOUSING.md, Part 4): harvesters and generators worked
// out lazily (run_installations, each owner's grid on this planet), their
// part of a structure's terminal, and their actions: collecting a hopper (at
// a Harvester Network terminal: a town's artisan terminal or one placed in a
// house, from any planet), depositing power, choosing a spawn, starting and
// stopping, and the Hopper list.

#include <algorithm>
#include <cmath>
#include <format>
#include <map>

#include "swbfo/core/persistence.h"
#include "swbfo/core/server.h"

namespace swbfo::core {

namespace {

constexpr double network_reach = 2.0;     // meters past an artisan terminal's radius
constexpr double placed_network_reach = 4.0;
constexpr double installation_reach = 12.0;  // meters from its ground: collected by it

bool installation_kind(StructureKind kind) {
    return kind == StructureKind::harvester || kind == StructureKind::generator;
}

std::string units(double n) { return std::format("{}", int64_t(std::floor(n + 1e-6))); }

} // namespace

std::vector<GameServer*> GameServer::all_servers() {
    if (galaxy_servers) {
        std::vector<GameServer*> out = galaxy_servers();
        if (std::find(out.begin(), out.end(), this) == out.end()) out.insert(out.begin(), this);
        return out;
    }
    return {this};
}

PlacedStructure* GameServer::find_structure(uint64_t id) {
    for (PlacedStructure& s : structures_) {
        if (s.id == id) return &s;
    }
    return nullptr;
}

const ResourceDef* GameServer::installation_spawn(const PlacedStructure& s) const {
    if (s.installation.resource.empty()) return nullptr;
    if (config_.crafting != nullptr) return config_.crafting->find_resource(s.installation.resource);
    return ResourceRegistry::shared().find(s.installation.resource);
}

void GameServer::run_installations_now() {
    if (!config_.structures) return;
    const int64_t now = unix_now();
    const StructureBook& book = *config_.structures;
    std::map<uint64_t, std::vector<InstallationRun>> grids;
    for (PlacedStructure& s : structures_) {
        const StructureType& t = book.types()[size_t(s.type)];
        if (t.kind == StructureKind::factory) {
            run_factory(s, t, maintenance_rate(s), now);  // (H7: on its own, no grid)
            continue;
        }
        if (!installation_kind(t.kind)) continue;
        InstallationRun r;
        r.structure = &s;
        r.type = &t;
        r.spawn = installation_spawn(s);
        if (r.spawn != nullptr) {
            r.concentration = resource_concentration(*r.spawn, s.placement.position.x, s.placement.position.z);
        }
        r.maintenance = maintenance_rate(s);
        if (const CitySpecialization* spec = specialization_at(s.placement.position, "farming_community")) {
            r.rate_mult = 1.0 + spec->value;
        }
        grids[s.owner].push_back(r);
    }
    for (auto& [owner, runs] : grids) run_installations(runs, now);
}

bool GameServer::give_materials_here(uint64_t character, const std::vector<MaterialStack>& materials) {
    for (Client& c : clients_) {
        if (character == 0 || c.character != character) continue;
        for (const MaterialStack& m : materials) add_material(c.materials, m.resource_id, m.amount);
        save_materials(c);
        ++c.crafting_rev;
        c.crafting_sync_tick = 0;
        return true;
    }
    return false;
}

bool GameServer::empty_hopper_to_owner(PlacedStructure& s) {
    if (s.installation.hopper.empty()) return true;
    std::vector<MaterialStack> got;
    for (const HopperStack& h : s.installation.hopper) {
        const int64_t n = int64_t(std::floor(h.amount + 1e-6));
        if (n > 0) got.push_back({h.resource, n});
    }
    s.installation.hopper.clear();
    if (got.empty() || s.owner == 0) return true;
    for (GameServer* g : all_servers()) {
        if (g->give_materials_here(s.owner, got)) return true;
    }
    if (store_ == nullptr) return true;
    try {
        std::vector<MaterialStack> vault = store_->list_materials(s.owner);
        for (const MaterialStack& m : got) add_material(vault, m.resource_id, m.amount);
        store_->save_materials(s.owner, vault);
    } catch (const std::exception& error) {
        say(std::format("structure {}: its hopper couldn't go to its owner's vault ({})", s.id, error.what()));
        return false;
    }
    return true;
}

bool GameServer::at_network(const Client& client) const {
    const Vec3 me = client.state.position;
    for (const net::MissionTerminal& t : mission_terminals_) {
        if (t.kind != "artisan") continue;
        if (std::hypot(me.x - t.position.x, me.z - t.position.z) <= t.radius + network_reach) return true;
    }
    if (!config_.structures || config_.catalog == nullptr) return false;
    for (const PlacedStructure& s : structures_) {
        const auto it = decor_.find(s.id);
        if (it == decor_.end() || s.state != StructureState::standing || locked_to(s, client.name)) continue;
        for (const StructureItem& i : it->second.items) {
            if (i.container != 0) continue;
            const ItemDef* def = config_.catalog->find(i.item.def_id);
            if (def == nullptr || def->decor_terminal != "network") continue;
            const Vec3 at = place_point(s.placement, i.position);
            if (std::hypot(me.x - at.x, me.z - at.z) <= placed_network_reach && std::abs(me.y - at.y) < 3) return true;
        }
    }
    return false;
}

std::pair<double, double> GameServer::grid_of(uint64_t owner) const {
    double supply = 0, demand = 0;
    if (!config_.structures) return {0, 0};
    const int64_t now = unix_now();
    for (const PlacedStructure& s : structures_) {
        if (s.owner != owner || s.state != StructureState::standing || !s.installation.running) continue;
        const StructureType& t = config_.structures->types()[size_t(s.type)];
        if (!installation_kind(t.kind)) continue;
        const ResourceDef* spawn = installation_spawn(s);
        if (spawn == nullptr || (spawn->spawned() && now >= spawn->ends)) continue;
        if (s.owner != 0 && maintenance_rate(s) > 0 && s.pool <= 0) continue;
        if (t.kind == StructureKind::generator) {
            supply += installation_rate(t, s) *
                      resource_concentration(*spawn, s.placement.position.x, s.placement.position.z);
        } else if (hopper_total(s.installation) < hopper_capacity(t, s.grade)) {
            demand += t.power;
        }
    }
    return {supply, demand};
}

void GameServer::installation_detail(net::StructureDetail& d, const PlacedStructure& s, const Client& client) const {
    if (!config_.structures) return;
    const StructureType& t = config_.structures->types()[size_t(s.type)];
    if (!installation_kind(t.kind)) return;
    const InstallationState& st = s.installation;
    const int64_t now = unix_now();
    const ResourceDef* spawn = installation_spawn(s);
    d.can_collect = d.can_manage ||
                    std::find(s.hoppers.begin(), s.hoppers.end(), client.name) != s.hoppers.end();
    d.resource = st.resource;
    d.running = st.running;
    d.status = installation_status(s, t, spawn, maintenance_rate(s), now);
    const double concentration =
        spawn != nullptr ? resource_concentration(*spawn, s.placement.position.x, s.placement.position.z) : 0;
    d.concentration = float(concentration);
    const CitySpecialization* farming = specialization_at(s.placement.position, "farming_community");
    d.rate = float(installation_rate(t, s) * concentration * (farming != nullptr ? 1.0 + farming->value : 1.0));
    d.power = float(st.power);
    d.power_draw = float(t.power);
    d.powered = float(st.powered);
    d.hopper_capacity = float(hopper_capacity(t, s.grade));
    d.spawn_ends_in = spawn != nullptr && spawn->spawned()
                          ? int32_t(std::clamp<int64_t>(spawn->ends - now, 0, INT32_MAX))
                          : -1;
    if (d.can_collect) {
        for (const HopperStack& h : st.hopper) {
            if (d.hopper.size() >= net::max_hopper_entries) break;
            d.hopper.push_back({h.resource, float(h.amount)});
        }
    }
    if (d.can_manage) {
        d.hoppers = s.hoppers;
        const auto [supply, demand] = grid_of(s.owner);
        d.grid_supply = float(supply);
        d.grid_demand = float(demand);
    }
}

void GameServer::installation_choices(net::StructureDetail& d, const PlacedStructure& s) const {
    if (!config_.structures) return;
    const StructureType& t = config_.structures->types()[size_t(s.type)];
    if (!installation_kind(t.kind)) return;
    const int64_t now = unix_now();
    std::vector<std::pair<double, const ResourceDef*>> found;
    for (const ResourceDef* r : planet_resources()) {
        if (!installation_takes(t, *r) || (r->spawned() && now >= r->ends)) continue;
        found.emplace_back(resource_concentration(*r, s.placement.position.x, s.placement.position.z), r);
    }
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (const auto& [c, r] : found) {
        if (d.choices.size() >= net::max_structure_choices) break;
        d.choices.push_back(r->id);
        d.choice_concentration.push_back(float(c));
    }
}

std::string GameServer::installation_action(Client& client, GameServer& home, PlacedStructure& s,
                                            const net::StructureRequest& request, std::string& message) {
    using A = net::StructureRequest;
    const StructureType& t = home.config_.structures->types()[size_t(s.type)];
    if (!installation_kind(t.kind)) return "That isn't an installation.";
    const bool owner = s.owner != 0 && s.owner == client.character;
    const bool admin = owner || std::find(s.admins.begin(), s.admins.end(), client.name) != s.admins.end();
    const bool collector =
        admin || std::find(s.hoppers.begin(), s.hoppers.end(), client.name) != s.hoppers.end();
    InstallationState& st = s.installation;
    const int64_t now = unix_now();
    switch (request.action) {
    case A::collect: {
        if (!collector) return "Only its owner, admins and Hopper list collect from it.";
        bool near = false;
        if (&home == this) {
            const StructureBox b = structure_box(t, s.placement);
            const Vec3 me = client.state.position;
            const double dx = std::max({b.min_x - me.x, 0.0, me.x - b.max_x});
            const double dz = std::max({b.min_z - me.z, 0.0, me.z - b.max_z});
            near = std::hypot(dx, dz) <= installation_reach;
        }
        if (!near && !at_network(client)) {
            return "Collect at a Harvester Network terminal (every town's artisan terminals, or one placed in a "
                   "house) or by the installation.";
        }
        double left = request.amount > 0 ? double(request.amount) : 1e18;
        std::string got;
        int64_t total = 0;
        std::vector<HopperStack> stacks = st.hopper;
        for (const HopperStack& h : stacks) {
            if (!request.text.empty() && h.resource != request.text) continue;
            const int64_t n = int64_t(std::floor(std::min(left, h.amount) + 1e-6));
            if (n <= 0) continue;
            hopper_add(st, h.resource, -double(n));
            add_material(client.materials, h.resource, n);
            left -= double(n);
            total += n;
            const ResourceDef* r = config_.crafting ? config_.crafting->find_resource(h.resource) : nullptr;
            got += std::format("{}{} {}", got.empty() ? "" : ", ", n, r ? r->name : h.resource);
        }
        if (total == 0) return "There's no whole unit in its hopper to collect.";
        save_materials(client);
        ++client.crafting_rev;
        client.crafting_sync_tick = 0;
        message = std::format("Collected {} into your Material Vault.", got);
        return {};
    }
    case A::deposit_power: {
        if (t.kind != StructureKind::harvester || t.power <= 0) return "Only harvesters take power.";
        const ResourceDef* r = config_.crafting ? config_.crafting->find_resource(request.text) : nullptr;
        if (r == nullptr || r->category != ResourceCategory::energy) return "Choose energy from your Material Vault.";
        const int64_t have = material_amount(client.materials, r->id);
        const int64_t room = int64_t(std::floor(max_installation_power - st.power));
        const int64_t n = std::min({request.amount > 0 ? request.amount : have, have, room});
        if (have <= 0) return std::format("You have no {}.", r->name);
        if (n <= 0) return "Its power is full.";
        add_material(client.materials, r->id, -n);
        save_materials(client);
        ++client.crafting_rev;
        client.crafting_sync_tick = 0;
        st.power += double(n);
        message = std::format("{} units of {} deposited: {} power, {} hours at full draw.", n, r->name, units(st.power),
                              t.power > 0 ? units(st.power / t.power) : "-");
        return {};
    }
    case A::retarget: {
        if (!admin) return "Only its owner and admins choose what it harvests.";
        const ResourceDef* r = nullptr;
        for (const ResourceDef* p : home.planet_resources()) {
            if (p->id == request.text) r = p;
        }
        if (r == nullptr || !installation_takes(t, *r)) return "It can't harvest that here.";
        if (r->spawned() && now >= r->ends) return "That spawn has ended.";
        if (st.resource == r->id) return std::format("It harvests {} already.", r->name);
        st.resource = r->id;
        const double c = resource_concentration(*r, s.placement.position.x, s.placement.position.z);
        message = std::format("It harvests {} now ({:.0f}% here){}.", r->name, c * 100,
                              st.running ? "" : ": start it to begin");
        return {};
    }
    case A::start:
        if (!admin) return "Only its owner and admins start it.";
        if (st.running) return "It's running already.";
        if (st.resource.empty()) return "Choose a spawn for it first.";
        st.running = true;
        message = "It's running.";
        return {};
    case A::stop:
        if (!admin) return "Only its owner and admins stop it.";
        if (!st.running) return "It's stopped already.";
        st.running = false;
        message = "It's stopped.";
        return {};
    default:
        return "The terminal doesn't do that.";
    }
}

} // namespace swbfo::core
