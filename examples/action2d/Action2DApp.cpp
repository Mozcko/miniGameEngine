// action2d (#226): the 2D action-platformer vertical slice. Five rooms, a dash that opens a gate, walkers,
// flyers, a mini-boss and save points (logic in Action2D.h, headless and tested). Procedural sprites by
// default; an optional sprite pack is used when assets/action2d/player.png + player.json (Aseprite) exist.
//
// Keyboard: A/D or arrows move, Space jump, J attack, K / Shift dash, W / Up save at a save point, M map,
// Esc pause. Gamepad: stick / D-pad, A jump, X attack, RB dash, Y save, Back map, Start pause.
// ACTION2D_START=play|map|pause skips the title screen (smoke tests).
#include "Action2D.h"

#include <mge/core/Particles.h>
#include <mge/core/2d/SpriteSheet.h>
#include <mge/graphics/ParticleDraw.h>
#include <mge/mge.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace {

    using namespace action2d;

    enum class Screen {
        Title,
        Playing,
        Paused,
        Map,
        GameOver
    };

    // --- Procedural sprites: one 16 px grid sheet ---
    // Player frames 0..10: idle×2, run×4, jump, fall, attack×2, hurt; walker 11–12, flyer 13–14
    mge::Image makeSprites() {
        mge::Image img(16 * 16, 16);
        auto px = [&](int frame, int x, int y, const glm::vec4& c) {
            if (x >= 0 && x < 16 && y >= 0 && y < 16) img.set(frame * 16 + x, y, c);
        };
        auto box = [&](int frame, int x0, int y0, int w, int h, const glm::vec4& c) {
            for (int y = y0; y < y0 + h; ++y)
                for (int x = x0; x < x0 + w; ++x) px(frame, x, y, c);
        };
        const glm::vec4 cloak{0.25f, 0.55f, 0.95f, 1}, skin{0.98f, 0.82f, 0.66f, 1},
            boots{0.2f, 0.15f, 0.2f, 1}, blade{0.9f, 0.95f, 1.0f, 1};
        auto hero = [&](int frame, int legA, int legB, int bob, bool armUp, bool sword, bool hurt) {
            const glm::vec4 body = hurt ? glm::vec4(1, 0.4f, 0.4f, 1) : cloak;
            box(frame, 5, 2 + bob, 6, 5, skin); // Head
            box(frame, 5, 2 + bob, 6, 2, body); // Hood
            px(frame, 9, 5 + bob, boots);       // Eye
            box(frame, 4, 7 + bob, 8, 5, body); // Body
            box(frame, 5 + legA, 12, 2, 4, boots);
            box(frame, 9 + legB, 12, 2, 4, boots);
            if (armUp) box(frame, 11, 5 + bob, 2, 3, skin);
            if (sword) box(frame, 12, 7, 4, 1, blade), box(frame, 13, 6, 1, 3, blade);
        };
        hero(0, 0, 0, 0, false, false, false);
        hero(1, 0, 0, 1, false, false, false);
        hero(2, -1, 1, 0, false, false, false);
        hero(3, 0, 0, 1, false, false, false);
        hero(4, 1, -1, 0, false, false, false);
        hero(5, 0, 0, 1, false, false, false);
        hero(6, -1, 1, -1, true, false, false); // Jump
        hero(7, 1, -1, 0, true, false, false);  // Fall
        hero(8, 0, 0, 0, true, true, false);    // Attack
        hero(9, 0, 0, 0, false, true, false);
        hero(10, 0, 0, 1, false, false, true); // Hurt
        // Walker: a horned slime (2 frames)
        for (int f = 0; f < 2; ++f) {
            const glm::vec4 green{0.45f, 0.8f, 0.35f, 1};
            box(11 + f, 2, 7 + f, 12, 9 - f, green);
            box(11 + f, 3, 5 + f, 2, 2, {0.9f, 0.85f, 0.7f, 1});
            box(11 + f, 11, 5 + f, 2, 2, {0.9f, 0.85f, 0.7f, 1});
            box(11 + f, 5, 10, 2, 2, {0.1f, 0.1f, 0.1f, 1});
            box(11 + f, 9, 10, 2, 2, {0.1f, 0.1f, 0.1f, 1});
        }
        // Flyer: a bat (wings up / down)
        for (int f = 0; f < 2; ++f) {
            const glm::vec4 purple{0.6f, 0.35f, 0.75f, 1};
            box(13 + f, 6, 6, 4, 5, purple);
            box(13 + f, 1, f == 0 ? 4 : 8, 5, 3, purple);
            box(13 + f, 10, f == 0 ? 4 : 8, 5, 3, purple);
            px(13 + f, 7, 8, {1, 0.9f, 0.2f, 1});
            px(13 + f, 8, 8, {1, 0.9f, 0.2f, 1});
        }
        return img;
    }

    mge::SpriteSheet makeSheet() {
        mge::SpriteSheet sheet = mge::SpriteSheet::grid({16 * 16, 16}, {16, 16}, 15);
        auto anim = [&](const char* name, std::vector<int> frames, float step, mge::AnimationMode mode) {
            mge::SpriteAnimation a;
            a.name = name;
            a.frames = std::move(frames);
            a.durations.assign(a.frames.size(), step);
            a.mode = mode;
            sheet.addAnimation(a);
        };
        anim("idle", {0, 1}, 0.4f, mge::AnimationMode::Loop);
        anim("run", {2, 3, 4, 5}, 0.09f, mge::AnimationMode::Loop);
        anim("jump", {6}, 0.1f, mge::AnimationMode::Once);
        anim("fall", {7}, 0.1f, mge::AnimationMode::Once);
        anim("attack", {8, 9}, 0.08f, mge::AnimationMode::Once);
        anim("hurt", {10}, 0.1f, mge::AnimationMode::Once);
        anim("walker", {11, 12}, 0.3f, mge::AnimationMode::Loop);
        anim("flyer", {13, 14}, 0.12f, mge::AnimationMode::Loop);
        return sheet;
    }

    // Room colours
    struct Palette {
        glm::vec4 sky, rock, edge;
    };
    const std::array<Palette, kRoomCount> kPalettes = {{
        {{0.10f, 0.12f, 0.20f, 1}, {0.30f, 0.32f, 0.42f, 1}, {0.50f, 0.55f, 0.65f, 1}},
        {{0.09f, 0.14f, 0.16f, 1}, {0.28f, 0.38f, 0.36f, 1}, {0.45f, 0.62f, 0.55f, 1}},
        {{0.14f, 0.10f, 0.20f, 1}, {0.38f, 0.30f, 0.48f, 1}, {0.70f, 0.55f, 0.85f, 1}},
        {{0.07f, 0.08f, 0.10f, 1}, {0.26f, 0.24f, 0.22f, 1}, {0.45f, 0.40f, 0.34f, 1}},
        {{0.18f, 0.07f, 0.07f, 1}, {0.40f, 0.20f, 0.18f, 1}, {0.75f, 0.35f, 0.25f, 1}},
    }};
    // Map layout (grid cells) of the rooms
    const std::array<glm::vec2, kRoomCount> kMapCells = {{{0, 1}, {1, 1}, {2, 0}, {2, 1}, {3, 1}}};

    class Action2DApp : public mge::Application {
    public:
        Action2DApp() : mge::Application(makeConfig()) {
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
            bindControls(m_platform->actions());
            m_ui2d = std::make_unique<mge::Renderer2D>(m_gpu->device(), m_gpu->swapchainFormat());
            if (!m_ui2d->valid()) return false;
            loadSprites();
            mge::ParticleEmitterDesc sparks = mge::particles::sparks();
            sparks.gravity = {0.0f, 25.0f, 0.0f}; // y down
            sparks.rate = 0.0f;                   // Bursts only
            sparks.burstCount = 0;
            sparks.sizeMin = 0.12f;
            sparks.sizeMax = 0.25f;
            m_sparks = mge::ParticleEmitter(sparks);
            mge::ParticleEmitterDesc dust = mge::particles::smoke();
            dust.gravity = {0.0f, -1.0f, 0.0f};
            dust.rate = 0.0f;
            dust.burstCount = 0;
            dust.sizeMin = 0.2f;
            dust.sizeMax = 0.4f;
            m_dust = mge::ParticleEmitter(dust);
            m_sfx = {m_audio->addSfx(mge::sfx::jump()),  m_audio->addSfx(mge::sfx::hurt()),
                     m_audio->addSfx(mge::sfx::coin()),  m_audio->addSfx(mge::sfx::explosion()),
                     m_audio->addSfx(mge::sfx::click()), m_audio->addSfx(mge::sfx::hurt(7))};
            m_savePath = mge::userDataPath("miniGameEngine", "action2d") / "save.sav";
            if (const char* capturePath = std::getenv("ACTION2D_CAPTURE")) m_capturePath = capturePath;
            newGame();
            if (const char* room = std::getenv("ACTION2D_ROOM")) {
                m_game->teleport(std::clamp(std::atoi(room), 0, kRoomCount - 1), {6.0f, 15.0f});
            }
            if (const char* start = std::getenv("ACTION2D_START")) {
                const std::string_view s(start);
                if (s == "play") m_screen = Screen::Playing;
                if (s == "map") m_screen = Screen::Map;
                if (s == "pause") m_screen = Screen::Paused;
            }
            return true;
        }

        void onFixedUpdate(float) override {
            if (m_screen != Screen::Playing) return;
            Input in;
            in.move = m_platform->axis("MoveX");
            in.jump = m_platform->isActionDown("Jump");
            in.dash = m_platform->isActionDown("Dash");
            in.attack = m_pendingAttack;
            in.interact = m_pendingInteract;
            m_pendingAttack = m_pendingInteract = false;
            m_game->step(in);
            handleEvents();
            if (m_game->dead()) m_screen = Screen::GameOver;
        }

        void onUpdate(float dt) override {
            const float realDt = time().unscaledDelta();
            time().setTimeScale(m_hitStop.update(realDt));
            if (m_screen == Screen::Playing) {
                if (m_platform->wasActionPressed("Attack")) m_pendingAttack = true;
                if (m_platform->wasActionPressed("Interact")) m_pendingInteract = true;
                if (m_platform->wasActionPressed("Pause")) m_screen = Screen::Paused;
                if (m_platform->wasActionPressed("Map")) m_screen = Screen::Map;
            } else if (m_screen == Screen::Map && (m_platform->wasActionPressed("Map"))) {
                m_screen = Screen::Playing;
            }
            m_camera.update(realDt);
            m_fade = std::max(0.0f, m_fade - realDt * 3.0f);
            m_banner = std::max(0.0f, m_banner - realDt);
            m_sparks.update(dt);
            m_dust.update(dt);
            m_animator.update(dt);
            m_enemyAnim.update(dt);
            updatePlayerAnimation();
        }

        void onRender() override {
            const mge::GpuFrame* frame = m_gpu->frame();
            if (!frame) return;
            renderTo(*frame->cmd, frame->swapchain, frame->width, frame->height);
            // Debug: ACTION2D_CAPTURE=file.png saves frame 90 (rendered again offscreen) and quits
            if (!m_capturePath.empty() && time().frameCount() == 90) capture(frame->width, frame->height);
        }

        void renderTo(mge::CommandBuffer& cmd, SDL_GPUTexture* target, std::uint32_t width,
                      std::uint32_t height) {
            const glm::vec2 screen{float(width), float(height)};
            {
                mge::ColorTarget clear;
                clear.texture = target;
                clear.clearColor = kPalettes[std::size_t(m_game->room())].sky;
                mge::RenderPass pass = cmd.beginRenderPass(clear);
            }
            // The room fills the screen
            m_camera.viewport = screen;
            m_camera.zoom = std::min(screen.x / float(kRoomWidth), screen.y / float(kRoomHeight));
            m_camera.position = {float(kRoomWidth) * 0.5f, float(kRoomHeight) * 0.5f};

            m_ui.begin(screen, mge::ui::uiInputFrom(m_platform->input()));
            buildUi(screen);
            m_ui.end();

            m_ui2d->begin(width, height, 1);
            if (m_screen != Screen::Title) drawWorld();
            if (m_fade > 0.0f) m_ui2d->rect({0, 0}, screen, {0, 0, 0, m_fade});
            mge::drawUi(*m_ui2d, m_ui.drawList());
            m_ui2d->flush(cmd, target);
        }

        void capture(std::uint32_t width, std::uint32_t height) {
            mge::GpuDevice& device = m_gpu->device();
            const SDL_GPUTextureFormat format = m_gpu->swapchainFormat();
            mge::GpuTexture target = device.createRenderTarget(width, height, format);
            mge::CommandBuffer cmd = device.acquireCommandBuffer();
            renderTo(cmd, target.get(), width, height);
            cmd.submitAndWait();
            std::vector<std::uint8_t> pixels = device.downloadTexture(target, width, height);
            mge::Image image(width, height);
            const bool bgra = format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM ||
                              format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB;
            for (std::uint32_t y = 0; y < height; ++y)
                for (std::uint32_t x = 0; x < width; ++x) {
                    const std::uint8_t* p = &pixels[(std::size_t(y) * width + x) * 4];
                    const float r = p[bgra ? 2 : 0] / 255.0f, g = p[1] / 255.0f, b = p[bgra ? 0 : 2] / 255.0f;
                    image.set(int(x), int(y), {r, g, b, 1.0f});
                }
            mge::writePng(image, m_capturePath);
            MGE_LOG_INFO("Action2D", "Captured ", m_capturePath);
            requestStop();
        }

        void onShutdown() override {
            m_spriteTexture = {};
            m_ui2d.reset();
        }

    private:
        static void bindControls(mge::ActionMap& a) {
            a.bindAxis("MoveX", mge::Key::D, mge::Key::A);
            a.bindAxis("MoveX", mge::Key::Right, mge::Key::Left);
            a.bindAxis("MoveX", mge::GamepadAxis::LeftX);
            a.bind("Jump", mge::Key::Space);
            a.bind("Jump", mge::GamepadButton::South);
            a.bind("Attack", mge::Key::J);
            a.bind("Attack", mge::GamepadButton::West);
            a.bind("Dash", mge::Key::K);
            a.bind("Dash", mge::Key::LeftShift);
            a.bind("Dash", mge::GamepadButton::RightShoulder);
            a.bind("Interact", mge::Key::W);
            a.bind("Interact", mge::Key::Up);
            a.bind("Interact", mge::GamepadButton::North);
            a.bind("Pause", mge::Key::Escape);
            a.bind("Pause", mge::GamepadButton::Start);
            a.bind("Map", mge::Key::M);
            a.bind("Map", mge::GamepadButton::Back);
        }

        void loadSprites() {
            // Optional pack: assets/action2d/player.png + player.json (Aseprite export with the same tags)
            if (mge::assetExists("action2d/player.png") && mge::assetExists("action2d/player.json")) {
                const auto json = mge::readAssetFile("action2d/player.json");
                std::string error;
                std::optional<mge::SpriteSheet> sheet =
                    json ? mge::parseAsepriteJson(std::string(json->begin(), json->end()), &error)
                         : std::nullopt;
                mge::Texture2D texture = mge::Texture2D::fromFile(m_gpu->device(), "action2d/player.png");
                if (sheet && texture && sheet->animation("idle")) {
                    m_sheet = std::move(*sheet);
                    m_spriteTexture = std::move(texture);
                    MGE_LOG_INFO("Action2D", "Using the sprite pack from assets/action2d");
                }
            }
            if (!m_spriteTexture) {
                const mge::Image image = makeSprites();
                m_spriteTexture =
                    mge::Texture2D::fromPixels(m_gpu->device(), image.width(), image.height(), image.data());
                m_sheet = makeSheet();
                m_proceduralSheet = makeSheet();
            } else {
                m_proceduralSheet = makeSheet();
                const mge::Image image = makeSprites();
                m_enemyTexture =
                    mge::Texture2D::fromPixels(m_gpu->device(), image.width(), image.height(), image.data());
            }
            m_animator.sheet = &m_sheet;
            m_animator.play(m_sheet.animation("idle"));
            m_enemyAnim.sheet = &m_proceduralSheet;
            m_enemyAnim.play(m_proceduralSheet.animation("walker"));
        }

        void newGame() {
            m_game = std::make_unique<Game>();
            m_game->setSaveFile(m_savePath);
            m_fade = 1.0f;
        }

        bool continueGame() {
            auto game = std::make_unique<Game>();
            game->setSaveFile(m_savePath);
            std::string error;
            if (!game->loadFromFile(&error)) {
                MGE_LOG_WARN("Action2D", "Continue: ", error);
                return false;
            }
            m_game = std::move(game);
            m_fade = 1.0f;
            return true;
        }

        void play(std::size_t sound, float gain = 0.5f) { m_audio->play(m_sfx[sound], gain); }

        void handleEvents() {
            for (const Event& e : m_game->events()) {
                const glm::vec3 at{e.position, 0.0f};
                switch (e.kind) {
                case EventKind::Hit:
                    m_sparks.burst(14, at);
                    m_hitStop.trigger(0.06f);
                    m_camera.shake(0.15f, 0.15f, std::uint32_t(m_shakeSeed++));
                    play(5, 0.4f);
                    break;
                case EventKind::EnemyKilled: m_dust.burst(10, at); break;
                case EventKind::PlayerHurt:
                case EventKind::PlayerDied:
                    m_camera.shake(0.35f, 0.3f, std::uint32_t(m_shakeSeed++));
                    m_hitStop.trigger(0.1f);
                    play(1);
                    break;
                case EventKind::BossDefeated:
                    m_camera.shake(0.6f, 0.8f, std::uint32_t(m_shakeSeed++));
                    m_sparks.burst(60, at);
                    play(3, 0.7f);
                    showBanner("THE GUARDIAN FALLS");
                    break;
                case EventKind::GotDash:
                    play(2, 0.7f);
                    showBanner("DASH: K / SHIFT / RB");
                    break;
                case EventKind::Saved:
                    play(4);
                    showBanner("GAME SAVED");
                    break;
                case EventKind::RoomChanged: m_fade = 0.8f; break;
                case EventKind::Dash: m_dust.burst(6, at); break;
                case EventKind::Jump: play(0, 0.25f); break;
                case EventKind::Land: m_dust.burst(3, at + glm::vec3(0, 0.45f, 0)); break;
                }
            }
            m_game->events().clear();
        }

        void showBanner(std::string text) {
            m_bannerText = std::move(text);
            m_banner = 2.0f;
        }

        void updatePlayerAnimation() {
            const mge::KinematicController2D& p = m_game->player();
            const char* name = "idle";
            if (m_game->invulnerable() > 0.7f)
                name = "hurt";
            else if (m_game->attacking())
                name = "attack";
            else if (!p.grounded())
                name = p.velocity().y < 0.0f ? "jump" : "fall";
            else if (std::abs(p.velocity().x) > 0.5f)
                name = "run";
            if (const mge::SpriteAnimation* a = m_sheet.animation(name)) m_animator.play(a);
        }

        glm::vec2 toScreen(const glm::vec2& world) const { return m_camera.worldToScreen(world); }

        void sprite(const mge::Texture2D* texture, const mge::SpriteSheet& sheet, int frame,
                    const glm::vec2& feet, float size, bool flip, const glm::vec4& tint) {
            if (frame < 0) return;
            const mge::UvRect uv = sheet.uv(frame);
            mge::SpriteDraw d;
            d.position = toScreen(feet);
            d.size = glm::vec2(size * m_camera.zoom);
            d.pivot = {0.5f, 1.0f};
            d.flipX = flip;
            d.uvMin = uv.min;
            d.uvMax = uv.max;
            d.tint = tint;
            d.nearest = true;
            m_ui2d->sprite(texture, d);
        }

        void drawWorld() {
            const Room& room = m_game->currentRoom();
            const Palette& pal = kPalettes[std::size_t(m_game->room())];
            const float z = m_camera.zoom;
            for (int y = 0; y < kRoomHeight; ++y)
                for (int x = 0; x < kRoomWidth; ++x) {
                    const Tile t = room.tile(x, y, m_game->hasDash());
                    const glm::vec2 p = toScreen({float(x), float(y)});
                    if (t == Tile::Solid) {
                        m_ui2d->rect(p, glm::vec2(z), pal.rock);
                        if (room.tile(x, y - 1, true) == Tile::Empty)
                            m_ui2d->rect(p, {z, z * 0.18f}, pal.edge);
                    } else if (t == Tile::OneWay) {
                        m_ui2d->rect(p, {z, z * 0.25f}, pal.edge);
                    } else if (t == Tile::Gate) {
                        const float glow = 0.6f + 0.4f * std::sin(float(time().unscaledElapsed()) * 4.0f);
                        m_ui2d->rect(p, glm::vec2(z), {0.15f, 0.1f, 0.2f, 1});
                        for (int bar = 0; bar < 3; ++bar)
                            m_ui2d->rect(p + glm::vec2(z * (0.15f + 0.3f * float(bar)), 0), {z * 0.12f, z},
                                         {0.9f * glow, 0.5f * glow, 1.0f * glow, 1});
                    }
                }
            // Save points and the dash shrine
            for (const glm::vec2& s : room.savePoints) {
                const bool near = m_game->nearSavePoint();
                m_ui2d->rect(toScreen(s + glm::vec2(-0.35f, -0.6f)), {z * 0.7f, z * 1.1f},
                             near ? glm::vec4(1.0f, 0.9f, 0.4f, 1) : glm::vec4(0.8f, 0.7f, 0.3f, 1));
                m_ui2d->rect(toScreen(s + glm::vec2(-0.15f, -0.95f)), {z * 0.3f, z * 0.3f}, {1, 1, 0.8f, 1});
            }
            if (m_game->dashPickupPresent())
                for (const glm::vec2& a : room.dashPickups) {
                    const float bob = std::sin(float(time().unscaledElapsed()) * 3.0f) * 0.15f;
                    m_ui2d->rect(toScreen(a + glm::vec2(-0.3f, -0.3f + bob)), glm::vec2(z * 0.6f),
                                 {0.4f, 1.0f, 0.9f, 1});
                }
            // Enemies
            const mge::Texture2D* enemyTexture = m_enemyTexture ? &m_enemyTexture : &m_spriteTexture;
            for (const Enemy& e : m_game->enemies()) {
                if (!e.alive()) continue;
                const glm::vec4 tint = e.hurt > 0.0f ? glm::vec4(1, 0.4f, 0.4f, 1) : glm::vec4(1);
                const glm::vec2 feet{e.center().x, e.position.y + e.size.y};
                const int step = m_enemyAnim.step() % 2;
                if (e.kind == EnemyKind::Walker)
                    sprite(enemyTexture, m_proceduralSheet, 11 + step, feet, 1.0f, e.direction > 0, tint);
                else if (e.kind == EnemyKind::Flyer)
                    sprite(enemyTexture, m_proceduralSheet, 13 + step, feet, 1.0f, e.direction < 0, tint);
                else
                    sprite(enemyTexture, m_proceduralSheet, 11 + step, feet, 2.3f, e.direction > 0,
                           e.hurt > 0.0f ? glm::vec4(1, 0.5f, 0.5f, 1) : glm::vec4(1.0f, 0.45f, 0.35f, 1));
            }
            // Player (blinks while invulnerable)
            const mge::KinematicController2D& p = m_game->player();
            const bool blink = m_game->invulnerable() > 0.0f && int(m_game->invulnerable() * 15.0f) % 2 == 0;
            if (!blink)
                sprite(&m_spriteTexture, m_sheet, m_animator.frame(), {p.box().center().x, p.box().max.y},
                       1.25f, p.facing() < 0, glm::vec4(1));
            if (m_game->attacking()) {
                const mge::Rect2 a = m_game->attackBox();
                m_ui2d->rect(toScreen(a.min), (a.max - a.min) * z * glm::vec2(1.0f, 0.25f) + glm::vec2(0, 2),
                             {1, 1, 1, 0.5f});
            }
            // Particles (world units → screen)
            mge::ParticleDraw2DOptions particles;
            particles.pixelsPerUnit = z;
            particles.offset = m_camera.worldToScreen({0.0f, 0.0f});
            mge::drawParticles2D(*m_ui2d, m_sparks, particles);
            mge::drawParticles2D(*m_ui2d, m_dust, particles);
        }

        void buildUi(const glm::vec2& screen) {
            using namespace mge::ui;
            if (m_screen == Screen::Title) {
                beginMenu("title", "A C T I O N   2 D");
                const bool canContinue = std::filesystem::exists(m_savePath);
                if (canContinue && m_ui.button("Continue")) {
                    if (continueGame()) m_screen = Screen::Playing;
                }
                if (m_ui.button("New game")) {
                    newGame();
                    m_screen = Screen::Playing;
                }
                if (m_ui.button("Quit")) requestStop();
                TextOptions muted;
                muted.muted = true;
                muted.wrap = true;
                m_ui.label("Find the dash, open the gate, defeat the guardian.", muted);
                m_ui.endPanel();
                return;
            }
            hud(screen);
            if (m_screen == Screen::Paused) {
                beginMenu("pause", "PAUSED");
                if (m_ui.button("Resume")) m_screen = Screen::Playing;
                if (m_ui.button("Map")) m_screen = Screen::Map;
                if (m_ui.button("Quit to title")) m_screen = Screen::Title;
                m_ui.endPanel();
                if (m_ui.backPressed()) m_screen = Screen::Playing;
            } else if (m_screen == Screen::Map) {
                mapScreen();
            } else if (m_screen == Screen::GameOver) {
                beginMenu("over", "YOU DIED");
                if (std::filesystem::exists(m_savePath) && m_ui.button("Continue from save")) {
                    if (continueGame()) m_screen = Screen::Playing;
                }
                if (m_ui.button("Title")) m_screen = Screen::Title;
                m_ui.endPanel();
            }
        }

        void beginMenu(const char* id, const char* title) {
            using namespace mge::ui;
            m_ui.beginPanel(id, Anchor::Center, {360, 0});
            TextOptions centre;
            centre.align = Align::Center;
            m_ui.label(title, centre);
            m_ui.spacer(4);
        }

        void hud(const glm::vec2& screen) {
            using namespace mge::ui;
            m_ui.beginPanel("hud", Rect{{12, 12}, {0, 0}}, Axis::Row);
            for (int i = 0; i < kMaxHealth; ++i) {
                m_ui.nextSize(Size::fixed(18), Size::fixed(18));
                const Rect r = m_ui.allocate({18, 18});
                m_ui.drawRect(r, i < m_game->health() ? glm::vec4(0.9f, 0.2f, 0.25f, 1)
                                                      : glm::vec4(0.25f, 0.2f, 0.22f, 1));
            }
            m_ui.spacer(8);
            m_ui.label(m_game->currentRoom().name + (m_game->hasDash() ? "   DASH" : ""));
            m_ui.endPanel();
            if (m_game->nearSavePoint() && m_screen == Screen::Playing) {
                TextOptions centre;
                centre.align = Align::Center;
                m_ui.beginPanel("prompt", Anchor::Bottom, {300, 0}, Axis::Column, {0, -20});
                m_ui.label("W / Y: rest and save", centre);
                m_ui.endPanel();
            }
            for (const Enemy& e : m_game->enemies())
                if (e.kind == EnemyKind::Boss && e.alive()) {
                    m_ui.healthBar({screen.x * 0.5f, 28.0f}, float(e.health) / 8.0f, {420, 12});
                }
            if (m_banner > 0.0f) {
                TextOptions centre;
                centre.align = Align::Center;
                m_ui.beginPanel("banner", Anchor::Top, {420, 0}, Axis::Column, {0, 60});
                m_ui.label(m_bannerText, centre);
                m_ui.endPanel();
            }
        }

        void mapScreen() {
            using namespace mge::ui;
            m_ui.beginPanel("map", Anchor::Center, {560, 0});
            TextOptions centre;
            centre.align = Align::Center;
            m_ui.label("MAP", centre);
            const Rect area = m_ui.allocate({520, 220});
            const glm::vec2 cell{110, 70};
            const glm::vec2 origin = area.pos + glm::vec2(20, 30);
            for (int r = 0; r < kRoomCount; ++r) {
                const glm::vec2 pos = origin + kMapCells[std::size_t(r)] * (cell + glm::vec2(12, 16));
                const bool visited = m_game->visited()[std::size_t(r)];
                const bool here = r == m_game->room();
                m_ui.drawRect({pos, cell},
                              visited ? kPalettes[std::size_t(r)].rock : glm::vec4(0.12f, 0.12f, 0.15f, 1));
                if (here) m_ui.drawOutline({pos, cell}, m_ui.style().focus, 3.0f);
                if (visited)
                    m_ui.drawText(pos + glm::vec2(8, 8), rooms()[std::size_t(r)].name, m_ui.style().text);
            }
            TextOptions muted;
            muted.muted = true;
            muted.align = Align::Center;
            m_ui.label("M / Back: close", muted);
            m_ui.endPanel();
            if (m_ui.backPressed()) m_screen = Screen::Playing;
        }

        static mge::ApplicationConfig makeConfig() {
            mge::ApplicationConfig config;
            config.title = "miniGameEngine - action2d";
            config.width = 1280;
            config.height = 720;
            config.tickRate = 60.0;
            return config;
        }

        mge::PlatformModule* m_platform = nullptr;
        mge::GpuModule* m_gpu = nullptr;
        mge::AudioModule* m_audio = nullptr;
        std::unique_ptr<mge::Renderer2D> m_ui2d;
        mge::ui::Context m_ui;
        std::unique_ptr<Game> m_game;
        Screen m_screen = Screen::Title;
        mge::Camera2D m_camera;
        mge::HitStop m_hitStop;
        mge::ParticleEmitter m_sparks;
        mge::ParticleEmitter m_dust;
        mge::Texture2D m_spriteTexture;
        mge::Texture2D m_enemyTexture;
        mge::SpriteSheet m_sheet;
        mge::SpriteSheet m_proceduralSheet;
        mge::SpriteAnimator m_animator;
        mge::SpriteAnimator m_enemyAnim;
        std::array<mge::SampleId, 6> m_sfx{};
        std::filesystem::path m_savePath;
        std::string m_capturePath;
        bool m_pendingAttack = false;
        bool m_pendingInteract = false;
        float m_fade = 0.0f;
        float m_banner = 0.0f;
        std::string m_bannerText;
        int m_shakeSeed = 1;
    };

} // namespace

mge::Application* mge::createApplication() {
    return new Action2DApp();
}
