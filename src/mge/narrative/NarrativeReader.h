#pragma once

#include <mge/core/Json.h>
#include <mge/core/math/Easing.h>
#include <mge/narrative/QuickTime.h>
#include <mge/narrative/ShotDirector.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <optional>
#include <string>
#include <vector>

// Internal: reads the shots, curves and vectors that the data files of the module share, with errors that say
// where, and their parts of the schemas
namespace mge::narrative::narrative_detail {

    struct Reader {
        std::vector<std::string>* errors = nullptr;
        bool ok = true;

        void error(const std::string& path, const std::string& message);
        glm::vec3 vec3(const json::Value& v, const std::string& path, glm::vec3 fallback);
        float number(const json::Value& object, const char* key, const std::string& path, float fallback);
        ease::Ease ease(const json::Value& object, const std::string& path, ease::Ease fallback);
    };

    // `manifest`: for the names of its grades
    ShotDef readShot(Reader& r, const json::Value& v, const std::string& path, const ShotManifest& manifest);
    // Somebody, metres, or an object with all of it
    ShotFocus readFocus(Reader& r, const json::Value& v, const std::string& path);
    // "grades" and "shots" of a file
    void readShots(Reader& r, const json::Value& value, ShotManifest& manifest);

    QteDef readQte(Reader& r, const json::Value& v, const std::string& path);

    json::Value vec3Schema();
    json::Value easeSchema();
    json::Value shotSchema();
    json::Value focusSchema();
    json::Value gradeSchema();
    json::Value qteSchema();

} // namespace mge::narrative::narrative_detail
