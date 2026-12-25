#include <mge/core/ecs/SystemAccess.h>

#include <algorithm>
#include <cstdint>

namespace mge {

    SystemAccess& SystemAccess::readsRuntime(ComponentTypeId type) {
        m_reads.push_back({Kind::RuntimeComponent, type});
        return *this;
    }

    SystemAccess& SystemAccess::writesRuntime(ComponentTypeId type) {
        m_writes.push_back({Kind::RuntimeComponent, type});
        return *this;
    }

    SystemAccess& SystemAccess::readsShared(const void* object) {
        m_reads.push_back({Kind::Shared, reinterpret_cast<std::uintptr_t>(object)});
        return *this;
    }

    SystemAccess& SystemAccess::writesShared(const void* object) {
        m_writes.push_back({Kind::Shared, reinterpret_cast<std::uintptr_t>(object)});
        return *this;
    }

    bool SystemAccess::contains(const Items& items, const Item& item) {
        return std::any_of(items.begin(), items.end(), [&item](const Item& other) {
            return other.kind == item.kind && other.id == item.id;
        });
    }

    bool SystemAccess::conflictsWith(const SystemAccess& other) const {
        const auto anyIn = [](const Items& a, const Items& b) {
            return std::any_of(a.begin(), a.end(), [&b](const Item& item) { return contains(b, item); });
        };
        return anyIn(m_writes, other.m_writes) || anyIn(m_writes, other.m_reads) ||
               anyIn(m_reads, other.m_writes);
    }

    bool SystemAccess::allows(Kind kind, std::size_t id, bool write) const {
        return contains(m_writes, {kind, id}) || (!write && contains(m_reads, {kind, id}));
    }
}
