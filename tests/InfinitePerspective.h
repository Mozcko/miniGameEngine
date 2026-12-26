#pragma once

#include <glm/glm.hpp>

#include <cmath>

namespace mge_test {
    // Without a far plane, z in [0,1]. glm has infinitePerspectiveRH_ZO only since 0.9.9.9
    inline glm::mat4 infinitePerspective(float fovY, float aspect, float nearPlane) {
        const float scale = 1.0f / std::tan(fovY * 0.5f);
        glm::mat4 projection(0.0f);
        projection[0][0] = scale / aspect;
        projection[1][1] = scale;
        projection[2][2] = -1.0f;
        projection[2][3] = -1.0f;
        projection[3][2] = -nearPlane;
        return projection;
    }
}
