/*
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

// Bridges rutlang-ai/safecpp (checked_arithmetic, byte_span, trap) into
// smallstring with zero C++ stdlib runtime dependencies, full -fno-exceptions
// compatibility, and cold-path trap checks.

#pragma once

#ifndef SMALLSTRING_MODULE_INTERFACE
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <new>
#include <stdexcept>
#endif

#if !defined(SMALLSTRING_USE_SAFECPP) && defined(RE2_USE_SAFECPP)
#define SMALLSTRING_USE_SAFECPP 1
#endif

#if !defined(SMALLSTRING_ENABLE_FMT)
#define SMALLSTRING_ENABLE_FMT 1
#endif

#if defined(SMALLSTRING_USE_SAFECPP)
#include "safecpp/byte_span.h"
#include "safecpp/checked_arithmetic.h"
#include "safecpp/integer_types.h"
#include "safecpp/trap.h"
#endif

namespace small::safe {

[[noreturn, gnu::cold, gnu::noinline]] inline void trap() noexcept {
#if defined(SMALLSTRING_USE_SAFECPP)
    SAFECPP_TRAP("smallstring invariant violation");
#elif defined(__GNUC__) || defined(__clang__)
    __builtin_trap();
#else
    std::abort();
#endif
}

[[nodiscard, gnu::always_inline]] constexpr auto checked_add_size(
    std::size_t a, std::size_t b, std::size_t* out) noexcept -> bool {
#if defined(SMALLSTRING_USE_SAFECPP)
    return !safecpp::add_overflow(a, b, out);
#elif defined(__GNUC__) || defined(__clang__)
    return !__builtin_add_overflow(a, b, out);
#else
    if (b > (std::numeric_limits<std::size_t>::max)() - a) {
        return false;
    }
    *out = a + b;
    return true;
#endif
}

[[nodiscard, gnu::always_inline]] constexpr auto checked_sub_size(
    std::size_t a, std::size_t b, std::size_t* out) noexcept -> bool {
#if defined(SMALLSTRING_USE_SAFECPP)
    return !safecpp::sub_overflow(a, b, out);
#elif defined(__GNUC__) || defined(__clang__)
    return !__builtin_sub_overflow(a, b, out);
#else
    if (b > a) {
        return false;
    }
    *out = a - b;
    return true;
#endif
}

[[nodiscard, gnu::always_inline]] constexpr auto checked_mul_size(
    std::size_t a, std::size_t b, std::size_t* out) noexcept -> bool {
#if defined(SMALLSTRING_USE_SAFECPP)
    return !safecpp::mul_overflow(a, b, out);
#elif defined(__GNUC__) || defined(__clang__)
    return !__builtin_mul_overflow(a, b, out);
#else
    if (a != 0 && b > (std::numeric_limits<std::size_t>::max)() / a) {
        return false;
    }
    *out = a * b;
    return true;
#endif
}

[[nodiscard, gnu::always_inline]] constexpr auto checked_add_u32(
    std::uint32_t a, std::uint32_t b, std::uint32_t* out) noexcept -> bool {
#if defined(SMALLSTRING_USE_SAFECPP)
    return !safecpp::add_overflow(a, b, out);
#elif defined(__GNUC__) || defined(__clang__)
    return !__builtin_add_overflow(a, b, out);
#else
    if (b > (std::numeric_limits<std::uint32_t>::max)() - a) {
        return false;
    }
    *out = a + b;
    return true;
#endif
}

[[nodiscard, gnu::always_inline]] constexpr auto checked_sub_u32(
    std::uint32_t a, std::uint32_t b, std::uint32_t* out) noexcept -> bool {
#if defined(SMALLSTRING_USE_SAFECPP)
    return !safecpp::sub_overflow(a, b, out);
#elif defined(__GNUC__) || defined(__clang__)
    return !__builtin_sub_overflow(a, b, out);
#else
    if (b > a) {
        return false;
    }
    *out = a - b;
    return true;
#endif
}

[[nodiscard, gnu::always_inline]] constexpr auto checked_add_u64(
    std::uint64_t a, std::uint64_t b, std::uint64_t* out) noexcept -> bool {
#if defined(SMALLSTRING_USE_SAFECPP)
    return !safecpp::add_overflow(a, b, out);
#elif defined(__GNUC__) || defined(__clang__)
    return !__builtin_add_overflow(a, b, out);
#else
    if (b > (std::numeric_limits<std::uint64_t>::max)() - a) {
        return false;
    }
    *out = a + b;
    return true;
#endif
}

[[nodiscard, gnu::always_inline]] constexpr auto checked_sub_u64(
    std::uint64_t a, std::uint64_t b, std::uint64_t* out) noexcept -> bool {
#if defined(SMALLSTRING_USE_SAFECPP)
    return !safecpp::sub_overflow(a, b, out);
#elif defined(__GNUC__) || defined(__clang__)
    return !__builtin_sub_overflow(a, b, out);
#else
    if (b > a) {
        return false;
    }
    *out = a - b;
    return true;
#endif
}

[[nodiscard, gnu::always_inline]] constexpr auto checked_add_or_trap(
    std::size_t a, std::size_t b) noexcept -> std::size_t {
    std::size_t out = 0;
    if (!checked_add_size(a, b, &out)) [[unlikely]] {
        trap();
    }
    return out;
}

[[nodiscard, gnu::always_inline]] constexpr auto checked_sub_or_trap(
    std::size_t a, std::size_t b) noexcept -> std::size_t {
    std::size_t out = 0;
    if (!checked_sub_size(a, b, &out)) [[unlikely]] {
        trap();
    }
    return out;
}

[[nodiscard, gnu::always_inline]] constexpr auto checked_mul_or_trap(
    std::size_t a, std::size_t b) noexcept -> std::size_t {
    std::size_t out = 0;
    if (!checked_mul_size(a, b, &out)) [[unlikely]] {
        trap();
    }
    return out;
}

[[nodiscard, gnu::always_inline]] constexpr auto checked_add_u32_or_trap(
    std::uint32_t a, std::uint32_t b) noexcept -> std::uint32_t {
    std::uint32_t out = 0;
    if (!checked_add_u32(a, b, &out)) [[unlikely]] {
        trap();
    }
    return out;
}

[[nodiscard, gnu::always_inline]] constexpr auto checked_sub_u32_or_trap(
    std::uint32_t a, std::uint32_t b) noexcept -> std::uint32_t {
    std::uint32_t out = 0;
    if (!checked_sub_u32(a, b, &out)) [[unlikely]] {
        trap();
    }
    return out;
}

template <typename To, typename From>
[[nodiscard, gnu::always_inline]] constexpr auto try_narrow(From value, To* out) noexcept -> bool {
#if defined(SMALLSTRING_USE_SAFECPP)
    return !safecpp::add_overflow(value, To{0}, out);
#elif defined(__GNUC__) || defined(__clang__)
    return !__builtin_add_overflow(value, To{0}, out);
#else
    if constexpr (std::is_signed_v<From> && std::is_unsigned_v<To>) {
        if (value < 0) {
            return false;
        }
    }
    const auto candidate = To(value);
    if (From(candidate) != value) {
        return false;
    }
    if constexpr (std::is_signed_v<From> != std::is_signed_v<To>) {
        if ((value < 0) != (candidate < 0)) {
            return false;
        }
    }
    *out = candidate;
    return true;
#endif
}

template <typename To, typename From>
[[nodiscard, gnu::always_inline]] constexpr auto narrow_or_trap(From value) noexcept -> To {
    To out = 0;
    if (!try_narrow<To>(value, &out)) [[unlikely]] {
        trap();
    }
    return out;
}

[[nodiscard, gnu::always_inline]] constexpr auto widen_size(std::uint32_t v) noexcept -> std::size_t {
    return v;
}

[[nodiscard, gnu::always_inline]] constexpr auto scale_capacity(
    std::size_t size, float growth, std::size_t max_cap) noexcept -> std::size_t {
    if (size >= max_cap || growth <= 1.0F) {
        return size < max_cap ? size : max_cap;
    }
    if (growth == 1.5F) {
        std::size_t out = max_cap;
        if (!checked_add_size(size, size >> 1U, &out) || out > max_cap) {
            return max_cap;
        }
        return out;
    }
    if (growth == 2.0F) {
        std::size_t out = max_cap;
        if (!checked_mul_size(size, std::size_t{2}, &out) || out > max_cap) {
            return max_cap;
        }
        return out;
    }
    const double g = growth;
    const double scaled_growth = g * 256.0;
    if (scaled_growth >= 65536.0) {
        return max_cap;
    }
    std::uint32_t lo = 256U;
    std::uint32_t hi = 65536U;
    for (std::uint32_t step = 0U; step < 16U; ++step) {
        const std::uint32_t diff = checked_sub_u32_or_trap(hi, lo);
        const std::uint32_t half = checked_add_u32_or_trap(diff, 1U) >> 1U;
        const std::uint32_t mid = checked_add_u32_or_trap(lo, half);
        const double d_mid = mid;
        if (d_mid <= scaled_growth) {
            lo = mid;
        } else {
            hi = checked_sub_u32_or_trap(mid, 1U);
        }
    }
    const std::size_t factor = lo;
    const std::size_t q = size >> 8U;
    const std::size_t r = size & 255U;
    std::size_t hi_part = 0;
    std::size_t lo_part = 0;
    std::size_t total = max_cap;
    if (!checked_mul_size(q, factor, &hi_part) || !checked_mul_size(r, factor, &lo_part) ||
        !checked_add_size(hi_part, lo_part >> 8U, &total) || total > max_cap) {
        return max_cap;
    }
    return total < size ? size : total;
}

template <typename T>
[[nodiscard, gnu::always_inline]] constexpr auto checked_ptr_diff(
    const T* last, const T* first) noexcept -> std::size_t {
    const std::ptrdiff_t diff = last - first;
    return narrow_or_trap<std::size_t>(diff);
}

[[nodiscard, gnu::always_inline]] inline auto checked_alloc(void* ptr) noexcept -> void* {
    if (ptr == nullptr) [[unlikely]] {
        trap();
    }
    return ptr;
}

}  // namespace small::safe

#if defined(SMALLSTRING_USE_SAFECPP)
#define SMALLSTRING_CHECK(cond)                                    \
    do {                                                           \
        if (!(cond)) [[unlikely]] {                                \
            SAFECPP_TRAP("smallstring check failed: %s", #cond);   \
        }                                                          \
    } while (0)
#else
#define SMALLSTRING_CHECK(cond) assert((cond))
#endif

#if defined(__cpp_exceptions)
#define SMALLSTRING_THROW_BAD_ALLOC() throw std::bad_alloc()
#define SMALLSTRING_THROW_OUT_OF_RANGE(msg) throw std::out_of_range(msg)
#define SMALLSTRING_THROW_LENGTH_ERROR(msg) throw std::length_error(msg)
#define SMALLSTRING_THROW_LOGIC_ERROR(msg) throw std::logic_error(msg)
#define SMALLSTRING_THROW_INVALID_ARGUMENT(msg) throw std::invalid_argument(msg)
#else
#define SMALLSTRING_THROW_BAD_ALLOC() ::small::safe::trap()
#define SMALLSTRING_THROW_OUT_OF_RANGE(msg) ::small::safe::trap()
#define SMALLSTRING_THROW_LENGTH_ERROR(msg) ::small::safe::trap()
#define SMALLSTRING_THROW_LOGIC_ERROR(msg) ::small::safe::trap()
#define SMALLSTRING_THROW_INVALID_ARGUMENT(msg) ::small::safe::trap()
#endif
