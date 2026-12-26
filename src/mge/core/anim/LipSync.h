#pragma once

#include <mge/core/AssetManager.h>
#include <mge/core/Json.h>
#include <mge/core/anim/Overlay.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <glm/glm.hpp>

// Mouths that follow a voice (#542). `mge lipsync line.ogg` makes a track of visemes, the shapes of a mouth
// that speaks; at runtime they become morph targets, or a jaw that opens.
//
//     LipSync& lips = registry.add<LipSync>(character);
//     lips.shapes = VisemeSet::forTargets(model.meshes[0].targetNames);
//     lips.speak(assets.load<VisemeTrack>("vo/ana_1.visemes.json"));
//     addLipSyncSystem(world);                              // Each frame; or updateLipSync(registry, dt)
//
// Without a track: visemesFromText(), from what is said, or setLevel(audio->voiceLevel()).
namespace mge {

    class Registry;
    class World;

    // The set of Oculus, which most characters come with
    enum class Viseme : std::uint8_t {
        Silence,
        Pp, // p, b, m
        Ff, // f, v
        Th,
        Dd, // t, d
        Kk, // k, g
        Ch, // ch, j, sh
        Ss, // s, z
        Nn, // n, l
        Rr,
        Aa,
        E,
        Ih,
        Oh,
        Ou,
        Count
    };
    inline constexpr std::size_t kVisemeCount = static_cast<std::size_t>(Viseme::Count);
    // sil, PP, FF, TH, DD, kk, CH, SS, nn, RR, aa, E, I, O, U
    const char* visemeName(Viseme viseme);
    std::optional<Viseme> findViseme(std::string_view name);

    // How much of each one there is, at most 1 together
    struct VisemeWeights {
        std::array<float, kVisemeCount> amount{};
        float& operator[](Viseme viseme) { return amount[static_cast<std::size_t>(viseme)]; }
        float operator[](Viseme viseme) const { return amount[static_cast<std::size_t>(viseme)]; }
    };

    struct VisemeKey {
        float time = 0.0f; // Until the next one
        Viseme viseme = Viseme::Silence;
        float weight = 1.0f;
    };

    // What a mouth does during a line. `*.visemes.json`:
    // {"format": "mge-visemes", "duration": 1.4, "visemes": [[0, "sil"], [0.12, "aa", 0.8], …]}
    struct VisemeTrack {
        std::vector<VisemeKey> keys; // By time
        float duration = 0.0f;

        // At this second. The shapes run into each other over `smoothing` seconds, and lips that have to
        // close (p, b, m, f, v) do it also in a fast word
        VisemeWeights sample(float time, float smoothing = 0.1f) const;
        json::Value toJson() const;

        // Its own format, Rhubarb's JSON ("mouthCues"), or the speech marks of Amazon Polly (a JSON object in
        // each line). On error returns nothing and says why
        static std::optional<VisemeTrack> parse(std::string_view text, std::string* error = nullptr);
        // Relative to the asset root, also in packs. Nothing, and a log, if it can't be read
        static std::optional<VisemeTrack> load(const std::string& path);
    };
    // assets.load<VisemeTrack>("vo/ana_1.visemes.json")
    void registerVisemeLoader(AssetManager& assets);

    // A guess from the letters, for lines without a voice, or whose voice is a recording that nobody has
    // analysed. seconds: how long it lasts; 0: as long as it takes to say it. Letters are read as in English,
    // or in Spanish ("es"). Tags in braces ({b}, {p=0.3}) are left out
    VisemeTrack visemesFromText(std::string_view text, float seconds = 0.0f,
                                std::string_view language = "en");

    // What each viseme does to a face
    struct VisemeSet {
        struct Shape {
            std::string target; // A morph target
            std::array<float, kVisemeCount> amount{};
        };
        std::vector<Shape> shapes;
        std::string jaw; // A joint that opens the mouth, for faces with bones
        glm::vec3 jawAxis{1.0f, 0.0f, 0.0f};
        float jawDegrees = 0.0f; // For the widest

        void set(const std::string& target, std::initializer_list<std::pair<Viseme, float>> amounts);
        bool empty() const { return shapes.empty() && jaw.empty(); }

        static VisemeSet oculus(const std::string& prefix = "viseme_"); // A target for each one
        static VisemeSet arkit();                                       // jawOpen, mouthFunnel…
        static VisemeSet jawJoint(const std::string& joint, float degrees = 18.0f,
                                  const glm::vec3& axis = {1.0f, 0.0f, 0.0f});
        // The one of those that a model with these targets can do. Empty: neither
        static VisemeSet forTargets(const std::vector<std::string>& targets);
    };
    // How far each viseme opens a mouth, from 0 to 1
    float visemeOpening(Viseme viseme);

    // Writes them into the overlay (OverlaySource::Speech). While it is silent, what is below shows
    void applyVisemes(const VisemeSet& set, const VisemeWeights& weights, float strength,
                      AnimationOverlay& overlay);

    // ECS component, on the root of a character. Its overlay is added if it has none
    class LipSync {
    public:
        VisemeSet shapes;
        float strength = 1.0f;
        float smoothing = 0.1f;

        void speak(Handle<VisemeTrack> track, float offset = 0.0f); // It may be still loading
        void speak(std::shared_ptr<const VisemeTrack> track, float offset = 0.0f);
        void speak(VisemeTrack track, float offset = 0.0f);
        // The voice is at this second of the track now: update() doesn't count by itself then. Each frame,
        // with the time of the audio
        void follow(float seconds);
        void stop();
        // Without a track: how loud the voice is, from 0 to 1. Each frame
        void setLevel(float level) { m_level = level; }

        void update(float dt);
        const VisemeWeights& weights() const { return m_weights; }
        const std::shared_ptr<const VisemeTrack>& track() const { return m_track; }
        float time() const { return m_time; }
        bool speaking() const { return m_track != nullptr && m_time < m_track->duration; }

    private:
        std::shared_ptr<const VisemeTrack> m_track;
        Handle<VisemeTrack> m_loading;
        VisemeWeights m_weights;
        float m_time = 0.0f;
        float m_level = 0.0f;
        float m_open = 0.0f; // The level, smoothed
        bool m_follows = false;
    };

    void updateLipSync(Registry& registry, float dt);
    void addLipSyncSystem(World& world); // In the Update phase

} // namespace mge
