# City Verticality

Ideas for making Galaxies cities climbable, for when open-world battles are
fought in them ([Roadmap](ROADMAP.md) Stage 14). **Nothing here is built or
decided.** It records a 2026-11-29 discussion so the options and the numbers
behind them aren't lost.

## The problem

Battles in Galaxies cities should use roofs, ledges and balconies, not only
the streets. Galaxies never expected anyone up there, so its collision
doesn't describe them.

What the city export uses today ([Architecture](ARCHITECTURE.md), "Cities"):

- An object's collision is its appearance's own collision extent: a
  collision mesh, or boxes and cylinders, or several of those together
  (`tools/swg/appearance_collision.h`).
- Its floors (`.flr`) are walked on, with walls where an edge can't be
  crossed. A building's collision is its outside's extent plus every cell's
  floor.
- Everything is written as world-space triangles into one collision file per
  planet, the same format as a Battlefront map's props.

The drawn meshes do have the roofs, awnings, ledges and stairs. The gap
between what is drawn and what is collided with is the thing to close.

Not yet measured: how far each model's extent departs from its drawn mesh.
Some extents are collision meshes and may already be close.

## Why it can be done at scale

The work is per model, not per placement. Counted across the 11 planet
exports on disk on 2026-11-29 (`game/imported_assets/terrain/*.objects.json`,
creatures and particle effects left out, the same model on different planets
counted once):

| Kind | Unique models | Placements | Models covering 50% | 80% | 95% |
|---|---|---|---|---|---|
| Buildings (with interiors) | 78 | 534 | 12 | 35 | 59 |
| Outdoor props | 622 | 24,016 | 42 | 152 | 332 |
| Furniture (inside buildings) | 256 | 11,277 | 27 | 85 | 160 |

Mos Eisley is in two of those exports (`tatooine` and
`tatooine_mos_eisley`), so its placements may be counted twice. The model
counts are unaffected.

So fixing 12 building models by hand, if it came to that, covers half of all
building placements. The most placed are `thm_tato_house_sml_s01_fp1` (65),
`mun_all_military_storage_shed_impl_s01` (38) and `thm_tato_house_m_s01_fp1`
(35).

## Ideas

In the order they seem worth trying.

### 1. Standable surfaces from the drawn mesh

Keep the Galaxies extents as walls. Add the drawn mesh's up-facing triangles
as floors.

- `core::World` already sorts map triangles by slope: up to 55 degrees
  facing up is ground, facing down is an underside that characters pass,
  steeper pushes them out. So no new collision rules are needed.
- A single-sided awning becomes a one-way platform for free: stood on from
  above, jumped through from below.
- Leave out transparent and cutout materials, so banners and cables don't
  hold anyone up.
- Where an extent's box stands above the drawn roof, its top is an invisible
  floor and has to be trimmed or dropped.
- Shots could use the drawn mesh too (`blocks_shots` is its own bit), so an
  archway that draws open doesn't stop blaster fire.

### 2. Voxelize the messy models

Where a drawn mesh is too leaky or cluttered to use directly: rasterize the
model into voxels of about 25 cm, flood-fill from outside so the inside is
solid, and build collision from that. Navmesh generators work this way.

- It doesn't care how the mesh was modelled.
- It yields "a body fits here" data directly, which bots and ledge detection
  both need.
- A variant: store each model as columns of solid spans (a floor and a
  ceiling height per span) instead of triangles. Cheap to query and
  deterministic, which suits server and client predicting alike.

### 3. Movement verbs instead of finer collision

Jump height is 1.78 m and `step_up` is 0.5 m (`core/include/swbfo/core/movement.h`).
A single-storey roof is out of reach however good the collision is, so
collision alone doesn't make a city climbable.

- A mantle or ledge-grab. Ledges are found offline (a floor edge over a
  drop, or a wall top with room to stand above it) and baked next to the
  collision, the way lifts are (`core::Lift`). The move is then between two
  points the server has already checked.
- Climbable surfaces marked on models: ladders, crate stacks.
- Gear that gets you up: a grapple, a jetpack. Both fit the gear-slot design.

### 4. A battle dressing layer

Galaxies cities weren't laid out for vertical routes, so add them. Crate
stacks against walls, scaffolds, planks between roofs, all from Galaxies'
own prop kit, placed per town in a layer of its own.

- A tool could propose spots: roof pairs a jump apart, walls with room for a
  stack at their foot.
- It only needs doing in towns that host battles.

### 5. Per-model overrides and an audit

- A small patch file per model: add a volume, remove one, mark a surface
  no-stand or climbable. Per model, so one fix reaches every placement.
- An audit tool that compares each model's drawn mesh with its collision and
  reports invisible floors, holes and spots a body gets stuck in, worst
  first. This is what makes the hand-fixing in the table above targeted.

## Costs to plan for

- **Memory.** Collision is baked as world-space triangles per planet;
  Tatooine's file is 18 MB today. Drawn-mesh collision would multiply that.
  The likely answer is to store each model's collision once and place it by
  transform, which changes how `core::World` holds its solids.
- **Bots.** `core::NavGrid` knows walking and dropping. It needs jump,
  mantle and climb links, or bots stay on the ground while players take the
  roofs.
- **Interiors.** Leave them on Galaxies' floors. Rooms are 2.5D by design
  and the gain is outdoors.
- **Roofs over rooms.** The terrain is cut away under a building's rooms
  (`core::TerrainHoles`). A roof a player can stand on must be solid
  everywhere over those holes.
- **Prediction.** Server and clients must load the same derived collision,
  as they do today.

## Open questions

- How coarse are the extents really? Measure before choosing between ideas
  1 and 2.
- Does a mantle belong to everyone, or to gear or a perk?
- Which towns host battles first? That sets which models matter.
- Is a jump of 1.78 m right for city fighting, or does the open world want
  its own value?

## A first step

Run the audit from idea 5 on the 12 most placed building models, then try
idea 1 on them in Mos Eisley. That shows how much the drawn meshes give for
free before anything larger is committed to.
