# Sabacc

The casinos' Sabacc tables (a `gambling` service named "Sabacc Table") play
**Knights of the Old Republic II's Pazaak**, with three changes from the old
Expanded Universe's Sabacc: the target is **23**, the cards run higher, and
there's a **Flip 5&7**. The user's decisions (2026-11-29) are the source; the
code is `core/include/swbfo/core/sabacc.h` (rules, house AI),
`core/src/server_sabacc.cpp` (tables, stakes), `game/ui/sabacc_screen.gd`.

## The rules

- **Table deck:** green cards 1-12, four of each (48), shuffled each set.
  At the start of each of your turns one is dealt to your board.
- **Side deck:** 10 cards you own. At the start of a match you draw a
  **hand of 4** from it; they last the whole match.
- **A turn:** a table card is dealt to you; you may play **one** hand card;
  then **End Turn** (you'll get another card next turn) or **Stand** (you
  keep your total). Once one player stands, the other keeps taking turns
  until they stand or bust.
- **Bust:** over **23** when your turn ends loses the set.
- **Scores:** when both have stood, the higher total wins the set. Totals
  compare as numbers, except that exactly **-23 counts as a perfect 23**
  (other negative totals are just low). Reaching 23 or -23 stands you
  automatically.
- **Nine cards** on your board without busting wins the set outright.
- **A tie** is pushed (no one scores), unless exactly one player played
  the Tiebreaker this set.
- **The match:** first to **3 sets**. The loser of a set starts the next.
  (After 12 sets the one with more wins it, else it's drawn.)

### Side cards

| Card | Plays as |
|---|---|
| Plus +1..+7 (blue) | adds its value |
| Minus -1..-7 (red) | takes its value |
| Flip ±1..±7 (blue/red) | + or -, chosen as it's played |
| Flip 2&4, 3&6, 5&7 (gold) | turns over the sign of every card of those numbers on your board (it counts 0 itself) |
| Double (gold) | the last card on your board again, sign and all |
| Tiebreaker ±1T (gold) | ±1, and a tied set goes to its player |
| Variable Flip 1±2 (gold) | +1, -1, +2 or -2 |

Every card on the board takes one of the nine slots.

## Playing at a table

- **Another player:** one waits at the table for a stake (20, 40, 100 or
  200 Cr); anyone at the same table can join. Both stakes are held; the
  winner takes both (a draw gives them back). It's zero-sum: no credits are
  made. A turn has 45 s; after that the house plays it for you.
- **The house** (when no one's there): the house plays **a copy of your own
  side deck**, so better cards don't turn into a money farm. It pays a
  **twentieth over** on a win (2 x stake + stake/20). Between equal hands
  that's 102.5% back on average, the same as the slots' and roulette's
  edge (docs/ROADMAP.md), but at a match's pace (a few minutes). The house
  AI wins about half of its matches against itself with the same deck, and
  about 86% against a player who just stands on 18 (`sabacc_test`), so the
  edge needs skill to keep.
- **A practice hand:** one set against the house for nothing, with hints
  on the screen; your deck if it's complete, else the house lends its
  starter deck.
- Getting up, walking away, dying or disconnecting forfeits a match under
  way.
- **Keys** (on your turn, shown under the buttons and cards): **Space** is
  End Turn, **Enter** is Stand, **1-4** play the 1st-4th card of your hand,
  left to right. A flip, Tiebreaker or Variable card is only chosen, as a
  click would, and its choices show: 1-4 then pick one (1 = the first
  button) and play it; **Backspace** puts the card back. The table keeps
  Space and 1-4 to itself; Enter is the chat's again when it isn't your turn.

## Cards are items

`Kind = sabacc_card` items with `Card = plus 3` etc.
(`game/items/sabacc_cards.ini`, included by the catalog). They go in the
bank, the bazaar and the inventory's own Sabacc tab like any item. Gear
vendors never sell them.

**Grades (the user's decision, 2026-12-05).** Every card the catalog lists
is **Flawed** (white): those are the ones sold and given. The catalog makes
three finer copies of each (`sabacc_finishes`, items.h), which play exactly
the same and only look finer at the table:

| Copy | Id | Grade | At the table |
|---|---|---|---|
| Silvered | `<id>_silvered` | Standard (green) | a silver sweep and edge |
| Gilded | `<id>_gilded` | Fine (blue) | a gold sweep and edge, glints |
| Prismatic | `<id>_prismatic` | Exceptional (purple) | every colour, turning |

No one sells them: they're **open-world drops from outlaws and troopers**
(not creatures), more often and finer the higher the foe
(`roll_sabacc_drop`, loot.h): 0.15% of kills at level 1 up to 0.4% at
level 100 (3% to 10% until 2026-12-21: extremely rare now, the owner's
call, [BLUEPRINT_SOURCES.md](BLUEPRINT_SOURCES.md)); Gilded 10% of those at level 1 to 45% at the top; Prismatic
none below level 20, 30% at the top; the rest Silvered. Out in the open
world (not a dungeon instance, not the Death Watch Bunker or the
Geonosian Bio-Lab, whose loot tables say `Dungeon = yes`) the Gilded and
Prismatic shares are half that since bug report 162 (`open_world_card_finer`):
Gilded 5% to 22.5%, Prismatic up to 15%, the rest Silvered. The gold
cards drop less than the plain ones (by 1 / sqrt of their price). The
house plays a copy of your deck, shine and all. Some foes' loot tables
name a gang's signature cards too (`Rare` lines), a tenth of their old
odds since 2026-12-21 (silvered 0.05 to 0.1% a kill, gilded 0.01 to
0.02%, prismatic 0.003 to 0.006%).

**Where they come from:**
- **The tutorial:** `sabacc_first_hand` (level 1, Getting Started: `game/hubs/starter/mos_eisley.ini`).
  Vekk Lohran, the dealer by the Lucky Despot's table, has you play a
  practice hand and gives the **starter deck** (+1..+5, -1..-5).
- **Outlaws and troopers** in the open world: the finer copies only (above).
- **Reputation vendors, scattered:** each `[sabacc_offer]` makes a city's
  quartermaster (or a guild faction's: Jabba, Swoop Racers, CorSec, RSF)
  sell cards at a standing with it. Each card is sold by exactly one of
  them (2026-12-21, one source per item: [BLUEPRINT_SOURCES.md](BLUEPRINT_SOURCES.md)),
  27 quartermasters a card each:
  - the plain plus and minus cards at Neutral standing (the 6s and 7s at
    Friendly);
  - the flip cards at Friendly, and the high flip cards at Honored;
  - the gold cards at Honored or Revered, some only from guilds.

The prices, ranks and places are a starting point to tune in play.

## Emblems

The owner's request (2026-12-22): cards get **emblem slots**, as gear gets
augment sockets ([AUGMENTS.md](AUGMENTS.md)), and **emblems** go in them. A
reputation's emblem pays a trickle of Faction Points and standing each time
its card is played, "so gambling isn't totally useless"; a few rarer ones
add a show at the table, and some a voice line.

### Slots

- A card **rolls 0 to 3 slots** when it drops or is bought: 1 slot 10%,
  2 slots 5%, 3 slots 1% (the augments' no-focus odds, `socket_odds(0)`).
  Every purchase from a quartermaster rolls, and every drop (the finer
  copies from outlaws and troopers, gangs' signature cards, group loot).
- The tutorial's starter deck has none, and cards owned before emblems
  keep none: nothing re-rolls. A card traded or sold on the bazaar keeps
  its slots and emblems.
- On the item: `color_json` "sockets" (1-3) and "mods" (the emblems, in
  slot order), the augments' own keys. The tooltip lists each slot
  ("Emblems: Mos Eisley Emblem, empty").

### Fitting and the deck

As an augment is fitted (the inventory's Fit flow, `fit_augment`): pick
the emblem, then the card and a slot. Anyone can, out of combat, with no
station. Fitting over a filled slot **destroys** the emblem that was
there. Any number of the same emblem may share a card, except a **voice**
emblem: one to a card (`emblem_fit_problem`).

At the table, a card with slots is its own tile in your cards, its slots
drawn as diamonds along its foot (filled in its emblem's colour, an
Exalted one ringed in white); plain copies stay counted together. The
deck is saved as card ids for plain copies and `#<item id>` for a card
with slots, and a plain entry never takes a card that has slots. The
house's copy of your deck, and a practice hand, carry no emblems.

### Reputation emblems

**Every reputation's quartermaster sells its emblem at Friendly**: the 44
towns', the five guild factions' that have one (Jabba, the Swoop Racers,
the RSF, Nym's Lok Revenants, the Meatlumps) and the four war factions'
(Empire, Rebellion, Republic, Separatists), 53 in all
(`game/items/sabacc_emblems.ini`). Towns and guilds sell theirs for
1,000 Cr, the war factions for 20,000 Cr (400 FP until 2026-12-28: a
quartermaster's ware costs credits now, `Quartermaster = yes`).

Each time you **play** a card from your hand, each emblem on it pays
**10 FP and 10 standing** with its reputation. A war faction's standing
takes half that off its enemy's, as any standing with a side does.

- Only in a **staked** match (the house or a player), not a practice
  hand, and only for a card **you** play: not one the house plays for you
  when your 45 s run out, and never the house's copy of your deck.
- **Diminishing (the owner's rule):** the first 500 FP a day from emblems
  pay in full; after that each emblem pays 10 x 500 / (what emblems paid
  today), rounded, never below 1: 5 each at 1,000, 2 at 2,500, 1 from
  about 3,300 on. Standing follows the same number. The day is UTC's,
  kept with the character (`emblem_day`).
- One line says what a play paid: "Emblems: +20 FP, +10 Mos Eisley, +10
  Jabba the Hutt".

A deck of plain cards with one or two emblems earns about 10 FP a match.
The cap answers the one way to farm it: dump the hand in the first set and
forfeit, 20 Cr a go.

### Exalted emblems

A few quartermasters also sell an emblem at **Exalted**. It pays its
reputation's trickle like any other, and adds a show when its card is
played (so it's never a look-only item: only bodysuits and decor are):

- **In the match**, both players see it: the emblem's sigil stamps over
  the card in its colour, with a burst of sparks (`sabacc_screen.gd`).
- **At the table**, everyone within sight sees (and hears) it: a Galaxies
  holo-emote over the head of whoever played it (Galaxies' holo-emotes are
  head effects) or another effect, and its voice, sent as a `FieldAction`
  (`emblems:<id>,<id>`, `sabacc_emblem_action`) and drawn from
  `game/professions/action_looks.ini` by each emblem's id, as an ability's
  look is. Its Sound (a Galaxies sample, one of a list at random) or
  Bf2Sound (a Battlefront II sound) is heard within 40 m.

Flourish emblems (10,000 Cr), any number to a card:

| Emblem | Quartermaster | At the table |
|---|---|---|
| Lucky Despot Emblem | Mos Eisley | holo-glitter over the player (`holoemote_hologlitter`) |
| Theed Blossom Emblem | Theed | falling petals (`holoemote_blossom`) |
| Coronet Spark Emblem | Coronet | sparks (`holoemote_sparky`) |
| Victory Champagne Emblem | Swoop Racers | champagne (`holoemote_champagne`) |
| Revenant Smoke Emblem | Nym's Lok Revenants | a smoke bomb (`entertainer_smoke_bomb_level_3`) |
| Meatlump Emblem | The Meatlumps | a bubble head (`holoemote_bubblehead`) |

**Voice** emblems (15,000 Cr, 150,000 Cr at a war faction's), **one to a
card**:

| Emblem | Quartermaster | At the table | Voice |
|---|---|---|---|
| Imperial Crest Emblem | Empire | the Imperial crest over the player (`holoemote_imperial`) | Darth Vader's breathing (Galaxies) |
| Starbird Emblem | Rebellion | the Alliance starbird over the player (`holoemote_rebel`) | R2-D2 (Galaxies) |
| Clone Commander Emblem | Republic | | the Republic commander's victory call (Battlefront II) |
| Droid Commander Emblem | Separatists | | the Separatist commander's victory call (Battlefront II) |
| Hutt's Rancor Emblem | Jabba the Hutt | | the rancor's roar (Galaxies) |
| Jawa Trader Emblem | Anchorhead | | a Jawa's chatter, one of nine (Galaxies) |
| Gonk Emblem | Scrapyard Landing | | a power droid, one of six (Galaxies) |

The voices are what the installs have: Battlefront II's exported lines
are the four commanders', and Galaxies' are its creatures', droids' and a
few people's. More (Battlefront II's heroes) would need the audio export
widened.

ASSUMPTION: prices, the cap and the Exalted set are a starting point, to
tune in play.
