#pragma once

#include <mge/c/mge_c_internal.h>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <string>

// Internal: enums, structs with a struct_size and strings that come from C, or go there
namespace mge::c_impl {

    // C lets any value into an enum, but C++ may not even read one that it doesn't have
    template <typename Enum> int enumValue(const Enum& value) {
        int number = 0;
        static_assert(sizeof(number) == sizeof(value), "C enums are ints");
        std::memcpy(&number, &value, sizeof(number));
        return number;
    }

    // What the caller's struct has, over the defaults that `out` comes with
    template <typename T> bool readStruct(const T& in, T& out, const char* name) {
        if (in.struct_size < sizeof(size_t)) {
            mge::c_impl::setLastError(std::string("Invalid ") + name + ".struct_size: set it to sizeof(" +
                                      name + ")");
            return false;
        }
        std::memcpy(&out, &in, std::min(in.struct_size, sizeof(T)));
        return true;
    }

    template <typename T> mge_result writeStruct(T& full, T* out, const char* name) {
        if (out->struct_size < sizeof(size_t)) {
            mge::c_impl::setLastError(std::string("Set ") + name + ".struct_size first");
            return MGE_ERROR_INVALID_ARGUMENT;
        }
        full.struct_size = std::min(out->struct_size, sizeof(T));
        std::memcpy(out, &full, full.struct_size);
        return MGE_OK;
    }

    inline std::string text(const char* string) {
        return string ? string : "";
    }

} // namespace mge::c_impl
