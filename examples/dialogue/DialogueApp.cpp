// Dialogue demo (#221): a short branching conversation with a gate guard in English and Spanish, driven by
// mge::DialogueRunner (Yarn-style script) and drawn with ui::DialogueBox (typewriter, options with mouse,
// keyboard or gamepad). L switches the language mid-conversation, F6 / F9 save and restore the conversation,
// Enter restarts it at the end. DIALOGUE_LANG=es starts in Spanish. Zero assets: script and strings are
// below. The quest of the conversation (#516, mge::QuestLog) is started, counted and ended by the script's
// <<quest …>> commands; being turned away twice fails it, which opens another way.
#include <mge/mge.h>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

    const char* kScript = R"(
title: Gate
---
<<declare $gold = 12>>
<<declare $friendly = false>>
<<if $quest_brother_tavern == "active">>
    <<jump Tavern>>
<<elseif $quest_brother_wall == "active">>
    <<jump Wall>>
<<endif>>
Guard: Halt! Who goes there? #line:gate_halt
-> A traveller from the south. #line:gate_traveller
    <<set $friendly to true>>
    <<mood happy>>
    Guard: Welcome, traveller. The roads are dangerous lately. #line:gate_welcome
-> Someone with gold to spare. <<if $gold >= 10>> #line:gate_gold
    <<give_gold -10>>
    Guard: Ten coins. Pleasure doing business. #line:gate_bribe
    <<jump Inside>>
-> None of your business. #line:gate_rude
    <<mood angry>>
    Guard: Then turn around. #line:gate_leave
    <<quest report turned_away brother>>
    <<stop>>
Guard: What brings you to the city? #line:gate_why
-> Trade. #line:gate_trade
    Guard: The market opens at dawn. #line:gate_market
-> I'm looking for my brother. #line:gate_brother
    Guard: Ask at the tavern. Everyone ends up there. #line:gate_tavern
<<jump Inside>>
===
title: Inside
---
<<if $friendly>>
    Guard: Stay safe, and mind the dogs. #line:inside_safe
<<else>>
    Guard: Move along. #line:inside_move
<<endif>>
You walk through the gate with {$gold} gold in your purse. #line:inside_gold
<<quest report entered city>>
===
title: Tavern
---
Innkeeper: Your brother? He took the road to the mountains this morning. #line:tavern_news
<<quest complete brother tavern>>
===
title: Wall
---
You climb the wall at night, where nobody looks. There he is, on the other side. #line:wall_climb
<<quest complete brother wall>>
===
)";

    const char* kQuests = R"({
        "format": "mge-quests", "version": 1,
        "quests": {
            "brother": {
                "automatic": true,
                "objectives": [
                    {"name": "gate", "count": {"event": "entered", "of": "city"},
                     "failCount": {"event": "turned_away", "times": 2}},
                    {"name": "tavern", "after": ["gate"]},
                    {"name": "wall", "afterFailed": ["gate"]}
                ]
            }
        }
    })";

    const char* kStrings = R"(key,en,es
gate_halt,Halt! Who goes there?,¡Alto! ¿Quién va?
gate_traveller,A traveller from the south.,Un viajero del sur.
gate_welcome,"Welcome, traveller. The roads are dangerous lately.","Bienvenido, viajero. Los caminos están peligrosos últimamente."
gate_gold,Someone with gold to spare.,Alguien con oro de sobra.
gate_bribe,Ten coins. Pleasure doing business.,Diez monedas. Un placer hacer negocios.
gate_rude,None of your business.,No es asunto tuyo.
gate_leave,Then turn around.,Entonces date la vuelta.
gate_why,What brings you to the city?,¿Qué te trae a la ciudad?
gate_trade,Trade.,Comercio.
gate_market,The market opens at dawn.,El mercado abre al amanecer.
gate_brother,I'm looking for my brother.,Busco a mi hermano.
gate_tavern,Ask at the tavern. Everyone ends up there.,Pregunta en la taberna. Todos acaban allí.
inside_safe,"Stay safe, and mind the dogs.","Cuídate, y ojo con los perros."
inside_move,Move along.,Circula.
inside_gold,You walk through the gate with {$gold} gold in your purse.,Cruzas la puerta con {$gold} de oro en la bolsa.
tavern_news,Your brother? He took the road to the mountains this morning.,¿Tu hermano? Esta mañana tomó el camino de las montañas.
wall_climb,"You climb the wall at night, where nobody looks. There he is, on the other side.","Trepas la muralla de noche, donde nadie mira. Ahí está, al otro lado."
quest_brother,Find my brother,Encontrar a mi hermano
quest_brother_gate,Get into the city,Entrar en la ciudad
quest_brother_tavern,Ask at the tavern,Preguntar en la taberna
quest_brother_wall,Find another way in,Buscar otra entrada
hud_language,Language: English (L),Idioma: español (L)
hud_gold,Gold: {gold},Oro: {gold}
hud_end,"The end. Enter: again, Esc: quit","Fin. Intro: otra vez, Esc: salir"
)";

    class DialogueApp : public mge::Application {
    public:
        DialogueApp() : mge::Application(makeConfig()) {
            addModule<mge::PlatformModule>();
            addModule<mge::GpuModule>();
        }

    protected:
        bool onInit() override {
            m_platform = getModule<mge::PlatformModule>();
            m_gpu = getModule<mge::GpuModule>();
            if (!m_platform || !m_gpu) return false;
            mge::ActionMap& actions = m_platform->actions();
            actions.bind("Quit", mge::Key::Escape);
            actions.bind("Language", mge::Key::L);
            actions.bind("Language", mge::GamepadButton::Back);
            actions.bind("Save", mge::Key::F6);
            actions.bind("Load", mge::Key::F9);
            actions.bind("Restart", mge::Key::Enter);
            actions.bind("Restart", mge::GamepadButton::Start);

            std::string error;
            if (!m_program.parse(kScript, &error) || !m_strings.loadCsv(kStrings, &error)) {
                MGE_LOG_ERROR("Dialogue", error);
                return false;
            }
            // DIALOGUE_FILE=path: play that script instead and reload it whenever the file changes (#362)
            if (const char* file = std::getenv("DIALOGUE_FILE"); file && *file) {
                mge::registerDialogueAssetLoader(assets());
                m_file = assets().loadNow<mge::DialogueAsset>(file);
                if (!m_file.ready()) {
                    MGE_LOG_ERROR("Dialogue", "Could not load ", file);
                    return false;
                }
                m_seen = m_file.version();
                assets().setHotReload(true);
            }
            std::vector<std::string> mistakes;
            const auto quests = mge::parseQuestText(kQuests, &mistakes);
            if (!quests) {
                MGE_LOG_ERROR("Dialogue", mistakes.front());
                return false;
            }
            m_quests.use(*quests);
            // DIALOGUE_DEMO=01: plays by itself, and takes these options (for tests)
            const char* demo = std::getenv("DIALOGUE_DEMO");
            m_demo = demo ? demo : "";
            m_strings.setFallbackLanguage("en");
            const char* lang = std::getenv("DIALOGUE_LANG");
            m_strings.setLanguage(lang && std::string_view(lang) == "es" ? "es" : "en");
            m_ui2d = std::make_unique<mge::Renderer2D>(m_gpu->device(), m_gpu->swapchainFormat());
            if (!m_ui2d->valid()) return false;
            m_box.width = 760.0f;
            // DIALOGUE_FONT=fonts/inter.json: a font of `mge font` instead of the built-in one (#533)
            if (const char* file = std::getenv("DIALOGUE_FONT"); file && *file) {
                m_font = mge::GpuFont::create(m_gpu->device(), mge::loadFontAtlas(file));
                if (!m_font.valid()) return false;
                m_ui.setFont(&m_font.font, 22.0f);
                m_ui.style().textEffects.shadow = {1.0f, 2.0f};
                m_ui.style().textEffects.shadowSoftness = 1.5f;
            }
            restart();
            return true;
        }

        void onUpdate(float dt) override {
            if (m_file.ready() && m_file.version() != m_seen) {
                m_seen = m_file.version();
                m_runner->reload(m_file->program); // Same node, from its first line; variables kept
                MGE_LOG_INFO("Dialogue", "Script reloaded");
            }
            if (m_platform->wasActionPressed("Language"))
                m_strings.setLanguage(m_strings.language() == "en" ? "es" : "en");
            if (m_platform->wasActionPressed("Save")) {
                m_saved =
                    mge::json::Value::Object{{"dialogue", m_runner->save()}, {"quests", m_quests.save()}};
                MGE_LOG_INFO("Dialogue", "Conversation saved");
            }
            if (m_platform->wasActionPressed("Load") && m_saved.isObject()) {
                if (m_runner->load(m_saved["dialogue"]) && m_quests.load(m_saved["quests"]))
                    MGE_LOG_INFO("Dialogue", "Conversation restored");
            }
            if (!m_runner->running()) {
                if (m_platform->wasActionPressed("Restart")) restart();
                if (m_platform->wasActionPressed("Quit")) requestStop();
            }
            m_box.update(dt);
            if (!m_demo.empty() && time().frameCount() % 60 == 59) playDemo();
            // Commands are the game's
            while (m_runner->step() == mge::DialogueRunner::Step::Command) {
                const mge::DialogueCommand& cmd = m_runner->command();
                if (cmd.name == "give_gold" && !cmd.args.empty())
                    m_runner->set("gold", m_runner->get("gold").asNumber() + std::atof(cmd.args[0].c_str()));
                if (cmd.name == "mood" && !cmd.args.empty()) m_mood = cmd.args[0];
                mge::runQuestCommand(m_quests, *m_runner); // <<quest …>>
                m_runner->advance();
            }
        }

        void onRender() override {
            const mge::GpuFrame* frame = m_gpu->frame();
            if (!frame) return;
            const glm::vec2 screen{float(frame->width), float(frame->height)};
            {
                mge::ColorTarget clear;
                clear.texture = frame->swapchain;
                clear.clearColor = {0.16f, 0.14f, 0.2f, 1.0f};
                mge::RenderPass pass = frame->cmd->beginRenderPass(clear);
            }
            m_ui.begin(screen, mge::ui::uiInputFrom(m_platform->input()));
            m_ui.beginPanel("hud", mge::ui::Rect{{16, 16}, {360, 0}});
            m_ui.label(m_strings.tr("hud_language"));
            m_ui.label(m_strings.tr("hud_gold", {{"gold", m_runner->get("gold").toString()}}));
            mge::ui::TextOptions muted;
            muted.muted = true;
            m_ui.label("F6 / F9: save / load", muted);
            m_ui.endPanel();
            m_ui.beginPanel("quests", mge::ui::Rect{{screen.x - 436, 16}, {420, 0}});
            for (const mge::QuestProgress& quest : m_quests.quests()) {
                m_ui.label(m_strings.tr("quest_" + quest.name));
                for (const mge::ObjectiveProgress& objective : quest.objectives) {
                    if (objective.state == mge::QuestState::Inactive ||
                        objective.state == mge::QuestState::Skipped)
                        continue;
                    const char* mark = objective.state == mge::QuestState::Done     ? "[x] "
                                       : objective.state == mge::QuestState::Failed ? "[-] "
                                                                                    : "[ ] ";
                    m_ui.label(mark + m_strings.tr("quest_" + quest.name + "_" + objective.name),
                               objective.state == mge::QuestState::Active ? mge::ui::TextOptions{} : muted);
                }
            }
            m_ui.endPanel();
            if (!m_box.draw(m_ui, *m_runner)) {
                mge::ui::TextOptions centre;
                centre.align = mge::ui::Align::Center;
                m_ui.beginPanel("end", mge::ui::Anchor::Bottom, {580, 0}, mge::ui::Axis::Column, {0, -24});
                m_ui.label(m_strings.tr("hud_end"), centre);
                m_ui.endPanel();
            }
            m_ui.end();

            m_ui2d->begin(frame->width, frame->height, 1);
            // The gate and the guard (colour = mood)
            const glm::vec2 ground{0.0f, screen.y * 0.62f};
            m_ui2d->rect(ground, {screen.x, screen.y - ground.y}, {0.2f, 0.26f, 0.18f, 1.0f});
            m_ui2d->rect({screen.x * 0.5f - 160.0f, ground.y - 260.0f}, {320.0f, 260.0f},
                         {0.35f, 0.33f, 0.36f, 1.0f});
            m_ui2d->rect({screen.x * 0.5f - 60.0f, ground.y - 170.0f}, {120.0f, 170.0f},
                         {0.12f, 0.1f, 0.1f, 1.0f});
            const glm::vec4 guard = m_mood == "happy"   ? glm::vec4(0.4f, 0.8f, 0.45f, 1.0f)
                                    : m_mood == "angry" ? glm::vec4(0.9f, 0.3f, 0.25f, 1.0f)
                                                        : glm::vec4(0.7f, 0.7f, 0.75f, 1.0f);
            m_ui2d->rect({screen.x * 0.5f + 90.0f, ground.y - 110.0f}, {40.0f, 110.0f}, guard);
            m_ui2d->rect({screen.x * 0.5f - 200.0f, ground.y - 90.0f}, {36.0f, 90.0f},
                         {0.35f, 0.6f, 0.9f, 1.0f});
            mge::drawUi(*m_ui2d, m_ui.drawList(), {{&m_font.font, &m_font}});
            m_ui2d->flush(*frame->cmd, frame->swapchain);
        }

        void onShutdown() override {
            m_ui2d.reset();
            m_font.texture = {};
        }

    private:
        void playDemo() {
            if (!m_runner->running()) {
                restart();
            } else if (m_runner->step() == mge::DialogueRunner::Step::Options) {
                m_runner->choose(static_cast<std::size_t>(m_demo[m_taken++ % m_demo.size()] - '0'));
                m_runner->advance();
            } else {
                m_runner->advance();
            }
        }

        void restart() {
            // The story is over: from the start again
            if (m_quests.state("brother") != mge::QuestState::Active) m_quests.reset("brother");
            m_runner = std::make_unique<mge::DialogueRunner>(m_file.ready() ? m_file->program : m_program);
            m_runner->setLocalization(&m_strings);
            mge::shareWithDialogue(m_quests, *m_runner); // For the <<if $quest_…>> of the script
            const mge::DialogueProgram& program = m_file.ready() ? m_file->program : m_program;
            if (!m_runner->start("Gate") && !program.nodeNames().empty())
                m_runner->start(program.nodeNames().front()); // A DIALOGUE_FILE without a Gate node
            m_runner->advance();
            m_mood.clear();
        }

        static mge::ApplicationConfig makeConfig() {
            mge::ApplicationConfig config;
            config.title = "miniGameEngine - Dialogue";
            config.width = 1280;
            config.height = 720;
            return config;
        }

        mge::PlatformModule* m_platform = nullptr;
        mge::GpuModule* m_gpu = nullptr;
        std::unique_ptr<mge::Renderer2D> m_ui2d;
        mge::GpuFont m_font; // DIALOGUE_FONT; else empty
        mge::ui::Context m_ui;
        mge::ui::DialogueBox m_box;
        mge::DialogueProgram m_program;
        mge::Handle<mge::DialogueAsset> m_file; // DIALOGUE_FILE
        std::uint32_t m_seen = 0;
        mge::Localization m_strings;
        std::unique_ptr<mge::DialogueRunner> m_runner;
        mge::QuestLog m_quests;
        std::string m_demo; // DIALOGUE_DEMO
        std::size_t m_taken = 0;
        mge::json::Value m_saved;
        std::string m_mood;
    };

} // namespace

mge::Application* mge::createApplication() {
    return new DialogueApp();
}
