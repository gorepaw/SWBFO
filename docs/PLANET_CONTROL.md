# Planet Control, Battle Reputation and Effects on the HUD

Bug report 127 (2026-12-19), the owner's request in three parts:

1. City battles earn Faction Points; they should also earn a set amount of faction reputation.
2. The side that wins a city battle controls the planet until another side wins one there. Each planet gives the side that holds it its own buff, everywhere in the galaxy, until it changes hands.
3. The HUD shows what each buff and debuff does, not just its name: icons for what effects touch and for status conditions, Galaxies' own where it has them.

Anything marked **proposal** is a number of ours, to tune in play and with `swbfo_balance`. City battles themselves: [City Battles](CITY_BATTLES.md).

---

## 1. Reputation from city battles

Everyone who fought (2 minutes in the area, as for Faction Points) earns, with the side they fought for:

| Place | Faction Points (bug report 43) | Reputation **proposal** |
|---|---|---|
| 1st (the winner) | 500 | 500 |
| 2nd, 3rd, 4th | 300, 200, 100 | 300, 200, 100 |
| No winner (abandoned) | 100 | 100 |

- Reputation matches the Faction Points by place (bug report 225; it was 500 for the win and 300 for the rest). A Faction Points gain (an Entertainer's inspiration) still changes only the points.
- Half of it comes off the side's enemy (the Rebellion's is the Empire, the Republic's the Separatists), as all faction standing does (`earn_faction_standing`).
- Before, a battle gave reputation equal to its Faction Points (400 to 100) and the message named only the points. Now the end-of-battle message names both, and the new tier when it changes: "You earned 500 Faction Points and 500 reputation with the Rebellion (now Friendly) for 1st place."
- At 100 to 500 a battle, Friendly (3,000) takes 6 to 30 battles, Honored (9,000) 18 to 90, Exalted (42,000) 84 to 420. Faction missions give 40 a tier.
- Code: `city_reputation_reward` (planet_control.h), used in `city_battle_events` (server_city_battle.cpp).

## 2. Planet control

- **Who holds a planet:** the last side to win a city battle there. It holds it until another side wins one; winning again keeps it (held since it was first taken). A battle abandoned with no winner changes nothing. Before a planet's first battle, no one holds it.
- **Kept with the world:** each planet's holder is saved in the server's store as world state, the way bazaar listings and posted bounties are (the extra `planet_control:<planet>` of character 0: side and since when). A restart keeps it.
- **Galaxy-wide:** every planet's server reads every planet's holder (`Galaxy::control`, through each server's `galaxy_control`), once a second. Instances (dungeons) read it too. Queued battles never do: a match is the same for both sides.
- **Who gets the buff:** players whose side holds the planet, wherever they are: those flagged for it (a quartermaster's or a battle's flag), else unflagged players whose highest reputation of the four sides is that side's, at Friendly (3,000) or better (`planet_buff_side`). One side at a time: a player Friendly with the Empire and flagged for the Republic gets the Republic's. Bots get none, so a planet's holder doesn't snowball its next battles through its bots. **proposal**
- **How it applies:** a timed effect per planet held (`planet:<planet>`, named "Dune Racers (Tatooine)"), with no time shown, matched every second (`match_planet_buffs`): added when a player's side holds the planet, removed when it changes hands or the player's side changes. Effects end at a death as all effects do; the buffs are back within a second of the respawn.
- **Told to everyone:** when a planet changes hands, every player in the galaxy is told: "The Empire now holds Tatooine: its players get Dune Racers (+5% vehicle speed) across the galaxy until another side wins a battle there."
- **Admins:** `/citybattle hold <side>` (1-4, a name, or none) sets this planet's holder, to try it.

### The buffs **proposal**

One stat each, each about the size of a single trainer perk tier, so holding several planets adds up to something felt without any one planet deciding fights. All of them hold anywhere, in the open world and instances.

| Planet | Buff | What it does | Why this planet |
|---|---|---|---|
| Tatooine | Dune Racers | +5% vehicle speed | Podracing, landspeeders in the Dune Sea |
| Naboo | Gungan Shield Lore | +5% shield capacity | The Gungans' energy shields |
| Corellia | Corellian Munitions | -10% ammo use (every tenth shot or throw free; until 2026-12-27 +10% ammunition carried) | Corellia's arms makers |
| Talus | Kahmurra Biogenetics | +5% healing received | Kahmurra's biogenetic research |
| Rori | Swamp Remedies | Debuffs on you 5% shorter | Swamp folk cures |
| Dantooine | Plains Runners | +5% stamina recovery | The open plains |
| Lok | Nym's Blast Plating | 3% less explosive damage | Nym's pirates and their armories |
| Yavin 4 | Jungle Scouts | Creatures and outlaws notice you 10% nearer | The Rebel base's jungle scouts |
| Endor | Shield Generator Crews | Shields recharge 5% faster | The shield generator bunker |
| Dathomir | Nightsister Wards | 3% less electric damage | The Nightsisters' Force lightning |

Code: `planet_buffs` (core/src/planet_control.cpp). `planet_control_test` checks there's one for each of galaxy.ini's planets, none twice, each one stat within +-10% (or +-0.05 added).

### How control shows

- **The world map (M):** under its title, who holds the planet you're on and its buff, in the holder's color ("Held by the Empire: Dune Racers (+5% vehicle speed)"). A **Galaxy** button by Close turns the list beside the map into Galactic Control: every planet, its holder in its side's color (No one in grey), its buff and what it does, the planet you're on marked "(here)", and the buffs you have now marked "Yours" in green; under them, how control works. **Places** turns it back.
- **The starport's travel terminal:** each other planet's line names its holder and buff ("Naboo - Held by the Republic: Gungan Shield Lore").
- **The HUD:** a buff you have shows in the effects column by the radar, with what it does (below).
- **On the wire:** `SpecialistSync::planet_control` (every planet: its name, holder, buff and what it does), sent again when any planet changes hands (protocol 143).

## 3. What buffs and debuffs do, on the HUD

- **The effects column** (by the radar, `ability_bar.gd`): each effect's pill leads with an icon, then its name and time left as before. Under the name, each change it makes, in words, each by an icon for what it touches: "-20% run speed", "+5% vehicle speed", "3% less explosive damage", "debuffs on you 5% shorter", "no shield recharge", "12 burn damage/s", "heals 8/s". Good changes are green, bad ones red, whatever the effect is.
- **What a change touches** (its icon): health, healing, stamina, speed, armor (damage taken), shields, resistances, cooldowns, weapons and ammunition, stealth (radar, notice), progression (experience, Faction Points), vehicles, the Force. Every stat a piece of gear or an effect can change has one, and words (`EffectIcons.STATS`).
- **Conditions** (the pill's lead icon): burning, poisoned, bleeding, diseased, frozen (chilled), snared, dizzy (dazed), stunned (ionized, knocked down), blinded, marked, intimidated (suppressed), cloaked, well fed, inspired, guarded in a vehicle: by the effect's flags, its name, or a damage over time's type. An effect that's no condition leads with what its first change touches.
- **The icons are Galaxies' own:** its white state and buff glyphs (`texture/ui_rebel_icons.dds`, ui/ui_styles.inc's `/Styles.Icon.state`, `.buffs`, `.posture` and command glyphs: `state.frozen`, `state.immobilized`, `buffs.fire`, `buffs.healthBuff`, `jedi.forceRun1`...), tinted green or red as Galaxies tinted them. The rebuild's "swg ui" step extracts the atlas (game/ui/swg_ui_files.txt); without it the words still say it all.
- **On the wire:** each effect in `SpecialistSync` carries its stat changes and its heal and damage a second (protocol 143), so the client words every effect from what it does, not from a list kept beside the server's.
- Code: `game/ui/effect_icons.gd` (words, icons), `game/ui/ability_bar.gd` (the column), `game/ui/galaxy_control.gd` and `game/ui/world_map_screen.gd` (the maps), `game/tests/effect_icons_test.gd`.

## Questions for the owner

- The ten buffs and their sizes (the table above).
- Who counts as a side's player for its buffs: flagged, or Friendly or better with no higher side. Unflagged players with standing get them too; flag-only would tie them to PvP.
- Bots get no planet buffs (no snowball through them).
- Reputation 500, 300, 200, 100 for 1st to 4th, 100 for an abandoned battle (bug report 225).
