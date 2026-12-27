#pragma once

#include <mge/core/Json.h>

#include <cmath>
#include <string>
#include <vector>

#include <glm/glm.hpp>

// Internal: what the readers of *.face.json and *.gestures.json share
namespace mge::anim_detail {

    inline bool fail(std::string* error, const std::string& message) {
        if (error) *error = message;
        return false;
    }

    inline bool finite(const json::Value& value) {
        return value.isNumber() && std::isfinite(float(value.asNumber()));
    }

    inline bool readVec3(const json::Value& value, glm::vec3& out) {
        if (!value.isArray() || value.size() != 3 || !finite(value[0]) || !finite(value[1]) ||
            !finite(value[2]))
            return false;
        out = {float(value[0].asNumber()), float(value[1].asNumber()), float(value[2].asNumber())};
        return true;
    }

    inline json::Value writeVec3(const glm::vec3& v) {
        return json::Value::Array{double(v.x), double(v.y), double(v.z)};
    }

} // namespace mge::anim_detail
