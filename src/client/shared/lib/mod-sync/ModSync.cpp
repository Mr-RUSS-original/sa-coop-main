#include "shared/lib/mod-sync/ModSync.h"

#include <algorithm>
#include <cctype>
#include <mutex>
#include <utility>
#include <map>

#include "common/lib/buffer/Buffer.h"
#include "common/api/protocol/Protocol.h"

namespace coop::modsync {
namespace {

std::vector<ModDescriptor>& Registry() {
    static std::vector<ModDescriptor> mods;
    return mods;
}

struct PeerInventory {
    PeerStatus status = PeerStatus::Pending;
    std::vector<ModDescriptor> mods;
};

std::map<uint8_t, PeerInventory>& PeerRegistry() {
    static std::map<uint8_t, PeerInventory> peers;
    return peers;
}

bool& LocalInventoryAvailable() {
    static bool available = true;
    return available;
}

std::mutex& RegistryMutex() {
    static std::mutex mutex;
    return mutex;
}

bool ValidId(const std::string& id) {
    if (id.size() < 3 || id.size() > 96) return false;
    if (!std::isalnum(static_cast<unsigned char>(id.front())) ||
        !std::isalnum(static_cast<unsigned char>(id.back()))) return false;
    for (unsigned char c : id)
        if (!(std::islower(c) || std::isdigit(c) || c == '.' || c == '_' || c == '-')) return false;
    return true;
}

bool ValidDescriptor(const ModDescriptor& mod) {
    if (!ValidId(mod.id) || mod.version.empty() || mod.version.size() > 32 ||
        mod.apiVersion == 0 || mod.capabilities.empty() ||
        mod.capabilities.size() > kMaxCapabilitiesPerMod || mod.name.size() > 80 ||
        mod.contentHash.size() > 128) return false;

    for (size_t i = 0; i < mod.capabilities.size(); ++i) {
        const Capability& cap = mod.capabilities[i];
        if (!ValidId(cap.id) || cap.schemaVersion == 0 || cap.maxPayloadBytes == 0 ||
            cap.maxPayloadBytes > kMaxPayloadBytes) return false;
        for (size_t j = 0; j < i; ++j)
            if (mod.capabilities[j].id == cap.id) return false;
    }
    return true;
}

}  // namespace

RegisterResult Register(const ModDescriptor& descriptor) {
    if (descriptor.apiVersion != kApiVersion || !ValidDescriptor(descriptor))
        return RegisterResult::InvalidDescriptor;

    std::lock_guard<std::mutex> lock(RegistryMutex());
    auto& mods = Registry();
    if (std::find_if(mods.begin(), mods.end(), [&](const ModDescriptor& m) { return m.id == descriptor.id; }) !=
        mods.end()) return RegisterResult::DuplicateId;
    if (mods.size() >= kMaxMods) return RegisterResult::RegistryFull;

    mods.push_back(descriptor);
    return RegisterResult::Added;
}

const std::vector<ModDescriptor>& LocalMods() {
    return Registry();
}

bool IsCapabilityCompatible(const Capability& local, const Capability& remote) {
    return local.id == remote.id && local.schemaVersion == remote.schemaVersion &&
           local.authority == remote.authority && local.transport == remote.transport &&
           local.maxPayloadBytes == remote.maxPayloadBytes;
}

bool IsModCompatible(const ModDescriptor& local, const ModDescriptor& remote) {
    if (local.id != remote.id || local.version != remote.version || local.apiVersion != remote.apiVersion)
        return false;
    if (!local.contentHash.empty() && !remote.contentHash.empty() && local.contentHash != remote.contentHash)
        return false;
    if (local.capabilities.size() != remote.capabilities.size()) return false;
    for (const Capability& cap : local.capabilities) {
        auto it = std::find_if(remote.capabilities.begin(), remote.capabilities.end(),
                               [&](const Capability& other) { return other.id == cap.id; });
        if (it == remote.capabilities.end() || !IsCapabilityCompatible(cap, *it)) return false;
    }
    return true;
}


bool BuildLocalInventory(std::vector<uint8_t>& out) {
    std::lock_guard<std::mutex> lock(RegistryMutex());
    Writer w;
    const auto& mods = Registry();
    if (mods.size() > kMaxMods) return false;
    w.U8((uint8_t)mods.size());
    for (const ModDescriptor& mod : mods) {
        w.Str(mod.id, 96);
        w.Str(mod.name, 80);
        w.Str(mod.version, 32);
        w.U16(mod.apiVersion);
        w.Str(mod.contentHash, 128);
        w.Bool(mod.sessionRequired);
        w.U8((uint8_t)mod.capabilities.size());
        for (const Capability& cap : mod.capabilities) {
            w.Str(cap.id, 96);
            w.U16(cap.schemaVersion);
            w.U8((uint8_t)cap.authority);
            w.U8((uint8_t)cap.transport);
            w.U16(cap.maxPayloadBytes);
            w.Bool(cap.required);
        }
        if (w.Size() > proto::kMaxModSyncInventoryBytes) return false;
    }
    out = w.Buffer();
    return out.size() <= proto::kMaxModSyncInventoryBytes;
}

bool AcceptPeerInventory(uint8_t peerId, const uint8_t* data, size_t size) {
    if (!data || size == 0 || size > proto::kMaxModSyncInventoryBytes) return false;
    Reader r(data, size);
    uint8_t modCount = r.U8();
    if (!r.Ok() || modCount > kMaxMods) return false;
    std::vector<ModDescriptor> mods;
    mods.reserve(modCount);
    for (uint8_t i = 0; i < modCount && r.Ok(); ++i) {
        ModDescriptor mod;
        mod.id = r.Str(96);
        mod.name = r.Str(80);
        mod.version = r.Str(32);
        mod.apiVersion = r.U16();
        mod.contentHash = r.Str(128);
        uint8_t sessionRequired = r.U8();
        if (sessionRequired > 1) return false;
        mod.sessionRequired = sessionRequired != 0;
        uint8_t capCount = r.U8();
        if (capCount > kMaxCapabilitiesPerMod) return false;
        mod.capabilities.reserve(capCount);
        for (uint8_t j = 0; j < capCount && r.Ok(); ++j) {
            Capability cap;
            cap.id = r.Str(96);
            cap.schemaVersion = r.U16();
            uint8_t authority = r.U8();
            uint8_t transport = r.U8();
            cap.maxPayloadBytes = r.U16();
            uint8_t required = r.U8();
            if (required > 1) return false;
            cap.required = required != 0;
            if (authority > (uint8_t)Authority::ServerValidated ||
                transport > (uint8_t)Transport::State) return false;
            cap.authority = (Authority)authority;
            cap.transport = (Transport)transport;
            mod.capabilities.push_back(std::move(cap));
        }
        if (!r.Ok() || !ValidDescriptor(mod)) return false;
        for (const ModDescriptor& old : mods)
            if (old.id == mod.id) return false;
        mods.push_back(std::move(mod));
    }
    if (!r.Ok() || r.Remaining() != 0) return false;
    std::lock_guard<std::mutex> lock(RegistryMutex());
    auto& peer = PeerRegistry()[peerId];
    peer.status = PeerStatus::Inventory;
    peer.mods = std::move(mods);
    return true;
}

void SetPeerStatus(uint8_t peerId, PeerStatus status) {
    std::lock_guard<std::mutex> lock(RegistryMutex());
    auto& peer = PeerRegistry()[peerId];
    peer.status = status;
    if (status != PeerStatus::Inventory) peer.mods.clear();
}

void RemovePeerInventory(uint8_t peerId) {
    std::lock_guard<std::mutex> lock(RegistryMutex());
    PeerRegistry().erase(peerId);
}

void SetLocalInventoryAvailable(bool available) {
    std::lock_guard<std::mutex> lock(RegistryMutex());
    LocalInventoryAvailable() = available;
}

void ResetSession() {
    std::lock_guard<std::mutex> lock(RegistryMutex());
    PeerRegistry().clear();
    LocalInventoryAvailable() = true;
}

size_t PeerInventoryCount() {
    std::lock_guard<std::mutex> lock(RegistryMutex());
    size_t count = 0;
    for (const auto& [peerId, peer] : PeerRegistry()) {
        (void)peerId;
        if (peer.status == PeerStatus::Inventory) ++count;
    }
    return count;
}


NegotiationReport GetNegotiationReport(size_t expectedPeerCount) {
    std::lock_guard<std::mutex> lock(RegistryMutex());
    NegotiationReport report;
    const auto& localMods = Registry();
    const auto& peers = PeerRegistry();

    if (peers.size() != expectedPeerCount) {
        report.state = NegotiationState::Pending;
        return report;
    }
    for (const auto& [peerId, peer] : peers) {
        (void)peerId;
        if (peer.status == PeerStatus::Pending) {
            report.state = NegotiationState::Pending;
            return report;
        }
    }

    bool requiredMismatch = false;
    auto findMod = [](const std::vector<ModDescriptor>& mods, const std::string& id)
        -> const ModDescriptor* {
        auto it = std::find_if(mods.begin(), mods.end(),
                               [&](const ModDescriptor& mod) { return mod.id == id; });
        return it == mods.end() ? nullptr : &*it;
    };
    auto findCapability = [](const ModDescriptor& mod, const std::string& id)
        -> const Capability* {
        auto it = std::find_if(mod.capabilities.begin(), mod.capabilities.end(),
                               [&](const Capability& cap) { return cap.id == id; });
        return it == mod.capabilities.end() ? nullptr : &*it;
    };

    for (const ModDescriptor& localMod : localMods) {
        for (const Capability& localCap : localMod.capabilities) {
            bool enabled = LocalInventoryAvailable();
            for (const auto& [peerId, peer] : peers) {
                (void)peerId;
                if (!enabled) break;
                if (peer.status == PeerStatus::Unsupported) {
                    enabled = false;
                    break;
                }
                const ModDescriptor* remoteMod = findMod(peer.mods, localMod.id);
                if (!remoteMod || remoteMod->apiVersion != localMod.apiVersion ||
                    (!localMod.contentHash.empty() && !remoteMod->contentHash.empty() &&
                     localMod.contentHash != remoteMod->contentHash)) {
                    enabled = false;
                    break;
                }
                const Capability* remoteCap = findCapability(*remoteMod, localCap.id);
                if (!remoteCap || !IsCapabilityCompatible(localCap, *remoteCap)) {
                    enabled = false;
                    break;
                }
            }

            const std::string key = localMod.id + ":" + localCap.id;
            if (enabled) {
                report.enabledCapabilities.push_back(key);
            } else {
                report.disabledCapabilities.push_back(key);
                if (localMod.sessionRequired || localCap.required) requiredMismatch = true;
            }
        }
    }

    // A legacy peer cannot declare requirements. Any required feature declared by an
    // inventory-capable peer must still be present and compatible on this client.
    for (const auto& [peerId, peer] : peers) {
        (void)peerId;
        if (peer.status != PeerStatus::Inventory) continue;
        for (const ModDescriptor& remoteMod : peer.mods) {
            const ModDescriptor* localMod = findMod(localMods, remoteMod.id);
            if (!localMod) {
                if (remoteMod.sessionRequired) requiredMismatch = true;
                for (const Capability& remoteCap : remoteMod.capabilities)
                    if (remoteCap.required) requiredMismatch = true;
                continue;
            }

            for (const Capability& remoteCap : remoteMod.capabilities) {
                const Capability* localCap = findCapability(*localMod, remoteCap.id);
                bool compatible = LocalInventoryAvailable() &&
                    localMod->apiVersion == remoteMod.apiVersion &&
                    (localMod->contentHash.empty() || remoteMod.contentHash.empty() ||
                     localMod->contentHash == remoteMod.contentHash) &&
                    localCap && IsCapabilityCompatible(*localCap, remoteCap);
                if (!compatible && (remoteMod.sessionRequired || remoteCap.required))
                    requiredMismatch = true;
            }
        }
    }

    report.state = requiredMismatch ? NegotiationState::RequiredMismatch : NegotiationState::Ready;
    return report;
}

bool GetCapabilityAuthority(const std::string& capabilityKey, Authority& authority) {
    const size_t separator = capabilityKey.find(':');
    if (separator == std::string::npos) return false;
    std::lock_guard<std::mutex> lock(RegistryMutex());
    for (const ModDescriptor& mod : Registry()) {
        if (mod.id != capabilityKey.substr(0, separator)) continue;
        for (const Capability& cap : mod.capabilities) {
            if (cap.id == capabilityKey.substr(separator + 1)) {
                authority = cap.authority;
                return true;
            }
        }
    }
    return false;
}

bool GetCapabilityPolicy(const std::string& capabilityKey, Capability& capability) {
    const size_t separator = capabilityKey.find(':');
    if (separator == std::string::npos) return false;
    std::lock_guard<std::mutex> lock(RegistryMutex());
    for (const ModDescriptor& mod : Registry()) {
        if (mod.id != capabilityKey.substr(0, separator)) continue;
        for (const Capability& cap : mod.capabilities) {
            if (cap.id == capabilityKey.substr(separator + 1)) {
                capability = cap;
                return true;
            }
        }
    }
    return false;
}

bool IsCapabilityEnabled(const std::string& capabilityKey, size_t expectedPeerCount) {
    const NegotiationReport report = GetNegotiationReport(expectedPeerCount);
    return report.state == NegotiationState::Ready &&
        std::find(report.enabledCapabilities.begin(), report.enabledCapabilities.end(), capabilityKey) !=
            report.enabledCapabilities.end();
}

void ResetForTests() {
    std::lock_guard<std::mutex> lock(RegistryMutex());
    Registry().clear();
    PeerRegistry().clear();
    LocalInventoryAvailable() = true;
}

}  // namespace coop::modsync
