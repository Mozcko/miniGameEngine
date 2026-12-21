#include <mge/core/FrameLimiter.h>

#include <chrono>
#include <thread>

namespace mge {

    void FrameLimiter::setMaxFps(double fps) {
        m_fps = fps > 0.0 ? fps : 0.0;
        m_period = m_fps > 0.0 ? 1.0 / m_fps : 0.0;
        m_hasLast = false; // A new rate starts its schedule from the next frame
    }

    double FrameLimiter::nextFrameAt(double now) {
        if (m_period <= 0.0) {
            m_hasLast = false;
            return now;
        }
        double target = m_hasLast ? m_last + m_period : now;
        if (target < now) target = now; // Late: no wait, and the schedule restarts from here (no burst)
        m_last = target;
        m_hasLast = true;
        return target;
    }

    double steadySeconds() {
        using namespace std::chrono;
        return duration<double>(steady_clock::now().time_since_epoch()).count();
    }

    void waitUntil(double seconds) {
        // OS sleeps overshoot by up to a millisecond or two: sleep until ~2 ms before, then yield
        constexpr double kSpin = 0.002;
        for (double left = seconds - steadySeconds(); left > 0.0; left = seconds - steadySeconds()) {
            if (left > kSpin)
                std::this_thread::sleep_for(std::chrono::duration<double>(left - kSpin));
            else
                std::this_thread::yield();
        }
    }

} // namespace mge
