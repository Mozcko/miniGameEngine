// The services of a machine without a store (#538): services.json, and a folder for the files of the player
#include <mge/services/PlatformServices.h>

#include <mge/core/Json.h>
#include <mge/core/Log.h>

#include <algorithm>
#include <ctime>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <system_error>

namespace mge {

    namespace {
        namespace fs = std::filesystem;
        using json::Value;
        using Object = Value::Object;
        using Array = Value::Array;

        constexpr const char* kFormat = "mge-services";

        // Whole or not at all: another file that takes its place
        bool writeWhole(const fs::path& path, const char* data, std::size_t size) {
            std::error_code ec;
            fs::create_directories(path.parent_path(), ec);
            fs::path temp = path;
            temp += ".~new";
            bool written = false;
            {
                std::ofstream out(temp, std::ios::binary | std::ios::trunc);
                out.write(data, static_cast<std::streamsize>(size));
                out.flush();
                written = static_cast<bool>(out);
            }
            if (written) {
                fs::rename(temp, path, ec);
                written = !ec;
            }
            if (!written) {
                MGE_LOG_ERROR("Services", "Can't write ", path.generic_string());
                fs::remove(temp, ec);
            }
            return written;
        }

        std::optional<std::vector<std::uint8_t>> readWhole(const fs::path& path) {
            std::error_code ec;
            if (!fs::is_regular_file(path, ec)) return std::nullopt;
            std::ifstream in(path, std::ios::binary);
            if (!in) return std::nullopt;
            return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(in), {});
        }

        class LocalServices final : public PlatformServices {
        public:
            explicit LocalServices(const PlatformServicesDesc& desc)
                : PlatformServices(desc.achievements), m_directory(desc.directory), m_player(desc.playerName),
                  m_language(desc.language) {
                if (!m_directory.empty()) load();
            }
            ~LocalServices() override { sync(); }

            std::string_view backend() const override { return "local"; }
            std::string playerId() const override { return "local"; }
            std::string playerName() const override { return m_player; }
            void setPlayerName(std::string_view name) override { m_player = name; }
            std::string language() const override { return m_language; }

            bool unlocked(std::string_view id) const override { return m_unlocked.count(id) != 0; }
            void resetProgress() override {
                m_unlocked.clear();
                m_stats.clear();
                setChanged();
            }
            double stat(std::string_view name) const override {
                const auto found = m_stats.find(name);
                return found == m_stats.end() ? 0.0 : found->second;
            }

            std::uint32_t submitScore(std::string_view name, int score, ScoreOrder order) override {
                ServiceEvent event;
                event.kind = ServiceEvent::Kind::ScoreSubmitted;
                event.request = nextRequest();
                event.name = name;
                event.ok = !name.empty();
                if (event.ok) {
                    Board& board = m_boards[event.name];
                    board.order = order;
                    const auto mine =
                        std::find_if(board.entries.begin(), board.entries.end(),
                                     [&](const ScoreEntry& entry) { return entry.player == m_player; });
                    if (mine == board.entries.end()) {
                        ScoreEntry entry;
                        entry.player = m_player;
                        entry.score = score;
                        board.entries.push_back(std::move(entry));
                    } else if (better(order, score, mine->score)) {
                        // At the end of those that have the same: they were first
                        std::rotate(mine, mine + 1, board.entries.end());
                        board.entries.back().score = score;
                    }
                    sortBoard(board);
                    for (const ScoreEntry& entry : board.entries)
                        if (entry.player == m_player) event.rank = entry.rank;
                    setChanged();
                }
                const std::uint32_t request = event.request;
                tell(std::move(event));
                return request;
            }

            std::uint32_t requestScores(std::string_view name, ScoreView view, int count) override {
                ServiceEvent event;
                event.kind = ServiceEvent::Kind::ScoresReceived;
                event.request = nextRequest();
                event.name = name;
                const auto board = m_boards.find(name);
                event.ok = board != m_boards.end();
                if (event.ok) {
                    const std::vector<ScoreEntry>& all = board->second.entries;
                    const std::size_t wanted =
                        std::min(static_cast<std::size_t>(std::max(count, 0)), all.size());
                    std::size_t first = 0;
                    if (view == ScoreView::AroundPlayer) {
                        const auto mine = std::find_if(all.begin(), all.end(), [&](const ScoreEntry& entry) {
                            return entry.player == m_player;
                        });
                        const auto place =
                            static_cast<std::size_t>(mine == all.end() ? 0 : mine - all.begin());
                        first = std::min(place - std::min(place, wanted / 2), all.size() - wanted);
                    }
                    for (std::size_t i = first; i < first + wanted; ++i) {
                        event.scores.push_back(all[i]);
                        event.scores.back().self = all[i].player == m_player;
                    }
                }
                const std::uint32_t request = event.request;
                tell(std::move(event));
                return request;
            }

            std::vector<std::string> files() const override {
                std::vector<std::string> names;
                if (m_directory.empty()) {
                    for (const auto& [name, data] : m_files) names.push_back(name);
                    return names;
                }
                std::error_code ec;
                const fs::path root = m_directory / "files";
                for (fs::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec))
                    if (it->is_regular_file(ec) && it->path().extension() != ".~new")
                        names.push_back(it->path().lexically_relative(root).generic_u8string());
                std::sort(names.begin(), names.end());
                return names;
            }

            void setPresence(std::string_view /*key*/, std::string_view /*value*/) override {}

        protected:
            bool doUnlock(const std::string& id) override {
                m_unlocked[id] = static_cast<double>(std::time(nullptr));
                return true;
            }
            bool doSetStat(const std::string& name, double value) override {
                m_stats[name] = value;
                return true;
            }

            bool doWriteFile(const std::string& name, const std::vector<std::uint8_t>& data) override {
                if (m_directory.empty()) {
                    m_files[name] = data;
                    return true;
                }
                return writeWhole(fileOf(name), reinterpret_cast<const char*>(data.data()), data.size());
            }
            std::optional<std::vector<std::uint8_t>> doReadFile(const std::string& name) const override {
                if (!m_directory.empty()) return readWhole(fileOf(name));
                const auto found = m_files.find(name);
                if (found == m_files.end()) return std::nullopt;
                return found->second;
            }
            bool doDeleteFile(const std::string& name) override {
                if (m_directory.empty()) return m_files.erase(name) != 0;
                std::error_code ec;
                const fs::path path = fileOf(name);
                return fs::is_regular_file(path, ec) && fs::remove(path, ec);
            }

            bool doSync() override {
                if (m_directory.empty()) return true;
                Object unlockedAt;
                for (const auto& [id, when] : m_unlocked) unlockedAt[id] = when;
                Object stats;
                for (const auto& [name, value] : m_stats) stats[name] = value;
                Object boards;
                for (const auto& [name, board] : m_boards) {
                    Array entries;
                    for (const ScoreEntry& entry : board.entries) {
                        Object out;
                        out["player"] = entry.player;
                        out["score"] = entry.score;
                        entries.emplace_back(std::move(out));
                    }
                    Object out;
                    out["order"] = board.order == ScoreOrder::LowerIsBetter ? "lower" : "higher";
                    out["entries"] = std::move(entries);
                    boards[name] = std::move(out);
                }
                Object all;
                all["format"] = kFormat;
                all["version"] = 1;
                all["achievements"] = std::move(unlockedAt);
                all["stats"] = std::move(stats);
                all["scores"] = std::move(boards);
                const std::string text = json::write(all, 2) + "\n";
                return writeWhole(m_directory / "services.json", text.data(), text.size());
            }

        private:
            struct Board {
                ScoreOrder order = ScoreOrder::HigherIsBetter;
                std::vector<ScoreEntry> entries; // The best first
            };

            static bool better(ScoreOrder order, int a, int b) {
                return order == ScoreOrder::LowerIsBetter ? a < b : a > b;
            }
            static void sortBoard(Board& board) {
                std::stable_sort(board.entries.begin(), board.entries.end(),
                                 [&](const ScoreEntry& a, const ScoreEntry& b) {
                                     return better(board.order, a.score, b.score);
                                 });
                int rank = 0;
                for (ScoreEntry& entry : board.entries) entry.rank = ++rank;
            }
            fs::path fileOf(const std::string& name) const {
                return m_directory / "files" / fs::u8path(name);
            }

            void load() {
                const fs::path path = m_directory / "services.json";
                const auto bytes = readWhole(path);
                if (!bytes) return; // The first time
                const json::ParseResult parsed = json::parse(
                    std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
                if (!parsed || parsed.value->string("format") != kFormat ||
                    parsed.value->integer("version") != 1) {
                    // Not lost: whoever broke it by hand can mend it
                    fs::path aside = path;
                    aside += ".bad";
                    std::error_code ec;
                    fs::rename(path, aside, ec);
                    MGE_LOG_ERROR("Services", path.generic_string(), " can't be read; it is now ",
                                  aside.generic_string());
                    return;
                }
                const Value& all = *parsed.value;
                for (const auto& [id, when] : all["achievements"].asObject())
                    m_unlocked[id] = when.asNumber();
                for (const auto& [name, value] : all["stats"].asObject()) m_stats[name] = value.asNumber();
                for (const auto& [name, in] : all["scores"].asObject()) {
                    Board& board = m_boards[name];
                    if (in.string("order") == "lower") board.order = ScoreOrder::LowerIsBetter;
                    for (const Value& entry : in["entries"].asArray()) {
                        ScoreEntry out;
                        out.player = entry.string("player");
                        out.score = entry.integer("score");
                        board.entries.push_back(std::move(out));
                    }
                    sortBoard(board);
                }
            }

            fs::path m_directory;
            std::string m_player;
            std::string m_language;
            std::map<std::string, double, std::less<>> m_unlocked; // When, in seconds since 1970
            std::map<std::string, double, std::less<>> m_stats;
            std::map<std::string, Board, std::less<>> m_boards;
            std::map<std::string, std::vector<std::uint8_t>> m_files; // Only without a directory
        };
    } // namespace

    std::unique_ptr<PlatformServices> createLocalServices(const PlatformServicesDesc& desc) {
        return std::make_unique<LocalServices>(desc);
    }

} // namespace mge
