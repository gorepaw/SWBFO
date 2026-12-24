# Placement editor

Moving a hub's placed things in the running game, with the change written back to the hub's `.ini` file as a diff to review and commit. This is Tier 1 of the level-editor estimate (2026-12-23). Tier 2 (buildings and props) and Tier 3 (terrain) are not started.

## Who can use it

The editor works only in a developer's own local game. All of the following must hold:

- The server has no accounts (no `auth_key`). On such a server everyone is an admin.
- The player joined from the same machine (loopback).
- The hub's files are inside a git checkout (a folder with `.git` above them). `Hub` installs the editor only then.

A live server has accounts, and a player's install has no `.git`, so the editor is never reachable there. An extra machine joining a local game (on a LAN) is also refused.

## Using it

Type `/edit` in chat to turn it on, and type it again to leave.

Every placed thing within 150 m gets a post, coloured by kind. A person's post also has a pointer showing the way they face. Each post has a label with the thing's name, kind, file and line, such as `[npc] game/hubs/anchorhead.ini:212`. The list refreshes every 3 s, or after you walk 30 m.

| Input | Does |
|---|---|
| Aim + left click | Picks up the marker nearest the crosshair |
| Left click (holding) | Puts it down where the crosshair meets the ground or a building floor (within 300 m) |
| Q / E (holding a person) | Turns them 15° (Shift: 1°) |
| Right click / Esc | Puts back what's held; with nothing held, leaves the editor |

## What it places

Each of these is one section with a `Position = x z` line (Galaxies coordinates):

| Kind | Sections | Takes effect |
|---|---|---|
| Person | `[npc]` (Position, Height, Yaw) | At once: the NPC moves, and so does a quest person's map/marker place |
| Vendor / service | `[vendor]`, `[service]` | At once, on every client's list |
| Mission terminal | `[mission_terminal]` | At once |
| Workbench | `[workbench]` | At once |
| Quartermaster | `[quartermaster]` | At once |
| War Terminal | `[recruiter]` | At once |
| Lair | `[lair]` (spawns files) | Written at once; its creatures come there after a restart |
| Camp | `[camp]` (spawns files) | Written at once; likewise after a restart |

Terminals and services are interaction points. Many stand on a terminal object baked into a building, and moving the point does not move that object. Trainers and similar people are often an `[npc]` and a `[service]` at the same spot, and each one is moved separately.

## What gets written

The server rewrites only the section's own keys:

- `Position` is set, keeping the spacing written after its `=`.
- `Height` is set when the point is on a building floor, and removed when it is on the terrain. This matches how the loader reads it.
- `Yaw` (people only) is set in Galaxies degrees.

Comments, the order of lines, other keys and the file's line endings (CRLF or LF) are all kept. A key that wasn't there goes in after the section's `Position` line. The file is written to a temporary copy and renamed over the original, so a failed write leaves the old file. Nothing in the game moves unless the file was written.

Nothing is committed. Edits show up in `git diff` like any hand edit.

## How it works

- **Sources.** `load_hub` records a `HubSource` for each placed thing: its kind, its index in its list, the file it came from and the section number within that file (`HubConfig::sources`). Hub text is merged before parsing (the hub file, then each `Town =` file), and `load_hub_ini` reports which file each run of sections came from. Spawns files record their own lairs and camps (`WorldSpawns::sources`), and `load_hub` renumbers them after the files before them.
- **Protocol (158).** The client sends `HubEditRequest` (list, or move: kind, index, point, yaw). The server answers with `HubEditReply` (ok, message, and the entries near, nearest first). Each move is broadcast to every client as `HubPlaceMoved`, which patches the client's copy of the Welcome lists and its quest people.
- **Server.** `GameServer::hub_edit` checks who may edit, then calls the hub's editor (`set_hub_editor`). `move_town_place` and `place_npc` update the running lists and entities.
- **Hub.** `Hub::edit_places` (`core/src/hub_editor.cpp`) finds the section, writes it (`edit_ini_section`, `core/src/hub_edit.cpp`), then updates `config_` and the server.
- **Client.** `game/ui/hub_editor.gd` handles the editor mode, with hooks in `game_session.gd` (`/edit`, input and the per-frame update). The bindings are `SwbfoClient.request_hub_edit` and `take_hub_edit_reply`.
- **Tests.** `core/tests/hub_edit_test.cpp` covers:
  - section edits (spacing, inserted and removed keys, line endings, a last line with no ending);
  - point and yaw text;
  - every source of the real Mos Eisley hub, checked against its file;
  - a temporary hub in a fake checkout: listing, moving a person and a service live, a remote client refused, and moves too far away or to unknown places refused.

  `game/tests/hub_editor_live_test.gd` runs the editor in a solo Mos Eisley session, from Anchorhead. Tavin Rook is listed with his file and line, picked up and put down 3 m along, moves on the client, and his Position line changes. He's then moved back and the file's bytes restored. It skips itself if `hubs/anchorhead.ini` has uncommitted changes.

## Left for later

- Town keys that aren't sections: `BattlePost`, `BattleStaging`, `LandingPad`, `Shuttleport`, `CloningFacility`.
- `[trail]` points, `[crowd]` areas, `[zone]` and `[gate]` boxes, NPC routes.
- Moving lairs and camps live, by respawning their creatures.
- Adding or deleting entries (only moves for now). Moving an `[npc]` together with the `[service]` that shares its spot.
- Buildings and props (Tier 2): `[ground]` and the export patches (`tools/swg/building_patch`).
