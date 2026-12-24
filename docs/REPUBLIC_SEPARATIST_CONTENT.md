# Republic and Separatist open-world content (proposal)

Status: **a plan for the owner's approval** (admin request 267, 2026-12-23). Nothing past Part 0 is built.

The war has four sides (Rebellion, Empire, Republic, Separatists) in battles, standing, Faction Points and quartermasters. Most of the open world's faction content comes from Galaxies, though, so it is only Rebel and Imperial. This plan lists every Rebel/Imperial questline and faction feature we have, and proposes a Republic and a Separatist equal for each.

Rules for everything here:

- **Our own writing.** Galaxies has no Clone Wars content to port. Characters, dialogue and quest names are original. Nothing is copied from other fan projects or other games.
- **Setting.** Battlefront II's Clone Wars: clone troopers, the droid army, Jedi generals. Canon characters appear only as light cameos (a hologram, a closing line, a final giver), never as the main contacts.
- **Same size as the counterpart.** Each equal matches its Rebel/Imperial original in quest count, length, level band, XP, credits, Faction Points, standing and the kind of rewards. The numbers below are the originals' and are meant to be copied.
- **Existing towns only.** No new towns or buildings, except a placed site where the original also uses one.
- **Faithful ports stay faithful.** The Legacy and the themeparks keep their Galaxies text. A Republic or Separatist branch is added beside the original (marked in the docs as ours) and never edits it.

Assets we can already use: the Republic's and Separatists' Battlefront II bodies (clones, B1/B2 droids, MagnaGuards, droidekas, Jedi), Galaxies' battle droid and super battle droid, the four sides' ships and capital ships, and 55 Republic/Separatist catalog items.

## Where each side lives

Galaxies' faction towns are Imperial or Rebel. The Clone Wars sides get the towns whose stories fit, with no change to who holds a planet (planet control stays as it is):

| | Republic | Separatists |
|---|---|---|
| Main base | **Theed** (Naboo's crown and the Republic's oldest ally) | **Nashal** (Talus: far from the core, Corellian trade money) |
| Also | Keren, Moenia (Naboo); Coronet (Corellia); the Jedi ruins on Dantooine | Restuss (Rori); Nym's Stronghold (Lok: privateers for hire); Kaadara (Trade Federation factors); the Geonosian Bio-Lab on Yavin 4 (their research) |
| Tatooine | Mos Eisley (quartermaster by the trainers' hall) | Mos Espa (Hutt space, open to Separatist money), Mos Eisley's starport (quartermaster) |

## Part 0: done in request 267

- **Faction mission terminals.** Republic and Separatist Mission Terminals offer the same Destroy, Recon and Dispatch missions with the same pay, Faction Points (40 standing a tier, half off the opposing side), city reputation and XP. They stand in 14 towns: Mos Eisley, Bestine, Mos Espa, Coronet, Tyrena, Bela Vistal, Theed, Keren, Moenia, Kaadara, Dee'ja Peak, Dearic, Nashal and Restuss. Each is one of the town's generic Galaxies terminals handed to a side. A Republic terminal sends you against droid squads and a Separatist one against clone squads (`faction_troops.ini`: four tiers each, with per-planet `loot_faction_republic/separatist[_officer]`).
- **Getting Started's Choosing Sides** names all four sides' terminals. Its job step points at the terminal of the side you stand best with, the same way bug report 261's quartermaster step does.
- **Not done:** no terminals went into the sides' own outposts (the Dantooine, Lok and Talus Imperial Outposts, the Dathomir Imperial Prison, the Rori Rebel Outpost), Anchorhead or Wayfar. None of those has generic terminals to spare. See decision D1.

## Inventory and proposals

Sizes: S is up to a day of quest writing and data, M a few days, L a week, XL two or more weeks.

### 1. Getting Started (Mos Eisley)

| Have | Status |
|---|---|
| Choosing Sides (all four quartermasters and terminals) | Done |
| Into the Fray (War Terminal), Wings (four sides' starter fighters) | Already four-way |

No more work. Corporal Dask (stormtrooper look) and Wing Leader Vargan (Imperial look) are only looks and can stay.

### 2. Legacy forks (faithful port; docs/LEGACY.md)

The originals let anyone pick either side. The equals add a third and fourth choice at each fork. These are ours, marked in LEGACY.md, with the same steps and rewards and only the contact and flavor changed.

| Fork (original) | Rebel / Imperial contact | Republic equal | Separatist equal | Size |
|---|---|---|---|---|
| Part 1 pilot trainer (L1, 10 XP) | Da'la Socuna, Mos Espa / Lt. Akal Colzet, Bestine | A clone flight sergeant at Mos Eisley's starport | A Separatist droid-starfighter broker in Mos Espa | S |
| Starting the Search (L14, 120 XP, 290 cr) | Capt. Carh'la Bastra, Anchorhead / Cmdr. Barrezz, Bestine | A Republic intelligence officer in Mos Eisley | A Separatist agent in Mos Espa | S |
| Rebel Spy / Agent of the Empire (L16, 975 XP, 750 cr, stim, shirt) | Jem Lavar (both) | Same giver and steps, Republic text | Same, Separatist text | S |
| To Naboo (Part 3) | Tchorshel / Vox, Kaadara | A Republic liaison at Theed Palace | A Trade Federation factor in Kaadara | S |
| Droid Modules (L29, 2,344 XP, 3,175 cr, RSF 1000) | Tchorshel / Vox | The Theed liaison | The Kaadara factor | S |
| Part 14 investigations, Talus (L41: 4 quests a side, report 2,706 XP + CorSec 1000 + side 1000; shared Crisis of Allegiance 3,458 XP) | Quellum/Nenei (Rebel), Ekirk/Vandar (Imperial), Dearic | A Republic Investigation: a Jedi Knight's missing padawan traced to a Separatist droid cache. Escort a freed prisoner, defeat 10 battle droids, report. | A Separatist Investigation: recover a stolen tactical droid core from a clone checkpoint. Defeat 10 clones, report. | M |

The reports exclude each other as the originals do, and all lead to the shared Crisis of Allegiance. The Valarian Haul's `rebel 400` stays as it is (it is the port's).

### 3. Themeparks (docs/THEMEPARKS.md)

**3a. Republic and Separatist themeparks** (equals of the Imperial Emperor's Retreat, 15 quests, and the Rebel Hidden Base, 19 quests): L80-88, `Standing = <side> friendly`, about 800,000 to 900,000 XP in total (46,000 to 57,000 a quest), no credits, one armor piece a quest, plus a suit-unlock reward and a badge, as the originals give. Size XL each.

- **Republic: "The Grand Army's Hand"**, run from Theed Palace's Republic garrison, about 16 quests. Contacts: a clone commander of our own (CC-number and name), a Republic Intelligence officer, a Naboo senator's aide, and a Jedi General as the final giver (light canon cameo: Aayla Secura or Ki-Adi-Mundi, whose Battlefront models we have). The arc:
  1. Clear Separatist forward posts on Naboo and Rori.
  2. Sabotage the droid foundry hidden in the Geonosian Bio-Lab (Yavin 4).
  3. Rescue a captured clone squad from Nym's privateers (Lok).
  4. Hold the Jedi ruins on Dantooine against a droid assault (a wave site).
  5. Finale: the Separatist command ship's ground staging camp on Rori.
  Enemies are clones' foes from faction_troops plus new elite droids (B2 heavies, droidekas, a MagnaGuard pair as bosses).
- **Separatist: "The Council's Reach"**, run from a Separatist cell in Nashal, about 16 quests. Contacts: a Neimoidian trade factor, a tactical droid (our own designation), a Muun banker, and a hologram of Count Dooku or General Grievous for the closing orders (cameo). The arc:
  1. Buy off Nym's privateers (Lok).
  2. Raid Republic supply convoys on Talus.
  3. Steal clone flight plans from Theed's hangar district.
  4. Protect the Geonosian research on Yavin 4 from a Jedi-led strike.
  5. Recruit Nightsister help on Dathomir (they refuse; the player decides how it ends).
  6. Finale: destroy the Republic listening post above Restuss.
- **Rewards:** see decision D3 (armor sets).

**3b. Cries of Alderaan equals** (Rebel 12 quests, about 95,000 XP and 6,450 cr; Imperial 11 quests, about 89,400 XP and 6,150 cr; L15-38; last quest 18,000 XP, 1,500 cr, side 750, badge; Act 3 a repeatable raid with `Cooldown = 20`). Size L each.

- **Republic: "Cold Trail"**, 12 quests. A coordinator in Keren and an HQ in the Dantooine Jedi ruins. It traces a stolen clone-template datacore across Naboo, Corellia and Dantooine. Act 3 is a repeatable raid on a droid salvage yard.
- **Separatist: "Ledger of Debts"**, 11 quests. A coordinator in Restuss and an HQ in the Geonosian complex (Yavin 4). It hunts the Republic auditors who froze the Banking Clan's Rori accounts. Act 3 is a repeatable convoy ambush.

**3c. Quarantine Zone variants** (Dathomir: meeting L80, 16,000 XP; debrief 60,000 XP, 2,000 cr, swoop, side 1,000 and a "Quarantine Zone Survivor (side)" badge). Add `qz_meeting_rep`/`qz_meeting_sep` and `qz_debrief_rep`/`qz_debrief_sep` on the existing `Next` chain. Republic giver: a clone medic officer. Separatist giver: a Separatist bio-researcher. Lt. Liam Waurie's reset covers them. Size S.

**3d. Warren** (open to anyone, Imperial-framed: "Warren: Imperial Hero" badge, `empire 500`). Leave as is. It is a Galaxies story about the Empire.

### 4. Faction missions

Done (Part 0). Later options: a fifth mission kind for all four sides (XP_BALANCE.md's proposed sapper or field-medic jobs), and terminals in more towns (D1).

### 5. Dungeons and heroics (docs/DUNGEONS.md)

| Have | Proposal | Size |
|---|---|---|
| **Corellian Corvette**: three missions a side (destroy, assassinate, rescue; L80, repeatable, 52,000 XP, 12,000 cr, 1,000 FP, a badge each), Imperial/Rebel/neutral ship instances | Two new instances on the same ship: `corvette_separatist` (crew of B1/B2 droids and MagnaGuards, for Republic missions) and `corvette_republic` (clone crew, for Separatist missions). Three missions a side with the same rewards and the same puzzles (documents, codes, engines), plus a badge each. Givers: Republic in Theed, Keren and Coronet; Separatist in Nashal, Restuss and Kaadara. | L |
| **Death Watch Bunker**: D'krn's two Imperial quests (L85/L90, `empire 500`), Lutin's Rebel quest (L88, `rebellion 30`) | Republic: "Mandalore's Shadow" (one quest, Lutin's size). Find what Death Watch sold to the Separatists. Separatist: "The Alliance of Convenience" (two quests, D'krn's size). Deliver droid parts to Death Watch, then take their overlord's codes. | S |
| **Lost Star Destroyer** (Yavin 4): Major Appleton / Lt. Thulough give the pre-quest (L85) and heroic (L90) gated by standing | A Republic and a Separatist officer beside them, giving the same pre-quest and heroic, standing-gated. The story is salvage rights to the wreck. | S |
| **Echo Base** (Hoth, Battlefront II map, one instance a side, 41,600 XP, 9,000 cr, a token; liaisons beside the quartermasters in Mos Eisley) | A Clone Wars heroic on Battlefront II's **Kamino**. Separatist run: assault the cloning facility. Republic run: hold it and evacuate the growth chambers. Same rewards and token rules. Liaisons stand beside the Republic and Separatist quartermasters in Mos Eisley. | L |
| Other heroics (Axkva Min, Tusken King, Exar Kun, IG-88) | Neutral, no change | |

### 6. Quartermasters

| Have | Proposal | Size |
|---|---|---|
| All four only in Mos Eisley | A Republic quartermaster in Theed and a Separatist one in Nashal (their main bases), so a Clone Wars player isn't tied to Tatooine | S |
| Imperial: three trooper armor sets as blueprints (Honored, 1,300 to 1,500 FP). Rebel: two sets (1,200 FP). Republic/Separatist: none | Republic: **Katarn armor** as its blueprint set (Galaxies draws it with its own clonetrooper textures; today only a vendor's) plus one more (D3). Separatist: two sets (D3). | M, more if new armor models are needed |

### 7. Town garrison quests (ordinary, ungated)

Imperial garrison givers in Kor Vella, the Lok, Talus and Dantooine outposts, Yavin 4's Imperial Outpost and the Dathomir prison, and the Rori Rebel Outpost's lieutenant. These are planet quests, not faction-gated. Proposal: one Republic giver in Theed and Coronet and one Separatist giver in Nashal and Restuss, each with a 2 to 3 quest planet chain of the same size as their town's other quests. Low priority. Size M.

### 8. Space and battles

Already four-way: ships (four chassis a side), capital ships, city battles, Orbital Assault eras. The Legacy's space legs take any space battle. No work.

## Order of work

1. **Quick equals (S each, about a week together).** Lost Star Destroyer officers; Quarantine Zone meeting and debrief variants; Death Watch Bunker quests; the Theed and Nashal quartermasters. Each reuses built content with new givers.
2. **Legacy branches.** Parts 1, 3 and 5 forks and Rebel Spy/Agent (S). Then the Part 14 investigations (M).
3. **Quartermaster armor blueprints**, once D3 is settled.
4. **Mid-level arcs**, the Cries of Alderaan equals (L each).
5. **Kamino heroic and the Clone Wars corvettes** (L each). These need instance and spawn work like Echo Base's and the corvette's.
6. **Themeparks** (XL each). Republic first: Naboo and Theed are already the most built-up.
7. Town garrison chains (M), when convenient.

Each item gets its docs (LEGACY.md, THEMEPARKS.md, DUNGEONS.md) and tests (quest_test's data checks, hub audits, `--kills`) as it lands.

## Decisions for the owner

- **D1. Terminals in the sides' own outposts.** Republic/Separatist terminals in the Imperial outposts (Dantooine, Lok, Talus), the Dathomir prison and the Rori Rebel outpost? Those have no spare generic terminal, so each would be a new placed terminal object (needs a city export). Recommendation: no for the outposts. Yes for Anchorhead and Wayfar, if wanted, as new objects.
- **D2. Legacy branches.** Is adding our own Republic and Separatist choices to the faithful-port Legacy forks acceptable, if they are marked as ours and leave the original text alone? The alternative is to leave the Legacy two-way and let Clone Wars players pick either side there.
- **D3. Armor rewards.** The themeparks and quartermasters need a Republic and a Separatist armor set. These have to be equipment, not looks. Options:
  - (a) Existing Galaxies families: Katarn for the Republic; for the Separatists, Composite or Mandalorian, if Mandalorian keeps its single source.
  - (b) New armor families built from the Battlefront II clone and droid-commando bodies, which needs asset work.
  - Recommendation: (a) for the quartermasters now, (b) for the themepark sets.
- **D4. Main bases.** Theed for the Republic and Nashal for the Separatists, as above, or other towns?
- **D5. Canon cameos.** Which ones, if any? Proposed: a Jedi General (Aayla Secura or Ki-Adi-Mundi) closing the Republic park, and a Dooku or Grievous hologram closing the Separatist one.
