// Joins a game server as a player for a few seconds and reports what it saw:
// whether it was let in, the round trip, snapshots, and who else is about. A
// quick check that a deployed server is reachable and running (docs/BACKEND.md).
//
//   swbfo_probe <address:port> --bake <prefix> [--name <name>] [--seconds <n>] [--token-file <file>]
//               [--queue <team> --battlefields <dir>] [--still] [--trace <file.csv>]
//               [--impair <latency ms> <jitter ms> <loss %>]
//
// --bake is the terrain the server's first planet runs on (e.g.
// game/imported_assets/terrain/tatooine): the client predicts its movement
// against it, as the game does. The character stands still. Exit code 0 if it
// connected and received snapshots, 1 if not, 2 on bad arguments.
//
// --queue plays a battle instead: standing at a battle terminal (start the
// server with --spawn at one), it queues for that team, follows the hub's
// transfer into the match (its battlefield from --battlefields, as the game
// finds it), spawns and walks in circles, and every 5 s prints the server's
// corrections of its movement: what a player feels as being jerked around.
//
// --still stands there instead. --trace <file.csv> writes, every frame of a
// battle, everyone as drawn ("d,time,render tick,newest tick,id,x,y,z,life")
// and each new snapshot's samples ("s,time,tick,tick,id,x,y,z,life"): how the
// others move, to look for bots darting, stalling or snapping back.
// --impair <latency ms> <jitter ms> <loss %> plays over a worse network than
// this one (one way, both directions).

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>

#include "swbfo/core/client.h"
#include "swbfo/core/conquest.h"
#include "swbfo/core/net/link.h"
#include "swbfo/core/net/protocol.h"
#include "swbfo/core/net/udp.h"
#include "swbfo/core/world.h"

namespace {

const char* status_name(swbfo::core::GameClient::Status status) {
    using S = swbfo::core::GameClient::Status;
    switch (status) {
    case S::connecting: return "connecting";
    case S::connected: return "connected";
    case S::refused: return "refused";
    case S::timed_out: return "timed out";
    case S::disconnected: return "disconnected";
    case S::transferring: return "transferring";
    }
    return "?";
}

int usage() {
    std::cerr << "usage: swbfo_probe <address:port> --bake <prefix> [--name <name>] [--seconds <n>] [--token-file <file>]\n"
                 "                   [--queue <team> --battlefields <dir>] [--still] [--trace <file.csv>]\n"
                 "                   [--impair <latency ms> <jitter ms> <loss %>]\n";
    return 2;
}

} // namespace

int main(int argc, char** argv) {
    namespace core = swbfo::core;
    if (argc < 2) {
        return usage();
    }
    const auto server = core::net::parse_endpoint(argv[1]);
    if (!server) {
        return usage();
    }
    std::string bake;
    std::string name = "probe";
    std::string join_token;
    std::string battlefields;
    int queue_team = -1;
    double seconds = 10;
    std::string trace_path;
    bool still = false;
    swbfo::core::net::ImpairedLink::Settings impair;
    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--bake" && i + 1 < argc) {
            bake = argv[++i];
        } else if (arg == "--name" && i + 1 < argc) {
            name = argv[++i];
        } else if (arg == "--token-file" && i + 1 < argc) {
            // A join token from the accounts API, for a server started with --auth.
            std::ifstream in(argv[++i]);
            std::getline(in, join_token);
        } else if (arg == "--seconds" && i + 1 < argc) {
            seconds = std::atof(argv[++i]);
        } else if (arg == "--queue" && i + 1 < argc) {
            queue_team = std::atoi(argv[++i]);
        } else if (arg == "--battlefields" && i + 1 < argc) {
            battlefields = argv[++i];
        } else if (arg == "--trace" && i + 1 < argc) {
            trace_path = argv[++i];
        } else if (arg == "--still") {
            still = true;
        } else if (arg == "--impair" && i + 3 < argc) {
            // A worse network than this one: one-way latency and jitter in ms, loss in percent.
            impair.latency = std::atof(argv[++i]) / 1000;
            impair.jitter = std::atof(argv[++i]) / 1000;
            impair.loss = std::atof(argv[++i]) / 100;
        } else {
            return usage();
        }
    }
    if (bake.empty() || (queue_team >= 0 && battlefields.empty())) {
        return usage();
    }

    try {
        const auto world = core::load_world(bake);
        core::net::UdpLink udp;
        const auto began = std::chrono::steady_clock::now();
        core::net::ImpairedLink link(udp, impair, [began] {
            return std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
        });
        core::ClientConfig config;
        config.server = *server;
        config.name = name;
        config.join_token = join_token;
        // The game's way of following a hub's transfers (SwbfoClient::start).
        auto find_battlefield = [dir = battlefields](const std::string& id) -> std::optional<core::Battlefield> {
            if (dir.empty() || id.find_first_of("/\\.") != std::string::npos) {
                return std::nullopt;
            }
            return core::load_battlefield_id(std::filesystem::path(dir), id);
        };
        auto find_world = [](const core::Battlefield& field) -> std::shared_ptr<const core::World> {
            return field.terrain.empty() ? nullptr : core::load_world(field.terrain);
        };
        core::ClientSession session(link, *world, config, find_battlefield, find_world);

        std::cout << std::format("swbfo_probe: protocol {}, joining {} as {}\n", core::net::protocol_version,
                                 server->to_string(), name);
        const auto start = std::chrono::steady_clock::now();
        auto elapsed = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(); };
        bool reported = false;
        bool queued = false;
        int generation = 0;
        uint32_t snapshots = 0, corrections = 0;  // over this client's life, at the last report
        double next_report = 5;
        std::ofstream trace;
        if (!trace_path.empty()) {
            trace.open(trace_path);
        }
        uint32_t traced_tick = 0;
        while (elapsed() < seconds) {
            core::GameClient& client = session.client();
            core::GameClient::Controls controls;
            if (queue_team >= 0 && session.generation() > 0 && client.alive() && !still) {
                controls.forward = 1;  // in circles: about a turn every 6 s
                controls.yaw = std::fmod(elapsed(), 6.0) / 6.0 * 2 * 3.14159265358979;
            }
            client.set_input(controls);
            session.update(elapsed());
            core::GameClient& now_client = session.client();  // (a transfer replaces it)
            const auto status = now_client.status();
            if (session.generation() != generation) {
                generation = session.generation();
                snapshots = corrections = 0;
                std::cout << std::format("[{:6.2f}] transferred (generation {})\n", elapsed(), generation);
            }
            if (status == core::GameClient::Status::connected && !reported) {
                std::cout << std::format("[{:6.2f}] connected: entity {}, character {}, {} Hz\n", elapsed(),
                                         now_client.entity_id(), now_client.character_id(), now_client.tick_rate());
                reported = true;
            }
            for (const core::ChatLine& line : now_client.take_chat()) {
                if (line.from.empty() && line.kind == core::ChatKind::global) {  // the system's (a restart's warning)
                    std::cout << std::format("[{:6.2f}] chat: * {}\n", elapsed(), line.text);
                }
            }
            if (queue_team >= 0 && status == core::GameClient::Status::connected) {
                if (generation == 0 && now_client.spawned() && !queued) {
                    now_client.queue(queue_team);  // the client asks until the server's status shows it
                    queued = true;
                } else if (generation > 0 && !now_client.alive() && now_client.match()) {
                    // At a post of our own (the game's spawn screen picks one).
                    const auto& posts = now_client.match()->posts;
                    for (size_t i = 0; i < posts.size(); ++i) {
                        if (posts[i].owner == now_client.self().team) {
                            now_client.request_spawn(0, int(i));
                            break;
                        }
                    }
                }
            }
            if (trace && generation > 0 && now_client.latest_tick() > 0) {
                // Each frame: everyone as drawn, and their newest sample as it came.
                const double t = elapsed();
                for (const auto& r : now_client.remotes()) {
                    trace << std::format("d,{:.4f},{:.3f},{},{},{:.3f},{:.3f},{:.3f},{}\n", t, now_client.render_tick(),
                                         now_client.latest_tick(), r.id, r.state.position.x, r.state.position.y,
                                         r.state.position.z, int(r.life));
                }
                if (now_client.latest_tick() != traced_tick) {
                    traced_tick = now_client.latest_tick();
                    for (const auto& [tick, r] : now_client.newest_samples()) {
                        if (tick == traced_tick) {
                            trace << std::format("s,{:.4f},{},{},{},{:.3f},{:.3f},{:.3f},{}\n", t, tick, traced_tick,
                                                 r.id, r.state.position.x, r.state.position.y, r.state.position.z,
                                                 int(r.life));
                        }
                    }
                }
            }
            if (elapsed() >= next_report) {
                next_report += 5;
                const auto stats = now_client.stats();
                const auto& match = now_client.match();
                std::cout << std::format("[{:6.2f}] {}{}: {} snapshots, {} corrections, rtt {:.0f} ms\n", elapsed(),
                                         status_name(status),
                                         match ? (match->phase == core::Phase::warmup ? " (warmup)"
                                                  : match->phase == core::Phase::live ? " (live)"
                                                                                      : " (over)")
                                               : "",
                                         stats.snapshots - snapshots, stats.corrections - corrections,
                                         stats.rtt * 1000);
                snapshots = stats.snapshots;
                corrections = stats.corrections;
                if (generation > 0 && match) {
                    std::string owners;
                    for (const auto& post : match->posts) {
                        owners += std::to_string(post.owner) + " ";
                    }
                    std::cout << std::format("         team {}, {}, posts' owners: {}\n", now_client.self().team,
                                             now_client.alive() ? "alive" : "waiting to spawn", owners);
                }
            }
            if (status == core::GameClient::Status::refused || status == core::GameClient::Status::timed_out ||
                status == core::GameClient::Status::disconnected) {
                break;
            }
            if (!session.error().empty()) {
                std::cout << "transfer failed: " << session.error() << "\n";
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        core::GameClient& client = session.client();
        const auto stats = client.stats();
        std::cout << std::format("status {}{}; {} snapshots, rtt {:.0f} ms, {} corrections, {} others in view\n",
                                 status_name(client.status()),
                                 client.refusal().empty() ? "" : " (" + client.refusal() + ")", stats.snapshots,
                                 stats.rtt * 1000, stats.corrections, client.remotes().size());
        const bool ok = reported && stats.snapshots > 0;
        client.disconnect();
        for (int i = 0; i < 10; ++i) {  // let the goodbye go out
            client.update(elapsed());
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return ok ? 0 : 1;
    } catch (const std::exception& e) {
        std::cerr << "swbfo_probe: " << e.what() << "\n";
        return 1;
    }
}
