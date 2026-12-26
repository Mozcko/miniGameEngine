#include <mge/services/PlatformServices.h>

#include <mge/core/Log.h>

#include <algorithm>

namespace mge {

    namespace {
        constexpr float kSyncEvery = 5.0f; // Seconds. Stores don't want one per frame

        // Inside of the folder, and the same in every system
        bool isFileName(std::string_view name) {
            if (name.empty() || name.size() > 200 || name.front() == '/' || name.back() == '/') return false;
            for (const char c : name)
                if (static_cast<unsigned char>(c) < 32 ||
                    std::string_view("\\:*?\"<>|").find(c) != std::string_view::npos)
                    return false;
            std::size_t start = 0;
            while (start <= name.size()) {
                const std::size_t end = std::min(name.find('/', start), name.size());
                const std::string_view part = name.substr(start, end - start);
                if (part.empty() || part.back() == '.' || part.back() == ' ') return false; // Also ".."
                start = end + 1;
            }
            return true;
        }

        bool checkFileName(std::string_view name) {
            if (isFileName(name)) return true;
            MGE_LOG_WARN("Services", "'", std::string(name), "' can't be the name of a file");
            return false;
        }
    } // namespace

    void PlatformServices::update(float dt) {
        onUpdate(dt);
        m_events.clear();
        m_events.swap(m_pending);
        m_sinceSync += std::max(dt, 0.0f);
        if (m_changed && (m_urgent || m_sinceSync >= kSyncEvery)) sync();
    }

    bool PlatformServices::sync() {
        m_sinceSync = 0.0f;
        m_urgent = false; // If it can't, again in a while
        if (!m_changed) return true;
        if (!doSync()) return false;
        m_changed = false;
        return true;
    }

    const AchievementDesc* PlatformServices::findAchievement(std::string_view id) const {
        const auto found = std::find_if(m_achievements.begin(), m_achievements.end(),
                                        [&](const AchievementDesc& a) { return a.id == id; });
        return found == m_achievements.end() ? nullptr : &*found;
    }

    bool PlatformServices::unlock(std::string_view id) {
        if (id.empty() || (!m_achievements.empty() && !findAchievement(id))) {
            MGE_LOG_WARN("Services", "There is no achievement '", std::string(id), "'");
            return false;
        }
        if (unlocked(id)) return true;
        const std::string name(id);
        if (!doUnlock(name)) return false;
        m_changed = m_urgent = true;
        ServiceEvent event;
        event.name = name;
        tell(std::move(event));
        return true;
    }

    bool PlatformServices::setStat(std::string_view name, double value) {
        if (name.empty() || !(value - value == 0.0)) return false; // Not a number, or infinite
        if (stat(name) != value) {
            if (!doSetStat(std::string(name), value)) return false;
            m_changed = true;
        }
        for (const AchievementDesc& achievement : m_achievements)
            if (achievement.stat == name && value >= achievement.goal) unlock(achievement.id);
        return true;
    }

    bool PlatformServices::writeFile(std::string_view name, const std::vector<std::uint8_t>& data) {
        return checkFileName(name) && doWriteFile(std::string(name), data);
    }
    std::optional<std::vector<std::uint8_t>> PlatformServices::readFile(std::string_view name) const {
        if (!checkFileName(name)) return std::nullopt;
        return doReadFile(std::string(name));
    }
    bool PlatformServices::deleteFile(std::string_view name) {
        return checkFileName(name) && doDeleteFile(std::string(name));
    }

    std::unique_ptr<PlatformServices> createPlatformServices(const PlatformServicesDesc& desc) {
        if (desc.steamAppId != 0) {
            std::string error;
            if (auto steam = createSteamServices(desc, &error)) return steam;
            MGE_LOG_WARN("Services", "Without Steam (", error, "): local files instead");
        }
        return createLocalServices(desc);
    }

} // namespace mge
