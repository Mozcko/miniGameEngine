#pragma once

#include <mge/narrative/ChoiceLog.h>
#include <mge/ui/Ui.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

// The choices on the screen (#549): "Ana will remember that." in a corner, and at the end of the chapter what
// was chosen, with what the other players did. Only this header needs mge_ui: link it (`MODULES … ui
// narrative`).
//
//   narrative::ChoiceUi m_choiceUi;
//   m_choiceUi.update(dt, m_choices);                                    // Takes the notices of the log
//   m_choiceUi.draw(m_ui);                                               // Between begin and end
//   if (m_choiceUi.drawSummary(m_ui, "The last train", summary)) next(); // Its button
namespace mge::narrative {

    struct ChoiceUi {
        float seconds = 4.0f; // That a notice stays
        float slide = 0.35f;  // To come and to go
        std::size_t most = 3; // Notices at once; the others wait
        ui::Anchor corner = ui::Anchor::TopLeft;
        glm::vec2 margin{24.0f, 24.0f}; // Pixels before the scale of the UI, as the ones below
        float summaryWidth = 620.0f;
        std::size_t choicesShown = 4;               // The rest is reached by scrolling
        const Localization* localization = nullptr; // For texts that are keys

        // Notices of the log, and time
        void update(float dt, ChoiceLog& log) {
            for (ChoiceNotice& notice : log.takeNotices()) m_shown.push_back({std::move(notice)});
            for (std::size_t i = 0; i < std::min(most, m_shown.size()); ++i) m_shown[i].age += dt;
            m_shown.erase(std::remove_if(m_shown.begin(), m_shown.end(),
                                         [&](const Shown& one) { return one.age >= seconds; }),
                          m_shown.end());
        }
        bool showing() const { return !m_shown.empty(); }
        void clear() { m_shown.clear(); }

        void draw(ui::Context& ui) const {
            const float scale = ui.scale(), pad = 10.0f * scale, stripe = 4.0f * scale;
            const float tall = ui.lineHeight() + 2.0f * pad;
            const int column = static_cast<int>(corner) % 3, line = static_cast<int>(corner) / 3;
            const bool right = column == 2;
            // Away from its side of the screen; those in the middle don't move
            const glm::vec2 inwards(1 - column, line == 2 ? -1.0f : line == 0 ? 1.0f : 0.0f);
            const float down = line == 2 ? -1.0f : 1.0f;
            float row = 0.0f;
            for (std::size_t i = 0; i < std::min(most, m_shown.size()); ++i) {
                const Shown& one = m_shown[i];
                const std::string text = noticeText(one.notice, localization);
                const float edge = std::max(slide, 1.0e-3f);
                const float in = std::clamp(std::min(one.age, seconds - one.age) / edge, 0.0f, 1.0f);
                const float seen = in * in * (3.0f - 2.0f * in);
                const float wide = ui::lineWidth(ui.font(), text, ui.textScale()) + 2.0f * pad + stripe;
                ui::Rect box = ui.anchored(corner, {wide, tall});
                box.pos += margin * scale * inwards;
                box.pos.x -= inwards.x * 30.0f * scale * (1.0f - seen);
                box.pos.y += down * row;
                glm::vec4 plate = ui.style().panel, accent = ui.style().accent, ink = ui.style().text;
                plate.a *= seen;
                accent.a *= seen;
                ink.a *= seen;
                ui.drawRect(box, plate);
                ui.drawRect({{right ? box.max().x - stripe : box.pos.x, box.pos.y}, {stripe, tall}}, accent);
                ui.drawText(glm::round(box.pos + glm::vec2(pad + (right ? 0.0f : stripe), pad)), text, ink);
                row += (tall + 6.0f * scale) * seen; // The ones below come up as this one goes
            }
        }

        // The end of a chapter. true: its button was pressed. The bars are the shares of the players, if
        // known
        bool drawSummary(ui::Context& ui, std::string_view title, const std::vector<ChoiceSummary>& choices,
                         std::string_view button = "Continue") const {
            ui.beginPanel("##chapter", ui::Anchor::Center, {summaryWidth, 0.0f});
            ui::TextOptions center;
            center.align = ui::Align::Center;
            center.wrap = true;
            ui.label(title, center);
            const bool scroll = choices.size() > choicesShown;
            if (scroll) ui.beginScroll("##choices", 0.6f * ui.safeArea().size.y / ui.scale());
            for (const ChoiceSummary& choice : choices) {
                ui.spacer(8.0f);
                ui::TextOptions question;
                question.wrap = true;
                ui.label(text(choice.text), question);
                for (const ChoiceSummary::Option& option : choice.options)
                    // Without numbers there's nothing to compare: only the answer
                    if (option.chosen || option.share) drawOption(ui, option);
                if (!choice.made) {
                    ui::TextOptions muted;
                    muted.muted = true;
                    const bool known = localization && localization->has("choice.none");
                    ui.label(known ? localization->tr("choice.none") : "You didn't choose.", muted);
                }
            }
            if (scroll) ui.endScroll();
            ui.spacer(8.0f);
            const bool pressed = ui.button(button);
            ui.endPanel();
            return pressed;
        }

    private:
        struct Shown {
            ChoiceNotice notice{};
            float age = 0.0f;
        };

        const std::string& text(const std::string& key) const {
            return localization && localization->has(key) ? localization->tr(key) : key;
        }

        void drawOption(ui::Context& ui, const ChoiceSummary::Option& option) const {
            const float scale = ui.scale(), pad = 6.0f * scale;
            const ui::Rect bar = ui.allocate({0.0f, ui.lineHeight() + 2.0f * pad});
            const float mark = 0.5f * ui.lineHeight(); // Not only a colour says which one it was
            ui.drawRect(bar, ui.style().frame);
            glm::vec4 fill = option.chosen ? ui.style().accent : ui.style().textMuted;
            fill.a *= option.chosen ? 0.75f : 0.3f;
            const float share = std::clamp(option.share.value_or(option.chosen ? 1.0f : 0.0f), 0.0f, 1.0f);
            ui.drawRect({bar.pos, {bar.size.x * share, bar.size.y}}, fill);
            glm::vec4 ink = ui.style().text;
            if (!option.chosen) ink.a *= 0.75f;
            const float y = bar.pos.y + pad;
            if (option.chosen)
                ui.drawTriangle({{bar.pos.x + pad, y + 0.25f * ui.lineHeight()}, {mark, mark}}, {1.0f, 0.0f},
                                ink);
            std::string percent;
            if (option.share) percent = std::to_string(int(std::lround(100.0f * share))) + "%";
            const float number = ui::lineWidth(ui.font(), percent, ui.textScale());
            const float from = bar.pos.x + mark + 2.0f * pad;
            const float room = bar.max().x - number - 2.0f * pad - from;
            ui.drawText(glm::round(glm::vec2(from, y)),
                        ui::truncateText(ui.font(), text(option.text), room, ui.textScale()), ink);
            ui.drawText(glm::round(glm::vec2(bar.max().x - number - pad, y)), percent, ink);
        }

        std::vector<Shown> m_shown;
    };

} // namespace mge::narrative
