#include "shared/lib/mod-sync/ModSync.h"

#include <algorithm>
#include <cctype>
#include <mutex>

namespace coop::modsync {
namespace {

std::vector<ModDescriptor>& Registry() {
    static std::vector<ModDescriptor> mods;
    return mods;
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
    if (!ValidDescriptor(descriptor)) return RegisterResult::InvalidDescriptor;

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

void ResetForTests() {
    std::lock_guard<std::mutex> lock(RegistryMutex());
    Registry().clear();
}

}  // namespace coop::modsync
