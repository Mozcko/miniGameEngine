#include <mge/core/AssetManager.h>

#include <mge/core/Assets.h>
#include <mge/core/Log.h>

#include <exception>
#include <fstream>
#include <iterator>
#include <system_error>

namespace mge {

    namespace {
        bool fileTime(const std::filesystem::path& path, std::filesystem::file_time_type& out) {
            std::error_code error;
            const auto time = std::filesystem::last_write_time(path, error);
            if (error) return false;
            out = time;
            return true;
        }
    } // namespace

    AssetManager::AssetManager(JobSystem* jobs) : m_jobs(jobs) {}

    AssetManager::~AssetManager() {
        // Workers only hold their own captures; wait for them so no read outlives the loaders' captured state
        for (Pending& pending : m_pending)
            if (pending.result.valid()) pending.result.wait();
    }

    std::filesystem::path AssetManager::resolve(const std::filesystem::path& path) {
        if (path.is_absolute()) return path.lexically_normal();
        return assetPath(path.generic_string()).lexically_normal();
    }

    void AssetManager::logMissingLoader(const char* type, const std::filesystem::path& path) {
        MGE_LOG_ERROR("Assets", "No loader registered for ", type, " (", path.generic_string(), ")");
    }

    void AssetManager::start(const std::shared_ptr<asset_detail::EntryBase>& entry, bool reload, bool now) {
        if (!reload) ++m_progress.requested;
        entry->reloading = reload;
        entry->hasMtime = fileTime(entry->path, entry->mtime);
        Pending pending;
        pending.entry = entry;
        pending.reload = reload;
        if (now || !m_jobs) {
            std::promise<asset_detail::Apply> promise;
            try {
                promise.set_value(entry->read(entry->path));
            } catch (...) {
                promise.set_exception(std::current_exception());
            }
            pending.result = promise.get_future();
            finish(pending);
            return;
        }
        auto read = entry->read;
        auto path = entry->path;
        pending.result = m_jobs->submit([read, path] { return read(path); });
        m_pending.push_back(std::move(pending));
    }

    void AssetManager::finish(Pending& pending) {
        asset_detail::Apply apply;
        std::string error;
        try {
            apply = pending.result.get();
        } catch (const std::exception& e) {
            error = e.what();
        } catch (...) {
            error = "unknown exception";
        }
        const std::shared_ptr<asset_detail::EntryBase> entry = pending.entry.lock();
        if (!pending.reload) {
            ++m_progress.completed;
        }
        if (!entry) return; // Every handle went away while it loaded
        entry->reloading = false;
        const bool ok = apply && apply(*entry);
        if (ok) {
            entry->state = AssetState::Ready;
            ++entry->version;
            if (pending.reload) MGE_LOG_INFO("Assets", "Reloaded ", entry->path.generic_string());
            return;
        }
        if (pending.reload) {
            // Keep the previous value
            MGE_LOG_WARN("Assets",
                         "Reload failed, keeping the previous version: ", entry->path.generic_string());
            return;
        }
        entry->state = AssetState::Failed;
        ++m_progress.failed;
        MGE_LOG_ERROR("Assets", "Failed to load ", entry->path.generic_string(), error.empty() ? "" : ": ",
                      error);
    }

    void AssetManager::update() {
        const auto begin = std::chrono::steady_clock::now();
        bool first = true;
        while (!m_pending.empty()) {
            Pending& front = m_pending.front();
            if (front.result.wait_for(std::chrono::seconds(0)) != std::future_status::ready) break;
            if (!first) {
                const double elapsed =
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin)
                        .count();
                if (elapsed >= m_budgetMs) break;
            }
            first = false;
            Pending pending = std::move(front);
            m_pending.pop_front();
            finish(pending);
        }
        if (m_hotReload) {
            const auto now = std::chrono::steady_clock::now();
            if (std::chrono::duration<double>(now - m_lastPoll).count() >= m_reloadInterval) {
                m_lastPoll = now;
                reloadChanged();
            }
        }
    }

    void AssetManager::finishAll() {
        while (!m_pending.empty()) {
            Pending pending = std::move(m_pending.front());
            m_pending.pop_front();
            finish(pending);
        }
    }

    void AssetManager::setHotReload(bool enabled, double intervalSeconds) {
        m_hotReload = enabled;
        m_reloadInterval = intervalSeconds;
    }

    std::size_t AssetManager::reloadChanged() {
        pruneExpired();
        std::size_t started = 0;
        for (auto& [key, weak] : m_entries) {
            const std::shared_ptr<asset_detail::EntryBase> entry = weak.lock();
            if (!entry || entry->reloading || entry->state == AssetState::Loading || !entry->read) continue;
            std::filesystem::file_time_type time;
            if (!fileTime(entry->path, time)) continue;
            if (entry->hasMtime && time == entry->mtime) continue;
            start(entry, true, false);
            ++started;
        }
        return started;
    }

    void AssetManager::pruneExpired() {
        for (auto it = m_entries.begin(); it != m_entries.end();) {
            if (it->second.expired())
                it = m_entries.erase(it);
            else
                ++it;
        }
    }

    std::size_t AssetManager::liveCount() const {
        std::size_t count = 0;
        for (const auto& [key, weak] : m_entries)
            if (!weak.expired()) ++count;
        return count;
    }

    void registerTextAssetLoader(AssetManager& assets) {
        AssetLoader<TextAsset> loader;
        loader.read = [](const std::filesystem::path& path) -> std::optional<TextAsset> {
            std::ifstream file(path, std::ios::binary);
            if (!file) return std::nullopt;
            return TextAsset{
                std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>())};
        };
        assets.registerLoader(std::move(loader));
    }

} // namespace mge
