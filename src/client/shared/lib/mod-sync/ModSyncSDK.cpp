#include "shared/lib/mod-sync/ModSyncSDK.h"

#include <map>
#include <utility>

#include "common/api/protocol/Protocol.h"
#include "shared/api/net-session/Session.h"

namespace coop::modsync::sdk {
namespace {
struct SnapshotRegistration {
    SnapshotProvider provider;
    SnapshotConsumer consumer;
};
std::map<std::string, SnapshotRegistration>& SnapshotHandlers() {
    static std::map<std::string, SnapshotRegistration> handlers;
    return handlers;
}
std::map<std::string, std::vector<uint8_t>>& PendingSnapshots() {
    static std::map<std::string, std::vector<uint8_t>> pending;
    return pending;
}
PeerLifecycleHandler& JoinedHandler() { static PeerLifecycleHandler h; return h; }
PeerLifecycleHandler& LeftHandler() { static PeerLifecycleHandler h; return h; }
PeerLifecycleHandler& ResyncedHandler() { static PeerLifecycleHandler h; return h; }

void QueueSnapshots() {
    for (const auto& [key, registration] : SnapshotHandlers()) {
        if (!registration.provider) continue;
        Capability policy;
        if (!GetCapabilityPolicy(key, policy) || policy.transport != Transport::Reliable) continue;
        std::vector<uint8_t> snapshot;
        if (!registration.provider(snapshot) || snapshot.empty() ||
            snapshot.size() > policy.maxPayloadBytes || snapshot.size() > kMaxPayloadBytes) continue;
        PendingSnapshots()[key] = std::move(snapshot);
    }
}
}  // namespace

RegisterResult RegisterMod(const ModDescriptor& descriptor) {
    return modsync::Register(descriptor);
}

NegotiationReport Compatibility() {
    if (!coop::Net().Online()) return {};
    return modsync::GetNegotiationReport(coop::Net().Peers().size());
}

bool IsEnabled(const std::string& capabilityKey) {
    return coop::Net().Online() &&
           modsync::IsCapabilityEnabled(capabilityKey, coop::Net().Peers().size());
}

void SetEventHandler(const std::string& capabilityKey, EventHandler handler) {
    coop::Net().SetModEventHandler(capabilityKey, std::move(handler));
}

bool SendEvent(const std::string& capabilityKey, const std::vector<uint8_t>& payload,
               Transport transport) {
    if (transport != Transport::Reliable && transport != Transport::State) return false;
    const uint8_t channel = transport == Transport::Reliable ? proto::CH_RELIABLE : proto::CH_STATE;
    return coop::Net().SendModEvent(capabilityKey, payload, channel);
}

void ClearEventHandler(const std::string& capabilityKey) {
    coop::Net().SetModEventHandler(capabilityKey, {});
}

void SetSnapshotHandler(const std::string& capabilityKey, SnapshotProvider provider,
                        SnapshotConsumer consumer) {
    Capability policy;
    if (capabilityKey.size() < 5 || capabilityKey.size() > kMaxCapabilityKeyBytes ||
        !provider || !consumer || !GetCapabilityPolicy(capabilityKey, policy) ||
        policy.transport != Transport::Reliable) return;
    SnapshotHandlers()[capabilityKey] = {std::move(provider), std::move(consumer)};
    SetEventHandler(capabilityKey, [capabilityKey](uint8_t senderId, const std::vector<uint8_t>& payload) {
        auto it = SnapshotHandlers().find(capabilityKey);
        if (it != SnapshotHandlers().end() && it->second.consumer)
            it->second.consumer(senderId, payload);
    });
}

void ClearSnapshotHandler(const std::string& capabilityKey) {
    SnapshotHandlers().erase(capabilityKey);
    PendingSnapshots().erase(capabilityKey);
    ClearEventHandler(capabilityKey);
}

void SetPeerLifecycleHandlers(PeerLifecycleHandler joined, PeerLifecycleHandler left,
                              PeerLifecycleHandler resynced) {
    JoinedHandler() = std::move(joined);
    LeftHandler() = std::move(left);
    ResyncedHandler() = std::move(resynced);
}

void NotifyPeerJoin(uint8_t peerId) {
    if (JoinedHandler()) JoinedHandler()(peerId);
    QueueSnapshots();
}

void NotifyPeerLeave(uint8_t peerId) {
    if (LeftHandler()) LeftHandler()(peerId);
}

void NotifyPeerResync(uint8_t peerId) {
    if (ResyncedHandler()) ResyncedHandler()(peerId);
    QueueSnapshots();
}

void ProcessPendingSnapshots() {
    if (!coop::Net().Online()) return;
    for (auto it = PendingSnapshots().begin(); it != PendingSnapshots().end();) {
        if (!IsEnabled(it->first)) { ++it; continue; }
        if (SendEvent(it->first, it->second, Transport::Reliable)) it = PendingSnapshots().erase(it);
        else ++it;
    }
}

void ResetSnapshotSession() {
    PendingSnapshots().clear();
}

}  // namespace coop::modsync::sdk
