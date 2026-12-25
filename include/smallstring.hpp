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
    /// STL-compatible type definitions for template specialization and trait access
    using buffer_type =
      Buffer<Char, Core, Traits, Allocator, NullTerminated, Growth>;  ///< Underlying buffer management type
    using value_type = typename Traits::char_type;                    ///< Character type (same as Char)
    using traits_type = Traits;                                       ///< Character traits class
    using allocator_type = Allocator;                                 ///< Memory allocator type
    using size_type = std::uint32_t;                                  ///< Size/index type (32-bit for space efficiency)
    using difference_type = typename std::allocator_traits<Allocator>::difference_type;  ///< Signed difference type

    /// Reference and pointer types for STL compatibility
    using reference = typename std::allocator_traits<Allocator>::value_type&;  ///< Mutable element reference
    using const_reference =
      const typename std::allocator_traits<Allocator>::value_type&;      ///< Immutable element reference
    using pointer = typename std::allocator_traits<Allocator>::pointer;  ///< Mutable element pointer
    using const_pointer =
      const typename std::allocator_traits<Allocator>::const_pointer;  ///< Immutable element pointer

    /// Iterator types for STL algorithms and range-based for loops
    using iterator = Char*;                                                ///< Mutable random access iterator
    using const_iterator = const Char*;                                    ///< Immutable random access iterator
    using reverse_iterator = std::reverse_iterator<iterator>;              ///< Mutable reverse iterator
    using const_reverse_iterator = std::reverse_iterator<const_iterator>;  ///< Immutable reverse iterator

    /// Standard "not found" sentinel value (maximum representable index)
    constexpr static size_type npos = std::numeric_limits<size_type>::max();

    /**
     * @brief Tag type for constructors that defer initialization
     * @note Used to create string objects that will be initialized later
     * @note Useful for performance-critical code that needs custom initialization
     */
    struct initialized_later
    {};

   public:
    /**
     * @brief Creates an uninitialized string with reserved capacity
     * @param new_string_size Size to reserve for the string
     * @param allocator Allocator instance to use for memory management
     * @note String data is uninitialized and must be filled manually
     */
    constexpr basic_small_string(initialized_later /*unused*/, size_t new_string_size,
                                 const Allocator& allocator = Allocator())
        : buffer_type(allocator) {
        Assert((static_cast<uint64_t>(static_cast<size_type>(new_string_size)) +
                Core<Char, NullTerminated>::median_long_buffer_header_size()) <= std::numeric_limits<size_type>::max(),
               "the new_string_size should be less than the max value of size_type");
        buffer_type::initial_allocate(static_cast<size_type>(new_string_size));
    }

    /**
     * @brief Creates an uninitialized string with specific buffer type and size
     * @param type_and_size Buffer type and size configuration
     * @param new_string_size Size to allocate for the string
     * @param allocator Allocator instance to use for memory management
     * @note Advanced constructor for explicit buffer type control
     */
    constexpr basic_small_string(initialized_later /*unused*/, buffer_type_and_size<size_type> type_and_size,
                                 size_t new_string_size, const Allocator& allocator = Allocator())
        : buffer_type(allocator) {
        Assert(new_string_size <= std::numeric_limits<size_type>::max(), "new_string_size exceeds size_type maximum");
        buffer_type::initial_allocate(type_and_size, static_cast<size_type>(new_string_size));
    }

    /**
     * @brief Static factory method to create an uninitialized string
     * @param new_string_size Size to reserve for the string
     * @param allocator Allocator instance to use for memory management
     * @return Uninitialized string with reserved capacity
     * @note Preferred over direct constructor for clarity
     */
    static constexpr auto create_uninitialized_string(size_t new_string_size, const Allocator& allocator = Allocator())
      -> basic_small_string {
        return basic_small_string(initialized_later{}, new_string_size, allocator);
    }

    /**
     * @brief Default constructor creates an empty string
     * @param allocator Allocator instance to use for memory management
     * @note Creates empty string with no allocation
     */
    constexpr basic_small_string([[maybe_unused]] const Allocator& allocator = Allocator()) noexcept
        : buffer_type(allocator) {}

    /**
     * @brief Fill constructor creates string with repeated character
     * @param count Number of characters to create
     * @param ch Character to repeat
     * @param allocator Allocator instance to use for memory management
     * @note Creates string like "aaaaa" if ch='a' and count=5
     */
    constexpr basic_small_string(size_t count, Char ch, [[maybe_unused]] const Allocator& allocator = Allocator())
        : buffer_type(allocator) {
        buffer_type::init_fill(count, ch);
    }

    /**
     * @brief Copy constructor creates deep copy of another string
     * @param other String to copy from
     * @note Allocates new memory and copies all data
     */
    constexpr basic_small_string(const basic_small_string& other) : buffer_type(other.get_allocator()) {
        buffer_type::init_copy_from(other);
    }

    /**
     * @brief Copy constructor with different allocator
     * @param other String to copy from
     * @param allocator Different allocator to use for the copy
     * @note Creates copy using specified allocator instead of other's allocator
     */
    constexpr basic_small_string(const basic_small_string& other, const Allocator& allocator) : buffer_type(allocator) {
        buffer_type::init_copy_from(other);
    }

    /**
     * @brief Copy constructor from substring starting at position
     * @param other String to copy from
     * @param pos Starting position in other string
     * @param allocator Allocator instance to use
     * @note Creates copy of other[pos:] (from pos to end)
     */
    constexpr basic_small_string(const basic_small_string& other, size_t pos,
                                 [[maybe_unused]] const Allocator& allocator = Allocator())
        : basic_small_string(other.substr(pos)) {}

    /**
     * @brief Move constructor transfers ownership from another string
     * @param other String to move from (will be left in valid but unspecified state)
     * @param allocator Allocator instance to use
     * @note Efficient transfer of resources without copying data
     */
    constexpr basic_small_string(basic_small_string&& other,
                                 [[maybe_unused]] const Allocator& allocator = Allocator()) noexcept
        : buffer_type(std::move(other), allocator) {}

    /**
     * @brief Move constructor from substring starting at position
     * @param other String to move from
     * @param pos Starting position in other string
     * @param allocator Allocator instance to use
     * @note Creates new string from other[pos:] using move semantics
     */
    constexpr basic_small_string(basic_small_string&& other, size_t pos,
                                 [[maybe_unused]] const Allocator& allocator = Allocator())
        : basic_small_string{other.substr(pos)} {}

    /**
     * @brief Copy constructor from substring with position and count
     * @param other String to copy from
     * @param pos Starting position in other string
     * @param count Number of characters to copy
     * @param allocator Allocator instance to use
     * @note Creates copy of other[pos:pos+count]
     */
    constexpr basic_small_string(const basic_small_string& other, size_t pos, size_t count,
                                 [[maybe_unused]] const Allocator& allocator = Allocator())
        : basic_small_string{other.substr(pos, count)} {}

    /**
     * @brief Move constructor from substring with position and count
     * @param other String to move from
     * @param pos Starting position in other string
     * @param count Number of characters to copy
     * @param allocator Allocator instance to use
     * @note Creates new string from other[pos:pos+count] using move semantics
     */
    constexpr basic_small_string(basic_small_string&& other, size_t pos, size_t count,
                                 [[maybe_unused]] const Allocator& allocator = Allocator())
        : basic_small_string{other.substr(pos, count), allocator} {}

    /**
     * @brief Constructor from C-string with explicit length
     * @param s Pointer to character array (may contain null characters)
     * @param count Number of characters to copy from s
     * @param allocator Allocator instance to use
     * @note Does not require null termination, copies exactly count characters
     */
    constexpr basic_small_string(const Char* s, size_t count, [[maybe_unused]] const Allocator& allocator = Allocator())
        : buffer_type(allocator) {
        buffer_type::init_from_bytes(s, count);
    }

    /**
     * @brief Constructor from null-terminated C-string
     * @param s Null-terminated character array
     * @param allocator Allocator instance to use
     * @note Automatically calculates length using Traits::length
     */
    constexpr basic_small_string(const Char* s, [[maybe_unused]] const Allocator& allocator = Allocator())
        : basic_small_string(s, Traits::length(s), allocator) {}

    /**
     * @brief Constructor from iterator range
     * @tparam InputIt Input iterator type
     * @param first Iterator to beginning of range
     * @param last Iterator to end of range
     * @param allocator Allocator instance to use
     * @note Creates string by copying elements from [first, last)
     */
    template <class InputIt>
        requires (!std::is_integral_v<InputIt>)
    constexpr basic_small_string(InputIt first, InputIt last, [[maybe_unused]] const Allocator& allocator = Allocator())
        : basic_small_string(initialized_later{}, [&] {
              if constexpr (std::forward_iterator<InputIt>) {
                  return static_cast<size_type>(std::distance(first, last));
              } else {
                  return size_type{0};
              }
          }(), allocator) {
        if constexpr (std::forward_iterator<InputIt>) {
            detail::copy_range(first, last, begin());
        } else {
            // Input iterator copies can share state; never pre-consume the range.
            for (; first != last; ++first) push_back(*first);
        }
    }

    /**
     * @brief Constructor from initializer list
     * @param ilist Initializer list of characters
     * @param allocator Allocator instance to use
     * @note Enables syntax like small_string{'h', 'e', 'l', 'l', 'o'}
     */
    constexpr basic_small_string(std::initializer_list<Char> ilist,
                                 [[maybe_unused]] const Allocator& allocator = Allocator())
        : basic_small_string(initialized_later{}, ilist.size(), allocator) {
        detail::copy_range(ilist.begin(), ilist.end(), begin());
    }

    /**
     * @brief Constructor from string_view-like objects
     * @tparam StringViewLike Type convertible to string_view but not to Char*
     * @param s String view-like object to copy from
     * @param allocator Allocator instance to use
     * @note Accepts std::string_view and similar types
     */
    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, std::basic_string_view<Char, Traits>> and
                 not std::is_convertible_v<const StringViewLike&, const Char*>)
    constexpr basic_small_string(const StringViewLike& s, [[maybe_unused]] const Allocator& allocator = Allocator())
        : basic_small_string(initialized_later{}, s.size(), allocator) {
        detail::copy_range(s.begin(), s.end(), begin());
    }

    /**
     * @brief Constructor from string-like object with position and length
     * @tparam StringViewLike Type convertible to Char* but not to string_view
     * @param s String-like object to copy from
     * @param pos Starting position in s
     * @param n Number of characters to copy
     * @param allocator Allocator instance to use
     * @note Specialized for types that behave like character arrays
     */
    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, const Char*> and
                 not std::is_convertible_v<const StringViewLike&, std::basic_string_view<Char, Traits>>)
    constexpr basic_small_string(const StringViewLike& s, size_type pos, size_type n,
                                 [[maybe_unused]] const Allocator& allocator = Allocator())
        : basic_small_string(initialized_later{}, n, allocator) {
        detail::copy_range(s.begin() + pos, s.begin() + pos + n, begin());
    }

    /**
     * @brief Deleted constructor for nullptr - prevents accidental null initialization
     * @param unused nullptr parameter (explicitly unused)
     * @throws std::logic_error Always throws to prevent nullptr initialization
     * @note This constructor exists to provide clear error message for nullptr usage
     */
    basic_small_string(std::nullptr_t /*unused*/) : buffer_type(Allocator{}) {
        SMALLSTRING_THROW_LOGIC_ERROR("basic_small_string cannot be initialized with nullptr");
    }

    /**
     * @brief Destructor automatically manages memory cleanup
     * @note Default destructor is sufficient due to RAII design
     */
    ~basic_small_string() noexcept = default;

    /**
     * @brief Returns the allocator used by the string
     * @return Copy of the allocator instance
     * @note Delegates to buffer_type::get_allocator()
     */
    [[nodiscard]] constexpr auto get_allocator() const -> Allocator { return buffer_type::get_allocator(); }

    /**
     * @brief Returns the current storage type of the string
     * @return Core type as size_type (0=Internal, 1=Short, 2=Median, 3=Long)
     * @note Used for debugging and performance analysis
     */
    [[nodiscard]] constexpr auto get_core_type() const -> size_type { return buffer_type::get_core_type(); }

    /**
     * @brief Copy assignment operator
     * @param other String to copy from
     * @return Reference to this string after assignment
     * @note Self-assignment safe, delegates to assign() for efficiency
     */
    auto operator=(const basic_small_string& other) -> basic_small_string& {
        if (this == &other) [[unlikely]] {
            return *this;
        }
        // assign the other to this
        return assign(other.data(), other.size());
    }

    /**
     * @brief Move assignment operator
     * @param other String to move from (will be left in valid but unspecified state)
     * @return Reference to this string after move
     * @note Self-assignment safe, efficient transfer of resources
     * @note Strong exception safety guarantee
     */
    auto operator=(basic_small_string&& other) noexcept -> basic_small_string& {
        if (this == &other) [[unlikely]] {
            return *this;
        }
        this->~basic_small_string();
        // call the move constructor
        new (this) basic_small_string(std::move(other));
        return *this;
    }

    /**
     * @brief Assignment from C-string
     * @param s Null-terminated string to assign from
     * @return Reference to this string after assignment
     * @note Length calculated automatically using Traits::length()
     */
    auto operator=(const Char* s) -> basic_small_string& { return assign(s, Traits::length(s)); }

    /**
     * @brief Assignment from single character
     * @param ch Character to assign (string becomes single-character string)
     * @return Reference to this string after assignment
     * @note Replaces entire string content with single character
     */
    auto operator=(Char ch) -> basic_small_string& {
        this->template static_assign<1>(ch);
        return *this;
    }

    /**
     * @brief Assignment from initializer list
     * @param ilist Initializer list of characters to assign
     * @return Reference to this string after assignment
     * @note Replaces entire string content with initializer list contents
     */
    auto operator=(std::initializer_list<Char> ilist) -> basic_small_string& {
        return assign(ilist.begin(), ilist.size());
    }

    /**
     * @brief Assignment from string view-like object
     * @tparam StringViewLike Type convertible to string_view but not to char*
     * @param s String view-like object to assign from
     * @return Reference to this string after assignment
     * @note Uses .data() and .size() methods from string view interface
     */
    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, std::basic_string_view<Char, Traits>> and
                 not std::is_convertible_v<const StringViewLike&, const Char*>)
    auto operator=(const StringViewLike& s) -> basic_small_string& {
        return assign(s.data(), s.size());
    }

    /// Nullptr assignment deleted - use clear() or assign() instead
    auto operator=(std::nullptr_t) -> basic_small_string& = delete;

    /**
     * @brief Assigns content by filling with character repetition
     * @tparam Safe Whether to perform safe buffer reservation (default: true)
     * @param count Number of characters to assign
     * @param ch Character to fill with
     * @return Reference to this string after assignment
     * @note Replaces entire string content with count copies of ch
     */
    template <bool Safe = true>
    auto assign(size_t count, Char ch) -> basic_small_string& {
        Assert(count <= std::numeric_limits<size_type>::max(),
               "assign: count should be less than the max value of size_type");
        auto size_type_count = static_cast<size_type>(count);
        if constexpr (Safe) {
            this->template buffer_reserve<buffer_type::Need0::No, false>(size_type_count);
        }
        auto* buffer = buffer_type::get_buffer();
        memset(buffer, ch, count);
        // do not use resize, to avoid the if checking
        buffer_type::set_size(size_type_count);

        return *this;
    }

    /**
     * @brief Assigns content from another string
     * @tparam Safe Whether to perform safe buffer operations (default: true)
     * @param str String to copy from
     * @return Reference to this string after assignment
     * @note Self-assignment safe, delegates to character array assignment
     */
    template <bool Safe = true>
    [[gnu::always_inline]] auto assign(const basic_small_string& str) -> basic_small_string& {
        if (this == &str) [[unlikely]] {
            return *this;
        }
        return assign<Safe>(str.data(), str.size());
    }

    /**
     * @brief Assigns substring from another string
     * @tparam Safe Whether to perform safe buffer operations (default: true)
     * @param str String to copy from
     * @param pos Starting position in source string
     * @param count Number of characters to copy (default: npos for all remaining)
     * @return Reference to this string after assignment
     * @throws std::out_of_range if pos > str.size()
     * @note Self-assignment safe with special handling for overlap
     */
    template <bool Safe = true>
    auto assign(const basic_small_string& str, size_t pos, size_t count = npos) -> basic_small_string& {
        auto other_size = str.size();
        if (pos > other_size) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("assign: input pos is out of range");
        }
        const size_t remaining = safe::checked_sub_or_trap(static_cast<size_t>(other_size), pos);
        if (this == &str) [[unlikely]] {
            // erase the other part
            count = detail::min_val<size_t>(count, remaining);
            auto* buffer = buffer_type::get_buffer();
            std::memmove(buffer, buffer + pos, count);
            buffer_type::set_size(static_cast<size_type>(count));
            return *this;
        }
        return assign<Safe>(str.data() + pos, detail::min_val<size_t>(count, remaining));
    }

    /**
     * @brief Move assigns from another string
     * @param gone String to move from (will be left in valid but unspecified state)
     * @return Reference to this string after assignment
     * @note Self-assignment safe, efficiently transfers resources using move constructor
     */
    auto assign(basic_small_string&& gone) noexcept -> basic_small_string& {
        if (this == &gone) [[unlikely]] {
            return *this;
        }
        this->~basic_small_string();
        // call the move constructor
        new (this) basic_small_string(std::move(gone));
        return *this;
    }

    /**
     * @brief Assigns content from character array
     * @tparam Safe Whether to perform safe buffer reservation (default: true)
     * @param s Pointer to character array (must not be nullptr)
     * @param count Number of characters to copy
     * @return Reference to this string after assignment
     * @note Uses memmove to handle potential overlap safely
     */
    template <bool Safe = true>
    auto assign(const Char* s, size_type count) -> basic_small_string& {
        SMALLSTRING_CHECK(s != nullptr || count == 0);
        if (this->assign_inline(s, count)) return *this;
        if constexpr (Safe) {
            this->template buffer_reserve<buffer_type::Need0::No, false>(count);
        }
        auto* buffer = buffer_type::get_buffer();
        // use memmove to handle the overlap
        if (count != 0) {
            std::memmove(buffer, s, count);
        }
        buffer_type::set_size(count);
        return *this;
    }

    /**
     * @brief Assigns content from character array with size_t count
     * @tparam Safe Whether to perform safe buffer operations (default: true)
     * @param s Pointer to character array
     * @param count Number of characters to copy (must fit in size_type)
     * @return Reference to this string after assignment
     * @note Converts size_t to size_type with bounds checking
     */
    template <bool Safe = true>
    auto assign(const Char* s, size_t count) -> basic_small_string& {
        SMALLSTRING_CHECK((count <= Core<Char, NullTerminated>::max_long_buffer_size()));
        return assign(s, static_cast<size_type>(count));
    }

    /**
     * @brief Assigns content from null-terminated string
     * @tparam Safe Whether to perform safe buffer operations (default: true)
     * @param s Null-terminated string to copy from
     * @return Reference to this string after assignment
     * @note Length determined automatically using Traits::length()
     */
    template <bool Safe = true>
    auto assign(const Char* s) -> basic_small_string& {
        return assign<Safe>(s, Traits::length(s));
    }

    /**
     * @brief Assigns content from iterator range
     * @tparam InputIt Input iterator type
     * @tparam Safe Whether to perform safe buffer operations (default: true)
     * @param first Iterator to beginning of range
     * @param last Iterator to end of range
     * @return Reference to this string after assignment
     * @note Contiguous ranges use overlap-safe assignment; other ranges are snapshotted
     */
    template <class InputIt, bool Safe = true>
    auto assign(InputIt first, InputIt last) -> basic_small_string& {
        if constexpr (std::contiguous_iterator<InputIt> &&
                      std::is_same_v<typename std::iterator_traits<InputIt>::value_type, Char>) {
            const auto count = std::distance(first, last);
            Assert(count >= 0 && static_cast<size_t>(count) < std::numeric_limits<size_type>::max(),
                   "assign: count should be non-negative and less than the max value of size_type");
            if (count == 0) {
                clear();
                return *this;
            }
            return assign<Safe>(std::to_address(first), static_cast<size_type>(count));
        } else {
            // Reverse and other non-contiguous iterators can alias this string.
            // Snapshot before writing; this also consumes input iterators once.
            basic_small_string snapshot(first, last, buffer_type::get_allocator());
            return assign<Safe>(snapshot.data(), snapshot.size());
        }
    }

    /**
     * @brief Assigns content from initializer list
     * @tparam Safe Whether to perform safe buffer operations (default: true)
     * @param ilist Initializer list of characters
     * @return Reference to this string after assignment
     * @note Delegates to iterator range assignment
     */
    template <bool Safe = true>
    auto assign(std::initializer_list<Char> ilist) -> basic_small_string& {
        return assign<decltype(ilist.begin()), Safe>(ilist.begin(), ilist.end());
    }

    /**
     * @brief Assigns content from string view-like object
     * @tparam StringViewLike Type convertible to string_view but not to char*
     * @tparam Safe Whether to perform safe buffer operations (default: true)
     * @param s String view-like object to copy from
     * @return Reference to this string after assignment
     * @note Uses .data() and .size() methods from string view interface
     */
    template <class StringViewLike, bool Safe = true>
        requires(std::is_convertible_v<const StringViewLike&, std::basic_string_view<Char, Traits>> and
                 not std::is_convertible_v<const StringViewLike&, const Char*>)
    auto assign(const StringViewLike& s) -> basic_small_string& {
        return assign<Safe>(s.data(), s.size());
    }

    /**
     * @brief Assigns substring from string-like object convertible to char*
     * @tparam StringViewLike Type convertible to char* but not to string_view
     * @tparam Safe Whether to perform safe buffer operations (default: true)
     * @param s String-like object to copy from
     * @param pos Starting position in source
     * @param n Number of characters to copy (default: npos for all remaining)
     * @return Reference to this string after assignment
     * @note Handles types that provide char* conversion but not string_view interface
     */
    template <class StringViewLike, bool Safe = true>
        requires(std::is_convertible_v<const StringViewLike&, const Char*> and
                 not std::is_convertible_v<const StringViewLike&, std::basic_string_view<Char, Traits>>)
    auto assign(const StringViewLike& s, size_t pos, size_t n = npos) -> basic_small_string& {
        return assign<Safe>(s + pos, detail::min_val<size_t>(n, s.size() - pos));
    }

    /**
     * @brief Accesses character at position with bounds checking
     * @tparam Safe Whether to perform bounds checking (default: true)
     * @param pos Position of character to access
     * @return Reference to character at position
     * @throws std::out_of_range if pos >= size() and Safe=true
     * @note Safe=false provides unchecked access for performance
     */
    template <bool Safe = true>
    [[nodiscard]] constexpr auto at(size_t pos) noexcept(not Safe) -> reference {
        if constexpr (Safe) {
            if (pos >= size()) [[unlikely]] {
                SMALLSTRING_THROW_OUT_OF_RANGE("at: pos is out of range");
            }
        }
        return *(buffer_type::get_buffer() + pos);
    }

    /**
     * @brief Accesses character at position with bounds checking (const version)
     * @tparam Safe Whether to perform bounds checking (default: true)
     * @param pos Position of character to access
     * @return Const reference to character at position
     * @throws std::out_of_range if pos >= size() and Safe=true
     * @note Safe=false provides unchecked access for performance
     */
    template <bool Safe = true>
    [[nodiscard]] constexpr auto at(size_t pos) const noexcept(not Safe) -> const_reference {
        if constexpr (Safe) {
            if (pos >= size()) [[unlikely]] {
                SMALLSTRING_THROW_OUT_OF_RANGE("at: pos is out of range");
            }
        }
        return *(data() + pos);
    }

    /**
     * @brief Array-style character access operator
     * @tparam Safe Whether to perform bounds checking (default: true)
     * @param pos Position of character to access
     * @return Reference to character at position
     * @throws std::out_of_range if pos >= size() and Safe=true
     * @note Provides familiar array syntax: string[index]
     */
    template <bool Safe = true>
    constexpr auto operator[](size_t pos) noexcept(not Safe) -> reference {
        if constexpr (Safe) {
            if (pos >= size()) [[unlikely]] {
                SMALLSTRING_THROW_OUT_OF_RANGE("operator []: pos is out of range");
            }
        }
        return *(buffer_type::get_buffer() + pos);
    }

    /**
     * @brief Array-style character access operator (const version)
     * @tparam Safe Whether to perform bounds checking (default: true)
     * @param pos Position of character to access
     * @return Const reference to character at position
     * @throws std::out_of_range if pos >= size() and Safe=true
     * @note Provides familiar array syntax: string[index]
     */
    template <bool Safe = true>
    constexpr auto operator[](size_t pos) const noexcept(not Safe) -> const_reference {
        if constexpr (Safe) {
            if (pos >= size()) [[unlikely]] {
                SMALLSTRING_THROW_OUT_OF_RANGE("operator []: pos is out of range");
            }
        }
        return *(data() + pos);
    }

    /**
     * @brief Accesses the first character in the string
     * @return Reference to first character
     * @note Undefined behavior if string is empty
     */
    [[nodiscard]] constexpr auto front() noexcept -> reference {
        SMALLSTRING_CHECK(!empty());
        return *reinterpret_cast<Char*>(data());
    }

    /**
     * @brief Accesses the first character in the string (const version)
     * @return Const reference to first character
     * @note Undefined behavior if string is empty
     */
    [[nodiscard]] constexpr auto front() const noexcept -> const_reference {
        SMALLSTRING_CHECK(!empty());
        return *data();
    }

    /**
     * @brief Accesses the last character in the string
     * @return Reference to last character
     * @note Undefined behavior if string is empty
     */
    [[nodiscard]] constexpr auto back() noexcept -> reference {
        auto size = buffer_type::size();
        SMALLSTRING_CHECK(size > 0);
        auto buffer = buffer_type::get_buffer();
        return buffer[safe::checked_sub_u32_or_trap(size, 1U)];
    }

    /**
     * @brief Accesses the last character in the string (const version)
     * @return Const reference to last character
     * @note Undefined behavior if string is empty
     */
    [[nodiscard]] constexpr auto back() const noexcept -> const_reference {
        auto size = buffer_type::size();
        SMALLSTRING_CHECK(size > 0);
        auto buffer = buffer_type::get_buffer();
        return buffer[safe::checked_sub_u32_or_trap(size, 1U)];
    }

    /**
     * @brief Returns pointer to null-terminated C-string
     * @return Const pointer to null-terminated character array
     * @note Only available when NullTerminated template parameter is true
     * @note Guaranteed to be null-terminated for C interoperability
     */
    template <bool U = NullTerminated, typename = std::enable_if_t<U, std::true_type>>
    [[nodiscard, gnu::always_inline]] auto c_str() const noexcept -> const Char* {
        return buffer_type::get_buffer();
    }

    /**
     * @brief Returns pointer to character data (const version)
     * @return Const pointer to character array
     * @note May or may not be null-terminated depending on NullTerminated template parameter
     */
    [[nodiscard, gnu::always_inline]] auto data() const noexcept -> const Char* { return buffer_type::get_buffer(); }

    /**
     * @brief Returns pointer to character data (mutable version)
     * @return Mutable pointer to character array
     * @note May or may not be null-terminated depending on NullTerminated template parameter
     */
    [[nodiscard, gnu::always_inline]] auto data() noexcept -> Char* { return buffer_type::get_buffer(); }

    /**
     * @brief Returns iterator to beginning of string
     * @return Mutable iterator pointing to first character
     * @note Enables range-based for loops and STL algorithms
     */
    [[nodiscard]] constexpr auto begin() noexcept -> iterator { return data(); }

    /**
     * @brief Returns const iterator to beginning of string
     * @return Const iterator pointing to first character
     * @note Read-only access for const strings
     */
    [[nodiscard]] constexpr auto begin() const noexcept -> const_iterator { return data(); }

    /**
     * @brief Returns const iterator to beginning of string
     * @return Const iterator pointing to first character
     * @note Explicitly const version, same as const begin()
     */
    [[nodiscard]] constexpr auto cbegin() const noexcept -> const_iterator { return data(); }

    /**
     * @brief Returns iterator to one past last character
     * @return Mutable iterator pointing past the end
     * @note Standard STL end iterator for range operations
     */
    [[nodiscard]] constexpr auto end() noexcept -> iterator { return buffer_type::end(); }

    /**
     * @brief Returns const iterator to one past last character
     * @return Const iterator pointing past the end
     * @note Read-only end iterator for const strings
     */
    [[nodiscard]] constexpr auto end() const noexcept -> const_iterator {
        return const_cast<basic_small_string*>(this)->end();
    }

    /**
     * @brief Returns const iterator to one past last character
     * @return Const iterator pointing past the end
     * @note Explicitly const version, same as const end()
     */
    [[nodiscard]] constexpr auto cend() const noexcept -> const_iterator {
        return const_cast<basic_small_string*>(this)->end();
    }

    /**
     * @brief Returns reverse iterator to last character
     * @return Mutable reverse iterator for backward iteration
     * @note Enables reverse iteration from end to beginning
     */
    [[nodiscard]] constexpr auto rbegin() noexcept -> reverse_iterator { return reverse_iterator(end()); }

    /**
     * @brief Returns const reverse iterator to last character
     * @return Const reverse iterator for backward iteration
     * @note Read-only reverse iteration for const strings
     */
    [[nodiscard]] constexpr auto rbegin() const noexcept -> const_reverse_iterator {
        return const_reverse_iterator(end());
    }

    /**
     * @brief Returns const reverse iterator to last character
     * @return Const reverse iterator for backward iteration
     * @note Explicitly const version, same as const rbegin()
     */
    [[nodiscard]] constexpr auto crbegin() const noexcept -> const_reverse_iterator {
        return const_reverse_iterator(end());
    }

    /**
     * @brief Returns reverse iterator to one before first character
     * @return Mutable reverse iterator marking reverse end
     * @note End marker for reverse iteration
     */
    [[nodiscard]] constexpr auto rend() noexcept -> reverse_iterator { return reverse_iterator{begin()}; }

    /**
     * @brief Returns const reverse iterator to one before first character
     * @return Const reverse iterator marking reverse end
     * @note Read-only end marker for reverse iteration
     */
    [[nodiscard]] constexpr auto rend() const noexcept -> const_reverse_iterator {
        return const_reverse_iterator(begin());
    }

    /**
     * @brief Returns const reverse iterator to one before first character
     * @return Const reverse iterator marking reverse end
     * @note Explicitly const version, same as const rend()
     */
    [[nodiscard]] constexpr auto crend() const noexcept -> const_reverse_iterator {
        return const_reverse_iterator(begin());
    }

    // capacity
    /**
     * @brief Checks if the string is empty
     * @return true if the string has no characters, false otherwise
     * @note Equivalent to size() == 0
     * @note Constexpr and noexcept for compile-time and exception-safe usage
     */
    [[nodiscard, gnu::always_inline]] constexpr auto empty() const noexcept -> bool { return size() == 0; }

    /**
     * @brief Returns the number of characters in the string
     * @return Current string length (number of characters)
     * @note Does not include null terminator in the count
     * @note Constant time operation for all storage types
     * @note Same as length() - provided for STL compatibility
     */
    [[nodiscard, gnu::always_inline]] constexpr auto size() const noexcept -> size_t { return buffer_type::size(); }

    /**
     * @brief Returns the number of characters in the string
     * @return Current string length (number of characters)
     * @note Identical to size() - provided for STL string compatibility
     * @note Does not include null terminator in the count
     * @note Constant time operation for all storage types
     */
    [[nodiscard, gnu::always_inline]] constexpr auto length() const noexcept -> size_type {
        return buffer_type::size();
    }

    /**
     * @brief The maximum number of elements that can be stored in the string.
     * the buffer largest size is 1 << 15, the cap occupy 2 bytes, so the max size is 1 << 15 - 2, is 65534
     */
    [[nodiscard, gnu::always_inline]] constexpr auto max_size() const noexcept -> size_type {
        return Core<Char, NullTerminated>::max_long_buffer_size();
    }

    /**
     * @brief Reserves storage capacity for at least new_cap characters
     * @param new_cap Minimum capacity to reserve
     * @note If new_cap > capacity(), reallocates to accommodate the new capacity
     * @note If new_cap <= capacity(), does nothing (no shrinking)
     * @note Preserves existing string content during reallocation
     * @note Enables null termination during buffer operations
     */
    constexpr auto reserve(size_t new_cap) -> void {
        Assert(new_cap <= std::numeric_limits<size_type>::max(), "new_cap exceeds size_type maximum");
        this->template buffer_reserve<buffer_type::Need0::Yes, true>(static_cast<size_type>(new_cap));
    }

    /**
     * @brief Returns the current storage capacity
     * @return Number of characters that can be stored without reallocation
     * @note Does not include space for null terminator in the count
     * @note For internal storage: returns embedded buffer capacity
     * @note For external storage: returns allocated buffer capacity minus headers
     * @note Avoid frequent calls in hot paths as it may be slow in some cases
     */
    [[nodiscard, gnu::always_inline]] constexpr auto capacity() const noexcept -> size_type {
        return buffer_type::capacity();
    }

    /**
     * @brief Reduces capacity to fit the current size
     * @note Requests removal of unused capacity to minimize memory usage
     * @note May reallocate to a smaller buffer if significant space can be saved
     * @note Implementation may choose not to shrink if overhead isn't justified
     * @note All iterators and references may be invalidated
     * @note Strong exception safety guarantee
     */
    constexpr auto shrink_to_fit() -> void {
#ifndef NDEBUG
        auto origin_core_type = buffer_type::get_core_type();
#endif

        auto [cap, size] = buffer_type::get_capacity_and_size();
        Assert(cap >= size, "cap should always be greater or equal to size");
        auto cap_and_type = buffer_type::calculate_new_buffer_size(size);
        if (cap > cap_and_type.buffer_size) {  // the cap is larger than the best cap, so need to shrink
            basic_small_string new_str{initialized_later{}, cap_and_type, size, buffer_type::get_allocator()};
            if (size > 0) [[likely]] {
                std::memcpy(new_str.data(), data(), size);
            }
            swap(new_str);
        }

#ifndef NDEBUG
        auto new_core_type = buffer_type::get_core_type();
        Assert(origin_core_type >= new_core_type, "the core type should stay or shrink");
#endif
    }

    // modifiers
    /**
     * @brief Clears string content without deallocating memory
     * @note Sets size to 0 and null terminates if NullTerminated=true
     * @note Capacity remains unchanged for performance
     */
    constexpr auto clear() noexcept -> void { buffer_type::set_size(0); }

    /**
     * @brief Inserts count copies of character at specified position
     * @tparam Safe Whether to perform bounds checking and automatic reallocation
     * @param index Position to insert at
     * @param count Number of characters to insert
     * @param ch Character to insert
     * @return Reference to this string
     * @throws std::out_of_range if index > size() and Safe=true
     */
    template <bool Safe = true>
    constexpr auto insert(size_t index, size_t count, Char ch) -> basic_small_string& {
        if (count == 0) [[unlikely]] {
            // do nothing
            return *this;
        }
        if (index > size()) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("index is out of range");
        }

        Assert(count <= std::numeric_limits<size_type>::max(),
               "insert: count should be less than the max value of size_type");
        auto size_type_count = static_cast<size_type>(count);

        if constexpr (Safe) {
            this->template allocate_more<buffer_type::Need0::No>(size_type_count);
        }
        auto old_size = size();
        auto* buffer = buffer_type::get_buffer();
        if (index < old_size) [[likely]] {
            // if index == old_size, do not need memmove
            std::memmove(buffer + index + count, buffer + index, old_size - index);
        }
        std::memset(buffer + index, ch, count);
        buffer_type::increase_size(size_type_count);
        return *this;
    }

    /**
     * @brief Inserts null-terminated C-string at specified position
     * @tparam Safe Whether to perform bounds checking and automatic reallocation
     * @param index Position to insert at
     * @param str Null-terminated string to insert
     * @return Reference to this string
     * @note For non-null-terminated strings, use insert(index, str, count)
     */
    template <bool Safe = true>
    constexpr auto insert(size_t index, const Char* str) -> basic_small_string& {
        return insert<Safe>(index, str, std::strlen(str));
    }

    /**
     * @brief Inserts character array of specified length at position
     * @tparam Safe Whether to perform bounds checking and automatic reallocation
     * @param index Position to insert at
     * @param str Character array to insert (may contain null characters)
     * @param count Number of characters to insert from str
     * @return Reference to this string
     * @throws std::out_of_range if index > size() and Safe=true
     */
    template <bool Safe = true>
    constexpr auto insert(size_t index, const Char* str, size_t count) -> basic_small_string& {
        if (count == 0) [[unlikely]] {
            // do nothing
            return *this;
        }
        auto old_size = size();
        if (index > old_size) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("index is out of range");
        }
        const auto buffer_address = reinterpret_cast<std::uintptr_t>(buffer_type::get_buffer());
        const auto source_address = reinterpret_cast<std::uintptr_t>(str);
        size_t offset = 0;
        if (safe::checked_sub_size(source_address, buffer_address, &offset) &&
            (offset < old_size || (NullTerminated && offset == old_size))) {
            // Both reallocation and shifting the tail can invalidate the source.
            basic_small_string snapshot(str, count, buffer_type::get_allocator());
            return insert<Safe>(index, snapshot.data(), snapshot.size());
        }
        // check if the capacity is enough
        if constexpr (Safe) {
            Assert(count <= std::numeric_limits<size_type>::max(), "count exceeds size_type maximum");
            this->template allocate_more<buffer_type::Need0::No>(static_cast<size_type>(count));
        }
        // by now, the capacity is enough
        // memmove the data to the new position
        auto* buffer = buffer_type::get_buffer();
        if (index < old_size) [[likely]] {
            std::memmove(buffer + index + count, buffer + index,
                         safe::checked_sub_or_trap(static_cast<size_t>(old_size), index));
        }
        // set the new data
        std::memcpy(buffer + index, str, count);
        buffer_type::increase_size(static_cast<size_type>(count));
        return *this;
    }

    /**
     * @brief Inserts another small_string at specified position
     * @tparam Safe Whether to perform bounds checking and automatic reallocation
     * @param index Position to insert at
     * @param other String to insert
     * @return Reference to this string
     */
    template <bool Safe = true>
    constexpr auto insert(size_t index, const basic_small_string& other) -> basic_small_string& {
        return insert<Safe>(index, other.data(), other.size());
    }

    /**
     * @brief Inserts substring of another string at specified position
     * @tparam Safe Whether to perform bounds checking and automatic reallocation
     * @param index Position to insert at
     * @param str Source string
     * @param other_index Starting position in source string
     * @param count Number of characters to insert (npos = to end)
     * @return Reference to this string
     */
    template <bool Safe = true>
    constexpr auto insert(size_t index, const basic_small_string& str, size_t other_index, size_t count = npos)
      -> basic_small_string& {
        return insert<Safe>(index, str.substr(other_index, count));
    }

    /**
     * @brief Inserts single character at iterator position
     * @tparam Safe Whether to perform bounds checking and automatic reallocation
     * @param pos Iterator position to insert at
     * @param ch Character to insert
     * @return Iterator to the inserted character
     */
    template <bool Safe = true>
    constexpr auto insert(const_iterator pos, Char ch) -> iterator {
        return insert<Safe>(pos, 1, ch);
    }

    /**
     * @brief Inserts count copies of character at iterator position
     * @tparam Safe Whether to perform bounds checking and automatic reallocation
     * @param pos Iterator position to insert at
     * @param count Number of characters to insert
     * @param ch Character to insert
     * @return Iterator to the first inserted character
     */
    template <bool Safe = true>
    constexpr auto insert(const_iterator pos, size_t count, Char ch) -> iterator {
        auto index = safe::checked_ptr_diff(pos, begin());
        insert(index, count, ch);
        return begin() + index;
    }

    /**
     * @brief Inserts range of characters at iterator position
     * @tparam InputIt Input iterator type
     * @tparam Safe Whether to perform bounds checking and automatic reallocation
     * @param pos Iterator position to insert at
     * @param first Iterator to start of range
     * @param last Iterator to end of range
     * @return Iterator to first inserted character
     */
    template <class InputIt, bool Safe = true>
    constexpr auto insert(const_iterator pos, InputIt first, InputIt last) -> iterator {
        static_assert(std::is_same_v<typename std::iterator_traits<InputIt>::value_type, Char>,
                      "the value type of the input iterator is not the same as the char type");
        const auto index = safe::checked_ptr_diff(pos, cbegin());
        if constexpr (std::contiguous_iterator<InputIt>) {
            const auto count = std::distance(first, last);
            if (count == 0) return begin() + index;
            Assert(count >= 0 && static_cast<size_t>(count) <= std::numeric_limits<size_type>::max(),
                   "count exceeds size_type maximum");
            insert<Safe>(index, std::to_address(first), static_cast<size_t>(count));
        } else {
            basic_small_string snapshot(first, last, buffer_type::get_allocator());
            insert<Safe>(index, snapshot.data(), snapshot.size());
        }
        return begin() + index;
    }

    /**
     * @brief Inserts characters from initializer list at iterator position
     * @tparam Safe Whether to perform bounds checking and automatic reallocation
     * @param pos Iterator position to insert at
     * @param ilist Initializer list of characters to insert
     * @return Iterator to the first inserted character
     */
    template <bool Safe = true>
    constexpr auto insert(const_iterator pos, std::initializer_list<Char> ilist) -> iterator {
        return insert<decltype(ilist.begin()), Safe>(pos, ilist.begin(), ilist.end());
    }

    /**
     * @brief Inserts string view-like object at iterator position
     * @tparam StringViewLike Type convertible to string_view but not to char*
     * @tparam Safe Whether to perform bounds checking and automatic reallocation
     * @param pos Iterator position to insert at
     * @param t String view-like object to insert
     * @return Iterator to the first inserted character
     */
    template <class StringViewLike, bool Safe = true>
        requires(std::is_convertible_v<const StringViewLike&, std::basic_string_view<Char, Traits>> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    constexpr auto insert(const_iterator pos, const StringViewLike& t) -> iterator {
        auto index = safe::checked_ptr_diff(pos, begin());
        insert<Safe>(index, t.data(), static_cast<size_type>(t.size()));
        return begin() + index;
    }

    /**
     * @brief Inserts substring from string view-like object at iterator position
     * @tparam StringViewLike Type convertible to string_view but not to char*
     * @tparam Safe Whether to perform bounds checking and automatic reallocation
     * @param pos Iterator position to insert at
     * @param t String view-like object to insert from
     * @param pos2 Starting position in source string
     * @param count Number of characters to insert (npos = to end)
     * @return Iterator to the first inserted character
     */
    template <class StringViewLike, bool Safe = true>
        requires(std::is_convertible_v<const StringViewLike&, std::basic_string_view<Char, Traits>> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    constexpr auto insert(const_iterator pos, const StringViewLike& t, size_t pos2, size_t count = npos) -> iterator {
        auto sub = t.substr(pos2, count);
        auto index = safe::checked_ptr_diff(pos, begin());
        insert<Safe>(index, sub.data(), sub.size());
        return begin() + index;
    }

    /**
     * @brief Removes characters from string starting at index
     * @param index Starting position to erase from (default: 0)
     * @param count Number of characters to erase (default: npos = to end)
     * @return Reference to this string
     * @throws std::out_of_range if index > size()
     * @note Capacity remains unchanged for performance
     */
    auto erase(size_t index = 0, size_t count = npos) -> basic_small_string& {
        auto old_size = this->size();
        if (index > old_size) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("erase: index is out of range");
        }
        // calc the real count
        const size_t tail = safe::checked_sub_or_trap(static_cast<size_t>(old_size), index);
        const size_t real_count = detail::min_val(count, tail);
        if (real_count == 0) [[unlikely]] {
            // do nothing
            return *this;
        }
        const size_t new_size = safe::checked_sub_or_trap(static_cast<size_t>(old_size), real_count);
        const size_t right_size = safe::checked_sub_or_trap(tail, real_count);
        // if the count is greater than 0, then move right part of  the data to the new position
        char* buffer_ptr = buffer_type::get_buffer();
        if (right_size > 0) {
            // memmove the data to the new position
            std::memmove(buffer_ptr + index, buffer_ptr + index + real_count, right_size);
        }
        // set the new size
        buffer_type::set_size(static_cast<size_type>(new_size));
        return *this;
    }

    /**
     * @brief Erases single character at iterator position
     * @param first Iterator to character to erase
     * @return Iterator to character following the erased one
     */
    constexpr auto erase(const_iterator first) -> iterator {
        // the first must be valid, and of the string.
        auto index = safe::checked_ptr_diff(first, begin());
        return erase(index, 1).begin() + index;
    }

    /**
     * @brief Erases range of characters between iterators
     * @param first Iterator to first character to erase
     * @param last Iterator to one past last character to erase
     * @return Iterator to character following the erased range
     */
    constexpr auto erase(const_iterator first, const_iterator last) -> iterator {
        auto index = safe::checked_ptr_diff(first, begin());
        return erase(index, safe::checked_ptr_diff(last, first)).begin() + index;
    }

    /**
     * @brief Appends single character to end of string
     * @tparam Safe Whether to perform automatic reallocation if needed
     * @param c Character to append
     * @note Optimized for frequent single-character additions
     */
    template <bool Safe = true>
    [[gnu::always_inline]] inline void push_back(Char c) {
        if constexpr (Safe) {
            *buffer_type::prepare_append(1U) = c;
        } else {
            data()[size()] = c;
            buffer_type::increase_size(1);
        }
    }

    /**
     * @brief Removes last character from string
     * @note Undefined behavior if string is empty
     */
    void pop_back() { buffer_type::decrease_size(1); }

    /**
     * @brief Appends count copies of character to end of string
     * @tparam Safe Whether to perform automatic reallocation if needed
     * @param count Number of characters to append
     * @param c Character to append
     * @return Reference to this string
     */
    template <bool Safe = true>
    constexpr auto append(size_t count, Char c) -> basic_small_string& {
        if (count == 0) [[unlikely]] {
            // do nothing
            return *this;
        }
        if constexpr (Safe) {
            Assert(count <= std::numeric_limits<size_type>::max(), "count exceeds size_type maximum");
            this->template allocate_more<buffer_type::Need0::No>(static_cast<size_type>(count));
        }
        // by now, the capacity is enough
        std::memset(end(), c, count);
        buffer_type::increase_size(static_cast<size_type>(count));
        return *this;
    }

    /**
     * @brief Appends another string to end of this string
     * @tparam Safe Whether to perform automatic reallocation if needed
     * @param other String to append
     * @return Reference to this string
     */
    template <bool Safe = true>
    constexpr auto append(const basic_small_string& other) -> basic_small_string& {
        if (other.empty()) [[unlikely]] {
            // do nothing
            return *this;
        }
        if constexpr (Safe) {
            this->template allocate_more<buffer_type::Need0::No>(other.buffer_type::size());
        }
        // by now, the capacity is enough
        // size() function maybe slower than while the size is larger than 4k, so store it.
        auto other_size = other.buffer_type::size();
        std::memcpy(end(), other.data(), other_size);
        buffer_type::increase_size(other_size);
        return *this;
    }

    /**
     * @brief Appends substring from another string
     * @tparam Safe Whether to perform automatic reallocation if needed
     * @param other Source string to append from
     * @param pos Starting position in source string
     * @param count Number of characters to append (npos = to end)
     * @return Reference to this string
     * @throws std::out_of_range if pos > other.size()
     */
    template <bool Safe = true>
    constexpr auto append(const basic_small_string& other, size_t pos, size_t count = npos) -> basic_small_string& {
        if (pos > other.size()) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("append: pos is out of range");
        }
        if (count == 0) [[unlikely]] {
            // do nothing
            return *this;
        }
        count = detail::min_val(count, safe::checked_sub_or_trap(static_cast<size_t>(other.size()), pos));
        return append<Safe>(other.data() + pos, count);
    }

    /**
     * @brief Appends character array of specified length
     * @tparam Safe Whether to perform automatic reallocation if needed
     * @param s Pointer to character array
     * @param count Number of characters to append
     * @return Reference to this string
     * @note Can handle arrays containing null characters
     */
    template <bool Safe = true>
    constexpr auto append(const Char* s, size_t count) -> basic_small_string& {
        if (count == 0) [[unlikely]] {
            return *this;
        }
        if constexpr (Safe) {
            Assert(count <= std::numeric_limits<size_type>::max(), "count exceeds size_type maximum");
            if (count > buffer_type::idle_capacity()) {
                const auto old_size = buffer_type::size();
                const auto buffer_address = reinterpret_cast<std::uintptr_t>(buffer_type::get_buffer());
                const auto source_address = reinterpret_cast<std::uintptr_t>(s);
                size_t offset = 0;
                const bool aliased = safe::checked_sub_size(source_address, buffer_address, &offset) &&
                    (offset < old_size || (NullTerminated && offset == old_size));
                if (aliased) {
                    // Growth can free heap storage or overwrite inline storage.
                    // Also preserve the old terminator when it is part of the source.
                    this->template allocate_more<buffer_type::Need0::Yes>(static_cast<size_type>(count));
                    s = buffer_type::get_buffer() + offset;
                } else {
                    this->template allocate_more<buffer_type::Need0::No>(static_cast<size_type>(count));
                }
            }
        }

        // The source can include the old terminator and overlap the destination.
        std::memmove(end(), s, count);
        Assert(count <= std::numeric_limits<size_type>::max(), "count exceeds size_type maximum");
        buffer_type::increase_size(static_cast<size_type>(count));
        return *this;
    }

    /**
     * @brief Appends null-terminated string
     * @tparam Safe Whether to perform automatic reallocation if needed
     * @param s Null-terminated string to append
     * @return Reference to this string
     * @note Length determined automatically using std::strlen
     */
    template <bool Safe = true>
    constexpr auto append(const Char* s) -> basic_small_string& {
        return append<Safe>(s, std::strlen(s));
    }

    /**
     * @brief Appends range of characters from iterators
     * @tparam InputIt Input iterator type
     * @tparam Safe Whether to perform automatic reallocation if needed
     * @param first Iterator to beginning of range
     * @param last Iterator to end of range
     * @return Reference to this string
     * @note Iterator value_type must match Char type
     */
    template <class InputIt, bool Safe = true>
    constexpr auto append(InputIt first, InputIt last) -> basic_small_string& {
        static_assert(std::is_same_v<typename std::iterator_traits<InputIt>::value_type, Char>,
                      "the value type of the input iterator is not the same as the char type");
        if constexpr (std::contiguous_iterator<InputIt>) {
            const auto count = std::distance(first, last);
            if (count == 0) return *this;
            Assert(count >= 0 && static_cast<size_t>(count) <= std::numeric_limits<size_type>::max(),
                   "count exceeds size_type maximum");
            return append<Safe>(std::to_address(first), static_cast<size_t>(count));
        } else {
            // Non-contiguous iterators (including reverse iterators) can also
            // refer into this string. Snapshot before mutating or reallocating it.
            basic_small_string snapshot(first, last, buffer_type::get_allocator());
            return append<Safe>(snapshot.data(), snapshot.size());
        }
    }

    /**
     * @brief Appends characters from initializer list
     * @tparam Safe Whether to perform automatic reallocation if needed
     * @param ilist Initializer list of characters to append
     * @return Reference to this string
     */
    template <bool Safe = true>
    constexpr auto append(std::initializer_list<Char> ilist) -> basic_small_string& {
        return append<Safe>(ilist.begin(), ilist.size());
    }

    /**
     * @brief Appends string view-like object
     * @tparam StringViewLike Type convertible to string_view but not to char*
     * @tparam Safe Whether to perform automatic reallocation if needed
     * @param t String view-like object to append
     * @return Reference to this string
     */
    template <class StringViewLike, bool Safe = true>
        requires(std::is_convertible_v<const StringViewLike&, std::basic_string_view<Char, Traits>> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    constexpr auto append(const StringViewLike& t) -> basic_small_string& {
        return append<Safe>(t.data(), t.size());
    }

    /**
     * @brief Appends substring from string view-like object
     * @tparam StringViewLike Type convertible to string_view but not to char*
     * @tparam Safe Whether to perform automatic reallocation if needed
     * @param s String view-like object to append from
     * @param pos Starting position in source
     * @param count Number of characters to append (npos = to end)
     * @return Reference to this string
     */
    template <class StringViewLike, bool Safe = true>
        requires(std::is_convertible_v<const StringViewLike&, std::basic_string_view<Char, Traits>> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    constexpr auto append(const StringViewLike& s, size_t pos, size_t count = npos) -> basic_small_string& {
        if (pos > s.size()) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("append: pos is out of range");
        }
        count = detail::min_val(count, safe::checked_sub_or_trap(s.size(), pos));
        return append<Safe>(s.data() + pos, count);
    }

    /**
     * @brief Compound assignment (append) from another string
     * @tparam Safe Whether to perform automatic reallocation if needed
     * @param other String to append
     * @return Reference to this string after appending
     * @note Equivalent to append(other)
     */
    template <bool Safe = true>
    auto operator+=(const basic_small_string& other) -> basic_small_string& {
        return append<Safe>(other);
    }

    /**
     * @brief Compound assignment (append) from single character
     * @tparam Safe Whether to perform automatic reallocation if needed
     * @param ch Character to append
     * @return Reference to this string after appending
     * @note Equivalent to push_back(ch)
     */
    template <bool Safe = true>
    auto operator+=(Char ch) -> basic_small_string& {
        push_back<Safe>(ch);
        return *this;
    }

    /**
     * @brief Compound assignment (append) from C-string
     * @tparam Safe Whether to perform automatic reallocation if needed
     * @param s Null-terminated string to append
     * @return Reference to this string after appending
     * @note Equivalent to append(s)
     */
    template <bool Safe = true>
    auto operator+=(const Char* s) -> basic_small_string& {
        return append<Safe>(s);
    }

    /**
     * @brief Compound assignment (append) from initializer list
     * @tparam Safe Whether to perform automatic reallocation if needed
     * @param ilist Initializer list of characters to append
     * @return Reference to this string after appending
     * @note Equivalent to append(ilist)
     */
    template <bool Safe = true>
    auto operator+=(std::initializer_list<Char> ilist) -> basic_small_string& {
        return append<Safe>(ilist);
    }

    /**
     * @brief Compound assignment (append) from string view-like object
     * @tparam StringViewLike Type convertible to string_view but not to char*
     * @tparam Safe Whether to perform automatic reallocation if needed
     * @param t String view-like object to append
     * @return Reference to this string after appending
     * @note Equivalent to append(t)
     */
    template <class StringViewLike, bool Safe = true>
        requires(std::is_convertible_v<const StringViewLike&, std::basic_string_view<Char, Traits>> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    auto operator+=(const StringViewLike& t) -> basic_small_string& {
        return append<Safe>(t);
    }

    /**
     * @brief Replaces substring with repeated character
     * @tparam Safe Whether to perform automatic reallocation if needed
     * @param pos Starting position of substring to replace
     * @param count Number of characters to replace
     * @param count2 Number of replacement characters
     * @param ch Character to repeat for replacement
     * @return Reference to this string after replacement
     * @throws std::out_of_range if pos > size()
     * @note If count2 is 0, equivalent to erase(pos, count)
     */
    template <bool Safe = true>
    auto replace(size_t pos, size_t count, size_t count2, Char ch) -> basic_small_string& {
        auto [cap, old_size] = buffer_type::get_capacity_and_size();
        // check the pos is not out of range
        if (pos > old_size) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("replace: pos is out of range");
        }
        if (count2 == 0) [[unlikely]] {
            // just erase the data
            return erase(pos, count);
        }
        if (count2 > Core<Char, NullTerminated>::max_long_buffer_size()) [[unlikely]] {
            SMALLSTRING_THROW_LENGTH_ERROR("replace: resulting string exceeds max_size");
        }
        const size_t tail = safe::checked_sub_or_trap(static_cast<size_t>(old_size), pos);
        count = detail::min_val(count, tail);
        const size_t cap_after_pos = safe::checked_sub_or_trap(static_cast<size_t>(cap), pos);

        if ((count >= tail) and count2 <= cap_after_pos) {
            // copy the data to pos, and no need to move the right part
            std::memset(buffer_type::get_buffer() + pos, ch, count2);
            const size_t new_size = safe::checked_add_or_trap(pos, count2);
            Assert(new_size <= std::numeric_limits<size_type>::max(), "new size exceeds size_type maximum");
            buffer_type::set_size(static_cast<size_type>(new_size));
            return *this;
        }

        if (count == count2) {
            // just replace
            std::memset(buffer_type::get_buffer() + pos, ch, count2);
            return *this;
        }

        // else, the count != count2, need to move the right part
        // init a new string
        const size_t kept = safe::checked_sub_or_trap(static_cast<size_t>(old_size), count);
        size_t new_size = 0;
        if (!safe::checked_add_size(kept, count2, &new_size) ||
            new_size > Core<Char, NullTerminated>::max_long_buffer_size()) [[unlikely]] {
            SMALLSTRING_THROW_LENGTH_ERROR("replace: resulting string exceeds max_size");
        }
        basic_small_string ret{initialized_later{}, static_cast<size_type>(new_size), buffer_type::get_allocator()};
        Char* p = ret.data();
        // copy the left party
        std::memcpy(p, data(), pos);
        p += pos;
        std::memset(p, ch, count2);
        p += count2;
        detail::copy_range(begin() + pos + count, end(), p);
        *this = std::move(ret);
        return *this;
    }

    /**
     * @brief Replaces substring with character array
     * @tparam Safe Whether to perform automatic reallocation if needed
     * @param pos Starting position of substring to replace
     * @param count Number of characters to replace
     * @param str Pointer to character array for replacement
     * @param count2 Number of characters from str to use
     * @return Reference to this string after replacement
     * @throws std::out_of_range if pos > size()
     * @note If count2 is 0, equivalent to erase(pos, count)
     */
    template <bool Safe = true>
    auto replace(size_t pos, size_t count, const Char* str, size_t count2) -> basic_small_string& {
        auto [cap, old_size] = buffer_type::get_capacity_and_size();
        if (pos > old_size) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("replace: pos is out of range");
        }
        if (count2 == 0) [[unlikely]] {
            return erase(pos, count);
        }
        if (count2 > Core<Char, NullTerminated>::max_long_buffer_size()) [[unlikely]] {
            SMALLSTRING_THROW_LENGTH_ERROR("replace: resulting string exceeds max_size");
        }
        const size_t tail = safe::checked_sub_or_trap(static_cast<size_t>(old_size), pos);
        count = detail::min_val(count, tail);
        const size_t cap_after_pos = safe::checked_sub_or_trap(static_cast<size_t>(cap), pos);

        if ((count >= tail) and count2 <= cap_after_pos) {  // count == npos still >= old_size - pos.
            // copy the data to pos, and no need to move the right part
            std::memmove(buffer_type::get_buffer() + pos, str, count2);
            const size_t new_size = safe::checked_add_or_trap(pos, count2);
            Assert(new_size <= std::numeric_limits<size_type>::max(), "new size exceeds size_type maximum");
            buffer_type::set_size(static_cast<size_type>(new_size));
            return *this;
        }
        if (count == count2) {
            // just replace
            std::memmove(buffer_type::get_buffer() + pos, str, count2);
            return *this;
        }
        // else, the count != count2, need to move the right part
        // init a new string
        const size_t kept = safe::checked_sub_or_trap(static_cast<size_t>(old_size), count);
        size_t new_size = 0;
        if (!safe::checked_add_size(kept, count2, &new_size) ||
            new_size > Core<Char, NullTerminated>::max_long_buffer_size()) [[unlikely]] {
            SMALLSTRING_THROW_LENGTH_ERROR("replace: resulting string exceeds max_size");
        }
        basic_small_string ret{initialized_later{}, static_cast<size_type>(new_size), buffer_type::get_allocator()};
        Char* p = ret.data();
        // copy the left party
        std::memcpy(p, data(), pos);
        p += pos;
        // copy the new data
        std::memcpy(p, str, count2);
        p += count2;
        detail::copy_range(begin() + pos + count, end(), p);
        *this = std::move(ret);
        return *this;
    }

    /**
     * @brief Replaces substring with another string
     * @param pos Starting position of substring to replace
     * @param count Number of characters to replace
     * @param other String to use as replacement
     * @return Reference to this string after replacement
     * @note Delegates to replace(pos, count, other.data(), other.size())
     */
    auto replace(size_t pos, size_t count, const basic_small_string& other) -> basic_small_string& {
        return replace(pos, count, other.data(), other.size());
    }

    /**
     * @brief Replaces iterator range with another string
     * @param first Iterator to beginning of range to replace
     * @param last Iterator to end of range to replace
     * @param other String to use as replacement
     * @return Reference to this string after replacement
     * @note Converts iterators to position and count, then delegates
     */
    auto replace(const_iterator first, const_iterator last, const basic_small_string& other) -> basic_small_string& {
        return replace(safe::checked_ptr_diff(first, begin()), safe::checked_ptr_diff(last, first), other.data(),
                       other.size());
    }

    /**
     * @brief Replaces substring with substring from another string
     * @param pos Starting position of substring to replace
     * @param count Number of characters to replace
     * @param other Source string for replacement
     * @param pos2 Starting position in source string
     * @param count2 Number of characters from source (npos = to end)
     * @return Reference to this string after replacement
     * @note Uses substr to extract replacement substring
     */
    auto replace(size_t pos, size_t count, const basic_small_string& other, size_t pos2, size_t count2 = npos)
      -> basic_small_string& {
        return replace(pos, count, other.substr(pos2, count2));
    }

    /**
     * @brief Replaces iterator range with character array
     * @param first Iterator to beginning of range to replace
     * @param last Iterator to end of range to replace
     * @param cstr Pointer to character array for replacement
     * @param count2 Number of characters from cstr to use
     * @return Reference to this string after replacement
     * @note Converts iterators to position and count, then delegates
     */
    auto replace(const_iterator first, const_iterator last, const Char* cstr, size_t count2) -> basic_small_string& {
        return replace(safe::checked_ptr_diff(first, begin()), safe::checked_ptr_diff(last, first), cstr, count2);
    }

    /**
     * @brief Replaces substring with null-terminated string
     * @param pos Starting position of substring to replace
     * @param count Number of characters to replace
     * @param cstr Null-terminated string for replacement
     * @return Reference to this string after replacement
     * @note Length calculated automatically using traits_type::length()
     */
    auto replace(size_t pos, size_t count, const Char* cstr) -> basic_small_string& {
        auto cstr_len = traits_type::length(cstr);
        Assert(cstr_len <= std::numeric_limits<size_type>::max(), "cstr length exceeds size_type maximum");
        return replace(pos, count, cstr, cstr_len);
    }

    /**
     * @brief Replaces iterator range with null-terminated string
     * @param first Iterator to beginning of range to replace
     * @param last Iterator to end of range to replace
     * @param cstr Null-terminated string for replacement
     * @return Reference to this string after replacement
     * @note Length calculated automatically using traits_type::length()
     */
    auto replace(const_iterator first, const_iterator last, const Char* cstr) -> basic_small_string& {
        return replace(safe::checked_ptr_diff(first, begin()), safe::checked_ptr_diff(last, first), cstr,
                       traits_type::length(cstr));
    }

    /**
     * @brief Replaces iterator range with repeated character
     * @param first Iterator to beginning of range to replace
     * @param last Iterator to end of range to replace
     * @param count Number of replacement characters
     * @param ch Character to repeat for replacement
     * @return Reference to this string after replacement
     * @note Converts iterators to position and count, then delegates
     */
    auto replace(const_iterator first, const_iterator last, size_t count, Char ch) -> basic_small_string& {
        return replace(safe::checked_ptr_diff(first, begin()), safe::checked_ptr_diff(last, first), count, ch);
    }

    /**
     * @brief Replaces iterator range with iterator range
     * @tparam InputIt Input iterator type
     * @param first Iterator to beginning of range to replace
     * @param last Iterator to end of range to replace
     * @param first2 Iterator to beginning of replacement range
     * @param last2 Iterator to end of replacement range
     * @return Reference to this string after replacement
     * @throws std::invalid_argument if replacement range is invalid
     * @note Iterator value_type must match Char type
     */
    template <class InputIt>
    auto replace(const_iterator first, const_iterator last, InputIt first2, InputIt last2) -> basic_small_string& {
        static_assert(std::is_same_v<typename std::iterator_traits<InputIt>::value_type, Char>,
                      "the value type of the input iterator is not the same as the char type");
        auto pos = std::distance(cbegin(), first);
        auto count = std::distance(first, last);
        if (count < 0) [[unlikely]] {
            SMALLSTRING_THROW_INVALID_ARGUMENT("the range is invalid");
        }
        if constexpr (std::contiguous_iterator<InputIt>) {
            const auto count2 = std::distance(first2, last2);
            Assert(count2 >= 0, "the source range is invalid");
            if (count2 == 0) return erase(static_cast<size_t>(pos), static_cast<size_t>(count));
            return replace(static_cast<size_t>(pos), static_cast<size_t>(count),
                           std::to_address(first2), static_cast<size_t>(count2));
        } else {
            // Snapshot non-contiguous sources before writing into this string.
            // The constructor also consumes single-pass input iterators once.
            basic_small_string snapshot(first2, last2, buffer_type::get_allocator());
            return replace(static_cast<size_t>(pos), static_cast<size_t>(count),
                           snapshot.data(), snapshot.size());
        }
    }

    /**
     * @brief Replaces iterator range with initializer list
     * @param first Iterator to beginning of range to replace
     * @param last Iterator to end of range to replace
     * @param ilist Initializer list of characters for replacement
     * @return Reference to this string after replacement
     * @note Delegates to iterator range replacement
     */
    auto replace(const_iterator first, const_iterator last, std::initializer_list<Char> ilist) -> basic_small_string& {
        return replace(first, last, ilist.begin(), ilist.end());
    }

    /**
     * @brief Replaces iterator range with string view-like object
     * @tparam StringViewLike Type convertible to string_view but not to char*
     * @param first Iterator to beginning of range to replace
     * @param last Iterator to end of range to replace
     * @param view String view-like object for replacement
     * @return Reference to this string after replacement
     * @note Uses .data() and .size() methods from string view interface
     */
    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, std::basic_string_view<Char, Traits>> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    auto replace(const_iterator first, const_iterator last, const StringViewLike& view) -> basic_small_string& {
        return replace(first, last, view.data(), view.size());
    }

    /**
     * @brief Replaces substring with substring from string view-like object
     * @tparam StringViewLike Type convertible to string_view but not to char*
     * @param pos Starting position of substring to replace
     * @param count Number of characters to replace
     * @param view Source string view-like object for replacement
     * @param pos2 Starting position in source view
     * @param count2 Number of characters from source (npos = to end)
     * @return Reference to this string after replacement
     * @note Extracts substring from view using data() + pos2
     */
    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, std::basic_string_view<Char, Traits>> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    auto replace(size_t pos, size_t count, const StringViewLike& view, size_t pos2, size_t count2 = npos)
      -> basic_small_string& {
        if (pos2 > view.size()) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("replace: pos2 is out of range");
        }
        count2 = detail::min_val(count2, safe::checked_sub_or_trap(view.size(), pos2));
        const auto* source = view.data();
        if (pos2 != 0) source += pos2;
        return replace(pos, count, source, count2);
    }

    /**
     * @brief Copies substring to destination buffer
     * @param dest Pointer to destination character array
     * @param count Maximum number of characters to copy (npos = all remaining)
     * @param pos Starting position in source string (default: 0)
     * @return Number of characters actually copied
     * @throws std::out_of_range if pos > size()
     * @note Does not null-terminate the destination buffer
     * @note If count exceeds available characters, copies only what's available
     * @note Destination buffer must have sufficient capacity for copied characters
     */
    auto copy(Char* dest, size_t count = npos, size_t pos = 0) const -> size_t {
        auto current_size = size();
        if (pos > current_size) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("copy's pos > size()");
        }
        count = detail::min_val(count, safe::checked_sub_or_trap(static_cast<size_t>(current_size), pos));
        std::memcpy(dest, data() + pos, count);
        return count;
    }

    /**
     * @brief Resizes string to specified length
     * @param count New size for the string
     * @note If count < size(): truncates string, removing characters from end
     * @note If count > size(): extends string, filling new characters with null ('\0')
     * @note If count == size(): no operation performed
     * @note May trigger reallocation if count > capacity()
     * @note All iterators and references may be invalidated if reallocation occurs
     */
    auto resize(size_t count) -> void {
        Assert(count <= std::numeric_limits<size_type>::max(), "count exceeds size_type maximum");
        auto [cap, old_size] = buffer_type::get_capacity_and_size();

        if (count <= old_size) [[likely]] {
            // if count == old_size, just set the size
            buffer_type::set_size(static_cast<size_type>(count));
            return;
        }
        if (count > cap) {
            this->template buffer_reserve<buffer_type::Need0::No, true>(static_cast<size_type>(count));
        }
        std::memset(data() + old_size, '\0', safe::checked_sub_or_trap(count, static_cast<size_t>(old_size)));
        buffer_type::set_size(static_cast<size_type>(count));
        return;
    }

    /**
     * @brief Resizes string to specified length with fill character
     * @param count New size for the string
     * @param ch Character to fill new positions if expanding
     * @note If count < size(): truncates string, removing characters from end
     * @note If count > size(): extends string, filling new characters with ch
     * @note If count == size(): no operation performed
     * @note May trigger reallocation if count > capacity()
     * @note All iterators and references may be invalidated if reallocation occurs
     */
    auto resize(size_t count, Char ch) -> void {
        Assert(count <= std::numeric_limits<size_type>::max(), "count exceeds size_type maximum");
        auto [cap, old_size] = buffer_type::get_capacity_and_size();

        if (count <= old_size) [[likely]] {
            // if count == old_size, just set the size
            buffer_type::set_size(static_cast<size_type>(count));
            return;
        }
        if (count > cap) {
            // if the count is greater than the size, need to reserve
            this->template buffer_reserve<buffer_type::Need0::No, true>(static_cast<size_type>(count));
        }
        // by now, the capacity is enough
        std::memset(data() + old_size, ch, safe::checked_sub_or_trap(count, static_cast<size_t>(old_size)));
        buffer_type::set_size(static_cast<size_type>(count));
        return;
    }

    /**
     * @brief Swaps string contents with another string
     * @param other String to swap with
     * @note Constant-time operation regardless of string sizes
     * @note Compatible with std::swap and ADL
     * @note Self-assignment safe
     */
    void swap(basic_small_string& other) noexcept {
        // just a temp variable to avoid self-assignment, std::swap will do the same thing, maybe faster?
        buffer_type::swap(other);
    }

    /**
     * @brief Finds first occurrence of substring in string
     * @param str Character array to search for
     * @param pos Starting position for search (default: 0)
     * @param count Length of substring to find
     * @return Position of first match, or npos if not found
     * @note Uses optimized Boyer-Moore-like algorithm for performance
     */
    constexpr auto find(const Char* str, size_t pos, size_t count) const -> size_t {
        auto current_size = buffer_type::size();
        if (count == 0) [[unlikely]] {
            return pos <= current_size ? pos : npos;
        }
        if (pos >= current_size) [[unlikely]] {
            return npos;
        }

        const auto elem0 = str[0];
        const auto* data_ptr = buffer_type::get_buffer();
        const auto* first_ptr = data_ptr + pos;
        const auto* const last_ptr = data_ptr + current_size;
        size_t len = safe::checked_sub_or_trap(static_cast<size_t>(current_size), pos);

        while (len >= count) {
            const size_t search_len =
              safe::checked_add_or_trap(safe::checked_sub_or_trap(len, count), size_t{1});
            first_ptr = traits_type::find(first_ptr, search_len, elem0);
            if (first_ptr == nullptr) {
                return npos;
            }
            if (traits_type::compare(first_ptr, str, count) == 0) {
                return safe::checked_ptr_diff(first_ptr, data_ptr);
            }
            ++first_ptr;
            len = safe::checked_ptr_diff(last_ptr, first_ptr);
        }
        return npos;
    }

    /**
     * @brief Finds first occurrence of null-terminated substring
     * @param needle Null-terminated string to search for
     * @param pos Starting position for search (default: 0)
     * @return Position of first match, or npos if not found
     */
    [[nodiscard]] constexpr auto find(const Char* needle, size_t pos = 0) const -> size_t {
        return find(needle, pos, traits_type::length(needle));
    }

    /**
     * @brief Finds first occurrence of another string
     * @param other String to search for
     * @param pos Starting position for search (default: 0)
     * @return Position of first match, or npos if not found
     */
    [[nodiscard]] constexpr auto find(const basic_small_string& other, size_t pos = 0) const -> size_t {
        return find(other.data(), pos, other.size());
    }

    /**
     * @brief Finds first occurrence of string_view-like object
     * @tparam StringViewLike Type convertible to string_view
     * @param view String view-like object to search for
     * @param pos Starting position for search (default: 0)
     * @return Position of first match, or npos if not found
     */
    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, std::basic_string_view<Char, Traits>> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    [[nodiscard]] constexpr auto find(const StringViewLike& view, size_t pos = 0) const -> size_t {
        return find(view.data(), pos, view.size());
    }

    /**
     * @brief Finds first occurrence of character
     * @param ch Character to search for
     * @param pos Starting position for search (default: 0)
     * @return Position of first match, or npos if not found
     * @note Optimized single-character search
     */
    [[nodiscard]] constexpr auto find(Char ch, size_t pos = 0) const -> size_t {
        auto current_size = buffer_type::size();
        if (pos >= current_size) return npos;
        const auto* buffer_ptr = buffer_type::get_buffer();
        const auto* found =
          traits_type::find(buffer_ptr + pos, safe::checked_sub_or_trap(static_cast<size_t>(current_size), pos), ch);
        return found == nullptr ? npos : safe::checked_ptr_diff(found, buffer_ptr);
    }

    /**
     * @brief Finds last occurrence of substring in string
     * @param str Character array to search for
     * @param pos Starting position for reverse search
     * @param str_length Length of substring to find
     * @return Position of last match, or npos if not found
     * @note Searches backwards from pos
     */
    [[nodiscard]] constexpr auto rfind(const Char* str, size_t pos, size_t str_length) const -> size_t {
        auto current_size = buffer_type::size();
        if (str_length <= current_size) [[likely]] {
            const size_t max_pos = safe::checked_sub_or_trap(static_cast<size_t>(current_size), str_length);
            const size_t start = detail::min_val(pos, max_pos);
            const auto* buffer_ptr = buffer_type::get_buffer();
            for (size_t rem = safe::checked_add_or_trap(start, size_t{1}); rem >= 1U; --rem) {
                const size_t idx = safe::checked_sub_or_trap(rem, size_t{1});
                if (traits_type::compare(buffer_ptr + idx, str, str_length) == 0) {
                    return idx;
                }
            }
        }
        return npos;
    }

    /**
     * @brief Finds last occurrence of null-terminated substring
     * @param needle Null-terminated string to search for
     * @param pos Starting position for reverse search (default: npos)
     * @return Position of last match, or npos if not found
     */
    [[nodiscard]] constexpr auto rfind(const Char* needle, size_t pos = npos) const -> size_t {
        return rfind(needle, pos, traits_type::length(needle));
    }

    /**
     * @brief Finds last occurrence of another small_string
     * @param other String to search for
     * @param pos Starting position for reverse search (default: npos)
     * @return Position of last match, or npos if not found
     */
    [[nodiscard]] constexpr auto rfind(const basic_small_string& other, size_t pos = npos) const -> size_t {
        return rfind(other.data(), pos, other.size());
    }

    /**
     * @brief Finds last occurrence of string-view-like object
     * @tparam StringViewLike Type convertible to string_view but not to const Char*
     * @param view String view object to search for
     * @param pos Starting position for reverse search (default: npos)
     * @return Position of last match, or npos if not found
     */
    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, std::basic_string_view<Char, Traits>> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    [[nodiscard]] constexpr auto rfind(const StringViewLike& view, size_t pos = npos) const -> size_t {
        return rfind(view.data(), pos, view.size());
    }

    /**
     * @brief Finds last occurrence of character
     * @param ch Character to search for
     * @param pos Starting position for reverse search (default: npos = from end)
     * @return Position of last match, or npos if not found
     * @note Optimized single-character reverse search
     */
    [[nodiscard]] constexpr auto rfind(Char ch, size_t pos = npos) const -> size_t {
        const size_t current_size = size();
        const auto* buffer_ptr = buffer_type::get_buffer();
        if (current_size > 0) [[likely]] {
            const size_t last_idx = safe::checked_sub_or_trap(current_size, size_t{1});
            const size_t start = detail::min_val(pos, last_idx);
            for (size_t rem = safe::checked_add_or_trap(start, size_t{1}); rem >= 1U; --rem) {
                const size_t idx = safe::checked_sub_or_trap(rem, size_t{1});
                if (traits_type::eq(buffer_ptr[idx], ch)) {
                    return idx;
                }
            }
        }
        return npos;
    }

    /**
     * @brief Finds first character that matches any character in given set
     * @param str Character set to match against
     * @param pos Starting position for search
     * @param count Number of characters in set
     * @return Position of first matching character, or npos if not found
     * @note Useful for finding characters from a specific set
     */
    [[nodiscard]] constexpr auto find_first_of(const Char* str, size_t pos, size_t count) const -> size_t {
        const size_t current_size = this->size();
        if (count == 0 || pos >= current_size) {
            return npos;
        }
        const size_t remaining = safe::checked_sub_or_trap(current_size, pos);
        const auto* base = buffer_type::get_buffer() + pos;
        for (size_t off = 0; off < remaining; off = safe::checked_add_or_trap(off, size_t{1})) {
            if (traits_type::find(str, count, base[off]) != nullptr) {
                return safe::checked_add_or_trap(pos, off);
            }
        }
        return npos;
    }

    /**
     * @brief Finds first character matching any in null-terminated set
     * @param str Null-terminated character set to match against
     * @param pos Starting position for search (default: 0)
     * @return Position of first matching character, or npos if not found
     */
    [[nodiscard]] constexpr auto find_first_of(const Char* str, size_t pos = 0) const -> size_t {
        return find_first_of(str, pos, traits_type::length(str));
    }

    /**
     * @brief Finds first character matching any in another small_string
     * @param other String containing character set to match against
     * @param pos Starting position for search (default: 0)
     * @return Position of first matching character, or npos if not found
     */
    [[nodiscard]] constexpr auto find_first_of(const basic_small_string& other, size_t pos = 0) const -> size_t {
        return find_first_of(other.data(), pos, other.size());
    }

    /**
     * @brief Finds first character matching any in string-view-like object
     * @tparam StringViewLike Type convertible to string_view but not to const Char*
     * @param view String view containing character set to match against
     * @param pos Starting position for search (default: 0)
     * @return Position of first matching character, or npos if not found
     */
    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, std::basic_string_view<Char, Traits>> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    [[nodiscard]] constexpr auto find_first_of(const StringViewLike& view, size_t pos = 0) const -> size_t {
        return find_first_of(view.data(), pos, view.size());
    }

    /**
     * @brief Finds first occurrence of specific character
     * @param ch Character to search for
     * @param pos Starting position for search (default: 0)
     * @return Position of character, or npos if not found
     * @note Convenience wrapper for single-character find_first_of
     */
    [[nodiscard]] constexpr auto find_first_of(Char ch, size_t pos = 0) const -> size_t {
        return find_first_of(&ch, pos, 1);
    }

    /**
     * @brief Finds first character that doesn't match any character in given set
     * @param str Character set to exclude
     * @param pos Starting position for search
     * @param count Number of characters in set
     * @return Position of first non-matching character, or npos if not found
     * @note Inverse of find_first_of - finds characters NOT in the set
     */
    [[nodiscard]] constexpr auto find_first_not_of(const Char* str, size_t pos, size_t count) const -> size_t {
        const size_t current_size = this->size();
        if (pos >= current_size) {
            return npos;
        }
        const size_t remaining = safe::checked_sub_or_trap(current_size, pos);
        const auto* base = buffer_type::get_buffer() + pos;
        for (size_t off = 0; off < remaining; off = safe::checked_add_or_trap(off, size_t{1})) {
            if (traits_type::find(str, count, base[off]) == nullptr) {
                return safe::checked_add_or_trap(pos, off);
            }
        }
        return npos;
    }

    /**
     * @brief Finds first character not in null-terminated exclusion set
     * @param str Null-terminated character set to exclude
     * @param pos Starting position for search (default: 0)
     * @return Position of first non-matching character, or npos if not found
     */
    [[nodiscard]] constexpr auto find_first_not_of(const Char* str, size_t pos = 0) const -> size_t {
        return find_first_not_of(str, pos, traits_type::length(str));
    }

    /**
     * @brief Finds first character not matching any in another small_string
     * @param other String containing character set to exclude
     * @param pos Starting position for search (default: 0)
     * @return Position of first non-matching character, or npos if not found
     */
    [[nodiscard]] constexpr auto find_first_not_of(const basic_small_string& other, size_t pos = 0) const -> size_t {
        return find_first_not_of(other.data(), pos, other.size());
    }

    /**
     * @brief Finds first character not matching any in string-view-like object
     * @tparam StringViewLike Type convertible to string_view but not to const Char*
     * @param view String view containing character set to exclude
     * @param pos Starting position for search (default: 0)
     * @return Position of first non-matching character, or npos if not found
     */
    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, std::basic_string_view<Char, Traits>> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    [[nodiscard]] constexpr auto find_first_not_of(const StringViewLike& view, size_t pos = 0) const -> size_t {
        return find_first_not_of(view.data(), pos, view.size());
    }

    /**
     * @brief Finds first character that doesn't match specified character
     * @param ch Character to exclude
     * @param pos Starting position for search (default: 0)
     * @return Position of first non-matching character, or npos if not found
     * @note Convenience wrapper for single-character find_first_not_of
     */
    [[nodiscard]] constexpr auto find_first_not_of(Char ch, size_t pos = 0) const -> size_t {
        return find_first_not_of(&ch, pos, 1);
    }

    /**
     * @brief Finds the last occurrence of any character from the specified range.
     * @param str Pointer to the character array to search for
     * @param pos Position to start the search from (searches backwards)
     * @param count Number of characters from str to consider
     * @return Position of the last occurrence of any character from str, or npos if not found
     */
    [[nodiscard]] constexpr auto find_last_of(const Char* str, size_t pos, size_t count) const -> size_t {
        const size_t current_size = this->size();
        const auto* buffer_ptr = buffer_type::get_buffer();
        if (current_size > 0 && count > 0) [[likely]] {
            const size_t last_idx = safe::checked_sub_or_trap(current_size, size_t{1});
            const size_t start = detail::min_val(pos, last_idx);
            for (size_t rem = safe::checked_add_or_trap(start, size_t{1}); rem >= 1U; --rem) {
                const size_t idx = safe::checked_sub_or_trap(rem, size_t{1});
                if (traits_type::find(str, count, buffer_ptr[idx]) != nullptr) {
                    return idx;
                }
            }
        }
        return npos;
    }

    /**
     * @brief Finds the last occurrence of any character from the null-terminated string.
     * @param str Null-terminated string to search for
     * @param pos Position to start the search from (searches backwards), defaults to end of string
     * @return Position of the last occurrence of any character from str, or npos if not found
     */
    [[nodiscard]] constexpr auto find_last_of(const Char* str, size_t pos = npos) const -> size_t {
        return find_last_of(str, pos, traits_type::length(str));
    }

    /**
     * @brief Finds the last occurrence of any character from another string.
     * @param other String containing characters to search for
     * @param pos Position to start the search from (searches backwards), defaults to end of string
     * @return Position of the last occurrence of any character from other, or npos if not found
     */
    [[nodiscard]] constexpr auto find_last_of(const basic_small_string& other, size_t pos = npos) const -> size_t {
        return find_last_of(other.data(), pos, other.size());
    }

    /**
     * @brief Finds the last occurrence of any character from a string-like object.
     * @tparam StringViewLike Type convertible to string_view but not to const Char*
     * @param view String-like object containing characters to search for
     * @param pos Position to start the search from (searches backwards), defaults to end of string
     * @return Position of the last occurrence of any character from view, or npos if not found
     */
    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, std::basic_string_view<Char, Traits>> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    [[nodiscard]] constexpr auto find_last_of(const StringViewLike& view, size_t pos = npos) const -> size_t {
        return find_last_of(view.data(), pos, view.size());
    }

    /**
     * @brief Finds the last occurrence of a specific character.
     * @param ch Character to search for
     * @param pos Position to start the search from (searches backwards), defaults to end of string
     * @return Position of the last occurrence of ch, or npos if not found
     */
    [[nodiscard]] constexpr auto find_last_of(Char ch, size_t pos = npos) const -> size_t {
        return find_last_of(&ch, pos, 1);
    }

    /**
     * @brief Finds the last character that is not in the specified character set.
     * @param str Pointer to the character array to avoid
     * @param pos Position to start the search from (searches backwards)
     * @param count Number of characters from str to consider
     * @return Position of the last character not in str, or npos if not found
     */
    [[nodiscard]] constexpr auto find_last_not_of(const Char* str, size_t pos, size_t count) const -> size_t {
        const size_t current_size = buffer_type::size();
        if (current_size > 0) {
            const size_t last_idx = safe::checked_sub_or_trap(current_size, size_t{1});
            const size_t start = detail::min_val(pos, last_idx);
            for (size_t rem = safe::checked_add_or_trap(start, size_t{1}); rem >= 1U; --rem) {
                const size_t idx = safe::checked_sub_or_trap(rem, size_t{1});
                if (traits_type::find(str, count, at(idx)) == nullptr) {
                    return idx;
                }
            }
        }
        return npos;
    }

    /**
     * @brief Finds the last character that is not in the null-terminated character set.
     * @param str Null-terminated string containing characters to avoid
     * @param pos Position to start the search from (searches backwards), defaults to end of string
     * @return Position of the last character not in str, or npos if not found
     */
    [[nodiscard]] constexpr auto find_last_not_of(const Char* str, size_t pos = npos) const -> size_t {
        return find_last_not_of(str, pos, traits_type::length(str));
    }

    /**
     * @brief Finds the last character that is not in another string.
     * @param other String containing characters to avoid
     * @param pos Position to start the search from (searches backwards), defaults to end of string
     * @return Position of the last character not in other, or npos if not found
     */
    [[nodiscard]] constexpr auto find_last_not_of(const basic_small_string& other, size_t pos = npos) const -> size_t {
        return find_last_not_of(other.data(), pos, other.size());
    }

    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, std::basic_string_view<Char, Traits>> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    /**
     * @brief Finds the last character that is not in a string-like object.
     * @tparam StringViewLike Type convertible to string_view but not to const Char*
     * @param view String-like object containing characters to avoid
     * @param pos Position to start the search from (searches backwards), defaults to end of string
     * @return Position of the last character not in view, or npos if not found
     */
    [[nodiscard]] constexpr auto find_last_not_of(const StringViewLike& view, size_t pos = npos) const -> size_t {
        return find_last_not_of(view.data(), pos, view.size());
    }

    /**
     * @brief Finds the last character that is not equal to the specified character.
     * @param ch Character to avoid
     * @param pos Position to start the search from (searches backwards), defaults to end of string
     * @return Position of the last character not equal to ch, or npos if not found
     */
    [[nodiscard]] constexpr auto find_last_not_of(Char ch, size_t pos = npos) const -> size_t {
        return find_last_not_of(&ch, pos, 1);
    }

    /**
     * @brief Lexicographically compares this string with another
     * @param other String to compare with
     * @return Negative value if this < other, 0 if equal, positive if this > other
     * @note Standard three-way comparison semantics
     * @note Optimized to use get_string_view() for single-switch access to ptr+size
     */
    [[nodiscard, gnu::always_inline]] constexpr auto view() const noexcept -> std::basic_string_view<Char, Traits> {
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
    /**
     * @brief Compares substring of this string with another string
     * @param pos Starting position in this string
     * @param count Length of substring to compare
     * @param other String to compare with
     * @return Negative value if substring < other, 0 if equal, positive if substring > other
     */
    [[nodiscard]] constexpr auto compare(size_t pos, size_t count, const basic_small_string& other) const -> int {
        return compare(pos, count, other.data(), other.size());
    }
    /**
     * @brief Compares substring of this string with substring of another
     * @param pos1 Starting position in this string
     * @param count1 Length of substring in this string
     * @param other Other string to compare with
     * @param pos2 Starting position in other string
     * @param count2 Length of substring in other string (default: npos = to end)
     * @return Negative value if substring1 < substring2, 0 if equal, positive if substring1 > substring2
     * @throws std::out_of_range if pos2 > other.size()
     */
    [[nodiscard]] constexpr auto compare(size_t pos1, size_t count1, const basic_small_string& other, size_t pos2,
                                         size_t count2 = npos) const -> int {
        if (pos2 > other.size()) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("compare: pos2 is out of range");
        }
        count2 = detail::min_val(count2, safe::checked_sub_or_trap(static_cast<size_t>(other.size()), pos2));
        return compare(pos1, count1, other.data() + pos2, count2);
    }
    /**
     * @brief Compares this string with null-terminated C-string
     * @param str Null-terminated string to compare with
     * @return Negative value if this < str, 0 if equal, positive if this > str
     */
    [[nodiscard]] constexpr auto compare(const Char* str) const noexcept -> int {
        auto str_len = traits_type::length(str);
        Assert(str_len <= std::numeric_limits<size_type>::max(), "str length exceeds size_type maximum");
        return compare(0, size(), str, static_cast<size_type>(str_len));
    }
    /**
     * @brief Compares substring with null-terminated C-string
     * @param pos Starting position in this string
     * @param count Length of substring to compare
     * @param str Null-terminated string to compare with
     * @return Negative value if substring < str, 0 if equal, positive if substring > str
     */
    [[nodiscard]] constexpr auto compare(size_t pos, size_t count, const Char* str) const -> int {
        auto str_len = traits_type::length(str);
        Assert(str_len <= std::numeric_limits<size_type>::max(), "str length exceeds size_type maximum");
        return compare(pos, count, str, static_cast<size_type>(str_len));
    }
    /**
     * @brief Compares substring with character array of specified length
     * @param pos1 Starting position in this string
     * @param count1 Length of substring to compare
     * @param str Character array to compare with
     * @param count2 Length of character array
     * @return Negative value if substring < str, 0 if equal, positive if substring > str
     * @throws std::out_of_range if pos1 > size()
     * @note Handles overlapping ranges safely
     */
    [[nodiscard]] constexpr auto compare(size_t pos1, size_t count1, const Char* str, size_t count2) const -> int {
        // make sure the pos1 is valid
        if (pos1 > size()) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("compare: pos1 is out of range");
        }
        // make sure the count1 is valid, if count1 > size() - pos1, set count1 = size() - pos1
        count1 = detail::min_val(count1, safe::checked_sub_or_trap(static_cast<size_t>(size()), pos1));
        auto r = traits_type::compare(data() + pos1, str, detail::min_val<size_t>(count1, count2));
        return r != 0 ? r : count1 > count2 ? 1 : count1 < count2 ? -1 : 0;
    }

    /**
     * @brief Compares this string with string_view-like object
     * @tparam StringViewLike Type convertible to string_view
     * @param view String view-like object to compare with
     * @return Negative value if this < view, 0 if equal, positive if this > view
     */
    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, std::basic_string_view<Char, Traits>> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    [[nodiscard]] constexpr auto compare(const StringViewLike& view) const noexcept -> int {
        auto this_size = size();
        auto view_size = view.size();
        auto r = traits_type::compare(data(), view.data(), detail::min_val<size_t>(this_size, view_size));
        return r != 0 ? r : this_size > view_size ? 1 : this_size < view_size ? -1 : 0;
    }

    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, std::basic_string_view<Char, Traits>> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    [[nodiscard]] constexpr auto compare(size_t pos, size_t count, const StringViewLike& view) const -> int {
        return compare(pos, count, view.data(), view.size());
    }

    template <class StringViewLike>
        requires(std::is_convertible_v<const StringViewLike&, std::basic_string_view<Char, Traits>> &&
                 !std::is_convertible_v<const StringViewLike&, const Char*>)
    [[nodiscard]] constexpr auto compare(size_t pos1, size_t count1, const StringViewLike& view, size_t pos2,
                                         size_t count2 = npos) const -> int {
        if (pos2 > view.size()) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("compare: pos2 is out of range");
        }
        count2 = detail::min_val<size_t>(count2, safe::checked_sub_or_trap(view.size(), pos2));
        return compare(pos1, count1, view.data() + pos2, count2);
    }

    /**
     * @brief Checks if string starts with given string view
     * @param view String view to check for at beginning
     * @return true if string starts with view, false otherwise
     * @note C++20-compatible starts_with functionality
     */
    [[nodiscard]] constexpr auto starts_with(std::basic_string_view<Char, Traits> view) const noexcept -> bool {
        return size() >= view.size() && compare(0, view.size(), view.data(), view.size()) == 0;
    }

    /**
     * @brief Checks if string starts with given character
     * @param ch Character to check for at beginning
     * @return true if string starts with ch, false otherwise
     */
    [[nodiscard]] constexpr auto starts_with(Char ch) const noexcept -> bool {
        return not empty() && traits_type::eq(front(), ch);
    }

    /**
     * @brief Checks if string starts with given C-string
     * @param str Null-terminated string to check for at beginning
     * @return true if string starts with str, false otherwise
     */
    [[nodiscard]] constexpr auto starts_with(const Char* str) const noexcept -> bool {
        auto len = traits_type::length(str);
        return size() >= len && compare(0, len, str) == 0;
    }

    /**
     * @brief Checks if the string ends with the specified string view.
     * @param view String view to check for at the end
     * @return true if the string ends with view, false otherwise
     */
    [[nodiscard]] constexpr auto ends_with(std::basic_string_view<Char, Traits> view) const noexcept -> bool {
        const size_t sz = size();
        return sz >= view.size() &&
               compare(safe::checked_sub_or_trap(sz, view.size()), view.size(), view.data(), view.size()) == 0;
    }

    /**
     * @brief Checks if the string ends with the specified character.
     * @param ch Character to check for at the end
     * @return true if the string ends with ch, false otherwise
     */
    [[nodiscard]] constexpr auto ends_with(Char ch) const noexcept -> bool {
        return not empty() && traits_type::eq(back(), ch);
    }

    /**
     * @brief Checks if the string ends with the specified null-terminated string.
     * @param str Null-terminated string to check for at the end
     * @return true if the string ends with str, false otherwise
     */
    [[nodiscard]] constexpr auto ends_with(const Char* str) const noexcept -> bool {
        const size_t sz = size();
        const size_t len = traits_type::length(str);
        return sz >= len && compare(safe::checked_sub_or_trap(sz, len), len, str) == 0;
    }

    /**
     * @brief Checks if the string contains the specified string view.
     * @param view String view to search for
     * @return true if the string contains view, false otherwise
     */
    [[nodiscard]] constexpr auto contains(std::basic_string_view<Char, Traits> view) const noexcept -> bool {
        return find(view) != npos;
    }

    /**
     * @brief Checks if the string contains the specified character.
     * @param ch Character to search for
     * @return true if the string contains ch, false otherwise
     */
    [[nodiscard]] constexpr auto contains(Char ch) const noexcept -> bool { return find(ch) != npos; }

    /**
     * @brief Checks if the string contains the specified null-terminated string.
     * @param str Null-terminated string to search for
     * @return true if the string contains str, false otherwise
     */
    [[nodiscard]] constexpr auto contains(const Char* str) const noexcept -> bool { return find(str) != npos; }

    /**
     * @brief Returns a substring of this string (const lvalue reference version).
     * @param pos Starting position of the substring (default: 0)
     * @param count Maximum length of the substring (default: npos = to end of string)
     * @return A new string containing the substring
     * @throws std::out_of_range if pos > size()
     */
    [[nodiscard]] constexpr auto substr(size_t pos = 0, size_t count = npos) const& -> basic_small_string {
        auto current_size = this->size();
        if (pos > current_size) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("substr: pos is out of range");
        }

        const size_t remaining = safe::checked_sub_or_trap(static_cast<size_t>(current_size), pos);
        return basic_small_string{data() + pos, static_cast<size_type>(detail::min_val<size_t>(count, remaining)),
                                  get_allocator()};
    }

    /**
     * @brief Returns a substring of this string (rvalue reference version).
     * @param pos Starting position of the substring (default: 0)
     * @param count Maximum length of the substring (default: npos = to end of string)
     * @return A new string containing the substring (optimized for move semantics)
     * @throws std::out_of_range if pos > size()
     * @note This version modifies the current string and returns it by move
     */
    [[nodiscard]] constexpr auto substr(size_t pos = 0, size_t count = npos) && -> basic_small_string {
        auto current_size = this->size();
        if (pos > current_size) [[unlikely]] {
            SMALLSTRING_THROW_OUT_OF_RANGE("substr: pos is out of range");
        }
        const size_t remaining = safe::checked_sub_or_trap(static_cast<size_t>(current_size), pos);
        erase(0, pos);
        if (count < remaining) {
            resize(count);
        }
        // or just return *this
        return std::move(*this);
    }

    // convert to std::basic_string_view, to support C++11 compatibility. and it's noexcept.
    // and small_string can be converted to std::basic_string_view implicity, so third party String can be converted
    // from small_string.
    [[nodiscard, gnu::always_inline]] inline operator std::basic_string_view<Char, Traits>() const noexcept {
        return buffer_type::get_string_view();
    }
};  // class basic_small_string

// input/output
/**
 * @brief Stream insertion operator for basic_small_string.
 * @tparam Char Character type
 * @tparam Buffer Buffer template used for memory management
 * @tparam Core Core template used for storage strategy
 * @tparam Traits Character traits type
 * @tparam Allocator Allocator type
 * @tparam NullTerminated Whether the string maintains null termination
 * @tparam Growth Growth factor for buffer expansion
 * @param os Output stream to write to
 * @param str String to write to the stream
 * @return Reference to the output stream for chaining operations
 */
/**
 * @brief Stream insertion operator for basic_small_string.
 *
 * Inserts the contents of a basic_small_string into an output stream.
 * This operator allows basic_small_string objects to be used with standard
 * C++ output streams like std::cout.
 *
 * @param os Output stream to write to
 * @param str String to be inserted into the stream
 * @return Reference to the output stream for chaining operations
 *
 * @complexity Linear in the length of the string
 * @note This function directly writes the string data using stream.write(),
 *       which is more efficient than character-by-character insertion
 */
template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
inline auto operator<<(std::basic_ostream<Char, Traits>& os,
                       const basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>& str)
  -> std::basic_ostream<Char, Traits>& {
    return os << std::basic_string_view<Char, Traits>(str.data(), str.size());
}

/**
 * @brief Stream extraction operator for basic_small_string.
 * @tparam Char Character type
 * @tparam Buffer Buffer template used for memory management
 * @tparam Core Core template used for storage strategy
 * @tparam Traits Character traits type
 * @tparam Allocator Allocator type
 * @tparam NullTerminated Whether the string maintains null termination
 * @tparam Growth Growth factor for buffer expansion
 * @param is Input stream to read from
 * @param str String to store the extracted data
 * @return Reference to the input stream for chaining operations
 * @note Reads characters until whitespace is encountered or stream width limit is reached
 */
template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
inline auto operator>>(std::basic_istream<Char, Traits>& is,
                       basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>& str)
  -> std::basic_istream<Char, Traits>& {
    using _istream_type = std::basic_istream<
      typename basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated>::value_type,
      typename basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated>::traits_type>;
    typename _istream_type::sentry sentry(is);
    size_t extracted = 0;
    typename _istream_type::iostate err = _istream_type::goodbit;
    if (sentry) {
        const auto width = is.width();
        const size_t limit = (width > 0) ? static_cast<size_t>(width) : static_cast<size_t>(str.max_size());
        str.erase();
        for (auto got = is.rdbuf()->sgetc(); extracted < limit; ++extracted) {
            if (got == Traits::eof()) {
                err |= _istream_type::eofbit;
                is.width(0);
                break;
            }
            if (std::isspace(static_cast<char>(got))) {
                break;
            }
            str.push_back(static_cast<char>(got));
            got = is.rdbuf()->snextc();
        }
    }
    if (!extracted) {
        err |= _istream_type::failbit;
    }
    if (err) {
        is.setstate(err);
    }
    is.width(0);  // Reset width after extraction
    return is;
}

/**
 * @name String concatenation operators
 * @{
 */

/**
 * @brief Concatenates two basic_small_string objects.
 *
 * Creates a new string by concatenating the left-hand string with the right-hand string.
 *
 * @param lhs Left-hand side string
 * @param rhs Right-hand side string
 * @return A new string containing lhs followed by rhs
 *
 * @complexity Linear in the sum of the lengths of both strings
 */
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

/**
 * @brief Concatenates a basic_small_string with a C-style string.
 *
 * Creates a new string by appending the null-terminated string rhs to lhs.
 *
 * @param lhs Left-hand side string
 * @param rhs Right-hand side null-terminated string
 * @return A new string containing lhs followed by rhs
 *
 * @complexity Linear in the sum of the lengths of both strings
 */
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

/**
 * @brief Concatenates a basic_small_string with a single character.
 *
 * Creates a new string by appending the character rhs to lhs.
 *
 * @param lhs Left-hand side string
 * @param rhs Right-hand side character
 * @return A new string containing lhs followed by rhs
 *
 * @complexity Linear in the length of lhs, constant for appending the character
 */
template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
inline auto operator+(const basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>& lhs,
                      Char rhs) -> basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated> {
    auto result = lhs;
    result.push_back(rhs);
    return result;
}

/**
 * @brief Concatenates a C-style string with a basic_small_string.
 *
 * Creates a new string by prepending the null-terminated string lhs to rhs.
 *
 * @param lhs Left-hand side null-terminated string
 * @param rhs Right-hand side string
 * @return A new string containing lhs followed by rhs
 *
 * @complexity Linear in the sum of the lengths of both strings
 */
template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
inline auto operator+(const Char* lhs,
                      const basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>& rhs)
  -> basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated> {
    return basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated>(lhs, rhs.get_allocator()) + rhs;
}

/**
 * @brief Concatenates a single character with a basic_small_string.
 *
 * Creates a new string by prepending the character lhs to rhs.
 *
 * @param lhs Left-hand side character
 * @param rhs Right-hand side string
 * @return A new string containing lhs followed by rhs
 *
 * @complexity Linear in the length of rhs, constant for prepending the character
 */
template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
inline auto operator+(Char lhs,
                      const basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>& rhs)
  -> basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated> {
    return basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated>(1, lhs, rhs.get_allocator()) + rhs;
}

/**
 * @brief Concatenates two basic_small_string rvalue references.
 *
 * Efficiently concatenates two temporary strings by moving from both operands.
 *
 * @param lhs Left-hand side string (moved from)
 * @param rhs Right-hand side string (moved from)
 * @return A new string containing lhs followed by rhs
 *
 * @complexity Linear in the sum of the lengths of both strings, but more efficient
 *             due to move semantics avoiding unnecessary copies
 */
template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
inline auto operator+(basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>&& lhs,
                      basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>&& rhs)
  -> basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated> {
    basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated> result(std::move(lhs));
    result.append(std::move(rhs));
    return result;
}

/**
 * @brief Concatenates an rvalue basic_small_string with a const basic_small_string.
 *
 * Efficiently concatenates by moving from the left operand and copying the right.
 *
 * @param lhs Left-hand side string (moved from)
 * @param rhs Right-hand side string (copied)
 * @return A new string containing lhs followed by rhs
 *
 * @complexity Linear in the sum of the lengths of both strings, optimized by
 *             moving from lhs to avoid one copy operation
 */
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

/**
 * @brief Concatenates an rvalue basic_small_string with a C-style string.
 *
 * Efficiently concatenates by moving from the left operand and appending the string.
 *
 * @param lhs Left-hand side string (moved from)
 * @param rhs Right-hand side null-terminated string
 * @return A new string containing lhs followed by rhs
 *
 * @complexity Linear in the sum of the lengths of both strings, optimized by
 *             moving from lhs to avoid copying
 */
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

/**
 * @brief Concatenates an rvalue basic_small_string with a single character.
 *
 * Efficiently concatenates by moving from the left operand and appending the character.
 *
 * @param lhs Left-hand side string (moved from)
 * @param rhs Right-hand side character
 * @return A new string containing lhs followed by rhs
 *
 * @complexity Linear in the length of lhs for the move, constant for appending the character
 */
template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
inline auto operator+(basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>&& lhs, Char rhs)
  -> basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth> {
    auto result = std::move(lhs);
    result.push_back(rhs);
    return result;
}

/**
 * @brief Concatenates a const basic_small_string with an rvalue basic_small_string.
 *
 * Concatenates by copying the left operand and moving from the right.
 *
 * @param lhs Left-hand side string (copied)
 * @param rhs Right-hand side string (moved from)
 * @return A new string containing lhs followed by rhs
 *
 * @complexity Linear in the sum of the lengths of both strings, with move optimization
 *             for rhs reducing one copy operation
 */
template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
inline auto operator+(const basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>& lhs,
                      basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>&& rhs)
  -> basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated> {
    auto result = lhs;
    result.append(std::move(rhs));
    return result;
}

/**
 * @brief Concatenates a C-style string with an rvalue basic_small_string.
 *
 * Creates a new string from the C-style string and concatenates with the moved string.
 *
 * @param lhs Left-hand side null-terminated string
 * @param rhs Right-hand side string (moved from)
 * @return A new string containing lhs followed by rhs
 *
 * @complexity Linear in the sum of the lengths of both strings, with move optimization
 *             for rhs reducing one copy operation
 */
template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
inline auto operator+(const Char* lhs,
                      basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>&& rhs)
  -> basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated> {
    return basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated>(lhs, rhs.get_allocator()) +
           std::move(rhs);
}

/**
 * @brief Concatenates a single character with an rvalue basic_small_string.
 *
 * Creates a new string from the character and concatenates with the moved string.
 *
 * @param lhs Left-hand side character
 * @param rhs Right-hand side string (moved from)
 * @return A new string containing lhs followed by rhs
 *
 * @complexity Linear in the length of rhs, with move optimization reducing one copy operation
 */
template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
inline auto operator+(Char lhs, basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>&& rhs)
  -> basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated> {
    return basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated>(1, lhs, rhs.get_allocator()) +
           std::move(rhs);
}

// comparison operators
/**
 * @brief Three-way comparison operator between two basic_small_string objects
 * @param lhs Left-hand side basic_small_string
 * @param rhs Right-hand side basic_small_string
 * @return std::strong_ordering result of lexicographical comparison
 * @note Uses compare() method for efficient string comparison
 * @complexity Linear in the length of the shorter string
 */
// C++20/23 comparison operators (== and <=> synthesize !=, <, <=, >, >= and reversed operand orders).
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

// 16-byte Pure-SSO small_string (14B NUL-terminated / 15B byte string inline)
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
    return String{value, static_cast<typename String::size_type>(std::strlen(value)), allocator};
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
