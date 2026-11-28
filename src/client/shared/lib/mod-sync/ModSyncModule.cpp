#include "shared/lib/core/Core.h"

#include "shared/lib/mod-sync/ModSync.h"
#include "shared/lib/mod-sync/ModSyncSDK.h"
#include "common/lib/log/Log.h"

namespace coop::modsync {
namespace {

class ModSyncModule final : public Module {
public:
    const char* Name() const override { return "Universal Mod Sync"; }

    void OnInstallHooks() override {
        LOGI("UMS SDK registry ready (API %u, %u local mods)", kApiVersion, (unsigned)LocalMods().size());
        for (const ModDescriptor& mod : LocalMods())
            LOGI("UMS mod: %s v%s, %u capabilities", mod.id.c_str(), mod.version.c_str(),
                 (unsigned)mod.capabilities.size());
    }

    void OnSessionStart() override {
        sdk::ResetSnapshotSession();
        LOGI("UMS: session started; local inventory has %u mods", (unsigned)LocalMods().size());
    }

    void OnSessionEnd() override {
        sdk::ResetSnapshotSession();
        LOGI("UMS: session ended");
    }

    void OnPeerJoin(uint8_t id) override { sdk::NotifyPeerJoin(id); }
    void OnPeerLeave(uint8_t id) override { sdk::NotifyPeerLeave(id); }
    void OnPeerResync(uint8_t id) override { sdk::NotifyPeerResync(id); }
    void OnPostProcess() override { sdk::ProcessPendingSnapshots(); }
};

ModSyncModule g_module;

}  // namespace

void RegisterCoreModule() {
    core::RegisterModule(&g_module);
}

}  // namespace coop::modsync
