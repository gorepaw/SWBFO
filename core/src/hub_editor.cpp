// The placement editor's hub side (docs/HUB_EDITOR.md): the hub's placed
// things near an admin, and one moved: its section rewritten in its file
// (Position, Height, a person's Yaw; every other line kept), and the running
// hub's copy moved with it (people and the town lists at once, lairs and
// camps when the server next starts).

#include <algorithm>
#include <cmath>
#include <format>
#include <map>

#include "swbfo/core/hub.h"
#include "swbfo/core/hub_edit.h"

namespace swbfo::core {

namespace {

// Past this, the editor leaves things be: a slip of the mouse a planet off.
constexpr double edit_reach = 300;
// What the list holds: what's this near.
constexpr double list_reach = 150;

double flat(Vec3 a, Vec3 b) { return std::hypot(a.x - b.x, a.z - b.z); }

}  // namespace

std::vector<net::HubEditEntry> Hub::places_near(Vec3 at) const {
    struct Found {
        double distance;
        net::HubEditEntry entry;
        const std::filesystem::path* file;
        size_t section;
    };
    std::vector<Found> found;
    for (const HubSource& src : config_.sources) {
        net::HubEditEntry e;
        e.kind = uint8_t(src.kind);
        e.index = src.index;
        Vec3 p;
        bool known = true;
        const auto take = [&](const auto& list, auto&& name_of) {
            if (src.index >= list.size()) {
                known = false;
                return;
            }
            p = list[src.index].position;
            e.name = name_of(list[src.index]);
        };
        switch (src.kind) {
        case HubPlaceKind::person:
            take(config_.people, [](const HubPerson& h) { return h.name; });
            if (known) {
                e.yaw = float(config_.people[src.index].yaw);
                e.has_yaw = true;
            }
            break;
        case HubPlaceKind::vendor: take(config_.vendors, [](const net::Vendor& v) { return v.name; }); break;
        case HubPlaceKind::mission_terminal:
            take(config_.mission_terminals, [](const net::MissionTerminal& t) { return t.name; });
            break;
        case HubPlaceKind::workbench: take(config_.workbenches, [](const net::Workbench& w) { return w.name; }); break;
        case HubPlaceKind::quartermaster:
            take(config_.quartermasters, [](const net::Quartermaster& q) { return q.name; });
            break;
        case HubPlaceKind::recruiter: take(config_.recruiters, [](const net::Recruiter& r) { return r.name; }); break;
        case HubPlaceKind::lair:
            if (config_.spawns) {
                take(config_.spawns->lairs, [](const LairSpawn& l) { return "lair: " + l.type_id; });
            } else {
                known = false;
            }
            break;
        case HubPlaceKind::camp:
            if (config_.spawns) {
                take(config_.spawns->camps, [](const CampSpawn& c) { return "camp: " + c.name; });
            } else {
                known = false;
            }
            break;
        }
        if (!known) continue;
        const double d = flat(p, at);
        if (d > list_reach) continue;
        // Its height: a Height's (a floor's), else the ground's.
        if (src.kind == HubPlaceKind::person && people_added_ && src.index < people_entities_.size()) {
            if (const auto info = server_.npc_info(people_entities_[src.index])) p.y = info->state.position.y;
        } else if (p.y == 0) {
            p.y = world_.terrain().height_at(p.x, p.z);
        }
        e.position = p;
        found.push_back({d, std::move(e), &src.file, src.section});
    }
    std::sort(found.begin(), found.end(), [](const Found& a, const Found& b) { return a.distance < b.distance; });
    if (found.size() > net::max_hub_edit_entries) found.resize(net::max_hub_edit_entries);
    // Each one's file (the checkout's) and its header's line.
    std::map<std::filesystem::path, std::vector<int>> lines;
    std::vector<net::HubEditEntry> out;
    for (Found& f : found) {
        auto it = lines.find(*f.file);
        if (it == lines.end()) {
            std::vector<int> headers;
            try {
                headers = ini_header_lines(read_file_text(*f.file));
            } catch (const std::exception&) {
            }
            it = lines.emplace(*f.file, std::move(headers)).first;
        }
        if (f.section >= 1 && f.section <= it->second.size()) f.entry.line = uint32_t(it->second[f.section - 1]);
        std::error_code ec;
        const std::filesystem::path relative = std::filesystem::relative(*f.file, edit_root_, ec);
        f.entry.file = (ec || relative.empty() ? f.file->filename() : relative).generic_string();
        out.push_back(std::move(f.entry));
    }
    return out;
}

net::HubEditReply Hub::edit_places(const GameServer::HubEditCaller& caller, const net::HubEditRequest& request) {
    net::HubEditReply reply;
    reply.serial = request.serial;
    if (request.action == net::HubEditRequest::list) {
        reply.ok = true;
        reply.entries = places_near(caller.position);
        return reply;
    }
    const auto kind = HubPlaceKind(request.kind);
    const auto src = std::find_if(config_.sources.begin(), config_.sources.end(), [&](const HubSource& s) {
        return s.kind == kind && s.index == request.index;
    });
    if (src == config_.sources.end()) {
        reply.message = "That isn't written in any of this hub's files.";
        reply.entries = places_near(caller.position);
        return reply;
    }
    const Vec3 to = request.position;
    if (flat(to, caller.position) > edit_reach) {
        reply.message = std::format("That's over {:.0f} m from you.", edit_reach);
        reply.entries = places_near(caller.position);
        return reply;
    }
    // On a building's floor (Height = it), or the terrain (no Height).
    const World::Ground ground = world_.ground_at(to.x, to.z, to.y + 0.5, 0.5);
    const bool floor = ground.on_floor && ground.height > -1e8;
    std::vector<IniKeyEdit> edits{{"Position", galaxies_point_text(to)}};
    edits.push_back({"Height", floor ? std::optional<std::string>(height_text(ground.height)) : std::nullopt});
    if (hub_place_has_yaw(kind)) edits.push_back({"Yaw", galaxies_yaw_text(request.yaw)});
    // The file first: if it can't be written, nothing moves.
    std::string name;
    try {
        const std::string text = read_file_text(src->file);
        write_file_text(src->file, edit_ini_section(text, src->section, edits));
    } catch (const std::exception& error) {
        reply.message = std::format("Not written: {}", error.what());
        reply.entries = places_near(caller.position);
        return reply;
    }
    // The running hub's copy (y as the loader keeps it: the Height, or 0).
    Vec3 kept{to.x, floor ? ground.height : 0.0, to.z};
    bool later = false;  // (lairs and camps: their creatures come there after a restart)
    switch (kind) {
    case HubPlaceKind::person: {
        HubPerson& person = config_.people[src->index];
        person.position = kept;
        person.yaw = request.yaw;
        name = person.name;
        if (people_added_ && src->index < people_entities_.size()) {
            server_.place_npc(people_entities_[src->index], Vec3{to.x, floor ? ground.height : to.y, to.z},
                              request.yaw);
        }
        break;
    }
    case HubPlaceKind::vendor:
        config_.vendors[src->index].position = kept;
        name = config_.vendors[src->index].name;
        server_.move_town_place(kind, src->index, kept);
        break;
    case HubPlaceKind::mission_terminal:
        config_.mission_terminals[src->index].position = kept;
        name = config_.mission_terminals[src->index].name;
        server_.move_town_place(kind, src->index, kept);
        break;
    case HubPlaceKind::workbench:
        config_.workbenches[src->index].position = kept;
        name = config_.workbenches[src->index].name;
        server_.move_town_place(kind, src->index, kept);
        break;
    case HubPlaceKind::quartermaster:
        config_.quartermasters[src->index].position = kept;
        name = config_.quartermasters[src->index].name;
        server_.move_town_place(kind, src->index, kept);
        break;
    case HubPlaceKind::recruiter:
        config_.recruiters[src->index].position = kept;
        name = config_.recruiters[src->index].name;
        server_.move_town_place(kind, src->index, kept);
        break;
    case HubPlaceKind::lair:
        if (config_.spawns && src->index < config_.spawns->lairs.size()) {
            LairSpawn& lair = config_.spawns->lairs[src->index];
            lair.position = {to.x, 0, to.z};
            lair.height = floor ? std::optional<double>(ground.height) : std::nullopt;
            name = "the " + lair.type_id + " lair";
        }
        later = true;
        break;
    case HubPlaceKind::camp:
        if (config_.spawns && src->index < config_.spawns->camps.size()) {
            CampSpawn& camp = config_.spawns->camps[src->index];
            camp.position = {to.x, 0, to.z};
            camp.height = floor ? std::optional<double>(ground.height) : std::nullopt;
            name = "the " + camp.name + " camp";
        }
        later = true;
        break;
    }
    std::error_code ec;
    const std::filesystem::path relative = std::filesystem::relative(src->file, edit_root_, ec);
    const std::string file = (ec || relative.empty() ? src->file.filename() : relative).generic_string();
    say(std::format("editor: {} moved {} to {} ({}, section {})", caller.name, name, galaxies_point_text(to), file,
                    src->section));
    reply.ok = true;
    reply.message = std::format("{} moved to {}{}{}: {}.", name, galaxies_point_text(to),
                                floor ? std::format(", height {}", height_text(ground.height)) : "",
                                later ? " (its creatures come there when the server next starts)" : "", file);
    reply.entries = places_near(caller.position);
    return reply;
}

}  // namespace swbfo::core
