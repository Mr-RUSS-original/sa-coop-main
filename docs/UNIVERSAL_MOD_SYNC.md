# Universal Mod Sync

> Status: early implementation. The client registry, bounded inventory exchange, compatibility gate, bounded mod-event relay, server-side capability policy checks and first public C++ SDK facade are implemented on `feature/universal-mod-sync`. This is not yet a production-ready universal mod runtime; adapter-level owner validation, typed schemas, automatic snapshot/resync orchestration and external plugin ABI remain open; generation-safe entity and bounded snapshot primitives are available to SDK mods.

## Goal

Universal Mod Sync (UMS) lets players in one SA:COOP session use compatible mods together. It covers more than custom models: gameplay events, abilities, weapons, scripted activities, mission triggers, world entities and optional UI state can be synchronized when a mod exposes a deterministic network contract.

UMS does not promise that arbitrary single-player mods become multiplayer-safe automatically. A mod that changes local game memory, runs opaque CLEO logic, or relies on client-only timing needs an adapter or an SDK integration.

## Design principles

1. **Opt-in authority.** A mod declares which state is authoritative (host, entity owner, or server) and which events may be sent by peers.
2. **Compatibility before execution.** Peers exchange mod identifiers, versions, protocol versions and capability hashes before a feature is enabled.
3. **No remote code execution.** Peers exchange validated data/events, never executable scripts, DLLs, CLEO bytecode or arbitrary memory patches.
4. **Graceful degradation.** Missing or incompatible mods disable only the affected feature unless the mod explicitly marks itself session-required.
5. **Bounded and validated messages.** Every event has a stable schema, size limit, rate limit, sender/ownership checks and versioning.
6. **Game-thread safety.** Game API calls and mod callbacks run on the game thread. Network receive handlers enqueue validated work rather than touching game state directly.
7. **Backward compatibility.** Existing SA:COOP message IDs and payloads remain unchanged. New IDs must be selected only after auditing the complete protocol enum and documenting them in the protocol reference.

## Integration model: automatic discovery + SDK

### Automatic discovery

The client scans known mod metadata locations and supported loader manifests. Discovery produces a local inventory; it does not attempt to reverse-engineer arbitrary code.

A discovered mod can be classified as:

- **Asset-only:** model/texture/audio pack. Verify a stable content fingerprint and report missing or mismatched assets.
- **Manifest-declared:** a mod ships a UMS manifest describing its ID, version, capabilities and compatibility requirements.
- **Adapter-supported:** a known loader/mod family has a maintained adapter which maps its documented behavior to UMS events.
- **Unknown:** visible in diagnostics but not synchronized.

The exact ModLoader/CLEO discovery paths and supported metadata formats must be confirmed against the project's supported game installations before implementation.

### SDK integration

Complex mods use the SDK to register a descriptor and subscribe to session/entity lifecycle callbacks. They publish semantic events such as ability.started, weapon.mode_changed, mission.objective_updated or vehicle.custom_state; they do not send raw pointers or game addresses.

The public SDK compatibility query waits for all expected peer inventories, while treating legacy peers as unsupported. Do not activate synchronized gameplay while the state is `Pending` or `RequiredMismatch`:

```cpp
const auto report = coop::modsync::sdk::Compatibility();
if (report.state != coop::modsync::NegotiationState::Ready) {
    // Keep synchronized gameplay inactive until the session is compatible.
    return;
}

const std::string key = "com.example.my_mod:ability.started";
if (!coop::modsync::sdk::IsEnabled(key)) return;
```

The first public C++ facade is available in `shared/lib/mod-sync/ModSyncSDK.h` under `coop::modsync::sdk`. It exposes registration, compatibility queries, capability enablement and event send/receive without requiring mod authors to call the internal `Session` API.

Example:

```cpp
#include "shared/lib/mod-sync/ModSyncSDK.h"

using namespace coop::modsync;

void InitializeMyMod() {
    ModDescriptor mod;
    mod.id = "com.example.ability";
    mod.name = "Example Ability";
    mod.version = "1.0.0";
    mod.capabilities.push_back({
        "ability.started", 1, Authority::Host, Transport::Reliable, 128, true
    });
    const auto result = sdk::RegisterMod(mod);
    // Check result == RegisterResult::Added before proceeding.
}

void OnSessionReady() {
    const std::string key = "com.example.ability:ability.started";
    if (!sdk::IsEnabled(key)) return;

    sdk::SetEventHandler(key, [](uint8_t sender, const std::vector<uint8_t>& payload) {
        // Decode and validate the event payload before changing game state.
    });

    // Send only when the local capability is enabled and authority permits it.
    const std::vector<uint8_t> payload{0x01, 0x02}; // example encoded event bytes
    sdk::SendEvent(key, payload, Transport::Reliable);
}
```

Register descriptors before connecting so they are included in the session inventory. Event callbacks are invoked on the game thread during the normal session update. The facade intentionally exposes bounded byte payloads rather than guessing a serialization format; each mod owns its schema decoder and must validate all values and entity ownership. A stable C ABI or IPC bridge for external plugins is a later milestone.

## Runtime architecture

### 1. Mod registry

Each mod is identified by a reverse-domain or publisher-qualified ID, for example com.example.vehicle_pack. Its descriptor contains:

| Field | Meaning |
| --- | --- |
| id | Stable, globally unique mod identifier |
| version | Human-readable mod version |
| apiVersion | UMS SDK contract version |
| contentHash | Optional deterministic hash of sync-relevant assets/config |
| capabilities | Feature IDs and their schema versions |
| requirements | Required/optional dependencies and version ranges |
| flags | Whether the mod is required for joining or only for a feature |

The registry computes a deterministic compatibility result per capability. A mismatch in one capability must not disable unrelated capabilities.

### 2. Compatibility handshake

At session join and resync:

1. Client sends its UMS protocol/API version and bounded mod inventory.
2. Each client waits until it has inventories from all current remote peers.
3. Each client computes the same capability intersection and detects required-mod/capability mismatches.
4. Gameplay integration must gate mod events until the report is `Ready`; a `RequiredMismatch` must be handled by the session policy.
5. A changed inventory during a session triggers a controlled resync or disconnect if a required dependency is lost.

Do not trust client-reported names or hashes as proof that code is safe. They are compatibility signals, not attestation.

### 3. Event transport

Use the existing SA:COOP transport and channel semantics where possible:

- Reliable ordered events for one-shot actions and mission transitions.
- Unreliable sequenced state for continuously changing values.
- Bulk transfer only for bounded, explicitly approved data; never executable content.

The current protocol relays game messages (IDs at or above 64). UMS event ID 189 is a bounded exception: the server parses its envelope and checks the sender's declared capability, channel, payload limit, authority and recipient compatibility before forwarding. It does not interpret mod-specific payload semantics.

The current `G_MOD_EVENT` envelope carries a fully qualified capability key (`mod-id:capability-id`), a sender-local 16-bit sequence and a length-prefixed payload. The receiver rejects duplicate and stale sequence numbers per sender/capability (with wrap-safe ordering). The capability declaration supplies schema version, authority, transport and maximum payload size; the server checks those fields against both sender and recipient inventories. Entity handles are currently carried by mod-defined payload schemas; a common event envelope field is a future extension.

### 4. Authority and entity lifecycle

Every synchronized entity/event declares an authority policy:

- **Host-authoritative:** missions, shared world rules and global scripted state.
- **Owner-authoritative:** player-owned vehicles, peds or mod-created entities.
- **Server-validated:** membership, sender identity, quotas and routing policy.

Entity references must include a network ID plus a generation/lifetime discriminator so stale events cannot affect a newly reused ID. Ownership transfer must be explicit. Late joiners receive a snapshot followed by ordered events.

The first reusable SDK primitive is in `shared/lib/mod-sync/ModSyncEntities.h`:

- `EntityHandle` identifies an entity by authenticated owner peer ID, 16-bit entity ID and 32-bit generation.
- `EntityRegistry::Create` allocates a local handle and increments the generation whenever an ID is reused.
- `AcceptRemote` and `Retire` require the sender ID to equal the handle owner and reject stale generations.
- `IsLive` lets an adapter reject delayed events targeting retired/reused entities.
- `BuildSnapshot` and `ApplySnapshot` encode/decode a bounded v1 owner snapshot (up to 682 entities / 4096 bytes). Snapshot application validates the complete payload before replacing that owner's live set and rejects generation rollback.
- `RemoveOwner` clears an owner's state when that peer leaves and its numeric peer ID may later be reused.

Example:

```cpp
#include "shared/lib/mod-sync/ModSyncEntities.h"

coop::modsync::sdk::EntityRegistry entities;
coop::modsync::sdk::EntityHandle handle;

// On local entity creation:
if (!entities.Create(coop::Net().MyId(), 42, handle)) return;

// Include handle.ownerId, handle.entityId and handle.generation in the mod event payload.
// On receive, bind ownership to the authenticated sender, not to an owner ID trusted from payload:
coop::modsync::sdk::EntityHandle remote{senderId, entityId, generation};
if (!entities.AcceptRemote(senderId, remote) || !entities.IsLive(remote)) return;

// For late join/resync, send BuildSnapshot() bytes through a negotiated reliable capability;
// receiver calls ApplySnapshot(authenticatedSenderId, bytes.data(), bytes.size()).
```

This is a reusable client-side SDK primitive, not yet an automatic session snapshot service: mods must register a reliable capability, request/send snapshots on their lifecycle hooks, and call `RemoveOwner` from their peer-leave hook. The generic UMS relay does not yet inspect entity handles inside mod-specific payloads, and `Owner` authority remains an adapter-level validation contract.

### SDK snapshot recovery

The public SDK exposes `SetSnapshotHandler(capabilityKey, provider, consumer)` for mod-owned state. The provider is called on peer join and peer resync; its bounded snapshot is queued while negotiation is pending and sent as a reliable UMS event once the capability is enabled. The consumer receives the authenticated sender ID and payload and must validate and atomically apply the mod-specific state. Snapshots are broadcast through the existing relay (the protocol currently has no per-recipient UMS event route), so existing peers may also receive the same full-state snapshot. The mod must declare the snapshot capability as reliable and keep its encoded payload within the 4096-byte event limit.

Optional peer lifecycle callbacks are available through `SetPeerLifecycleHandlers`. Pending snapshot sends are retried on the game thread, paced to at most one every 20 ms (below the server's 60-events/second sender limit), and cleared at session end. This is SDK-assisted recovery, not transparent serialization: each mod owns its snapshot format, provider, validation, and consumer. Chunking snapshots larger than 4096 bytes and targeted delivery remain future protocol work.

## 5. Feature domains

| Domain | Examples | Primary sync shape |
| --- | --- | --- |
| Assets | custom vehicles, skins, objects, audio | fingerprints + availability |
| Entities | custom vehicles, peds, props | create/update/remove + ownership |
| Gameplay | abilities, weapon modes, equipment | validated semantic events + state |
| Scripts | triggers, interactions, side activities | host-authoritative events |
| Missions | objectives, stages, checkpoints | snapshots + ordered transitions |
| World | doors, destructibles, physics modifiers | authoritative state |
| UI | markers, timers, mod menus | replicated presentation state only |

UI synchronization must never be treated as authorization. A visible button or marker cannot grant a gameplay action.

## Security and stability requirements

- Reject unknown mod IDs, capabilities, schema versions and malformed payloads.
- Enforce per-event and per-peer byte/rate budgets.
- Validate sender identity and entity ownership for every event.
- Clamp numeric values and validate enum ranges before applying them to the game.
- Avoid unbounded strings, allocations and nested payload structures.
- Do not let network callbacks invoke game functions directly.
- Do not load or execute files received from peers.
- Keep a per-session diagnostic log of negotiation and rejected events.
- Treat hashes as mismatch detection, not anti-cheat guarantees.

## Integration with current SA:COOP code

The client already has a coop::Module lifecycle with install, session, peer, game, frame and render callbacks, and modules are registered through coop::core::RegisterModule. This is the natural lifecycle integration point for the first client-side UMS service.

The current network protocol uses one-byte message IDs. IDs below 64 are service messages handled by the server; IDs 64 and above are relayed game messages. Existing IDs occupy several ranges, including high IDs that are not declared in numerical order. No new ID may be chosen by assuming a gap is free.

Before wiring UMS into the transport, implementation must inspect the complete MsgId enum, server dispatch/relay code, packet-size limits, channel mapping, build files and protocol documentation.

## Current implementation status

The client now provides a bounded in-process registry for SDK-registered mods, descriptor validation, duplicate-ID rejection and exact capability compatibility checks. It is registered through the normal client module lifecycle.

The first network slice reserves service IDs 13 and 37 and exchanges bounded (maximum 8 KiB) metadata inventories. A client advertises UMS support in an optional trailing hello field and sends its inventory after welcome; the server advertises its own support in an optional trailing welcome field. The server stores each inventory once per connection and forwards it only to UMS-aware peers. It explicitly reports peers as pending, inventory-capable or legacy. A client connected to an old server detects the missing welcome flag and treats all peers as legacy; old clients ignore the optional hello/welcome extensions and never receive UMS service messages.

This now includes a client-side negotiation report: it waits for the expected number of peer inventories, enables only capabilities whose schema/authority/transport match across all peers, and flags missing required mods or capabilities. Optional mismatches are reported as disabled without disabling unrelated capabilities. The game flow now waits for the negotiation report before loading the host world or starting the host's shared game. A `Pending` report keeps the connection in the compatibility-check phase; `RequiredMismatch` aborts the session with a user-facing error. Optional mismatches remain disabled and do not block startup. The compatibility gate blocks shared-world startup on required mismatches. The UMS event path consumes the enabled capability set and applies transport-level and declared-policy checks. Manifest discovery, owner-entity validation, snapshots/resync, typed schema helpers and external plugin ABI remain pending. No executable files or mod code are transferred.

## Delivery plan

### Milestone 0 — repository audit
- Map protocol IDs, server relay behavior, packet limits and channel mapping.
- Identify client build registration and module lifecycle.
- Confirm supported ModLoader/CLEO layouts and current asset handling.
- Record compatibility constraints and test strategy.

### Milestone 1 — manifest and registry
- Define a versioned manifest format and parser with strict size/field limits.
- Add local discovery for manifest-declared mods.
- Build a deterministic inventory and capability compatibility report.
- Add diagnostics; no gameplay event transmission yet.

### Milestone 2 — negotiation and transport
- Add the UMS handshake and negotiated capability set.
- Add a bounded event envelope and reliable/state transport paths.
- Add server-side size, rate and session-membership checks.
- Document and reserve message IDs only after the protocol audit.

### Milestone 3 — SDK and lifecycle
- Add public registration, callbacks, event schemas and entity handles.
- Queue inbound callbacks onto the game thread.
- Add ownership transfer and late-join snapshot/resync.

### Milestone 4 — first adapters and examples
- Implement asset fingerprint reporting.
- Add one narrow, testable gameplay adapter and a sample SDK mod.
- Add automated protocol/compatibility tests before expanding domains.

### Milestone 5 — expand feature coverage
- Add supported adapters for documented mod families.
- Add mission/script/UI capabilities with explicit authority.
- Publish SDK documentation, examples and a compatibility catalogue.

## Acceptance criteria for the first usable release

- Two clients with the same manifest negotiate the same enabled capability set.
- A missing optional mod disables only its capabilities and reports why.
- A required-mod mismatch aborts startup before either side loads/starts the shared world.
- Malformed, oversized, stale or unauthorized events are rejected without crashing or mutating game state.
- Late join/resync restores the current state without replaying unsafe historical actions.
- Existing unmodified SA:COOP sessions continue to work unchanged.

- UMS handshake timeout: if a client advertises UMS but does not submit its inventory within 10 seconds, the server marks it unsupported and informs UMS-aware peers. This prevents a stalled connection from holding negotiation in `Pending` forever.


### UMS event relay (initial transport slice)

- Reserved currently unused relayed message ID 189 for `G_MOD_EVENT`.
- Added a bounded event envelope (capability ID, sequence, payload), reliable/state channel restriction, and a 60-events/second sender limit.
- Server forwards custom events only to peers with a completed non-empty UMS inventory; legacy and inventory-unavailable peers are excluded.
- 


The public client SDK entry points are exposed in `shared/lib/mod-sync/ModSyncSDK.h` under `coop::modsync::sdk`: `RegisterMod`, `Compatibility`, `IsEnabled`, `SendEvent`, `SetEventHandler` and `ClearEventHandler`. Keys are fully qualified as `mod-id:capability-id`. Sending and dispatch require the capability to be negotiated as enabled. `Host` authority is enforced by clients (only the host may send; receivers accept only the host); `ServerValidated` events are deliberately rejected because no server-side validator contract exists yet. The server parses inventories and checks declared capability metadata before routing. `Owner` authority still represents a mod-level ownership contract: the server cannot infer ownership of arbitrary mod entities, so adapters must validate owner identity and entity generation before applying gameplay effects.


Server-side capability enforcement is now part of the relay path: inventories are structurally validated and reduced to a capability allow-list; event sends must match the sender's declaration and declared transport/size; Host-authority events must come from the host; ServerValidated remains denied; recipients must advertise matching mod identity and capability wire metadata. This is still not an application-level validator for arbitrary gameplay payload semantics.
