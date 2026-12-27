#include <mge/core/Application.h>

#include <memory>

#ifdef __APPLE__
#include <TargetConditionals.h>
#endif

// Engine entry point: creates the game-defined application and runs it.
// Does not depend on SDL, so it also works for headless programs.
// (What SDL_main.h would do for phones is here, in a few lines.)
namespace {
    int runGame() {
        std::unique_ptr<mge::Application> app(mge::createApplication());
        if (!app) return 1;
        return app->run();
    }
}

#if defined(__ANDROID__)
// SDL's activity loads the game, a shared library, and calls this in a thread of its own
extern "C" __attribute__((visibility("default"))) int SDL_main(int /*argc*/, char** /*argv*/) {
    return runGame();
}
#elif defined(__APPLE__) && TARGET_OS_IPHONE
// main() belongs to UIKit: SDL starts it, and it starts the game
extern "C" int SDL_RunApp(int argc, char** argv, int (*mainFunction)(int, char**), void* reserved);
int main(int argc, char** argv) {
    return SDL_RunApp(argc, argv, [](int, char**) { return runGame(); }, nullptr);
}
#else
int main(int /*argc*/, char** /*argv*/) {
    return runGame();
}
#endif
