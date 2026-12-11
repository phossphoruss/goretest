# BLOODBATH — progress log

Status key: DONE (implemented + tested) · BUILT (implemented, not yet tested in VR) · IN PROGRESS · BLOCKED · NOT STARTED

## 2026-12-08

### Inspection — DONE
- Unreal 5.9 Preview 2 project `bloodbathDemo` (was the stock VR template), Blender character `~/lowpolymale-1.blend`, all 10 idea-board slides. See `PHASE1_INSPECTION.md`, `SESSION_PLAN.md`.
- Character saved for you (textures packed + PNGs in `~/lowpolymale-1_textures/`).

### Tooling — DONE
- Unreal MCP: Epic's built-in server on `127.0.0.1:8000/mcp`, tested; registered in `.mcp.json`; CLI `Tools/ue_mcp.py`.
- C++ module `Bloodbath` added to the project; builds with the engine's bundled clang.
- Automated tests: `Automation RunTests Bloodbath` (headless: see bottom).

### Injury system (`UBBInjuryComponent`) — DONE (automated tests)
- 10 body parts, server-only damage from impact speed × weapon severity × damage kind × body part.
- Cut / stab / blunt; bleeding per wound with clotting; severing takes distal parts (upper arm → forearm + hand).
- Downed (incapacitated) at 45% blood, bleed-out, revive, treatment; head trauma; no health bar anywhere.
- Arm/leg function values feed locomotion (injured arm pushes weaker, severed arm can't push).
- Tests: damage + severing, bleed-out + treatment + revive.

### Arm locomotion (`UBBHandLocomotionComponent`) — DONE (automated tests), not yet felt in a headset
- Gorilla-Tag-style: hands stop at surfaces, pushing moves the body, release keeps momentum (jumps), wall pushes,
  climbing anything with collision, gravity/drag/friction/speed caps, hitch protection.
- Tests: fall and land, push-off lift (+49 cm), jump (303 cm/s), wall push (40 cm), severed arm can't push.

### VR pawn (`ABBVRPawn`) — BUILT
- Headset-locked camera, 2 motion controllers, hand colliders at real (collision-stopped) hand positions.
- Owner sends pose 30×/s; server rejects impossible speeds and over-long arms; others see smoothed pose.

### Environment kit (Blender → Unreal) — DONE
- `Tools/blender/build_env_kit.py` → `Art/bloodbath_environment.blend`, FBX in `Art/Export`, assets in `/Game/Bloodbath/Environment`.
- 5 giant climbable trees (22–40 m tall, 4–6 m trunks, thick branches; collision = the mesh, so every branch is climbable),
  bushes, grass, log, stump, ruin walls, pillars, arch, rubble, crate, start plinth, Dead Middle monolith.
- Wooden shack and watchtower removed (you're making structures).

### Procedural arena (`ABBArenaGenerator`) — DONE (automated tests)
- Server picks a seed, replicates it; every machine builds the identical arena (tested: same seed → identical hash).
- THE DEAD MIDDLE reserved first, always at the centre: flat basin, one start plinth per player, monolith, 14–22 supply crates,
  broken pillar ring, arch gates where routes enter, wall fragments for cover.
- 4–6 walkable routes out of the Dead Middle, optional shallow river, mountain rim boundary, 4 biome quadrants
  (forest, dark woods, rocky highland, meadow), 4–6 ruin sites with loot, spaced giant trees, ~2,000 instanced props.
- Loot spots: rare/uncommon in the Dead Middle, uncommon/rare at ruins, common spread through the outer areas (most loot is outside the centre).
- Tests (7 seeds, 15 and 30 players): Dead Middle present, spawn count correct, spawns clear, routes walkable, all layouts different.
- Level: `/Game/Bloodbath/Maps/L_Arena` (sun, sky, fog, generator).

### Arena art pass (your feedback: "looks too vibecoded") — DONE
- Scattered rocks removed. Woodland now grows in groves with clearings and tree lines along roads.
- One village per district on the outer ring (4–6 houses around a square, well, lanterns, fences, 2 banners in the district colour);
  every road runs from a village to the Dead Middle. 15 players → 5 districts, 30 → 10 (configurable).
- Houses (4 kinds, incl. 2-storey with ladder) are hollow with doors/windows; collision = mesh, so you can walk in and climb them.
- Dead Middle paved with a ~60 m flagstone plaza; plinths stand on it.
- Ground colour painted into a texture over the arena (biomes, dirt roads, mud, paving).
- Dense grass (3 kinds incl. flowers). Material bends grass away from the 8 nearest hands/bodies (`MPC_GrassTouch`, fed by the pawn every frame) — BUILT, not yet seen in VR.
- Tests: 8 seeds, villages = districts, ≥4 houses each, roads walkable, spawns clear.

## 2026-12-11

### Hands (Gorilla Tag style) — DONE (Blender checks + in-game)
- 2 fingers + thumb per hand, same skin as the arm, faceted low-poly (~650 tris), one surface stitched into the wrist (no cuff/seam).
- Finger bones (3 per digit) + a grip bone per hand. Grip curls middle finger + thumb, trigger curls the index.
- `Tools/blender/add_hands.py` → `SK_Player`, `SK_PlayerArms` (first-person arms), new severed-hand pieces. Import: `Tools/ue_import_player.py`.

### Your body is invisible to you, your arms are not — DONE (automated test + PIE screenshots)
- Full body hidden from its owner (others see it, you still see your shadow); owner-only arms mesh; IK arms to the real hand positions.

### Hitboxes — DONE (automated tests)
- One capsule per body part (10), following the posed body. Server keeps ~1 s of history: hit checks against where the target WAS (lag compensation, targets only). Severed parts stop being hittable.

### Player movement in the real game — DONE in desktop test, NOT YET felt in a headset
- New game mode: the game now spawns the BLOODBATH VR player on a Dead Middle plinth in `L_Arena` (before: the template's pawn and map).
- Desktop test controls (no headset): mouse look, W = arm-run, Space = arm-jump, F / mouse buttons = fists. Measured: ~5.3 m in 3 s, jump ~1.4 m.

### Cleanup — DONE
- Spawn bug fixed (players fell through the world in PIE), PIE mobility warnings gone, 2 meshes pointing at deleted materials fixed, instanced-mesh flag saved on 7 materials, old broken Python bridge removed, `.blend1` backups and caches removed.
- All 10 automated tests pass.

### Heart Tree + Dead Middle clean-up (later 11 Dec) — DONE (Blender checks + in-game screenshots)
- Huge climbable Heart Tree (~70 m) in the centre of the Dead Middle, replacing the monolith (Milo's request).
- Found with an unlit/no-shadow check: every tree's bark was built inside out (a winding bug in the kit's tube code), so trunks
  rendered from the inside. Fixed at the source; all 6 giant trees and both bushes re-exported and re-imported.
- Branch tips now taper to a point; Heart Tree leaf cards are normal-sized (no giant flat shards).
- 12 hanging lanterns (dark metal cage, warm glowing panes, rope) with a small warm light each.
- Removed the crates and the stone wall blocks from the paving (loot spots kept for later).
- All 10 automated tests pass. PROGRESS slide: new screenshots + changelog.
- NEXT: Rolex-style watch on the left wrist (Milo).

### Gore test level — DONE (play-tested with a scripted mouse swing)
- Open `/Game/Bloodbath/Maps/L_GoreTest` and press Play. A sword-sized flat blade and a dummy player.
- Left mouse on the sword: grab + drag (swing fast to cut). Wheel: tilt. Shift+wheel: nearer/further. Q/E: roll.
  Right mouse: look. WASD: move. R: new dummy (clears blood and pieces). T: reset sword. H: show hitboxes.
- Hits go through the real hitboxes + injury rules: edge-first = cut (can sever), tip-first = stab, flat = slap.
  Tested: a fast swing took the forearm off (physics piece on the floor, stump pulsing, blood 100% -> 93%).

### Watch (Milo: left wrist, like a Rolex) — DONE (in-game close-up checked)
- Submariner-style dive watch (no Rolex name/logo: trademark): steel case + crown guards, knurled green bezel,
  green dial, white lume markers, Mercedes-style hour hand, 3-link steel bracelet. Part of the player mesh, so you
  see it on your own arm and others see it too; comes off with the forearm.
- The hands show the real local time (checked 16:03: hour just past 4, minute just past 12, second near 9).

### Known issues
- Plaza paving and the rocky-highland/mountain ground are a bit too pale.
- Editor crash caused by `MaterialEditingLibrary.DeleteAllMaterialExpressions` (engine bug) — avoided now.

### Not started yet
- Character import + per-part split for severing, weapons/grabbing, loot items, lobby (colour wheel),
  match flow (districts, intro broadcast, elimination), audio, VR comfort pass.

### Blocked
- Quest packaging: Android SDK not installed.

Run tests headless:
```
UnrealEditor-Cmd bloodbathDemo.uproject -ExecCmds="Automation RunTests Bloodbath; Quit" -unattended -nullrhi
```

## Art pass 2 (8 Dec 2026)
- Trees: one continuous bending trunk, roots that go into the ground, curving branches. Leaves are leaf-texture cards with collision turned off, so players can climb into a canopy and hide. Bark and branches still collide (complex-as-simple).
- Bushes are leaf cards too. Textures are painted by Tools/textures/paint_textures.py.
- Ruins: walls and arches built from plain low-poly blocks, broken down unevenly at the top, sunk 40 cm into the ground. Pillars, short pillars and rubble removed from the kit and the generator. Added SM_RuinWall_C.
- Stretched-texture style: one soft ground texture across every 40 m, and a low-detail stone texture across ~12 m with moss on top faces. Rocky ground colours darkened.
- All 4 test suites pass after the change.
- Do not close Unreal's floating windows with xdotool windowclose: it crashed the Vulkan RHI once. Move or minimise them instead.
