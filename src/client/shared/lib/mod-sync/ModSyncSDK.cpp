#include "shared/lib/mod-sync/ModSyncSDK.h"

#include "shared/api/net-session/Session.h"

namespace coop::modsync::sdk {

void SetEventHandler(const std::string& capabilityKey, EventHandler handler) {
    coop::Net().SetModEventHandler(capabilityKey, std::move(handler));
}

bool SendEvent(const std::string& capabilityKey, const std::vector<uint8_t>& payload,
               Transport transport) {
    const uint8_t channel = transport == Transport::Reliable ? proto::CH_RELIABLE : proto::CH_STATE;
    return coop::Net().SendModEvent(capabilityKey, payload, channel);
}

void ClearEventHandler(const std::string& capabilityKey) {
    coop::Net().SetModEventHandler(capabilityKey, {});
}

}  // namespace coop::modsync::sdk
