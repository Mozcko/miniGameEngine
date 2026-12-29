#include <mge/ui/Subtitles.h>

#include <mge/core/Log.h>
#include <mge/core/Assets.h>
#include <mge/ui/DialogueBox.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <utility>

namespace mge::ui {

    namespace {
        // White, yellow, cyan, green: what television uses. Also different in brightness, or for the
        // colour-blind
        constexpr std::array<glm::vec4, 6> kSpeakerColors{{{1.0f, 0.90f, 0.30f, 1.0f},
                                                           {0.35f, 0.80f, 1.0f, 1.0f},
                                                           {0.60f, 0.95f, 0.55f, 1.0f},
                                                           {1.0f, 0.65f, 0.35f, 1.0f},
                                                           {0.95f, 0.72f, 0.95f, 1.0f},
                                                           {0.80f, 0.85f, 0.95f, 1.0f}}};

        // A visible character and the span that it is of
        struct Letter {
            std::string_view bytes;
            std::size_t span = 0;
        };

        std::string toHex(const glm::vec4& color) {
            const glm::ivec4 c(glm::round(glm::clamp(color, 0.0f, 1.0f) * 255.0f));
            char text[48]; // Room for four whole ints, as the compiler counts them
            std::snprintf(text, sizeof(text), "{#%02x%02x%02x%02x}", c.r, c.g, c.b, c.a);
            return text;
        }

        bool isSpace(const Letter& letter) {
            return letter.bytes == " " || letter.bytes == "\n";
        }
        bool endsSentence(const Letter& letter) {
            return letter.bytes == "." || letter.bytes == "!" || letter.bytes == "?" || letter.bytes == "…";
        }

        std::string toMarkup(const std::vector<RichSpan>& spans, const std::vector<Letter>& letters,
                             std::size_t first, std::size_t last) {
            std::string text;
            bool colored = false;
            bool bold = false;
            const auto close = [&] {
                if (bold) text += "{/b}";
                if (colored) text += "{/}";
                bold = colored = false;
            };
            for (std::size_t i = first; i < last; ++i) {
                const RichSpan& span = spans[letters[i].span];
                if (i == first || letters[i].span != letters[i - 1].span) {
                    close();
                    colored = span.color.a > 0.0f;
                    bold = span.bold;
                    if (colored) text += toHex(span.color);
                    if (bold) text += "{b}";
                }
                if (letters[i].bytes == "{") text += "{";
                text += letters[i].bytes;
            }
            close();
            return text;
        }

        // Where the text from `first` on stops fitting in that many lines: a space, or letters.size()
        std::size_t fitting(const std::vector<Letter>& letters, std::size_t first, std::size_t perLine,
                            std::size_t lines, std::size_t indent) {
            std::size_t used = indent; // In this line
            std::size_t end = first;   // Of the last word that fits
            for (std::size_t at = first; at < letters.size();) {
                std::size_t word = at;
                while (word < letters.size() && !isSpace(letters[word])) ++word;
                const std::size_t length = word - at;
                const std::size_t gap = used > 0 && at > first ? 1 : 0;
                if (used + gap + length > perLine && used > 0) {
                    if (--lines == 0) return end;
                    used = length;
                } else {
                    used += gap + length;
                }
                end = word;
                if (word < letters.size() && letters[word].bytes == "\n") {
                    if (--lines == 0) return end;
                    used = 0;
                }
                at = word + 1;
            }
            return letters.size();
        }

        std::vector<std::string> split(std::string_view text, int charactersPerLine, int lines,
                                       std::size_t indent) {
            // Without the pauses of the typewriter
            const std::string markup = typewriterReveal(text, 0.0f, 0.0f).text;
            const std::vector<RichSpan> spans = parseRichText(markup);
            std::vector<Letter> letters;
            for (std::size_t s = 0; s < spans.size(); ++s) {
                const std::string_view span = spans[s].text;
                for (std::size_t i = 0; i < span.size();) {
                    const std::size_t start = i;
                    nextCodepoint(span, i);
                    letters.push_back({span.substr(start, i - start), s});
                }
            }
            const std::size_t perLine = std::size_t(std::max(charactersPerLine, 1));
            const std::size_t count = std::size_t(std::max(lines, 1));
            std::vector<std::string> parts;
            for (std::size_t first = 0; first < letters.size();) {
                if (isSpace(letters[first])) {
                    ++first;
                    continue;
                }
                std::size_t end = fitting(letters, first, perLine, count, std::min(indent, perLine - 1));
                if (end <= first) end = letters.size(); // Can't happen: a word always goes in
                if (end < letters.size()) {
                    // Not in the middle of a sentence, if the part doesn't get too short
                    for (std::size_t i = end; i > first + (end - first) / 2; --i)
                        if (endsSentence(letters[i - 1]) && isSpace(letters[i])) {
                            end = i;
                            break;
                        }
                }
                parts.push_back(toMarkup(spans, letters, first, end));
                first = end;
            }
            return parts;
        }

        std::size_t letterCount(std::string_view markup) {
            std::size_t count = 0;
            for (const RichSpan& span : parseRichText(markup))
                for (std::size_t i = 0; i < span.text.size(); ++count) nextCodepoint(span.text, i);
            return count;
        }

        std::string_view trim(std::string_view text) {
            const std::size_t first = text.find_first_not_of(" \t\r\n");
            if (first == std::string_view::npos) return {};
            return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
        }

        // 01:02:03,456 or 02:03.456
        std::optional<float> parseTime(std::string_view text) {
            text = trim(text);
            text = text.substr(0, text.find_first_of(" \t")); // What follows are the settings of .vtt
            double seconds = 0.0;
            double fraction = 0.0; // Of the next digit, after the point
            double field = 0.0;
            int fields = 1;
            if (text.empty()) return std::nullopt;
            for (const char c : text) {
                if (c >= '0' && c <= '9') {
                    if (fraction > 0.0) {
                        seconds += double(c - '0') * fraction;
                        fraction *= 0.1;
                    } else {
                        field = field * 10.0 + double(c - '0');
                    }
                } else if (c == ':' && fraction == 0.0) {
                    seconds = (seconds + field) * 60.0;
                    field = 0.0;
                    ++fields;
                } else if ((c == ',' || c == '.') && fraction == 0.0) {
                    fraction = 0.1;
                } else {
                    return std::nullopt;
                }
            }
            if (fields < 2 || fields > 3) return std::nullopt;
            return float(seconds + field);
        }

        // <b> stays, <v Name> is the speaker, other tags go; braces are no tags in these files
        std::string fromTags(std::string_view text, std::string& speaker) {
            std::string out;
            for (std::size_t i = 0; i < text.size();) {
                if (text[i] == '<') {
                    const std::size_t close = text.find('>', i);
                    if (close != std::string_view::npos) {
                        const std::string_view tag = text.substr(i + 1, close - i - 1);
                        if (tag == "b") out += "{b}";
                        if (tag == "/b") out += "{/b}";
                        const std::size_t space = tag.find(' ');
                        if (space != std::string_view::npos &&
                            (tag[0] == 'v' && (space == 1 || tag[1] == '.')))
                            speaker = std::string(trim(tag.substr(space)));
                        i = close + 1;
                        continue;
                    }
                }
                if (text.substr(i, 2) == "{\\") { // {\an8}: where to put it, in some .srt files
                    const std::size_t close = text.find('}', i);
                    if (close != std::string_view::npos) {
                        i = close + 1;
                        continue;
                    }
                }
                bool entity = false;
                constexpr std::array<std::pair<std::string_view, std::string_view>, 4> kEntities{
                    {{"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&nbsp;", " "}}};
                for (const auto& [name, value] : kEntities) {
                    if (text.substr(i, name.size()) != name) continue;
                    out += value;
                    i += name.size();
                    entity = true;
                    break;
                }
                if (entity) continue;
                if (text[i] == '{') out += '{';
                out += text[i++];
            }
            return out;
        }

        // "ASH: Come in."
        void takeName(std::string& text, std::string& speaker) {
            const std::size_t colon = text.find(':');
            if (colon == std::string::npos || colon == 0 || colon > 30 || colon + 1 >= text.size()) return;
            if (text[colon + 1] != ' ' && text[colon + 1] != '\n') return;
            bool letter = false;
            for (std::size_t i = 0; i < colon; ++i) {
                const unsigned char c = static_cast<unsigned char>(text[i]);
                if (std::islower(c) || c == '{' || c == '\n') return;
                letter = letter || std::isupper(c);
            }
            if (!letter) return;
            speaker = text.substr(0, colon);
            text = std::string(trim(std::string_view(text).substr(colon + 1)));
        }
    } // namespace

    std::vector<std::string> splitSubtitle(std::string_view text, int charactersPerLine, int lines) {
        return split(text, charactersPerLine, lines, 0);
    }

    // --- Files ---

    std::optional<SubtitleTrack> SubtitleTrack::parse(std::string_view text, std::string* error) {
        const auto fail = [&](int line, const char* why) -> std::optional<SubtitleTrack> {
            if (error) *error = "line " + std::to_string(line) + ": " + why;
            return std::nullopt;
        };
        SubtitleTrack track;
        int number = 0;
        std::optional<SubtitleCue> cue;
        const auto finish = [&] {
            if (!cue) return;
            std::string body = fromTags(trim(cue->text), cue->speaker);
            if (cue->speaker.empty()) takeName(body, cue->speaker);
            if (body.size() > 2 && ((body.front() == '[' && body.back() == ']') ||
                                    (body.front() == '(' && body.back() == ')'))) {
                cue->caption = true;
                body = body.substr(1, body.size() - 2);
            }
            cue->text = std::move(body);
            if (!cue->text.empty()) track.cues.push_back(std::move(*cue));
            cue.reset();
        };
        while (!text.empty()) {
            const std::size_t end = text.find('\n');
            std::string_view line = text.substr(0, end);
            text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
            if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
            ++number;
            const std::size_t arrow = line.find("-->");
            if (trim(line).empty()) {
                finish();
            } else if (arrow != std::string_view::npos && !cue) {
                const std::optional<float> from = parseTime(line.substr(0, arrow));
                const std::optional<float> to = parseTime(line.substr(arrow + 3));
                if (!from || !to) return fail(number, "a time isn't like 00:01:02,500");
                if (*to < *from) return fail(number, "it ends before it starts");
                cue.emplace();
                cue->start = *from;
                cue->end = *to;
            } else if (cue) {
                if (!cue->text.empty()) cue->text += '\n';
                cue->text += line;
            } // Numbers, the header and the notes
        }
        finish();
        if (track.cues.empty())
            return fail(number, "no subtitles, they start with a line like 00:00:01,000 --> 00:00:02,500");
        std::stable_sort(track.cues.begin(), track.cues.end(),
                         [](const SubtitleCue& a, const SubtitleCue& b) { return a.start < b.start; });
        return track;
    }

    std::optional<SubtitleTrack> SubtitleTrack::load(const std::string& path) {
        const std::optional<std::vector<std::uint8_t>> bytes = readAssetFile(path);
        if (!bytes) {
            MGE_LOG_ERROR("Ui", "Could not open the subtitles ", path);
            return std::nullopt;
        }
        std::string error;
        std::optional<SubtitleTrack> track =
            parse({reinterpret_cast<const char*>(bytes->data()), bytes->size()}, &error);
        if (!track) MGE_LOG_ERROR("Ui", "Subtitles ", path, ": ", error);
        return track;
    }

    // --- Lines ---

    void Subtitles::say(std::string_view speaker, std::string_view text, const SubtitleTiming& timing) {
        add(speaker, text, false, timing);
    }

    void Subtitles::caption(std::string_view sound, const SubtitleTiming& timing) {
        add({}, sound, true, timing);
    }

    void Subtitles::add(std::string_view speaker, std::string_view text, bool caption,
                        const SubtitleTiming& timing) {
        const std::string name(speaker);
        if (!name.empty() && std::find(m_speakers.begin(), m_speakers.end(), name) == m_speakers.end())
            m_speakers.push_back(name);
        // The name is in the first line, too
        const std::size_t indent = settings.speakerNames && !name.empty() ? letterCount(name) + 2 : 0;
        const std::vector<std::string> parts =
            split(text, settings.charactersPerLine, settings.lines, caption ? 2 : indent);
        if (parts.empty()) return;
        std::size_t letters = 0;
        for (const std::string& part : parts) letters += letterCount(part);

        ++m_lines;
        float start = m_time + std::max(timing.delay, 0.0f);
        const float lineStart = start;
        for (std::size_t i = 0; i < parts.size(); ++i) {
            const float share = float(letterCount(parts[i]));
            const float seconds =
                timing.seconds > 0.0f
                    ? timing.seconds * share / float(std::max<std::size_t>(letters, 1))
                    : std::clamp(share / std::max(settings.charactersPerSecond, 1.0f), settings.minSeconds,
                                 std::max(settings.minSeconds, settings.maxSeconds));
            Queued queued;
            queued.cue = {name, parts[i], caption, start, start + seconds};
            queued.line = m_lines;
            queued.lineStart = lineStart;
            if (i + 1 == parts.size()) queued.whileTrue = timing.whileTrue;
            m_queue.push_back(std::move(queued));
            start += seconds;
        }
        interrupt();
    }

    // Who starts to speak doesn't say the line before any more
    void Subtitles::interrupt() {
        std::vector<std::uint64_t> over;
        for (const Queued& now : m_queue) {
            if (now.cue.caption || now.lineStart > m_time) continue;
            for (const Queued& before : m_queue)
                if (!before.cue.caption && before.cue.speaker == now.cue.speaker &&
                    (before.lineStart < now.lineStart ||
                     (before.lineStart == now.lineStart && before.line < now.line)))
                    over.push_back(before.line);
        }
        if (over.empty()) return;
        m_queue.erase(std::remove_if(m_queue.begin(), m_queue.end(),
                                     [&](const Queued& queued) {
                                         return std::find(over.begin(), over.end(), queued.line) !=
                                                over.end();
                                     }),
                      m_queue.end());
    }

    void Subtitles::update(float dt) {
        if (m_queue.empty()) {
            m_time = 0.0f; // It never gets so large that it loses precision
            return;
        }
        m_time += std::max(dt, 0.0f);
        for (Queued& queued : m_queue) {
            queued.held = queued.cue.end <= m_time && queued.whileTrue && queued.whileTrue();
            if (!queued.held && queued.cue.end <= m_time) queued.whileTrue = nullptr;
        }
        m_queue.erase(
            std::remove_if(m_queue.begin(), m_queue.end(),
                           [&](const Queued& queued) { return queued.cue.end <= m_time && !queued.held; }),
            m_queue.end());
        interrupt();
    }

    void Subtitles::follow(const SubtitleTrack* track, float seconds) {
        if (track && track != m_track)
            for (const SubtitleCue& cue : track->cues)
                if (!cue.speaker.empty() &&
                    std::find(m_speakers.begin(), m_speakers.end(), cue.speaker) == m_speakers.end())
                    m_speakers.push_back(cue.speaker);
        m_track = track;
        m_trackTime = seconds;
    }

    void Subtitles::clear() {
        m_queue.clear();
        m_track = nullptr;
    }

    std::vector<const SubtitleCue*> Subtitles::visible() const {
        std::vector<const SubtitleCue*> cues;
        if (m_track)
            for (const SubtitleCue& cue : m_track->cues)
                if (cue.start <= m_trackTime && m_trackTime < cue.end && (settings.captions || !cue.caption))
                    cues.push_back(&cue);
        const std::size_t fromTrack = cues.size();
        for (const Queued& queued : m_queue)
            if (queued.cue.start <= m_time && (m_time < queued.cue.end || queued.held) &&
                (settings.captions || !queued.cue.caption))
                cues.push_back(&queued.cue);
        std::stable_sort(cues.begin() + std::ptrdiff_t(fromTrack), cues.end(),
                         [](const SubtitleCue* a, const SubtitleCue* b) { return a->start < b->start; });
        if (cues.size() > kMaxShown) cues.erase(cues.begin(), cues.end() - std::ptrdiff_t(kMaxShown));
        return cues;
    }

    void Subtitles::setSpeakerColor(const std::string& speaker, const glm::vec4& color) {
        m_colors[speaker] = color;
    }

    glm::vec4 Subtitles::speakerColor(const std::string& speaker) const {
        if (const auto own = m_colors.find(speaker); own != m_colors.end()) return own->second;
        const auto at = std::find(m_speakers.begin(), m_speakers.end(), speaker);
        if (speaker.empty() || at == m_speakers.end()) return glm::vec4(1.0f);
        return kSpeakerColors[std::size_t(at - m_speakers.begin()) % kSpeakerColors.size()];
    }

    void Subtitles::draw(Context& ui, float bottom) const {
        if (!settings.enabled) return;
        const float scale = ui.textScale() * std::max(settings.textScale, 0.1f);
        const float lineHeight = ui.font().lineHeight() * scale;
        const float pad = std::round(lineHeight * 0.35f);
        const Rect safe = ui.safeArea();
        const std::string widest(std::size_t(std::max(settings.charactersPerLine, 1)), 'n');
        const float width = std::min(lineWidth(ui.font(), widest, scale), safe.size.x * 0.94f - 2.0f * pad);
        float y = safe.max().y - bottom * ui.scale();
        const std::vector<const SubtitleCue*> cues = visible();
        for (std::size_t i = cues.size(); i-- > 0;) {
            const SubtitleCue& cue = *cues[i];
            const bool named = settings.speakerNames && !cue.speaker.empty();
            const glm::vec4 color = settings.speakerColors ? speakerColor(cue.speaker) : glm::vec4(1.0f);
            std::vector<RichSpan> spans;
            if (named) spans.push_back({cue.speaker + ": ", color, true});
            if (cue.caption) spans.push_back({"[", glm::vec4(0.0f), false});
            for (RichSpan& span : parseRichText(cue.text)) spans.push_back(std::move(span));
            if (cue.caption) spans.push_back({"]", glm::vec4(0.0f), false});

            glm::vec2 size{0.0f};
            const std::vector<RichRun> runs = layoutRichText(ui.font(), spans, width, scale, &size);
            const glm::vec2 corner = glm::round(glm::vec2(safe.center().x - size.x * 0.5f, y - size.y - pad));
            ui.drawRect({corner - glm::vec2(pad, pad * 0.5f), size + glm::vec2(2.0f * pad, pad)},
                        {0.0f, 0.0f, 0.0f, std::clamp(settings.background, 0.0f, 1.0f)});
            const glm::vec4 base = named || cue.speaker.empty() ? glm::vec4(1.0f) : color;
            for (std::size_t first = 0; first < runs.size();) {
                std::size_t last = first; // Of this line
                float right = 0.0f;
                for (; last < runs.size() && runs[last].pos.y == runs[first].pos.y; ++last)
                    right = std::max(right, runs[last].pos.x + lineWidth(ui.font(), runs[last].text, scale));
                const float centered = std::round((size.x - right) * 0.5f);
                for (; first < last; ++first) {
                    const RichRun& run = runs[first];
                    const glm::vec2 pos = glm::round(corner + run.pos + glm::vec2(centered, 0.0f));
                    const glm::vec4 letters = run.color.a > 0.0f ? run.color : base;
                    ui.drawText(pos, run.text, letters, scale);
                    if (run.bold)
                        ui.drawText(pos + glm::vec2(std::max(1.0f, std::round(scale * 0.5f)), 0.0f), run.text,
                                    letters, scale);
                }
            }
            y = corner.y - pad;
        }
    }

} // namespace mge::ui
