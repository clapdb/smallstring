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
// Defines shared primitives and the 16-byte Pure-SSO core/buffer (`malloc_core`, `pmr_core`, `small_string_buffer`).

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

/**
 * @brief Storage strategy enumeration for small string optimization
 * @note Defines three storage modes based on string length and capacity requirements
 * @note Stored as 2-bit flag in the most significant bits of storage metadata
 * @note Ordered by capacity: Internal < Short < Long
 */
enum class CoreType : uint8_t
{
    /**
     * @brief Internal storage for very small strings (up to 6-7 characters)
     * @note Data stored directly in the string object, no heap allocation
     * @note Most efficient for short strings, zero allocation overhead
     */
    Internal = 0,

    /**
     * @brief Short external storage for small strings (up to 255-256 characters)
     * @note Uses external heap allocation with compact 8-byte metadata
     * @note Capacity limited to 32 * 8 bytes, size up to 256 characters
     */
    Short = 1,

    /**
     * @brief Long external storage for strings larger than Short (> 256 characters)
     * @note Uses an 8-byte buffer header to store full 32-bit capacity and size
     */
    Long = 2
};

/// @brief Constant representing the Internal core type as uint8_t
/// @note Used for efficient type checking and storage classification
constexpr inline uint8_t kIsInternal = std::to_underlying(CoreType::Internal);

/// @brief Constant representing the Short core type as uint8_t
/// @note Used for efficient type checking and storage classification
constexpr inline uint8_t kIsShort = std::to_underlying(CoreType::Short);

/// @brief Constant representing the Long core type as uint8_t
/// @note Used for efficient type checking and storage classification
constexpr inline uint8_t kIsLong = std::to_underlying(CoreType::Long);

/**
 * @brief Combines buffer size information with core type flag
 * @tparam S Size type (typically uint32_t)
 * @note Used for efficient storage of buffer metadata in 8-byte aligned structure
 */
template <typename S>
struct buffer_type_and_size
{
    S buffer_size;       ///< Total size of allocated buffer in bytes
    CoreType core_type;  ///< Storage strategy: Internal/Short/Long
};

static_assert(sizeof(buffer_type_and_size<uint32_t>) == 8);

/**
 * @brief Stores string capacity and current size for external buffers
 * @tparam S Size type (typically uint32_t)
 * @note Used in buffer headers for Long storage type
 * @note Capacity excludes null termination and header overhead
 */
template <typename S>
struct capacity_and_size
{
    S capacity;  ///< Maximum character capacity (excluding null terminator)
    S size;      ///< Current number of characters in string
};

static_assert(sizeof(capacity_and_size<uint32_t>) == 8);

// ============================================================================
// 16-byte Pure-SSO Core & Buffer (`malloc_core`, `pmr_core`, `small_string_buffer`)
//
// Layout (little-endian, sizeof == 16, alignof == 8):
//   Internal (byte[15] bit 7 == 0): [Char data[15]][size:7 | 0:1]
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

    struct internal_core
    {
        Char data[15];
        uint8_t size_and_flag;  // bit 7 == 0, bits 0..6 == size (0..15)
    };
    static_assert(sizeof(internal_core) == 16);

    struct external_core
    {
        Char* ptr;
        uint32_t size;
        uint32_t cap_and_flag;  // bit 31 == 1, bits 0..30 == usable capacity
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

    consteval static inline auto median_long_buffer_header_size() noexcept -> size_type {
        return NullTerminated ? 1U : 0U;
    }

    consteval static inline auto max_long_buffer_size() noexcept -> size_type {
        return kCapacityMask32 - (NullTerminated ? 1U : 0U);
    }

    [[nodiscard, gnu::always_inline]] auto is_external() const noexcept -> bool {
        return bytes[15] >= 0x80U;
    }

    [[nodiscard, gnu::always_inline]] auto ext_capacity() const noexcept -> size_type {
        return ext.cap_and_flag & kCapacityMask32;
    }

    [[nodiscard, gnu::always_inline]] auto get_core_type() const noexcept -> uint8_t {
        return is_external() ? kIsShort : kIsInternal;
    }

    [[nodiscard, gnu::always_inline]] auto begin_ptr() noexcept -> Char* {
        return is_external() ? ext.ptr : inl.data;
    }

    [[nodiscard, gnu::always_inline]] auto begin_ptr() const noexcept -> const Char* {
        return is_external() ? ext.ptr : inl.data;
    }

    [[nodiscard, gnu::always_inline]] auto end_ptr() noexcept -> Char* {
        return is_external() ? (ext.ptr + ext.size) : (inl.data + inl.size_and_flag);
    }

    [[nodiscard, gnu::always_inline]] auto size() const noexcept -> size_type {
        const size_type inl_sz = inl.size_and_flag;
        return is_external() ? ext.size : inl_sz;
    }

    [[nodiscard, gnu::always_inline]] auto capacity() const noexcept -> size_type {
        return is_external() ? ext_capacity() : internal_buffer_size();
    }

    [[nodiscard, gnu::always_inline]] auto idle_capacity() const noexcept -> size_type {
        return is_external() ? safe::checked_sub_u32_or_trap(ext_capacity(), ext.size)
                             : safe::checked_sub_u32_or_trap(internal_buffer_size(), inl.size_and_flag);
    }

    [[nodiscard, gnu::always_inline]] auto get_capacity_and_size() const noexcept -> capacity_and_size<size_type> {
        if (is_external()) {
            return {.capacity = ext_capacity(), .size = ext.size};
        }
        return {.capacity = internal_buffer_size(), .size = inl.size_and_flag};
    }

    [[nodiscard, gnu::always_inline]] auto get_string_view() const noexcept -> std::basic_string_view<Char> {
        if (is_external()) {
            return {ext.ptr, ext.size};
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

    [[gnu::always_inline]] void set_external(Char* p, size_type sz, size_type cap) noexcept {
        ext.ptr = p;
        ext.size = sz;
        ext.cap_and_flag = cap | kExternalFlag32;
        if constexpr (NullTerminated) {
            p[sz] = '\0';
        }
    }

    [[gnu::always_inline]] void set_size_and_term(size_type new_size) noexcept {
        if (is_external()) {
            ext.size = new_size;
            if constexpr (NullTerminated) {
                ext.ptr[new_size] = '\0';
            }
        } else {
            set_internal_size(new_size);
        }
    }

    [[gnu::always_inline]] void increase_size_and_term(size_type delta) noexcept {
        if (is_external()) {
            ext.size = safe::checked_add_u32_or_trap(ext.size, delta);
            if constexpr (NullTerminated) {
                ext.ptr[ext.size] = '\0';
            }
        } else {
            set_internal_size(safe::checked_add_u32_or_trap(inl.size_and_flag, delta));
        }
    }

    [[gnu::always_inline]] void decrease_size_and_term(size_type delta) noexcept {
        if (is_external()) {
            ext.size = safe::checked_sub_u32_or_trap(ext.size, delta);
            if constexpr (NullTerminated) {
                ext.ptr[ext.size] = '\0';
            }
        } else {
            set_internal_size(safe::checked_sub_u32_or_trap(inl.size_and_flag, delta));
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

    enum class Need0 : bool
    {
        Yes = true,
        No = false
    };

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

    [[nodiscard, gnu::always_inline]] static constexpr auto round_external_cap(size_t required) -> size_type {
        constexpr size_type kMaxCap = core_type::max_long_buffer_size();
        if (required > kMaxCap) [[unlikely]] {
            throw_length_error();
        }
        size_t with_nul = 0;
        if (!safe::checked_add_size(required, size_t{NullTerminated ? 1U : 0U}, &with_nul)) [[unlikely]] {
            throw_length_error();
        }
        const size_t total = safe::narrow_or_trap<size_t>(detail::AlignUpTo<8>(with_nul));
        const size_t usable = safe::checked_sub_or_trap(total, size_t{NullTerminated ? 1U : 0U});
        return safe::narrow_or_trap<size_type>(detail::min_val<size_t>(usable, kMaxCap));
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
    [[nodiscard, gnu::always_inline]] consteval static inline auto max_aligned_long_buffer_size() noexcept -> size_t {
        return core_type::max_long_buffer_size();
    }

    [[nodiscard, gnu::always_inline]] constexpr static inline auto calculate_new_buffer_size(size_t size)
      -> buffer_type_and_size<size_type> {
        if (size <= core_type::internal_buffer_size()) {
            return {.buffer_size = core_type::internal_buffer_size(), .core_type = CoreType::Internal};
        }
        return {.buffer_size = round_external_cap(size), .core_type = CoreType::Short};
    }

    [[nodiscard, gnu::always_inline]] constexpr static inline auto calculate_new_buffer_size(size_t size,
                                                                                             float growth)
      -> buffer_type_and_size<size_type> {
        constexpr size_t kMaxCap = core_type::max_long_buffer_size();
        const size_t target = safe::scale_capacity(size, growth, kMaxCap);
        return calculate_new_buffer_size(detail::max_val(size, target));
    }

    [[nodiscard]] auto get_core_type() const noexcept -> uint8_t { return _core.get_core_type(); }

    constexpr void initial_allocate(buffer_type_and_size<size_type> cap_and_type, size_type sz) {
        if (cap_and_type.core_type == CoreType::Internal) {
            _core.set_internal_size(sz);
        } else {
            const size_type cap = cap_and_type.buffer_size;
            Char* p = allocate_external(cap);
            _core.set_external(p, sz, cap);
        }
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

    template <Need0 Term = Need0::Yes>
    [[gnu::noinline]] void grow_for_append(size_type add_count) {
        const bool was_ext = _core.is_external();
        const size_type inl_sz = _core.inl.size_and_flag;
        const size_type old_size = was_ext ? _core.ext.size : inl_sz;
        const size_t needed = safe::checked_add_or_trap(old_size, add_count);
        constexpr size_t kMaxCap = core_type::max_long_buffer_size();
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
        if constexpr (NullTerminated && Term == Need0::Yes) {
            new_ptr[old_size] = '\0';
        }
        if (was_ext) {
            deallocate_external(_core.ext.ptr, _core.ext_capacity());
        }
        _core.ext.ptr = new_ptr;
        _core.ext.size = old_size;
        _core.ext.cap_and_flag = new_cap | core_type::kExternalFlag32;
    }

    [[gnu::noinline]] void grow_and_append(const Char* s, size_type add_count) {
        const bool was_ext = _core.is_external();
        const Char* cur = was_ext ? _core.ext.ptr : _core.inl.data;
        const size_type inl_sz = _core.inl.size_and_flag;
        const size_type old_size = was_ext ? _core.ext.size : inl_sz;
        const size_t needed = safe::checked_add_or_trap(old_size, add_count);
        constexpr size_t kMaxCap = core_type::max_long_buffer_size();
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
            std::memcpy(new_ptr, cur, old_size);
        }
        // Copy source BEFORE freeing old buffer so self-aliased append(s.data(), s.size()) is safe.
        std::memcpy(new_ptr + old_size, s, add_count);
        if (was_ext) {
            deallocate_external(_core.ext.ptr, _core.ext_capacity());
        }
        _core.set_external(new_ptr, safe::narrow_or_trap<size_type>(needed), new_cap);
    }

    template <Need0 Term = Need0::Yes>
    [[gnu::always_inline]] void allocate_more(size_type new_append_size) {
        if (_core.idle_capacity() >= new_append_size) [[likely]] {
            return;
        }
        grow_for_append<Term>(new_append_size);
    }

    [[nodiscard, gnu::always_inline]] auto prepare_append(size_type count) -> Char* {
        if (_core.is_external()) {
            const size_type old_size = _core.ext.size;
            const size_t next_size = safe::checked_add_or_trap(old_size, count);
            if (next_size <= _core.ext_capacity()) [[likely]] {
                _core.ext.size = safe::narrow_or_trap<size_type>(next_size);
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
        grow_for_append<Need0::No>(count);
        const size_type old_size = _core.ext.size;
        _core.ext.size = safe::checked_add_u32_or_trap(old_size, count);
        Char* dst = _core.ext.ptr + old_size;
        if constexpr (NullTerminated) {
            dst[count] = '\0';
        }
        return dst;
    }

   public:
    template <Need0 Term, bool NeedCopy>
    constexpr auto buffer_reserve(size_type new_cap) -> void {
#ifndef NDEBUG
        auto origin_core_type = _core.get_core_type();
#endif
        const bool was_ext = _core.is_external();
        const size_type old_cap = was_ext ? _core.ext_capacity() : core_type::internal_buffer_size();
        const size_type inl_sz = _core.inl.size_and_flag;
        const size_type old_size = was_ext ? _core.ext.size : inl_sz;
        if (new_cap > old_cap) [[likely]] {
            const size_type cap = round_external_cap(new_cap);
            Char* new_ptr = allocate_external(cap);
            if constexpr (NeedCopy) {
                if (old_size > 0) [[likely]] {
                    std::memcpy(new_ptr, was_ext ? _core.ext.ptr : _core.inl.data, old_size);
                }
            }
            if constexpr (NullTerminated && Term == Need0::Yes && NeedCopy) {
                new_ptr[old_size] = '\0';
            }
            if (was_ext) {
                deallocate_external(_core.ext.ptr, old_cap);
            }
            _core.ext.ptr = new_ptr;
            _core.ext.size = old_size;
            _core.ext.cap_and_flag = cap | core_type::kExternalFlag32;
        }
#ifndef NDEBUG
        auto new_core_type = _core.get_core_type();
        Assert(origin_core_type <= new_core_type, "the core type should stay or grow");
#endif
    }

    [[nodiscard, gnu::always_inline]] auto idle_capacity() const noexcept -> size_type { return _core.idle_capacity(); }

    [[nodiscard, gnu::always_inline]] auto get_capacity_and_size() const noexcept -> capacity_and_size<size_type> {
        return _core.get_capacity_and_size();
    }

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
    [[nodiscard, gnu::always_inline]] constexpr auto size() const noexcept -> size_type { return _core.size(); }
    [[nodiscard, gnu::always_inline]] constexpr auto capacity() const noexcept -> size_type { return _core.capacity(); }

    [[nodiscard]] constexpr auto get_allocator() const -> Allocator {
        if constexpr (core_type::use_std_allocator::value) {
            return Allocator();
        } else {
            return _core.pmr_allocator;
        }
    }

    template <size_type Size>
    constexpr void static_assign(Char ch) {
        static_assert(Size > 0 and Size <= core_type::internal_buffer_size(), "the size should be greater than 0");
        std::memset(get_buffer(), ch, Size);
        set_size(Size);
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
        init_from_bytes(other._core.ext.ptr, other._core.ext.size);
    }

    [[gnu::always_inline]] void append_bytes(const Char* s, size_type add) {
        if (_core.is_external()) {
            const size_type old_size = _core.ext.size;
            const size_t next_size = safe::checked_add_or_trap(old_size, add);
            if (next_size <= _core.ext_capacity()) [[likely]] {
                Char* dst = _core.ext.ptr + old_size;
                std::memcpy(dst, s, add);
                _core.ext.size = safe::narrow_or_trap<size_type>(next_size);
                if constexpr (NullTerminated) {
                    dst[add] = '\0';
                }
                return;
            }
        } else {
            const size_type old_size = _core.inl.size_and_flag;
            const size_t next_size = safe::checked_add_or_trap(old_size, add);
            if (next_size <= core_type::internal_buffer_size()) [[likely]] {
                Char* dst = _core.inl.data + old_size;
                std::memcpy(dst, s, add);
                _core.inl.size_and_flag = safe::narrow_or_trap<uint8_t>(next_size);
                if constexpr (NullTerminated) {
                    dst[add] = '\0';
                }
                return;
            }
        }
        grow_and_append(s, add);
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
                const size_type sz = _core.ext.size;
                return sz == rhs._core.ext.size && (sz == 0 || std::memcmp(_core.ext.ptr, rhs._core.ext.ptr, sz) == 0);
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
