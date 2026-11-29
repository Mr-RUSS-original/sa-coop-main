# Busy Pedestrians synchronization for SA:COOP

This integration targets the Busy Pedestrians (Peds Events Project) archive supplied with the project. It uses the CLEO `.txt` sources in `Busy Pedestrians/cleo` to recognize the mod's script-created NPCs.

## What is synchronized

- **NPCs created by the Busy Pedestrians scripts:** the nearest player is selected as the deterministic owner. That client's NPC is announced through the existing `G_PED_CREATE` / `G_PED_SYNC` path; other clients render it as a mirror. A local duplicate created by the same CLEO event is hidden when the owner's matching network copy arrives.
- **NPC movement and actions:** existing `PedSyncState` carries position, velocity, heading, health, weapon, vehicle/seat state, aim, and action animation. The mirror replays the actions using SA:COOP's existing ped task/animation logic.
- **Objects held or attached to shared NPCs:** the existing `Props` feature (`G_PROP`) detects objects held by shared peds or attached to them and recreates their model, attachment, size, visibility, and object animation on other clients.
- **Script-created vehicles:** they continue through the existing vehicle ownership and vehicle-state synchronization, provided the vehicle is syncable and within the existing interest range.
- **Interiors:** NPCs use the existing `AreaOf` / interior-aware distance rules. A shared NPC in an interior is only relevant to players in the corresponding area.

## Ownership and duplicate prevention

Each recognized Busy Pedestrians script name is hashed into a stable script-family key. When a script marks a ped as `PED_MISSION`, SA:COOP compares that ped's distance to the local player and to the latest positions of remote players in the same area. The nearest player owns it; a tie within two metres is resolved by the lower player ID. A non-owner keeps its local CLEO-created twin hidden until the owner's mirror arrives. The matching key, model, area, and nearby position are used together, so unrelated NPCs are not hidden just because they share a model.

The script-family key is included in `G_PED_CREATE`. The protocol is therefore bumped to **65** and the client version to **0.3.6**. Clients using a different protocol version cannot share a session.

## Installation

1. Install the same Busy Pedestrians archive on every participant's GTA San Andreas installation, including its CLEO scripts, models, IFP, audio, and INI files.
2. Install CLEO+ 1.2.0 or newer as required by the mod's master script.
3. Use the SA:COOP 0.3.6 build from this source tree on every participant.
4. Keep Busy Pedestrians settings and model packs identical between participants. Missing custom models or animation files can make a remote NPC or its animation unavailable locally.

## Current boundaries

This is an integration with SA:COOP's existing entity replication, not a rewrite of every CLEO event script into a single server-authoritative state machine. The NPC, attached/held-prop, and syncable-vehicle layers are shared. Some effects remain local to the game that runs the event: ambient audio/music, camera and screen effects, subtitles/help text, random timing/selection inside scripts, and loose static objects that are neither attached to a shared ped nor tracked by the existing prop/activity systems. A few script events may also create slightly different local scenes before their matching network NPC arrives; the local twin is hidden once a matching owner copy is received.

The nearest-player rule is deterministic for each NPC, but it does not migrate a running CLEO thread or its local variables to a new owner. If the owner disconnects, SA:COOP's existing ped leave handling keeps/adopts the mirror as a normal ped; it does not restart the original Busy Pedestrians event script on another client.

## Validation

Run `python tools/fsd_check.py`, then build with the repository's Windows LLVM-MinGW toolchain (`python tools/build.py client`). A two-client in-game test is still required for visual confirmation, especially for interior scenes, duplicate suppression, attached props, and ownership when players move past each other. Static validation alone is not proof of runtime correctness.
