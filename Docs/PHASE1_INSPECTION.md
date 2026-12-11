# BLOODBATH — Phase 1 inspection (2026-12-08)

Status key: DONE / BLOCKED / NOT STARTED

## Unreal Engine — DONE
- Engine: UE 5.9.0 Preview 2 (CL 60738873), Linux, at `~/Downloads/Linux_Unreal_Engine_5.9.0_preview-2`.
- Project: `~/Documents/Unreal Projects/bloodbathDemo` (Blueprint-only, no `Source/` yet).
- Content is the stock VR template: XRFramework (BP_XRPawn, BP_XRGameMode, BP_GrabComponent,
  BP_Pistol, grab cube, menu, teleport visualiser), XRMannequins hands, VRSpectator,
  LevelPrototyping, Weapons (Pistol/Rifle/GrenadeLauncher). No BLOODBATH-specific assets yet.
- Maps: `L_XRTemplate` (+ lighting sublevel) is the startup + default map.
- VR: OpenXR, OpenXRHandTracking, OpenXREyeTracker, PICOController enabled; Android packaging
  set for Meta Quest 2/Pro/3/3S; forward shading, instanced stereo, mobile multiview on.
  Lumen/VSM/ray tracing/Substrate/Nanite were already turned OFF (backup: `Config/DefaultEngine.ini.bak-bloodbath`).
- C++ toolchain: bundled clang 20.1.8 (`v26_clang-20.1.8-rockylinux8`) + dotnet + make present → a C++ module can be added.
- Android SDK: NOT installed (Turnkey: "Android Studio is not installed correctly") → Quest packaging blocked until installed.

## Unreal MCP — DONE (tested)
- UE 5.9 ships Epic's own MCP server (`ModelContextProtocol` plugin, "Unreal MCP"), enabled by default,
  serving `http://127.0.0.1:8000/mcp` (localhost only). No third-party server needed.
- Tested: initialize handshake, tools/list, list_toolsets (127 toolsets), and `execute_python`
  (inventoried every asset in /Game and every actor in the open level).
- Registered for Claude in `.mcp.json` (server name `unreal`); takes effect in new Claude sessions.
- CLI helper for this session: `Tools/ue_mcp.py` (`list`, `describe`, `call`, `py`).
- Old bridge `Content/Python/init_unreal.py` (port 8765) FAILS on every editor start because a
  stray `python3 -m http.server 8765` (started Dec 6, serving `~/sk8te-game` on 0.0.0.0, i.e. your LAN)
  holds the port. It is now redundant with the official MCP server.

## Blender character — DONE (read-only, nothing changed)
File: `~/lowpolymale-1.blend` (Blender 5.3). **Has unsaved changes**, and the painted texture
`textureFinal` (1024²) exists only in memory (no file path) — save/pack it before closing Blender.

- Objects: `Armature`, `Cube` (the body mesh, parented to Armature with an Armature modifier), Camera, Light.
- Mesh: 496 verts / 458 faces, ONE connected piece, 1 UV map, 2 materials (Principled + image texture).
  Object scale 0.683 not applied. World height 0.43 m (Blender units).
- Shape: low-poly male torso bust — head, torso, two arms ending at the wrist, short stub legs.
  No separate hand meshes or fingers. Suits Gorilla-Tag-style play (arms do the work).
- Rig: 16 deform bones, no root bone, two parentless hip bones:
  spine `Bone`→`Bone.001`→`Bone.002`→`Bone.003`(head); `shoulder/upper_arm/bicep/wrist .l/.r`;
  `hip.l/r`→`stub.l/r`. Generic spine names, arm bones have ~±2 rad roll. No actions/animations.
- Skinning: 392 of 496 verts weighted to >1 bone (smooth blends across joints).
- **Collision boxes / hitboxes: NONE FOUND.** No collision or hitbox objects exist in
  `lowpolymale-1.blend`, its `.blend1` backup, or `~/stick.blend`.

### What has to change before import (proposed, not done)
1. Add a root bone, rename bones to readable names, fix rolls, apply scale; scale so the character
   matches real player height in UE (VR body is driven by HMD + controllers, not animation).
2. Dismemberment: split the single mesh into per-part pieces (head, torso, upper arm, forearm,
   hand-stub, leg-stub per side) with rigid weights at the cut lines plus cap faces, so any part can
   be hidden on the body and spawned as its own simulated actor. Original mesh is kept untouched.
3. Hit detection: per-part physics-asset bodies in UE (query-only hitboxes) — separate from the
   pawn's movement collision (hands + body only), as you described.

## Google Slides — BLOCKED
The screen is locked, so no input reaches Firefox. The deck is "The Blood-Bath (idea board)".
Its thumbnails show at least 7 slides (title, base game main points, custom weapons totals, custom
cosmetics, item for all devs and creators idea, Noah's suggestion, Archie suggestions). Only slide 1
has been read. The in-app browser is not signed in to Google.
