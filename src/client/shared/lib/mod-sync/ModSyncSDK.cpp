#include "shared/lib/mod-sync/ModSyncSDK.h"

#include <utility>

#include "common/api/protocol/Protocol.h"
#include "shared/api/net-session/Session.h"

namespace coop::modsync::sdk {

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

}  // namespace coop::modsync::sdk
