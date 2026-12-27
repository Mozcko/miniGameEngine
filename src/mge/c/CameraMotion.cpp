// NOLINTBEGIN(readability-identifier-naming)
// Ways through points, and cameras in somebody's hands (#547)
#include <mge/c/mge_c_internal.h>

#include <mge/core/CameraMotion.h>
#include <mge/core/math/Spline.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

#include <glm/gtc/type_ptr.hpp>

struct mge_spline {
    mge::Spline way;
};

namespace {
    bool finite(const float* values, std::size_t count) {
        return std::all_of(values, values + count, [](float value) { return std::isfinite(value); });
    }
    void write(float* out, const glm::vec3& value) {
        if (out) std::copy_n(glm::value_ptr(value), 3, out);
    }

    mge_result apply(const mge::CameraSway& sway, float position[3], float rotation[4]) {
        const glm::quat turned(rotation[3], rotation[0], rotation[1], rotation[2]);
        write(position, glm::make_vec3(position) + turned * sway.position);
        const glm::quat now = turned * sway.rotation;
        rotation[0] = now.x;
        rotation[1] = now.y;
        rotation[2] = now.z;
        rotation[3] = now.w;
        return MGE_OK;
    }
    bool isPose(const float* position, const float* rotation, const char* function) {
        if (position && rotation && finite(position, 3) && finite(rotation, 4)) return true;
        mge::c_impl::setLastError(std::string(function) + ": it needs a position and a rotation");
        return false;
    }
} // namespace

extern "C" {

mge_spline* mge_spline_create(const float* points, int32_t count, bool closed) {
    if (!points || count < 2 || !finite(points, std::size_t(count) * 3)) {
        mge::c_impl::setLastError("mge_spline_create: it needs two points or more");
        return nullptr;
    }
    std::vector<glm::vec3> way(static_cast<std::size_t>(count));
    for (std::size_t i = 0; i < way.size(); ++i) way[i] = glm::make_vec3(points + 3 * i);
    return new mge_spline{mge::Spline(way, closed)};
}

void mge_spline_destroy(mge_spline* spline) {
    delete spline;
}

float mge_spline_length(const mge_spline* spline) {
    return spline ? spline->way.length() : 0.0f;
}

void mge_spline_at(const mge_spline* spline, float distance, float out_position[3]) {
    write(out_position, spline ? spline->way.at(std::isnan(distance) ? 0.0f : distance) : glm::vec3(0.0f));
}

void mge_spline_direction(const mge_spline* spline, float distance, float out_direction[3]) {
    write(out_direction,
          spline ? spline->way.direction(std::isnan(distance) ? 0.0f : distance) : glm::vec3(0.0f));
}

float mge_spline_nearest(const mge_spline* spline, const float point[3]) {
    return spline && point && finite(point, 3) ? spline->way.nearest(glm::make_vec3(point)) : 0.0f;
}

void mge_camera_noise_handheld(float strength, uint32_t seed, mge_camera_noise* out_noise) {
    if (!out_noise) return;
    const mge::CameraNoise noise = mge::CameraNoise::handheld(strength, seed);
    *out_noise = {noise.degrees, noise.metres, noise.hertz, noise.seed};
}

mge_result mge_camera_noise_apply(const mge_camera_noise* noise, float seconds, float position[3],
                                  float rotation[4]) {
    if (!isPose(position, rotation, "mge_camera_noise_apply")) return MGE_ERROR_INVALID_ARGUMENT;
    if (!noise || !finite(&noise->degrees, 1) || !finite(&noise->metres, 1) || !finite(&noise->hertz, 1) ||
        !std::isfinite(seconds)) {
        mge::c_impl::setLastError("mge_camera_noise_apply: it needs a noise and a time");
        return MGE_ERROR_INVALID_ARGUMENT;
    }
    const mge::CameraNoise own{noise->degrees, noise->metres, noise->hertz, noise->seed};
    return apply(mge::cameraNoise(own, seconds), position, rotation);
}

mge_result mge_camera_shake_apply(float strength, float seconds, float duration, uint32_t seed,
                                  float position[3], float rotation[4]) {
    if (!isPose(position, rotation, "mge_camera_shake_apply")) return MGE_ERROR_INVALID_ARGUMENT;
    if (!std::isfinite(strength) || !std::isfinite(seconds) || !std::isfinite(duration)) {
        mge::c_impl::setLastError("mge_camera_shake_apply: it needs a strength, a time and a duration");
        return MGE_ERROR_INVALID_ARGUMENT;
    }
    return apply(mge::cameraShake(strength, seconds, duration, seed), position, rotation);
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)
