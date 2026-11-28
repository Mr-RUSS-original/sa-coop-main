#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace coop::modsync {

// Version of the public registration contract. Increment only for incompatible SDK changes.
constexpr uint16_t kApiVersion = 1;
constexpr size_t kMaxMods = 128;
constexpr size_t kMaxCapabilitiesPerMod = 64;
constexpr size_t kMaxPayloadBytes = 4096;
constexpr size_t kMaxCapabilityKeyBytes = 193; // mod ID + ':' + capability ID

enum class Authority : uint8_t {
    Host = 0,
    Owner = 1,
    ServerValidated = 2,
};

enum class Transport : uint8_t {
    Reliable = 0,
    State = 1,
};

struct Capability {
    std::string id;
    uint16_t schemaVersion = 1;
    Authority authority = Authority::Owner;
    Transport transport = Transport::Reliable;
    uint16_t maxPayloadBytes = 1024;
    bool required = false;
};

struct ModDescriptor {
    std::string id;
    std::string name;
    std::string version;
    uint16_t apiVersion = kApiVersion;
    std::string contentHash;
    bool sessionRequired = false;
    std::vector<Capability> capabilities;
};

enum class PeerStatus : uint8_t { Unsupported, Pending, Inventory };
enum class NegotiationState : uint8_t { Pending, Ready, RequiredMismatch };

struct NegotiationReport {
    NegotiationState state = NegotiationState::Pending;
    std::vector<std::string> enabledCapabilities;
    std::vector<std::string> disabledCapabilities;
};

// expectedPeerCount is the number of remote peers in the active SA:COOP session.
NegotiationReport GetNegotiationReport(size_t expectedPeerCount);
bool IsCapabilityEnabled(const std::string& capabilityKey, size_t expectedPeerCount);
bool GetCapabilityAuthority(const std::string& capabilityKey, Authority& authority);
bool GetCapabilityPolicy(const std::string& capabilityKey, Capability& capability);

enum class RegisterResult : uint8_t {
    Added,
    DuplicateId,
    InvalidDescriptor,
    RegistryFull,
};

// Register during plugin initialization, before joining a session.
// IDs are stable lowercase identifiers (reverse-domain names are recommended).
RegisterResult Register(const ModDescriptor& descriptor);
const std::vector<ModDescriptor>& LocalMods();

// A capability is compatible only when its schema and wire semantics match exactly.
bool IsCapabilityCompatible(const Capability& local, const Capability& remote);
bool IsModCompatible(const ModDescriptor& local, const ModDescriptor& remote);

// Session transport helpers. The serialized inventory contains metadata only and is strictly bounded.
bool BuildLocalInventory(std::vector<uint8_t>& out);
bool AcceptPeerInventory(uint8_t peerId, const uint8_t* data, size_t size);
void SetPeerStatus(uint8_t peerId, PeerStatus status);
void SetLocalInventoryAvailable(bool available);
void RemovePeerInventory(uint8_t peerId);
void ResetSession();
size_t PeerInventoryCount();

// Clears the registry only for tests or controlled shutdown; never call during a session.
void ResetForTests();

// Internal client-core registration; public mods should use Register().
void RegisterCoreModule();

}  // namespace coop::modsync
