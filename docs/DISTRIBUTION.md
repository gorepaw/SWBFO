# Distribution

How players get the game: a launcher that finds their Battlefront II and Galaxies installs (with their permission), extracts the assets the game needs, keeps everything up to date from Cloudflare R2, and starts the game. Plus a **portable build** with the assets already extracted, for the developer's own testing on other machines.

The backend (accounts, website, hosted servers) is sketched in [Backend](#backend-later), to be planned in detail once distribution works.

## Two builds

| | **Player build** | **Portable build** |
|---|---|---|
| Who | Anyone | The developer only |
| Contains | Launcher, game, extractor tools, extraction recipe | All of that **plus** `imported_assets` |
| Assets | Extracted on the player's machine from their own installs | Bundled (from the developer's own extraction) |
| Update channel | `stable` (public) | `portable` (private, needs a personal token) |
| First run | Run `SWBFO-Setup.exe` → install → find installs → extract (~10 min, ~5 GB) → play | Copy `launcher.exe` + token file to a machine → it downloads everything → play |

The portable build contains game assets, so it is **never** public: it lives on the game server's VPS behind nginx, which checks a token only the developer holds ([The portable channel](#the-portable-channel)). Testers use the player build. The README's promise ("no game assets are included... never will") stays true for everything the project distributes.

## Pieces

```
launcher.exe ──finds──▶ BF2 _lvl_pc, SWG archives/discs
     │                        │
     │ runs recipe.json ──▶ bf2tool.exe / swgtool.exe ──▶ game/imported_assets/
     │
     ├──checks──▶ R2 (stable) / the VPS (portable): channels/<channel>/latest.json (+ .sig) ──▶ blobs/<sha256>
     │
     └──starts──▶ game/SWBFO.exe
```

### Install layout

```
<install dir>/                    default %LOCALAPPDATA%\Programs\SWBFO (no admin; player can pick another drive)
  launcher.exe
  launcher.cfg                    channel, update URL; portable.flag / portable.token in the portable build
  game/                           the project as loose files, like the repo's game/: project.godot, scripts,
                                  scenes, data INIs, .godot/ import cache, bin/ and Terrain3D's Release dlls
    SWBFO.exe            the custom double-precision Godot release template
    imported_assets/              extracted (player build) or downloaded (portable build)
  tools/  bf2tool.exe  swgtool.exe  recipe.json  swg-total-experience-2005.tsv
  state/                          extraction state, verified-source cache, logs, update staging
```

### Installing

Players download one file, `SWBFO-Setup.exe`: `launcher.exe` with its `launcher.cfg` appended (`<cfg><u32 LE length>SWBFOCFG`, written by `publish.py`, read by [`launcher/install.cpp`](../launcher/install.cpp)). Run from anywhere, the launcher decides what it is ([`App::start`](../launcher/app.cpp)):

- **Its folder is the installed one** (Windows' installed-apps entry, `HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\SWBFO`, names it): it runs as always.
- **Setup, not installed yet**: the install screen. The player keeps the default folder or picks another (a non-empty folder gets a `SWBFO` folder inside it), and chooses whether to have a desktop shortcut. The launcher copies itself there without the overlay, so its hash matches the manifest's, writes `launcher.cfg`, adds the Start menu and desktop shortcuts and the installed-apps entry, starts the installed copy and exits. Everything is per user: no administrator, no UAC prompt.
- **Setup, already installed**: it starts the installed launcher and exits, with no window.
- **A folder set up the old way** (the bootstrap zip, unzipped; `launcher.cfg` beside the exe, not registered): the same screen, but **Install** moves the folder's install entries (`launcher.cfg`, `game`, `tools`, `state` and the top level of `state/installed.json`'s files, never anything else in the folder) into the new folder. On one drive that's a rename per entry, undone if one fails; across drives everything is copied with a progress bar and the originals removed only once it's all there. The running exe is copied, and the new launcher (`--cleanup <old dir>`) deletes it and the old folder if that leaves it empty. **Keep it where it is** registers the folder in place instead. The extracted assets move along, so nothing is extracted again.
- **The portable build** and a bare `launcher.exe` (a developer's build, no cfg) never install: they run where they are.

The installed-apps entry carries the version (refreshed after each update) and the install's size (after updates and extraction). Its uninstall command is `launcher.exe --uninstall`: a screen that can keep the converted assets (`game/imported_assets` and `state/` without the sign-in) for a later reinstall in the same folder. The launcher can't delete the exe it runs from, so it copies itself to `%TEMP%` and exits; the copy (`--remove-install <dir> --after <pid>`) waits for it, removes the install's entries (the launcher last, so a failure leaves a working uninstall entry), the shortcuts that point into it and the entry, says so in a message box, and has `cmd` delete it a moment later.

The launcher starts `game\SWBFO.exe`. Release templates ignore `--path` (they're built without path overrides) and always start in their own folder, so the exe sits next to `project.godot`. The install dir mirrors the repo root, so the recipe's `game\...` paths work as they are when it runs from there. Updates only touch files a manifest lists, so `imported_assets/` and the local `world.sqlite` survive them (the database moves to `user://` later).

## Milestones

### 1. An exported game that runs outside the editor

The game today only runs from the editor. A normal `.pck` export doesn't fit it: the C++ core reads the game's INIs by OS path (and they point at `../imported_assets/...`), and about 100 GDScript call sites turn `res://` paths into OS paths with `ProjectSettings.globalize_path`, which an exported pack can't serve.

Instead the game ships as a **loose project**. When a Godot release template finds no `.pck`, it loads `project.godot` from its own folder and maps `res://` to that real folder (`ProjectSettings::_setup`). Every existing path then works with no game code changed.

- **Release template.** Build `template_release` with `precision=double` from the same Godot 4.7.2 source as the editor (`E:\godot`, scons), and Terrain3D's `template_release`.
- **Release extension.** Configure a second CMake build dir with `-DGODOTCPP_TARGET=template_release`. It writes `game/bin/swbfo.windows.template_release.double.x86_64.dll`, which `swbfo.gdextension` already lists.
- **`tools/release/stage.py`**: runs the editor's headless import (so `.godot/imported` is current), then copies the install layout into a staging folder: `game/` without `imported_assets/`, `tests/`, `*.sqlite*`, the editor's caches and the Debug dlls, the template as `game/SWBFO.exe`, plus `tools/`. With `--assets` it also copies `imported_assets/`.
- Done when the staged folder runs from a path with no repo nearby.

### 2. The extraction recipe

End users have no Python, and the export logic must stay in one place. So `rebuild_imported_assets.py` gains `--emit-recipe <file>`, which writes every step it would run as JSON: argv with `{bf2}`, `{swg}`, `{out}`, `{scratch}` and `{tools}` placeholders, the step's phase and label, and its follow-ups (the mode-layer copies). The launcher runs that file, and the dev script stays the source of truth.

- **Space maps** need the Lua decoder (`space_assault.py` → `bf2_lua.py`) to work out their rules. Battlefront's data is identical across Steam, GOG and retail, so the results are recorded when the recipe is emitted. The space-vehicle steps, read off the space maps' output, are recorded the same way.
- **SWG audio** (`import_swg_audio.ps1`) becomes recipe steps: one `swgtool extract-list` step reading `game/audio/swg_audio_files.txt`.
- **The check phase** becomes a list of required paths in the recipe. The launcher reports missing ones by name.
- **Each step gets a key**: a hash of its argv template, the version of the tool command it runs, and what it reads from the repo: whole files where the export reads them whole (a city's hub and town files, the catalog), and of the rest only the part it reads (a bake's `[trail]`s and building `[place]`s, the `Animation` lines of `action_looks.ini`, the quest objects' looks on its own planet, the looks of a town's people). So a quest's text, a spawn's level or another planet's quests export nothing again (before 2026-12-24 one line of Tatooine's Legacy quests re-ran every planet's city and people). A city step's key is folded into its planet's people and flora steps', which read its output. `python -I tools/assets/recipe_keys_test.py` checks that an edit to what a step doesn't read changes no key and one to what it reads changes only its steps'. A step whose key changed only because the way keys are worked out did lists its old key as `also_done_as` (from `tools/assets/recipe_key_aliases.json`): the launcher counts it done under either and records the new one, so such a change re-runs nothing. The launcher records the keys of the steps it has finished. After an update it reruns only new or changed steps, so a new map costs one export, not 10 minutes. Each start it forgets the keys the current recipe doesn't have, so a key is recorded only while every recipe since its step ran has had it: a step changed in one update and changed back in a later one runs again instead of matching its old key (bug reports 77, 81, 82).

### 3. Verified SWG sources (manifest filtering)

[Supported game versions](ARCHITECTURE.md#supported-game-versions) promises that only files byte-identical to SOE's are used. The developer's Total Experience folder *is* the baseline, so today nothing enforces it. Players' folders mix SOE files with others', so:

- `swgtool` gets global `--manifest <tsv>` and multiple `--source <dir>` options. Its archive set then resolves a path only to an entry whose uncompressed SHA-256 matches the manifest. Other entries don't exist as far as exports are concerned. When several matching copies exist, any of them is right, since they're identical.
- Hashing every entry takes minutes, so results are cached in `state/` per archive (path, size, mtime).
- `swgtool verify --manifest <tsv> --source <dir>...` prints the coverage the launcher shows, per content group: `base 125,416/125,416 ✓  jtl 11,937/11,937 ✓  rotw 2,750/2,750 ✓`. If core (`base`) files are missing, extraction stops and lists them. A missing expansion only switches that content off.

### 4. Finding installs

The launcher never searches without asking. The first screen explains what it looks for and that nothing leaves the machine, then offers:

1. **Quick search** (default): known locations only, in seconds.
2. **Full search**: every fixed and optical drive, skipping `Windows`, `$Recycle.Bin`, `ProgramData\Microsoft` and the like. It can be cancelled and shows progress.
3. **Choose folders myself.**

| Looks for | Quick search | Recognised by |
|---|---|---|
| BF2 (Steam) | `HKCU\Software\Valve\Steam\SteamPath` → `steamapps\libraryfolders.vdf` → each library's `common\Star Wars Battlefront II Classic\GameData\Data\_lvl_pc` | `_lvl_pc\ingame.lvl` + `mission.lvl`, hashes of key `.lvl` files matching the 2005 data |
| BF2 (GOG, retail) | GOG Galaxy's and LucasArts' registry install paths, `Program Files (x86)` defaults | as above |
| BF2 Classic Collection (2024) | Steam library | detected and reported as unsupported (see Architecture) |
| SWG installs and folders | old SOE install paths and registry key, common SWGEmu/Legends folders, `Program Files (x86)` | `*.tre` with a `TRE` `0005` header; checked against the manifest (milestone 3) |
| Total Experience discs | optical drives and mounted ISOs; any folder holding `data1.hdr` + `data1.cab` | the InstallShield set's `Star Wars files` group |
| SWG Restoration | its install path | `SwgRestoration_*.tre` (TRE `0006`): reported as unusable (encrypted), with a pointer to the other sources |

All matching SWG sources are combined: an emulator folder plus discs fill each other's gaps. **Discs and cabs** are read with [unshield](https://github.com/twogood/unshield) (MIT, vendored into `third_party/`). The launcher extracts the TRE archives to `state/swg_cache/` once. Discs that span volumes prompt for the next CD.

### 5. Extractor core and CLI

`tools/extract/` (C++ library) holds discovery, verification, the unshield step and the recipe runner (child processes, a log per step, progress from step counts, cancel and resume). `swbfo_extract.exe` is a command line over it, so the whole flow is scriptable and testable without the UI:

```
swbfo_extract find [--full]
swbfo_extract classify <dir>
swbfo_extract cabs <cab_dir> <out_dir>
swbfo_extract verify --tools <dir> --swg <dir>...
swbfo_extract run --install <dir> --tools <dir> --bf2 <_lvl_pc> --swg <dir>...
```

Measured on the developer's machine: the quick search takes under a second. Reading the Total Experience cabinets takes 31 s. Verifying all 140,103 reference files takes 17 s (100% matched). A full extraction into an empty player build, from Steam's Battlefront II and the cabinets read through the manifest filter, ran all 196 steps in 15 minutes with no failures and no missing paths. It produced the same 33,027 files as the developer's `imported_assets`: 32,959 byte-identical, and 34 characters newer (the dev copies predated an exporter change; re-exports are deterministic).

### 6. The launcher

`launcher/` is a Win32 + Direct3D 11 + [Dear ImGui](https://github.com/ocornut/imgui) (MIT) app over the extractor core, about 1.3 MB, needing no admin rights. Its look is plain and neutral: no Battlefront art exists on disk until the first extraction.

Screens: **Updating** → **Welcome / permission** (look in the usual places, search every drive, or choose folders) → **Found installs** (one Battlefront II, any Galaxies sources, each with a note; unusable ones shown greyed with the reason; add a folder) → **Checking the files** (discs read out to `state/swg_discs/` and kept for later updates; coverage per content group) → **Extract** (progress, current step, log, pause; resumes) → **Ready** (Play, change game folders, open the logs). The chosen folders are saved in `state/setup.json`, so on later starts an update whose recipe has new or changed steps is extracted without asking again.

**News.** The Ready screen's third column (and the Updating screen, below the progress) shows the website's latest six posts from `<site>/news.json` ([`launcher/news.cpp`](../launcher/news.cpp); `site` in `launcher.cfg`, default `https://swbfo.com`), patch notes in full. Each title opens the post on the site at its anchor (`news.html#v<version>` for patch notes, else `#<date>-<title slug>`, as [`web/site/news.js`](../web/site/news.js) gives it; keep the two in step), and links in a post's body open their pages. The last copy fetched is kept in `state/news.json` and shown, marked offline, when the site can't be reached. The fetch runs on a thread of its own, so a slow site never delays play or quitting.

### 7. Updates on Cloudflare R2

Everything is published as **content-addressed blobs** plus a **signed manifest** per channel.

```
blobs/<sha256[0:2]>/<sha256>               any file, stored as is, immutable
channels/<channel>/latest.json             { format, channel, version, min_launcher, files: [{ path, sha256, size }] }
channels/<channel>/latest.json.sig         Ed25519 signature of latest.json (hex)
channels/<channel>/<version>.json(.sig)    kept for rollback
```

- **One Worker** ([`tools/release/worker`](../tools/release/worker)). The `swbfo-public` bucket holds `stable` (no game assets): `GET /public/<key>`, open to anyone. `GET /private/<key>` is the portable channel's old address: with the `PORTABLE_TOKEN` secret as a bearer token it answers with a redirect to the VPS ([The portable channel](#the-portable-channel)); `swbfo-private` now only holds the usage guard's verdict. Uploads (`PUT /public/...`) and blob listings need the `PUBLISH_TOKEN` secret. Only `channels/...` and `blobs/...` keys exist; tokens are compared in constant time. The Worker runs on `workers.dev` for now, and `launcher.cfg`'s `url` names it, so moving to a real domain later is a config change.
- **Signing.** The launcher embeds an Ed25519 public key ([`launcher/release_key.h`](../launcher/release_key.h), [Monocypher](https://monocypher.org), CC0/BSD) and refuses any manifest that doesn't verify, so a compromised bucket, Worker or token can't push code. `swbfo_sign keygen` made the key; the secret is in `%USERPROFILE%\.swbfo\release_ed25519.key`, outside the repo. **Back it up**: losing it means shipping a new launcher by hand to every player.
- **Downloads** use WinHTTP, eight at a time. Hashing uses BCrypt's SHA-256. A file is downloaded only if its hash differs from what's installed (`state/installed.json`, the last applied manifest). Downloads go to `state/staging/`, are verified, then copied into place; files the new manifest drops are deleted. Files no manifest ever listed (extracted assets, saves) are never touched.
- **Launcher self-update.** The running exe renames itself to `launcher.old.exe` (Windows allows renaming a running exe), the new file moves into place, and the new launcher starts and carries on. `min_launcher` makes an older launcher stop instead of installing what it can't handle.
- **Publishing**: `tools/release/publish.py --stage <dir> --channel stable|portable --version <v>`. It hashes the staged files, asks the Worker (for `portable`, the VPS) which blobs exist, uploads the missing ones, signs the manifest with `swbfo_sign`, and uploads it last (the launcher retries once if it catches the manifest and signature mid-change). `portable` adds `game/imported_assets/`. It also writes what players download, next to the stage folder: `SWBFO-Setup.exe` for `stable` ([Installing](#installing)), the bootstrap zip (`launcher.exe` + `launcher.cfg` + `portable.flag`) for `portable`. After a release that changed the launcher, copy `SWBFO-Setup.exe` to `web/site/download/` and deploy `web/api`.
- **Testing without Cloudflare**: [`tools/release/local_server.py`](../tools/release/local_server.py) serves the same routes from a folder.
- **Request budget.** Every file downloaded is one Worker request and one R2 read (Class B); every upload is one Worker request and one R2 write (Class A). A player install is about 600 files and a normal release's update a few dozen (the portable channel is the VPS's, not R2's; only an old portable install's requests still pass through the Worker, as redirects). The account is on Workers Paid ($5 a month, since 2026-12): 10 million requests a month included, no daily limit, and Spend Management blocks anything past the included amount. The binding limit is the usage guard (`src/guard.js`), which stops serving at 8 million R2 reads, 800,000 writes or 10 GB stored over 31 days (R2's free storage is the whole Cloudflare account's, other projects' buckets included), below R2's free allowance, so there is never an overage charge.
- **The icon** ([`launcher/swbfo.ico`](../launcher/swbfo.ico), the window's, the exe's and the shortcuts') is the site's mark, drawn by [`tools/release/make_icon.py`](../tools/release/make_icon.py).
- **Code signing** (later): unsigned exes get a SmartScreen "Windows protected your PC" prompt (the site tells players to choose More info, then Run anyway). Azure Trusted Signing (about $10 a month) removes it, once there are players.

#### Releasing

Clients and the game server drop each other's packets on a protocol mismatch, so a release ships them from one commit:

```powershell
python -I tools\release\patch_notes.py draft [--ref <commit>]           # the version it'll get + every commit going out
python -I tools\release\release.py --host <server> [--ref <commit>]     # --no-server: clients only; --no-portable: no portable
```

**Patch notes first.** Every release carries a Patch notes post in the website's News: an entry at the top of `web/site/news.json` with `"tag": "patch"` and `"version"` set to the release's version, written for players from what `patch_notes.py draft` lists (the commits since `origin/main`, the last release). It covers what players will notice, grouped under New, Changes and Fixes, in the site's plain style. Commit it, then release that commit: `release.py` refuses a commit without it (`--no-patch-notes` skips the check, for a fix no player would notice), and the site deploys from the commit, so the notes go live with the release.

It builds the commit in the release worktree, stages both builds, deploys the server (which rolls back by itself if it fails, and then nothing is published), and publishes `stable` and `portable` with the next version number. Every publish deletes old releases as a matter of course. `stable` (R2, through the Worker's `/prune`, which refuses anything a live manifest names) keeps an overlap: it first deletes the blobs neither its live release nor the new one uses, and older releases' manifests; the live release keeps every file while the new one uploads, and until the next publish after it, so a player partway through updating still finds its files and players always have a working release. `portable` goes to the VPS over ssh: only its missing blobs upload, the manifest goes live last, and the last 2 releases are kept ([The portable channel](#the-portable-channel)). `publish.py --keep-old` skips the deleting. With `--portable-zip` it also writes `SWBFO-portable-full.zip` (off by default: existing portable copies update through the channel, so the ~4 GB zip is only for setting up a new copy). It holds the whole build, assets, `state/installed.json` and `portable.token`: unzipped, it plays and updates with no setup, and a fresh copy costs no requests (one from the channel is ~35k). Keep it private; if it leaks, rotate the portable token (below).

The steps it runs, by hand:

```powershell
cmake --build E:\swbfo_build\release --config Release --target swbfo_godot bf2tool swgtool swbfo_extract launcher swbfo_sign
python -I tools\release\stage.py --out E:\swbfo_stage\player              # + --assets for portable
$env:SWBFO_PUBLISH_TOKEN = "<publish token>"; $env:SWBFO_UPDATE_URL = "https://swbfo-updates.<account>.workers.dev"
python -I tools\release\publish.py --stage E:\swbfo_stage\player --channel stable --version 2026.11.28.1
```

`E:\swbfo_build\release` is a CMake build dir configured with `-DGODOTCPP_TARGET=template_release`. One-time Cloudflare setup: `npx wrangler login`, `npx wrangler r2 bucket create swbfo-public` and `swbfo-private`, then in `tools/release/worker`: `npx wrangler secret put PUBLISH_TOKEN`, `npx wrangler secret put PORTABLE_TOKEN`, `npx wrangler deploy`. The portable channel's one-time VPS setup is `server/deploy/setup-updates.sh` (below).

Deployed 2026-11-28 (tokens in `%USERPROFILE%\.swbfo\`, beside the signing key). First releases, both `2026.11.28.1`: `stable` (558 files, 117 MB) and `portable` (33,585 files, 5.3 GB in 15,008 unique blobs). Bootstrapping each from its zip into an empty folder over the internet installed every file with a matching hash; the portable install took 9.5 minutes.

### 8. The portable build

The same launcher with `portable.flag` and `portable.token` next to it. It skips discovery and extraction, follows the `portable` channel, and installs into its own folder (a USB drive works). To set up a new machine, unzip `SWBFO-portable-full.zip` and run `launcher.exe`: everything is already there, and later updates download only changed files.

#### The portable channel

Served from the game server's VPS since 2027-01-01 (the owner: "yes move the portable channel to the vps"): R2's free 10 GB is the whole Cloudflare account's, other projects grew into it, and a release's stable upload was refused for lack of room beside the ~6 GB portable. The VPS has the disk, and its traffic is already paid for.

- **Address**: `https://play.swbfo.com/private/<key>`, the same keys and signed manifests as R2 (`launcher.cfg`: `url = https://play.swbfo.com/private`). `play.swbfo.com` is the game server's DNS-only record, so downloads go straight to the VPS, never through Cloudflare's proxy. nginx ([`server/deploy/swbfo-updates.nginx.conf`](../server/deploy/swbfo-updates.nginx.conf)) serves only channel and blob keys, only `GET`/`HEAD`, only with `Authorization: Bearer <portable token>` (401 otherwise), with a Let's Encrypt certificate (certbot's webroot challenge on port 80, renewed by `certbot.timer`, nginx reloaded by its deploy hook). Port 80 answers nothing else.
- **Old installs**: a portable install's `launcher.cfg` still naming the Worker (`.../private`) keeps working: the Worker answers each `/private/<key>` holding the portable token with a 302 to the VPS, and WinHTTP follows it with the same `Authorization` header (checked 2027-01-01). Bootstrap and full zips written since name the VPS directly. To skip the hop, edit `url` in an old install's `launcher.cfg`. `PUT /private/...` answers 410, so nothing uploads to R2's portable channel any more.
- **Store**: `/srv/swbfo-updates/private/{channels,blobs}`, owned by `ops`. `publish.py` runs [`swbfo-updates`](../server/deploy/swbfo-updates.py) over ssh (`~/.ssh/swbfo_vps_ed25519`, `ops@31.132.63.135`; `--vps-host`/`--vps-key` or `SWBFO_PORTABLE_HOST`): `list` (what's there, and free disk), `receive` (a tar stream of blobs, four in parallel; each is checked against its hash before it goes in place, so a broken upload leaves only whole blobs and a rerun sends the rest), `manifest` (refused unless every blob it names is there; `latest.json` last), `prune` (keeps the live release and the one before, deletes other manifests and every blob no kept manifest names). A publish is refused if it would leave the VPS under 20 GB free: the game's database is on the same disk.
- **Limits and cost**: Contabo bills no traffic (the plan's traffic is unlimited, under a fair-use policy that may throttle heavy use), so the channel can't cause a charge. It still has a hard cap: [`swbfo-updates-meter.py`](../server/deploy/swbfo-updates-meter.py) (`swbfo-updates-meter.timer`, every 5 minutes) adds up the bytes nginx sent this month and at 1 TB creates `/srv/swbfo-updates/CLOSED`, which makes nginx answer 503 until the month turns (`ssh ... swbfo-updates usage` shows the count). And so downloads never crowd out the game on the VPS's 600 Mbit/s port: 2 MB/s a connection, 12 connections an address, 24 in all.
- **Setup** (once, and to update the scripts): copy `server/deploy/setup-updates.sh`, `swbfo-updates.py`, `swbfo-updates-meter.py`, `swbfo-updates-meter.{service,timer}`, `swbfo-updates.nginx.conf` and a `token.map` holding `"Bearer <portable token>" 1;` to `ops@<vps>:deploy-updates/`, then `ssh ops@<vps> 'bash deploy-updates/setup-updates.sh'`. It installs nginx and certbot, gets the certificate, opens TCP 80 and 443 in ufw, and leaves the game server alone.
- **Rotating the portable token**: `~/.swbfo/portable.token`, the Worker's `PORTABLE_TOKEN` (`npx wrangler secret put`), and the VPS's (setup with a new `token.map`), then every portable install's `portable.token`.

### Order

1. Exported game as a loose project (unblocks everything else)
2. Recipe emitter
3. `swgtool --manifest/--source`, `verify`
4. Discovery + unshield + extractor core + `swbfo_extract` CLI
5. Launcher UI
6. R2 buckets, Worker, signing keys, `publish.py`, launcher updater
7. Portable channel
8. Backend planning (below)

Each milestone keeps the dev workflow working: the editor still reads `game/imported_assets` and `rebuild_imported_assets.py` still runs as before.

## Backend

Accounts, the website and hosted game servers: see [Backend](BACKEND.md).
