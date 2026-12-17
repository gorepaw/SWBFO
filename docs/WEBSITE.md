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
| `web/drafts/rules.html` | Code of conduct, a **draft** kept out of the site (not served, not linked) until the owner approves it (OWNER comments in the file); then move it to `web/site/` and link it in the footers |
| `about.html` | What the project is, credits and licences, community links |
| `account.html` and the account flow pages, `privacy.html` | Accounts (BACKEND.md) |

Chosen from a survey of official MMO and emulator sites (2026-12-16): download/install, news and patch notes, a new player guide, features with "what's different", FAQ/help, rules, about with a non-affiliation notice on every page. Not built yet, each needing a decision or server work:

- **Server status and population** on the home page: needs the game server to publish a count (an `/api/status` the Worker reads from the VPS, within the usage caps).
- **Faction balance / city battle results, leaderboards, character lookup**: need server data published the same way.
- **Roadmap**: the scope is set; a polish list would need the owner's wording.
- **Media page** beyond the home page's screenshots.

## The wiki

`tools/wiki/build_wiki.py` (run by `tools/release/release.py` at the release's commit) reads the game's data through the Data Pond's reader (`tools/pond/pond.py`) and its derive layer (`tools/pond/derive.py`), keeps the player-facing kinds, and writes `web/site/wiki/data.json`. `web/site/wiki/wiki.js` shows it.

- **derive.py** works out what the files don't say (an item's sources and crafter, a creature's planets and level band, a quest's content and rewards, armor's resistance per damage type, towns' trainers and services) and every field's type, label, default columns, facets and presets. The Data Pond and the wiki both read it, so they filter and sort the same way. Rules it restates from the server are listed in its docstring.
- **Weapon stats** (DPS, sustained DPS, damage, fire rate, range, clip) come from `swbfo_wiki_export` (`server/wiki_export.cpp`), which asks `ItemCatalog::resolve_weapon` for each weapon at Standard grade, Mk 0. `build_wiki.py --export <exe> --game <game dir>` runs it; `--stats <json>` reads its output. Armor gets the same treatment: per piece, worn alone at Standard grade, Mk 0, what it stops of each damage type (`stops_<type>`, from `stats_for` and `mitigated_damage`), health bonus and run speed, sprint and stamina changes; a whole set adds its pieces' shares first. Without either, weapons show their multipliers only and armor its resistance shares. The Data Pond runs it itself when `build/msvc` has one.
- **Pages**: a list for every kind, with the schema's facets, number ranges, presets, column chooser and sort all kept in the address (`#/k/item?f.Kind=armor&r.CostCredits=100~500&s=-ResistLaser&c=Slot|ResistLaser`); a page per record; guide pages for themeparks, questlines, and dungeons and heroics; item comparison (up to four, `#/compare/<keys>`); hover cards on links.
- **What changed**: each run diffs the new data against the `data.json` it replaces and keeps the last 20 releases in `web/site/wiki/changes.json` (gitignored, like `data.json`; both live on the machine that releases).

Writing on the site and hand-written wiki text: comprehensive but not verbose, never "writerly".
