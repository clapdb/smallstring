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

// 16-byte Arena-backed Umbra / German String (`small::basic_umbra_string`).
//
// Design (Neumann & Freitag, "Umbra", CIDR 2020):
//   - Always 16 bytes (`sizeof == 16`, `alignof == 8`), trivially copyable & trivially destructible.
//   - Arena-first by default: external buffers (> kInlineCapacity) are bump-allocated from a
//     `std::pmr::memory_resource*` (e.g. ClapDB `Arena::get_memory_resource()`) with ZERO heap header
//     and ZERO per-string destructor/free overhead; or zero-copy borrowed via explicit `from_view()`.
//
// Layout (little-endian, 16 bytes):
//   Inline (size <= kInlineCapacity; 12B for umbra_byte_string, 11B for umbra_string):
//     [uint32_t size (4B)][Char data[12] (12B, unused tail bytes ALWAYS zero-padded)]
//   External (size > kInlineCapacity):
//     [uint32_t size (4B)][Char prefix[4] (4B, 4-byte aligned)][const Char* ptr (8B, 8-byte aligned)]
//
// Key properties:
//   - Branchless size(): offset 0 unconditionally.
//   - Zero dereference on == when size OR first 4 bytes differ (single 64-bit word compare).
//   - Branchless inline == (two 64-bit compares) and inline <=> (bswap32 + bswap64).
//   - Zero dereference on < / <=> when first 4 bytes differ (unconditional aligned bswap32 prefix compare).
//   - 0.5ns O(1) copy (16-byte register move) & 0ns destruction (no-op, bulk-freed with Arena).
//   - Compile-time prefix coherence: data() / begin() / end() / operator[] are const; external buffers
//     are immutable once materialized in the Arena, and all builders keep prefix[4] + zero-padded tail exact.

#if defined(SMALLSTRING_USE_MODULE) && !defined(SMALLSTRING_MODULE_INTERFACE)

import smallstring;

#else

#ifndef SMALLSTRING_MODULE_INTERFACE
#include <cassert>
#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iosfwd>
#include <iterator>
#include <limits>
#include <memory_resource>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include "safecpp_smallstring.hpp"
#endif

namespace small {

#ifndef Assert
#define Assert(condition, message) assert((condition) && (message))
#endif

/// Concept matching any Arena type exposing `get_memory_resource()` (e.g. ClapDB `Arena`).
template <typename Arena>
concept umbra_arena_like = requires(Arena& a) {
    { a.get_memory_resource() } -> std::convertible_to<std::pmr::memory_resource*>;
};

/**
 * @brief 16-byte Arena-backed Umbra (German String) with 4-byte aligned prefix and zero-copy view support
 * @tparam Char Character type (1-byte character types)
 * @tparam Traits Character traits (default: std::char_traits<Char>)
 * @tparam NullTerminated Maintain trailing NUL terminator (true: 11B inline; false: 12B inline)
 */
template <typename Char = char, typename Traits = std::char_traits<Char>, bool NullTerminated = true>
class basic_umbra_string
{
    static_assert(sizeof(Char) == 1, "basic_umbra_string currently supports 1-byte character types");
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
    static_assert(false, "basic_umbra_string layout requires little-endian byte order");
#endif

   public:
    using is_content_string_tag = void;
    using value_type = Char;
    using traits_type = Traits;
    using size_type = uint32_t;
    using difference_type = ptrdiff_t;
    using const_reference = const Char&;
    using const_pointer = const Char*;
    using const_iterator = const Char*;
    using const_reverse_iterator = std::reverse_iterator<const_iterator>;

    static constexpr size_t npos = static_cast<size_t>(-1);
    static constexpr size_type kInlineCapacity = NullTerminated ? 11U : 12U;
    static constexpr size_t kPrefixBytes = 4U;
    static constexpr size_type kMaxSize = std::numeric_limits<uint32_t>::max() - (NullTerminated ? 1U : 0U);

   private:
    static constexpr bool kUnsignedByteOrdering =
      std::is_same_v<Traits, std::char_traits<Char> > &&
      (std::is_same_v<Char, char> || std::is_same_v<Char, unsigned char> || std::is_same_v<Char, char8_t>);

    struct inline_repr
    {
        uint32_t size;
        Char data[12];
    };

    struct external_repr
    {
        uint32_t size;
        Char prefix[4];
        const Char* ptr;
    };

    struct raw_repr
    {
        uint32_t size;
        uint32_t prefix_u32;
        uint64_t tail_u64;
    };

    static_assert(sizeof(inline_repr) == 16);
    static_assert(sizeof(external_repr) == 16);
    static_assert(sizeof(raw_repr) == 16);

    union storage_union
    {
        inline_repr inl;
        external_repr ext;
        raw_repr raw;
        uint64_t words[2];
    };

    static_assert(sizeof(storage_union) == 16);

    storage_union _u;

    [[noreturn, gnu::noinline]] static void throw_bad_alloc() { SMALLSTRING_THROW_BAD_ALLOC(); }

    [[noreturn, gnu::noinline]] static void throw_length_error() {
        SMALLSTRING_THROW_LENGTH_ERROR("basic_umbra_string exceeds max size");
    }

    [[nodiscard, gnu::always_inline]] static auto allocate_arena(std::pmr::memory_resource* mr, size_t count) -> Char* {
        SMALLSTRING_CHECK(mr != nullptr);
        if (count > kMaxSize) [[unlikely]] {
            throw_length_error();
        }
        size_t bytes = 0;
        if (!safe::checked_add_size(count, size_t{NullTerminated ? 1U : 0U}, &bytes)) [[unlikely]] {
            throw_length_error();
        }
        // Guard against libstdc++'s returns_nonnull attribute on memory_resource::allocate
        // eliding the null check when a custom Arena resource returns nullptr on OOM.
        void* volatile raw = mr->allocate(bytes, alignof(Char));
        void* p = raw;
        if (p == nullptr) [[unlikely]] {
            throw_bad_alloc();
        }
        return static_cast<Char*>(p);
    }

    void init_inline_bytes(const Char* s, size_t count) noexcept {
        _u.words[0] = 0;
        _u.words[1] = 0;
        _u.inl.size = static_cast<uint32_t>(count);
        if (count > 0) [[likely]] {
            std::memcpy(_u.inl.data, s, count);
        }
    }

    [[gnu::always_inline]] void init_from_arena(const Char* s, size_t count, std::pmr::memory_resource* mr) {
        if (count <= kInlineCapacity) {
            init_inline_bytes(s, count);
            return;
        }
        Char* p = allocate_arena(mr, count);
        std::memcpy(p, s, count);
        if constexpr (NullTerminated) {
            p[count] = '\0';
        }
        _u.ext.size = static_cast<uint32_t>(count);
        std::memcpy(_u.ext.prefix, s, 4U);
        _u.ext.ptr = p;
    }

    [[gnu::always_inline]] void init_borrowed_unchecked(const Char* s, size_t count) noexcept {
        if (count <= kInlineCapacity) {
            init_inline_bytes(s, count);
            return;
        }
        _u.ext.size = static_cast<uint32_t>(count);
        std::memcpy(_u.ext.prefix, s, 4U);
        _u.ext.ptr = s;
    }

    [[gnu::always_inline]] void init_borrowed(const Char* s, size_t count) {
        if (count > kMaxSize) [[unlikely]] {
            throw_length_error();
        }
        init_borrowed_unchecked(s, count);
    }

   public:
    // ---- Trivial lifecycle: 16B register copy, 0ns destruction ----
    basic_umbra_string() noexcept : _u{.words = {0, 0}} {}

    basic_umbra_string(const basic_umbra_string&) noexcept = default;
    basic_umbra_string(basic_umbra_string&&) noexcept = default;
    auto operator=(const basic_umbra_string&) noexcept -> basic_umbra_string& = default;
    auto operator=(basic_umbra_string&&) noexcept -> basic_umbra_string& = default;
    ~basic_umbra_string() noexcept = default;

    // ---- Arena-backed constructors (default memory_resource* or polymorphic_allocator<U>) ----

    basic_umbra_string(const Char* s, size_t count, std::pmr::memory_resource* mr) { init_from_arena(s, count, mr); }

    basic_umbra_string(std::basic_string_view<Char, Traits> sv, std::pmr::memory_resource* mr) {
        init_from_arena(sv.data(), sv.size(), mr);
    }

    basic_umbra_string(const Char* s, std::pmr::memory_resource* mr)
        : basic_umbra_string(s, Traits::length(s), mr) {}

    template <typename STDAlloc>
    basic_umbra_string(const std::basic_string<Char, Traits, STDAlloc>& s, std::pmr::memory_resource* mr) {
        init_from_arena(s.data(), s.size(), mr);
    }

    basic_umbra_string(size_t count, Char ch, std::pmr::memory_resource* mr) {
        if (count <= kInlineCapacity) {
            _u.words[0] = 0;
            _u.words[1] = 0;
            _u.inl.size = static_cast<uint32_t>(count);
            if (count > 0) [[likely]] {
                std::memset(_u.inl.data, ch, count);
            }
            return;
        }
        Char* p = allocate_arena(mr, count);
        std::memset(p, ch, count);
        if constexpr (NullTerminated) {
            p[count] = '\0';
        }
        _u.ext.size = static_cast<uint32_t>(count);
        std::memset(_u.ext.prefix, ch, 4U);
        _u.ext.ptr = p;
    }

    // Compatible with `std::pmr::polymorphic_allocator<U>` (including ClapDB `Arena::Construct<T>`).
    template <typename U>
    basic_umbra_string(const Char* s, size_t count, std::pmr::polymorphic_allocator<U> alloc)
        : basic_umbra_string(s, count, alloc.resource()) {}

    template <typename U>
    basic_umbra_string(std::basic_string_view<Char, Traits> sv, std::pmr::polymorphic_allocator<U> alloc)
        : basic_umbra_string(sv.data(), sv.size(), alloc.resource()) {}

    template <typename U>
    basic_umbra_string(const Char* s, std::pmr::polymorphic_allocator<U> alloc)
        : basic_umbra_string(s, Traits::length(s), alloc.resource()) {}

    template <typename STDAlloc, typename U>
    basic_umbra_string(const std::basic_string<Char, Traits, STDAlloc>& s, std::pmr::polymorphic_allocator<U> alloc)
        : basic_umbra_string(s.data(), s.size(), alloc.resource()) {}

    template <typename U>
    basic_umbra_string(size_t count, Char ch, std::pmr::polymorphic_allocator<U> alloc)
        : basic_umbra_string(count, ch, alloc.resource()) {}

    // Direct Arena& overloads (matches ClapDB `Arena` via `arena.get_memory_resource()`).
    template <umbra_arena_like Arena>
    basic_umbra_string(const Char* s, size_t count, Arena& arena)
        : basic_umbra_string(s, count, arena.get_memory_resource()) {}

    template <umbra_arena_like Arena>
    basic_umbra_string(std::basic_string_view<Char, Traits> sv, Arena& arena)
        : basic_umbra_string(sv.data(), sv.size(), arena.get_memory_resource()) {}

    template <umbra_arena_like Arena>
    basic_umbra_string(const Char* s, Arena& arena)
        : basic_umbra_string(s, Traits::length(s), arena.get_memory_resource()) {}

    template <typename STDAlloc, umbra_arena_like Arena>
    basic_umbra_string(const std::basic_string<Char, Traits, STDAlloc>& s, Arena& arena)
        : basic_umbra_string(s.data(), s.size(), arena.get_memory_resource()) {}

    template <umbra_arena_like Arena>
    basic_umbra_string(size_t count, Char ch, Arena& arena)
        : basic_umbra_string(count, ch, arena.get_memory_resource()) {}

    basic_umbra_string(std::nullptr_t, std::pmr::memory_resource*) = delete;

    // ---- Explicit zero-copy borrowed & arena builder factories ----

    /// Zero-copy view over an existing immutable buffer (inline if <= 12B, otherwise borrows sv.data()).
    /// Caller guarantees the backing buffer outlives this string (e.g. Arena, column page, static storage).
    [[nodiscard, gnu::always_inline]] static auto from_view(std::basic_string_view<Char, Traits> sv)
      -> basic_umbra_string
        requires(!NullTerminated)
    {
        basic_umbra_string out;
        out.init_borrowed(sv.data(), sv.size());
        return out;
    }

    [[nodiscard, gnu::always_inline]] static auto from_view(const Char* s, size_t count) -> basic_umbra_string
        requires(!NullTerminated)
    {
        basic_umbra_string out;
        out.init_borrowed(s, count);
        return out;
    }

    /// Zero-copy view over an existing NUL-terminated C-string (valid for both NUL and non-NUL variants).
    [[nodiscard, gnu::always_inline]] static auto from_cstr(const Char* s) -> basic_umbra_string {
        basic_umbra_string out;
        out.init_borrowed(s, Traits::length(s));
        return out;
    }

    /// Zero-copy construction from a string literal with static storage duration.
    template <size_t N>
    [[nodiscard, gnu::always_inline]] static auto from_literal(const Char (&lit)[N]) noexcept -> basic_umbra_string {
        static_assert(N >= 1, "string literal must include NUL terminator");
        static_assert(N - 1U <= kMaxSize, "string literal exceeds basic_umbra_string::kMaxSize");
        basic_umbra_string out;
        if constexpr (N - 1U <= kInlineCapacity) {
            out.init_inline_bytes(lit, N - 1U);
        } else {
            out._u.ext.size = static_cast<uint32_t>(N - 1U);
            std::memcpy(out._u.ext.prefix, lit, 4U);
            out._u.ext.ptr = lit;
        }
        return out;
    }

    /// Materialize directly into inline storage (<= kInlineCapacity) or Arena storage (> kInlineCapacity)
    /// via callback `op(Char* dst, size_t max_len) -> size_t`, keeping prefix[4] and zero-padded tail exact.
    template <typename Op>
    [[nodiscard]] static auto create_and_overwrite(size_t count, std::pmr::memory_resource* mr, Op op)
      -> basic_umbra_string {
        basic_umbra_string out;
        if (count <= kInlineCapacity) {
            Char tmp[12]{};
            const size_t r = std::move(op)(tmp, count);
            Assert(r <= count, "create_and_overwrite returned size > count");
            out.init_inline_bytes(tmp, r);
            return out;
        }
        Char* buf = allocate_arena(mr, count);
        const size_t r = std::move(op)(buf, count);
        Assert(r <= count, "create_and_overwrite returned size > count");
        if (r <= kInlineCapacity) {
            out.init_inline_bytes(buf, r);
            return out;
        }
        if constexpr (NullTerminated) {
            buf[r] = '\0';
        }
        out._u.ext.size = static_cast<uint32_t>(r);
        std::memcpy(out._u.ext.prefix, buf, 4U);
        out._u.ext.ptr = buf;
        return out;
    }

    template <typename U, typename Op>
    [[nodiscard]] static auto create_and_overwrite(size_t count, std::pmr::polymorphic_allocator<U> alloc, Op op)
      -> basic_umbra_string {
        return create_and_overwrite(count, alloc.resource(), std::move(op));
    }

    template <umbra_arena_like Arena, typename Op>
    [[nodiscard]] static auto create_and_overwrite(size_t count, Arena& arena, Op op) -> basic_umbra_string {
        return create_and_overwrite(count, arena.get_memory_resource(), std::move(op));
    }

    /// Copy/materialize an existing (possibly borrowed) umbra string into a target Arena.
    [[nodiscard]] auto copy_to_arena(std::pmr::memory_resource* mr) const -> basic_umbra_string {
        if (!is_external()) {
            return *this;
        }
        return basic_umbra_string(_u.ext.ptr, _u.ext.size, mr);
    }

    template <umbra_arena_like Arena>
    [[nodiscard]] auto copy_to_arena(Arena& arena) const -> basic_umbra_string {
        return copy_to_arena(arena.get_memory_resource());
    }

    /// Concatenate two strings into inline storage or the target Arena.
    [[nodiscard]] static auto concat(std::basic_string_view<Char, Traits> lhs,
                                     std::basic_string_view<Char, Traits> rhs, std::pmr::memory_resource* mr)
      -> basic_umbra_string {
        size_t total = 0;
        if (!safe::checked_add_size(lhs.size(), rhs.size(), &total) || total > kMaxSize) [[unlikely]] {
            throw_length_error();
        }
        return create_and_overwrite(total, mr, [&](Char* dst, size_t) {
            if (!lhs.empty()) {
                std::memcpy(dst, lhs.data(), lhs.size());
            }
            if (!rhs.empty()) {
                std::memcpy(dst + lhs.size(), rhs.data(), rhs.size());
            }
            return total;
        });
    }

    template <umbra_arena_like Arena>
    [[nodiscard]] static auto concat(std::basic_string_view<Char, Traits> lhs,
                                     std::basic_string_view<Char, Traits> rhs, Arena& arena) -> basic_umbra_string {
        return concat(lhs, rhs, arena.get_memory_resource());
    }

    // ---- Umbra low-level register & prefix accessors (for radix sort / prefix filters / SIMD) ----

    /// Raw 4-byte inline prefix in host byte order (bytes 4..7, zero-padded if size < 4).
    [[nodiscard, gnu::always_inline]] auto prefix_u32() const noexcept -> uint32_t { return _u.raw.prefix_u32; }

    /// 4-byte inline prefix in big-endian unsigned order for direct lexicographical / radix-sort keys.
    [[nodiscard, gnu::always_inline]] auto prefix_be() const noexcept -> uint32_t {
        return __builtin_bswap32(_u.raw.prefix_u32);
    }

    /// Raw 64-bit header word packing (uint32_t size, char prefix[4]).
    [[nodiscard, gnu::always_inline]] auto header_u64() const noexcept -> uint64_t { return _u.words[0]; }

    /// Raw 64-bit tail word (bytes 4..11 for inline strings, pointer bits for external strings).
    [[nodiscard, gnu::always_inline]] auto tail_u64() const noexcept -> uint64_t { return _u.words[1]; }

    /// View of up to the first 4 bytes stored inline (NEVER dereferences external pointer).
    [[nodiscard, gnu::always_inline]] auto prefix_view() const noexcept -> std::basic_string_view<Char, Traits> {
        const size_t n = _u.raw.size < 4U ? static_cast<size_t>(_u.raw.size) : size_t{4};
        return {_u.inl.data, n};
    }

    // ---- Read-only element & view access ----

    [[nodiscard, gnu::always_inline]] auto is_external() const noexcept -> bool {
        return _u.raw.size > kInlineCapacity;
    }

    [[nodiscard, gnu::always_inline]] auto is_inline() const noexcept -> bool {
        return _u.raw.size <= kInlineCapacity;
    }

    [[nodiscard, gnu::always_inline]] auto size() const noexcept -> size_type { return _u.raw.size; }
    [[nodiscard, gnu::always_inline]] auto length() const noexcept -> size_type { return _u.raw.size; }
    [[nodiscard, gnu::always_inline]] auto empty() const noexcept -> bool { return _u.raw.size == 0U; }

    [[nodiscard, gnu::always_inline]] auto data() const noexcept -> const Char* {
        return is_external() ? _u.ext.ptr : _u.inl.data;
    }

    [[nodiscard, gnu::always_inline]] auto c_str() const noexcept -> const Char*
        requires(NullTerminated)
    {
        return data();
    }

    [[nodiscard, gnu::always_inline]] auto view() const noexcept -> std::basic_string_view<Char, Traits> {
        return {data(), _u.raw.size};
    }

    [[gnu::always_inline]] operator std::basic_string_view<Char, Traits>() const noexcept { return view(); }

    [[nodiscard, gnu::always_inline]] auto operator[](size_t pos) const noexcept -> const_reference {
        return data()[pos];
    }

    [[nodiscard]] auto at(size_t pos) const -> const_reference {
        if (pos >= _u.raw.size) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("basic_umbra_string::at");
        }
        return data()[pos];
    }

    [[nodiscard, gnu::always_inline]] auto front() const noexcept -> const_reference { return data()[0]; }
    [[nodiscard, gnu::always_inline]] auto back() const noexcept -> const_reference {
        return data()[safe::checked_sub_u32_or_trap(_u.raw.size, 1U)];
    }
    [[nodiscard, gnu::always_inline]] auto begin() const noexcept -> const_iterator { return data(); }
    [[nodiscard, gnu::always_inline]] auto cbegin() const noexcept -> const_iterator { return data(); }
    [[nodiscard, gnu::always_inline]] auto end() const noexcept -> const_iterator { return data() + _u.raw.size; }
    [[nodiscard, gnu::always_inline]] auto cend() const noexcept -> const_iterator { return data() + _u.raw.size; }

    void clear() noexcept {
        _u.words[0] = 0;
        _u.words[1] = 0;
    }

    void swap(basic_umbra_string& other) noexcept {
        std::swap(_u.words[0], other._u.words[0]);
        std::swap(_u.words[1], other._u.words[1]);
    }

    /// Arena-backed substring (materializes into mr if > kInlineCapacity).
    [[nodiscard]] auto substr(size_t pos, size_t count, std::pmr::memory_resource* mr) const -> basic_umbra_string {
        const auto sv = view();
        if (pos > sv.size()) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("basic_umbra_string::substr");
        }
        return basic_umbra_string(sv.substr(pos, count), mr);
    }

    template <umbra_arena_like Arena>
    [[nodiscard]] auto substr(size_t pos, size_t count, Arena& arena) const -> basic_umbra_string {
        return substr(pos, count, arena.get_memory_resource());
    }

    /// Zero-copy substring slice (non-NUL variant only; shares backing Arena/buffer).
    [[nodiscard]] auto substr_view(size_t pos = 0, size_t count = npos) const -> basic_umbra_string
        requires(!NullTerminated)
    {
        const auto sv = view();
        if (pos > sv.size()) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("basic_umbra_string::substr_view");
        }
        return from_view(sv.substr(pos, count));
    }

    /// Prefix-accelerated starts_with: NEVER dereferences external pointer when first 1..4 bytes differ!
    [[nodiscard, gnu::always_inline]] auto starts_with(std::basic_string_view<Char, Traits> sv) const noexcept -> bool {
        const size_t n = sv.size();
        if (n == 0U) {
            return true;
        }
        if (_u.raw.size < n) {
            return false;
        }
        if constexpr (std::is_same_v<Traits, std::char_traits<Char>>) {
            // Bytes 4..7 hold the first 4 characters unconditionally (both inline and external).
            if (n <= 4U) {
                return std::memcmp(_u.inl.data, sv.data(), n) == 0;
            }
            uint32_t rhs_prefix = 0;
            std::memcpy(&rhs_prefix, sv.data(), 4U);
            if (_u.raw.prefix_u32 != rhs_prefix) {
                return false;
            }
            return std::memcmp(data() + 4U, sv.data() + 4U, n - 4U) == 0;
        }
        return view().starts_with(sv);
    }

    [[nodiscard, gnu::always_inline]] auto starts_with(Char ch) const noexcept -> bool {
        return _u.raw.size > 0U && Traits::eq(_u.inl.data[0], ch);
    }

    [[nodiscard, gnu::always_inline]] auto starts_with(const Char* s) const noexcept -> bool {
        return starts_with(std::basic_string_view<Char, Traits>(s, Traits::length(s)));
    }

    [[nodiscard]] auto ends_with(std::basic_string_view<Char, Traits> sv) const noexcept -> bool {
        return view().ends_with(sv);
    }

    [[nodiscard]] auto find(std::basic_string_view<Char, Traits> sv, size_t pos = 0) const noexcept -> size_t {
        return view().find(sv, pos);
    }

    // ---- Umbra Signature Fast-Path Equality & Ordering ----

    [[nodiscard, gnu::always_inline]] auto equals(const basic_umbra_string& rhs) const noexcept -> bool {
        if constexpr (std::is_same_v<Traits, std::char_traits<Char>>) {
            // Single 64-bit compare checks BOTH size (bytes 0..3) AND aligned prefix[0..3] (bytes 4..7)!
            if (_u.words[0] != rhs._u.words[0]) {
                return false;
            }
            const uint32_t sz = _u.raw.size;
            if (sz <= kInlineCapacity) {
                return _u.words[1] == rhs._u.words[1];
            }
            return Traits::compare(_u.ext.ptr + 4U, rhs._u.ext.ptr + 4U, sz - 4U) == 0;
        }
        return view() == rhs.view();
    }

    [[nodiscard, gnu::always_inline]] auto equals(std::basic_string_view<Char, Traits> rhs) const noexcept -> bool {
        const uint32_t sz = _u.raw.size;
        if (sz != rhs.size()) {
            return false;
        }
        if (sz == 0U) {
            return true;
        }
        if constexpr (std::is_same_v<Traits, std::char_traits<Char>>) {
            if (sz > kInlineCapacity) {
                uint32_t rhs_prefix = 0;
                std::memcpy(&rhs_prefix, rhs.data(), 4U);
                if (_u.raw.prefix_u32 != rhs_prefix) {
                    return false;
                }
                return Traits::compare(_u.ext.ptr + 4U, rhs.data() + 4U, sz - 4U) == 0;
            }
        }
        return view() == rhs;
    }

    [[nodiscard, gnu::always_inline]] auto compare(const basic_umbra_string& rhs) const noexcept -> int {
        if constexpr (kUnsignedByteOrdering) {
            // Unconditional big-endian 4-byte aligned prefix comparison: exact for ALL strings
            // (including short/empty strings and embedded NULs) because inline unused bytes are zero-padded.
            const uint32_t lp = __builtin_bswap32(_u.raw.prefix_u32);
            const uint32_t rp = __builtin_bswap32(rhs._u.raw.prefix_u32);
            if (lp != rp) {
                return lp < rp ? -1 : 1;
            }
            const uint32_t ls = _u.raw.size;
            const uint32_t rs = rhs._u.raw.size;
            if (ls <= 4U && rs <= 4U) {
                return ls < rs ? -1 : (ls > rs ? 1 : 0);
            }
            if (ls <= kInlineCapacity && rs <= kInlineCapacity) {
                const uint64_t lt = __builtin_bswap64(_u.words[1]);
                const uint64_t rt = __builtin_bswap64(rhs._u.words[1]);
                if (lt != rt) {
                    return lt < rt ? -1 : 1;
                }
                return ls < rs ? -1 : (ls > rs ? 1 : 0);
            }
            const uint32_t min_len = ls < rs ? ls : rs;
            if (min_len > 4U) {
                const int r = Traits::compare(data() + 4U, rhs.data() + 4U, min_len - 4U);
                if (r != 0) {
                    return r;
                }
            }
            return ls < rs ? -1 : (ls > rs ? 1 : 0);
        }
        return view().compare(rhs.view());
    }

    /// Prefix-accelerated compare against string_view: NEVER dereferences external pointer when first 1..4 bytes
    /// differ!
    [[nodiscard, gnu::always_inline]] auto compare(std::basic_string_view<Char, Traits> rhs) const noexcept -> int {
        const size_t ls = _u.raw.size;
        const size_t rs = rhs.size();
        const size_t min_len = ls < rs ? ls : rs;
        if constexpr (kUnsignedByteOrdering) {
            if (min_len == 0U) {
                return ls < rs ? -1 : (ls > rs ? 1 : 0);
            }
            if (min_len < 4U) {
                const int r = std::memcmp(_u.inl.data, rhs.data(), min_len);
                return r != 0 ? r : (ls < rs ? -1 : (ls > rs ? 1 : 0));
            }
            uint32_t rhs_prefix = 0;
            std::memcpy(&rhs_prefix, rhs.data(), 4U);
            const uint32_t lp = __builtin_bswap32(_u.raw.prefix_u32);
            const uint32_t rp = __builtin_bswap32(rhs_prefix);
            if (lp != rp) {
                return lp < rp ? -1 : 1;
            }
            if (min_len > 4U) {
                const int r = std::memcmp(data() + 4U, rhs.data() + 4U, min_len - 4U);
                if (r != 0) {
                    return r;
                }
            }
            return ls < rs ? -1 : (ls > rs ? 1 : 0);
        }
        return view().compare(rhs);
    }

    friend auto operator==(const basic_umbra_string& lhs, const basic_umbra_string& rhs) noexcept -> bool {
        return lhs.equals(rhs);
    }

    friend auto operator==(const basic_umbra_string& lhs, std::basic_string_view<Char, Traits> rhs) noexcept -> bool {
        return lhs.equals(rhs);
    }

    friend auto operator==(const basic_umbra_string& lhs, const Char* rhs) noexcept -> bool {
        return lhs.equals(std::basic_string_view<Char, Traits>(rhs, Traits::length(rhs)));
    }

    template <typename STDAlloc>
    friend auto operator==(const basic_umbra_string& lhs, const std::basic_string<Char, Traits, STDAlloc>& rhs) noexcept
      -> bool {
        return lhs.equals(std::basic_string_view<Char, Traits>(rhs.data(), rhs.size()));
    }

    friend auto operator<=>(const basic_umbra_string& lhs, const basic_umbra_string& rhs) noexcept
      -> std::strong_ordering {
        return lhs.compare(rhs) <=> 0;
    }

    friend auto operator<=>(const basic_umbra_string& lhs, std::basic_string_view<Char, Traits> rhs) noexcept
      -> std::strong_ordering {
        return lhs.compare(rhs) <=> 0;
    }

    friend auto operator<=>(const basic_umbra_string& lhs, const Char* rhs) noexcept -> std::strong_ordering {
        return lhs.compare(std::basic_string_view<Char, Traits>(rhs, Traits::length(rhs))) <=> 0;
    }

    template <typename STDAlloc>
    friend auto operator<=>(const basic_umbra_string& lhs,
                            const std::basic_string<Char, Traits, STDAlloc>& rhs) noexcept -> std::strong_ordering {
        return lhs.compare(std::basic_string_view<Char, Traits>(rhs.data(), rhs.size())) <=> 0;
    }

    friend auto operator<<(std::basic_ostream<Char, Traits>& os, const basic_umbra_string& s)
      -> std::basic_ostream<Char, Traits>& {
        return os << s.view();
    }
};

using umbra_string = basic_umbra_string<char, std::char_traits<char>, true>;
using umbra_byte_string = basic_umbra_string<char, std::char_traits<char>, false>;

/**
 * @brief Lightweight Arena-backed builder for constructing immutable Umbra strings incrementally
 *        (e.g., CONCAT, STRING_AGG, REPLACE, expression evaluation) with zero <vector> dependency.
 *        Uses a 64-byte inline stack buffer before spilling to the scratch memory_resource.
 */
template <typename Char = char, typename Traits = std::char_traits<Char>, bool NullTerminated = false>
class basic_umbra_string_builder
{
   public:
    using string_type = basic_umbra_string<Char, Traits, NullTerminated>;

    explicit basic_umbra_string_builder(std::pmr::memory_resource* scratch = std::pmr::get_default_resource()) noexcept
        : _mr(scratch), _ext(nullptr), _size(0), _cap(kStackCap) {}

    template <umbra_arena_like Arena>
    explicit basic_umbra_string_builder(Arena& arena) noexcept {
        _mr = nullptr;
        _ext = nullptr;
        _size = 0;
        _cap = kStackCap;
        _mr = arena.get_memory_resource();
    }

    ~basic_umbra_string_builder() noexcept {
        if (_ext != nullptr) {
            _mr->deallocate(_ext, _cap, alignof(Char));
        }
    }

    basic_umbra_string_builder(const basic_umbra_string_builder&) = delete;
    auto operator=(const basic_umbra_string_builder&) -> basic_umbra_string_builder& = delete;
    basic_umbra_string_builder(basic_umbra_string_builder&&) = delete;
    auto operator=(basic_umbra_string_builder&&) -> basic_umbra_string_builder& = delete;

    void reserve(size_t new_cap) {
        if (new_cap > static_cast<size_t>(string_type::kMaxSize)) [[unlikely]] {
            throw_length_error();
        }
        if (new_cap <= _cap) {
            return;
        }
        grow_to(new_cap);
    }

    void clear() noexcept { _size = 0; }
    [[nodiscard]] auto size() const noexcept -> size_t { return _size; }
    [[nodiscard]] auto empty() const noexcept -> bool { return _size == 0; }
    [[nodiscard]] auto data() const noexcept -> const Char* { return _ext != nullptr ? _ext : _inline; }

    auto append(std::basic_string_view<Char, Traits> sv) -> basic_umbra_string_builder& {
        return append(sv.data(), sv.size());
    }

    auto append(const Char* s, size_t count) -> basic_umbra_string_builder& {
        if (count == 0) {
            return *this;
        }
        const auto base_addr = reinterpret_cast<std::uintptr_t>(cur_buf());
        const auto source_addr = reinterpret_cast<std::uintptr_t>(s);
        size_t offset = 0;
        const bool aliased = safe::checked_sub_size(source_addr, base_addr, &offset) && offset < _size * sizeof(Char);
        const size_t next_size = ensure(count);
        const Char* src = aliased ? (cur_buf() + static_cast<size_t>(offset / sizeof(Char))) : s;
        std::memmove(cur_buf() + _size, src, count * sizeof(Char));
        _size = next_size;
        return *this;
    }

    auto append(size_t count, Char ch) -> basic_umbra_string_builder& {
        if (count == 0) {
            return *this;
        }
        const size_t next_size = ensure(count);
        std::memset(cur_buf() + _size, ch, count);
        _size = next_size;
        return *this;
    }

    void push_back(Char ch) {
        const size_t next_size = ensure(1U);
        cur_buf()[_size] = ch;
        _size = next_size;
    }

    /// Materialize accumulated bytes into an immutable 16B Umbra string backed by `mr` (or inline if <= 12B).
    [[nodiscard]] auto finish(std::pmr::memory_resource* mr) const -> string_type {
        return string_type(data(), _size, mr);
    }

    template <umbra_arena_like Arena>
    [[nodiscard]] auto finish(Arena& arena) const -> string_type {
        return finish(arena.get_memory_resource());
    }

   private:
    static constexpr size_t kStackCap = 64U;

    [[noreturn, gnu::noinline]] static void throw_length_error() {
        SMALLSTRING_THROW_LENGTH_ERROR("basic_umbra_string_builder exceeds max size");
    }

    [[nodiscard]] auto cur_buf() noexcept -> Char* { return _ext != nullptr ? _ext : _inline; }

    [[nodiscard]] auto ensure(size_t add) -> size_t {
        constexpr size_t kMaxSize = static_cast<size_t>(string_type::kMaxSize);
        size_t needed = 0;
        if (!safe::checked_add_size(_size, add, &needed) || needed > kMaxSize) [[unlikely]] {
            throw_length_error();
        }
        if (needed <= _cap) [[likely]] {
            return needed;
        }
        size_t doubled = kMaxSize;
        if (!safe::checked_mul_size(_cap, size_t{2}, &doubled) || doubled > kMaxSize) {
            doubled = kMaxSize;
        }
        grow_to(needed > doubled ? needed : doubled);
        return needed;
    }

    [[gnu::noinline]] void grow_to(size_t new_cap) {
        void* volatile raw = _mr->allocate(new_cap, alignof(Char));
        void* p = raw;
        if (p == nullptr) [[unlikely]] {
            SMALLSTRING_THROW_BAD_ALLOC();
        }
        auto* next = static_cast<Char*>(p);
        if (_size > 0) {
            std::memcpy(next, cur_buf(), _size);
        }
        if (_ext != nullptr) {
            _mr->deallocate(_ext, _cap, alignof(Char));
        }
        _ext = next;
        _cap = new_cap;
    }

    std::pmr::memory_resource* _mr;
    Char* _ext{nullptr};
    size_t _size{0};
    size_t _cap{kStackCap};
    Char _inline[kStackCap]{};
};

using umbra_string_builder = basic_umbra_string_builder<char, std::char_traits<char>, true>;
using umbra_byte_string_builder = basic_umbra_string_builder<char, std::char_traits<char>, false>;

static_assert(sizeof(umbra_string) == 16, "umbra_string must be 16 bytes");
static_assert(sizeof(umbra_byte_string) == 16, "umbra_byte_string must be 16 bytes");
static_assert(std::is_trivially_copyable_v<umbra_string>, "umbra_string must be trivially copyable");
static_assert(std::is_trivially_copyable_v<umbra_byte_string>, "umbra_byte_string must be trivially copyable");
static_assert(std::is_trivially_destructible_v<umbra_string>, "umbra_string must be trivially destructible");
static_assert(std::is_trivially_destructible_v<umbra_byte_string>, "umbra_byte_string must be trivially destructible");

}  // namespace small

namespace std {

template <typename Char, typename Traits, bool NullTerminated>
struct hash<small::basic_umbra_string<Char, Traits, NullTerminated>>
{
    auto operator()(const small::basic_umbra_string<Char, Traits, NullTerminated>& str) const noexcept -> std::size_t {
        return std::hash<std::basic_string_view<Char, Traits>>{}(str.view());
    }
};

}  // namespace std

#endif  // owned by module smallstring
