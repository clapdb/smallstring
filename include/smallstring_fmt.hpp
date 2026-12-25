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

// Opt-in {fmt} integration for smallstring (fmt::formatter specialization and fmt-based
// to_small_string conversions). Kept separate from smallstring.hpp so consumers that only need
// the string type do not pull <fmt/format.h> into every translation unit or the C++20 module BMI.
//
// Reads <fmt/format.h> textually, always: fmt::formatter<basic_small_string> derives from
// fmt::formatter<std::string_view>, which requires textual fmt (or FMT_ATTACH_TO_GLOBAL_MODULE
// when an fmt module is also in play).
#if !defined(SMALLSTRING_ENABLE_FMT)
#define SMALLSTRING_ENABLE_FMT 1
#endif

#if SMALLSTRING_ENABLE_FMT

#if defined(STDB_USE_FMT_MODULE) && !defined(FMT_ATTACH_TO_GLOBAL_MODULE)
#error "smallstring_fmt.hpp reads fmt textually and specialises fmt::formatter, so an fmt built as a C++20 module must be built with FMT_ATTACH_TO_GLOBAL_MODULE."
#endif

#include <fmt/format.h>

#include <memory_resource>
#include <string_view>

#include "smallstring.hpp"
#include "umbra_string.hpp"

namespace small {

/**
 * @brief Converts a formattable value to a small string using fmt::format.
 *
 * @tparam String The target small string type to create
 * @tparam T The type of value to convert (must be formattable)
 * @param value The value to convert to string
 * @return A String object containing the formatted representation of value
 */
template <typename String, typename T>
auto to_small_string(T value) -> String {
    auto size = fmt::formatted_size("{}", value);
    auto formatted = String::create_uninitialized_string(size);
    fmt::format_to(formatted.data(), "{}", value);
    return formatted;
}

}  // namespace small

namespace small::pmr {

/**
 * @brief Converts a formattable value to a PMR small string using fmt::format.
 *
 * @tparam String The target PMR small string type to create
 * @tparam T The type of value to convert (must be formattable)
 * @param value The value to convert to string
 * @param allocator The polymorphic allocator to use for memory allocation
 * @return A String object containing the formatted representation of value
 */
template <typename String, typename T>
auto to_small_string(T value, std::pmr::polymorphic_allocator<char> allocator) -> String {
    auto size = fmt::formatted_size("{}", value);
    auto formatted = String::create_uninitialized_string(size, allocator);
    fmt::format_to(formatted.data(), "{}", value);
    return formatted;
}

}  // namespace small::pmr

/**
 * @brief fmt::format specialization for basic_small_string
 * @note Delegates format-spec parsing and formatting to fmt::formatter<std::string_view>
 */
template <typename Char,
          template <typename, template <class, bool> class, class T, class A, bool N, float G> class Buffer,
          template <typename, bool> class Core, class Traits, class Allocator, bool NullTerminated, float Growth>
struct fmt::formatter<small::basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>>
    : fmt::formatter<std::string_view>
{
    using fmt::formatter<std::string_view>::parse;

    auto format(const small::basic_small_string<Char, Buffer, Core, Traits, Allocator, NullTerminated, Growth>& str,
                fmt::format_context& ctx) const noexcept {
        return fmt::formatter<std::string_view>::format(str.view(), ctx);
    }
};

/**
 * @brief fmt::format specialization for basic_umbra_string
 */
template <typename Char, typename Traits, bool NullTerminated>
struct fmt::formatter<small::basic_umbra_string<Char, Traits, NullTerminated>> : fmt::formatter<std::string_view>
{
    using fmt::formatter<std::string_view>::parse;

    auto format(const small::basic_umbra_string<Char, Traits, NullTerminated>& str,
                fmt::format_context& ctx) const noexcept {
        return fmt::formatter<std::string_view>::format(str.view(), ctx);
    }
};

#endif  // SMALLSTRING_ENABLE_FMT
