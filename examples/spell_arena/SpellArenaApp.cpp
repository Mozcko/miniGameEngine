// Spell arena (#514): a mage against waves of monsters. The spells, what they cost, their cooldowns and
// everything that they do are data (spells.abilities.json, embedded); the rules that need positions are in
// SpellArena (headless, tested in tests/examples/test_spell_arena.cpp). Shapes and synthesized sounds: no
// files. WASD: move, mouse: aim, left button or 1: bolt, 2: nova, 3: ward, 4: mend, R: again, Esc: quit.
// SPELL_ARENA_DATA=<folder> reads spells.abilities.json from there, and again whenever it's saved.
// SPELL_ARENA_DEMO=1 plays by itself.
#include <SpellData.h>
#include <examples/spell_arena/SpellArena.h>
#include <mge/mge.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>

namespace {

    using spell_arena::Body;
    using spell_arena::Game;
    using spell_arena::Kind;

    const glm::vec4 kFloor(0.13f, 0.14f, 0.20f, 1.0f);
    const glm::vec4 kTile(0.15f, 0.16f, 0.23f, 1.0f);
    const glm::vec4 kText(0.93f, 0.93f, 0.97f, 1.0f);
    const glm::vec4 kDim(0.60f, 0.62f, 0.72f, 1.0f);
    const glm::vec4 kFire(1.0f, 0.55f, 0.20f, 1.0f);
    const glm::vec4 kIce(0.45f, 0.80f, 1.0f, 1.0f);
    const glm::vec4 kWard(0.95f, 0.85f, 0.45f, 1.0f);
    const glm::vec4 kHeal(0.45f, 0.90f, 0.50f, 1.0f);
    const glm::vec4 kPain(1.0f, 0.35f, 0.35f, 1.0f);
    const glm::vec4 kSpellColors[] = {kFire, kIce, kWard, kHeal};

    glm::vec4 faded(const glm::vec4& color, float alpha) {
        return {glm::vec3(color), alpha};
    }

    const char* explain(mge::AbilityCheck check) {
        switch (check) {
        case mge::AbilityCheck::Cooldown: return "Not ready yet";
        case mge::AbilityCheck::Cost: return "Not enough mana";
        case mge::AbilityCheck::Tags: return "Stunned";
        default: return "";
        }
    }

    class SpellArenaApp : public mge::Application {
    public:
        SpellArenaApp() : mge::Application(makeConfig()) {
            addModule<mge::PlatformModule>();
            addModule<mge::GpuModule>();
            addModule<mge::AudioModule>();
        }

    protected:
        bool onInit() override {
            m_platform = getModule<mge::PlatformModule>();
            m_gpu = getModule<mge::GpuModule>();
            m_audio = getModule<mge::AudioModule>();
            m_sounds = {m_audio->addSfx(mge::sfx::click(4)), m_audio->addSfx(mge::sfx::explosion(2)),
                        m_audio->addSfx(mge::sfx::powerUp(3)), m_audio->addSfx(mge::sfx::hurt(5))};

            mge::ActionMap& actions = m_platform->actions();
            actions.bindAxis("Horizontal", mge::Key::D, mge::Key::A);
            actions.bindAxis("Vertical", mge::Key::S, mge::Key::W);
            actions.bind("Spell1", mge::MouseButton::Left);
            actions.bind("Spell1", mge::Key::Num1);
            actions.bind("Spell2", mge::Key::Num2);
            actions.bind("Spell3", mge::Key::Num3);
            actions.bind("Spell4", mge::Key::Num4);
            actions.bind("Again", mge::Key::R);
            actions.bind("Quit", mge::Key::Escape);

            std::vector<std::string> errors;
            m_spells =
                mge::parseAbilityText(spell_arena::kSpellData, &errors).value_or(mge::AbilityLibrary{});
            for (const std::string& error : errors) {
                MGE_LOG_ERROR("SpellArena", "spells.abilities.json: ", error);
            }
            if (const char* folder = std::getenv("SPELL_ARENA_DATA")) {
                mge::registerAbilityLoader(assets());
                assets().setHotReload(true);
                m_file = assets().load<mge::AbilityLibrary>(std::string(folder) + "/spells.abilities.json");
            }
            const char* demo = std::getenv("SPELL_ARENA_DEMO");
            m_demo = demo && std::string(demo) != "0";
            m_painter = std::make_unique<mge::Renderer2D>(m_gpu->device(), m_gpu->swapchainFormat());
            start();
            return errors.empty() && m_painter->valid();
        }

        void onShutdown() override { m_painter.reset(); }

        void onUpdate(float dt) override {
            if (m_platform->wasActionPressed("Quit")) requestStop();
            if (m_platform->wasActionPressed("Again")) start();
            const mge::Vec2f mouse = m_platform->input().mousePosition();
            const glm::vec2 target = (glm::vec2(mouse.x, mouse.y) * m_mouseScale - m_corner) / m_scale;
            m_input.move = {m_platform->axis("Horizontal"), m_platform->axis("Vertical")};
            m_input.aim = target - m_game->registry().get<Body>(m_game->mage()).position;
            for (int i = 0; i < 4; ++i) {
                const std::string action = "Spell" + std::to_string(i + 1);
                // The bolt goes on for as long as it's held
                if (m_platform->wasActionPressed(action) || (i == 0 && m_platform->isActionDown(action))) {
                    m_input.spell = i;
                }
            }
            m_numbers.update(dt);
            m_messageLeft = std::max(m_messageLeft - dt, 0.0f);
            m_ringLeft = std::max(m_ringLeft - dt, 0.0f);
        }

        void onFixedUpdate(float dt) override {
            m_game->step(m_demo ? m_game->autopilot() : m_input, dt);
            m_input.spell.reset();
            for (const spell_arena::Event& event : m_game->takeEvents()) show(event);
        }

        void onRender() override {
            const mge::GpuFrame* frame = m_gpu->frame();
            if (!frame) return;
            const float density = std::max(std::round(frame->displayScale), 1.0f);
            m_mouseScale = frame->displayScale / density;
            m_window = glm::vec2(frame->width, frame->height) / density;
            const glm::vec2 room = m_window - glm::vec2(0.0f, kHudHeight);
            m_scale = std::min(room.x / spell_arena::kField.x, room.y / spell_arena::kField.y);
            m_corner = (room - spell_arena::kField * m_scale) * 0.5f;

            m_painter->begin(frame->width, frame->height, density);
            drawField();
            m_game->registry().each<Body>(
                [&](mge::Entity entity, const Body& body) { drawBody(entity, body); });
            for (const spell_arena::Bolt& bolt : m_game->bolts()) {
                const glm::vec2 at = toScreen(bolt.position);
                m_painter->line(at - bolt.velocity * 0.05f * m_scale, at, faded(kFire, 0.5f), 0.2f * m_scale);
                m_painter->circle(at, 0.2f * m_scale, kFire);
            }

            m_hud.begin(m_window, {});
            drawBars();
            const glm::vec2 margin = m_corner / m_scale;
            const glm::vec2 end = (m_window - m_corner) / m_scale;
            const glm::mat4 view = glm::orthoRH_ZO(-margin.x, end.x, end.y, -margin.y, -1.0f, 1.0f);
            m_numbers.draw(m_hud, view, m_window);
            m_hud.end();
            mge::drawUi(*m_painter, m_hud.drawList());
            m_painter->flush(*frame->cmd, frame->swapchain);
        }

    private:
        static mge::ApplicationConfig makeConfig() {
            mge::ApplicationConfig config;
            config.title = "Spell arena";
            config.width = 1280;
            config.height = 720;
            return config;
        }

        void start() {
            m_game = std::make_unique<Game>();
            m_game->magic().use(m_spells);
            if (m_file.valid()) m_game->magic().use(m_file);
            m_numbers = {};
        }

        glm::vec2 toScreen(const glm::vec2& p) const { return m_corner + p * m_scale; }

        void say(const std::string& text) {
            m_message = text;
            m_messageLeft = 1.0f;
        }

        void show(const spell_arena::Event& event) {
            using EventKind = spell_arena::Event::Kind;
            const glm::vec3 above(event.position.x, event.position.y - 0.8f, 0.0f);
            switch (event.kind) {
            case EventKind::Bolt: m_audio->play(m_sounds[0], 0.3f); break;
            case EventKind::Nova:
                m_audio->play(m_sounds[1], 0.4f);
                m_ring = event.position;
                m_ringLeft = kRingTime;
                break;
            case EventKind::Hurt:
                if (event.mage) m_audio->play(m_sounds[3], 0.5f);
                m_numbers.add(above, number(event.amount), event.mage ? kPain : kText, 0.8f);
                break;
            case EventKind::Healed: m_numbers.add(above, "+" + number(event.amount), kHeal, 0.8f); break;
            case EventKind::Died: m_audio->play(m_sounds[2], 0.25f); break;
            case EventKind::Refused: say(explain(event.reason)); break;
            }
        }

        static std::string number(float value) {
            char text[16];
            std::snprintf(text, sizeof(text), std::abs(value - std::round(value)) < 0.05f ? "%.0f" : "%.1f",
                          static_cast<double>(value));
            return text;
        }

        void drawField() {
            m_painter->rect({0.0f, 0.0f}, m_window, kFloor * glm::vec4(0.6f, 0.6f, 0.6f, 1.0f));
            m_painter->rect(m_corner, spell_arena::kField * m_scale, kFloor);
            const glm::ivec2 tiles(spell_arena::kField);
            for (int y = 0; y < tiles.y; ++y) {
                for (int x = y % 2; x < tiles.x; x += 2) {
                    m_painter->rect(toScreen(glm::vec2(x, y)), glm::vec2(m_scale), kTile);
                }
            }
            if (m_ringLeft > 0.0f) {
                const float age = 1.0f - m_ringLeft / kRingTime;
                m_painter->circle(toScreen(m_ring), spell_arena::kNovaRadius * m_scale * std::sqrt(age),
                                  faded(kIce, 0.35f * (1.0f - age)));
            }
        }

        void drawBody(mge::Entity entity, const Body& body) {
            const mge::Abilities& state = m_game->registry().get<mge::Abilities>(entity);
            const glm::vec2 at = toScreen(body.position);
            const float radius = body.radius * m_scale;
            glm::vec4 color = body.kind == Kind::Mage  ? glm::vec4(0.55f, 0.50f, 0.95f, 1.0f)
                              : body.kind == Kind::Imp ? glm::vec4(0.75f, 0.30f, 0.35f, 1.0f)
                                                       : glm::vec4(0.50f, 0.36f, 0.30f, 1.0f);
            if (state.hasTag("status.frozen")) color = glm::mix(color, kIce, 0.7f);
            if (state.hasTag("immune.claws")) m_painter->circle(at, radius * 1.6f, faded(kWard, 0.35f));
            if (state.hasTag("status.mending")) m_painter->circle(at, radius * 1.35f, faded(kHeal, 0.35f));
            if (state.hasTag("status.burning")) {
                m_painter->circle(at, radius * 1.25f, faded(kFire, 0.6f));
            }
            m_painter->circle(at, radius, glm::vec4(glm::vec3(color) * 0.55f, 1.0f));
            m_painter->circle(at, radius * 0.85f, color);
            m_painter->circle(at + body.facing * radius * 0.55f, radius * 0.22f, kText); // Where it looks
            if (state.casting.empty()) return;
            const float done = 1.0f - state.castLeft / std::max(state.castTime, 1e-3f);
            const glm::vec2 size(radius * 2.0f, 5.0f);
            const glm::vec2 corner = at + glm::vec2(-radius, radius + 6.0f);
            m_painter->rect(corner, size, faded(kFloor, 0.9f));
            m_painter->rect(corner, {size.x * done, size.y}, kWard);
        }

        void drawBars() {
            mge::Registry& registry = m_game->registry();
            registry.each<Body, mge::Attributes>([&](mge::Entity, const Body& body, mge::Attributes& stats) {
                const float health = stats.value("health") / stats.value("maxHealth");
                if (body.kind != Kind::Mage && health < 1.0f) {
                    const glm::vec2 above = toScreen(body.position - glm::vec2(0.0f, body.radius + 0.25f));
                    m_hud.healthBar(above, health, {body.radius * 2.2f * m_scale, 5.0f}, kPain);
                }
            });

            const mge::Entity mage = m_game->mage();
            const glm::vec2 slot(76.0f, 60.0f);
            const float gap = 10.0f;
            const glm::vec2 corner((m_window.x - 4.0f * slot.x - 3.0f * gap) * 0.5f,
                                   m_window.y - slot.y - 12.0f);
            for (int i = 0; i < 4; ++i) {
                drawSpell(i, {corner + glm::vec2(static_cast<float>(i) * (slot.x + gap), 0.0f), slot});
            }
            const float width = 200.0f;
            const float middle = corner.y + slot.y * 0.5f;
            drawBar({corner.x - width - 20.0f, middle - 11.0f}, width, m_game->value(mage, "health"),
                    m_game->value(mage, "maxHealth"), kPain);
            drawBar({corner.x + 4.0f * slot.x + 3.0f * gap + 20.0f, middle - 11.0f}, width,
                    m_game->value(mage, "mana"), 100.0f, kIce);

            // What is on the mage, and for how long
            float x = corner.x;
            for (const mge::ActiveEffect& effect : registry.get<mge::Abilities>(mage).effects) {
                if (effect.duration <= 0.0f) continue;
                m_hud.drawText({x, corner.y - 26.0f}, effect.effect + " " + number(effect.remaining), kText,
                               1.0f);
                x += 8.0f * static_cast<float>(effect.effect.size() + 6);
            }
            const std::string score =
                "Wave " + std::to_string(m_game->wave()) + "   " + std::to_string(m_game->kills()) + " slain";
            m_hud.drawText({16.0f, 14.0f}, score, kText, 2.0f);
            if (m_game->over()) {
                centered("You fell. R: again", m_window.y * 0.4f, kPain, 3.0f);
            } else if (m_messageLeft > 0.0f) {
                centered(m_message, corner.y - 54.0f, faded(kText, m_messageLeft), 2.0f);
            }
        }

        void centered(const std::string& text, float y, const glm::vec4& color, float size) {
            const float width = 8.0f * size * static_cast<float>(text.size());
            m_hud.drawText({(m_window.x - width) * 0.5f, y}, text, color, size);
        }

        void drawBar(const glm::vec2& at, float width, float value, float max, const glm::vec4& color) {
            m_hud.drawRect({at, {width, 22.0f}}, faded(kFloor, 0.9f));
            m_hud.drawRect({at, {width * std::clamp(value / max, 0.0f, 1.0f), 22.0f}}, color * 0.8f);
            m_hud.drawText(at + glm::vec2(8.0f, 7.0f), number(std::ceil(value)) + " / " + number(max), kText,
                           1.0f);
        }

        void drawSpell(int index, const mge::ui::Rect& slot) {
            const char* name = spell_arena::kSpells[static_cast<std::size_t>(index)];
            const mge::AbilityStatus status =
                m_game->magic().status(m_game->registry(), m_game->mage(), name);
            const bool ready = status.check == mge::AbilityCheck::Ok;
            const glm::vec4 color = kSpellColors[index];
            m_hud.drawRect(slot, faded(kFloor, 0.92f));
            m_hud.drawRect({slot.pos, {slot.size.x, 5.0f}}, faded(color, ready ? 1.0f : 0.4f));
            m_hud.drawText(slot.pos + glm::vec2(8.0f, 14.0f), std::to_string(index + 1), kDim, 1.0f);
            m_hud.drawText(slot.pos + glm::vec2(20.0f, 14.0f), name, ready ? kText : kDim, 1.0f);
            if (status.maxCharges > 1) {
                m_hud.drawText(slot.pos + glm::vec2(slot.size.x - 20.0f, 32.0f),
                               std::to_string(status.charges), color, 2.0f);
            }
            if (status.recharge > 0.0f && status.cooldown > 0.0f) {
                // The shade goes up as the charge comes back
                const float left = slot.size.y * status.recharge / status.cooldown;
                const float shade = status.charges > 0 ? 0.25f : 0.6f;
                m_hud.drawRect({slot.pos, {slot.size.x, left}}, {0.0f, 0.0f, 0.0f, shade});
                m_hud.drawText(slot.pos + glm::vec2(8.0f, 36.0f), number(status.recharge), kText, 1.0f);
            }
            m_hud.drawOutline(slot, ready ? color : faded(kDim, 0.4f), 1.0f);
        }

        static constexpr float kRingTime = 0.5f;
        static constexpr float kHudHeight = 108.0f; // Under the field

        mge::PlatformModule* m_platform = nullptr;
        mge::GpuModule* m_gpu = nullptr;
        mge::AudioModule* m_audio = nullptr;
        std::unique_ptr<mge::Renderer2D> m_painter;
        std::vector<mge::SampleId> m_sounds;
        mge::ui::Context m_hud;
        mge::ui::DamageNumbers m_numbers;

        mge::AbilityLibrary m_spells;
        mge::Handle<mge::AbilityLibrary> m_file;
        std::unique_ptr<Game> m_game;
        spell_arena::Input m_input;
        bool m_demo = false;
        std::string m_message;
        float m_messageLeft = 0.0f;
        glm::vec2 m_ring{0.0f};
        float m_ringLeft = 0.0f;
        glm::vec2 m_window{1280.0f, 720.0f}; // Logical pixels
        float m_mouseScale = 1.0f;           // From the mouse to those
        glm::vec2 m_corner{0.0f};            // Of the field
        float m_scale = 40.0f;               // Pixels per metre
    };

} // namespace

mge::Application* mge::createApplication() {
    return new SpellArenaApp();
}
