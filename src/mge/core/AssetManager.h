#pragma once

#include <mge/core/Jobs.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <typeindex>
#include <unordered_map>
#include <utility>

// Asset manager (#219, headless): typed handles to loaded assets, de-duplicated by path and type, reference
// counted (an asset is freed when its last handle goes away), loaded asynchronously on the JobSystem (file IO
// + decode on a worker, then the main-thread part – e.g. a GPU upload – within a per-frame time budget), with
// progress for loading screens and hot reload (handles stay valid; version() changes).
//
//     assets.registerLoader<Texture2D, DecodedImage>({readImage, [&](DecodedImage&& img) { return
//     upload(img); }}); Handle<Texture2D> tex = assets.load<Texture2D>("textures/crate.png");  // returns at
//     once
//     ...each frame: assets.update() (Application::run does it for app.assets());  if (tex) draw(*tex);
//
// Modules register loaders for their types (e.g. registerGraphicsAssetLoaders in mge_graphics). Handles and
// update() belong to the main thread; only the loaders' read functions run on workers.
namespace mge {

    enum class AssetState {
        Loading,
        Ready,
        Failed
    };

    namespace asset_detail {
        // Main-thread part of a finished read: applies the result to its entry; false = the load failed
        using Apply = std::function<bool(struct EntryBase&)>;

        struct EntryBase {
            virtual ~EntryBase() = default;
            std::filesystem::path path; // Resolved
            AssetState state = AssetState::Loading;
            std::uint32_t version = 0; // +1 on every successful (re)load
            std::filesystem::file_time_type mtime{};
            bool hasMtime = false;
            bool reloading = false;
            std::function<Apply(const std::filesystem::path&)> read; // Runs the loader's read (any thread)
        };

        template <typename T> struct Entry : EntryBase {
            std::optional<T> value;
        };
    } // namespace asset_detail

    // Reference to an asset. Copyable; the asset lives while a handle does. Empty while loading (or failed);
    // during a hot reload it keeps the previous value until the new one is ready.
    template <typename T> class Handle {
    public:
        Handle() = default;
        bool valid() const { return m_entry != nullptr; }
        AssetState state() const { return m_entry ? m_entry->state : AssetState::Failed; }
        bool ready() const { return m_entry && m_entry->value.has_value(); }
        bool failed() const { return !m_entry || m_entry->state == AssetState::Failed; }
        explicit operator bool() const { return ready(); }
        const T* get() const { return ready() ? &*m_entry->value : nullptr; }
        const T& operator*() const { return *m_entry->value; }
        const T* operator->() const { return &*m_entry->value; }
        std::uint32_t version() const { return m_entry ? m_entry->version : 0; }
        const std::filesystem::path& path() const {
            static const std::filesystem::path kEmpty;
            return m_entry ? m_entry->path : kEmpty;
        }
        long useCount() const { return m_entry.use_count(); }
        friend bool operator==(const Handle& a, const Handle& b) { return a.m_entry == b.m_entry; }
        friend bool operator!=(const Handle& a, const Handle& b) { return a.m_entry != b.m_entry; }

    private:
        friend class AssetManager;
        explicit Handle(std::shared_ptr<asset_detail::Entry<T>> entry) : m_entry(std::move(entry)) {}
        std::shared_ptr<asset_detail::Entry<T>> m_entry;
    };

    // How a type is loaded. read: IO + decode, on any thread (must be thread-safe); returns nothing on
    // failure. create: the main-thread part (GPU upload…); returns nothing on failure. Without create, Staged
    // must be T.
    template <typename T, typename Staged = T> struct AssetLoader {
        std::function<std::optional<Staged>(const std::filesystem::path&)> read;
        std::function<std::optional<T>(Staged&&)> create;
    };

    struct AssetProgress {
        std::size_t requested = 0; // Loads started since the last resetProgress()
        std::size_t completed = 0; // Finished (ready or failed)
        std::size_t failed = 0;
        float fraction() const { return requested == 0 ? 1.0f : float(completed) / float(requested); }
        bool done() const { return completed >= requested; }
    };

    class AssetManager {
    public:
        // jobs = nullptr: every load is synchronous
        explicit AssetManager(JobSystem* jobs = nullptr);
        ~AssetManager();
        AssetManager(const AssetManager&) = delete;
        AssetManager& operator=(const AssetManager&) = delete;

        template <typename T, typename Staged> void registerLoader(AssetLoader<T, Staged> loader);
        template <typename T> bool hasLoader() const {
            return m_loaders.count(std::type_index(typeid(T))) != 0;
        }

        // Returns a handle at once; the asset becomes ready in a later update(). The same path and type give
        // the same asset while any handle to it lives. Relative paths go through mge::assetPath.
        template <typename T> Handle<T> load(const std::filesystem::path& path) {
            return request<T>(path, false);
        }
        // Loads now on this thread (a pending asynchronous load of the same asset is finished first)
        template <typename T> Handle<T> loadNow(const std::filesystem::path& path) {
            return request<T>(path, true);
        }

        // Main thread, once per frame (Application::run calls it for app.assets()): finishes completed reads
        // in request order while the frame budget lasts (at least one), and polls for changed files when hot
        // reload is on.
        void update();
        // Blocks until every pending load and reload has finished
        void finishAll();
        void setFrameBudget(double milliseconds) { m_budgetMs = milliseconds; }

        AssetProgress progress() const { return m_progress; }
        void resetProgress() { m_progress = {}; }

        // Development: reloads assets whose file changed on disk (checked every interval in update())
        void setHotReload(bool enabled, double intervalSeconds = 0.5);
        bool hotReload() const { return m_hotReload; }
        // Checks every live asset's file now and starts the reloads; returns how many started
        std::size_t reloadChanged();

        std::size_t liveCount() const; // Assets with at least one handle
        std::size_t pendingCount() const { return m_pending.size(); }

    private:
        using Reader = std::function<asset_detail::Apply(const std::filesystem::path&)>;
        struct LoaderBase {
            virtual ~LoaderBase() = default;
            virtual Reader reader() const = 0;
        };
        template <typename T, typename Staged> struct LoaderImpl : LoaderBase {
            AssetLoader<T, Staged> loader;
            Reader reader() const override;
        };
        struct Pending {
            std::weak_ptr<asset_detail::EntryBase> entry;
            std::future<asset_detail::Apply> result;
            bool reload = false;
        };

        template <typename T> Handle<T> request(const std::filesystem::path& path, bool now);
        static std::filesystem::path resolve(const std::filesystem::path& path);
        static void logMissingLoader(const char* type, const std::filesystem::path& path);
        void start(const std::shared_ptr<asset_detail::EntryBase>& entry, bool reload, bool now);
        void finish(Pending& pending);
        void pruneExpired();

        JobSystem* m_jobs = nullptr;
        std::unordered_map<std::type_index, std::unique_ptr<LoaderBase>> m_loaders;
        std::unordered_map<std::string, std::weak_ptr<asset_detail::EntryBase>> m_entries; // type + path
        std::deque<Pending> m_pending;
        AssetProgress m_progress;
        double m_budgetMs = 2.0;
        bool m_hotReload = false;
        double m_reloadInterval = 0.5;
        std::chrono::steady_clock::time_point m_lastPoll{};
    };

    // Text/data files (JSON, CSV, level data…) as assets: hot-reloadable like any other
    struct TextAsset {
        std::string text;
    };
    void registerTextAssetLoader(AssetManager& assets);

    // --- Templates ---

    template <typename T, typename Staged> void AssetManager::registerLoader(AssetLoader<T, Staged> loader) {
        auto impl = std::make_unique<LoaderImpl<T, Staged>>();
        impl->loader = std::move(loader);
        m_loaders[std::type_index(typeid(T))] = std::move(impl);
    }

    template <typename T, typename Staged>
    AssetManager::Reader AssetManager::LoaderImpl<T, Staged>::reader() const {
        auto read = loader.read;
        auto create = loader.create;
        return [read, create](const std::filesystem::path& path) -> asset_detail::Apply {
            auto staged = std::make_shared<std::optional<Staged>>(read ? read(path) : std::nullopt);
            return [staged, create](asset_detail::EntryBase& base) -> bool {
                if (!staged->has_value()) return false;
                std::optional<T> value;
                if (create) {
                    value = create(std::move(**staged));
                } else if constexpr (std::is_same_v<T, Staged>) {
                    value.emplace(std::move(**staged));
                }
                if (!value) return false;
                auto& entry = static_cast<asset_detail::Entry<T>&>(base);
                entry.value.reset();
                entry.value.emplace(std::move(*value));
                return true;
            };
        };
    }

    template <typename T> Handle<T> AssetManager::request(const std::filesystem::path& path, bool now) {
        const std::filesystem::path resolved = resolve(path);
        const std::string key = std::string(typeid(T).name()) + '|' + resolved.generic_string();
        if (auto it = m_entries.find(key); it != m_entries.end()) {
            if (auto existing = std::static_pointer_cast<asset_detail::Entry<T>>(it->second.lock())) {
                if (now && existing->state == AssetState::Loading) finishAll();
                return Handle<T>(existing);
            }
        }
        auto entry = std::make_shared<asset_detail::Entry<T>>();
        entry->path = resolved;
        m_entries[key] = entry;
        const auto found = m_loaders.find(std::type_index(typeid(T)));
        if (found == m_loaders.end()) {
            logMissingLoader(typeid(T).name(), resolved);
            entry->state = AssetState::Failed;
            ++m_progress.requested;
            ++m_progress.completed;
            ++m_progress.failed;
            return Handle<T>(entry);
        }
        // The reader captures copies of the loader functions: workers never touch the manager
        entry->read = found->second->reader();
        start(entry, false, now || !m_jobs);
        return Handle<T>(entry);
    }

} // namespace mge
