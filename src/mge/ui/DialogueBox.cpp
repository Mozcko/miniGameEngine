#include <mge/ui/DialogueBox.h>

#include <cmath>

namespace mge::ui {

    namespace {
        // First `count` UTF-8 characters of text
        std::string prefix(const std::string& text, std::size_t count, std::size_t& total) {
            std::size_t i = 0, n = 0, cut = text.size();
            while (i < text.size()) {
                if (n == count) cut = i;
                nextCodepoint(text, i);
                ++n;
            }
            total = n;
            return count >= n ? text : text.substr(0, cut);
        }
    } // namespace

    bool DialogueBox::draw(Context& ui, DialogueRunner& runner) {
        if (!runner.running()) return false;
        if (runner.step() == DialogueRunner::Step::End || runner.step() == DialogueRunner::Step::Command)
            return true;
        ui.beginPanel("dialogue", Anchor::Bottom, {width, 0.0f}, Axis::Column, {0.0f, -16.0f});
        if (runner.step() == DialogueRunner::Step::Line) {
            const DialogueLine& line = runner.line();
            const std::string key = runner.currentNode() + "|" + line.speaker + "|" + line.text;
            if (key != m_lineKey) {
                m_lineKey = key;
                m_time = 0.0f;
            }
            std::size_t total = 0;
            const auto shown = charactersPerSecond > 0.0f
                                   ? static_cast<std::size_t>(m_time * charactersPerSecond)
                                   : std::string::npos;
            const std::string visibleText = prefix(line.text, shown, total);
            m_complete = shown >= total;
            if (!line.speaker.empty()) {
                TextOptions name;
                name.color = speakerColor;
                ui.label(line.speaker, name);
            }
            TextOptions wrap;
            wrap.wrap = true;
            ui.label(visibleText.empty() ? " " : visibleText, wrap);
            TextOptions hint;
            hint.align = Align::Right;
            hint.muted = true;
            ui.label(m_complete ? "v" : " ", hint);
            const bool clicked = ui.input().mouseReleased && ui.lastRect().contains(ui.input().mouse);
            if (ui.input().confirm || clicked) {
                if (!m_complete) {
                    skipTypewriter();
                } else {
                    m_lineKey.clear();
                    runner.advance();
                }
            }
        } else if (runner.step() == DialogueRunner::Step::Options) {
            const std::vector<DialogueOption>& options = runner.options();
            for (std::size_t i = 0; i < options.size(); ++i) {
                if (!options[i].available) {
                    TextOptions muted;
                    muted.muted = true;
                    ui.label("  " + options[i].text, muted);
                    continue;
                }
                if (ui.button(options[i].text + "##option" + std::to_string(i))) {
                    runner.choose(i);
                    runner.advance();
                    m_lineKey.clear();
                    break;
                }
            }
            // Focus the first option so the gamepad can pick right away
            if (ui.focused() == 0) {
                for (std::size_t i = 0; i < options.size(); ++i)
                    if (options[i].available) {
                        ui.setFocus(ui.idOf(options[i].text + "##option" +
                                            std::to_string(i))); // In the panel's scope
                        break;
                    }
            }
        }
        ui.endPanel();
        return runner.running();
    }

} // namespace mge::ui
