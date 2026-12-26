#include <mge/core/Application.h>
#include <mge/core/CrashReport.h>
#include <mge/Version.h>
#include <mge/core/Inspect.h>
#include <mge/core/Log.h>
#include <mge/core/System.h>
#include <mge/core/ecs/Camera.h>

#include <algorithm>

#include <cstdlib>
#include <string>

namespace mge {

    Application::Application(ApplicationConfig config) : m_config(std::move(config)) {
        if (const char* env = std::getenv("MGE_REPLAY"); env && *env) {
            m_replayFailed = !m_replay.play(env, !envFlag("MGE_REPLAY_FAST"));
            if (!m_replayFailed) { // As the window was: positions of the mouse are in its pixels
                m_config.width = m_replay.info().width;
                m_config.height = m_replay.info().height;
            }
        } else if (const char* file = std::getenv("MGE_RECORD"); file && *file) {
            m_replayFailed = !m_replay.record(file);
        }
        m_viewport = {static_cast<unsigned>(std::max(m_config.width, 0)),
                      static_cast<unsigned>(std::max(m_config.height, 0))};
        // Crash reports of any game, also of one that doesn't install them (#539)
        if (const char* env = std::getenv("MGE_CRASH_DIR"); env && *env)
            installCrashReports({env, m_config.title});
        // Frame cap from environment (CI / smoke tests), only if the game did not set one
        if (m_config.maxFrames == 0) {
            if (const char* env = std::getenv("MGE_MAX_FRAMES")) {
                char* end = nullptr;
                unsigned long long value = std::strtoull(env, &end, 10);
                if (end != env && *end == '\0') {
                    m_config.maxFrames = value;
                    MGE_LOG_INFO("App", "MGE_MAX_FRAMES=", value, ": application will exit after ", value,
                                 " frames");
                } else {
                    MGE_LOG_WARN("App", "Invalid MGE_MAX_FRAMES ('", env, "'); ignored");
                }
            }
        }
        // Vsync from environment (benchmarks: MGE_VSYNC=0 measures FPS without the monitor cap)
        if (const char* env = std::getenv("MGE_VSYNC")) {
            const std::string value = env;
            if (value == "0" || value == "1") {
                m_config.vsync = value == "1";
                MGE_LOG_INFO("App", "MGE_VSYNC=", value);
            } else {
                MGE_LOG_WARN("App", "Invalid MGE_VSYNC ('", env, "'): use 0 or 1; ignored");
            }
        }
        // Frame rate cap from environment (MGE_MAX_FPS=0 lifts it)
        if (const char* env = std::getenv("MGE_MAX_FPS")) {
            char* end = nullptr;
            const double value = std::strtod(env, &end);
            if (end != env && *end == '\0' && value >= 0.0) {
                m_config.maxFps = value;
                MGE_LOG_INFO("App", "MGE_MAX_FPS=", value);
            } else {
                MGE_LOG_WARN("App", "Invalid MGE_MAX_FPS ('", env, "'): use a number >= 0; ignored");
            }
        }
        m_frameLimiter.setMaxFps(m_config.maxFps);
        // Profiling from environment (MGE_PROFILE=0 disables the profiler at runtime)
        if (const char* env = std::getenv("MGE_PROFILE")) {
            const std::string value = env;
            if (value == "0") {
                m_config.profiling = false;
                MGE_LOG_INFO("App", "MGE_PROFILE=0: profiler disabled");
            } else if (value == "1") {
                m_config.profiling = true;
                MGE_LOG_INFO("App", "MGE_PROFILE=1: profiler enabled");
            } else {
                MGE_LOG_WARN("App", "Invalid MGE_PROFILE ('", env, "'): use 0 or 1; ignored");
            }
        }
        m_profiler.setEnabled(m_config.profiling);
        m_world.setProfiler(&m_profiler);
        m_world.setJobSource([this] { return &jobs(); });
        // Inspection file for agents and tools (#360): MGE_INSPECT=<frame>:<file.json>
        if (const char* env = std::getenv("MGE_INSPECT"); env && *env) {
            if (const std::optional<InspectRequest> request = parseInspectRequest(env)) {
                m_inspectFrame = request->frame;
                m_inspectFile = request->file;
                m_inspectPending = true;
                MGE_LOG_INFO("App", "MGE_INSPECT: writing ", m_inspectFile.string(), " after frame ",
                             m_inspectFrame == 0 ? std::string("the last one")
                                                 : std::to_string(m_inspectFrame));
            } else {
                MGE_LOG_WARN("App", "Invalid MGE_INSPECT ('", env, "'): use <frame>:<file.json>; ignored");
            }
        }
    }

    void Application::addInspectSection(std::string name, std::function<json::Value()> section) {
        for (auto& [existing, fn] : m_inspectSections)
            if (existing == name) {
                fn = std::move(section);
                return;
            }
        m_inspectSections.emplace_back(std::move(name), std::move(section));
    }

    std::vector<std::string> Application::moduleNames() const {
        std::vector<std::string> names;
        for (const auto& module : m_modules) names.emplace_back(module->name());
        return names;
    }

    void Application::writeInspection() {
        m_inspectPending = false;
        writeInspectFile(*this, m_inspectFile);
    }

    Application::~Application() = default;

    JobSystem& Application::jobs() {
        if (!m_jobs) {
            m_jobs = std::make_unique<JobSystem>();
            MGE_LOG_INFO("App", "Job pool: ", m_jobs->threadCount(), " threads");
        }
        return *m_jobs;
    }

    AssetManager& Application::assets() {
        if (!m_assets) {
            m_assets = std::unique_ptr<AssetManager, void (*)(AssetManager*)>(
                new AssetManager(&jobs()), [](AssetManager* assets) { delete assets; });
            m_updateAssets = [](AssetManager& assets, bool wait) {
                if (wait) assets.finishAll();
                assets.update();
            };
        }
        return *m_assets;
    }

    bool Application::initModules() {
        for (const auto& module : m_modules) {
            MGE_LOG_DEBUG("App", "Initializing module ", module->name());
            if (!module->onInit(*this)) {
                MGE_LOG_FATAL("App", "Failed to initialize module ", module->name());
                return false;
            }
            m_initializedModules++;
        }
        return true;
    }

    void Application::shutdownModules() {
        // Reverse order, and only those that initialized successfully
        while (m_initializedModules > 0) {
            m_initializedModules--;
            Module& module = *m_modules[m_initializedModules];
            MGE_LOG_DEBUG("App", "Shutting down module ", module.name());
            module.onShutdown(*this);
        }
    }

    void Application::advanceTime(double rawFrameTime) {
        if (rawFrameTime < 0.0) rawFrameTime = 0.0;
        if (rawFrameTime > m_config.maxFrameTime) rawFrameTime = m_config.maxFrameTime;

        const double scaled = rawFrameTime * m_time.m_timeScale;
        m_time.m_unscaledDelta = static_cast<float>(rawFrameTime);
        m_time.m_delta = static_cast<float>(scaled);
        m_time.m_unscaledElapsed += rawFrameTime;
        m_time.m_elapsed += scaled;

        // Fixed steps from the accumulated scaled time. All in double, with a 1 ns tolerance:
        // summing 4 × (1/240) in floating point can be slightly less than 1/60 and miss a step.
        constexpr double kEpsilon = 1e-9;
        const double fixedDelta = m_fixedDeltaSeconds;
        m_time.m_accumulator += scaled;
        int steps = 0;
        {
            MGE_PROFILE_SCOPE(m_profiler, "fixed");
            while (m_time.m_accumulator + kEpsilon >= fixedDelta && steps < m_config.maxFixedStepsPerFrame) {
                runSystems(SystemPhase::Fixed, m_time.m_fixedDelta);
                onFixedUpdate(m_time.m_fixedDelta);
                m_time.m_accumulator -= fixedDelta;
                m_time.m_fixedStepCount++;
                steps++;
            }
        }
        // Hit the cap: discard the whole backlog (leaving only the current fractional step)
        if (m_time.m_accumulator + kEpsilon >= fixedDelta) {
            MGE_LOG_DEBUG("App", "Slow frame: dropping ", static_cast<int>(m_time.m_accumulator / fixedDelta),
                          " fixed steps");
            while (m_time.m_accumulator + kEpsilon >= fixedDelta) m_time.m_accumulator -= fixedDelta;
        }
        if (m_time.m_accumulator < 0.0) m_time.m_accumulator = 0.0;
        m_time.m_alpha = static_cast<float>(m_time.m_accumulator / fixedDelta);
    }

    void Application::runSystems(SystemPhase phase, float dt) {
        // Only games with systems that can share the work start threads for it
        const bool parallel = !m_world.deterministic() && m_world.hasParallelSystems(phase);
        m_world.run(phase, dt, parallel ? &jobs() : nullptr);
    }

    int Application::run() {
        MGE_LOG_INFO("App", "miniGameEngine v", kVersionString);
        // Before any module: GPU drivers may hold a file descriptor per allocation (#447)
        if (const OpenFileLimit files = raiseOpenFileLimit(); files.after != files.before)
            MGE_LOG_INFO("App", "Open file limit raised from ", files.before, " to ", files.after);
        if (m_replayFailed) {
            MGE_LOG_FATAL("Replay", m_replay.error());
            return 1;
        }
        m_replay.setInfo(m_config.title, m_config.width, m_config.height, m_config.tickRate);
        // "Running" from the start: this way a requestStop() in onInit (or in a module) is respected
        // and the loop never runs (previously m_running = true was overwritten after onInit).
        m_running = true;
        if (!initModules()) {
            shutdownModules();
            return 1;
        }
        if (!onInit()) {
            MGE_LOG_FATAL("App", "Game failed to initialize; exiting");
            // Same teardown as a normal exit (#449): whatever onInit created (models, textures, jobs in
            // flight) is released while the modules, and so the GPU device, are still alive
            if (m_jobs) m_jobs->waitIdle();
            shutdownGame();
            return 1;
        }

        if (!m_clock) {
            // MGE_DETERMINISTIC=1 (#357): fixed 1/60 s frames whatever the real time, for captures and
            // replays
            if (envFlag("MGE_DETERMINISTIC")) {
                m_clock = std::make_unique<ManualClock>(1.0 / 60.0);
                m_world.setDeterministic(true);
                MGE_LOG_INFO("App", "MGE_DETERMINISTIC=1: every frame advances exactly 1/60 s");
            } else {
                m_clock = std::make_unique<SteadyClock>();
            }
        }
        m_fixedDeltaSeconds = 1.0 / (m_config.tickRate > 0.0 ? m_config.tickRate : 60.0);
        m_time.m_fixedDelta = static_cast<float>(m_fixedDeltaSeconds);

        double lastTime = m_clock->now();

        while (m_running) {
            m_profiler.beginFrame();
            bool frameAborted = false;
            {
                MGE_PROFILE_SCOPE(m_profiler, "frame");

                {
                    MGE_PROFILE_SCOPE(m_profiler, "modules.begin");
                    for (const auto& module : m_modules) module->onFrameBegin(*this);
                }
                // A module may have requested stop (e.g., the window was closed)
                const double now = m_clock->now();
                double frameSeconds = now - lastTime;
                lastTime = now;
                if (m_running && !m_replay.beginFrame(frameSeconds)) m_running = false; // It was the last one
                if (!m_running) {
                    frameAborted = true;
                } else {
                    advanceTime(frameSeconds); // onFixedUpdate 0..N times

                    if (m_updateAssets) {
                        MGE_PROFILE_SCOPE(m_profiler, "assets");
                        // With a replay they are ready in the same frame each time, however long they take
                        m_updateAssets(*m_assets, m_replay.mode() != Replay::Mode::Off);
                    }
                    {
                        MGE_PROFILE_SCOPE(m_profiler, "update");
                        m_tweens.update(m_time.m_delta, m_time.m_unscaledDelta);
                        runSystems(SystemPhase::Update, m_time.m_delta);
                        onUpdate(m_time.m_delta);
                    }
                    {
                        MGE_PROFILE_SCOPE(m_profiler, "events");
                        m_events.dispatch();
                    }

                    m_replay.endFrame(m_world.registry());

                    CameraSystem::update(m_world.registry(), m_viewport);

                    {
                        MGE_PROFILE_SCOPE(m_profiler, "render");
                        runSystems(SystemPhase::Render, m_time.m_delta);
                        onRender();
                    }

                    {
                        MGE_PROFILE_SCOPE(m_profiler, "modules.end");
                        for (const auto& module : m_modules) module->onFrameEnd(*this);
                    }
                }
            }
            m_profiler.endFrame();
            if (frameAborted) break;
            // The FPS cap: wait out the rest of this frame's slot (real time, whatever the game clock is)
            if (m_frameLimiter.limited()) waitUntil(m_frameLimiter.nextFrameAt(steadySeconds()));

            m_time.m_frameCount++;
            if (m_inspectPending && m_inspectFrame > 0 && m_time.m_frameCount == m_inspectFrame)
                writeInspection();
            if (m_config.maxFrames > 0 && m_time.m_frameCount >= m_config.maxFrames) m_running = false;
        }

        // Running jobs may reference game data: finish them before the game frees anything
        if (m_jobs) m_jobs->waitIdle();
        if (m_inspectPending) { // Frame 0, or the run ended before the requested frame
            if (m_inspectFrame > 0)
                MGE_LOG_WARN("App", "MGE_INSPECT: the run ended at frame ", m_time.m_frameCount,
                             " before frame ", m_inspectFrame, "; writing the last state");
            writeInspection();
        }
        const bool sameAsRecorded = m_replay.finish();
        shutdownGame();
        return m_exitCode == 0 && !sameAsRecorded ? 1 : m_exitCode;
    }

    void Application::shutdownGame() {
        onShutdown();
        // Callbacks may capture game objects: drop them before the modules go away
        m_tweens.clear();
        m_events.clear();
        shutdownModules();
    }
}
