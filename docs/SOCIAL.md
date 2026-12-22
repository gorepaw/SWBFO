# Friends and ignores

A friends list and an ignore list, kept per character (bug report 211). Both are chat commands; friends who have each other also show on the map. Code: `core/src/server_social.cpp`, the lists in `GroupRoster` (`core/include/swbfo/core/groups.h`), the chat filter in `ChatChannel::since_for` (`core/src/chat.cpp`), the map in `game/scenes/hub_ui.gd` (`map_friends`) and `game/ui/world_map_screen.gd`. Tests: `core/tests/social_test.cpp`, `game/tests/world_map_friends_test.gd`.

## Commands

| Command | Aliases | Does |
|---|---|---|
| `/friend <name>` | `/addfriend`, `/befriend` | Adds a friend. Alone, lists your friends. |
| `/unfriend <name>` | `/removefriend`, `/delfriend` | Takes a friend off. |
| `/friends` | `/friendlist`, `/friendslist` | Lists your friends: online first, with their planet ("a battle" in a queued one), "on your map" for those shown there, "hasn't added you" for one-way friends online, and "offline". |
| `/ignore <name>` | `/addignore` | Ignores a player. Alone, lists whom you ignore. |
| `/unignore <name>` | `/removeignore` | Stops ignoring them. |
| `/ignores` | `/ignorelist`, `/ignored` | Lists whom you ignore. |

- **Names** are character names, in any case. The character must exist (online, or saved on the server), but needn't be online. You can't add yourself.
- **Caps:** 100 friends and 100 ignored. A full list says so; take someone off first.
- **Friends are one-way.** No request or approval: adding someone puts them on your list. If they're online (and not ignoring you), they're told "<you> added you as a friend. /friend <you> to see each other on the map."
- **The lists exclude each other.** Friending someone you ignore stops ignoring them; ignoring a friend takes them off your friends.
- **Saved** with the character in the server's database (table `character_social`: owner, list, order, name; created where it's missing, as `character_extras` is). One roster for the whole process holds every online player's lists, so a whisper from another planet is checked against the lists of the player it's to.
- `/help` lists the commands.

## Ignore

What the server doesn't send you from a player you ignore:

- Their chat to everyone, `/say` and `/yell` (and so no chat bubble over them), `/me` and emotes (including one done at you), `/g` group chat, and whispers. The system's lines (notices, who came online) and the echo of your own whispers to them still come.
- Their whispers and group invites are refused at the server: they read "<you> is ignoring you." An invite of theirs already waiting goes when you ignore them.
- You can't whisper or invite someone you ignore either: "You're ignoring <name>: /unignore <name> first."

Groups have no other requests (Sabacc is joined at a table, there's no trade or duel request), and trip offers come from your own group's leader, so nothing else needs blocking. What an ignored player does in the world (their body, an emote's animation) still shows.

## Friends on the map

A friend shows on the map (M), as a pink diamond with their name over it, listed first under **Friends** however far, and as a pink dot on the radar within its reach, when all of these hold:

1. **You're friends both ways.** Each has the other on their friends list. Mutual is the consent rule: in an open PvP world, nobody is tracked by someone they haven't added back.
2. **You're on the same server's open world:** the same planet, or the same instance. A friend on another planet is listed with that planet, never with a place on it.
3. **Not in a queued battle.** A queued battle's server never sends friends' places, even to friends in the same battle: they may be on opposite teams, and the battle's own HUD shows teammates.
4. **They're not cloaked.**
5. **Neither of you could hurt the other just then:** PvP-flagged for opposing sides, fighting on opposing sides of a city battle, or a bounty between you. Being able to fight each other hides both.

Only the player who friended someone gets that friend's place, and only while these hold. The server rebuilds each player's list (`SocialSync`) every second and whenever anyone's lists or whereabouts change, places rounded to the metre so a friend standing still isn't sent again. The map takes friends' places when it opens.

## Wire

`SocialSync` (server to client, resent until a `SocialAck` with its revision): your friends (name, where, mutual, shown, and x z when shown) and whom you ignore. Protocol 149 added it. `SwbfoClient.get_social()` gives it to scripts.
