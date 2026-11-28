#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "shared/lib/mod-sync/ModSync.h"
#include "shared/lib/mod-sync/ModSyncEntities.h"

namespace coop::modsync::sdk {

// Register once during mod/plugin initialization, before connecting to a session.
RegisterResult RegisterMod(const ModDescriptor& descriptor);

// Returns the current session-wide capability intersection. Pending and required-mismatch
// sessions must not execute synchronized mod gameplay.
NegotiationReport Compatibility();
bool IsEnabled(const std::string& capabilityKey);

using EventHandler = std::function<void(uint8_t senderId, const std::vector<uint8_t>& payload)>;
using SnapshotProvider = std::function<bool(std::vector<uint8_t>& snapshot)>;
using SnapshotConsumer = std::function<void(uint8_t senderId, const std::vector<uint8_t>& snapshot)>;
using PeerLifecycleHandler = std::function<void(uint8_t peerId)>;

// Capability keys use "mod-id:capability-id". Callbacks run from Session::Update on
// the game thread; validate payload semantics and entity ownership before applying them.
void SetEventHandler(const std::string& capabilityKey, EventHandler handler);
bool SendEvent(const std::string& capabilityKey, const std::vector<uint8_t>& payload,
               Transport transport = Transport::Reliable);
void ClearEventHandler(const std::string& capabilityKey);

// Registers a reliable, mod-defined full-state snapshot exchange. The provider is called
// after peer join/resync; snapshots are queued until the capability is negotiated, then
// broadcast through the normal server-validated UMS relay. The consumer must validate and
// atomically apply the mod-specific snapshot. Keep each snapshot within kMaxPayloadBytes.
void SetSnapshotHandler(const std::string& capabilityKey, SnapshotProvider provider,
                        SnapshotConsumer consumer);
void ClearSnapshotHandler(const std::string& capabilityKey);

// Optional peer lifecycle notifications. Callbacks run on the game thread.
void SetPeerLifecycleHandlers(PeerLifecycleHandler joined, PeerLifecycleHandler left,
                              PeerLifecycleHandler resynced);

// Internal core-module dispatch; mods should use the handlers above.
void NotifyPeerJoin(uint8_t peerId);
void NotifyPeerLeave(uint8_t peerId);
void NotifyPeerResync(uint8_t peerId);
void ProcessPendingSnapshots();
void ResetSnapshotSession();

}  // namespace coop::modsync::sdk
