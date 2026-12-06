# Awards

Battlefront II's awards: medals earned in a battle, within one life, that count toward each medal's career level. The Quest Log's **Statistics** tab shows a character's career next to them. Code: `core/awards.h` (the table, a life's progress, levels, the career), `core/src/server_awards.cpp` (in a match), `game/ui/quest_screen.gd` (the tab).

## The medals

Names, what earns them and how many are Battlefront II's own, read from the player's install: its localization (`game.awards.medal.*`, `game.awards.medalinfo.*`) and its career screen's script (`ifs_careerstats` in `common.lvl`, decoded with `tools/assets/bf2_lua.py`), which lists the medals in this order with these thresholds. Battlefront II's own tip ("a sniper that lands six head shots ... Marksman") agrees.

| Medal | Within one life | Battlefront II's award | Here |
|---|---|---|---|
| Gunslinger | 6 pistol kills | Precision Pistol | the medal (the weapon is sold) |
| Demolition | 4 launcher hits on enemy vehicles | Remote Rockets | the medal (the weapon is sold) |
| Regulator | 8 shotgun kills | Flechette Shotgun | the medal (the weapon is sold) |
| Guardian | 24 points | Damage Reduction | damage taken ×0.8 until you fall |
| Frenzy | 12 blaster rifle kills | Elite Rifle | the medal (the weapon is sold) |
| Technician | take an enemy vehicle | Vehicle Regen | your vehicle repairs 2% of its hull a second until you fall |
| Marksman | 6 sniper rifle headshots | Beam Rifle | the medal (the weapon is sold) |
| Endurance | 12 points | Energy Regen | energy regenerates ×2 until you fall |
| War Hero | 36 points | Damage Increase | damage dealt ×1.2 until you fall |

- **The award weapons stay vendor items.** Earning a weapon medal never hands out its weapon: the award weapons are blueprints at each faction's quartermaster, as in [Crafting](CRAFTING.md) and [Weapons](WEAPONS.md).
- Each medal is earned at most once a life; dying starts every count over and ends the bonuses (they're timed effects that last the life, cleared at death).
- Medals are earned in battles only (not the open world), by players and bots alike, against the other side only.
- Battlefront II's ninth name, **Tinker**, has no award, description or row on its career screen (cut from the game), so it isn't here.
- Weapons by archetype: pistols are `pistol` and `scatter_pistol`; blaster rifles `rifle_auto` and `carbine_burst`; shotguns `scatter`; sniper rifles `sniper`; launchers `heavy_launcher`. Kills from a vehicle's guns count for points only.
- **Demolition:** Battlefront II counts rocket *critical* hits on a vehicle; vehicles here have no weak spots, so every direct launcher hit on an enemy-held vehicle counts.
- **Technician:** Battlefront II's engineers slice into enemy vehicles. Here an empty vehicle of the other side can be driven off by anyone, so getting into the driver's seat of one counts.

Battlefront II's career table also has a second, smaller column ({6, 4}, {4, 3}, ... {36, 27}); what it was for isn't in the data, and it isn't used.

## Points

Battlefront II's scoring isn't in its data (ASSUMPTION): 2 points for an enemy killed, 2 for a command post captured or neutralized while standing on it (or a flag captured), 2 for an enemy vehicle destroyed (one nobody holds gives none). Points count only while alive.

## Career levels

A medal's career level is how many times it was earned: **Green**, **Veteran** at 4 (Battlefront II's tip: "After four points are earned a special bonus will be awarded"), **Elite** at 16 and **Legendary** at 64 (ASSUMPTION: Battlefront II's Elite and Legendary counts aren't in its data). The levels are standing only: Battlefront II's Veteran and Legendary perks (spawning with the award, keeping it in single player) would hand out the award weapons, which stay vendor items here.

## Career and the Statistics tab

The hub records each battle's part in its players' careers along with the battle's rewards (`GameServer::record_career`), finished or left early. The career is one character extra, `career`, as `key=value` pairs:

- `matches`, `wins`, `losses`, `draws`, `left`
- `kills`, `deaths`, `captures`, `headshots` (headshot hits on enemy soldiers), `vehicles` (enemy vehicles destroyed), `points`
- `best_points` (most points in one life), `best_streak` (most kills in one life)
- `medals`, `medal.<id>` (each), `weapon.<item id>` (kills with it; the favorite weapon is the most)

The hub sends it to its player as `CareerSync` (protocol 85) when they join and whenever it changes. The Statistics tab lays it out as Battlefront II's career screen does: three columns (Battles; Combat; the character's own figures, as the dev dashboard tracks them: combat level, experience, credits, bank, faction points, items, quests completed, professions and their experience), then the nine Career Medals in its two columns, five and four, with the times each was earned and its level. Hovering a medal (or clicking it) shows what earns it, what it gives, and how many more the next level takes.

Matches fought before the awards existed aren't in a career (the match telemetry keeps them, by name).
