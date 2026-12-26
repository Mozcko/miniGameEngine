// Without the SDK of Steamworks (#538)
#include <mge/services/PlatformServices.h>

namespace mge {

    std::unique_ptr<PlatformServices> createSteamServices(const PlatformServicesDesc& /*desc*/,
                                                          std::string* error) {
        if (error) *error = "the engine was built without -DMGE_STEAMWORKS_SDK";
        return nullptr;
    }

    bool restartThroughSteam(std::uint32_t /*appId*/) {
        return false;
    }

} // namespace mge
