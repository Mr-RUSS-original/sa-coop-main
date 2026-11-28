#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "shared/lib/mod-sync/ModSync.h"

namespace coop::modsync::sdk {

// Register once during mod/plugin initialization, before connecting to a session.
inline RegisterResult RegisterMod(const ModDescriptor& descriptor) {
    return modsync::Register(descriptor);
}

// Returns the current session-wide capability intersection. Pending and required-mismatch
// sessions must not execute synchronized mod gameplay.
inline NegotiationReport Compatibility() {
    return modsync::GetNegotiationReport(coop::Net().Peers().size());
}

inline bool IsEnabled(const std::string& capabilityKey) {
    return coop::Net().Online() &&
           modsync::IsCapabilityEnabled(capabilityKey, coop::Net().Peers().size());
}

using EventHandler = std::function<void(uint8_t senderId, const std::vector<uint8_t>& payload)>;

// Capability keys use "mod-id:capability-id". Callbacks run from Session::Update on
// the game thread; they must still validate payload semantics and entity ownership.
void SetEventHandler(const std::string& capabilityKey, EventHandler handler);
bool SendEvent(const std::string& capabilityKey, const std::vector<uint8_t>& payload,
               Transport transport = Transport::Reliable);
void ClearEventHandler(const std::string& capabilityKey);

}  // namespace coop::modsync::sdk
