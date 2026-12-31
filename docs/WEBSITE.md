# Website and wiki

swbfo.com: static pages in `web/site/`, served by the `swbfo-api` Worker (see [BACKEND.md](BACKEND.md)). The wiki at `/wiki/` is generated from the game's data at each release.

## Pages

| Page | What it's for |
|---|---|
| `index.html` | Tagline, screenshots, download and install, the latest news post |
| `game.html` | Features, and what's different from Galaxies and Battlefront II; links into the wiki |
| `guide.html` | New player guide: install, account, controls, the Getting Started questline, first steps |
| `faq.html` | Help: account, launcher, playing, bug reports, the project |
| `news.html` | News and patch notes from `news.json` (`news.js` also fills the strip on the home page) |
| `rules.html` | Code of conduct (owner's calls, 2026-12-16: no bots or multiboxing, no offensive names, consequences at the owner's discretion); how to report a player |
| `roadmap.html` | Now / next / later / recently finished, no dates (from ROADMAP.md and the owner's content order) |
| `media.html` | Press kit: facts, the emblem, every screenshot full size, press@ |
| `about.html` | What the project is, credits and licences, community links |
| `account.html` and the account flow pages, `privacy.html` | Accounts (BACKEND.md) |

Chosen from a survey of official MMO and emulator sites (2026-12-16): download/install, news and patch notes, a new player guide, features with "what's different", FAQ/help, rules, roadmap, media, server status, leaderboards and character lookup, about with a non-affiliation notice on every page.

Email: every swbfo.com address reaches the owner's one inbox (support@ for help and player reports, security@, press@; the account emails come from noreply@). See BACKEND.md.

## The wiki

`tools/wiki/build_wiki.py` (run by `tools/release/release.py` at the release's commit) reads the game's data through the Data Pond's reader (`tools/pond/pond.py`) and its derive layer (`tools/pond/derive.py`), keeps the player-facing kinds, and writes `web/site/wiki/data.json`. `web/site/wiki/wiki.js` shows it.

- **derive.py** works out what the files don't say (an item's sources and crafter, a creature's planets and level band, a quest's content and rewards, armor's resistance per damage type, towns' trainers and services) and every field's type, label, default columns, facets and presets. The Data Pond and the wiki both read it, so they filter and sort the same way. Rules it restates from the server are listed in its docstring.
- **Weapon stats** (DPS, sustained DPS, damage, fire rate, range, clip) come from `swbfo_wiki_export` (`server/wiki_export.cpp`), which asks `ItemCatalog::resolve_weapon` for each weapon at Standard grade, Mk 0. `build_wiki.py --export <exe> --game <game dir>` runs it; `--stats <json>` reads its output. Armor gets the same treatment: per piece, worn alone at Standard grade, Mk 0, what it stops of each damage type (`stops_<type>`, from `stats_for` and `mitigated_damage`), health bonus and run speed, sprint and stamina changes; a whole set adds its pieces' shares first. Without either, weapons show their multipliers only and armor its resistance shares. The Data Pond runs it itself when `build/msvc` has one. Its `spawns` block loads every planet and instance hub as the server does, so creature and enemy pages show health and XP as in the game (minibosses, with their signature attack) and camps and lairs at their sizes (veterans, Alphas); the release links `imported_assets` into its worktree for that.
- **Pages**: a list for every kind, with the schema's facets, number ranges, presets, column chooser and sort all kept in the address (`#/k/item?f.Kind=armor&r.CostCredits=100~500&s=-ResistLaser&c=Slot|ResistLaser`); a page per record; guide pages for themeparks, questlines, and dungeons and heroics; item comparison (up to four, `#/compare/<keys>`); hover cards on links.
- **How experience works** (`#/experience`): the rules in words, as `/help xp` says them in the game, and the level curve, u and level-gap tables, from the same export's `experience` block (core `xp_help.h`: written from the constants the server pays by); each planet's mission band and each profession's `Earns` from the data. Without an export the page says it has no numbers.
- **How combat level works** (`#/combat`): the rules in words, as `/help combat` says them, the bonus against NPCs by level (damage dealt, damage taken, NPC guns' growth) and the level gap's factor, from the export's `combat` block (core `xp_help.h`, `profession.h`).
- **Companions** (`#/companions`): how companions progress, with the Mk curve (level a Mk needs, units to the next, the x1 to x2 scale), grade, lean and enhancement slot tables, the odds of grade and enhancement slots for tames and eggs, the perk table by Mk and column, the enhancements, droid primary functions and kinds by tier, from the export's `companions` block (core `specialist.h`) and the companion records. Each template, enhancement and companion perk has a page and a list (`#/k/companion`, `#/k/companion_augment`, `#/k/companion_perk`); a template's health and DPS at Mk V and X, and what an enhancement or perk changes in words, are computed fields from `derive.py`. `python -I tools/pond/derive_test.py` tests them.
- **What changed**: each run diffs the new data against the `data.json` it replaces and keeps the last 20 releases in `web/site/wiki/changes.json` (gitignored, like `data.json`; both live on the machine that releases).

Writing on the site and hand-written wiki text: comprehensive but not verbose, never "writerly".
