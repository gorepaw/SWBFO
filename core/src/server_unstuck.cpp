// A way out for a player wedged in the world's collision (admin report 282:
// in the Darklighter cave, a body walked up the drawn rock past its first
// tunnel's edge, and the edge's one-way panel and the void beyond it held it
// there). /unstuck moves them after unstuck_delay seconds standing still and
// out of a fight; and one who keeps trying to move and gets nowhere is moved
// by the server at once. Both only if the server, running the movement,
// finds them really stuck: never a free move through a wall or a locked door.

#include <cmath>
#include <format>

#include "swbfo/core/movement.h"
#include "swbfo/core/server.h"

namespace swbfo::core {

bool GameServer::unstick(Client& client, double reach, double seconds) {
    MoveParams params = client.stats.move;
    fit_move(params, client.body);  // (its own body's walls, as it walks: body.h)
    params.locked_structures = client.locked_structures;  // (doors shut to them stay walls)
    MoveState here = client.state;
    here.grounded = true;
    if (walk_reach(world_, params, here, seconds) >= reach) return false;
    const std::optional<Vec3> spot = unstuck_spot(world_, params, client.state.position);
    if (!spot) return false;
    const Vec3 was = client.state.position;
    client.state.position = *spot;
    client.state.velocity = {};
    client.state.grounded = true;
    client.history.clear();
    ++client.spawn_count;  // clients jump there rather than glide
    say(std::format("{} unstuck from ({:.1f}, {:.1f}, {:.1f}) to ({:.1f}, {:.1f}, {:.1f})", client.name, was.x, was.y,
                    was.z, spot->x, spot->y, spot->z));
    return true;
}

void GameServer::unstuck_command(Client& client) {
    if (client.life != Life::alive) {
        notify(client.entity, "You can't do that now.");
        return;
    }
    if (client.state.vehicle >= 0) {
        notify(client.entity, "Leave your vehicle first.");
        return;
    }
    if (in_combat(client)) {
        notify(client.entity, "Not in a fight. Try again once it's over.");
        return;
    }
    client.unstuck_wait = unstuck_delay;
    client.unstuck_from = client.state.position;
    notify(client.entity, std::format("Hold still: if you're stuck, you'll be moved clear in {:.0f} seconds.",
                                      unstuck_delay));
}

void GameServer::update_unstuck(double dt) {
    for (Client& client : clients_) {
        const bool able = client.life == Life::alive && client.state.vehicle < 0 && !client.bot;
        if (!able) {
            client.unstuck_wait = -1;
            client.pushing_still = 0;
            continue;
        }
        const Vec3 at = client.state.position;
        // /unstuck: still, and out of a fight, for its delay.
        if (client.unstuck_wait >= 0) {
            if (std::hypot(at.x - client.unstuck_from.x, at.z - client.unstuck_from.z) > 1.0 ||
                std::abs(at.y - client.unstuck_from.y) > 2.0 || in_combat(client)) {
                client.unstuck_wait = -1;
                notify(client.entity, "You moved (or were attacked): /unstuck called off.");
            } else if ((client.unstuck_wait -= dt) <= 0) {
                client.unstuck_wait = -1;
                if (unstick(client, unstuck_reach, 2.5)) {
                    client.pushing_still = 0;
                    notify(client.entity, "Moved clear.");
                } else {
                    notify(client.entity,
                           "You don't look stuck: you can walk out of there. (Your rescue beacon, in your "
                           "inventory, takes you to a starport.)");
                }
            }
        }
        // Trying to move and getting nowhere: the server looks once a while.
        if (client.pushing && client.state.grounded &&
            std::hypot(at.x - client.stuck_at.x, at.z - client.stuck_at.z) < 0.3) {
            client.pushing_still += dt;
        } else if (!client.pushing || std::hypot(at.x - client.stuck_at.x, at.z - client.stuck_at.z) >= 0.3) {
            client.pushing_still = 0;
            client.stuck_at = at;
        }
        if (client.pushing_still >= auto_unstuck_time) {
            client.pushing_still = 0;
            client.stuck_at = at;
            if (unstick(client, auto_unstuck_reach, 1.5)) {
                client.stuck_at = client.state.position;
                notify(client.entity, "You were stuck there: moved clear.");
            }
        }
    }
}

} // namespace swbfo::core
