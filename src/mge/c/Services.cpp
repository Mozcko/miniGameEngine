// NOLINTBEGIN(readability-identifier-naming)
// C API: platform services (#538)
#include <mge/c/mge_c_internal.h>
#include <mge/c/mge_c_structs.h>

#include <mge/services/PlatformServices.h>

#include <cstring>

struct mge_services {
    std::unique_ptr<mge::PlatformServices> services;
    // What the last calls returned
    std::string playerId;
    std::string playerName;
    std::string language;
    std::vector<std::uint8_t> file;
    std::vector<std::string> files;
};

namespace {
    using mge::ServiceEvent;
    using mge::c_impl::enumValue;
    using mge::c_impl::setLastError;
    using mge::c_impl::text;

    static_assert(int(ServiceEvent::Kind::OverlayHidden) == MGE_SERVICE_OVERLAY_HIDDEN, "same order");
    static_assert(int(mge::OverlayPage::Settings) == MGE_OVERLAY_SETTINGS, "same order");
    static_assert(int(mge::ScoreView::Friends) == MGE_SCORES_FRIENDS, "same order");

    const ServiceEvent* eventAt(const mge_services* services, int index) {
        if (!services || index < 0) return nullptr;
        const std::vector<ServiceEvent>& events = services->services->events();
        const auto i = static_cast<std::size_t>(index);
        return i < events.size() ? &events[i] : nullptr;
    }

    mge_result refused(const char* what, const char* name) {
        setLastError(std::string("there is no ") + what + " '" + name + "'");
        return MGE_ERROR_NOT_FOUND;
    }
} // namespace

extern "C" {

void mge_services_params_default(mge_services_params* params) {
    if (!params) return;
    std::memset(params, 0, sizeof(*params));
    params->struct_size = sizeof(*params);
    params->player_name = "Player";
    params->language = "en";
}

mge_services* mge_services_create(const mge_services_params* params) {
    mge_services_params p;
    mge_services_params_default(&p);
    if (params && !mge::c_impl::readStruct(*params, p, "mge_services_params")) return nullptr;
    if (p.achievement_count < 0 || (p.achievement_count > 0 && !p.achievements)) {
        setLastError("mge_services_create: invalid achievements");
        return nullptr;
    }
    mge::PlatformServicesDesc desc;
    desc.directory = std::filesystem::u8path(text(p.directory));
    if (p.player_name) desc.playerName = p.player_name;
    if (p.language) desc.language = p.language;
    desc.steamAppId = p.steam_app_id;
    for (int i = 0; i < p.achievement_count; ++i) {
        const mge_achievement& in = p.achievements[i];
        mge::AchievementDesc out;
        out.id = text(in.id);
        out.title = text(in.title);
        out.description = text(in.description);
        out.stat = text(in.stat);
        out.goal = in.goal;
        desc.achievements.push_back(std::move(out));
    }
    auto* services = new mge_services;
    services->services = mge::createPlatformServices(desc);
    return services;
}

void mge_services_destroy(mge_services* services) {
    delete services;
}

const char* mge_services_backend(const mge_services* services) {
    return services ? services->services->backend().data() : "";
}

bool mge_services_has_overlay(const mge_services* services) {
    return services && services->services->hasOverlay();
}

void mge_services_update(mge_services* services, float dt) {
    if (services) services->services->update(dt);
}

int mge_services_event_count(const mge_services* services) {
    return services ? static_cast<int>(services->services->events().size()) : 0;
}

bool mge_services_get_event(const mge_services* services, int index, mge_service_event* out) {
    const ServiceEvent* event = eventAt(services, index);
    if (!event || !out) return false;
    out->kind = static_cast<mge_service_event_kind>(event->kind);
    out->name = event->name.c_str();
    out->request = event->request;
    out->ok = event->ok;
    out->rank = event->rank;
    out->score_count = static_cast<int>(event->scores.size());
    return true;
}

bool mge_services_get_score(const mge_services* services, int event, int index, mge_score_entry* out) {
    const ServiceEvent* found = eventAt(services, event);
    if (!found || !out || index < 0 || static_cast<std::size_t>(index) >= found->scores.size()) return false;
    const mge::ScoreEntry& entry = found->scores[static_cast<std::size_t>(index)];
    out->rank = entry.rank;
    out->score = entry.score;
    out->player = entry.player.c_str();
    out->self = entry.self;
    return true;
}

const char* mge_services_player_id(mge_services* services) {
    if (!services) return "";
    services->playerId = services->services->playerId();
    return services->playerId.c_str();
}

const char* mge_services_player_name(mge_services* services) {
    if (!services) return "";
    services->playerName = services->services->playerName();
    return services->playerName.c_str();
}

const char* mge_services_language(mge_services* services) {
    if (!services) return "";
    services->language = services->services->language();
    return services->language.c_str();
}

void mge_services_set_player_name(mge_services* services, const char* name) {
    if (services && name) services->services->setPlayerName(name);
}

mge_result mge_services_unlock(mge_services* services, const char* achievement) {
    if (!services || !achievement) return MGE_ERROR_INVALID_ARGUMENT;
    return services->services->unlock(achievement) ? MGE_OK : refused("achievement", achievement);
}

bool mge_services_unlocked(const mge_services* services, const char* achievement) {
    return services && achievement && services->services->unlocked(achievement);
}

void mge_services_reset_progress(mge_services* services) {
    if (services) services->services->resetProgress();
}

double mge_services_stat(const mge_services* services, const char* name) {
    return services && name ? services->services->stat(name) : 0.0;
}

mge_result mge_services_set_stat(mge_services* services, const char* name, double value) {
    if (!services || !name || !*name || !(value - value == 0.0)) return MGE_ERROR_INVALID_ARGUMENT;
    return services->services->setStat(name, value) ? MGE_OK : refused("statistic", name);
}

mge_result mge_services_add_to_stat(mge_services* services, const char* name, double by) {
    return mge_services_set_stat(services, name, mge_services_stat(services, name) + by);
}

uint32_t mge_services_submit_score(mge_services* services, const char* board, int score,
                                   mge_score_order order) {
    const int wanted = enumValue(order);
    if (!services || !board || !*board || wanted < 0 || wanted > MGE_SCORE_LOWER_IS_BETTER) return 0;
    return services->services->submitScore(board, score, static_cast<mge::ScoreOrder>(wanted));
}

uint32_t mge_services_request_scores(mge_services* services, const char* board, mge_score_view view,
                                     int count) {
    const int wanted = enumValue(view);
    if (!services || !board || !*board || wanted < 0 || wanted > MGE_SCORES_FRIENDS) return 0;
    return services->services->requestScores(board, static_cast<mge::ScoreView>(wanted), count);
}

mge_result mge_services_write_file(mge_services* services, const char* name, const void* data, size_t size) {
    if (!services || !name || (!data && size > 0)) return MGE_ERROR_INVALID_ARGUMENT;
    std::vector<std::uint8_t> bytes(size);
    if (size > 0) std::memcpy(bytes.data(), data, size);
    if (services->services->writeFile(name, bytes)) return MGE_OK;
    setLastError(std::string("mge_services_write_file: can't write ") + name);
    return MGE_ERROR;
}

const void* mge_services_read_file(mge_services* services, const char* name, size_t* out_size) {
    if (out_size) *out_size = 0;
    if (!services || !name) return nullptr;
    auto data = services->services->readFile(name);
    if (!data) return nullptr;
    const std::size_t size = data->size();
    if (out_size) *out_size = size;
    services->file = std::move(*data);
    if (size == 0) services->file.push_back(0); // Empty isn't the same as none
    return services->file.data();
}

mge_result mge_services_delete_file(mge_services* services, const char* name) {
    if (!services || !name) return MGE_ERROR_INVALID_ARGUMENT;
    return services->services->deleteFile(name) ? MGE_OK : refused("file", name);
}

int mge_services_file_count(mge_services* services) {
    if (!services) return 0;
    services->files = services->services->files();
    return static_cast<int>(services->files.size());
}

const char* mge_services_file_name(const mge_services* services, int index) {
    if (!services || index < 0 || static_cast<std::size_t>(index) >= services->files.size()) return nullptr;
    return services->files[static_cast<std::size_t>(index)].c_str();
}

void mge_services_set_presence(mge_services* services, const char* key, const char* value) {
    if (services && key) services->services->setPresence(key, text(value));
}

bool mge_services_open_overlay(mge_services* services, mge_overlay_page page) {
    const int wanted = enumValue(page);
    return services && wanted >= 0 && wanted <= MGE_OVERLAY_SETTINGS &&
           services->services->openOverlay(static_cast<mge::OverlayPage>(wanted));
}

bool mge_services_open_url(mge_services* services, const char* url) {
    return services && url && services->services->openUrl(url);
}

mge_result mge_services_sync(mge_services* services) {
    if (!services) return MGE_ERROR_INVALID_ARGUMENT;
    return services->services->sync() ? MGE_OK : MGE_ERROR;
}

bool mge_restart_through_steam(uint32_t app_id) {
    return mge::restartThroughSteam(app_id);
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)
