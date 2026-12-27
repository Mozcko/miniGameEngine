#include <mge/core/Jobs.h>
#include <mge/synth/Offline.h>
#include <mge/video/VideoPlayer.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <thread>
#include <vector>

// clips/sync.mpg (make_clip.py): 4 s, 25 fps, 160x96. Each frame has its number in binary in the second row
// of blocks, and each second starts with a flash of 3 frames and a beep of 0.12 s.
namespace {
    constexpr double kFrameRate = 25.0;
    constexpr int kFrames = 100;

    std::vector<std::uint8_t> readClip() {
        std::ifstream file(MGE_VIDEO_CLIP, std::ios::binary);
        return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    }
    mge::VideoBytes clip() {
        return std::make_shared<const std::vector<std::uint8_t>>(readClip());
    }

    int blockLight(const std::vector<std::uint8_t>& rgba, int column, int row) {
        const std::size_t x = std::size_t(column * 16 + 8);
        const std::size_t y = std::size_t(row * 16 + 8);
        return rgba[(y * 160 + x) * 4 + 1];
    }
    int frameNumber(const std::vector<std::uint8_t>& rgba) {
        int number = 0;
        for (int bit = 0; bit < 7; ++bit)
            if (blockLight(rgba, bit, 1) > 128) number |= 1 << bit;
        return number;
    }
    bool isFlash(const std::vector<std::uint8_t>& rgba) {
        return blockLight(rgba, 5, 3) > 140;
    }
    int frameNumber(const mge::VideoDecoder& decoder) {
        std::vector<std::uint8_t> rgba(std::size_t(160 * 96 * 4));
        decoder.pixels(rgba.data());
        return frameNumber(rgba);
    }

    float loudness(const std::vector<float>& stereo) {
        float sum = 0.0f;
        for (const float sample : stereo) sum += sample * sample;
        return stereo.empty() ? 0.0f : std::sqrt(sum / float(stereo.size()));
    }
} // namespace

TEST_CASE("video: decodes every frame, in order and with its time (#532)") {
    const auto decoder = mge::VideoDecoder::open(clip());
    REQUIRE(decoder);
    CHECK(decoder->info().width == 160);
    CHECK(decoder->info().height == 96);
    CHECK(decoder->info().frameRate == doctest::Approx(kFrameRate));
    CHECK(decoder->info().seconds == doctest::Approx(4.0));
    CHECK(decoder->info().pixelAspect == doctest::Approx(1.0f));
    CHECK(decoder->info().hasAudio);

    int frames = 0;
    while (decoder->next()) {
        CHECK(frameNumber(*decoder) == frames);
        CHECK(decoder->time() == doctest::Approx(frames / kFrameRate));
        ++frames;
    }
    CHECK(frames == kFrames);
    CHECK_FALSE(decoder->next());
}

TEST_CASE("video: colours are those of the source (#532)") {
    const auto decoder = mge::VideoDecoder::open(clip());
    REQUIRE(decoder);
    REQUIRE(decoder->seek(2.5));
    std::vector<std::uint8_t> rgba(std::size_t(160 * 96 * 4));
    decoder->pixels(rgba.data());
    // The last row of blocks is (40 + 45 * second, 40, 40)
    const std::uint8_t* pixel = &rgba[(std::size_t(88) * 160 + 40) * 4];
    CHECK(std::abs(pixel[0] - 130) <= 8);
    CHECK(std::abs(pixel[1] - 40) <= 8);
    CHECK(std::abs(pixel[2] - 40) <= 8);
    CHECK(pixel[3] == 255);
}

TEST_CASE("video: jumps to any frame, forwards and back (#532)") {
    const auto decoder = mge::VideoDecoder::open(clip());
    REQUIRE(decoder);
    for (const int wanted : {50, 13, 99, 12, 0, 77, 78, 24, 25, 26, 60}) {
        CAPTURE(wanted);
        REQUIRE(decoder->seek((wanted + 0.5) / kFrameRate));
        CHECK(frameNumber(*decoder) == wanted);
        CHECK(decoder->time() == doctest::Approx(wanted / kFrameRate));
        // And goes on from there
        if (wanted + 1 < kFrames) {
            REQUIRE(decoder->next());
            CHECK(frameNumber(*decoder) == wanted + 1);
        }
    }
    REQUIRE(decoder->seek(100.0));
    CHECK(frameNumber(*decoder) == kFrames - 1);
    REQUIRE(decoder->seek(-1.0));
    CHECK(frameNumber(*decoder) == 0);
}

TEST_CASE("video: the sound is resampled and starts where it is asked to (#532)") {
    const auto decoder = mge::VideoAudioDecoder::open(clip(), 48000);
    REQUIRE(decoder);
    CHECK(decoder->sourceSampleRate() == 44100);
    // The first loud sample of each second
    const auto beepAfter = [&](double start) {
        decoder->setStart(start);
        REQUIRE(decoder->rewind());
        std::vector<float> stereo(48000 * 2);
        const std::size_t got = decoder->read(stereo.data(), 48000);
        for (std::size_t i = 0; i < got; ++i)
            if (std::abs(stereo[i * 2]) > 0.1f) return start + double(i) / 48000.0;
        return -1.0;
    };
    CHECK(beepAfter(0.0) == doctest::Approx(0.0).epsilon(0.02));
    CHECK(std::abs(beepAfter(0.5) - 1.0) < 0.02);
    CHECK(std::abs(beepAfter(1.8) - 2.0) < 0.02);
    CHECK(std::abs(beepAfter(2.4) - 3.0) < 0.02);

    decoder->setStart(0.0);
    decoder->rewind();
    std::size_t total = 0;
    std::vector<float> stereo(4096 * 2);
    while (const std::size_t got = decoder->read(stereo.data(), 4096)) total += got;
    CHECK(double(total) / 48000.0 == doctest::Approx(4.0).epsilon(0.03));
}

namespace {
    // For the workers to decode, per frame. The first ones take longer in WebAssembly, until it is optimized.
#ifdef __EMSCRIPTEN__
    constexpr std::chrono::milliseconds kDecodeTime{8};
#else
    constexpr std::chrono::milliseconds kDecodeTime{1};
#endif

    // Plays it as a game would, with a device that takes 1/60 s of sound per frame. Compares what is on
    // screen and what is heard at each moment.
    void checkSync(mge::VideoPlayer& video, mge::Mixer& mixer, double from, double to, bool threads) {
        std::vector<float> heard(std::size_t(mixer.sampleRate() / 60) * 2);
        int flashes = 0;
        int beeps = 0;
        int together = 0;
        int frames = 0;
        double worst = 0.0;
        for (double now = from; now < to; now += 1.0 / 60.0) {
            video.update(1.0f / 60.0f);
            mixer.render(heard.data(), heard.size() / 2);
            if (threads) std::this_thread::sleep_for(kDecodeTime);
            if (video.pixels().empty()) continue;
            ++frames;
            worst = std::max(worst, std::abs(video.time() - now));
            const bool flash = isFlash(video.pixels());
            const bool beep = loudness(heard) > 0.1f;
            flashes += flash ? 1 : 0;
            beeps += beep ? 1 : 0;
            together += flash == beep ? 1 : 0;
            CHECK(std::abs(frameNumber(video.pixels()) - video.time() * kFrameRate) < 2.0);
        }
        CHECK(flashes > 10);
        CHECK(beeps > 10);
        CHECK(worst < 0.06);
        // They may be apart for about a frame at both ends of each
        CHECK(double(together) / frames > 0.93);
    }
} // namespace

TEST_CASE("video: pictures and sound go together, also after jumps and pauses (#532)") {
    mge::Mixer mixer;
    mge::VideoPlayer video;
    REQUIRE(video.open(readClip(), {nullptr, &mixer}));
    CHECK(video.playing());
    checkSync(video, mixer, 0.0, 2.2, false);

    video.pause();
    std::vector<float> heard(1600);
    mixer.render(heard.data(), 800); // The last block fades out
    const double paused = video.time();
    const std::uint64_t revision = video.revision();
    for (int i = 0; i < 30; ++i) {
        video.update(1.0f / 60.0f);
        mixer.render(heard.data(), 800);
    }
    CHECK(video.time() == paused);
    CHECK(video.revision() == revision);
    CHECK(loudness(heard) == 0.0f);

    // Also while it is paused
    video.seek(0.9);
    CHECK(video.update(0.0f));
    CHECK(frameNumber(video.pixels()) == 22);
    CHECK(video.shownTime() == doctest::Approx(0.88));
    video.play();
    checkSync(video, mixer, 0.9, 3.3, false);
}

TEST_CASE("video: follows the sound when frames are slow or time runs differently (#532)") {
    mge::Mixer mixer;
    mge::VideoPlayer video;
    REQUIRE(video.open(readClip(), {nullptr, &mixer}));
    std::vector<float> heard(48000);
    // The game's clock is 5 % faster than that of the sound card
    for (int i = 0; i < 180; ++i) {
        video.update(1.05f / 60.0f);
        mixer.render(heard.data(), 800);
    }
    CHECK(std::abs(video.time() - 3.0) < 0.05);
    CHECK(std::abs(frameNumber(video.pixels()) - 75) <= 1);

    // And a frame that took 0.4 s
    video.seek(1.0);
    video.update(0.0f);
    mixer.render(heard.data(), 256); // Lets go of the sound from before
    video.update(0.0f);
    mixer.render(heard.data(), 19200);
    video.update(0.4f);
    CHECK(frameNumber(video.pixels()) == 35);
}

TEST_CASE("video: without a device or a mixer, time is that of the game (#532)") {
    mge::Mixer nobody;
    for (mge::Mixer* mixer : {&nobody, static_cast<mge::Mixer*>(nullptr)}) {
        mge::VideoPlayer video;
        REQUIRE(video.open(readClip(), {nullptr, mixer}));
        CHECK(video.info().hasAudio);
        for (int i = 0; i < 60; ++i) video.update(1.0f / 60.0f);
        CHECK(video.time() == doctest::Approx(1.0).epsilon(0.001));
        CHECK(std::abs(frameNumber(video.pixels()) - 25) <= 1);
    }
    CHECK(nobody.attachedStreams() == 0); // Given back although nobody ever played them
}

TEST_CASE("video: ends, starts again and loops (#532)") {
    mge::Mixer mixer;
    mge::VideoPlayer video;
    CHECK(video.ended()); // A game that waits for it goes on
    CHECK_FALSE(video.update(0.1f));
    REQUIRE(video.open(readClip(), {nullptr, &mixer}));
    CHECK_FALSE(video.ended());
    std::vector<float> heard(1600);
    int frames = 0;
    while (!video.ended() && frames < 1000) {
        video.update(1.0f / 60.0f);
        mixer.render(heard.data(), 800);
        ++frames;
    }
    CHECK(std::abs(frames - 240) <= 4);
    CHECK_FALSE(video.playing());
    CHECK(frameNumber(video.pixels()) == kFrames - 1); // Stays there
    CHECK(video.time() == doctest::Approx(4.0));

    video.play();
    CHECK(video.playing());
    video.update(0.0f);
    CHECK(frameNumber(video.pixels()) == 0);

    video.setLoop(true);
    int restarts = 0;
    double before = video.time();
    for (int i = 0; i < 600; ++i) {
        video.update(1.0f / 60.0f);
        mixer.render(heard.data(), 800);
        if (video.time() < before - 1.0) ++restarts;
        before = video.time();
    }
    CHECK(restarts == 2);
    CHECK_FALSE(video.ended());

    video.close();
    CHECK(video.ended());
    CHECK(video.pixels().empty());
    mixer.render(heard.data(), 800);
    CHECK(mixer.attachedStreams() == 0);
}

TEST_CASE("video: decoded by the job system (#532)") {
    mge::JobSystem jobs(2);
    mge::Mixer mixer;
    mge::VideoPlayer video;
    REQUIRE(video.open(readClip(), {&jobs, &mixer}));
    jobs.waitIdle(); // Stops by itself when there is enough
    CHECK(video.update(0.0f));
    CHECK(frameNumber(video.pixels()) == 0);
    checkSync(video, mixer, 0.0, 2.2, true);

    // Jumps while it decodes; the last one counts
    for (int i = 0; i < 40; ++i) {
        video.seek(double(i % 7) * 0.5);
        video.update(1.0f / 60.0f);
    }
    video.pause();
    video.seek(2.02);
    jobs.waitIdle();
    video.update(0.0f);
    CHECK(frameNumber(video.pixels()) == 50);

    // Closed, moved and destroyed while there are jobs
    for (int i = 0; i < 20; ++i) {
        mge::VideoPlayer other;
        REQUIRE(other.open(readClip(), {&jobs, &mixer}));
        other.update(0.5f);
        video = std::move(other);
        std::vector<float> heard(512);
        mixer.render(heard.data(), 256);
    }
    video.close();
    jobs.waitIdle();
}

TEST_CASE("video: broken files are errors, not crashes (#532)") {
    mge::VideoPlayer video;
    CHECK_FALSE(video.open("no/such/video.mpg"));
    CHECK(video.ended());
    CHECK_FALSE(video.open(std::vector<std::uint8_t>{}));
    CHECK_FALSE(video.open(std::vector<std::uint8_t>(5000, 0)));
    CHECK_FALSE(video.open(std::vector<std::uint8_t>{'R', 'I', 'F', 'F', 0, 0, 1, 0xBA, 0, 0, 1, 0xE0}));

    const std::vector<std::uint8_t> good = readClip();
    std::uint32_t random = 12345;
    const auto next = [&random] {
        random = random * 1664525u + 1013904223u;
        return random >> 8;
    };
    mge::Mixer mixer;
    std::vector<float> heard(1600);
    for (int round = 0; round < 40; ++round) {
        std::vector<std::uint8_t> bad = good;
        if (round % 4 == 0) bad.resize(next() % bad.size());
        for (int i = 0; i < round * 3; ++i)
            if (!bad.empty()) bad[next() % bad.size()] = std::uint8_t(next());
        CAPTURE(round);
        if (!video.open(std::move(bad), {nullptr, &mixer})) continue;
        for (int i = 0; i < 12; ++i) {
            video.update(0.1f);
            mixer.render(heard.data(), 800);
            if (i % 4 == 3) video.seek(double(next() % 5000) / 1000.0);
        }
    }
}
