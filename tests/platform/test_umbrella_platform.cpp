// <mge/mge.h> linking mge_platform: must include the platform module
#include <doctest/doctest.h>
#include <mge/mge.h>

#include <vector>

#ifndef MGE_HAS_PLATFORM
#error "mge_platform_tests links mge_platform: MGE_HAS_PLATFORM should be defined"
#endif

TEST_CASE("<mge/mge.h> includes PlatformModule when linking mge_platform") {
    mge::PlatformModule platform; // Without onInit: does not open a window
    CHECK(std::string(platform.name()) == "Platform");
    CHECK_FALSE(platform.isCursorLocked());
}

TEST_CASE("PlatformModule: action shortcuts (isActionDown, wasActionPressed, wasActionReleased, axis)") {
    mge::PlatformModule platform;
    platform.actions().bind("Jump", mge::Key::Space);
    platform.actions().bindAxis("MoveX", mge::Key::D, mge::Key::A);

    platform.input().beginFrame();
    platform.input().setKey(mge::Key::Space, true);
    platform.input().setKey(mge::Key::D, true);

    CHECK(platform.isActionDown("Jump"));
    CHECK(platform.wasActionPressed("Jump"));
    CHECK_FALSE(platform.wasActionReleased("Jump"));
    CHECK(platform.axis("MoveX") == doctest::Approx(1.0f));

    platform.input().beginFrame();
    CHECK(platform.isActionDown("Jump"));
    CHECK_FALSE(platform.wasActionPressed("Jump"));
    CHECK_FALSE(platform.wasActionReleased("Jump"));

    platform.input().beginFrame();
    platform.input().setKey(mge::Key::Space, false);
    CHECK_FALSE(platform.isActionDown("Jump"));
    CHECK_FALSE(platform.wasActionPressed("Jump"));
    CHECK(platform.wasActionReleased("Jump"));
}

TEST_CASE("PlatformModule: text input and rumble without a window") {
    mge::PlatformModule platform;
    CHECK_FALSE(platform.isTextInputActive());
    platform.startTextInput();
    CHECK(platform.isTextInputActive());
    platform.input().addTextInput("abc");
    CHECK(platform.textInput() == "abc");
    platform.stopTextInput();
    CHECK_FALSE(platform.isTextInputActive());
    platform.setTextInputActive(true);
    platform.setTextInputActive(true);
    CHECK(platform.isTextInputActive());
    platform.setTextInputActive(false);
    CHECK_FALSE(platform.isTextInputActive());
    CHECK_FALSE(platform.rumbleGamepad(0, 0.5f, 0.5f, 100));
}

namespace {
    class PhoneGame : public mge::Application {
    public:
        PhoneGame() { addModule<mge::PlatformModule>(); }
        std::vector<bool> calls;
        mge::PlatformModule::SafeArea notch{1.0f, 1.0f, 1.0f, 1.0f};

    protected:
        bool onInit() override {
            m_platform = getModule<mge::PlatformModule>();
            m_platform->setBackgroundCallback([this](bool background) { calls.push_back(background); });
            return true;
        }
        void onUpdate(float) override {
            notch = m_platform->safeArea();
            for (const SDL_EventType type :
                 {SDL_EVENT_WILL_ENTER_BACKGROUND, SDL_EVENT_DID_ENTER_BACKGROUND,
                  SDL_EVENT_WILL_ENTER_FOREGROUND, SDL_EVENT_DID_ENTER_FOREGROUND}) {
                SDL_Event event{};
                event.type = type;
                SDL_PushEvent(&event);
            }
            CHECK(calls.size() == 2); // At once: on iOS there is no next frame
            requestStop();
        }

    private:
        mge::PlatformModule* m_platform = nullptr;
    };
}

TEST_CASE("PlatformModule: a phone tells the game when it goes to the background and comes back (#387)") {
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    PhoneGame game;
    REQUIRE(game.run() == 0);
    CHECK(game.calls == std::vector<bool>{true, false});
    CHECK(game.notch.left == 0.0f);
    CHECK(game.notch.bottom == 0.0f);
    SDL_ResetHint(SDL_HINT_VIDEO_DRIVER);
}
