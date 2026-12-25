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

#pragma once

// Internal header included by smallstring.hpp (also module-owned when SMALLSTRING_MODULE_INTERFACE is set).
// Defines shared primitives and the 16-byte 2-state Pure-SSO core/buffer (`malloc_core`, `pmr_core`,
// `small_string_buffer`).

namespace small {
#ifndef Assert
#define Assert(condition, message) assert((condition) && (message))
#endif

namespace detail {
inline constexpr uint64_t kMinAlignSize = 8;

template <uint64_t N>
[[gnu::always_inline]] constexpr auto AlignUpTo(uint64_t n) noexcept -> uint64_t {
    static_assert((N & (N - 1)) == 0, "AlignUpToN, N is power of 2");
    static_assert(N >= kMinAlignSize, "AlignUpToN, N should be more than 8");
    uint64_t sum = 0;
    if (!safe::checked_add_u64(n, N - 1, &sum)) [[unlikely]] {
        safe::trap();
    }
    return sum & ~uint64_t{N - 1U};
}

inline constexpr uint64_t kLowByteMask[9] = {
    0x0000000000000000ULL,
    0x00000000000000FFULL,
    0x000000000000FFFFULL,
    0x0000000000FFFFFFULL,
    0x00000000FFFFFFFFULL,
    0x000000FFFFFFFFFFULL,
    0x0000FFFFFFFFFFFFULL,
    0x00FFFFFFFFFFFFFFULL,
    0xFFFFFFFFFFFFFFFFULL,
};

inline constexpr uint8_t kCompareShift[16] = {
    0, 56, 48, 40, 32, 24, 16, 8,
    0, 56, 48, 40, 32, 24, 16, 8,
};

template <typename T>
[[nodiscard, gnu::always_inline]] constexpr auto min_val(T a, T b) noexcept -> T {
    return a < b ? a : b;
}

template <typename T>
[[nodiscard, gnu::always_inline]] constexpr auto max_val(T a, T b) noexcept -> T {
    return a > b ? a : b;
}

template <typename InputIt, typename OutputIt>
constexpr auto copy_range(InputIt first, InputIt last, OutputIt out) -> OutputIt {
    if constexpr (std::is_pointer_v<InputIt> && std::is_pointer_v<OutputIt> &&
                  std::is_same_v<std::remove_cv_t<std::remove_pointer_t<InputIt>>,
                                 std::remove_cv_t<std::remove_pointer_t<OutputIt>>> &&
                  std::is_trivially_copyable_v<std::remove_pointer_t<OutputIt>>) {
        const auto n = safe::checked_ptr_diff(last, first);
        if (n > 0) {
            std::memmove(out, first, n * sizeof(*out));
        }
        return out + n;
    }
    using OutVal = std::remove_reference_t<decltype(*out)>;
    using InVal = std::remove_cvref_t<decltype(*first)>;
    for (; first != last; ++first, ++out) {
        if constexpr (std::is_same_v<InVal, OutVal>) {
            *out = *first;
        } else if constexpr (std::is_same_v<OutVal, char> && sizeof(InVal) == 1 && std::is_integral_v<InVal>) {
            const int byte_val = *first;
            *out = std::char_traits<char>::to_char_type(byte_val);
        } else if constexpr (std::is_same_v<InVal, char> && sizeof(OutVal) == 1 && std::is_unsigned_v<OutVal>) {
            *out = safe::narrow_or_trap<OutVal>(std::char_traits<char>::to_int_type(*first));
        } else {
            *out = safe::narrow_or_trap<OutVal>(*first);
        }
    }
    return out;
}
}  // namespace detail

using detail::AlignUpTo;
using detail::kMinAlignSize;

template <typename S>
struct capacity_and_size
{
    S capacity;
    S size;
};

static_assert(sizeof(capacity_and_size<uint32_t>) == 8);

// ============================================================================
// 16-byte 2-State Pure-SSO Core & Buffer (`malloc_core`, `pmr_core`, `small_string_buffer`)
//
// Layout (little-endian, sizeof == 16, alignof == 8):
//   Inline   (byte[15] bit 7 == 0): [Char data[15]][size:7 | 0:1]
//     - 14 bytes inline (NullTerminated = true) or 15 bytes inline (NullTerminated = false).
//   External (byte[15] bit 7 == 1): [Char* ptr (8B)][uint32_t size (4B)][cap:31 | 1:1 (4B)]
//     - Full 64-bit pointer, zero heap header, inline 31-bit capacity (~2 GiB), no COW.
//     - Single-byte `is_external()` read at offset 15 avoids x86-64 store-to-load forwarding stalls.
// ============================================================================

template <typename Char, bool NullTerminated>
struct malloc_core
{
    static_assert(sizeof(Char) == 1, "16-byte malloc_core currently supports 1-byte character types");
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
    static_assert(false, "16-byte malloc_core requires little-endian byte order");
#endif

    using size_type = std::uint32_t;
    using use_std_allocator = std::true_type;

    static constexpr uint32_t kExternalFlag32 = uint32_t{1} << 31U;
    static constexpr uint32_t kCapacityMask32 = kExternalFlag32 - 1U;
    static constexpr uint32_t kMaxSize = kCapacityMask32 - (NullTerminated ? 1U : 0U);

    // 4-byte bounded size in [0, kCapacityMask32] (exact 31-bit mask domain), so
    // ext_capacity_range() proves bounds with zero runtime branches/traps.
    using bounded_size_type = safe::range_u32<0, uint64_t{kCapacityMask32} + 1ULL>;
    static_assert(sizeof(bounded_size_type) == 4, "bounded_size_type must be 4 bytes");
    static_assert(std::is_trivially_copyable_v<bounded_size_type>);

    struct internal_core
    {
        Char data[15];
        uint8_t size_and_flag;  // bit 7 == 0, bits 0..6 == size (0..15)
    };
    static_assert(sizeof(internal_core) == 16);

    struct external_core
    {
        Char* ptr;
        bounded_size_type size;  // 4B range_u32 in [0, max_size()], always <= ext_capacity()
        uint32_t cap_and_flag;   // bit 31 == 1, bits 0..30 == usable capacity
    };
    static_assert(sizeof(external_core) == 16);

    union
    {
        uint64_t words[2];
        uint8_t bytes[16];
        internal_core inl;
        external_core ext;
    };

    consteval static inline auto internal_buffer_size() noexcept -> size_type {
        return NullTerminated ? 14U : 15U;
    }

    consteval static inline auto max_size() noexcept -> size_type { return kMaxSize; }

    [[nodiscard, gnu::always_inline]] auto is_external() const noexcept -> bool {
        return bytes[15] >= 0x80U;
    }

    [[nodiscard, gnu::always_inline]] auto is_inline() const noexcept -> bool {
        return !is_external();
    }

    [[nodiscard, gnu::always_inline]] auto ext_capacity() const noexcept -> size_type {
        return ext.cap_and_flag & kCapacityMask32;
    }

    [[nodiscard, gnu::always_inline]] auto ext_capacity_range() const noexcept -> bounded_size_type {
        return safe::range_from_masked_u32<kCapacityMask32>(ext.cap_and_flag);
    }

    [[nodiscard, gnu::always_inline]] auto ext_size() const noexcept -> size_type {
        return ext.size.template to<uint32_t>();
    }

    [[nodiscard, gnu::always_inline]] auto begin_ptr() noexcept -> Char* {
        return is_external() ? ext.ptr : inl.data;
    }

    [[nodiscard, gnu::always_inline]] auto begin_ptr() const noexcept -> const Char* {
        return is_external() ? ext.ptr : inl.data;
    }

    [[nodiscard, gnu::always_inline]] auto end_ptr() noexcept -> Char* {
        return is_external() ? (ext.ptr + ext_size()) : (inl.data + inl.size_and_flag);
    }

    [[nodiscard, gnu::always_inline]] auto end_ptr() const noexcept -> const Char* {
        return is_external() ? (ext.ptr + ext_size()) : (inl.data + inl.size_and_flag);
    }

    [[nodiscard, gnu::always_inline]] auto size() const noexcept -> size_type {
        const size_type inl_sz = inl.size_and_flag;
        return is_external() ? ext_size() : inl_sz;
    }

    [[nodiscard, gnu::always_inline]] auto capacity() const noexcept -> size_type {
        return is_external() ? ext_capacity() : internal_buffer_size();
    }

    [[nodiscard, gnu::always_inline]] auto has_spare_capacity(size_type add) const noexcept -> bool {
        if (is_external()) {
            return (ext.size + safe::range_from_u32(add)) <= ext_capacity_range();
        }
        return (safe::range_from_u32(inl.size_and_flag) + safe::range_from_u32(add)) <=
               safe::range_from_u32(internal_buffer_size());
    }

    [[nodiscard, gnu::always_inline]] auto get_capacity_and_size() const noexcept -> capacity_and_size<size_type> {
        if (is_external()) {
            return {.capacity = ext_capacity(), .size = ext_size()};
        }
        return {.capacity = internal_buffer_size(), .size = inl.size_and_flag};
    }

    [[nodiscard, gnu::always_inline]] auto get_string_view() const noexcept -> std::basic_string_view<Char> {
        if (is_external()) {
            return {ext.ptr, ext_size()};
        }
        return {inl.data, inl.size_and_flag};
    }

    [[gnu::always_inline]] void set_internal_size(size_type sz) noexcept {
        Assert(sz <= internal_buffer_size(), "internal size out of range");
        bytes[15] = safe::narrow_or_trap<uint8_t>(sz);
        if constexpr (NullTerminated) {
            if (sz <= internal_buffer_size()) [[likely]] {
                inl.data[sz] = '\0';
            }
        }
    }

    [[gnu::always_inline]] void set_external_size(size_type new_size) noexcept {
        safe::set_range_u32_at_most_or_trap(ext.size, new_size, ext_capacity_range());
    }

    [[gnu::always_inline]] void set_external(Char* p, size_type sz, size_type cap) noexcept {
        ext.ptr = p;
        ext.cap_and_flag = cap | kExternalFlag32;
        set_external_size(sz);
        if constexpr (NullTerminated) {
            p[sz] = '\0';
        }
    }

    [[gnu::always_inline]] void set_size_and_term(size_type new_size) noexcept {
        if (is_external()) {
            set_external_size(new_size);
            if constexpr (NullTerminated) {
                ext.ptr[new_size] = '\0';
            }
        } else {
            set_internal_size(new_size);
        }
    }

    [[gnu::always_inline]] void clear_and_term() noexcept {
        if (is_external()) {
            ext.size = bounded_size_type{};
            if constexpr (NullTerminated) {
                ext.ptr[0] = '\0';
            }
        } else {
            bytes[15] = 0U;
            if constexpr (NullTerminated) {
                inl.data[0] = '\0';
            }
        }
    }

    [[gnu::always_inline]] void increase_size_and_term(size_type delta) noexcept {
        if (is_external()) {
            const auto next = ext.size + safe::range_from_u32(delta);
            if (!ext.size.try_set_at_most(next, ext_capacity_range())) [[unlikely]] {
                safe::trap();
            }
            if constexpr (NullTerminated) {
                ext.ptr[ext_size()] = '\0';
            }
        } else {
            const auto next = safe::range_from_u32(inl.size_and_flag) + safe::range_from_u32(delta);
            safe::range_u32<0, 16> inl_next;
            if (!inl_next.try_set_at_most(next, safe::range_from_masked_u32<15U>(internal_buffer_size()))) [[unlikely]] {
                safe::trap();
            }
            set_internal_size(inl_next.template to<size_type>());
        }
    }

    [[gnu::always_inline]] void decrease_size_and_term(size_type delta) noexcept {
        if (is_external()) {
            const auto next = ext.size - safe::range_from_u32(delta);
            if (!ext.size.try_set(next.value())) [[unlikely]] {
                safe::trap();
            }
            if constexpr (NullTerminated) {
                ext.ptr[ext_size()] = '\0';
            }
        } else {
            uint32_t next = 0;
            if (!safe::try_bounded_sub(inl.size_and_flag, delta, &next)) [[unlikely]] {
                safe::trap();
            }
            set_internal_size(next);
        }
    }

    [[gnu::always_inline]] void pop_back_and_term() noexcept {
        if (is_external()) {
            if (!ext.size.try_decrement()) [[unlikely]] {
                safe::trap();
            }
            if constexpr (NullTerminated) {
                ext.ptr[ext_size()] = '\0';
            }
        } else {
            auto inl_sz = safe::range_from_u32(inl.size_and_flag);
            if (!inl_sz.try_decrement()) [[unlikely]] {
                safe::trap();
            }
            const size_type next = inl_sz.template to<size_type>();
            bytes[15] = safe::narrow_or_trap<uint8_t>(next);
            if constexpr (NullTerminated) {
                inl.data[next] = '\0';
            }
        }
    }

    auto swap(malloc_core& other) noexcept -> void {
        std::swap(words[0], other.words[0]);
        std::swap(words[1], other.words[1]);
    }

    constexpr malloc_core([[maybe_unused]] const std::allocator<Char>& unused = std::allocator<Char>{}) noexcept
        : words{0, 0} {}

    constexpr malloc_core(const malloc_core& other) noexcept : words{other.words[0], other.words[1]} {}

    constexpr malloc_core(const malloc_core& other, [[maybe_unused]] const std::allocator<Char>& unused) noexcept
        : words{other.words[0], other.words[1]} {}

    constexpr malloc_core(malloc_core&& gone) noexcept
        : words{std::exchange(gone.words[0], 0), std::exchange(gone.words[1], 0)} {}

    ~malloc_core() = default;
    auto operator=(const malloc_core& other) -> malloc_core& = delete;
    auto operator=(malloc_core&& other) noexcept -> malloc_core& = delete;
};  // struct malloc_core

static_assert(sizeof(malloc_core<char, true>) == 16, "16-byte malloc_core must be 16 bytes");
static_assert(sizeof(malloc_core<char, false>) == 16, "16-byte malloc_core must be 16 bytes");

template <typename Char, bool NullTerminated>
struct pmr_core : public malloc_core<Char, NullTerminated>
{
    std::pmr::polymorphic_allocator<Char> pmr_allocator = {};
    using use_std_allocator = std::false_type;

    auto swap(pmr_core& other) noexcept -> void {
        Assert(pmr_allocator.resource() == other.pmr_allocator.resource(), "the swap's 2 allocator is not the same");
        malloc_core<Char, NullTerminated>::swap(other);
    }

    constexpr pmr_core(const std::pmr::polymorphic_allocator<Char>& allocator) noexcept
        : malloc_core<Char, NullTerminated>(), pmr_allocator(allocator) {}

    constexpr pmr_core() noexcept = delete;

    constexpr pmr_core(const pmr_core& other) noexcept
        : malloc_core<Char, NullTerminated>(other), pmr_allocator(other.pmr_allocator) {}

    constexpr pmr_core(const pmr_core& other, const std::pmr::polymorphic_allocator<Char>& allocator) noexcept
        : malloc_core<Char, NullTerminated>(other), pmr_allocator(allocator) {}

    constexpr pmr_core(pmr_core&& gone) noexcept
        : malloc_core<Char, NullTerminated>(std::move(gone)), pmr_allocator(gone.pmr_allocator) {}

    ~pmr_core() = default;
    auto operator=(const pmr_core& other) -> pmr_core& = delete;
    auto operator=(pmr_core&& other) noexcept -> pmr_core& = delete;
};  // struct pmr_core

static_assert(sizeof(pmr_core<char, true>) == 24, "16-byte pmr_core must be 24 bytes");

template <typename Char, template <typename, bool> typename Core, class Traits, class Allocator, bool NullTerminated,
          float Growth = 1.5F>
class small_string_buffer
{
   protected:
    using value_type = typename Traits::char_type;
    using traits_type = Traits;
    using allocator_type = Allocator;
    using size_type = std::uint32_t;
    using difference_type = typename std::allocator_traits<Allocator>::difference_type;
    using reference = typename std::allocator_traits<Allocator>::value_type&;
    using const_reference = const typename std::allocator_traits<Allocator>::value_type&;
    using pointer = typename std::allocator_traits<Allocator>::pointer;
    using const_pointer = const typename std::allocator_traits<Allocator>::const_pointer;
    using iterator = Char*;
    using const_iterator = const Char*;
    using reverse_iterator = std::reverse_iterator<iterator>;
    using const_reverse_iterator = std::reverse_iterator<const_iterator>;

    constexpr static size_t npos = std::numeric_limits<size_type>::max();
    using core_type = Core<Char, NullTerminated>;

   private:
    core_type _core;

    [[nodiscard]] auto check_the_allocator() const -> bool {
        if constexpr (core_type::use_std_allocator::value) {
            return true;
        } else {
            return _core.pmr_allocator != std::pmr::polymorphic_allocator<Char>{};
        }
    }

    [[noreturn, gnu::noinline]] static void throw_bad_alloc() { SMALLSTRING_THROW_BAD_ALLOC(); }

    [[noreturn, gnu::noinline]] static void throw_length_error() {
        SMALLSTRING_THROW_LENGTH_ERROR("basic_small_string exceeds max capacity");
    }

    [[nodiscard, gnu::always_inline]] auto allocate_external(size_type usable_cap) -> Char* {
        const size_t alloc_bytes = safe::checked_add_or_trap(usable_cap, size_t{NullTerminated ? 1U : 0U});
        if constexpr (core_type::use_std_allocator::value) {
            void* p = std::malloc(alloc_bytes);
            if (p == nullptr) [[unlikely]] {
                throw_bad_alloc();
            }
            return reinterpret_cast<Char*>(p);
        } else {
            return _core.pmr_allocator.allocate(alloc_bytes);
        }
    }

    [[gnu::noinline]] void deallocate_external(Char* ptr, size_type usable_cap) noexcept {
        if constexpr (core_type::use_std_allocator::value) {
            std::free(ptr);
        } else {
            const size_t alloc_bytes = safe::checked_add_or_trap(usable_cap, size_t{NullTerminated ? 1U : 0U});
            _core.pmr_allocator.deallocate(ptr, alloc_bytes);
        }
    }

   protected:
    [[nodiscard, gnu::always_inline]] static constexpr auto round_external_cap(size_t required) -> size_type {
        constexpr size_type kMaxCap = core_type::max_size();
        safe::range_u32<0, uint64_t{kMaxCap} + 1ULL> req_r;
        if (!req_r.try_set(required)) [[unlikely]] {
            throw_length_error();
        }
        const auto with_nul = req_r + safe::range_from_u32(NullTerminated ? 1U : 0U);
        const uint64_t total = detail::AlignUpTo<8>(safe::narrow_or_trap<uint64_t>(with_nul.value()));
        uint32_t usable = kMaxCap;
        if (total <= kMaxCap) {
            const auto total_r = safe::range_from_u32(safe::narrow_or_trap<uint32_t>(total));
            const auto diff = total_r - safe::range_from_u32(NullTerminated ? 1U : 0U);
            safe::range_u32<0> usable_r;
            if (usable_r.try_set(diff.value())) {
                usable = detail::min_val(usable_r.template to<size_type>(), kMaxCap);
            }
        }
        return usable;
    }

    [[nodiscard, gnu::always_inline]] static constexpr auto calculate_grown_capacity(
        size_t required, float growth = Growth) -> size_type {
        if (required <= core_type::internal_buffer_size()) {
            return core_type::internal_buffer_size();
        }
        constexpr size_t kMaxCap = core_type::max_size();
        const size_t target = safe::scale_capacity(required, growth, kMaxCap);
        return round_external_cap(detail::max_val(required, target));
    }

    [[gnu::always_inline]] constexpr inline void initial_allocate(size_t new_string_size) {
        if (new_string_size <= core_type::internal_buffer_size()) {
            _core.set_internal_size(safe::narrow_or_trap<size_type>(new_string_size));
            return;
        }
        const size_type cap = round_external_cap(new_string_size);
        Char* p = allocate_external(cap);
        _core.set_external(p, safe::narrow_or_trap<size_type>(new_string_size), cap);
    }

    [[gnu::noinline]] void grow_for_append(size_type add_count) {
        const bool was_ext = _core.is_external();
        const size_type inl_sz = _core.inl.size_and_flag;
        const size_type old_size = was_ext ? _core.ext_size() : inl_sz;
        const size_t needed = safe::checked_add_or_trap(old_size, add_count);
        constexpr size_t kMaxCap = core_type::max_size();
        if (needed > kMaxCap) [[unlikely]] {
            throw_length_error();
        }
        const size_t cur_cap =
          was_ext ? safe::widen_size(_core.ext_capacity()) : safe::widen_size(core_type::internal_buffer_size());
        const size_t grown = safe::scale_capacity(cur_cap, Growth, kMaxCap);
        const size_t target = detail::min_val<size_t>(detail::max_val(needed, grown), kMaxCap);
        const size_type new_cap = round_external_cap(target);
        Char* new_ptr = allocate_external(new_cap);
        if (old_size > 0) [[likely]] {
            std::memcpy(new_ptr, was_ext ? _core.ext.ptr : _core.inl.data, old_size);
        }
        if constexpr (NullTerminated) {
            new_ptr[old_size] = '\0';
        }
        if (was_ext) {
            deallocate_external(_core.ext.ptr, _core.ext_capacity());
        }
        _core.ext.ptr = new_ptr;
        _core.ext.cap_and_flag = new_cap | core_type::kExternalFlag32;
        _core.set_external_size(old_size);
    }

    [[gnu::always_inline]] void allocate_more(size_type new_append_size) {
        if (_core.has_spare_capacity(new_append_size)) [[likely]] {
            return;
        }
        grow_for_append(new_append_size);
    }

    [[nodiscard, gnu::always_inline]] auto prepare_append(size_type count) -> Char* {
        if (_core.is_external()) {
            const size_type old_size = _core.ext_size();
            const auto next = _core.ext.size + safe::range_from_u32(count);
            if (_core.ext.size.try_set_at_most(next, _core.ext_capacity_range())) [[likely]] {
                Char* dst = _core.ext.ptr + old_size;
                if constexpr (NullTerminated) {
                    dst[count] = '\0';
                }
                return dst;
            }
        } else {
            const size_type old_size = _core.inl.size_and_flag;
            const size_t next_size = safe::checked_add_or_trap(old_size, count);
            if (next_size <= core_type::internal_buffer_size()) [[likely]] {
                _core.inl.size_and_flag = safe::narrow_or_trap<uint8_t>(next_size);
                Char* dst = _core.inl.data + old_size;
                if constexpr (NullTerminated) {
                    dst[count] = '\0';
                }
                return dst;
            }
        }
        grow_for_append(count);
        const size_type old_size = _core.ext_size();
        const auto next = _core.ext.size + safe::range_from_u32(count);
        if (!_core.ext.size.try_set_at_most(next, _core.ext_capacity_range())) [[unlikely]] {
            safe::trap();
        }
        Char* dst = _core.ext.ptr + old_size;
        if constexpr (NullTerminated) {
            dst[count] = '\0';
        }
        return dst;
    }

   public:
    template <bool PreserveData = true>
    constexpr void reserve_capacity(size_type new_cap) {
        const bool was_ext = _core.is_external();
        const size_type old_cap = was_ext ? _core.ext_capacity() : core_type::internal_buffer_size();
        const size_type inl_sz = _core.inl.size_and_flag;
        const size_type old_size = was_ext ? _core.ext_size() : inl_sz;
        if (new_cap > old_cap) [[likely]] {
            const size_type cap = round_external_cap(new_cap);
            Char* new_ptr = allocate_external(cap);
            if constexpr (PreserveData) {
                if (old_size > 0) [[likely]] {
                    std::memcpy(new_ptr, was_ext ? _core.ext.ptr : _core.inl.data, old_size);
                }
                if constexpr (NullTerminated) {
                    new_ptr[old_size] = '\0';
                }
            }
            if (was_ext) {
                deallocate_external(_core.ext.ptr, old_cap);
            }
            _core.ext.ptr = new_ptr;
            _core.ext.cap_and_flag = cap | core_type::kExternalFlag32;
            _core.set_external_size(old_size);
        }
    }

    constexpr void shrink_to_fit() {
        if (!_core.is_external()) {
            return;
        }
        const size_type sz = _core.ext_size();
        const size_type old_cap = _core.ext_capacity();
        if (sz <= core_type::internal_buffer_size()) {
            Char* old_ptr = _core.ext.ptr;
            if (sz > 0) [[likely]] {
                std::memcpy(_core.inl.data, old_ptr, sz);
            }
            _core.set_internal_size(sz);
            deallocate_external(old_ptr, old_cap);
            return;
        }
        const size_type best_cap = round_external_cap(sz);
        if (best_cap < old_cap) {
            Char* new_ptr = allocate_external(best_cap);
            std::memcpy(new_ptr, _core.ext.ptr, sz);
            Char* old_ptr = _core.ext.ptr;
            _core.set_external(new_ptr, sz, best_cap);
            deallocate_external(old_ptr, old_cap);
        }
    }

    constexpr void move_assign(small_string_buffer&& other) noexcept {
        if (_core.is_external()) {
            deallocate_external(_core.ext.ptr, _core.ext_capacity());
        }
        _core.words[0] = std::exchange(other._core.words[0], 0);
        _core.words[1] = std::exchange(other._core.words[1], 0);
        if constexpr (!core_type::use_std_allocator::value) {
            using pmr_alloc_t = std::pmr::polymorphic_allocator<Char>;
            _core.pmr_allocator.~pmr_alloc_t();
            ::new (&_core.pmr_allocator) pmr_alloc_t(other._core.pmr_allocator);
        }
    }

    [[nodiscard, gnu::always_inline]] auto is_inline() const noexcept -> bool { return _core.is_inline(); }
    [[nodiscard, gnu::always_inline]] auto is_external() const noexcept -> bool { return _core.is_external(); }
    [[nodiscard, gnu::always_inline]] auto has_spare_capacity(size_type add) const noexcept -> bool {
        return _core.has_spare_capacity(add);
    }

    [[nodiscard, gnu::always_inline]] auto get_capacity_and_size() const noexcept -> capacity_and_size<size_type> {
        return _core.get_capacity_and_size();
    }

    [[gnu::always_inline]] inline void clear_buffer() noexcept { _core.clear_and_term(); }
    [[gnu::always_inline]] inline void pop_back_one() noexcept { _core.pop_back_and_term(); }
    [[gnu::always_inline]] inline void increase_size(size_type delta) noexcept { _core.increase_size_and_term(delta); }
    [[gnu::always_inline]] inline void set_size(size_type new_size) noexcept { _core.set_size_and_term(new_size); }
    [[gnu::always_inline]] inline void decrease_size(size_type delta) noexcept { _core.decrease_size_and_term(delta); }

    constexpr small_string_buffer([[maybe_unused]] const Allocator& allocator) noexcept : _core{allocator} {
#ifdef SMALL_STD_PMR_CHECK
        if constexpr (not core_type::use_std_allocator::value) {
            Assert(check_the_allocator(), "the pmr default allocator is not allowed to be used in small_string");
        }
#endif
    }

    constexpr small_string_buffer(const small_string_buffer& other) = delete;
    constexpr small_string_buffer(const small_string_buffer& other,
                                  [[maybe_unused]] const Allocator& allocator) = delete;
    constexpr small_string_buffer(small_string_buffer&& other) noexcept = delete;

    constexpr small_string_buffer(small_string_buffer&& other, [[maybe_unused]] const Allocator& /*unused*/) noexcept
        : _core(std::move(other._core)) {
#ifdef SMALL_STD_PMR_CHECK
        Assert(check_the_allocator(), "the pmr default allocator is not allowed to be used in small_string");
#endif
    }

    ~small_string_buffer() noexcept {
        if (_core.is_external()) {
            deallocate_external(_core.ext.ptr, _core.ext_capacity());
        }
    }

    constexpr auto swap(small_string_buffer& other) noexcept -> void { _core.swap(other._core); }
    constexpr auto operator=(const small_string_buffer& other) noexcept = delete;
    constexpr auto operator=(small_string_buffer&& other) noexcept = delete;

    // Fast path for inline assignment without decoding capacity, data and size separately.
    // memmove preserves self-overlapping assignment.
    [[gnu::always_inline]] bool assign_inline(const Char* source, size_type count) noexcept {
        if (count > core_type::internal_buffer_size() || _core.is_external()) {
            return false;
        }
        if (count != 0) {
            std::memmove(_core.inl.data, source, count);
        }
        _core.set_internal_size(count);
        return true;
    }

    [[nodiscard, gnu::always_inline]] constexpr auto get_buffer() noexcept -> Char* { return _core.begin_ptr(); }

    [[nodiscard, gnu::always_inline]] constexpr auto get_buffer() const noexcept -> const Char* {
        return _core.begin_ptr();
    }

    [[nodiscard, gnu::always_inline]] constexpr auto end() noexcept -> Char* { return _core.end_ptr(); }
    [[nodiscard, gnu::always_inline]] constexpr auto end() const noexcept -> const Char* { return _core.end_ptr(); }
    [[nodiscard, gnu::always_inline]] constexpr auto size() const noexcept -> size_type { return _core.size(); }
    [[nodiscard, gnu::always_inline]] constexpr auto capacity() const noexcept -> size_type { return _core.capacity(); }

    [[nodiscard]] constexpr auto get_allocator() const -> Allocator {
        if constexpr (core_type::use_std_allocator::value) {
            return Allocator();
        } else {
            return _core.pmr_allocator;
        }
    }

    [[gnu::always_inline]] constexpr void init_from_bytes(const Char* s, size_t count) {
        if (count <= core_type::internal_buffer_size()) {
            _core.set_internal_size(safe::narrow_or_trap<size_type>(count));
            if (count > 0) [[likely]] {
                std::memcpy(_core.inl.data, s, count);
            }
            return;
        }
        const size_type cap = round_external_cap(count);
        Char* p = allocate_external(cap);
        std::memcpy(p, s, count);
        _core.set_external(p, safe::narrow_or_trap<size_type>(count), cap);
    }

    [[gnu::always_inline]] constexpr void init_fill(size_t count, Char ch) {
        if (count <= core_type::internal_buffer_size()) {
            _core.set_internal_size(safe::narrow_or_trap<size_type>(count));
            if (count > 0) [[likely]] {
                std::memset(_core.inl.data, ch, count);
            }
            return;
        }
        const size_type cap = round_external_cap(count);
        Char* p = allocate_external(cap);
        std::memset(p, ch, count);
        _core.set_external(p, safe::narrow_or_trap<size_type>(count), cap);
    }

    [[gnu::always_inline]] constexpr void init_copy_from(const small_string_buffer& other) {
        if (!other._core.is_external()) {
            _core.words[0] = other._core.words[0];
            _core.words[1] = other._core.words[1];
            return;
        }
        init_from_bytes(other._core.ext.ptr, other._core.ext_size());
    }

    [[nodiscard, gnu::always_inline]] auto equals(const small_string_buffer& rhs) const noexcept -> bool {
        if constexpr (std::is_same_v<Traits, std::char_traits<Char>>) {
            const uint8_t tag_or = _core.bytes[15] | rhs._core.bytes[15];
            if ((tag_or & 0x80U) == 0U) {
                const uint32_t sz = _core.inl.size_and_flag;
                if (sz != rhs._core.inl.size_and_flag) {
                    return false;
                }
                if (sz <= 8U) {
                    const uint64_t mask = detail::kLowByteMask[sz];
                    return ((_core.words[0] ^ rhs._core.words[0]) & mask) == 0U;
                }
                const uint64_t mask1 = detail::kLowByteMask[sz & 7U];
                return _core.words[0] == rhs._core.words[0] &&
                       ((_core.words[1] ^ rhs._core.words[1]) & mask1) == 0U;
            }
            if (((_core.bytes[15] & rhs._core.bytes[15]) & 0x80U) != 0U) {
                const size_type sz = _core.ext_size();
                return sz == rhs._core.ext_size() && (sz == 0 || std::memcmp(_core.ext.ptr, rhs._core.ext.ptr, sz) == 0);
            }
        }
        return get_string_view() == rhs.get_string_view();
    }

    [[nodiscard, gnu::always_inline]] auto equals(const Char* rhs_data, size_t rhs_size) const noexcept -> bool {
        return get_string_view() == std::basic_string_view<Char, Traits>(rhs_data, rhs_size);
    }

    [[nodiscard, gnu::always_inline]] auto compare(const small_string_buffer& rhs) const noexcept -> int {
        constexpr bool kUnsignedByteOrdering =
          std::is_same_v<Traits, std::char_traits<Char>> &&
          (std::is_same_v<Char, char> || std::is_same_v<Char, unsigned char> || std::is_same_v<Char, char8_t>);
        if constexpr (kUnsignedByteOrdering) {
            if (((_core.bytes[15] | rhs._core.bytes[15]) & 0x80U) == 0U) {
                const uint32_t lsz = _core.inl.size_and_flag;
                const uint32_t rsz = rhs._core.inl.size_and_flag;
                const uint32_t min_len = detail::min_val(lsz, rsz);
                if (min_len > 0) {
                    const uint64_t lw0 = __builtin_bswap64(_core.words[0]);
                    const uint64_t rw0 = __builtin_bswap64(rhs._core.words[0]);
                    const uint32_t shift_raw = detail::kCompareShift[min_len & 15U];
                    const uint32_t shift = shift_raw & 63U;
                    if (min_len <= 8U) {
                        const uint64_t lm = lw0 >> shift;
                        const uint64_t rm = rw0 >> shift;
                        if (lm != rm) {
                            return lm < rm ? -1 : 1;
                        }
                        return lsz < rsz ? -1 : (lsz > rsz ? 1 : 0);
                    }
                    if (lw0 != rw0) {
                        return lw0 < rw0 ? -1 : 1;
                    }
                    const uint64_t lm1 = __builtin_bswap64(_core.words[1]) >> shift;
                    const uint64_t rm1 = __builtin_bswap64(rhs._core.words[1]) >> shift;
                    if (lm1 != rm1) {
                        return lm1 < rm1 ? -1 : 1;
                    }
                }
                return lsz < rsz ? -1 : (lsz > rsz ? 1 : 0);
            }
        }
        return get_string_view().compare(rhs.get_string_view());
    }

    [[nodiscard, gnu::always_inline]] constexpr inline auto get_string_view() const noexcept
      -> std::basic_string_view<Char, Traits> {
        const auto sv = _core.get_string_view();
        return {sv.data(), sv.size()};
    }
};  // class small_string_buffer

}  // namespace small
