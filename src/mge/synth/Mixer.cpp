#include <mge/synth/Mixer.h>

#include <algorithm>
#include <cmath>

namespace mge {

    namespace {
        constexpr double kTwoPi = 6.283185307179586;
        constexpr float kFadeSeconds = 0.005f; // Tone fade-in/fade-out ramp (no clicks)
        constexpr float kSqrt2 = 1.41421356f;
    }

    void panGains(float pan, float& left, float& right) {
        const float angle = (std::clamp(pan, -1.0f, 1.0f) + 1.0f) * 0.25f * 3.14159265f; // 0..pi/2
        left = std::cos(angle);
        right = std::sin(angle);
    }

    float softClip(float x) {
        constexpr float kKnee = 0.8f;
        const float magnitude = std::abs(x);
        if (magnitude <= kKnee) return x;
        const float curved = kKnee + (1.0f - kKnee) * std::tanh((magnitude - kKnee) / (1.0f - kKnee));
        return x < 0.0f ? -curved : curved;
    }

    Mixer::Mixer(int sampleRate)
        : m_sampleRate(sampleRate > 0 ? sampleRate : kDefaultSampleRate),
          m_samples(std::make_unique<Sample[]>(kMaxSamples)),
          m_songs(std::make_unique<CompiledSong[]>(kMaxSongs)),
          m_voices(std::make_unique<std::array<Voice, kMaxVoices>>()),
          m_delay(kMaxDelaySeconds, m_sampleRate) {
        for (auto& volume : m_busVolume) volume.store(1.0f, std::memory_order_relaxed);
    }

    Mixer::~Mixer() = default;

    SampleId Mixer::addSample(Sample sample) {
        const std::size_t index = m_sampleCount.load(std::memory_order_relaxed);
        if (sample.empty() || sample.channels < 1 || sample.channels > 2 || index >= kMaxSamples)
            return kInvalidSample;
        m_samples[index] = std::move(sample);
        m_sampleCount.store(index + 1, std::memory_order_release); // Publish sample before its id
        return static_cast<SampleId>(index);
    }

    const Sample* Mixer::sample(SampleId id) const {
        return id < m_sampleCount.load(std::memory_order_acquire) ? &m_samples[id] : nullptr;
    }

    bool Mixer::enqueue(const Command& command) {
        if (m_commands.push(command)) return true;
        m_dropped.fetch_add(1, std::memory_order_relaxed);
        return false;
    }

    bool Mixer::playTone(const ToneDesc& tone) {
        Command command;
        command.type = CommandType::PlayTone;
        command.tone = tone;
        return enqueue(command);
    }

    bool Mixer::playSample(SampleId id, float gain, float pan, AudioBus bus) {
        if (!sample(id)) return false;
        Command command;
        command.type = CommandType::PlaySample;
        command.sample = id;
        command.gain = gain;
        command.pan = pan;
        command.bus = bus;
        return enqueue(command);
    }

    VoiceHandle Mixer::playNote(const Instrument& instrument, float frequency, float velocity, float duration,
                                AudioBus bus) {
        if (frequency <= 0.0f) return {};
        Command command;
        command.type = CommandType::PlayNote;
        command.instrument = instrument;
        command.frequency = frequency;
        command.gain = std::clamp(velocity, 0.0f, 1.0f);
        command.duration = duration;
        command.bus = bus;
        command.noteId = m_nextNoteId++;
        if (m_nextNoteId == 0) m_nextNoteId = 1;
        return enqueue(command) ? VoiceHandle{command.noteId} : VoiceHandle{};
    }

    bool Mixer::releaseNote(VoiceHandle note) {
        if (!note) return false;
        Command command;
        command.type = CommandType::Release;
        command.noteId = note.id;
        return enqueue(command);
    }

    bool Mixer::stopNote(VoiceHandle note) {
        if (!note) return false;
        Command command;
        command.type = CommandType::Stop;
        command.noteId = note.id;
        return enqueue(command);
    }

    VoiceHandle Mixer::playSampleVoice(SampleId id, const SampleVoiceDesc& desc) {
        if (!sample(id)) return {};
        Command command;
        command.type = CommandType::PlaySample;
        command.sample = id;
        command.gain = desc.gain;
        command.pan = desc.pan;
        command.bus = desc.bus;
        command.loop = desc.loop;
        command.startFrame = desc.startFrame;
        command.priority = desc.priority;
        command.lowpassHz = desc.lowpassHz;
        command.noteId = m_nextNoteId++;
        if (m_nextNoteId == 0) m_nextNoteId = 1;
        if (!enqueue(command)) return {};
        return VoiceHandle{command.noteId};
    }

    bool Mixer::setVoiceParams(VoiceHandle voice, float gain, float pan, float lowpassHz) {
        if (!voice) return false;
        Command command;
        command.type = CommandType::SetVoice;
        command.noteId = voice.id;
        command.gain = gain;
        command.pan = pan;
        command.lowpassHz = lowpassHz;
        return enqueue(command);
    }

    bool Mixer::stopAll() {
        return enqueue(Command{});
    }

    bool Mixer::setDelay(const DelaySettings& settings) {
        Command command;
        command.type = CommandType::SetDelay;
        command.delay = settings;
        return enqueue(command);
    }

    void Mixer::setMasterVolume(float volume) {
        m_masterVolume.store(std::clamp(volume, 0.0f, 1.0f), std::memory_order_relaxed);
    }

    void Mixer::setBusVolume(AudioBus bus, float volume) {
        m_busVolume[std::size_t(bus)].store(std::clamp(volume, 0.0f, 1.0f), std::memory_order_relaxed);
    }

    MixerStats Mixer::stats() const {
        MixerStats stats;
        stats.activeVoices = m_activeVoices.load(std::memory_order_relaxed);
        stats.droppedCommands = m_dropped.load(std::memory_order_relaxed);
        stats.stolenVoices = m_stolen.load(std::memory_order_relaxed);
        stats.droppedVoices = m_droppedVoices.load(std::memory_order_relaxed);
        return stats;
    }

    // A free voice; otherwise, among voices whose priority is not higher: the quietest releasing note, else
    // the lowest priority, then the oldest. nullptr when every voice outranks the new one.
    Mixer::Voice* Mixer::allocateVoice(int priority) {
        Voice* victim = nullptr;
        Voice* quietest = nullptr;
        for (Voice& voice : *m_voices) {
            if (voice.kind == VoiceKind::Free) {
                voice.priority = priority;
                return &voice;
            }
            if (voice.priority > priority) continue;
            if (!victim || voice.priority < victim->priority ||
                (voice.priority == victim->priority && voice.startOrder < victim->startOrder))
                victim = &voice;
            if (voice.kind == VoiceKind::Note && voice.envelope.releasing() &&
                (!quietest || voice.envelope.level() < quietest->envelope.level()))
                quietest = &voice;
        }
        Voice* chosen = quietest ? quietest : victim;
        if (!chosen) return nullptr;
        m_stolen.fetch_add(1, std::memory_order_relaxed);
        chosen->priority = priority;
        return chosen;
    }

    float Mixer::lowpassCoefficient(float hz) const {
        if (!(hz > 0.0f) || hz >= 0.45f * float(m_sampleRate)) return 0.0f;
        return 1.0f - std::exp(-6.2831853f * hz / float(m_sampleRate));
    }

    void Mixer::startVoice(const Instrument& in, float frequency, float velocity, float duration,
                           AudioBus bus, std::uint32_t noteId, int player) {
        Voice* slot = allocateVoice();
        if (!slot) return;
        Voice& voice = *slot;
        voice.kind = VoiceKind::Note;
        voice.bus = bus;
        voice.noteId = noteId;
        voice.player = player;
        voice.frame = 0;
        voice.totalFrames =
            duration > 0.0f ? std::max<std::size_t>(1, std::size_t(duration * float(m_sampleRate))) : 0;
        voice.oscillator.setWaveform(in.wave);
        voice.oscillator.setPulseWidth(in.pulseWidth);
        voice.oscillator.reset(m_nextOrder);
        voice.oscillator.setFrequency(frequency, m_sampleRate);
        voice.envelope.start(in.envelope, m_sampleRate);
        voice.filter.set(in.filter, in.cutoff, in.resonance, m_sampleRate);
        voice.filter.reset();
        voice.baseFrequency = frequency;
        voice.vibratoDepth = in.vibratoDepth;
        voice.vibratoRate = in.vibratoRate;
        voice.pitchSlide = in.pitchSlide;
        voice.delaySend = std::clamp(in.delaySend, 0.0f, 1.0f);
        panGains(in.pan, voice.gainLeft, voice.gainRight);
        const float gain = in.gain * velocity * kSqrt2; // Center = instrument gain
        voice.gainLeft *= gain;
        voice.gainRight *= gain;
        voice.startOrder = m_nextOrder++;
    }

    SongId Mixer::addSong(const Song& song) {
        const std::size_t index = m_songCount.load(std::memory_order_relaxed);
        if (!song.valid() || index >= kMaxSongs) return kInvalidSong;
        CompiledSong& compiled = m_songs[index];
        compiled.events = song.events();
        compiled.instruments = song.instruments();
        compiled.lengthSteps = song.lengthSteps();
        compiled.loopStart = song.loopStart();
        compiled.framesPerStep = double(song.secondsPerStep()) * double(m_sampleRate);
        m_songCount.store(index + 1, std::memory_order_release);
        return static_cast<SongId>(index);
    }

    bool Mixer::playSong(SongId song, float fadeSeconds) {
        if (song >= m_songCount.load(std::memory_order_acquire)) return false;
        Command command;
        command.type = CommandType::PlaySong;
        command.sample = song;
        command.duration = fadeSeconds;
        return enqueue(command);
    }

    StreamId Mixer::addStream(AudioStream* stream) {
        const std::size_t index = m_streamCount.load(std::memory_order_relaxed);
        if (!stream || index >= kMaxStreams) return kInvalidStream;
        m_streams[index] = stream;
        m_streamCount.store(index + 1, std::memory_order_release);
        return static_cast<StreamId>(index);
    }

    bool Mixer::playStream(StreamId stream, float fadeSeconds) {
        if (stream >= m_streamCount.load(std::memory_order_acquire)) return false;
        Command command;
        command.type = CommandType::PlayStream;
        command.sample = stream;
        command.duration = fadeSeconds;
        return enqueue(command);
    }

    bool Mixer::stopMusic(float fadeSeconds) {
        Command command;
        command.type = CommandType::StopMusic;
        command.duration = fadeSeconds;
        return enqueue(command);
    }

    void Mixer::stopPlayer(MusicPlayer& player, float fadeSeconds) {
        if (!player.active) return;
        player.target = 0.0f;
        if (fadeSeconds > 0.0f) {
            player.fadePerFrame = 1.0f / (fadeSeconds * float(m_sampleRate));
            return;
        }
        player.active = false;
        const int index = int(&player - m_players.data());
        for (Voice& voice : *m_voices)
            if (voice.player == index) voice.kind = VoiceKind::Free;
    }

    // Fade out (or cut) the current music; the other player starts from the beginning
    Mixer::MusicPlayer& Mixer::startPlayer(float fade) {
        std::size_t slot = 0;
        for (std::size_t p = 0; p < m_players.size(); p++) {
            if (m_players[p].active && m_players[p].target > 0.0f) {
                stopPlayer(m_players[p], fade);
                slot = 1 - p;
            }
        }
        if (m_players[slot].active) stopPlayer(m_players[slot], 0.0f); // Stale half-finished fade
        MusicPlayer& player = m_players[slot];
        player.song = nullptr;
        player.stream = nullptr;
        player.position = 0.0;
        player.next = 0;
        player.target = 1.0f;
        player.gain = fade > 0.0f ? 0.0f : 1.0f;
        player.fadePerFrame = fade > 0.0f ? 1.0f / (fade * float(m_sampleRate)) : 0.0f;
        player.active = true;
        return player;
    }

    std::size_t Mixer::framesUntilMusicEvent() const {
        double until = 1e18;
        for (const MusicPlayer& player : m_players) {
            if (!player.active || player.target == 0.0f || !player.song)
                continue; // A fading-out player triggers no more notes; streams have no notes
            const CompiledSong& song = *player.song;
            const double nextFrame = player.next < song.events.size()
                                         ? double(song.events[player.next].step) * song.framesPerStep
                                         : double(song.lengthSteps) * song.framesPerStep;
            until = std::min(until, std::ceil(nextFrame - player.position));
        }
        return until <= 0.0 ? 0 : until >= 1e17 ? std::size_t(-1) : std::size_t(until);
    }

    void Mixer::triggerMusic() {
        for (std::size_t p = 0; p < m_players.size(); p++) {
            MusicPlayer& player = m_players[p];
            if (!player.active || player.target == 0.0f || !player.song) continue;
            const CompiledSong& song = *player.song;
            for (int guard = 0; guard < 2; guard++) {
                while (player.next < song.events.size() &&
                       double(song.events[player.next].step) * song.framesPerStep <= player.position + 0.5) {
                    const Song::Event& e = song.events[player.next++];
                    startVoice(song.instruments[std::size_t(e.instrument)], e.frequency, e.velocity,
                               e.seconds, AudioBus::Music, 0, int(p));
                }
                // End of song: wrap back to loop start (and trigger notes due there)
                const double end = double(song.lengthSteps) * song.framesPerStep;
                if (player.position + 0.5 < end) break;
                player.position -= double(song.lengthSteps - song.loopStart) * song.framesPerStep;
                player.next = 0;
                while (player.next < song.events.size() && song.events[player.next].step < song.loopStart)
                    player.next++;
            }
        }
    }

    void Mixer::advanceMusic(std::size_t frames) {
        int step = -1;
        for (std::size_t p = 0; p < m_players.size(); p++) {
            MusicPlayer& player = m_players[p];
            if (!player.active) continue;
            player.position += double(frames);
            if (player.gain != player.target) {
                const float delta = player.fadePerFrame * float(frames);
                player.gain = player.gain < player.target ? std::min(player.target, player.gain + delta)
                                                          : std::max(player.target, player.gain - delta);
            }
            if (player.target == 0.0f && player.gain <= 0.0f) {
                stopPlayer(player, 0.0f);
                continue;
            }
            if (player.stream && player.stream->finished()) {
                stopPlayer(player, 0.0f);
                continue;
            }
            if (player.target > 0.0f && player.song) step = int(player.position / player.song->framesPerStep);
        }
        m_musicStep.store(step, std::memory_order_relaxed);
    }

    void Mixer::applyCommands() {
        Command command;
        while (m_commands.pop(command)) {
            switch (command.type) {
            case CommandType::StopAll:
                for (Voice& voice : *m_voices) voice.kind = VoiceKind::Free;
                for (MusicPlayer& player : m_players) player.active = false;
                break;
            case CommandType::PlaySong: {
                MusicPlayer& player = startPlayer(command.duration);
                player.song = &m_songs[command.sample];
                break;
            }
            case CommandType::PlayStream: {
                // One reader per stream: a player still fading out the same stream is cut
                AudioStream* stream = m_streams[command.sample];
                for (MusicPlayer& other : m_players)
                    if (other.active && other.stream == stream) stopPlayer(other, 0.0f);
                MusicPlayer& player = startPlayer(command.duration);
                player.stream = stream;
                break;
            }
            case CommandType::StopMusic:
                for (MusicPlayer& player : m_players) stopPlayer(player, command.duration);
                break;
            case CommandType::SetDelay: m_delay.setSettings(command.delay); break;
            case CommandType::PlayNote:
                startVoice(command.instrument, command.frequency, command.gain, command.duration, command.bus,
                           command.noteId, -1);
                break;
            case CommandType::Release:
            case CommandType::Stop:
                for (Voice& voice : *m_voices) {
                    if (voice.kind == VoiceKind::Free || voice.noteId != command.noteId ||
                        command.noteId == 0)
                        continue;
                    if (command.type == CommandType::Stop || voice.kind != VoiceKind::Note)
                        voice.kind = VoiceKind::Free;
                    else
                        voice.envelope.noteOff();
                }
                break;
            case CommandType::SetVoice:
                for (Voice& voice : *m_voices) {
                    if (voice.kind != VoiceKind::Sample || voice.noteId != command.noteId ||
                        command.noteId == 0)
                        continue;
                    panGains(command.pan, voice.targetLeft, voice.targetRight);
                    voice.targetLeft *= command.gain * kSqrt2;
                    voice.targetRight *= command.gain * kSqrt2;
                    voice.lowpass = lowpassCoefficient(command.lowpassHz);
                }
                break;
            case CommandType::PlayTone: {
                const ToneDesc& tone = command.tone;
                if (tone.duration <= 0.0f || tone.frequency <= 0.0f) break;
                Voice* slot = allocateVoice();
                if (!slot) break;
                Voice& voice = *slot;
                voice.kind = VoiceKind::Tone;
                voice.bus = AudioBus::Effects;
                voice.noteId = 0;
                voice.player = -1;
                voice.frame = 0;
                voice.phase = 0.0;
                voice.phaseStep = kTwoPi * double(tone.frequency) / double(m_sampleRate);
                voice.totalFrames = std::size_t(double(tone.duration) * m_sampleRate);
                voice.fadeFrames =
                    std::min(std::size_t(kFadeSeconds * float(m_sampleRate)), voice.totalFrames / 2);
                voice.delaySend = 0.0f;
                panGains(tone.pan, voice.gainLeft, voice.gainRight);
                voice.gainLeft *= tone.gain;
                voice.gainRight *= tone.gain;
                voice.startOrder = m_nextOrder++;
                break;
            }
            case CommandType::PlaySample: {
                const Sample* data = sample(command.sample);
                if (!data || data->frameCount() == 0) break;
                Voice* slot = allocateVoice(command.priority);
                if (!slot) {
                    m_droppedVoices.fetch_add(1, std::memory_order_relaxed);
                    break;
                }
                Voice& voice = *slot;
                voice.kind = VoiceKind::Sample;
                voice.bus = command.bus;
                voice.noteId = command.noteId;
                voice.player = -1;
                voice.sample = data;
                voice.totalFrames = data->frameCount();
                voice.loop = command.loop;
                voice.frame = command.loop ? command.startFrame % voice.totalFrames : command.startFrame;
                if (voice.frame >= voice.totalFrames) {
                    voice.kind = VoiceKind::Free;
                    break;
                }
                voice.delaySend = 0.0f;
                voice.lowpass = lowpassCoefficient(command.lowpassHz);
                voice.lowLeft = voice.lowRight = voice.lowLeft2 = voice.lowRight2 = 0.0f;
                panGains(command.pan, voice.gainLeft, voice.gainRight);
                // Constant-power pan with gain 1 at center (a centered mono sample plays at original level)
                voice.gainLeft *= command.gain * kSqrt2;
                voice.gainRight *= command.gain * kSqrt2;
                voice.targetLeft = voice.gainLeft;
                voice.targetRight = voice.gainRight;
                voice.startOrder = m_nextOrder++;
                break;
            }
            }
        }
    }

    void Mixer::mixVoice(Voice& voice, float* out, std::size_t frames, float busGain) {
        const float left = voice.gainLeft * busGain;
        const float right = voice.gainRight * busGain;
        switch (voice.kind) {
        case VoiceKind::Free: return;
        case VoiceKind::Tone:
            for (std::size_t i = 0; i < frames && voice.frame < voice.totalFrames; i++, voice.frame++) {
                float envelope = 1.0f;
                if (voice.fadeFrames > 0) {
                    const std::size_t fromEnd = voice.totalFrames - voice.frame;
                    if (voice.frame < voice.fadeFrames)
                        envelope = float(voice.frame) / float(voice.fadeFrames);
                    else if (fromEnd < voice.fadeFrames)
                        envelope = float(fromEnd) / float(voice.fadeFrames);
                }
                const float value = float(std::sin(voice.phase)) * envelope;
                voice.phase += voice.phaseStep;
                if (voice.phase >= kTwoPi) voice.phase -= kTwoPi;
                out[i * 2] += value * left;
                out[i * 2 + 1] += value * right;
            }
            if (voice.frame >= voice.totalFrames) voice.kind = VoiceKind::Free;
            return;
        case VoiceKind::Sample: {
            const Sample& s = *voice.sample;
            const float* data = s.data.data();
            // Gains ramp from the current to the target values over this block
            const float stepLeft = (voice.targetLeft - voice.gainLeft) * busGain / float(frames);
            const float stepRight = (voice.targetRight - voice.gainRight) * busGain / float(frames);
            float gl = left, gr = right;
            const float a = voice.lowpass;
            for (std::size_t i = 0; i < frames; i++, voice.frame++) {
                if (voice.frame >= voice.totalFrames) {
                    if (!voice.loop) break;
                    voice.frame = 0;
                }
                float l = data[voice.frame * std::size_t(s.channels)];
                float r = s.channels == 2 ? data[voice.frame * 2 + 1] : l;
                if (a > 0.0f) {
                    voice.lowLeft += a * (l - voice.lowLeft);
                    voice.lowRight += a * (r - voice.lowRight);
                    voice.lowLeft2 += a * (voice.lowLeft - voice.lowLeft2);
                    voice.lowRight2 += a * (voice.lowRight - voice.lowRight2);
                    l = voice.lowLeft2;
                    r = voice.lowRight2;
                }
                gl += stepLeft;
                gr += stepRight;
                out[i * 2] += l * gl;
                out[i * 2 + 1] += r * gr;
            }
            voice.gainLeft = voice.targetLeft;
            voice.gainRight = voice.targetRight;
            if (!voice.loop && voice.frame >= voice.totalFrames) voice.kind = VoiceKind::Free;
            return;
        }
        case VoiceKind::Note: {
            const bool modulated = voice.vibratoDepth != 0.0f || voice.pitchSlide != 0.0f;
            const float rate = float(m_sampleRate);
            for (std::size_t i = 0; i < frames; i++, voice.frame++) {
                if (voice.totalFrames > 0 && voice.frame == voice.totalFrames) voice.envelope.noteOff();
                if (modulated) {
                    const float t = float(voice.frame) / rate;
                    const float semitones = voice.pitchSlide * t +
                                            voice.vibratoDepth * std::sin(6.2831853f * voice.vibratoRate * t);
                    voice.oscillator.setFrequency(voice.baseFrequency * std::exp2(semitones / 12.0f),
                                                  m_sampleRate);
                }
                const float value = voice.filter.process(voice.oscillator.next()) * voice.envelope.next();
                out[i * 2] += value * left;
                out[i * 2 + 1] += value * right;
                if (voice.delaySend > 0.0f) {
                    m_send[i * 2] += value * left * voice.delaySend;
                    m_send[i * 2 + 1] += value * right * voice.delaySend;
                }
                if (voice.envelope.finished()) {
                    voice.kind = VoiceKind::Free;
                    break;
                }
            }
            return;
        }
        }
    }

    void Mixer::renderBlock(float* out, std::size_t frames) {
        std::fill(out, out + frames * kAudioChannels, 0.0f);
        std::fill(m_send.begin(), m_send.begin() + std::ptrdiff_t(frames * 2), 0.0f);
        std::array<float, kAudioBusCount> busGain{};
        for (std::size_t b = 0; b < kAudioBusCount; b++)
            busGain[b] = m_busVolume[b].load(std::memory_order_relaxed);
        for (Voice& voice : *m_voices)
            if (voice.kind != VoiceKind::Free) {
                const float fade = voice.player >= 0 ? m_players[std::size_t(voice.player)].gain : 1.0f;
                mixVoice(voice, out, frames, busGain[std::size_t(voice.bus)] * fade);
            }
        // Streamed music: already decoded by a worker, only copied here
        for (MusicPlayer& player : m_players) {
            if (!player.active || !player.stream) continue;
            const std::size_t got = player.stream->read(m_streamBuffer.data(), frames);
            const float gain = player.gain * busGain[std::size_t(AudioBus::Music)];
            for (std::size_t i = 0; i < got * 2; i++) out[i] += m_streamBuffer[i] * gain;
        }

        // Echo: send goes in, wet echo comes out (even with no new send, the echo tail keeps ringing)
        if (m_delay.settings().mix > 0.0f) {
            for (std::size_t i = 0; i < frames; i++) {
                float echoLeft = 0.0f, echoRight = 0.0f;
                m_delay.process(m_send[i * 2], m_send[i * 2 + 1], echoLeft, echoRight);
                out[i * 2] += echoLeft;
                out[i * 2 + 1] += echoRight;
            }
        }

        // Master volume: linear ramp from current to target over the block, followed by soft clipping
        const float target =
            m_muted.load(std::memory_order_relaxed) ? 0.0f : m_masterVolume.load(std::memory_order_relaxed);
        const float step = (target - m_currentGain) / float(frames);
        for (std::size_t i = 0; i < frames; i++) {
            m_currentGain += step;
            out[i * 2] = softClip(out[i * 2] * m_currentGain);
            out[i * 2 + 1] = softClip(out[i * 2 + 1] * m_currentGain);
        }
        m_currentGain = target;
    }

    void Mixer::render(float* out, std::size_t frames) {
        applyCommands();
        // Blocks split at each music note: notes start on the exact sample
        for (std::size_t done = 0; done < frames;) {
            triggerMusic();
            const std::size_t block =
                std::min({kBlockFrames, frames - done, std::max<std::size_t>(1, framesUntilMusicEvent())});
            renderBlock(out + done * kAudioChannels, block);
            advanceMusic(block);
            done += block;
        }
        std::uint32_t active = 0;
        for (const Voice& voice : *m_voices) active += voice.kind != VoiceKind::Free ? 1u : 0u;
        m_activeVoices.store(active, std::memory_order_relaxed);
    }
}
