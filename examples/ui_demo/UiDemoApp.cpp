// UI toolkit demo (#207): a tiny 2D arena with a HUD (health bar, floating damage numbers) and menus built
// with mge::ui – pause menu, settings (volume sliders, player name, key rebinding in a scroll list) and an
// inventory grid with drag & drop and tooltips. Everything works with mouse, keyboard or gamepad (D-pad / A /
// B / Start). With the fingers (#536): a stick, two buttons, and gestures on the arena; MGE_MOUSE_TOUCH=1 for
// the mouse. Accessibility (#535): size of the text, high contrast, colours for the colour-blind and
// subtitles. Quick time events (#548).
// UI_DEMO_SCREEN=touch|pause|settings|accessibility|inventory|capture|qte|quit starts on that screen (smoke
// tests). Zero assets.
#include <mge/mge.h>
#include <mge/narrative/QteUi.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

    enum class Screen {
        Game,
        Pause,
        Settings,
        Accessibility,
        Inventory,
        Capture,
        Qte,
        ConfirmQuit
    };

    struct Item {
        const char* name;
        const char* description;
        glm::vec4 color;
    };
    const std::array<Item, 6> kItems = {{
        {"Ruby", "A {#ff5050}red{/} gem. Sells for {b}40{/b} gold.", {0.9f, 0.2f, 0.25f, 1}},
        {"Emerald", "A {#50ff70}green{/} gem that hums quietly.", {0.2f, 0.85f, 0.4f, 1}},
        {"Sapphire", "A {#6090ff}blue{/} gem, cold to the touch.", {0.25f, 0.45f, 0.95f, 1}},
        {"Gold coin", "{#ffd24a}Gold{/}. Everyone wants it.", {0.95f, 0.8f, 0.25f, 1}},
        {"Potion", "Restores {b}50 HP{/b}. Drag it onto your face.", {0.8f, 0.3f, 0.9f, 1}},
        {"Bone", "Probably not yours.", {0.9f, 0.88f, 0.8f, 1}},
    }};
    constexpr int kSlots = 20; // 5 × 4
    const std::array<const char*, 3> kActions = {"Jump", "Attack", "Menu"};

    // A 16×16 diamond icon in the item's colour (no files)
    mge::Texture2D makeIcon(mge::GpuDevice& device, const glm::vec4& color) {
        mge::Image image(16, 16);
        for (int y = 0; y < 16; ++y)
            for (int x = 0; x < 16; ++x) {
                const float d = std::abs(float(x) - 7.5f) + std::abs(float(y) - 7.5f);
                if (d < 7.0f) image.set(x, y, glm::vec4(glm::vec3(color) * (1.1f - d / 14.0f), 1.0f));
            }
        return mge::Texture2D::fromPixels(device, 16, 16, image.data());
    }

    class UiDemoApp : public mge::Application {
    public:
        UiDemoApp() : mge::Application(makeConfig()) {
            addModule<mge::PlatformModule>();
            addModule<mge::GpuModule>();
            addModule<mge::AudioModule>();
        }

    protected:
        bool onInit() override {
            m_platform = getModule<mge::PlatformModule>();
            m_gpu = getModule<mge::GpuModule>();
            m_audio = getModule<mge::AudioModule>();
            if (!m_platform || !m_gpu || !m_audio) return false;
            mge::ActionMap& actions = m_platform->actions();
            actions.bind("Jump", mge::Key::Space);
            actions.bind("Attack", mge::Key::J);
            actions.bind("Menu", mge::Key::Escape);
            actions.bind("Menu", mge::GamepadButton::Start);
            actions.bindAxis("MoveX", mge::Key::D, mge::Key::A);
            actions.bindAxis("MoveY", mge::Key::S, mge::Key::W);
            actions.bindAxis("MoveX", mge::GamepadAxis::LeftX);
            actions.bindAxis("MoveY", mge::GamepadAxis::LeftY);

            m_ui2d = std::make_unique<mge::Renderer2D>(m_gpu->device(), m_gpu->swapchainFormat());
            if (!m_ui2d->valid()) return false;
            for (const Item& item : kItems) m_icons.push_back(makeIcon(m_gpu->device(), item.color));
            m_slots.fill(-1);
            for (int i = 0; i < 9; ++i) m_slots[std::size_t((i * 7) % kSlots)] = i % int(kItems.size());

            m_music = m_audio->addSong(mge::songs::platformerTheme());
            m_audio->playSong(m_music, 1.0f);
            m_click = m_audio->addSfx(mge::sfx::click());
            m_hurt = m_audio->addSfx(mge::sfx::hurt());
            applyVolumes();
            mge::narrative::QuickTime::bindDirections(actions);

            if (const char* env = std::getenv("UI_DEMO_SCREEN")) {
                const std::string_view s(env);
                if (s == "touch") m_touchControls = true;
                if (s == "pause") m_screen = Screen::Pause;
                if (s == "settings") m_screen = Screen::Settings;
                if (s == "inventory") m_screen = Screen::Inventory;
                if (s == "accessibility") {
                    m_screen = Screen::Accessibility;
                    m_highContrast = true;
                    m_textSize = 1.5f;
                }
                if (s == "capture") {
                    m_screen = Screen::Capture;
                    m_capturing = 0;
                }
                if (s == "qte") m_screen = Screen::Qte;
                if (s == "quit") m_screen = Screen::ConfirmQuit;
            }
            return true;
        }

        void onUpdate(float dt) override {
            m_numbers.update(dt);
            m_subtitles.update(dt);
            if (m_screen == Screen::Game) {
                const glm::vec2 move{m_platform->axis("MoveX"), m_platform->axis("MoveY")};
                m_player += (move + m_stick + m_dash) * 220.0f * dt;
                m_dash *= std::exp(-6.0f * dt);
                gestures();
                m_player = glm::clamp(m_player, glm::vec2(40.0f), m_arena - glm::vec2(40.0f));
                m_hp = std::min(100.0f, m_hp + 4.0f * dt);
                m_hitTimer -= dt;
                if (m_hitTimer <= 0.0f) {
                    m_hitTimer = 1.5f;
                    const int damage = 5 + int(m_rng.range(0, 11));
                    m_hp = std::max(0.0f, m_hp - float(damage));
                    m_numbers.add({m_player, 0.0f}, "-" + std::to_string(damage), {1.0f, 0.4f, 0.3f, 1.0f});
                    m_audio->play(m_hurt, 0.3f);
                }
                if (m_platform->wasActionPressed("Menu")) m_screen = Screen::Pause;
            }
            if (m_screen == Screen::Capture) captureKey();
            if (m_screen == Screen::Qte) {
                if (!m_quick.active() && (!m_quick.over() || m_quick.sinceOver() > 1.0f)) nextQte();
                m_quick.update(dt, m_platform->actions(), m_platform->input());
            }
            // Text fields need the platform's text input (IME, on-screen keyboards)
            if (m_ui.wantsTextInput() != m_platform->isTextInputActive()) {
                if (m_ui.wantsTextInput())
                    m_platform->startTextInput();
                else
                    m_platform->stopTextInput();
            }
        }

        void onRender() override {
            const mge::GpuFrame* frame = m_gpu->frame();
            if (!frame) return;
            const glm::vec2 screen{float(frame->width), float(frame->height)};
            m_arena = screen;
            {
                mge::ColorTarget clear;
                clear.texture = frame->swapchain;
                clear.clearColor = {0.10f, 0.13f, 0.12f, 1.0f};
                mge::RenderPass pass = frame->cmd->beginRenderPass(clear);
            }
            mge::ui::UiInput input = mge::ui::uiInputFrom(m_platform->input());
            if (m_screen == Screen::Capture) input = {}; // The capture reads raw keys
            m_ui.setTextScale(m_textSize);
            m_ui.style() = m_highContrast ? mge::ui::Style::highContrast() : mge::ui::Style{};
            m_ui.begin(screen, input);
            buildUi(screen);
            m_subtitles.draw(m_ui);
            m_ui.end();

            m_ui2d->begin(frame->width, frame->height, 1);
            drawArena();
            mge::drawUi(*m_ui2d, m_ui.drawList());
            m_ui2d->flush(*frame->cmd, frame->swapchain);
        }

        void onShutdown() override {
            m_icons.clear();
            m_ui2d.reset();
        }

    private:
        // Fingers on the arena, not on the controls. The controls come with the first one, and go with a key.
        void gestures() {
            const mge::InputState& input = m_platform->input();
            const mge::InputDevice device = input.lastUsedDevice();
            if (device != m_device) m_touchControls = device == mge::InputDevice::Touch;
            m_device = device;
            m_gestures.update(input, time().unscaledDelta(),
                              [this](const mge::Touch& touch) { return m_ui.wantsTouch(touch); });
            for (const mge::Gesture& gesture : m_gestures.events()) {
                const glm::vec2 at{gesture.position.x, gesture.position.y};
                switch (gesture.type) {
                case mge::GestureType::Tap:
                    m_numbers.add({at, 0.0f}, gesture.taps > 1 ? "x" + std::to_string(gesture.taps) : "tap",
                                  {0.6f, 0.9f, 1.0f, 1.0f});
                    break;
                case mge::GestureType::LongPress: go(Screen::Pause); break;
                case mge::GestureType::Swipe: {
                    const mge::Vec2f direction = gesture.direction();
                    m_dash = glm::vec2(direction.x, direction.y) * 6.0f;
                    click();
                    break;
                }
                }
            }
            const mge::TouchTransform& fingers = m_gestures.transform();
            m_size = std::clamp(m_size * fingers.scale, 0.5f, 6.0f);
            m_angle += fingers.rotation;
        }

        // For the thumbs: the stick anywhere at the left, the buttons at the right
        void touchControls(const glm::vec2& screen) {
            m_stick =
                m_ui.touchStick("move", {{0.0f, screen.y * 0.35f}, {screen.x * 0.4f, screen.y * 0.65f}});
            const glm::vec2 corner = screen - glm::vec2(130.0f);
            if (m_ui.touchButton("Dash", {corner, glm::vec2(100.0f)}))
                m_dash =
                    (glm::length(m_stick) > 0.0f ? glm::normalize(m_stick) : glm::vec2(1.0f, 0.0f)) * 6.0f;
            if (m_ui.touchButton("II", {{screen.x - 70.0f, 20.0f}, glm::vec2(50.0f)})) go(Screen::Pause);
        }

        void drawArena() {
            for (int i = 0; i < 12; ++i) {
                const float x = std::fmod(float(i) * 173.0f, m_arena.x);
                m_ui2d->rect({x, std::fmod(float(i) * 97.0f, m_arena.y)}, {60, 60},
                             {0.14f, 0.18f, 0.16f, 1.0f});
            }
            std::array<glm::vec2, 4> corners{};
            for (std::size_t i = 0; i < corners.size(); ++i) {
                const float angle = m_angle + glm::radians(45.0f + 90.0f * float(i));
                corners[i] =
                    m_player + m_size * 16.0f * 1.41421f * glm::vec2(std::cos(angle), std::sin(angle));
            }
            m_ui2d->polygon(corners.data(), corners.size(), {0.35f, 0.7f, 0.95f, 1.0f});
        }

        void buildUi(const glm::vec2& screen) {
            // HUD: always drawn; world-space helpers project from a 2D camera (world = pixels)
            const glm::mat4 camera = glm::orthoRH_ZO(0.0f, screen.x, screen.y, 0.0f, -1.0f, 1.0f);
            if (const auto above =
                    mge::ui::worldToScreen(camera, {m_player - glm::vec2(0, 30), 0.0f}, screen))
                m_ui.healthBar(*above, m_hp / 100.0f, {48, 6});
            m_numbers.draw(m_ui, camera, screen);
            m_ui.beginPanel("hud", mge::ui::Rect{{12, 12}, {260, 0}});
            m_ui.label(m_name.empty() ? "Player" : m_name);
            m_ui.progressBar(m_hp / 100.0f, "HP " + std::to_string(int(m_hp)), {0.85f, 0.25f, 0.2f, 1.0f});
            mge::ui::TextOptions muted;
            muted.muted = true;
            muted.wrap = true;
            m_ui.label(m_screen == Screen::Game ? "WASD / stick: move. Esc / Start: menu" : "Back: Esc / B",
                       muted);
            m_ui.endPanel();

            m_stick = glm::vec2(0.0f);
            switch (m_screen) {
            case Screen::Game:
                if (m_touchControls) touchControls(screen);
                break;
            case Screen::Pause: pauseMenu(); break;
            case Screen::Settings: settings(); break;
            case Screen::Accessibility: accessibility(); break;
            case Screen::Inventory: inventory(); break;
            case Screen::Qte: quickTime(screen); break;
            case Screen::Capture:
                settings();
                captureModal();
                break;
            case Screen::ConfirmQuit:
                pauseMenu();
                quitModal();
                break;
            }
        }

        void click() { m_audio->play(m_click, 0.5f); }

        void pauseMenu() {
            m_ui.beginPanel("pause", mge::ui::Anchor::Center, {300, 0});
            mge::ui::TextOptions title;
            title.align = mge::ui::Align::Center;
            m_ui.label("PAUSED", title);
            if (m_ui.button("Resume")) go(Screen::Game);
            if (m_ui.button("Settings")) go(Screen::Settings);
            if (m_ui.button("Inventory")) go(Screen::Inventory);
            if (m_ui.button("Quick time events")) go(Screen::Qte);
            if (m_ui.button("Quit")) go(Screen::ConfirmQuit);
            m_ui.endPanel();
            if (m_screen == Screen::Pause && m_ui.backPressed()) go(Screen::Game);
        }

        void settings() {
            m_ui.beginPanel("settings", mge::ui::Anchor::Center, {460, 0});
            mge::ui::TextOptions title;
            title.align = mge::ui::Align::Center;
            m_ui.label("SETTINGS", title);
            bool changed = m_ui.slider("Master", m_master, 0.0f, 1.0f, 0.05f);
            changed |= m_ui.slider("Music ", m_musicVolume, 0.0f, 1.0f, 0.05f);
            changed |= m_ui.slider("Effects", m_effects, 0.0f, 1.0f, 0.05f);
            if (changed) applyVolumes();
            m_ui.textField("Name", m_name, 16);
            m_ui.label("Controls (keyboard)");
            m_ui.beginScroll("bindings", 110);
            for (std::size_t i = 0; i < kActions.size(); ++i) {
                m_ui.beginRow();
                m_ui.nextSize(mge::ui::Size::fixed(140), mge::ui::Size::autoSize());
                m_ui.label(kActions[i]);
                if (m_ui.button(keyLabel(kActions[i]) + "##" + kActions[i])) {
                    m_capturing = int(i);
                    m_screen = Screen::Capture;
                    click();
                }
                m_ui.tooltip("Press to choose a new key");
                m_ui.glyph(mge::inputGlyph(m_platform->actions(), m_platform->input(), kActions[i]));
                m_ui.endLayout();
            }
            m_ui.endScroll();
            if (m_ui.button("Accessibility")) go(Screen::Accessibility);
            if (m_ui.button("Back")) go(Screen::Pause);
            m_ui.endPanel();
            if (m_screen == Screen::Settings && m_ui.backPressed()) go(Screen::Pause);
        }

        void accessibility() {
            m_ui.beginPanel("accessibility", mge::ui::Anchor::Top, {600, 0});
            mge::ui::TextOptions title;
            title.align = mge::ui::Align::Center;
            m_ui.label("ACCESSIBILITY", title);
            m_ui.slider("Text size", m_textSize, 1.0f, 2.0f, 0.5f); // Whole pixels of the built-in font
            m_ui.toggle("High contrast", m_highContrast);
            // Moves what can't be told apart to other colours. The game that way: MGE_COLOR_VISION=deutan
            const char* const names[] = {"off", "red (protan)", "green (deutan)", "blue (tritan)"};
            mge::ColorVision vision = m_gpu->colorVision();
            const int now = int(vision.deficiency) % 4;
            if (m_ui.button(std::string("Colour filter: ") + names[now] + "##filter")) {
                vision.deficiency = static_cast<mge::ColorDeficiency>((now + 1) % 4);
                vision.simulate = false;
                m_gpu->setColorVision(vision);
                click();
            }
            m_ui.toggle("Subtitles", m_subtitles.settings.enabled);
            m_ui.toggle("Names of the speakers", m_subtitles.settings.speakerNames);
            m_ui.slider("Background", m_subtitles.settings.background, 0.0f, 1.0f, 0.25f);
            if (m_ui.button("Back")) go(Screen::Settings);
            m_ui.endPanel();
            if (m_ui.backPressed()) go(Screen::Settings);
            if (m_subtitles.visible().empty()) { // To see what they are like
                m_subtitles.say("Ash", "The bridge is out. We have to go around, through the old mill.");
                m_subtitles.say("Bo", "In this storm?", {0.0f, 2.0f});
                m_subtitles.caption("Thunder", {3.0f, 1.0f});
            }
        }

        // One after another, with the options that make them possible for everybody (#548)
        void nextQte() {
            using mge::narrative::PromptKind;
            mge::narrative::QteDef def;
            const auto add = [&](PromptKind kind, const char* action, float seconds) {
                mge::narrative::QteStep step;
                step.kind = kind;
                step.action = action;
                step.seconds = seconds;
                def.steps.push_back(step);
            };
            switch (m_nextQte++ % 4) {
            case 0:
                def.text = "Dodge";
                add(PromptKind::Press, "QteLeft", 2.0f);
                add(PromptKind::Press, "QteRight", 2.0f);
                add(PromptKind::Press, "Attack", 2.0f);
                def.strict = true;
                def.retries = 1;
                break;
            case 1:
                def.text = "Push the door";
                add(PromptKind::Mash, "Attack", 4.0f);
                break;
            case 2:
                def.text = "Hold on";
                add(PromptKind::Hold, "Jump", 3.0f);
                break;
            default: add(PromptKind::Press, "Jump", 1.5f); break;
            }
            m_quick.start(def);
        }

        void quickTime(const glm::vec2& screen) {
            m_ui.beginPanel("qte", mge::ui::Anchor::Top, {620, 0});
            mge::ui::TextOptions title;
            title.align = mge::ui::Align::Center;
            m_ui.label("QUICK TIME EVENTS", title);
            using Button = mge::GamepadButton;
            const char* const names[] = {"Xbox", "PlayStation", "Nintendo"};
            for (int style = 0; style < 3; ++style) {
                m_ui.beginRow();
                m_ui.nextSize(mge::ui::Size::fixed(190), mge::ui::Size::autoSize());
                m_ui.label(names[style]);
                for (const Button button : {Button::South, Button::East, Button::West, Button::North,
                                            Button::LeftShoulder, Button::DpadUp, Button::Start})
                    m_ui.glyph(mge::inputGlyph(mge::InputBinding::fromGamepad(button),
                                               static_cast<mge::GamepadStyle>(style)),
                               32);
                m_ui.endLayout();
            }
            m_ui.beginRow();
            m_ui.nextSize(mge::ui::Size::fixed(190), mge::ui::Size::autoSize());
            m_ui.label("Keyboard");
            for (const mge::Key key : {mge::Key::E, mge::Key::Space, mge::Key::LeftShift, mge::Key::Left})
                m_ui.glyph(mge::inputGlyph(mge::InputBinding::fromKey(key)), 32);
            for (const mge::MouseButton button : {mge::MouseButton::Left, mge::MouseButton::Right})
                m_ui.glyph(mge::inputGlyph(mge::InputBinding::fromMouse(button)), 32);
            m_ui.endLayout();
            mge::narrative::QteSettings& settings = m_quick.settings;
            m_ui.slider("Time (0: no limit)", settings.time, 0.0f, 3.0f, 0.5f);
            m_ui.toggle("Hold instead of pressing many times", settings.holdInsteadOfMash);
            m_ui.toggle("Press instead of holding", settings.pressInsteadOfHold);
            m_ui.toggle("They do themselves", settings.automatic);
            m_ui.endPanel();
            m_qteUi.draw(m_ui, m_quick, m_platform->actions(), m_platform->input(), screen);
            if (m_ui.backPressed()) {
                m_quick.cancel();
                go(Screen::Pause);
            }
        }

        void inventory() {
            m_ui.beginPanel("inventory", mge::ui::Anchor::Center, {0, 0}, mge::ui::Axis::Row);
            m_ui.beginColumn(mge::ui::Size::autoSize());
            m_ui.label("INVENTORY");
            m_ui.beginGrid("bag", 5, {48, 48});
            int shown = -1;
            for (int i = 0; i < kSlots; ++i) {
                const int item = m_slots[std::size_t(i)];
                const void* icon =
                    item >= 0 ? static_cast<const void*>(&m_icons[std::size_t(item)]) : nullptr;
                m_ui.imageButton("slot" + std::to_string(i), icon, {32, 32});
                if (item >= 0) {
                    m_ui.dragSource("item", i);
                    m_ui.tooltip(kItems[std::size_t(item)].name);
                    if (m_ui.lastHovered() || m_ui.lastFocused()) shown = item;
                }
                int from = -1;
                if (m_ui.dropTarget("item", from) && from != i) {
                    std::swap(m_slots[std::size_t(from)], m_slots[std::size_t(i)]);
                    click();
                }
            }
            m_ui.endGrid();
            m_ui.endLayout();
            m_ui.nextSize(mge::ui::Size::fixed(220), mge::ui::Size::autoSize());
            m_ui.beginColumn(mge::ui::Size::fixed(220));
            mge::ui::TextOptions wrap;
            wrap.wrap = true;
            if (shown >= 0) {
                m_ui.label(kItems[std::size_t(shown)].name);
                m_ui.richLabel(kItems[std::size_t(shown)].description, wrap);
            } else {
                wrap.muted = true;
                m_ui.label("Drag items, or press A on one and A again on another slot.", wrap);
            }
            if (m_ui.isDragging()) m_ui.label("Moving...");
            m_ui.endLayout();
            m_ui.endPanel();
            // Dragged icon follows the mouse
            if (m_ui.isDragging("item") && !m_platform->input().isGamepadConnected()) {
                const int item = m_slots[std::size_t(m_ui.dragValue())];
                const glm::vec2 mouse{m_platform->input().mousePosition().x,
                                      m_platform->input().mousePosition().y};
                if (item >= 0)
                    m_ui.drawImage({mouse - glm::vec2(16), {32, 32}}, &m_icons[std::size_t(item)], {0, 0},
                                   {1, 1});
            }
            if (m_ui.backPressed() && !m_ui.isDragging()) go(Screen::Pause);
        }

        void captureModal() {
            m_ui.beginModal("capture", "Press a key", 360);
            mge::ui::TextOptions centre;
            centre.align = mge::ui::Align::Center;
            m_ui.label(std::string("for ") + kActions[std::size_t(std::max(m_capturing, 0))], centre);
            centre.muted = true;
            m_ui.label("Esc cancels", centre);
            m_ui.endModal();
        }

        void quitModal() {
            m_ui.beginModal("quit", "Quit the game?", 320);
            m_ui.beginRow();
            if (m_ui.button("Quit##confirm")) requestStop();
            if (m_ui.button("Stay")) go(Screen::Pause);
            m_ui.endLayout();
            m_ui.endModal();
            if (m_ui.backPressed()) go(Screen::Pause);
        }

        // Key rebinding: the first key pressed replaces the action's keyboard binding
        void captureKey() {
            const mge::InputState& input = m_platform->input();
            if (input.wasPressed(mge::Key::Escape)) {
                m_screen = Screen::Settings;
                return;
            }
            for (int k = 1; k < int(mge::Key::Count); ++k) {
                const auto key = static_cast<mge::Key>(k);
                if (!input.wasPressed(key)) continue;
                const std::string action = kActions[std::size_t(m_capturing)];
                mge::ActionMap& actions = m_platform->actions();
                std::vector<mge::InputBinding> keep;
                for (const mge::InputBinding& b : actions.bindingsFor(action))
                    if (b.type != mge::InputBindingType::Key) keep.push_back(b);
                actions.clearAction(action);
                actions.bind(action, key);
                for (const mge::InputBinding& b : keep) actions.bind(action, b);
                MGE_LOG_INFO("UiDemo", action, " → ", mge::keyName(key));
                m_screen = Screen::Settings;
                click();
                return;
            }
        }

        std::string keyLabel(const char* action) const {
            for (const mge::InputBinding& b : m_platform->actions().bindingsFor(action))
                if (b.type == mge::InputBindingType::Key) return mge::keyName(b.key);
            return "-";
        }

        void go(Screen screen) {
            m_screen = screen;
            click();
        }

        void applyVolumes() {
            m_audio->setMasterVolume(m_master);
            m_audio->setBusVolume(mge::AudioBus::Music, m_musicVolume);
            m_audio->setBusVolume(mge::AudioBus::Effects, m_effects);
            m_audio->setBusVolume(mge::AudioBus::Ui, m_effects);
        }

        static mge::ApplicationConfig makeConfig() {
            mge::ApplicationConfig config;
            config.title = "miniGameEngine - UI toolkit";
            config.width = 1280;
            config.height = 720;
            return config;
        }

        mge::PlatformModule* m_platform = nullptr;
        mge::GpuModule* m_gpu = nullptr;
        mge::AudioModule* m_audio = nullptr;
        std::unique_ptr<mge::Renderer2D> m_ui2d;
        mge::ui::Context m_ui;
        mge::ui::DamageNumbers m_numbers;
        mge::ui::Subtitles m_subtitles;
        mge::narrative::QuickTime m_quick;
        mge::narrative::QteUi m_qteUi;
        int m_nextQte = 0;
        float m_textSize = 1.0f;
        bool m_highContrast = false;
        std::vector<mge::Texture2D> m_icons;
        std::array<int, kSlots> m_slots{};
        Screen m_screen = Screen::Game;
        int m_capturing = -1;
        glm::vec2 m_arena{1280, 720};
        glm::vec2 m_player{640, 360};
        mge::Gestures m_gestures;
        mge::InputDevice m_device = mge::InputDevice::KeyboardMouse;
        bool m_touchControls = false;
        glm::vec2 m_stick{0.0f};
        glm::vec2 m_dash{0.0f};
        float m_size = 1.0f; // Of the player, with two fingers
        float m_angle = 0.0f;
        float m_hp = 100.0f;
        float m_hitTimer = 1.0f;
        float m_master = 0.8f;
        float m_musicVolume = 0.5f;
        float m_effects = 0.8f;
        std::string m_name = "Ash";
        mge::Pcg32 m_rng{42};
        mge::SongId m_music{};
        mge::SampleId m_click{};
        mge::SampleId m_hurt{};
    };

} // namespace

mge::Application* mge::createApplication() {
    return new UiDemoApp();
}
