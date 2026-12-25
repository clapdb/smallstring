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

// Owned by module `smallstring` when the consumer builds with modules (SMALLSTRING_USE_MODULE).
// {fmt} integration lives in `smallstring_fmt.hpp`; set SMALLSTRING_ENABLE_FMT=0 to avoid pulling
// <fmt/format.h> into textual consumers (always skipped inside SMALLSTRING_MODULE_INTERFACE).

#if !defined(SMALLSTRING_ENABLE_FMT)
#define SMALLSTRING_ENABLE_FMT 1
#endif

#if defined(SMALLSTRING_USE_MODULE) && !defined(SMALLSTRING_MODULE_INTERFACE)

import smallstring;

#if SMALLSTRING_ENABLE_FMT
#include "smallstring_fmt.hpp"
#endif

#else

#ifndef SMALLSTRING_MODULE_INTERFACE
#include <cassert>
#include <cctype>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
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
#endif  // !SMALLSTRING_MODULE_INTERFACE

#include "smallstring_core16.hpp"
#include "tinystring_core.hpp"

namespace small {

template <typename Char,
          template <typename, template <typename, bool> class, class, class, bool, float> class Buffer =
            small_string_buffer,
          template <typename, bool> class Core = malloc_core, class Traits = std::char_traits<Char>,
          class Allocator = std::allocator<Char>, bool NullTerminated = true, float Growth = 1.5F>
class basic_small_string : private Buffer<Char, Core, Traits, Allocator, NullTerminated, Growth>
{
   public:
    using buffer_type = Buffer<Char, Core, Traits, Allocator, NullTerminated, Growth>;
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

    constexpr static size_type npos = std::numeric_limits<size_type>::max();

    struct initialized_later
    {};

   private:
    using view_type = std::basic_string_view<Char, Traits>;

    [[nodiscard, gnu::always_inline]] static constexpr auto to_pos(size_t pos) noexcept -> size_t {
        return pos == view_type::npos ? npos : pos;
    }

   public:
    // --- Constructors & destructor ---

    constexpr basic_small_string(initialized_later /*unused*/, size_t new_string_size,
                                 const Allocator& allocator = Allocator())
        : buffer_type(allocator) {
        if (new_string_size > max_size()) [[unlikely]] {
            SMALLSTRING_THROW_LENGTH_ERROR("basic_small_string exceeds max capacity");
        }
        buffer_type::initial_allocate(new_string_size);
    }

    static constexpr auto create_uninitialized_string(size_t new_string_size, const Allocator& allocator = Allocator())
      -> basic_small_string {
        return basic_small_string(initialized_later{}, new_string_size, allocator);
    }

    constexpr basic_small_string([[maybe_unused]] const Allocator& allocator = Allocator()) noexcept
        : buffer_type(allocator) {}

    constexpr basic_small_string(size_t count, Char ch, [[maybe_unused]] const Allocator& allocator = Allocator())
        : buffer_type(allocator) {
        buffer_type::init_fill(count, ch);
    }

    constexpr basic_small_string(const basic_small_string& other) : buffer_type(other.get_allocator()) {
        buffer_type::init_copy_from(other);
    }

    constexpr basic_small_string(const basic_small_string& other, const Allocator& allocator) : buffer_type(allocator) {
        buffer_type::init_copy_from(other);
    }

    constexpr basic_small_string(const basic_small_string& other, size_t pos,
                                 const Allocator& allocator = Allocator())
        : basic_small_string(other, pos, npos, allocator) {}

    constexpr basic_small_string(basic_small_string&& other,
                                 [[maybe_unused]] const Allocator& allocator = Allocator()) noexcept
        : buffer_type(std::move(other), allocator) {}

    constexpr basic_small_string(basic_small_string&& other, size_t pos,
                                 const Allocator& allocator = Allocator())
        : basic_small_string(other, pos, npos, allocator) {}

    constexpr basic_small_string(const basic_small_string& other, size_t pos, size_t count,
                                 const Allocator& allocator = Allocator())
        : buffer_type(allocator) {
        size_type remaining = 0;
        if (!safe::try_bounded_sub(other.length(), pos, &remaining)) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("substr: pos is out of range");
        }
        buffer_type::init_from_bytes(other.data() + pos, detail::min_val<size_t>(count, remaining));
    }

    constexpr basic_small_string(basic_small_string&& other, size_t pos, size_t count,
                                 const Allocator& allocator = Allocator())
        : basic_small_string(std::as_const(other), pos, count, allocator) {}

    constexpr basic_small_string(const Char* s, size_t count, [[maybe_unused]] const Allocator& allocator = Allocator())
        : buffer_type(allocator) {
        buffer_type::init_from_bytes(s, count);
    }

    constexpr basic_small_string(const Char* s, [[maybe_unused]] const Allocator& allocator = Allocator())
        : basic_small_string(s, Traits::length(s), allocator) {}

    template <class InputIt>
        requires (!std::is_integral_v<InputIt>)
    constexpr basic_small_string(InputIt first, InputIt last, [[maybe_unused]] const Allocator& allocator = Allocator())
        : basic_small_string(initialized_later{}, [&] {
              if constexpr (std::forward_iterator<InputIt>) {
                  return safe::narrow_or_trap<size_type>(std::distance(first, last));
              } else {
                  return size_type{0};
              }
          }(), allocator) {
        if constexpr (std::forward_iterator<InputIt>) {
            detail::copy_range(first, last, begin());
        } else {
            // Input iterator copies can share state; never pre-consume the range.
            for (; first != last; ++first) {
                push_back(*first);
            }
        }
    }

    constexpr basic_small_string(std::initializer_list<Char> ilist,
                                 [[maybe_unused]] const Allocator& allocator = Allocator())
        : basic_small_string(initialized_later{}, ilist.size(), allocator) {
        detail::copy_range(ilist.begin(), ilist.end(), begin());
    }

    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, view_type> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    constexpr basic_small_string(const StringViewLike& s, [[maybe_unused]] const Allocator& allocator = Allocator())
        : basic_small_string(initialized_later{}, s.size(), allocator) {
        detail::copy_range(s.begin(), s.end(), begin());
    }

    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, const Char*> &&
                 !std::is_convertible_v<const StringViewLike&, view_type>)
    constexpr basic_small_string(const StringViewLike& s, size_type pos, size_type n,
                                 [[maybe_unused]] const Allocator& allocator = Allocator())
        : basic_small_string(initialized_later{}, n, allocator) {
        detail::copy_range(s.begin() + pos, s.begin() + pos + n, begin());
    }

    basic_small_string(std::nullptr_t /*unused*/) : buffer_type(Allocator{}) {
        SMALLSTRING_THROW_LOGIC_ERROR("basic_small_string cannot be initialized with nullptr");
    }

    ~basic_small_string() noexcept = default;

    [[nodiscard]] constexpr auto get_allocator() const -> Allocator { return buffer_type::get_allocator(); }
    [[nodiscard, gnu::always_inline]] constexpr auto is_inline() const noexcept -> bool { return buffer_type::is_inline(); }
    [[nodiscard, gnu::always_inline]] constexpr auto is_external() const noexcept -> bool {
        return buffer_type::is_external();
    }

    // --- Assignment ---

    auto operator=(const basic_small_string& other) -> basic_small_string& {
        if (this == &other) [[unlikely]] {
            return *this;
        }
        return assign(other.data(), other.size());
    }

    auto operator=(basic_small_string&& other) noexcept -> basic_small_string& {
        if (this == &other) [[unlikely]] {
            return *this;
        }
        buffer_type::move_assign(std::move(other));
        return *this;
    }

    auto operator=(const Char* s) -> basic_small_string& { return assign(s, Traits::length(s)); }

    auto operator=(Char ch) -> basic_small_string& { return assign(size_t{1}, ch); }

    auto operator=(std::initializer_list<Char> ilist) -> basic_small_string& {
        return assign(ilist.begin(), ilist.size());
    }

    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, view_type> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    auto operator=(const StringViewLike& s) -> basic_small_string& {
        return assign(s.data(), s.size());
    }

    auto operator=(std::nullptr_t) -> basic_small_string& = delete;

    auto assign(size_t count, Char ch) -> basic_small_string& {
        Assert(count <= std::numeric_limits<size_type>::max(),
               "assign: count should be less than the max value of size_type");
        const auto size_type_count = safe::narrow_or_trap<size_type>(count);
        buffer_type::template reserve_capacity<false>(size_type_count);
        std::memset(buffer_type::get_buffer(), ch, count);
        buffer_type::set_size(size_type_count);
        return *this;
    }

    [[gnu::always_inline]] auto assign(const basic_small_string& str) -> basic_small_string& {
        if (this == &str) [[unlikely]] {
            return *this;
        }
        return assign(str.data(), str.size());
    }

    auto assign(const basic_small_string& str, size_t pos, size_t count = npos) -> basic_small_string& {
        size_type remaining = 0;
        if (!safe::try_bounded_sub(str.length(), pos, &remaining)) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("assign: input pos is out of range");
        }
        const size_type copy_len = safe::narrow_or_trap<size_type>(detail::min_val<size_t>(count, remaining));
        if (this == &str) [[unlikely]] {
            auto* buffer = buffer_type::get_buffer();
            std::memmove(buffer, buffer + pos, copy_len);
            buffer_type::set_size(copy_len);
            return *this;
        }
        return assign(str.data() + pos, copy_len);
    }

    auto assign(basic_small_string&& gone) noexcept -> basic_small_string& {
        if (this == &gone) [[unlikely]] {
            return *this;
        }
        buffer_type::move_assign(std::move(gone));
        return *this;
    }

    auto assign(const Char* s, size_type count) -> basic_small_string& {
        SMALLSTRING_CHECK(s != nullptr || count == 0);
        if (this->assign_inline(s, count)) {
            return *this;
        }
        buffer_type::template reserve_capacity<false>(count);
        auto* buffer = buffer_type::get_buffer();
        if (count != 0) {
            std::memmove(buffer, s, count);
        }
        buffer_type::set_size(count);
        return *this;
    }

    auto assign(const Char* s, size_t count) -> basic_small_string& {
        SMALLSTRING_CHECK(count <= max_size());
        return assign(s, safe::narrow_or_trap<size_type>(count));
    }

    auto assign(const Char* s) -> basic_small_string& { return assign(s, Traits::length(s)); }

    template <class InputIt>
    auto assign(InputIt first, InputIt last) -> basic_small_string& {
        if constexpr (std::contiguous_iterator<InputIt> &&
                      std::is_same_v<typename std::iterator_traits<InputIt>::value_type, Char>) {
            const auto count = std::distance(first, last);
            if (count == 0) {
                clear();
                return *this;
            }
            const auto size_type_count = safe::narrow_or_trap<size_type>(count);
            Assert(size_type_count < std::numeric_limits<size_type>::max(),
                   "assign: count should be non-negative and less than the max value of size_type");
            return assign(std::to_address(first), size_type_count);
        } else {
            // Reverse and other non-contiguous iterators can alias this string.
            basic_small_string snapshot(first, last, buffer_type::get_allocator());
            return assign(snapshot.data(), snapshot.size());
        }
    }

    auto assign(std::initializer_list<Char> ilist) -> basic_small_string& {
        return assign(ilist.begin(), ilist.size());
    }

    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, view_type> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    auto assign(const StringViewLike& s) -> basic_small_string& {
        return assign(s.data(), s.size());
    }

    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, const Char*> &&
                 !std::is_convertible_v<const StringViewLike&, view_type>)
    auto assign(const StringViewLike& s, size_t pos, size_t n = npos) -> basic_small_string& {
        size_t remaining = 0;
        if (!safe::checked_sub_size(s.size(), pos, &remaining)) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("assign: input pos is out of range");
        }
        return assign(s + pos, detail::min_val<size_t>(n, remaining));
    }

    // --- Element access ---

    [[nodiscard]] constexpr auto at(size_t pos) -> reference {
        if (pos >= size()) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("at: pos is out of range");
        }
        return *(buffer_type::get_buffer() + pos);
    }

    [[nodiscard]] constexpr auto at(size_t pos) const -> const_reference {
        if (pos >= size()) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("at: pos is out of range");
        }
        return *(data() + pos);
    }

    constexpr auto operator[](size_t pos) -> reference {
        if (pos >= size()) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("operator []: pos is out of range");
        }
        return *(buffer_type::get_buffer() + pos);
    }

    constexpr auto operator[](size_t pos) const -> const_reference {
        if (pos >= size()) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("operator []: pos is out of range");
        }
        return *(data() + pos);
    }

    [[nodiscard]] constexpr auto front() noexcept -> reference {
        SMALLSTRING_CHECK(!empty());
        return *data();
    }

    [[nodiscard]] constexpr auto front() const noexcept -> const_reference {
        SMALLSTRING_CHECK(!empty());
        return *data();
    }

    [[nodiscard]] constexpr auto back() noexcept -> reference {
        auto idx = safe::range_from_u32(buffer_type::size());
        if (!idx.try_decrement()) [[unlikely]] {
            safe::trap();
        }
        return buffer_type::get_buffer()[idx.template to<size_type>()];
    }

    [[nodiscard]] constexpr auto back() const noexcept -> const_reference {
        auto idx = safe::range_from_u32(buffer_type::size());
        if (!idx.try_decrement()) [[unlikely]] {
            safe::trap();
        }
        return buffer_type::get_buffer()[idx.template to<size_type>()];
    }

    template <bool U = NullTerminated, typename = std::enable_if_t<U, std::true_type>>
    [[nodiscard, gnu::always_inline]] auto c_str() const noexcept -> const Char* {
        return buffer_type::get_buffer();
    }

    [[nodiscard, gnu::always_inline]] auto data() const noexcept -> const Char* { return buffer_type::get_buffer(); }
    [[nodiscard, gnu::always_inline]] auto data() noexcept -> Char* { return buffer_type::get_buffer(); }

    // --- Iterators ---

    [[nodiscard]] constexpr auto begin() noexcept -> iterator { return data(); }
    [[nodiscard]] constexpr auto begin() const noexcept -> const_iterator { return data(); }
    [[nodiscard]] constexpr auto cbegin() const noexcept -> const_iterator { return data(); }
    [[nodiscard]] constexpr auto end() noexcept -> iterator { return buffer_type::end(); }
    [[nodiscard]] constexpr auto end() const noexcept -> const_iterator { return buffer_type::end(); }
    [[nodiscard]] constexpr auto cend() const noexcept -> const_iterator { return buffer_type::end(); }
    [[nodiscard]] constexpr auto rbegin() noexcept -> reverse_iterator { return reverse_iterator(end()); }
    [[nodiscard]] constexpr auto rbegin() const noexcept -> const_reverse_iterator {
        return const_reverse_iterator(end());
    }
    [[nodiscard]] constexpr auto crbegin() const noexcept -> const_reverse_iterator {
        return const_reverse_iterator(end());
    }
    [[nodiscard]] constexpr auto rend() noexcept -> reverse_iterator { return reverse_iterator{begin()}; }
    [[nodiscard]] constexpr auto rend() const noexcept -> const_reverse_iterator {
        return const_reverse_iterator(begin());
    }
    [[nodiscard]] constexpr auto crend() const noexcept -> const_reverse_iterator {
        return const_reverse_iterator(begin());
    }

    // --- Capacity ---

    [[nodiscard, gnu::always_inline]] constexpr auto empty() const noexcept -> bool { return size() == 0; }
    [[nodiscard, gnu::always_inline]] constexpr auto size() const noexcept -> size_t { return buffer_type::size(); }
    [[nodiscard, gnu::always_inline]] constexpr auto length() const noexcept -> size_type {
        return buffer_type::size();
    }

    [[nodiscard, gnu::always_inline]] constexpr auto max_size() const noexcept -> size_type {
        return Core<Char, NullTerminated>::max_size();
    }

    constexpr void reserve(size_t new_cap) {
        Assert(new_cap <= std::numeric_limits<size_type>::max(), "new_cap exceeds size_type maximum");
        buffer_type::template reserve_capacity<true>(safe::narrow_or_trap<size_type>(new_cap));
    }

    [[nodiscard, gnu::always_inline]] constexpr auto capacity() const noexcept -> size_type {
        return buffer_type::capacity();
    }

    constexpr void shrink_to_fit() { buffer_type::shrink_to_fit(); }

    // --- Modifiers ---

    constexpr void clear() noexcept { buffer_type::clear_buffer(); }

    constexpr auto insert(size_t index, size_t count, Char ch) -> basic_small_string& {
        if (count == 0) [[unlikely]] {
            return *this;
        }
        size_type tail = 0;
        if (!safe::try_bounded_sub(length(), index, &tail)) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("index is out of range");
        }
        Assert(count <= std::numeric_limits<size_type>::max(),
               "insert: count should be less than the max value of size_type");
        const auto size_type_count = safe::narrow_or_trap<size_type>(count);
        buffer_type::allocate_more(size_type_count);
        auto* buffer = buffer_type::get_buffer();
        if (tail > 0) [[likely]] {
            std::memmove(buffer + index + count, buffer + index, tail);
        }
        std::memset(buffer + index, ch, count);
        buffer_type::increase_size(size_type_count);
        return *this;
    }

    constexpr auto insert(size_t index, const Char* str) -> basic_small_string& {
        return insert(index, str, Traits::length(str));
    }

    constexpr auto insert(size_t index, const Char* str, size_t count) -> basic_small_string& {
        if (count == 0) [[unlikely]] {
            return *this;
        }
        const auto old_size = length();
        size_type tail = 0;
        if (!safe::try_bounded_sub(old_size, index, &tail)) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("index is out of range");
        }
        const auto buffer_address = reinterpret_cast<std::uintptr_t>(buffer_type::get_buffer());
        const auto source_address = reinterpret_cast<std::uintptr_t>(str);
        size_t offset = 0;
        if (safe::checked_sub_size(source_address, buffer_address, &offset) &&
            (offset < old_size || (NullTerminated && offset == old_size))) {
            // Both reallocation and shifting the tail can invalidate the source.
            basic_small_string snapshot(str, count, buffer_type::get_allocator());
            return insert(index, snapshot.data(), snapshot.size());
        }
        const auto size_type_count = safe::narrow_or_trap<size_type>(count);
        buffer_type::allocate_more(size_type_count);
        auto* buffer = buffer_type::get_buffer();
        if (tail > 0) [[likely]] {
            std::memmove(buffer + index + count, buffer + index, tail);
        }
        std::memcpy(buffer + index, str, count);
        buffer_type::increase_size(size_type_count);
        return *this;
    }

    constexpr auto insert(size_t index, const basic_small_string& other) -> basic_small_string& {
        return insert(index, other.data(), other.size());
    }

    constexpr auto insert(size_t index, const basic_small_string& str, size_t other_index, size_t count = npos)
      -> basic_small_string& {
        return insert(index, str.substr(other_index, count));
    }

    constexpr auto insert(const_iterator pos, Char ch) -> iterator { return insert(pos, 1, ch); }

    constexpr auto insert(const_iterator pos, size_t count, Char ch) -> iterator {
        const auto index = safe::checked_ptr_diff(pos, begin());
        insert(index, count, ch);
        return begin() + index;
    }

    template <class InputIt>
    constexpr auto insert(const_iterator pos, InputIt first, InputIt last) -> iterator {
        static_assert(std::is_same_v<typename std::iterator_traits<InputIt>::value_type, Char>,
                      "the value type of the input iterator is not the same as the char type");
        const auto index = safe::checked_ptr_diff(pos, cbegin());
        if constexpr (std::contiguous_iterator<InputIt>) {
            const auto count = std::distance(first, last);
            if (count == 0) {
                return begin() + index;
            }
            const auto size_type_count = safe::narrow_or_trap<size_type>(count);
            insert(index, std::to_address(first), size_type_count);
        } else {
            basic_small_string snapshot(first, last, buffer_type::get_allocator());
            insert(index, snapshot.data(), snapshot.size());
        }
        return begin() + index;
    }

    constexpr auto insert(const_iterator pos, std::initializer_list<Char> ilist) -> iterator {
        return insert(pos, ilist.begin(), ilist.end());
    }

    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, view_type> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    constexpr auto insert(const_iterator pos, const StringViewLike& t) -> iterator {
        const auto index = safe::checked_ptr_diff(pos, begin());
        insert(index, t.data(), safe::narrow_or_trap<size_type>(t.size()));
        return begin() + index;
    }

    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, view_type> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    constexpr auto insert(const_iterator pos, const StringViewLike& t, size_t pos2, size_t count = npos) -> iterator {
        const auto sub = t.substr(pos2, count);
        const auto index = safe::checked_ptr_diff(pos, begin());
        insert(index, sub.data(), sub.size());
        return begin() + index;
    }

    auto erase(size_t index = 0, size_t count = npos) -> basic_small_string& {
        const auto old_size = length();
        size_type tail = 0;
        if (!safe::try_bounded_sub(old_size, index, &tail)) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("erase: index is out of range");
        }
        const size_type real_count = safe::narrow_or_trap<size_type>(detail::min_val<size_t>(count, tail));
        if (real_count == 0) [[unlikely]] {
            return *this;
        }
        size_type new_size = 0;
        size_type right_size = 0;
        if (!safe::try_bounded_sub(old_size, real_count, &new_size) ||
            !safe::try_bounded_sub(tail, real_count, &right_size)) [[unlikely]] {
            safe::trap();
        }
        Char* buffer_ptr = buffer_type::get_buffer();
        if (right_size > 0) {
            std::memmove(buffer_ptr + index, buffer_ptr + index + real_count, right_size);
        }
        buffer_type::set_size(new_size);
        return *this;
    }

    constexpr auto erase(const_iterator first) -> iterator {
        const auto index = safe::checked_ptr_diff(first, begin());
        return erase(index, 1).begin() + index;
    }

    constexpr auto erase(const_iterator first, const_iterator last) -> iterator {
        const auto index = safe::checked_ptr_diff(first, begin());
        return erase(index, safe::checked_ptr_diff(last, first)).begin() + index;
    }

    [[gnu::always_inline]] inline void push_back(Char c) { *buffer_type::prepare_append(1U) = c; }

    void pop_back() { buffer_type::pop_back_one(); }

    constexpr auto append(size_t count, Char c) -> basic_small_string& {
        if (count == 0) [[unlikely]] {
            return *this;
        }
        const auto size_type_count = safe::narrow_or_trap<size_type>(count);
        buffer_type::allocate_more(size_type_count);
        std::memset(end(), c, count);
        buffer_type::increase_size(size_type_count);
        return *this;
    }

    constexpr auto append(const basic_small_string& other) -> basic_small_string& {
        if (other.empty()) [[unlikely]] {
            return *this;
        }
        const auto other_size = other.buffer_type::size();
        if (this == &other) [[unlikely]] {
            buffer_type::allocate_more(other_size);
            std::memmove(end(), data(), other_size);
            buffer_type::increase_size(other_size);
            return *this;
        }
        buffer_type::allocate_more(other_size);
        std::memcpy(end(), other.data(), other_size);
        buffer_type::increase_size(other_size);
        return *this;
    }

    constexpr auto append(const basic_small_string& other, size_t pos, size_t count = npos) -> basic_small_string& {
        size_type remaining = 0;
        if (!safe::try_bounded_sub(other.length(), pos, &remaining)) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("append: pos is out of range");
        }
        if (count == 0) [[unlikely]] {
            return *this;
        }
        return append(other.data() + pos, detail::min_val<size_t>(count, remaining));
    }

    constexpr auto append(const Char* s, size_t count) -> basic_small_string& {
        if (count == 0) [[unlikely]] {
            return *this;
        }
        const auto size_type_count = safe::narrow_or_trap<size_type>(count);
        if (!buffer_type::has_spare_capacity(size_type_count)) {
            const auto old_size = buffer_type::size();
            const auto buffer_address = reinterpret_cast<std::uintptr_t>(buffer_type::get_buffer());
            const auto source_address = reinterpret_cast<std::uintptr_t>(s);
            size_t offset = 0;
            const bool aliased = safe::checked_sub_size(source_address, buffer_address, &offset) &&
                (offset < old_size || (NullTerminated && offset == old_size));
            buffer_type::grow_for_append(size_type_count);
            if (aliased) {
                s = buffer_type::get_buffer() + offset;
            }
        }
        std::memmove(end(), s, count);
        buffer_type::increase_size(size_type_count);
        return *this;
    }

    constexpr auto append(const Char* s) -> basic_small_string& { return append(s, Traits::length(s)); }

    template <class InputIt>
    constexpr auto append(InputIt first, InputIt last) -> basic_small_string& {
        static_assert(std::is_same_v<typename std::iterator_traits<InputIt>::value_type, Char>,
                      "the value type of the input iterator is not the same as the char type");
        if constexpr (std::contiguous_iterator<InputIt>) {
            const auto count = std::distance(first, last);
            if (count == 0) {
                return *this;
            }
            const auto size_type_count = safe::narrow_or_trap<size_type>(count);
            return append(std::to_address(first), size_type_count);
        } else {
            basic_small_string snapshot(first, last, buffer_type::get_allocator());
            return append(snapshot.data(), snapshot.size());
        }
    }

    constexpr auto append(std::initializer_list<Char> ilist) -> basic_small_string& {
        return append(ilist.begin(), ilist.size());
    }

    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, view_type> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    constexpr auto append(const StringViewLike& t) -> basic_small_string& {
        return append(t.data(), t.size());
    }

    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, view_type> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    constexpr auto append(const StringViewLike& s, size_t pos, size_t count = npos) -> basic_small_string& {
        size_t remaining = 0;
        if (!safe::checked_sub_size(s.size(), pos, &remaining)) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("append: pos is out of range");
        }
        return append(s.data() + pos, detail::min_val(count, remaining));
    }

    auto operator+=(const basic_small_string& other) -> basic_small_string& { return append(other); }
    auto operator+=(Char ch) -> basic_small_string& {
        push_back(ch);
        return *this;
    }
    auto operator+=(const Char* s) -> basic_small_string& { return append(s); }
    auto operator+=(std::initializer_list<Char> ilist) -> basic_small_string& { return append(ilist); }

    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, view_type> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    auto operator+=(const StringViewLike& t) -> basic_small_string& {
        return append(t);
    }

    // --- Replace ---

    auto replace(size_t pos, size_t count, size_t count2, Char ch) -> basic_small_string& {
        auto [cap, old_size] = buffer_type::get_capacity_and_size();
        size_type tail = 0;
        if (!safe::try_bounded_sub(old_size, pos, &tail)) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("replace: pos is out of range");
        }
        if (count2 == 0) [[unlikely]] {
            return erase(pos, count);
        }
        if (count2 > Core<Char, NullTerminated>::max_size()) [[unlikely]] {
            SMALLSTRING_THROW_LENGTH_ERROR("replace: resulting string exceeds max_size");
        }
        const size_type real_count = safe::narrow_or_trap<size_type>(detail::min_val<size_t>(count, tail));
        size_type cap_after_pos = 0;
        if (!safe::try_bounded_sub(cap, pos, &cap_after_pos)) [[unlikely]] {
            safe::trap();
        }

        if (real_count >= tail && count2 <= cap_after_pos) {
            std::memset(buffer_type::get_buffer() + pos, ch, count2);
            const size_t new_size = safe::checked_add_or_trap(pos, count2);
            buffer_type::set_size(safe::narrow_or_trap<size_type>(new_size));
            return *this;
        }
        if (real_count == count2) {
            std::memset(buffer_type::get_buffer() + pos, ch, count2);
            return *this;
        }
        size_type kept = 0;
        if (!safe::try_bounded_sub(old_size, real_count, &kept)) [[unlikely]] {
            safe::trap();
        }
        size_t new_size = 0;
        if (!safe::checked_add_size(kept, count2, &new_size) ||
            new_size > Core<Char, NullTerminated>::max_size()) [[unlikely]] {
            SMALLSTRING_THROW_LENGTH_ERROR("replace: resulting string exceeds max_size");
        }
        basic_small_string ret{initialized_later{}, new_size, buffer_type::get_allocator()};
        Char* p = ret.data();
        if (pos > 0) {
            std::memcpy(p, data(), pos);
            p += pos;
        }
        std::memset(p, ch, count2);
        p += count2;
        detail::copy_range(begin() + pos + real_count, end(), p);
        *this = std::move(ret);
        return *this;
    }

    auto replace(size_t pos, size_t count, const Char* str, size_t count2) -> basic_small_string& {
        auto [cap, old_size] = buffer_type::get_capacity_and_size();
        size_type tail = 0;
        if (!safe::try_bounded_sub(old_size, pos, &tail)) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("replace: pos is out of range");
        }
        if (count2 == 0) [[unlikely]] {
            return erase(pos, count);
        }
        if (count2 > Core<Char, NullTerminated>::max_size()) [[unlikely]] {
            SMALLSTRING_THROW_LENGTH_ERROR("replace: resulting string exceeds max_size");
        }
        const size_type real_count = safe::narrow_or_trap<size_type>(detail::min_val<size_t>(count, tail));
        size_type cap_after_pos = 0;
        if (!safe::try_bounded_sub(cap, pos, &cap_after_pos)) [[unlikely]] {
            safe::trap();
        }

        if (real_count >= tail && count2 <= cap_after_pos) {
            std::memmove(buffer_type::get_buffer() + pos, str, count2);
            const size_t new_size = safe::checked_add_or_trap(pos, count2);
            buffer_type::set_size(safe::narrow_or_trap<size_type>(new_size));
            return *this;
        }
        if (real_count == count2) {
            std::memmove(buffer_type::get_buffer() + pos, str, count2);
            return *this;
        }
        size_type kept = 0;
        if (!safe::try_bounded_sub(old_size, real_count, &kept)) [[unlikely]] {
            safe::trap();
        }
        size_t new_size = 0;
        if (!safe::checked_add_size(kept, count2, &new_size) ||
            new_size > Core<Char, NullTerminated>::max_size()) [[unlikely]] {
            SMALLSTRING_THROW_LENGTH_ERROR("replace: resulting string exceeds max_size");
        }
        basic_small_string ret{initialized_later{}, new_size, buffer_type::get_allocator()};
        Char* p = ret.data();
        if (pos > 0) {
            std::memcpy(p, data(), pos);
            p += pos;
        }
        std::memcpy(p, str, count2);
        p += count2;
        detail::copy_range(begin() + pos + real_count, end(), p);
        *this = std::move(ret);
        return *this;
    }

    auto replace(size_t pos, size_t count, const basic_small_string& other) -> basic_small_string& {
        return replace(pos, count, other.data(), other.size());
    }

    auto replace(const_iterator first, const_iterator last, const basic_small_string& other) -> basic_small_string& {
        return replace(safe::checked_ptr_diff(first, begin()), safe::checked_ptr_diff(last, first), other.data(),
                       other.size());
    }

    auto replace(size_t pos, size_t count, const basic_small_string& other, size_t pos2, size_t count2 = npos)
      -> basic_small_string& {
        return replace(pos, count, other.substr(pos2, count2));
    }

    auto replace(const_iterator first, const_iterator last, const Char* cstr, size_t count2) -> basic_small_string& {
        return replace(safe::checked_ptr_diff(first, begin()), safe::checked_ptr_diff(last, first), cstr, count2);
    }

    auto replace(size_t pos, size_t count, const Char* cstr) -> basic_small_string& {
        return replace(pos, count, cstr, traits_type::length(cstr));
    }

    auto replace(const_iterator first, const_iterator last, const Char* cstr) -> basic_small_string& {
        return replace(safe::checked_ptr_diff(first, begin()), safe::checked_ptr_diff(last, first), cstr,
                       traits_type::length(cstr));
    }

    auto replace(const_iterator first, const_iterator last, size_t count, Char ch) -> basic_small_string& {
        return replace(safe::checked_ptr_diff(first, begin()), safe::checked_ptr_diff(last, first), count, ch);
    }

    template <class InputIt>
    auto replace(const_iterator first, const_iterator last, InputIt first2, InputIt last2) -> basic_small_string& {
        static_assert(std::is_same_v<typename std::iterator_traits<InputIt>::value_type, Char>,
                      "the value type of the input iterator is not the same as the char type");
        const auto pos_diff = std::distance(cbegin(), first);
        const auto count_diff = std::distance(first, last);
        if (count_diff < 0) [[unlikely]] {
            SMALLSTRING_THROW_INVALID_ARGUMENT("the range is invalid");
        }
        const size_t pos = safe::narrow_or_trap<size_t>(pos_diff);
        const size_t count = safe::narrow_or_trap<size_t>(count_diff);
        if constexpr (std::contiguous_iterator<InputIt>) {
            const auto count2_diff = std::distance(first2, last2);
            Assert(count2_diff >= 0, "the source range is invalid");
            if (count2_diff == 0) {
                return erase(pos, count);
            }
            const size_t count2 = safe::narrow_or_trap<size_t>(count2_diff);
            return replace(pos, count, std::to_address(first2), count2);
        } else {
            basic_small_string snapshot(first2, last2, buffer_type::get_allocator());
            return replace(pos, count, snapshot.data(), snapshot.size());
        }
    }

    auto replace(const_iterator first, const_iterator last, std::initializer_list<Char> ilist) -> basic_small_string& {
        return replace(first, last, ilist.begin(), ilist.end());
    }

    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, view_type> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    auto replace(const_iterator first, const_iterator last, const StringViewLike& view) -> basic_small_string& {
        return replace(first, last, view.data(), view.size());
    }

    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, view_type> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    auto replace(size_t pos, size_t count, const StringViewLike& view, size_t pos2, size_t count2 = npos)
      -> basic_small_string& {
        size_t remaining = 0;
        if (!safe::checked_sub_size(view.size(), pos2, &remaining)) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("replace: pos2 is out of range");
        }
        count2 = detail::min_val(count2, remaining);
        const auto* source = view.data();
        if (pos2 != 0) {
            source += pos2;
        }
        return replace(pos, count, source, count2);
    }

    // --- Copy, resize, swap ---

    auto copy(Char* dest, size_t count = npos, size_t pos = 0) const -> size_t {
        size_type remaining = 0;
        if (!safe::try_bounded_sub(length(), pos, &remaining)) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("copy's pos > size()");
        }
        count = detail::min_val<size_t>(count, remaining);
        if (count > 0) {
            std::memcpy(dest, data() + pos, count);
        }
        return count;
    }

    void resize(size_t count, Char ch = Char{}) {
        Assert(count <= std::numeric_limits<size_type>::max(), "count exceeds size_type maximum");
        const auto size_type_count = safe::narrow_or_trap<size_type>(count);
        auto [cap, old_size] = buffer_type::get_capacity_and_size();
        size_type grow_len = 0;
        if (!safe::try_bounded_sub(size_type_count, old_size, &grow_len) || grow_len == 0) [[likely]] {
            buffer_type::set_size(size_type_count);
            return;
        }
        if (size_type_count > cap) {
            buffer_type::template reserve_capacity<true>(size_type_count);
        }
        std::memset(data() + old_size, ch, grow_len);
        buffer_type::set_size(size_type_count);
    }

    void swap(basic_small_string& other) noexcept { buffer_type::swap(other); }

    // --- Search (delegates to std::basic_string_view<Char, Traits>) ---

    [[nodiscard]] constexpr auto find(const Char* str, size_t pos, size_t count) const -> size_t {
        return to_pos(view().find(str, pos, count));
    }

    [[nodiscard]] constexpr auto find(const Char* needle, size_t pos = 0) const -> size_t {
        return to_pos(view().find(needle, pos));
    }

    [[nodiscard]] constexpr auto find(const basic_small_string& other, size_t pos = 0) const -> size_t {
        return to_pos(view().find(other.view(), pos));
    }

    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, view_type> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    [[nodiscard]] constexpr auto find(const StringViewLike& needle, size_t pos = 0) const -> size_t {
        return to_pos(view().find(view_type(needle), pos));
    }

    [[nodiscard]] constexpr auto find(Char ch, size_t pos = 0) const -> size_t {
        return to_pos(view().find(ch, pos));
    }

    [[nodiscard]] constexpr auto rfind(const Char* str, size_t pos, size_t str_length) const -> size_t {
        return to_pos(view().rfind(str, pos, str_length));
    }

    [[nodiscard]] constexpr auto rfind(const Char* needle, size_t pos = npos) const -> size_t {
        return to_pos(view().rfind(needle, pos));
    }

    [[nodiscard]] constexpr auto rfind(const basic_small_string& other, size_t pos = npos) const -> size_t {
        return to_pos(view().rfind(other.view(), pos));
    }

    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, view_type> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    [[nodiscard]] constexpr auto rfind(const StringViewLike& needle, size_t pos = npos) const -> size_t {
        return to_pos(view().rfind(view_type(needle), pos));
    }

    [[nodiscard]] constexpr auto rfind(Char ch, size_t pos = npos) const -> size_t {
        return to_pos(view().rfind(ch, pos));
    }

    [[nodiscard]] constexpr auto find_first_of(const Char* str, size_t pos, size_t count) const -> size_t {
        return to_pos(view().find_first_of(str, pos, count));
    }

    [[nodiscard]] constexpr auto find_first_of(const Char* str, size_t pos = 0) const -> size_t {
        return to_pos(view().find_first_of(str, pos));
    }

    [[nodiscard]] constexpr auto find_first_of(const basic_small_string& other, size_t pos = 0) const -> size_t {
        return to_pos(view().find_first_of(other.view(), pos));
    }

    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, view_type> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    [[nodiscard]] constexpr auto find_first_of(const StringViewLike& chars, size_t pos = 0) const -> size_t {
        return to_pos(view().find_first_of(view_type(chars), pos));
    }

    [[nodiscard]] constexpr auto find_first_of(Char ch, size_t pos = 0) const -> size_t {
        return to_pos(view().find_first_of(ch, pos));
    }

    [[nodiscard]] constexpr auto find_first_not_of(const Char* str, size_t pos, size_t count) const -> size_t {
        return to_pos(view().find_first_not_of(str, pos, count));
    }

    [[nodiscard]] constexpr auto find_first_not_of(const Char* str, size_t pos = 0) const -> size_t {
        return to_pos(view().find_first_not_of(str, pos));
    }

    [[nodiscard]] constexpr auto find_first_not_of(const basic_small_string& other, size_t pos = 0) const -> size_t {
        return to_pos(view().find_first_not_of(other.view(), pos));
    }

    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, view_type> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    [[nodiscard]] constexpr auto find_first_not_of(const StringViewLike& chars, size_t pos = 0) const -> size_t {
        return to_pos(view().find_first_not_of(view_type(chars), pos));
    }

    [[nodiscard]] constexpr auto find_first_not_of(Char ch, size_t pos = 0) const -> size_t {
        return to_pos(view().find_first_not_of(ch, pos));
    }

    [[nodiscard]] constexpr auto find_last_of(const Char* str, size_t pos, size_t count) const -> size_t {
        return to_pos(view().find_last_of(str, pos, count));
    }

    [[nodiscard]] constexpr auto find_last_of(const Char* str, size_t pos = npos) const -> size_t {
        return to_pos(view().find_last_of(str, pos));
    }

    [[nodiscard]] constexpr auto find_last_of(const basic_small_string& other, size_t pos = npos) const -> size_t {
        return to_pos(view().find_last_of(other.view(), pos));
    }

    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, view_type> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    [[nodiscard]] constexpr auto find_last_of(const StringViewLike& chars, size_t pos = npos) const -> size_t {
        return to_pos(view().find_last_of(view_type(chars), pos));
    }

    [[nodiscard]] constexpr auto find_last_of(Char ch, size_t pos = npos) const -> size_t {
        return to_pos(view().find_last_of(ch, pos));
    }

    [[nodiscard]] constexpr auto find_last_not_of(const Char* str, size_t pos, size_t count) const -> size_t {
        return to_pos(view().find_last_not_of(str, pos, count));
    }

    [[nodiscard]] constexpr auto find_last_not_of(const Char* str, size_t pos = npos) const -> size_t {
        return to_pos(view().find_last_not_of(str, pos));
    }

    [[nodiscard]] constexpr auto find_last_not_of(const basic_small_string& other, size_t pos = npos) const -> size_t {
        return to_pos(view().find_last_not_of(other.view(), pos));
    }

    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, view_type> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    [[nodiscard]] constexpr auto find_last_not_of(const StringViewLike& chars, size_t pos = npos) const -> size_t {
        return to_pos(view().find_last_not_of(view_type(chars), pos));
    }

    [[nodiscard]] constexpr auto find_last_not_of(Char ch, size_t pos = npos) const -> size_t {
        return to_pos(view().find_last_not_of(ch, pos));
    }

    // --- Views, equality, comparison, predicates, substr ---

    [[nodiscard, gnu::always_inline]] constexpr auto view() const noexcept -> view_type {
        return buffer_type::get_string_view();
    }

    [[nodiscard, gnu::always_inline]] auto equals(const basic_small_string& other) const noexcept -> bool {
        return buffer_type::equals(other);
    }

    [[nodiscard, gnu::always_inline]] auto equals(const Char* rhs_data, size_t rhs_size) const noexcept -> bool {
        return buffer_type::equals(rhs_data, rhs_size);
    }

    [[nodiscard, gnu::always_inline]] constexpr auto compare(const basic_small_string& other) const noexcept -> int {
        return buffer_type::compare(other);
    }

    [[nodiscard]] constexpr auto compare(size_t pos, size_t count, const basic_small_string& other) const -> int {
        return compare(pos, count, other.data(), other.size());
    }

    [[nodiscard]] constexpr auto compare(size_t pos1, size_t count1, const basic_small_string& other, size_t pos2,
                                         size_t count2 = npos) const -> int {
        size_type remaining = 0;
        if (!safe::try_bounded_sub(other.length(), pos2, &remaining)) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("compare: pos2 is out of range");
        }
        count2 = detail::min_val<size_t>(count2, remaining);
        return compare(pos1, count1, other.data() + pos2, count2);
    }

    [[nodiscard]] constexpr auto compare(const Char* str) const noexcept -> int {
        return view().compare(view_type(str));
    }

    [[nodiscard]] constexpr auto compare(size_t pos, size_t count, const Char* str) const -> int {
        return compare(pos, count, str, traits_type::length(str));
    }

    [[nodiscard]] constexpr auto compare(size_t pos1, size_t count1, const Char* str, size_t count2) const -> int {
        size_type remaining = 0;
        if (!safe::try_bounded_sub(length(), pos1, &remaining)) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("compare: pos1 is out of range");
        }
        count1 = detail::min_val<size_t>(count1, remaining);
        const auto r = traits_type::compare(data() + pos1, str, detail::min_val<size_t>(count1, count2));
        return r != 0 ? r : (count1 > count2 ? 1 : (count1 < count2 ? -1 : 0));
    }

    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, view_type> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    [[nodiscard]] constexpr auto compare(const StringViewLike& rhs) const noexcept -> int {
        return view().compare(view_type(rhs));
    }

    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, view_type> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    [[nodiscard]] constexpr auto compare(size_t pos, size_t count, const StringViewLike& rhs) const -> int {
        return compare(pos, count, rhs.data(), rhs.size());
    }

    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, view_type> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    [[nodiscard]] constexpr auto compare(size_t pos1, size_t count1, const StringViewLike& rhs, size_t pos2,
                                         size_t count2 = npos) const -> int {
        size_t remaining = 0;
        if (!safe::checked_sub_size(rhs.size(), pos2, &remaining)) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("compare: pos2 is out of range");
        }
        count2 = detail::min_val<size_t>(count2, remaining);
        return compare(pos1, count1, rhs.data() + pos2, count2);
    }

    [[nodiscard]] constexpr auto starts_with(view_type prefix) const noexcept -> bool {
        return view().starts_with(prefix);
    }

    [[nodiscard]] constexpr auto starts_with(Char ch) const noexcept -> bool { return view().starts_with(ch); }

    [[nodiscard]] constexpr auto starts_with(const Char* str) const noexcept -> bool {
        return view().starts_with(str);
    }

    [[nodiscard]] constexpr auto ends_with(view_type suffix) const noexcept -> bool {
        return view().ends_with(suffix);
    }

    [[nodiscard]] constexpr auto ends_with(Char ch) const noexcept -> bool { return view().ends_with(ch); }

    [[nodiscard]] constexpr auto ends_with(const Char* str) const noexcept -> bool { return view().ends_with(str); }

    [[nodiscard]] constexpr auto contains(view_type sub) const noexcept -> bool { return view().contains(sub); }
    [[nodiscard]] constexpr auto contains(Char ch) const noexcept -> bool { return view().contains(ch); }
    [[nodiscard]] constexpr auto contains(const Char* str) const noexcept -> bool { return view().contains(str); }

    [[nodiscard]] constexpr auto substr(size_t pos = 0, size_t count = npos) const& -> basic_small_string {
        size_type remaining = 0;
        if (!safe::try_bounded_sub(length(), pos, &remaining)) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("substr: pos is out of range");
        }
        return basic_small_string{data() + pos, detail::min_val<size_t>(count, remaining), get_allocator()};
    }

    [[nodiscard]] constexpr auto substr(size_t pos = 0, size_t count = npos) && -> basic_small_string {
        size_type remaining = 0;
        if (!safe::try_bounded_sub(length(), pos, &remaining)) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("substr: pos is out of range");
        }
        erase(0, pos);
        if (count < remaining) {
            resize(count);
        }
        return std::move(*this);
    }

    [[nodiscard, gnu::always_inline]] inline operator view_type() const noexcept {
        return buffer_type::get_string_view();
    }
};  // class basic_small_string

// --- Stream I/O ---

template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
inline auto operator<<(std::basic_ostream<Char, Traits>& os,
                       const basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>& str)
  -> std::basic_ostream<Char, Traits>& {
    return os << str.view();
}

template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
inline auto operator>>(std::basic_istream<Char, Traits>& is,
                       basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>& str)
  -> std::basic_istream<Char, Traits>& {
    using istream_type = std::basic_istream<Char, Traits>;
    typename istream_type::sentry sentry(is);
    size_t extracted = 0;
    typename istream_type::iostate err = istream_type::goodbit;
    if (sentry) {
        const auto width = is.width();
        const size_t limit = (width > 0) ? safe::narrow_or_trap<size_t>(width) : safe::widen_size(str.max_size());
        str.erase();
        for (auto got = is.rdbuf()->sgetc(); extracted < limit; ++extracted) {
            if (got == Traits::eof()) {
                err |= istream_type::eofbit;
                is.width(0);
                break;
            }
            if (std::isspace(got)) {
                break;
            }
            str.push_back(Traits::to_char_type(got));
            got = is.rdbuf()->snextc();
        }
    }
    if (!extracted) {
        err |= istream_type::failbit;
    }
    if (err) {
        is.setstate(err);
    }
    is.width(0);
    return is;
}

// --- Concatenation operators ---

template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
inline auto operator+(const basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>& lhs,
                      const basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>& rhs)
  -> basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth> {
    auto result = lhs;
    result.append(rhs);
    return result;
}

template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
inline auto operator+(const basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>& lhs,
                      const Char* rhs)
  -> basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth> {
    auto result = lhs;
    result.append(rhs);
    return result;
}

template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
inline auto operator+(const basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>& lhs,
                      Char rhs) -> basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth> {
    auto result = lhs;
    result.push_back(rhs);
    return result;
}

template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
inline auto operator+(const Char* lhs,
                      const basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>& rhs)
  -> basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth> {
    return basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>(lhs, rhs.get_allocator()) +
           rhs;
}

template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
inline auto operator+(Char lhs,
                      const basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>& rhs)
  -> basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth> {
    return basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>(1, lhs,
                                                                                             rhs.get_allocator()) +
           rhs;
}

template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
inline auto operator+(basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>&& lhs,
                      basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>&& rhs)
  -> basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth> {
    auto result = std::move(lhs);
    result.append(rhs);
    return result;
}

template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
inline auto operator+(basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>&& lhs,
                      const basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>& rhs)
  -> basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth> {
    auto result = std::move(lhs);
    result.append(rhs);
    return result;
}

template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
inline auto operator+(basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>&& lhs,
                      const Char* rhs)
  -> basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth> {
    auto result = std::move(lhs);
    result.append(rhs);
    return result;
}

template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
inline auto operator+(basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>&& lhs, Char rhs)
  -> basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth> {
    auto result = std::move(lhs);
    result.push_back(rhs);
    return result;
}

template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
inline auto operator+(const basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>& lhs,
                      basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>&& rhs)
  -> basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth> {
    auto result = lhs;
    result.append(rhs);
    return result;
}

template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
inline auto operator+(const Char* lhs,
                      basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>&& rhs)
  -> basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth> {
    return basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>(lhs, rhs.get_allocator()) +
           std::move(rhs);
}

template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
inline auto operator+(Char lhs, basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>&& rhs)
  -> basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth> {
    return basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>(1, lhs,
                                                                                             rhs.get_allocator()) +
           std::move(rhs);
}

// --- C++20/23 comparison operators (== and <=> synthesize !=, <, <=, >, >= and reversed orders) ---

template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
[[nodiscard, gnu::always_inline]] inline auto operator==(
  const basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>& lhs,
  const basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>& rhs) noexcept -> bool {
    return lhs.equals(rhs);
}

template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
[[nodiscard, gnu::always_inline]] inline auto operator<=>(
  const basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>& lhs,
  const basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>& rhs) noexcept
  -> std::strong_ordering {
    return lhs.compare(rhs) <=> 0;
}

template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, class STDAllocator, bool NullTerminated,
          float Growth>
[[nodiscard, gnu::always_inline]] inline auto operator==(
  const basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>& lhs,
  const std::basic_string<Char, Traits, STDAllocator>& rhs) noexcept -> bool {
    return lhs.equals(rhs.data(), rhs.size());
}

template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, class STDAllocator, bool NullTerminated,
          float Growth>
[[nodiscard, gnu::always_inline]] inline auto operator<=>(
  const basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>& lhs,
  const std::basic_string<Char, Traits, STDAllocator>& rhs) noexcept -> std::strong_ordering {
    return lhs.view().compare(std::basic_string_view<Char, Traits>(rhs.data(), rhs.size())) <=> 0;
}

template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
[[nodiscard, gnu::always_inline]] inline auto operator==(
  const basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>& lhs,
  const Char* rhs) noexcept -> bool {
    return lhs.equals(rhs, Traits::length(rhs));
}

template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
[[nodiscard, gnu::always_inline]] inline auto operator<=>(
  const basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>& lhs,
  const Char* rhs) noexcept -> std::strong_ordering {
    return lhs.view().compare(std::basic_string_view<Char, Traits>(rhs, Traits::length(rhs))) <=> 0;
}

template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
[[nodiscard, gnu::always_inline]] inline auto operator==(
  const basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>& lhs,
  std::basic_string_view<Char, Traits> rhs) noexcept -> bool {
    return lhs.equals(rhs.data(), rhs.size());
}

template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
[[nodiscard, gnu::always_inline]] inline auto operator<=>(
  const basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>& lhs,
  std::basic_string_view<Char, Traits> rhs) noexcept -> std::strong_ordering {
    return lhs.view().compare(rhs) <=> 0;
}

// --- Public string aliases ---

// 16-byte 2-state Pure-SSO small_string (14B NUL-terminated / 15B byte string inline)
using small_string = basic_small_string<char>;
using small_byte_string =
  basic_small_string<char, small_string_buffer, malloc_core, std::char_traits<char>, std::allocator<char>, false>;

static_assert(sizeof(small_string) == 16, "small_string must be 16 bytes");
static_assert(sizeof(small_byte_string) == 16, "small_byte_string must be 16 bytes");

// 8-byte compact tiny_string (6B NUL-terminated / 7B byte string inline)
using tiny_string =
  basic_small_string<char, tiny_string_buffer, tiny_malloc_core, std::char_traits<char>, std::allocator<char>, true>;
using tiny_byte_string =
  basic_small_string<char, tiny_string_buffer, tiny_malloc_core, std::char_traits<char>, std::allocator<char>, false>;

static_assert(sizeof(tiny_string) == 8, "tiny_string must be 8 bytes");
static_assert(sizeof(tiny_byte_string) == 8, "tiny_byte_string must be 8 bytes");

template <typename String>
auto to_small_string(const char* value) -> String {
    return String{value};
}

template <typename String>
auto to_small_string(const std::string& value) -> String {
    return String{value};
}

template <typename String>
auto to_small_string(std::string_view view) -> String {
    return String{view};
}

}  // namespace small

namespace small::pmr {
// 16-byte Pure-SSO + 8-byte PMR allocator = 24 bytes
using small_string = basic_small_string<char, small_string_buffer, pmr_core, std::char_traits<char>,
                                        std::pmr::polymorphic_allocator<char>, true>;
using small_byte_string = basic_small_string<char, small_string_buffer, pmr_core, std::char_traits<char>,
                                             std::pmr::polymorphic_allocator<char>, false>;

static_assert(sizeof(small_string) == 24, "pmr::small_string must be 24 bytes");
static_assert(sizeof(small_byte_string) == 24, "pmr::small_byte_string must be 24 bytes");

// 8-byte compact tiny_string + 8-byte PMR allocator = 16 bytes
using tiny_string = basic_small_string<char, tiny_string_buffer, tiny_pmr_core, std::char_traits<char>,
                                       std::pmr::polymorphic_allocator<char>, true>;
using tiny_byte_string = basic_small_string<char, tiny_string_buffer, tiny_pmr_core, std::char_traits<char>,
                                            std::pmr::polymorphic_allocator<char>, false>;

static_assert(sizeof(tiny_string) == 16, "pmr::tiny_string must be 16 bytes");
static_assert(sizeof(tiny_byte_string) == 16, "pmr::tiny_byte_string must be 16 bytes");

template <typename String>
auto to_small_string(const char* value, std::pmr::polymorphic_allocator<char> allocator) -> String {
    return String{value, safe::narrow_or_trap<typename String::size_type>(std::strlen(value)), allocator};
}

template <typename String>
auto to_small_string(const std::string& value, std::pmr::polymorphic_allocator<char> allocator) -> String {
    return String{value, allocator};
}

template <typename String>
auto to_small_string(std::string_view view, std::pmr::polymorphic_allocator<char> allocator) -> String {
    return String{view, allocator};
}

}  // namespace small::pmr

namespace small {

struct transparent_string_hash {
    using is_transparent = void;

    [[nodiscard]] auto operator()(std::string_view sv) const noexcept -> std::size_t {
        return std::hash<std::string_view>{}(sv);
    }

    [[nodiscard]] auto operator()(const std::string& s) const noexcept -> std::size_t {
        return std::hash<std::string_view>{}(s);
    }

    [[nodiscard]] auto operator()(const char* s) const noexcept -> std::size_t {
        return std::hash<std::string_view>{}(s);
    }

    template <typename Char,
              template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
              template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
    [[nodiscard]] auto operator()(
      const basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>& str) const noexcept
      -> std::size_t {
        return std::hash<std::string_view>{}(str.view());
    }
};

namespace detail {

template <typename T>
inline constexpr bool is_content_string_v = false;

template <typename Char, typename Traits, typename Alloc>
inline constexpr bool is_content_string_v<std::basic_string<Char, Traits, Alloc> > = true;

template <typename Char, typename Traits>
inline constexpr bool is_content_string_v<std::basic_string_view<Char, Traits> > = true;

template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
inline constexpr bool
  is_content_string_v<basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth> > = true;

template <typename T>
concept content_string_like =
  is_content_string_v<std::remove_cvref_t<T> > || requires { typename std::remove_cvref_t<T>::is_content_string_tag; };

}  // namespace detail

struct transparent_string_equal
{
    using is_transparent = void;

    template <typename T1, typename T2>
    [[nodiscard, gnu::always_inline]] auto operator()(const T1& lhs, const T2& rhs) const noexcept -> bool {
        if constexpr ((detail::content_string_like<T1> || detail::content_string_like<T2>) && requires {
                          lhs == rhs;
                          requires std::is_convertible_v<decltype(lhs == rhs), bool>;
                      }) {
            return lhs == rhs;
        } else {
            return std::string_view(lhs) == std::string_view(rhs);
        }
    }
};

struct transparent_string_less
{
    using is_transparent = void;

    template <typename T1, typename T2>
    [[nodiscard, gnu::always_inline]] auto operator()(const T1& lhs, const T2& rhs) const noexcept -> bool {
        if constexpr ((detail::content_string_like<T1> || detail::content_string_like<T2>) && requires {
                          lhs < rhs;
                          requires std::is_convertible_v<decltype(lhs < rhs), bool>;
                      }) {
            return lhs < rhs;
        } else {
            return std::string_view(lhs) < std::string_view(rhs);
        }
    }
};

}  // namespace small

namespace std {

template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
struct hash<small::basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>>
{
    using argument_type = small::basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>;
    using result_type = std::size_t;

    auto operator()(const argument_type& str) const noexcept -> result_type {
        return std::hash<std::basic_string_view<Char, Traits>>{}(str.view());
    }
};

}  // namespace std

#if SMALLSTRING_ENABLE_FMT && !defined(SMALLSTRING_MODULE_INTERFACE)
#include "smallstring_fmt.hpp"
#endif

#endif  // owned by module smallstring
