# Materials

How crafting materials work: the resources recipes ask for, the components crafters make from them, where creature resources come from, and what salvaging gives. The owner's decision (2026-12-25) after comparing ours with Galaxies' real recipes (SWGEmu's 1,767 draft schematics, kept outside the repo in `E:\swgemu_ref`): "do it, all 4", and droids are still salvaged where they fall, like harvesting a creature.

## Galaxies, and what we had

Galaxies' crafting has three layers:

1. **Raw resources**, a deep tree (`datatables/resource/resource_tree.iff`). A recipe asks for a branch at whatever depth fits: `metal`, `steel`, `aluminum`, `hide_wooly`, `bone_avian`, `fiberplast`. Its most-asked types: metal (722 recipes), steel (488), ore, fiberplast, inert petrochemical, hide, polymer, aluminum, copper, wooly hide, bone.
2. **Crafted components**, 235 kinds, every one made by players from raw resources: the Tailor's Synthetic Cloth (in 353 recipes), Fiberplast Panels and Metal Fasteners; the Artisan's Electronics Modules; the Weaponsmith's power handlers, barrels and stocks; the Armorsmith's armor segments and layers.
3. **Loot:** junk for the junk dealer (no crafting use), and a few looted components (rare boss parts the top sets need).

Galaxies had no generic salvage resource, no salvage nodes and no salvaging trade. Its creature resources were per creature: a bantha gives wooly hide, a bird avian bone, a kreetle insect meat and scaley hide (its shell).

Ours had the tree imported but unused (recipes asked for a top category, "mineral 5"); three organic resources for the whole galaxy, picked by a body's entity number; three generic salvage resources; and no components.

## 1. Typed recipe slots

A recipe slot names a **type**: `Slot = steel 5`, `Slot = hide_wooly 4`, `Slot = synthetic_cloth 1`. A type is:

- one of our eight categories (`mineral`, `chemical`, `gas`, `flora`, `water`, `organic`, `component`, `energy`): any resource of that category, as before;
- a node of Galaxies' tree (`metal`, `metal_ferrous`, `steel`, `ore_intrusive`, `gemstone_crystalline`, `fiberplast`, `petrochem_inert_polymer`, `wood_deciduous`, `hide_wooly`, `bone_avian`, `meat_insect`, ...): any resource class under it;
- a component's id (below): any batch of that component.

Every resource class carries its ancestors (`Types =` in `resource_classes.ini`, from the tree), and the file lists the tree's branch nodes (`[type]`: Id, Name, Parent) so a slot shows "Steel" or "Wooly Hide". A slot naming a type nothing has is a load error. Auto-fill, the server's craft check and the workbench all match by type (`CraftingBook::resource_has_type`). A branch named as a category is the category: a radioactive (energy) doesn't fill a `mineral` slot, though Galaxies files it under Mineral.

Recipes ask for types that spawn. Polymer is one class of twenty chemicals, so they ask for its branch, inert petrochemical (`petrochem_inert`). Each planet keeps more spawns than before (12 minerals, 6 chemicals, 4 gases, 6 flora, a water and 3 energy; 4, 3, 3, 3, 1 and 3 until 2026-12-25), and `[spawns] Ensure` names the types every planet always has, each in one of its category's first slots: steel, aluminum, copper, iron, crystalline and amorphous gemstone, intrusive and siliclastic ore, solid and liquid petrochemical fuel, inert petrochemical, fiberplast, reactive and inert gas, wood, cereal, vegetables and fruit. The rest of a category's slots take its other classes, and where there are none left (a planet's gases are all reactive or inert) they share the ensured types' classes, never two spawns of one class at once. A slot's spawn id comes from the seed, planet, slot and life, not the class, so when the rules change under spawns already kept, a slot whose kept spawn is another class takes an id of its own at the server's first spawn update (`GameServer::update_resource_spawns`, `resource_spawn_rekeyed`): a planet has what the rules say from the deploy on, and the old spawn stays known, so a harvester on it runs out its life. Until 2026-12-26 the old rules' spawns held their slots to the end of their lives, and 7 of 10 planets had no copper (admin report 298). A harvester's panel lists up to 16 spawns it can take, as many as fit. Everywhere a resource is shown (the Multi-Scanner's list of a mode's spawns, all of them, its header, the pin notice, the Material Vault, the workbench's picker, a harvester's choices) it says what recipes take it as, most specific first: "Polysteel Copper  Copper / Non-Ferrous Metal / Metal" (CraftingBook::recipe_type_line: only the types some slot names). A picker with nothing for its slot says where that type comes from. Creatures give no milk, eggs, seafood or horn here, so no recipe asks for them.

## 2. Creature resources

`resource_classes.ini` gets Galaxies' creature branch too: each planet's meats, milks, hides, bones and horns (`hide_wooly_tatooine`, "Tatooinian Wooly Hide"), as `Category = organic`. They never spawn; bodies give them.

Each `[creature_type]` names what its body gives, from SWGEmu's creature files (matched by Galaxies template, then name): `Meat`, `Hide`, `Bone` (types such as `meat_herbivore`, `hide_leathery`, `bone_mammal`), and how much of each (`MeatAmount`, `HideAmount`, `BoneAmount`, Galaxies' numbers, used as weights). `tools/swg/creature_resources.py` writes them. A creature Galaxies didn't have gets its family's.

Harvesting gives all of what the body has, the harvest split between them by those amounts (`split_harvest`: largest remainder, so they add up to what one harvest gives; one of each at least when there's enough to go round), each as that planet's class (`hide_leathery_tatooine` on Tatooine): a Tempest Rill (meat 35, hide 20, bone 15) harvested for 5 gives 3 carnivore meat, 1 bristly hide and 1 mammal bone. A Forager's Full Carcass gives half as much again, split the same way. Until 2026-12-29 a harvest gave one of them, a roll weighted by those amounts, and Full Carcass all of them at half the harvest each (admin report 367). Of the 218 creature types with something written, 181 give two or three kinds (145 meat, hide and bone; 30 meat and hide; 6 meat and bone) and 37 only insect meat, as Galaxies' spiders and mites did. Off the ten planets (a battle map), the first class of that type. A body with nothing written gives wild meat, leathery hide or animal bones. Of the hubs' 235 creature types, 207 match Galaxies' own numbers, 17 are droids (salvaged, nothing written) and 11 take their family's.

A Forager's harvest mission asks for a type, any creature's meat, hide or bone ("Harvest 25 Hide"), the lowest-quality stacks of it handed over first.

The three old organics (Cured Tatooine Hide, Dense Creature Bone, Lean Desert Meat) stay as legacy resources that still craft: leathery hide, mammal bone and wild meat.

## 3. Components

Components are materials, kept in the Material Vault like resources, made at a crafting station by a component schematic (`Component =` its output, `OutputCount =` how many). A batch's quality is its materials' score (0 to 1000), up to 100 more by its crafter (70 of it level, 30 two Experimentation perks) and up to 50 either way by luck, rolled each craft (`component_quality`, 2026-12-31; its materials alone before), in steps of 50 (`cmp_<id>_q<NNN>`, all five stats that number), so batches of near quality stack and a recipe's grade counts its components' quality as it does a resource's. Components take no grade, Mk or sockets, and factories don't make them.

| Component | Made by | From (one craft) |
|---|---|---|
| Metal Fasteners | Tailor, Armorsmith, Weaponsmith, Droid Engineer, Shipwright, Architect | metal 3 |
| Synthetic Cloth | Tailor, Armorsmith | fiberplast 3, inert petrochemical 1 |
| Fiberplast Panel | Tailor, Armorsmith | fiberplast 2, metal 1 |
| Hide Padding | Tailor, Armorsmith | hide 3, wooly hide 2, fiberplast 1 |
| Electronics Module | Droid Engineer, Weaponsmith, Armorsmith, Shipwright, Architect | metal 2, inert petrochemical 1, copper 1, inert gas 1 |
| Blaster Power Handler | Weaponsmith | inert petrochemical 1, copper 1, ore 1, reactive gas 2 |
| Blaster Barrel | Weaponsmith | metal 3, crystalline gemstone 1 |
| Weapon Stock | Weaponsmith | metal 3, inert petrochemical 1 |
| Vibro Unit | Weaponsmith | steel 2, solid fuel 1, copper 1 |
| Bone Segment | Armorsmith | bone 3, metal 1 |
| Shell Segment | Armorsmith | scaley hide 3, ferrous metal 1 |
| Armor Plate | Armorsmith | steel 2, aluminum 1, inert petrochemical 1 |
| Composite Plate | Armorsmith | intrusive ore 2, solid fuel 1, aluminum 1 |
| Energy Layer (laser) | Armorsmith | metal 2, inert petrochemical 1, inert gas 1 |
| Kinetic Layer (ballistic, melee) | Armorsmith | metal 2, inert petrochemical 1, amorphous gemstone 1 |
| Blast Layer (explosive) | Armorsmith | ferrous metal 2, inert petrochemical 1, intrusive ore 1 |
| Electrical Layer (electro) | Armorsmith | copper 2, inert petrochemical 1, siliclastic ore 1 |
| Acid Layer (bio) | Armorsmith | non-ferrous metal 2, crystalline gemstone 1, reactive gas 1 |

The common parts (fasteners, cloth, panels, padding, electronics) are in every trade that uses them, each its own schematic (`sch_cmp_<id>_<profession>`), so no crafter has to buy basics from another; the specialist parts stay with their trade. All are known from level 1.

## 4. Salvage is component recovery

There's no salvage resource any more. Salvaging (the trade, its perks and XP stay) gives back components:

- **Droids**, killed and salvaged where they fall like a creature's harvest: Electronics Modules (a third) and Metal Fasteners, and from a big one (1,000 health and up) a Blaster Power Handler, of quality 200 + 8 a level (at most 900).
- **Breaking gear down** at a station: the components it's made of, about half: a blaster its power handler, barrel or stock and fasteners; armor its segment or plate and fasteners; a shield an Electronics Module; junk by what it is (a hide or fur its creature's hide type, a bone or shell bone or scaley hide, a datapad an Electronics Module, scrap Metal Fasteners). Their quality follows the item's grade: Flawed 300, Standard 500, Fine 650, Exceptional 800.
- **Wreck missions** (salvage sites): fasteners (half), electronics (a quarter) and Armor Plates (an eighth), a lot of them, of quality 300 + 100 a tier.
- Circuit Recovery's extra electronics are Electronics Modules; Tinkerer and Reclaimer work as before.

The three old salvage resources stay as legacy resources that fill their component's slots: Salvaged Durasteel Alloy as Metal Fasteners, Reclaimed Targeting Circuit as an Electronics Module, Recharged Power Cell as a Blaster Power Handler. Existing stacks keep working; nothing makes more. The category's number stays (6), named Component now; old data saying `salvage` reads as it.

There are no salvage nodes: Galaxies had none, and droids, junk and wrecks already give salvaging its work.

## 5. Recipes

Every recipe names types and components, on Galaxies' own as far as they fit our scale (single and double digits, not hundreds). Armor has a recipe per set, not per class: the set's material (its segment or plate), the layer for its main resistance, a Tailor's part, and raw resources that say what it is. Chest amounts (the other pieces their slot's share, as before):

| Set | Class | Chest recipe |
|---|---|---|
| Padded | light | wooly hide 4, fiberplast 3, metal 2; Hide Padding 1, Synthetic Cloth 1, Kinetic Layer 1 |
| Ubese | light | iron 3, steel 2, leathery hide 3; Armor Plate 1, Fiberplast Panel 1, Electrical Layer 1 |
| Tantel | light | avian bone 3, bristley hide 3, aluminum 2; Bone Segment 1, Synthetic Cloth 1, Energy Layer 1 |
| Nomad Marauder | light | leathery hide 3, wooly hide 2, metal 2; Hide Padding 1, Fiberplast Panel 1, Kinetic Layer 1 |
| Mabari Armorweave | light | fiberplast 4, metal 2, inert petrochemical 2; Synthetic Cloth 2, Energy Layer 1 |
| Scout Trooper | light | aluminum 3, inert petrochemical 3, steel 2; Armor Plate 1, Fiberplast Panel 1, Energy Layer 1 |
| Rebel Marine | light | steel 3, aluminum 2, inert petrochemical 2, fiberplast 2; Armor Plate 1, Synthetic Cloth 1, Kinetic Layer 1 |
| Bone | medium | bone 6, leathery hide 3, metal 3, inert petrochemical 1; Bone Segment 1, Fiberplast Panel 1, Kinetic Layer 1 |
| Katarn | medium | steel 5, aluminum 3, inert petrochemical 3; Armor Plate 1, Electronics Module 1, Blast Layer 1 |
| Raider Marauder | medium | leathery hide 4, wooly hide 3, ferrous metal 3; Hide Padding 1, Metal Fasteners 1, Kinetic Layer 1 |
| R.I.S. | medium | aluminum 4, intrusive ore 4, fiberplast 3; Composite Plate 1, Synthetic Cloth 1, Electrical Layer 1, Acid Layer 1 |
| Stormtrooper | medium | steel 5, inert petrochemical 4, aluminum 2; Armor Plate 1, Electronics Module 1, Energy Layer 1 |
| Rebel Battle | medium | steel 4, fiberplast 3, leathery hide 3; Armor Plate 1, Synthetic Cloth 1, Energy Layer 1 |
| Chitin | heavy | scaley hide 8, bone 4, ferrous metal 3, inert petrochemical 2; Shell Segment 2, Fiberplast Panel 1, Kinetic Layer 1 |
| Bounty Hunter | heavy | steel 6, aluminum 4, copper 2, inert petrochemical 3; Armor Plate 2, Electronics Module 1, Energy Layer 1 |
| Composite | heavy | intrusive ore 6, solid fuel 4, aluminum 4, copper 3; Composite Plate 2, Synthetic Cloth 1, Blast Layer 1 |
| Mandalorian | heavy | steel 7, aluminum 4, inert petrochemical 3, copper 2; Armor Plate 2, Electronics Module 1, Energy Layer 1 |
| Warlord Marauder | heavy | leathery hide 6, ferrous metal 5, wooly hide 4; Hide Padding 2, Metal Fasteners 1, Kinetic Layer 1 |
| Shock Trooper | heavy | steel 7, inert petrochemical 4, aluminum 3; Armor Plate 2, Electronics Module 1, Blast Layer 1 |
| Rebel Assault | heavy | steel 6, ferrous metal 4, fiberplast 3; Armor Plate 2, Fiberplast Panel 1, Blast Layer 1 |

Weapons take a power handler and a barrel (rifles and carbines a stock too; slugthrowers fasteners for the feed), melee a Vibro Unit or plain metal; shields an Electronics Module; droids electronics and plates; speeders and ships plates, electronics and fasteners; houses metal, ore and fiberplast with Metal Fasteners where they used salvage; food and medicine their creature and flora types.

## 6. Armor sets' stats

A set's resistances follow its class's identity and its material (docs/ARMOR.md). The three sets that changed class on 2026-12-24 change to fit:

| Set | Was | Now | Why |
|---|---|---|---|
| Padded (light) | ballistic 0.5, explosive 0.5 | ballistic 0.4, melee 0.3, bio 0.3 | quilted layers dull slugs and blades and seal out spores; light armor's bio |
| Bone (medium) | melee 0.5, bio 0.5 | melee 0.5, ballistic 0.3, bio 0.2 | bone turns claws and slugs; medium armor's ballistic |
| Chitin (heavy) | bio 0.7, electro 0.3 | melee 0.4, explosive 0.3, bio 0.3 | hard shell against blades and blasts, sealed against acid; heavy armor's explosive and melee |

The others already fit their class and material.
