#include <mge/ui/DialogueBox.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>

namespace mge::ui {

    namespace {
        bool isHexColor(std::string_view tag) {
            if (tag.size() != 7 && tag.size() != 9) return false;
            if (tag[0] != '#') return false;
            return std::all_of(tag.begin() + 1, tag.end(),
                               [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; });
        }

        // {p=0.3}: seconds, or a negative value when the tag isn't a pause
        float pauseOf(std::string_view tag) {
            if (tag.size() < 3 || tag[0] != 'p' || tag[1] != '=') return -1.0f;
            const std::string number(tag.substr(2));
            char* end = nullptr;
            const float seconds = std::strtof(number.c_str(), &end);
            if (end == number.c_str() || *end != '\0' || !(seconds >= 0.0f)) return -1.0f;
            return seconds;
        }

        bool isStyleTag(std::string_view tag) {
            return tag == "/" || tag == "b" || tag == "/b" || isHexColor(tag);
        }

        std::size_t utf8Length(unsigned char lead) {
            if (lead < 0x80) return 1;
            if ((lead >> 5) == 0x6) return 2;
            if ((lead >> 4) == 0xE) return 3;
            if ((lead >> 3) == 0x1E) return 4;
            return 1; // Invalid byte: one character
        }
    } // namespace

    TypewriterReveal typewriterReveal(std::string_view markup, float elapsed, float charactersPerSecond,
                                      bool rich) {
        TypewriterReveal out;
        const bool instant = charactersPerSecond <= 0.0f;
        const float perCharacter = instant ? 0.0f : 1.0f / charactersPerSecond;
        float t = 0.0f;   // Time at which the next visible character appears
        bool cut = false; // A character wasn't reached: nothing after it is shown
        auto visible = [&](std::string_view piece) {
            ++out.total;
            t += perCharacter;
            if (!cut && (instant || elapsed + 1e-6f >= t)) {
                out.text.append(piece);
                ++out.shown;
            } else {
                cut = true;
            }
        };
        for (std::size_t i = 0; i < markup.size();) {
            const char c = markup[i];
            if (rich && c == '{') {
                if (i + 1 < markup.size() && markup[i + 1] == '{') {
                    visible(markup.substr(i, 2));
                    i += 2;
                    continue;
                }
                const std::size_t close = markup.find('}', i);
                if (close != std::string_view::npos) {
                    const std::string_view tag = markup.substr(i + 1, close - i - 1);
                    const float pause = pauseOf(tag);
                    if (pause >= 0.0f) {
                        if (!instant) t += pause;
                        i = close + 1;
                        continue;
                    }
                    if (isStyleTag(tag)) {
                        if (!cut) out.text.append(markup.substr(i, close - i + 1));
                        i = close + 1;
                        continue;
                    }
                }
                // Not a tag: a literal brace (richLabel shows it as written)
            }
            const std::size_t length = std::min(utf8Length(static_cast<unsigned char>(c)), markup.size() - i);
            visible(markup.substr(i, length));
            i += length;
        }
        out.duration = t;
        out.complete = out.shown == out.total && (instant || elapsed + 1e-6f >= t);
        return out;
    }

    void DialogueBox::record(TranscriptEntry entry) {
        if (transcriptCapacity == 0) return;
        m_transcript.push_back(std::move(entry));
        while (m_transcript.size() > transcriptCapacity) m_transcript.pop_front();
    }

    std::size_t DialogueBox::timeoutChoice(const std::vector<DialogueOption>& options) const {
        if (onChoiceTimeout) return onChoiceTimeout(options);
        for (const std::string_view wanted : {"timeout", "silence"})
            for (std::size_t i = 0; i < options.size(); ++i)
                if (options[i].available &&
                    std::any_of(options[i].tags.begin(), options[i].tags.end(),
                                [&](std::string_view tag) { return tag.substr(0, tag.find(':')) == wanted; }))
                    return i;
        for (std::size_t i = 0; i < options.size(); ++i)
            if (options[i].available) return i;
        return 0;
    }

    float DialogueBox::secondsFor(const std::vector<DialogueOption>& options) const {
        constexpr std::string_view kTag = "timeout:";
        float seconds = choiceTimeoutSeconds;
        for (const DialogueOption& option : options)
            for (const std::string& tag : option.tags)
                if (tag.compare(0, kTag.size(), kTag) == 0) {
                    const float own = std::strtof(tag.c_str() + kTag.size(), nullptr);
                    if (own > 0.0f && std::isfinite(own)) seconds = own;
                }
        return seconds * std::max(choiceTimeScale, 0.0f);
    }

    void DialogueBox::drawLine(Context& ui, const std::string& speaker, const std::string& markup) {
        const void* texture = portrait && !speaker.empty() ? portrait(speaker) : nullptr;
        if (texture) {
            ui.beginRow();
            ui.image(texture, portraitSize);
            ui.beginColumn();
        }
        if (!speaker.empty()) {
            TextOptions name;
            name.color = speakerColor;
            ui.label(speaker, name);
        }
        TextOptions wrap;
        wrap.wrap = true;
        if (markup.empty())
            ui.label(" ", wrap);
        else if (richText)
            ui.richLabel(markup, wrap);
        else
            ui.label(markup, wrap);
        if (texture) {
            ui.endLayout();
            ui.endLayout();
        }
    }

    bool DialogueBox::draw(Context& ui, DialogueRunner& runner) {
        if (!runner.running()) return false;
        const DialogueRunner::Step step = runner.step();
        if (step == DialogueRunner::Step::End) return true;
        if (step == DialogueRunner::Step::Command) {
            // Keep the last line on screen (complete, no input) while the game runs its commands
            if (m_hasLast) {
                ui.beginPanel("dialogue", Anchor::Bottom, {width, 0.0f}, Axis::Column, {0.0f, -16.0f});
                drawLine(ui, m_lastSpeaker, m_lastText);
                ui.endPanel();
            }
            return true;
        }

        const bool fresh = runner.stepCount() != m_stepKey;
        if (fresh) {
            m_stepKey = runner.stepCount();
            m_time = 0.0f;
        }
        ui.beginPanel("dialogue", Anchor::Bottom, {width, 0.0f}, Axis::Column, {0.0f, -16.0f});
        if (step == DialogueRunner::Step::Line) {
            const DialogueLine& line = runner.line();
            m_choiceRemaining = 0.0f;
            const TypewriterReveal reveal =
                typewriterReveal(line.text, m_time, charactersPerSecond, richText);
            m_complete = reveal.complete;
            if (fresh) {
                const TypewriterReveal whole = typewriterReveal(line.text, 0.0f, 0.0f, richText);
                record({line.speaker, whole.text, line.id, runner.currentNode(), false});
                m_lastSpeaker = line.speaker;
                m_lastText = whole.text;
                m_hasLast = true;
            }
            drawLine(ui, line.speaker, reveal.text);
            TextOptions hint;
            hint.align = Align::Right;
            hint.muted = true;
            ui.label(m_complete ? "v" : " ", hint);
            const bool clicked = ui.input().mouseReleased && ui.lastRect().contains(ui.input().mouse);
            if (ui.input().confirm || clicked) {
                if (!m_complete) {
                    skipTypewriter();
                } else {
                    runner.advance();
                }
            }
        } else if (step == DialogueRunner::Step::Options) {
            const std::vector<DialogueOption>& options = runner.options();
            auto choose = [&](std::size_t i) {
                record({"", options[i].text, options[i].id, runner.currentNode(), true});
                runner.choose(i);
                runner.advance();
            };
            // The last line stays above the options (the question being answered)
            if (keepLineWithOptions && m_hasLast) {
                TextOptions muted;
                muted.muted = true;
                muted.wrap = true;
                if (richText)
                    ui.richLabel(m_lastText, muted);
                else
                    ui.label(m_lastText, muted);
            }
            bool chosen = false;
            if (const float limit = secondsFor(options); limit > 0.0f) {
                m_choiceRemaining = std::max(0.0f, limit - m_time);
                ui.progressBar(m_choiceRemaining / limit);
                if (m_choiceRemaining <= 0.0f) {
                    const std::size_t i = timeoutChoice(options);
                    if (i < options.size()) {
                        choose(i);
                        chosen = true;
                    }
                }
            }
            for (std::size_t i = 0; i < options.size() && !chosen; ++i) {
                if (!options[i].available) {
                    TextOptions muted;
                    muted.muted = true;
                    ui.label("  " + options[i].text, muted);
                    continue;
                }
                if (ui.button(options[i].text + "##option" + std::to_string(i))) {
                    choose(i);
                    chosen = true;
                }
            }
            if (chosen) {
                m_choiceRemaining = 0.0f;
            } else if (ui.focused() == 0) {
                // Focus the first option so the gamepad can pick right away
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
