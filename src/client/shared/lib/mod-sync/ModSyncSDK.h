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

// Capability keys use "mod-id:capability-id". Callbacks run from Session::Update on
// the game thread; validate payload semantics and entity ownership before applying them.
void SetEventHandler(const std::string& capabilityKey, EventHandler handler);
bool SendEvent(const std::string& capabilityKey, const std::vector<uint8_t>& payload,
               Transport transport = Transport::Reliable);
void ClearEventHandler(const std::string& capabilityKey);

}  // namespace coop::modsync::sdk
