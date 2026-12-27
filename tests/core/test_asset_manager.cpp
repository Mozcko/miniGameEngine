// AssetManager (#219): handles, de-duplication, reference counting, asynchronous loading in request order
// with a frame budget, progress, hot reload
#include "../Threads.h"

#include <doctest/doctest.h>
#include <mge/core/Application.h>
#include <mge/core/AssetManager.h>
#include <mge/core/Jobs.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace mge;

namespace {
    namespace fs = std::filesystem;

    struct TempDir {
        fs::path path;
        TempDir() {
            static std::atomic<int> counter{0};
            path =
                fs::temp_directory_path() /
                ("mge_assets_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
                 "_" + std::to_string(counter++));
            fs::create_directories(path);
        }
        ~TempDir() {
            std::error_code error;
            fs::remove_all(path, error);
        }
        fs::path write(const std::string& name, const std::string& text) const {
            const fs::path file = path / name;
            std::ofstream(file, std::ios::binary) << text;
            return file;
        }
    };

    // Bumps the file's modification time so a reload sees it even within the file system's time resolution
    void touchLater(const fs::path& file, int seconds) {
        fs::last_write_time(file, fs::last_write_time(file) + std::chrono::seconds(seconds));
    }

    // An asset type with a main-thread "create" step that records the order it runs in
    struct Word {
        std::string text;
    };
    struct Recorder {
        std::mutex mutex;
        std::vector<std::string> created;
        std::atomic<int> reads{0};
        // Reads of files starting with "slow" wait for this gate (open unless a test holds it)
        std::promise<void> gateOpen;
        std::shared_future<void> gate = gateOpen.get_future().share();
        explicit Recorder(bool holdGate = false) {
            if (!holdGate) gateOpen.set_value();
        }
    };
    AssetLoader<Word, std::string> wordLoader(Recorder& recorder) {
        AssetLoader<Word, std::string> loader;
        loader.read = [&recorder](const fs::path& path) -> std::optional<std::string> {
            ++recorder.reads;
            std::ifstream file(path, std::ios::binary);
            if (!file) return std::nullopt;
            std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
            if (text == "bad") return std::nullopt;
            if (text.rfind("slow", 0) == 0) recorder.gate.wait();
            return text;
        };
        loader.create = [&recorder](std::string&& text) -> std::optional<Word> {
            std::lock_guard<std::mutex> lock(recorder.mutex);
            recorder.created.push_back(text);
            return Word{text};
        };
        return loader;
    }
} // namespace

TEST_CASE("AssetManager: synchronous loads, de-duplication and reference counting") {
    TempDir dir;
    const fs::path a = dir.write("a.txt", "alpha");
    Recorder recorder;
    AssetManager assets; // No job system: every load is synchronous
    assets.registerLoader(wordLoader(recorder));
    registerTextAssetLoader(assets);

    Handle<Word> first = assets.load<Word>(a);
    REQUIRE(first.ready());
    CHECK(first->text == "alpha");
    CHECK(first.version() == 1);
    CHECK(first.path() == a.lexically_normal());

    Handle<Word> again = assets.load<Word>(a);
    CHECK(again == first);
    CHECK(recorder.reads == 1);
    CHECK(first.useCount() == 2);
    // Same path, another type: another asset
    Handle<TextAsset> text = assets.load<TextAsset>(a);
    REQUIRE(text.ready());
    CHECK(text->text == "alpha");
    CHECK(assets.liveCount() == 2);

    // Unload when unused: the next load reads the file again
    first = {};
    again = {};
    CHECK(assets.liveCount() == 1);
    Handle<Word> fresh = assets.load<Word>(a);
    CHECK(recorder.reads == 2);
    CHECK(fresh.ready());
}

TEST_CASE("AssetManager: failures – missing file, loader error, no loader") {
    TempDir dir;
    Recorder recorder;
    AssetManager assets;
    assets.registerLoader(wordLoader(recorder));
    Handle<Word> missing = assets.load<Word>(dir.path / "missing.txt");
    CHECK(missing.failed());
    CHECK_FALSE(missing.ready());
    CHECK(missing.get() == nullptr);
    Handle<Word> bad = assets.load<Word>(dir.write("bad.txt", "bad"));
    CHECK(bad.failed());
    Handle<TextAsset> noLoader = assets.load<TextAsset>(dir.write("c.txt", "c"));
    CHECK(noLoader.failed());
    const AssetProgress progress = assets.progress();
    CHECK(progress.requested == 3);
    CHECK(progress.completed == 3);
    CHECK(progress.failed == 3);
    CHECK(progress.done());
}

TEST_CASE("AssetManager: asynchronous loads finish in request order, within the frame budget" *
          mge::test::needsThreads()) {
    TempDir dir;
    const fs::path slow = dir.write("slow.txt", "slow one");
    const fs::path fast = dir.write("fast.txt", "fast one");
    const fs::path third = dir.write("third.txt", "third");
    Recorder recorder(true);
    JobSystem jobs(2);
    AssetManager assets(&jobs);
    assets.registerLoader(wordLoader(recorder));

    Handle<Word> a = assets.load<Word>(slow);
    Handle<Word> b = assets.load<Word>(fast);
    Handle<Word> c = assets.load<Word>(third);
    CHECK(a.state() == AssetState::Loading);
    CHECK_FALSE(b.ready());
    CHECK(assets.progress().fraction() == doctest::Approx(0.0f));

    // The other reads finish while "slow" waits, but update() keeps the request order: nothing is created
    // before it
    while (recorder.reads < 3) std::this_thread::yield();
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    assets.update();
    CHECK(recorder.created.empty());
    CHECK_FALSE(b.ready());

    // Budget 0: one asset per update()
    recorder.gateOpen.set_value();
    assets.setFrameBudget(0.0);
    jobs.waitIdle();
    assets.update();
    CHECK(a.ready());
    CHECK_FALSE(b.ready());
    CHECK(assets.progress().completed == 1);
    assets.update();
    assets.update();
    CHECK(c.ready());
    CHECK(recorder.created == std::vector<std::string>{"slow one", "fast one", "third"});
    CHECK(assets.progress().done());
    CHECK(assets.pendingCount() == 0);

    // loadNow on an asset that is still loading finishes it first
    Handle<Word> d = assets.load<Word>(dir.write("d.txt", "dee"));
    Handle<Word> dNow = assets.loadNow<Word>(dir.path / "d.txt");
    CHECK(dNow == d);
    CHECK(d.ready());
}

TEST_CASE("AssetManager: an asset whose handles are all dropped while loading is discarded") {
    TempDir dir;
    Recorder recorder;
    JobSystem jobs(1);
    AssetManager assets(&jobs);
    assets.registerLoader(wordLoader(recorder));
    { Handle<Word> temporary = assets.load<Word>(dir.write("x.txt", "slow x")); }
    assets.finishAll();
    CHECK(recorder.created.empty()); // create (the main-thread part) never ran
    CHECK(assets.progress().done());
    CHECK(assets.liveCount() == 0);
}

TEST_CASE("AssetManager: hot reload swaps the content behind the same handle") {
    TempDir dir;
    const fs::path file = dir.write("level.txt", "one");
    Recorder recorder;
    JobSystem jobs(1);
    AssetManager assets(&jobs);
    assets.registerLoader(wordLoader(recorder));
    Handle<Word> level = assets.loadNow<Word>(file);
    REQUIRE(level.ready());
    const Word* address = level.get();
    CHECK(assets.reloadChanged() == 0); // Unchanged

    dir.write("level.txt", "two");
    touchLater(file, 2);
    CHECK(assets.reloadChanged() == 1);
    CHECK(level->text == "one"); // Old value until the reload is applied
    assets.finishAll();
    CHECK(level->text == "two");
    CHECK(level.version() == 2);
    CHECK(level.get() == address);           // Same storage: pointers into the asset stay valid
    CHECK(assets.progress().requested == 1); // Reloads don't count as new loads

    // A failing reload keeps the previous version
    dir.write("level.txt", "bad");
    touchLater(file, 4);
    CHECK(assets.reloadChanged() == 1);
    assets.finishAll();
    CHECK(level->text == "two");
    CHECK(level.version() == 2);

    // Polling from update()
    assets.setHotReload(true, 0.0);
    dir.write("level.txt", "three");
    touchLater(file, 6);
    assets.update(); // Starts the reload
    assets.finishAll();
    CHECK(level->text == "three");
}

namespace {
    // Headless app that loads a data file in onInit and stops once the asset is ready
    class LoadingApp : public Application {
    public:
        explicit LoadingApp(fs::path file) : Application(config()), m_file(std::move(file)) {}
        int framesUntilReady = -1;
        std::string text;

    protected:
        bool onInit() override {
            registerTextAssetLoader(assets());
            m_data = assets().load<TextAsset>(m_file);
            return true;
        }
        void onUpdate(float) override {
            ++m_frames;
            if (m_data.ready()) {
                framesUntilReady = m_frames;
                text = m_data->text;
                requestStop();
            }
        }
        void onShutdown() override { m_data = {}; }

    private:
        static ApplicationConfig config() {
            ApplicationConfig c;
            c.maxFrames = 10000;
            return c;
        }
        fs::path m_file;
        Handle<TextAsset> m_data;
        int m_frames = 0;
    };
} // namespace

TEST_CASE("AssetManager: Application::assets() is updated by the main loop") {
    TempDir dir;
    LoadingApp app(dir.write("data.json", "{\"level\": 1}"));
    CHECK(app.run() == 0);
    CHECK(app.framesUntilReady >= 1);
    CHECK(app.text == "{\"level\": 1}");
}
