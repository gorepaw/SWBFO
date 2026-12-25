# Admin accounts and Game Masters

An account's role (`role` in D1 `swbfo-accounts`, `player` or `admin`, set by hand) travels in its signed join token (`core/auth.h`). The server trusts only the token, never the client. On a server without accounts (no `--auth`: someone's own machine) everyone counts as an admin, as they already do for `/place`.

## Every character on an admin account

On the Bazaar (`bazaar_action`, `server_specialists.cpp`):

- **No listing limit.** The Merchant shop-slot cap doesn't apply.
- **As Galactic Supply** (a toggle on the Bazaar screen; the request's text carries `as_store`):
  - **Listing**: the listing shows as the general store's (seller "Galactic Supply", shop "General Store"). Its sale pays the posting character the full price: no fee, and no Merchant experience. It never expires; the poster can take it back. `posted_as_store()` recognizes these listings.
  - **Buying** a player's listing: the seller is paid as usual (less their fee), and the buyer isn't charged. The server makes those credits.
  - **Buying** from the general store's standing stock: free.
- Each store listing and store purchase is logged in the server's output (`admin <name> listed ...`, `admin <name> bought listing ...`).

At a hub's War Terminals:

- **Picking the battlefield.** An admin's Welcome carries the hub's battlefields (`Welcome::battles`: id, name, era, ground or space, modes). The terminal shows a **Battlefield** row (`<` / `>`) that cycles through those fitting the era, ground or space, and mode shown, and back to "Any" (the hub's choice). The pick travels in `QueueRequest::battlefield`; the server passes it on only for an admin (`client->admin`), so anyone else's is dropped.
- The hub makes it that queue's next battle (`Hub::picks_`): a next battle already chosen elsewhere is dropped, unless the players of a finished battle are being carried into it, in which case the pick is the battle after. The admin isn't sent into a running battle of the queue on another battlefield. The pick goes when its battle starts, or when the admin leaves the queue. The log reads `<name> (admin) picked <battlefield> for the next battle`.
- Test: `hub_test` (`test_admin_picks_battlefield`).

## Game Master characters

A Game Master (GM) is a separate character, made as one in the creator. The **Game Master** toggle is shown only to an admin account; the main menu reads the role byte of the launcher's token, unchecked, just to decide whether to show it. The client sends `Hello::gm`. The server honors it only when it creates the character, and only for an admin, then saves extra `gm = 1`. Normal characters on the same account never become GMs. A GM whose account stops being an admin keeps the flag but loses the powers (`Client::gm = admin && extra gm`).

A GM:

- **Can't die.** It takes no damage (`damage`), whatever would kill it leaves it at full health (`kill`), and a vehicle it drives isn't damaged.
- **Buys from NPC vendors for nothing, at any standing**: faction quartermasters (no faction points or rank needed), city quartermasters (blueprints and Sabacc card offers, no credits or town standing), gear vendors and garages (no credits or sales tax), and the Bazaar's general store. What each vendor stocks doesn't change. Player vendor stalls and player Bazaar listings still cost its own credits, unless it buys as Galactic Supply.
- **Is marked**: `EntityState::gm` puts a gold "GM" over its head for everyone, above its name or its side's hologram. The character list says "Game Master".

- **Builds** (docs/HOUSING.md, Placement overhaul):
  - `/build <type> [player]` builds any structure with no deed, the world's or a player's, standing at once.
  - Its rules are looser: no keepouts or zoning, 1 m between structures, 12 m of rise flattened, 300 m reach.
  - It turns at any angle: Q/E by 15 degrees, Shift for 1.
  - It moves anyone's structure (`/move`, or the terminal's Move).
  - It's every structure's admin at its terminal, with **GM: Pack up**.
- **Sits as the Galactic Senate** (docs/HOUSING.md, H11): `/appeals` lists the open appeals to evict a villager, `/appeals <id>` reads one (its reason and argument), and `/judge <id> just` evicts the villager free or `/judge <id> <credits>` sets what the owner pays to evict them. Every GM online hears of a new appeal. Anyone else is told there's no such command.
- **Takes down any city quest** (docs/HOUSING.md, H12): at one of its city's City Quest Terminals, Take down works on anyone's quest (an offensive one the filter missed). What's left of its reward goes back to its author, as when they take it down.

These powers apply out in the world only. Match servers don't load the character, so a GM plays a battle like anyone else.

## Making an account an admin

Set `role = 'admin'` on the account's row in D1 (`wrangler d1 execute swbfo-accounts --remote --command "UPDATE accounts SET role = 'admin' WHERE ..."`), then sign in through the launcher again: the role is read when the token is made. Admin TOTP (docs/BACKEND.md) isn't built yet.

Tests: `core/tests/gm_test.cpp` and `auth_test` (`test_game_masters_need_an_admin`).
