# BLOODBATH — session plan (2026-12-08)

## Ideas from "The Blood-Bath (idea board)" slides (all 10 read, no speaker notes)
| Slide | Idea | How it goes into the game |
|---|---|---|
| 2 | Hunger-Games-style battle royale | 15 / 30 player matches, districts, intro broadcast |
| 2 | Different maps and mini games, events | Seeded procedural arenas |
| 2 | Unique weapons, developer maps/weapons | Weapon data assets; dev weapons flagged separately |
| 2 | Trees are climbable | Tree trunks use climbable surface for arm locomotion |
| 2 | Grapple guns from supply drops | Supply-drop loot table (rare item) |
| 2 | Dead players can send heal supply drops | Spectator "sponsor" action → medical drop near a living player |
| 2 | Melee attacks that insta kill | Conflicts with the injury system: kept only for dev weapons (see below) |
| 2 | Multiple possible blood baths (the spawn area) | The Dead Middle = spawn ring + supply pile; layout varies per seed |
| 2 | Traps, proximity chat | Placeable traps (later); VOIP with spatial attenuation |
| 3 | Craft a weapon by bashing 2 sticks together | Stick + stick impact above a speed → crafted club/spear |
| 3 | Milo: pebble-sized dagger, trigger extends blade to player length, insta-kill | Dev weapon |
| 3 | Finley: small pistol, hit blinds screen, 2 shots kill, Finley's own voice says you're dead | Dev weapon; needs Finley's real recording (no AI voice) |
| 4 | Cosmetics: dev T-shirt (undecided), content-creator rewards and shirts | Cosmetic slots (hat / shirt / trousers) |
| 5 | Ban hammer that actually bans people | Not built as a real ban (abuse risk); needs your decision |
| 6–8 | Noah / Archie / Milo suggestions | Empty |
| 10 | Colour wheel instead of fixed skin colours ✅, staff room ✅ | Lobby: colour wheel, clothing slots, PLAY, keypad lobby code, PvP / content-creator boards, staff room |

Copyright note: nothing named or modelled after Hunger Games creatures/places (e.g. "Jabberjays",
"Cornucopia"); the mimic-scream idea would be our own creature.

## Session order (this session → next)
1. ✅ Inspection (Unreal, Blender, slides) — `PHASE1_INSPECTION.md`
2. ✅ Unreal MCP (Epic built-in, tested), `.mcp.json`, `Tools/ue_mcp.py`
3. ▶ C++ module `Bloodbath`
   - BBInjuryComponent — per-part damage, bleeding, downed/bleed-out, treatment, severing (written)
   - BBHandLocomotionComponent — Gorilla-Tag-style arm movement, injury-aware (now)
   - ABBVRPawn — HMD + 2 controllers, replicated hand/head transforms, server-validated movement
   - Compile, restart editor, test in PIE (flat ground, walls, climb, jump, one-arm)
4. Character: copy of Blender file → root bone, clean names, split parts for severing, export FBX, import, physics-asset hitboxes
5. Weapons: grab component, speed-based server hit detection → injury hits; stick crafting; dev weapons
6. Procedural arena: seed from server, Dead Middle reserved first, terrain, biomes, trees, ruins, paths, loot, spawn validation
7. Match flow: lobby, 15/30 players, districts, intro broadcast, elimination, end
8. Audio + lighting polish, VR performance pass
9. Update PROGRESS slide after each step

## Open questions for you
- Collision boxes / hitboxes: not in any .blend file — rebuild in Unreal (current plan) or are they elsewhere?
- Blender: unsaved texture painting in `lowpolymale-1.blend` — please save it.
- Ban hammer: real bans or just a big hammer?
- Stray `python3 -m http.server 8765` sharing `~/sk8te-game` on your network — OK to stop it?
