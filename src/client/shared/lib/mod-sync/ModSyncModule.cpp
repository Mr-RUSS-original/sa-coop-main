#include "shared/lib/core/Core.h"

#include "shared/lib/mod-sync/ModSync.h"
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
        LOGI("UMS: session started; local inventory has %u mods (peer negotiation report is available to SDK mods)",
             (unsigned)LocalMods().size());
    }

    void OnSessionEnd() override {
        LOGI("UMS: session ended");
    }
};

ModSyncModule g_module;

}  // namespace

// Called by the core during startup; kept separate from Register() so mods can register first.
void RegisterCoreModule() {
    core::RegisterModule(&g_module);
}

}  // namespace coop::modsync
