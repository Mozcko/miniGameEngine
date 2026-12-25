#pragma once

#include <atomic>
#include <cstdint>
#include <type_traits>

namespace mge {

    // Where a Profiler keeps a scope's name (#500). Kept next to a scope that runs again and again, so that
    // its name is looked up only the first time. MGE_PROFILE_SCOPE makes one for every literal; for a name
    // built at run time, keep one with it and use MGE_PROFILE_SCOPE_AT.
    class ProfileSite {
    public:
        constexpr ProfileSite() = default;
        // A copy may stand for another name: it is looked up again
        ProfileSite(const ProfileSite&) {}
        ProfileSite& operator=(const ProfileSite&) {
            m_entry.store(0, std::memory_order_relaxed);
            return *this;
        }

    private:
        friend class Profiler;
        std::atomic<std::uint64_t> m_entry{0}; // The profiler's id, then the entry's index (32 bits each)
    };

    // String literals are the only names whose text can't change between two runs of a scope
    template <typename Name>
    constexpr bool kIsProfileLiteral =
        std::is_array_v<std::remove_reference_t<Name>> && std::is_const_v<std::remove_reference_t<Name>>;
}
