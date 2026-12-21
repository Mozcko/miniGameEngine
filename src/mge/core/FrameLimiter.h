#pragma once

namespace mge {

    // Paces frames to a maximum rate (an FPS cap, on top of or instead of vsync). Pure scheduling, no clock
    // or sleep of its own: the caller passes the time and waits until the returned moment (Application does
    // it with waitUntil). Frames are spaced from the previous target, so the rate holds on average; a frame
    // that ran late never makes the next ones burst to catch up.
    class FrameLimiter {
    public:
        // Frames per second; <= 0 = unlimited
        void setMaxFps(double fps);
        double maxFps() const { return m_fps; }
        bool limited() const { return m_period > 0.0; }

        // Called once per frame, after its work, with the time now (seconds): the moment the frame may end
        // (>= now; == now when unlimited or late)
        double nextFrameAt(double now);

    private:
        double m_fps = 0.0;
        double m_period = 0.0;
        double m_last = 0.0;
        bool m_hasLast = false;
    };

    // Blocks the calling thread until std::chrono::steady_clock reaches `seconds` (from steadySeconds()):
    // sleeps most of the way, then yields for the last stretch so the wake-up is precise
    void waitUntil(double seconds);
    double steadySeconds(); // std::chrono::steady_clock now, in seconds

} // namespace mge
