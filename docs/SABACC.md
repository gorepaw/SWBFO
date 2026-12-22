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
