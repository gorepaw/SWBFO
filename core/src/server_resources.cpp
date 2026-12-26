// Resource spawns (docs/HOUSING.md, Part 3: Deep resources): each planet's
// own, from the resource classes, worked out from the galaxy's seed and the
// clock (resource_spawns), kept in the process's registry and the store so a
// vault stack's stats outlive its spawn; and what clients are told of them.
#include "swbfo/core/server.h"

#include <random>
#include <string>

namespace swbfo::core {

bool GameServer::spawning() const {
    return config_.crafting != nullptr && !config_.crafting->resource_classes().empty() && !config_.planet.empty();
}

uint64_t GameServer::resource_seed() {
    if (resource_seed_) return *resource_seed_;
    uint64_t seed = 0;
    if (store_ != nullptr) {
        const std::string kept = store_->get_extra(0, "resource_seed");
        if (!kept.empty()) {
            try {
                seed = std::stoull(kept);
            } catch (const std::exception&) {
                seed = 0;
            }
        }
    }
    if (seed == 0) {
        std::random_device device;
        seed = (uint64_t(device()) << 32) ^ uint64_t(device());
        if (seed == 0) seed = 1;
        if (store_ != nullptr) store_->set_extra(0, "resource_seed", std::to_string(seed));
    }
    resource_seed_ = seed;
    return seed;
}

std::vector<const ResourceDef*> GameServer::planet_resources() const {
    if (spawning()) return spawns_;
    if (config_.crafting == nullptr) return {};
    return config_.crafting->terrain_resources();
}

std::pair<const ResourceDef*, double> GameServer::resource_here(ResourceCategory category, Vec3 at) const {
    std::vector<const ResourceDef*> by_hand = planet_resources();
    std::erase_if(by_hand, [](const ResourceDef* r) { return r->generator; });
    return best_resource_at(by_hand, category, at.x, at.z);
}

std::pair<const ResourceDef*, double> GameServer::resource_to_extract(ResourceCategory category,
                                                                      const std::string& pinned, Vec3 at) const {
    if (pinned.empty()) return resource_here(category, at);
    for (const ResourceDef* r : planet_resources()) {
        if (r->id == pinned && r->category == category) return {r, resource_concentration(*r, at.x, at.z)};
    }
    return {nullptr, 0.0};
}

void GameServer::refresh_resource_spawns() {
    spawns_ready_ = false;
    update_resource_spawns();
}

void GameServer::update_resource_spawns() {
    if (!spawning()) return;
    const int64_t now = unix_now();
    if (spawns_ready_ && now < spawns_next_) return;
    ResourceRegistry& registry = ResourceRegistry::shared();
    if (!spawns_ready_ && store_ != nullptr && spawns_rev_ == 0) {
        // Every spawn there's been (a harvester's may have ended), with its
        // class's stats and name: those kept before a class had one set.
        for (ResourceDef& def : store_->list_resource_spawns()) {
            if (const ResourceDef* m = config_.crafting->find_resource(def.material()); m != nullptr && m != &def) {
                def.stats = m->stats;
                def.name = m->name;
            }
            registry.add(std::move(def));
        }
    }
    const CraftingBook& book = *config_.crafting;
    const ActiveSpawns active =
        resource_spawns(book.resource_classes(), book.spawn_rules(), resource_seed(), config_.planet, now);
    std::vector<const ResourceDef*> current;
    current.reserve(active.spawns.size());
    for (ResourceDef def : active.spawns) {
        // A slot's id is its seed's, planet's, place's and life's, not its
        // class's: one kept under other rules (before [spawns] Ensure, admin
        // report 298) is another class's. That one stays known (a harvester
        // on it runs out its life) and the slot takes its own id, so the
        // planet has what the rules say now, from the first update after a
        // deploy.
        for (int tries = 0; tries < 8; ++tries) {
            const ResourceDef* was = registry.find(def.id);
            if (was == nullptr || was->class_id == def.class_id) break;
            def.id = resource_spawn_rekeyed(def.id, def.class_id);
        }
        // (One already kept stays as it was kept.)
        const ResourceDef* kept = registry.add(std::move(def)).first;
        if (store_ != nullptr) store_->add_resource_spawn(*kept);
        current.push_back(kept);
    }
    if (current != spawns_ || spawns_rev_ == 0) {
        spawns_ = std::move(current);
        ++spawns_rev_;
        if (spawns_rev_ == 0) spawns_rev_ = 1;
    }
    spawns_next_ = active.next_change > now ? active.next_change : now + 3600;
    spawns_ready_ = true;
}

void GameServer::handle_resource_request(Client& client, const net::ResourceRequest& request) {
    if (config_.crafting == nullptr) return;
    // (At most twice a second: it's answered with the planet's spawns.)
    if (client.resources_asked >= 0.0 && now_ - client.resources_asked < 0.5) return;
    client.resources_asked = now_;
    net::ResourceReply reply;
    reply.active_rev = spawning() ? spawns_rev_ : 1;
    if (request.active_rev != reply.active_rev) {
        reply.has_active = true;
        for (const ResourceDef* r : planet_resources()) {
            if (reply.active.size() >= net::max_resource_active) break;
            reply.active.push_back(*r);
        }
    }
    for (const std::string& id : request.ids) {
        if (reply.infos.size() >= net::max_resource_ids) break;
        if (const ResourceDef* r = config_.crafting->find_resource(id)) reply.infos.push_back(*r);
    }
    link_.send(client.endpoint, net::encode(reply));
}

} // namespace swbfo::core
