#include <mge/narrative/ChapterManifest.h>

#include <algorithm>
#include <set>

namespace mge::narrative {

    namespace {
        std::vector<std::string> readStrings(const json::Value& v, const std::string& path,
                                             std::vector<std::string>* errors, bool& ok) {
            std::vector<std::string> out;
            if (v.isNull()) return out;
            if (!v.isArray()) {
                ok = false;
                if (errors) errors->push_back(path + ": expected an array of strings");
                return out;
            }
            for (std::size_t i = 0; i < v.size(); ++i) {
                if (!v[i].isString() || v[i].asString().empty()) {
                    ok = false;
                    if (errors)
                        errors->push_back(path + "/" + std::to_string(i) + ": expected a non-empty string");
                    continue;
                }
                out.push_back(v[i].asString());
            }
            return out;
        }
        json::Value::Array toArray(const std::vector<std::string>& list) {
            return json::Value::Array(list.begin(), list.end());
        }
    } // namespace

    std::optional<ChapterManifest> parseChapterManifest(const json::Value& value,
                                                        std::vector<std::string>* errors) {
        bool ok = true;
        const auto fail = [&](const std::string& message) {
            ok = false;
            if (errors) errors->push_back(message);
        };
        if (!value.isObject() || value.string("format") != "mge-chapter") {
            fail(": not a chapter manifest (\"format\": \"mge-chapter\")");
            return std::nullopt;
        }
        ChapterManifest m;
        m.chapterId = value.string("chapterId");
        if (m.chapterId.empty()) fail("/chapterId: missing chapter id");
        if (value.integer("version", 1) != 1) fail("/version: unsupported version");
        if (!value["order"].isNull() && !value["order"].isNumber()) fail("/order: expected a number");
        m.order = value.integer("order", 0);
        m.protagonistId = value.string("protagonistId");
        m.entryRequires = readStrings(value["entryRequires"], "/entryRequires", errors, ok);
        m.exitProvides = readStrings(value["exitProvides"], "/exitProvides", errors, ok);
        m.beats = readStrings(value["beats"], "/beats", errors, ok);
        if (!value["canonicalDefaults"].isNull()) {
            if (value["canonicalDefaults"].isObject())
                m.canonicalDefaults = value["canonicalDefaults"].asObject();
            else
                fail("/canonicalDefaults: expected an object");
        }
        m.yarnPath = value.string("yarnPath");
        m.scenePath = value.string("scenePath");
        if (!ok) return std::nullopt;
        return m;
    }

    json::Value chapterManifestToJson(const ChapterManifest& m) {
        json::Value::Object o;
        o["format"] = "mge-chapter";
        o["version"] = 1;
        o["chapterId"] = m.chapterId;
        o["order"] = m.order;
        if (!m.protagonistId.empty()) o["protagonistId"] = m.protagonistId;
        o["entryRequires"] = toArray(m.entryRequires);
        o["exitProvides"] = toArray(m.exitProvides);
        o["canonicalDefaults"] = m.canonicalDefaults;
        o["beats"] = toArray(m.beats);
        if (!m.yarnPath.empty()) o["yarnPath"] = m.yarnPath;
        if (!m.scenePath.empty()) o["scenePath"] = m.scenePath;
        return o;
    }

    std::vector<ContinuityError> checkContinuity(std::vector<ChapterManifest> chapters) {
        std::vector<ContinuityError> out;
        std::stable_sort(
            chapters.begin(), chapters.end(),
            [](const ChapterManifest& a, const ChapterManifest& b) { return a.order < b.order; });
        std::set<std::string> ids, provided;
        for (std::size_t i = 0; i < chapters.size(); ++i) {
            const ChapterManifest& c = chapters[i];
            if (!ids.insert(c.chapterId).second)
                out.push_back({c.chapterId, "", "duplicate chapter id \"" + c.chapterId + "\""});
            if (i > 0 && chapters[i - 1].order == c.order)
                out.push_back({c.chapterId, "",
                               "chapters \"" + chapters[i - 1].chapterId + "\" and \"" + c.chapterId +
                                   "\" have the same order " + std::to_string(c.order)});
            if (i > 0)
                for (const std::string& flag : c.entryRequires)
                    if (!provided.count(flag))
                        out.push_back({c.chapterId, flag,
                                       "chapter \"" + c.chapterId + "\" requires \"" + flag +
                                           "\", which no earlier chapter provides"});
            provided.insert(c.exitProvides.begin(), c.exitProvides.end());
        }
        return out;
    }

} // namespace mge::narrative
