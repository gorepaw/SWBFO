# Player Jedi

**Status: planning (2026-12-15). The user set the direction on 2026-12-15: import Battlefront II's Jedi heroes' animations and use them; build lightsabers; for now, reaching level 100 in both Unarmored and Melee unlocks a "Force" profession; give ordinary melee Battlefront II's lightsaber animations too, since Galaxies' melee clips don't suit an action game. The user decided 1, 3, 5, 6 and 7 on 2026-12-15; 4 and 8 follow the recommendations, open to change. Built: J1's combo import and saber clip exports, J2's combo fights and bots, J3's lightsaber item kind, blades, sounds and deflection, J4's Force profession with its call, trainer and pool, and J5's Force powers: Push, Pull, Heal, Choke, Lightning and Saber Throw (below).**

Second on the content roadmap, after [Dungeons and Heroics](DUNGEONS.md) and before original Old Republic quests. Galaxies' own Jedi path (the Force-sensitive village, hologrinding, the Jedi themepark) stays out, as [Themeparks](THEMEPARKS.md) decided. Battlefront II's heroes are what we take: how they move, swing, block, deflect and use the Force.

---

## What we have

**On the disc** (Battlefront II's side files, `_lvl_pc/side/*.lvl`):

| Bank | Side files | Clips | What it is |
|---|---|---|---|
| `human_sabre` | all, imp, rep, cis, jed | 39 | every one-bladed hero's base set: stance, runs, three-hit combos, dash attack, jump attack, blocks, deflects, saber throw and catch, Force use |
| `human_doublesabre` | jed | 23 | the double-bladed set (Darth Maul's base) |
| `maul` | cis | 24 | Maul's own moves on top of it |
| `yoda` | rep | 29 | Yoda's flips and spins (a small body: retargeting to be checked) |
| `grevious` | cis | 56 | four arms: not a humanoid's, left out |
| `sidious` 21, `vader` 15, `mace` 13, `dooku` 12, `obiwan` 9, `aalya` 7, `kiadimundi` 6 | imp, rep, cis, jed | | each hero's own moves over `human_sabre` (Aayla's are the two-saber style) |

Luke and Anakin swing on `human_sabre` alone.

- **Combos** (`comb` chunks, 3-5 per side file): Battlefront II's melee state machines, read by its engine for every saber hero. Each one lists states (IDLE, ATTACK1, DEFLECT, BACK_ATTACK, CATCH_SABRE...), the clip each plays, the buttons and postures that lead out (`Fire`/`FireSecondary`, `Press`, Stand/Crouch/Sprint/Jump), the frames where a swing deals damage, and which states block and deflect. Munged, they keep their names as text in the same config chunks as the effects and ODFs, so `bf2tool` can read them.
- **Saber models:** `all_`, `imp_`, `rep_`, `cis_weap_inf_lightsabre`, `cis_weap_inf_doublesabre`, Aayla's and Grievous' four; blade textures `blue`, `green`, `red`, `darkred lightsabre`. The heroes' weapon classes give the blade (length, width, texture, trail color), damage, deflection and the Force powers' numbers.
- **Galaxies' hilts:** 13 hilts as one-handed, two-handed and double-bladed (about 40 `.lsb` models, [Weapons](WEAPONS.md)).

**In the game already:**
- **Retargeting:** Battlefront II clips onto every Galaxies species (`swgtool export-species --bf2-lvl`, `tools/retarget`), 44 soldier clips plus 9 from `human_sabre`.
- **Melee in `soldier.gd`:** one-handed, two-handed and polearm weapons use `human_sabre`'s three attacks, its stance and its guard. Unarmed keeps Galaxies' clips, as does a body exported without them.
- **On the server:** melee reach and arc, lunge, stagger, block (leak and stamina), parry window, riposte, bolt deflection, knockback, unblockable hits and combos (`WeaponDef`, `loadout.h`). Melee 45's Deflect perk already turns bolts aside.
- **Professions:** Unarmored and Melee each run 1-100 with A/B perks at 5/25/45/65/85 ([Perks](PERKS.md)).

## What's missing

- **Combo decoding:** read `comb` into our own combo files (states, clips, timings, damage frames, inputs), and find the clips' names by hashing guesses, as was done for `human_4`.
- **Exporting the rest of the banks:** all 39 `human_sabre` clips, `human_doublesabre`, and the heroes' banks, from each side file onto every species.
- **Server combos:** melee swings follow a combo's states and damage frames, not one fixed swing time.
- **Lightsabers:** the item kind, drawing the blade (glow and trail), its sounds (hum, swing, clash), and bolts deflected (back at the shooter, as Battlefront's heroes do).
- **The Force profession:** the unlock, the perks, a Force pool, and the powers (push, pull, choke, lightning, saber throw, heal, Force jump and speed), with Battlefront II's numbers and effects.
- **Bots and foes:** bots that block and deflect, and NPC Force users for the open world.

---

## Decisions

Decided by the user on 2026-12-15: 1, 3, 5, 6, 7. Taken as recommended (the user may still change them): 4, 8.

1. **Unlock.** *Decided: a short quest; one trainer, at the Jedi Temple ruins on Dantooine.* When a character has both Unarmored and Melee at 100, a voice in the Force calls over the comm and the quest is taken by itself. At the Dantooine ruins they take a crystal from the spring, fight off the dark acolytes it draws, and build their first lightsaber at the meditation stone. The Keeper there opens the Force profession, which stays open for that character. It starts at level 1 and levels as every other profession does. The Keeper is the only Force trainer.
2. **What the Force profession is.** Recommended: it is both the lightsaber's weapon profession (combat level = the average of Force and the armor profession: robes and clothing are Unarmored) and the source of the powers. Ordinary melee stays Melee's.
3. **Buttons.** *Decided: three, more than any other profession has (2026-12-15; at first two).* Level 5 gives the first (Force Push or Force Pull), level 45 the second (Saber Throw or Force Choke) and level 85 the third (Force Lightning or Force Heal). Levels 25 and 65 are passive: Force Jump or Force Speed, then Deflection Mastery or Deep Force (a bigger, quicker pool).
4. **Force pool.** Recommended: a Force bar of its own, as Battlefront's heroes had, refilling over time. The powers spend it; swings and blocks keep using stamina.
5. **Where sabers fight.** *Decided: everywhere at once.* Lightsabers and Force powers work wherever a loadout fights: the open world, dungeons, heroics, city battles and queued Battlefront matches, from the start. The balance simulator still plays them (J7), to tune their numbers, not to gate them.
6. **Light and dark.** *Decided: none for now.* None at the start; any power can be picked. A light/dark side could come later with the Old Republic quests.
7. **Where sabers come from.** *Decided: crafting and modifying them are part of the Force profession.* The Jedi builds their own lightsaber and modifies it (the Weaponsmith doesn't make them). Recommended detail: a hilt (Galaxies' 13 and Battlefront's) and a crystal that sets both the blade's color and a stat (no item is only for looks); rare crystals drop; modifying swaps crystals and parts on a saber already built.
8. **Ordinary melee.** Recommended: one-handed weapons on `human_sabre`'s combos; polearms and staves on `human_doublesabre`'s; two-handed weapons on Vader's heavier swings. Unarmed keeps Galaxies' clips, since Battlefront II has no unarmed fighting. Lightsabers get all of these, plus the heroes' own moves as styles.

---

## Plan

| Step | Work | Needs |
|---|---|---|
| **J1** | `bf2tool` reads `comb` into combo files; clip names hashed; every saber bank exported onto every species; a contact sheet of each clip checked | none |
| **J2** | Ordinary melee on combos: the server follows a combo's states and damage frames; the client plays its clips; one-handed, two-handed and polearm weapons; bots use them | J1, decision 8 |
| **J3** | Lightsabers: the item kind, blade glow and trail, sounds, deflection back at the shooter, hilts and crystals; building and modifying them under the Force profession | J2, decision 7 |
| **J4** | The Force profession: the unlock and its quest, perks, the Force pool and HUD bar, trainer text | J3, decisions 1-4 |
| **J5** | Force powers with Battlefront II's numbers and effects (push, pull, choke, lightning, throw, heal, jump, speed) | J4, decisions 3 and 6 |
| ~~J6~~ | *Cut by the user on 2026-12-16:* NPC dark Jedi and Force users in the open world, bots with sabers in matches | |
| **J7** | Balance: simulator campaigns with sabers; numbers tuned | J5 |

Each step ships with tests (combo parsing, server melee states, deflection, the unlock rule, each power) and a verify run, as the dungeons did.

### J1: built (2026-12-15)

- **Combos:** `bf2tool combos <side.lvl>` and `export-combos <_lvl_pc> <out>` (`tools/bf2/combo.h`) read the `comb` chunks into Battlefront's own .combo syntax, `game/imported_assets/combos/<combo>.combo`. Each is named by the saber whose `ComboAnimationBank` names it, in the same sub-level: `all_hero_luke_jedi`, `imp_hero_darthvader`, `imp_hero_emperor`, `rep_hero_macewindu`, `rep_hero_aalya`, `rep_hero_ep3obiwan` (Obi-Wan's and Anakin's), `rep_hero_kiyadi`, `rep_hero_yoda`, `cis_hero_darthmaul`, `cis_hero_countdooku`, `cis_hero_grievous`. The keywords were found by hashing: all but four rare ones (kept as hex). What they hold: per state, its clip and blends, the button and posture windows out (`TimeStart`/`TimeEnd` in frames), `Attack`s (`DamageTime` frames, `Damage` 200-400, `DamageLength` 1.5 m, `DamageWidth`, `Push`, `Edge`: which blade), `Deflect` (arc ±110°, the six deflect clips by side), `AnimatedMove` (lunge from thrust and strafe), `InputLock`, `EnergyCost`/`EnergyRestoreRate` (the hero's Force bar: deflecting drains 10 a second).
- **Clip names:** `bf2tool saber-clips` hashes what the combos play and the soldier postures and moves: `human_sabre` 35 of 39, `human_doublesabre` 19 of 23, Vader 15 of 15, Yoda 22 of 29, Maul 20 of 24. A hero's clips are `<hero>_sabre_<clip>_full` and override `human_sabre_<clip>_full`.
- **Exports:** `swgtool export-species --bf2-sabre` puts `human_sabre`, `human_doublesabre` and Vader's banks (69 clips) on every species, each retargeted from its own skeleton (Vader's is taller), in `<species>_melee.gltf` beside the body, to be loaded on first use as the emotes are. Checked with `game/tools/pose_clips.gd --clips-from`: `human_sabre`'s spinning third hit, Maul's flip, Vader's overhead chop.
- *Not yet:* the four remaining unnamed `human_sabre` clips; the other heroes' banks (for J3's styles); bodysuits' and Galaxies bodies' copies (only species have them).

### J2: in progress

- **The combo runner** (`core/melee_combo.h`, shared by client and server so a swing predicts as it lands): `parse_combo` reads an exported .combo (its `ClipFrames` give each state's length), `step_combo` steps a fighter through it: attack windows opening, transitions taken (a `Break()` block at once, from its break time; one without when the state ends; an unconditional one when it ends; none, back to IDLE), presses buffered within their windows and spent by the transition they cause, energy costs. Every exported combo parses with every transition and clip resolved (`melee_combo_test`).
- **Fights by it:** a melee weapon names its combo (`WeaponDef::combo`, the catalog's `Combo=`, `none` for the old swing). By default one-handed weapons fight as Luke (`all_hero_luke_jedi`), polearms as the double-bladed Maul (`cis_hero_darthmaul.human_doublesabre`), two-handed weapons as Vader (`imp_hero_darthvader`); fists and the special melee weapons keep the old swing (`default_melee_combo`). `simulate_weapons` steps the combo from the fighter's buttons, posture, stick and energy. The combo runs faster or slower with the weapon's speed: its `shot_delay` against the old swing's 0.55 s (0.65 two-handed), times the attack-speed perks. Each attack window that opens is one hit: the weapon's damage times the attack's `Damage` over 300 (`combo_reference_damage`), with a reach of its melee range times `DamageLength` over 1.5 m. Entering an attacking state lunges as the old swing did. The combo's state, clock, held buttons and buffered presses ride `CombatState` (predicted and reconciled like the rest), and a remote's state and clock ride the snapshot. Server and client load the combos at startup: `load_hub` and `load_battlefield` from `../imported_assets/combos`, the GDExtension from `res://imported_assets/combos`. **A server needs the combos folder** (`--server-assets`): without it, its fighters swing the old way while clients with the combos predict combo swings.
- **Drawn by it:** `SwbfoClient` gives each fighter's `combo` and, out of IDLE, its state's clip, time, loop and blends (`describe_combo`). A remote's combo name travels with its weapon look. `soldier.gd` loads the species' `<species>_melee.gltf` the first time it holds a combo weapon (`emote_clips.gd`, kind `melee`). It plays the state's clip at the combo's time, eased between snapshots: the whole body, or only the arms for an `_upper`/`_lower` state. While a combo is in play, the old swings (`fire()`'s) stay off (`melee_combo_clips_test.gd`).
- **Guarding:** the block button's guard (movement's blocking and parry) shows as the combo's deflect stance. As the guard goes up, the combo gets its `FireSecondary` press. Once the guard is down, it gets one each step until it leaves the stance.
- **Bots** (`MeleeTactics`, `core/bot.h`): with a blade, a match or city bot charges anyone within 25 m (sprinting from 6 m out) and stops inside its reach, circling there. The open-world brain (bandits, `CombatBrain`) closes straight in rather than holding 10 m off. Within reach a bot presses fire every other step, since a combo counts presses, not a held button. After each hit it goes on into the next as often as its skill's `chain` says (0.75), else it lets the swing end. Against a foe's swing it can see begin, it raises its guard for 0.3-0.7 s as often as `guard` says (0.5). The open-world brain doesn't see its foe's weapon, so it guards on a guess now and then. A blade without a combo is held on fire within reach. Checked: unit cases, and a bot closing 12 m on a standing player and landing four combo hits in 4 s (`combat_test`).
- *Next:* deflecting bolts (J3); the saber banks' walk, run and idle clips for melee stances; bandits seeing their foe's swing.

### J3: in progress

- **Exported:** `bf2tool export-weapon` (version 5) writes a saber's blades into its class's `.ini`: `Saber = <hardpoint> <length> <width> <texture> <r g b>`, one per fire point (`hp_muzzle` for a single blade, `hp_fire1` and `hp_fire2` for the double), and copies the blade textures (`weapons/bf2/*lightsabre.png`). It also writes the saber's `Combo` and its hum, ignite, hit and deflect sounds. Hardpoints now carry their rotation, since a blade runs along its hardpoint's +Z. `export-audio` (version 3) adds the hum, on/off, hit, deflect, block and swing sounds.
- **The item kind:** archetype `lightsaber` is melee (the Force profession levels it since J4; Melee did before), primary slot, `BladeColor` (blue by default). Its default weapon is an ASSUMPTION until J7: 170 damage, 2.8 m reach, a 100° arc, 0.4 s stagger, triple shield disruption, Luke's combo, no fire sound, the ignite sound on draw. `game/items/lightsabers.ini` has the five Battlefront sabers: Luke's green and blue, the Republic's violet, Vader's dark red (his combo) and Maul's red double (his). They have no schematics: the Force profession builds sabers (J3d). The blade's colour rides `WeaponDef::saber_color` and a remote's look (`EntityState::saber`), protocol 133.
- **Drawn:** `game/rendering/saber_blades.gd` puts a blade on each blade hardpoint of the held hilt. The blade is an additive billboard strip with Battlefront's core-and-glow texture tinted by colour, grown over 0.18 s on draw. Each blade has a small light of its colour and a short additive trail ribbon behind fast swings, cut on pose jumps. `soldier.gd` starts the hum loop and the ignite sound when the blade comes out, plays the off sound when it goes, and plays each combo state's `Sound(...)` as the state begins (`saber_blades_test.gd`).
- **Deflection** (`GameServer::saber_deflects`): a blaster bolt that reaches someone holding a lightsaber in its combo's deflect stance (the guard up), from within the stance's arc (±110° of ahead), with energy left, goes back at its shooter. It costs the stance's `EnergyCost` per bolt, on top of the stance's own drain. It returns at full strength, anywhere within 4° of the shooter's chest (an ASSUMPTION for J7). It's the deflector's bolt from then on, for hits and kills, though it's still drawn as the shooter's (`BoltState::deflected`, protocol 134). Rockets, grenades and anything that explodes aren't turned. Clients get a `deflected` event: a spark off the blade and Battlefront's deflect sound. A lit saber's hits sound as Battlefront's saber strikes (`combat_test`: from ahead, six of a rifleman's bolts back and none through; from behind, hits as ever).
- *Not yet:* bots guarding against shots (today a bot guards only against a swing it sees). NPCs with sabers deflect nothing. (Both were J6's, cut on 2026-12-16.) The shooter's own predicted bolt still draws on through the deflector.
- *Next:* J3d: hilts (Galaxies' and Battlefront's), crystals (colour plus a stat, rare drops), building and modifying under the Force profession.

### J4: built (2026-12-15)

- **The profession:** `force` in `professions.ini`, a weapon profession for archetype `lightsaber` (Melee keeps one- and two-handed weapons). Its tiers: 5 Force Push or Force Pull, 25 Force Jump (jumps 1.8 times as high) or Force Speed (runs 15% faster, sprints 10% faster), 45 Saber Throw or Force Choke, 65 Deflection Mastery (half the block cost, and returned bolts fly straight back with no scatter) or Deep Force (a pool half again as big, refilling half again as fast), 85 Force Lightning or Force Heal. J5 built the six powers.
- **Shut until opened:** a profession with `Unlock = <quest>` is shut until that quest is done (`GameServer::profession_open`). While it's shut it earns no experience, its trainer teaches nothing (and says which quest opens it), and its weapons can't go in a loadout ("Temple Lightsaber needs the Force profession"). When the quest completes, a notice says the profession is open, and the trainer's list and the loadout follow at once.
- **The call:** `CallsAt = unarmored 100, melee 100` on a quest takes it for the character by itself once every level is reached, wherever they are. It's checked on each level-up and on joining (`GameServer::offer_called_quests`). The Call (`game/hubs/jedi/quests/force_awakening.ini`) is in every planet hub's book (`Quests = jedi/quests`). Its steps: reach the ruins (4235, 5230), take the Temple Kyber Crystal from the Crystal Spring, kill the two dark acolytes it draws (the Axkva Min dungeon's), build the Temple Lightsaber (blue, Luke's combo) at the Meditation Stone, and talk to Keeper Orren Vaal (`game/hubs/jedi/dantooine.ini`, a town file in Dantooine's hub). He trains the Force.
- **The Force pool:** stats `max_force` and `force_regen`. An open Force profession wears a pool of 100 refilling at 5 a second (`force_pool_size`, `force_pool_regen`; ASSUMPTIONS for J7; J5 made it 15, Battlefront II's). `MoveState::force` refills in movement, is sent with the state (protocol 135) and starts full on each spawn. The HUD draws a violet Force bar under the stamina bar while there's a pool (`bf2_hud.gd`). The powers (J5) will spend it.
- *Not yet:* the six powers (J5). Hilts, crystals and saber building under the Force (J3d). The quest's NPCs and props stand where the Galaxies ruins snapshot puts its pillars and altar, not yet walked in the game.

### J5: built

- **Battlefront II's numbers:** its powers are weapons in the side files (`com_weap_inf_force_push`, `_pull`, `_choke`, `_sabre_throw`, `_lightning`), read with `bf2tool odf`. Many of their properties are stored only as hashes; matching the hashes of likely property names decoded them: `ConeLength`, `ConeAngle`, `MaxTargets`, `EnergyDrain`, `EnergyDrainRate`, `AreaType`, `AreaRange`, `AreaRadius`, `AreaHeight`, `EffectType`, `EffectDamage`, `EffectStrength`, `ReturnDuration`, `DamageWidth`, `DamageLength`. Heroes (`com_jedi_default`) carry 100 energy restoring 15 a second, which the powers drain; the Force pool is that now (`force_pool_regen` 15, from 5).

| Power | Battlefront II | Ours |
|---|---|---|
| Push | cone 20 m, 120°, 4 targets, 50 energy, Push 15, 5 damage | the same; thrown at 15 m/s, knocked down 1 s (ASSUMPTION) |
| Pull | cone 40 m, 50°, 1 target, 50 energy, Push -35 | the same; brought to the user's feet (its arc fitted to the distance), knocked down 1 s |
| Choke | ray 20 m, 1 target, 40 energy then 15 a second held, EffectDamage 150 | the same (a 20° cone for the one aimed at); lifted off the ground, helpless; 150 a second |
| Lightning | cone 15 m, 80°, 10 targets, 20 energy a second, 100 to 150 damage | the same: 150 a second up close, down to 100 at 15 m |
| Saber Throw | 60 energy, 400 damage, 30 m/s for 1.33 s, back in 0.8 s | the same; hits whom its spinning blade passes within 1 m (ASSUMPTION), once a throw |
| Heal | (none) | 250 health to the user and allies within 8 m, 60 Force (ASSUMPTION) |

- **J5a, built:** abilities spend the Force (`Force =` in `specialists.ini`): refused, with no cooldown, without enough. `force_push` and `force_pull` are new effects: the enemies in the cone from the user's eyes toward the crosshair's point, in sight, nearest first (`GameServer::force_cone`). Push throws them away and knocks them down (`force_shove`, the `npc:knockdown` effect); Pull brings them to the user's feet. Whom they reach in a vehicle isn't touched, as in Battlefront. Heal is `heal_area` with a Force cost. Clients get a `force` combat event (protocol 136) as a power is used (Battlefront's fire sound from the user) and for each one it touches (`com_sfx_forcepushed` or `_pulled` on them). The user plays Battlefront's `stand_useforce` clip, loaded from the species' melee file on demand. The bar shows Battlefront II's own HUD icons for Push and Pull (its flat HUD models, rasterized in `ability_icons.gd`), and a drawn one for Heal. The client refuses a power it can't pay for.
- **J5b, built:** `choke` and `lightning` are held powers (`Hold = true`, `ForceRate =` a second): they last while the key is down (letting go sends Cancel Action), the pool runs out ("Out of Force"), or the user is staggered, killed or boards a vehicle, and the pool doesn't refill meanwhile, as Battlefront's energy doesn't (`GameServer::update_held_power`). They strike every 0.25 s, each strike a `force` event. Choke takes the one nearest the crosshair in a 20° cone, lifts them 1.2 m off the ground and holds them there helpless; it lets go if they get out of reach or sight, and they are off balance a moment as they drop. Lightning strikes every enemy in its cone in front of the user. Clients draw its bolts from the user's left hand into each one it strikes (`force_lightning.gd`: jagged ribbons, a wide glow under a bright core, re-jagged twenty times a second), with Battlefront's impact sound and `com_sfx_weap_emp_exp_sm` burst on them. *Not yet:* Battlefront's `choking` victim clip (not exported).
- **J5c, built:** `saber_throw` throws the lit saber in hand (none in hand: refused) toward the crosshair at `Speed`, out to `Range` or the first wall, then back to the hand in `ReturnTime` wherever it turned, through anything. Everyone it passes within `Radius` takes `Amount`, once a throw (`GameServer::update_saber_throw`). In flight it's a bolt of a new kind, `Projectile::saber` (protocol 137), that the server moves; clients draw it as the thrower's own hilt, blade lit, spinning flat with Battlefront's `saber_twirl` (`thrown_sabers.gd`), and the thrower's hand is empty. Until it's caught the thrower can't swing or guard: the server refuses the saber's hits and deflections, and the client sends no attack. The user plays Battlefront's `stand_throw` clip. *Not yet:* its `stand_catch` clip as it comes back.
- *Next:* J7, balance (J6 was cut on 2026-12-16). Force Jump and Force Speed are stat perks (J4), not powers to press.
