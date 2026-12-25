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
// Defines the 8-byte compact core/buffer (`tiny_malloc_core`, `tiny_pmr_core`, `tiny_string_buffer`).

namespace small {

// Storage tiers specific to the 8-byte compact `tiny_string` representation.
enum class CoreType : uint8_t
{
    Internal = 0,
    Short = 1,
    Long = 2
};

constexpr inline uint8_t kIsInternal = std::to_underlying(CoreType::Internal);
constexpr inline uint8_t kIsShort = std::to_underlying(CoreType::Short);
constexpr inline uint8_t kIsLong = std::to_underlying(CoreType::Long);

template <typename S>
struct buffer_type_and_size
{
    S buffer_size;
    CoreType core_type;
};

static_assert(sizeof(buffer_type_and_size<uint32_t>) == 8);

template <typename Char, bool NullTerminated>
struct tiny_malloc_core
{
    using size_type = std::uint32_t;
    using use_std_allocator = std::true_type;

    /**
     * the internal_core will hold the data and the size, for sizeof(Char) == 1, and NullTerminated is true, the
     * capacity = 6, or if NullTerminated is false, the capacity = 7 will be stored in the core, the buf_ptr ==
     * c_str_ptr == data
     *
     * TODO: if want to support sizeof(Char) != 1, internal_core maybe to be deprecated.
     */
    struct internal_core
    {
        Char data[7];               ///< Embedded character storage (6 chars + null term or 7 chars)
        uint8_t internal_size : 6;  ///< Current string length (0-63, but limited by data array)
        uint8_t flag : 2;           ///< Storage type flag: must be 00 for Internal storage
    };  // struct internal_core
    static_assert(sizeof(internal_core) == 8);

    /**
     * the external_core will hold a pointer to the buffer, if the buffer size is less than 4k, the capacity and size
     * will be stored in the core, the buf_ptr == c_str_ptr
     * or store the capacity and size in the buffer head. [capacity:4B, size:4B]
     * the c_str_ptr point to the 8 bytes after the head, the c_str_ptr - 2 is the capacity, the c_str_ptr - 1 is the
     * size (char*)buf_ptr + 8 == c_str_ptr
     */
    struct external_core
    {
        /// Pointer to string data (48-bit addresses on modern 64-bit systems)
        int64_t c_str_ptr : 48;  ///< Address of character data (assumes little-endian)

        /**
         * @brief Compact storage for Short buffer metadata
         * @note Used when total capacity ≤ 256 characters
         * @note Fits capacity and size info in remaining 16 bits of external_core
         */
        struct cap_and_size
        {
            uint8_t cap : 5;    ///< Encoded capacity: real_capacity = (cap + 1) * 8 (range: 8-256)
            uint16_t size : 9;  ///< Current string size (max 256 characters)
            uint8_t flag : 2;   ///< Storage type flag: must be 01 for Short storage
        };

        /**
         * @brief Flag container for Long buffers (capacity and size live in buffer header)
         */
        struct idle_cap
        {
            uint16_t idle_or_ignore : 14;  ///< Reserved/unused bits for Long storage
            uint8_t flag : 2;              ///< Storage type flag: 10=Long
        };

        static_assert(sizeof(idle_cap) == 2);

        /**
         * @brief Union providing different views of the 16-bit metadata field
         * @note Interpretation depends on storage type flag:
         *       - flag=01: cap_size for Short buffers
         *       - flag=10: Long buffers (capacity/size in buffer header)
         *       - mask: raw 16-bit value for direct manipulation
         */
        union
        {
            idle_cap idle;          ///< Flag view for Long storage
            cap_and_size cap_size;  ///< Capacity/size info for Short storage
            uint16_t mask;          ///< Raw metadata bits for direct manipulation
        };

        /**
         * @brief Returns pointer to start of allocated buffer
         * @return Pointer to buffer beginning (before any header data)
         * @note For Short buffers: returns c_str_ptr directly
         * @note For Long buffers: returns c_str_ptr minus header size
         */
        [[nodiscard, gnu::always_inline]] auto get_buffer_ptr() const noexcept -> Char* {
            Assert(idle.flag == kIsShort || idle.flag == kIsLong, "the flag should be 01 (Short) or 10 (Long)");
            if (cap_size.flag == kIsShort) [[likely]] {
                return reinterpret_cast<Char*>(c_str_ptr);
            } else {
                return reinterpret_cast<Char*>(c_str_ptr) - sizeof(struct capacity_and_size<size_type>);
            }
        }
    };  // struct external_core

    static_assert(sizeof(external_core) == 8);
    /**
     * @brief Core storage union - exactly 8 bytes for efficient operations
     * @note All views represent the same memory location
     * @note Storage type determined by flag bits in lower 2 positions
     */
    union
    {
        uint64_t body;           ///< Raw 64-bit value for atomic operations and fast copying
        Char init_slice[8];      ///< Initialization helper: init[7]=0 makes empty string
        internal_core internal;  ///< Small string storage (embedded data + metadata)
        external_core external;  ///< Large string storage (pointer + metadata)
    };

    /**
     * @brief Calculates maximum capacity for internal (embedded) storage
     * @return Maximum characters that can be stored internally
     * @note Accounts for null termination and metadata overhead
     */
    consteval static inline auto internal_buffer_size() noexcept -> size_type {
        if constexpr (NullTerminated) {
            return sizeof(internal_core) - 2;
        } else {
            return sizeof(internal_core) - 1;
        }
    }

    /**
     * @brief Calculates header size for median and long external buffers
     * @return Size of metadata header in bytes
     * @note Header stores capacity and size information
     */
    consteval static inline auto median_long_buffer_header_size() noexcept -> size_type {
        if constexpr (NullTerminated) {
            return sizeof(struct capacity_and_size<size_type>) + 1;
        } else {
            return sizeof(struct capacity_and_size<size_type>);
        }
    }

    /**
     * @brief Returns maximum size for short buffer optimization
     * @return Maximum capacity for short buffer type
     * @note Short buffers use compact header encoding
     */
    consteval static inline auto max_short_buffer_size() noexcept -> size_type {
        if constexpr (NullTerminated) {
            return 255;
        } else {
            return 256;
        }
    }

    /**
     * @brief Returns maximum size for long buffer type
     * @return Maximum capacity for long buffer type
     * @note Limited by size_type range minus header overhead
     */
    consteval static inline auto max_long_buffer_size() noexcept -> size_type {
        return std::numeric_limits<size_type>::max() - median_long_buffer_header_size();
    }

    consteval static inline auto max_size() noexcept -> size_type { return max_long_buffer_size(); }

    constexpr static uint8_t kInterCore = std::to_underlying(CoreType::Internal);
    constexpr static uint8_t kShortCore = std::to_underlying(CoreType::Short);
    constexpr static uint8_t kLongCore = std::to_underlying(CoreType::Long);

    [[nodiscard]] auto get_core_type() const -> uint8_t { return external.idle.flag; }
    [[nodiscard, gnu::always_inline]] inline auto is_external() const noexcept -> bool { return internal.flag != 0; }
    [[nodiscard, gnu::always_inline]] inline auto is_inline() const noexcept -> bool { return internal.flag == 0; }

    /**
     * @brief Retrieves total buffer capacity from external buffer header
     * @return Total allocated buffer size in bytes
     * @note Only valid for Median and Long buffer types
     * @note Capacity includes space for data, header, and null termination
     */
    [[nodiscard, gnu::always_inline]] constexpr auto capacity_from_buffer_header() const noexcept -> size_type {
        Assert(external.idle.flag > 1, "the flag should be 10 / 11");
        // the capacity is stored in the buffer header, the capacity is 4 bytes, and it will handle NullTerminated in
        // allocate_new_external_buffer's logic
        return *(reinterpret_cast<size_type*>(external.c_str_ptr) - 2);
    }

    /**
     * @brief Calculates maximum usable capacity from external buffer header
     * @return Maximum number of characters that can be stored in the buffer
     * @note Only valid for Median and Long buffer types
     * @note Subtracts header size and null termination (if enabled) from total capacity
     * @note This is the actual usable space for string data
     */
    [[nodiscard, gnu::always_inline]] constexpr auto max_real_cap_from_buffer_header() const noexcept -> size_type {
        constexpr size_type kOverhead =
          safe::narrow_or_trap<size_type>(sizeof(struct capacity_and_size<size_type>)) + (NullTerminated ? 1U : 0U);
        return safe::checked_sub_u32_or_trap(capacity_from_buffer_header(), kOverhead);
    }

    /**
     * @brief Retrieves current string size from external buffer header
     * @return Current number of characters in string
     * @note Only valid for Median and Long buffer types
     * @note Size excludes null termination character
     */
    [[nodiscard, gnu::always_inline]] constexpr auto size_from_buffer_header() const noexcept -> size_type {
        Assert(external.idle.flag > 1, "the flag should be 10 / 11");
        return *(reinterpret_cast<size_type*>(external.c_str_ptr) - 1);
    }

    /**
     * @brief Updates string size in external buffer header
     * @param new_size New string size to set
     * @note Only valid for Median and Long buffer types
     * @note Performs bounds checking in debug builds
     */
    [[gnu::always_inline]] constexpr auto set_size_to_buffer_header(size_type new_size) const noexcept -> void {
        Assert(external.idle.flag > 1, "the flag should be 10 / 11");
        // check the new_size is less than the capacity
        Assert(capacity_from_buffer_header() > 256, "the capacity should be more than 256");
        Assert(new_size <= max_real_cap_from_buffer_header(), "the new size should be less than the capacity");
        *(reinterpret_cast<size_type*>(external.c_str_ptr) - 1) = new_size;
    }

    /**
     * @brief Atomically increases string size in external buffer header
     * @param size_to_increase Number of characters to add to current size
     * @return New size after increase
     * @note Only valid for Median and Long buffer types
     * @note Verifies sufficient idle capacity exists
     */
    [[nodiscard, gnu::always_inline]] constexpr auto increase_size_to_buffer_header(size_type size_to_increase) noexcept
      -> size_type {
        Assert(external.idle.flag > 1, "the flag should be 10 / 11");
        Assert(capacity_from_buffer_header() > 256, "the capacity should be no more than 32");
        // Capacity check is done by caller in increase_size_and_idle_and_set_term
        // check the new_size is less than the capacity
        auto* sz_ptr = reinterpret_cast<size_type*>(external.c_str_ptr) - 1;
        *sz_ptr = safe::checked_add_u32_or_trap(*sz_ptr, size_to_increase);
        return *sz_ptr;
    }

    /**
     * @brief Atomically decreases string size in external buffer header
     * @param size_to_decrease Number of characters to remove from current size
     * @return New size after decrease
     * @note Only valid for Median and Long buffer types
     * @note Verifies decrease amount doesn't exceed current size
     */
    [[nodiscard, gnu::always_inline]] constexpr auto decrease_size_to_buffer_header(
      size_type size_to_decrease) const noexcept -> size_type {
        Assert(external.idle.flag > 1, "the flag should be 10 / 11");
        // check the new_size is less than the capacity
        Assert(capacity_from_buffer_header() > 256, "the capacity should be more than 256");
        Assert(size_to_decrease <= size_from_buffer_header(),
               "the size to decrease should be less than the current size");
        auto* sz_ptr = reinterpret_cast<size_type*>(external.c_str_ptr) - 1;
        *sz_ptr = safe::checked_sub_u32_or_trap(*sz_ptr, size_to_decrease);
        return *sz_ptr;
    }

    /**
     * Retrieves the capacity and size values stored in the buffer header for medium/long strings.
     * The capacity_and_size struct is stored before the string data in the allocated buffer.
     * @return capacity_and_size<size_type> containing both capacity and size values
     */
    [[nodiscard, gnu::always_inline]] constexpr auto get_capacity_and_size_from_buffer_header() const noexcept
      -> capacity_and_size<size_type> {
        Assert(external.idle.flag > 1, "the flag should be 10 / 11");
        Assert(capacity_from_buffer_header() > 256, "the capacity should be more than 256");
        Assert(size_from_buffer_header() <= max_real_cap_from_buffer_header(),
               "the size should be less than the max real capacity");
        return *(reinterpret_cast<capacity_and_size<size_type>*>(external.c_str_ptr) - 1);
    }

    /**
     * @brief Calculates remaining capacity in external buffer for Median/Long types
     * @return Idle capacity as uint16_t (unused space in buffer)
     * @note Only valid for Median and Long buffer types (flag > 1)
     * @note Requires buffer capacity > 256 bytes
     * @note Subtracts current size, header size, and null termination from total capacity
     */
    [[nodiscard, gnu::always_inline]] constexpr auto get_idle_capacity_from_buffer_header() const noexcept
      -> size_type {
        Assert(external.idle.flag > 1, "the flag should be 10 / 11");
        Assert(capacity_from_buffer_header() > 256, "the capacity should be more than 256");
        auto [cap, size] = get_capacity_and_size_from_buffer_header();
        constexpr size_type kOverhead =
          safe::narrow_or_trap<size_type>(sizeof(struct capacity_and_size<size_type>)) + (NullTerminated ? 1U : 0U);
        const size_type real_cap = safe::checked_sub_u32_or_trap(cap, kOverhead);
        return safe::checked_sub_u32_or_trap(real_cap, size);
    }

    /**
     * @brief Calculates remaining capacity for all string storage types
     * @return Number of additional characters that can be stored
     * @note Handles all storage types: Internal (0), Short (1), Median (2), Long (3)
     * @note For internal storage: buffer size minus current size
     * @note For short storage: allocated capacity minus current size
     * @note For median/long storage: delegates to get_idle_capacity_from_buffer_header
     */
    [[nodiscard, gnu::always_inline]] constexpr auto idle_capacity() const noexcept -> size_type {
        auto flag = external.idle.flag;
        if (flag <= 1) [[likely]] {
            if (flag == 0) {
                return safe::checked_sub_u32_or_trap(internal_buffer_size(), internal.internal_size);
            }
            Assert(external.cap_size.cap <= 32, "the cap should be no more than 32");
            Assert(external.cap_size.size <= 256, "the size should be no more than 256");
            const size_type cap_u32 = external.cap_size.cap;
            const size_type short_cap = (cap_u32 + 1U) * 8U - (NullTerminated ? 1U : 0U);
            return safe::checked_sub_u32_or_trap(short_cap, external.cap_size.size);
        }
        Assert(flag == kLongCore, "the flag should be 2 for long");
        return get_idle_capacity_from_buffer_header();
    }

    /**
     * @brief Gets the total storage capacity of the string
     * @return Maximum number of characters that can be stored without reallocation
     * @note Handles all storage types: Internal (0), Short (1), Median/Long (2+)
     * @note For internal storage: returns fixed internal buffer size
     * @note For short storage: calculates from encoded capacity field
     * @note For median/long storage: reads from buffer header minus overhead
     * @note Capacity excludes null termination character if NullTerminated is true
     */
    [[nodiscard, gnu::always_inline]] constexpr auto capacity() const noexcept -> size_type {
        auto flag = external.idle.flag;
        // Fast path: Internal (0) and Short (1) are direct field accesses
        if (flag <= 1) [[likely]] {
            if (flag == 0) {
                return internal_buffer_size();
            }
            // Short storage
            const size_type cap_u32 = external.cap_size.cap;
            return (cap_u32 + 1U) * 8U - (NullTerminated ? 1U : 0U);
        }
        // Slow path: Median/Long require memory indirection
        return max_real_cap_from_buffer_header();
    }

    /**
     * @brief Gets the current size (length) of the string
     * @return Number of characters currently stored in the string
     * @note Handles all storage types: Internal (0), Short (1), Median/Long (2+)
     * @note For internal storage: reads from internal_size field
     * @note For short storage: reads from cap_size.size field
     * @note For median/long storage: reads from buffer header
     * @note Size excludes null termination character
     * @note Optimized with fast path for Internal/Short (direct field access)
     */
    [[nodiscard, gnu::always_inline]] constexpr auto size() const noexcept -> size_type {
        auto flag = external.idle.flag;
        // Fast path: Internal (0) and Short (1) are direct field accesses
        if (flag <= 1) [[likely]] {
            // Conditional select between internal_size and cap_size.size (compiles to cmov)
            // When flag==0: use internal_size, when flag==1: use cap_size.size
            return flag == 0 ? internal.internal_size : external.cap_size.size;
        }
        // Slow path: Median/Long require memory indirection
        return size_from_buffer_header();
    }

    /**
     * set_size, whithout cap changing
     */
    /**
     * @brief Sets string size and updates idle capacity, with null termination
     * @param new_size New string size to set
     * @note Updates size in appropriate storage location based on storage type
     * @note Automatically adds null termination when NullTerminated=true
     * @note Updates idle capacity tracking for Median storage
     */
    constexpr void set_size_and_idle_and_set_term(size_type new_size) noexcept {
        auto flag = external.idle.flag;
        #pragma GCC diagnostic push
        #pragma GCC diagnostic ignored "-Wconversion"
        switch (flag) {
            case 0: {
                // Internal buffer, the size is stored in the internal_core
                Assert(new_size <= internal_buffer_size(), "size exceeds internal buffer capacity");
                internal.internal_size = safe::narrow_or_trap<uint8_t>(new_size);
                // set the terminator
                if constexpr (NullTerminated) {
                    Assert(internal.internal_size < 7, "internal size exceeds limit");
                    internal.data[internal.internal_size] = '\0';
                }
                break;
            }
            case 1: {
                // Short buffer, the size is stored in the external_core
                Assert(new_size <= (external.cap_size.cap + 1UL) * 8UL - (NullTerminated ? 1UL : 0UL),
                       "the new size should be less than the max real capacity");
                external.cap_size.size = safe::narrow_or_trap<uint16_t>(new_size);
                if constexpr (NullTerminated) {
                    reinterpret_cast<Char*>(external.c_str_ptr)[new_size] = '\0';
                }
                break;
            }
            default: {
                Assert(flag == kLongCore, "the flag should be 2 for long");
                set_size_to_buffer_header(new_size);
                if constexpr (NullTerminated) {
                    reinterpret_cast<Char*>(external.c_str_ptr)[new_size] = '\0';
                }
                break;
            }
        }
        #pragma GCC diagnostic pop
    }

    /**
     * @brief Increases string size by specified amount with null termination
     * @param size_to_increase Number of characters to add to current size
     * @note Validates sufficient idle capacity exists before increasing
     * @note Adds null termination at new end position
     */
    constexpr void increase_size_and_idle_and_set_term(size_type size_to_increase) noexcept {
        auto flag = external.idle.flag;
        #pragma GCC diagnostic push
        #pragma GCC diagnostic ignored "-Wconversion"
        switch (flag) {
            case 0: {
                const size_t next = safe::checked_add_or_trap(internal.internal_size, size_to_increase);
                Assert(next <= internal_buffer_size(), "the new size should be less than the capacity");
                internal.internal_size = safe::narrow_or_trap<uint8_t>(next & 0x3FU);
                if constexpr (NullTerminated) {
                    internal.data[internal.internal_size] = '\0';
                }
                break;
            }
            case 1: {
                Assert(size_to_increase <= idle_capacity(), "the size to increase should be less than the idle size");
                const size_type next = safe::checked_add_u32_or_trap(external.cap_size.size, size_to_increase);
                external.cap_size.size = safe::narrow_or_trap<uint16_t>(next & 0x1FFU);
                if constexpr (NullTerminated) {
                    reinterpret_cast<Char*>(external.c_str_ptr)[external.cap_size.size] = '\0';
                }
                break;
            }
            default: {
                Assert(flag == kLongCore, "the flag should be 2 for long");
                Assert(size_to_increase <= idle_capacity(), "the size to increase should be less than the idle size");
                [[maybe_unused]] auto new_str_size = increase_size_to_buffer_header(size_to_increase);
                if constexpr (NullTerminated) {
                    reinterpret_cast<Char*>(external.c_str_ptr)[new_str_size] = '\0';
                }
                break;
            }
        #pragma GCC diagnostic pop
        }
    }

    /**
     * @brief Decreases string size by specified amount with null termination
     * @param size_to_decrease Number of characters to remove from current size
     * @note Validates decrease amount doesn't exceed current size
     * @note Adds null termination at new end position
     */
    constexpr void decrease_size_and_idle_and_set_term(size_type size_to_decrease) noexcept {
        #pragma GCC diagnostic push
        #pragma GCC diagnostic ignored "-Wconversion"
        auto flag = external.idle.flag;
        switch (flag) {
            case 0: {
                Assert(size_to_decrease <= internal.internal_size, "the size to decrease should be less than the size");
                const size_type next = safe::checked_sub_u32_or_trap(internal.internal_size, size_to_decrease);
                internal.internal_size = safe::narrow_or_trap<uint8_t>(next & 0x3FU);
                if constexpr (NullTerminated) {
                    internal.data[internal.internal_size] = '\0';
                }
                break;
            }
            case 1: {
                Assert(size_to_decrease <= external.cap_size.size,
                       "the size to decrease should be less than the current size");
                const size_type next = safe::checked_sub_u32_or_trap(external.cap_size.size, size_to_decrease);
                external.cap_size.size = safe::narrow_or_trap<uint16_t>(next & 0x1FFU);
                if constexpr (NullTerminated) {
                    reinterpret_cast<Char*>(external.c_str_ptr)[external.cap_size.size] = '\0';
                }
                break;
            }
            default: {
                Assert(flag == kLongCore, "the flag should be 2 for long");
                Assert(size_to_decrease <= size_from_buffer_header(),
                       "the size to decrease should be less than the current size");
                [[maybe_unused]] auto new_str_size = decrease_size_to_buffer_header(size_to_decrease);
                if constexpr (NullTerminated) {
                    reinterpret_cast<Char*>(external.c_str_ptr)[new_str_size] = '\0';
                }
                break;
            }
        }
        #pragma GCC diagnostic pop
    }

    [[nodiscard]] constexpr auto get_capacity_and_size() const noexcept -> capacity_and_size<size_type> {
        auto flag = external.idle.flag;
        switch (flag) {
            case 0:
                return {.capacity = internal_buffer_size(), .size = internal.internal_size};
            case 1: {
                const uint32_t cap_u32 = external.cap_size.cap;
                const uint32_t short_cap = (cap_u32 + 1U) * 8U - (NullTerminated ? 1U : 0U);
                return {.capacity = short_cap, .size = external.cap_size.size};
            }
            default: {
                auto [cap, size] = get_capacity_and_size_from_buffer_header();
                constexpr size_type kOverhead =
                  safe::narrow_or_trap<size_type>(sizeof(struct capacity_and_size<size_type>)) +
                  (NullTerminated ? 1U : 0U);
                const size_type real_cap = safe::checked_sub_u32_or_trap(cap, kOverhead);
                return {.capacity = real_cap, .size = size};
            }
        }
    }

    /**
     * @brief Returns pointer to beginning of string data (branchless version)
     * @return Mutable pointer to first character of string
     * @note For internal storage: points to embedded data array
     * @note For external storage: points to heap-allocated buffer
     * @note Always points to actual character data, not buffer header
     * @note Uses branchless selection for better performance with unpredictable access patterns
     */
    [[nodiscard, gnu::always_inline]] inline auto begin_ptr() noexcept -> Char* {
        auto flag = internal.flag;
        // Branchless select: flag == 0 means internal, otherwise external
        uintptr_t int_addr = reinterpret_cast<uintptr_t>(internal.data);
        uintptr_t ext_addr = reinterpret_cast<uintptr_t>(reinterpret_cast<Char*>(external.c_str_ptr));
        uintptr_t mask = (flag == 0) ? ~uintptr_t{0} : uintptr_t{0};  // All 1s if internal, all 0s if external
        return reinterpret_cast<Char*>((int_addr & mask) | (ext_addr & ~mask));
    }

    [[nodiscard, gnu::always_inline]] inline auto begin_ptr() const noexcept -> const Char* {
        auto flag = internal.flag;
        uintptr_t int_addr = reinterpret_cast<uintptr_t>(internal.data);
        uintptr_t ext_addr = reinterpret_cast<uintptr_t>(reinterpret_cast<const Char*>(external.c_str_ptr));
        uintptr_t mask = (flag == 0) ? ~uintptr_t{0} : uintptr_t{0};
        return reinterpret_cast<const Char*>((int_addr & mask) | (ext_addr & ~mask));
    }

    [[nodiscard, gnu::always_inline]] inline auto get_string_view() const noexcept -> std::string_view {
        auto flag = external.idle.flag;
        switch (flag) {
            case 0:
                return std::string_view{internal.data, internal.internal_size};
            case 1:
                return std::string_view{reinterpret_cast<Char*>(external.c_str_ptr), external.cap_size.size};
            default:
                return std::string_view{reinterpret_cast<Char*>(external.c_str_ptr), size_from_buffer_header()};
        }
    }

    /**
     * @brief Returns both begin and end pointers in a single operation
     * @return Pair of (begin_ptr, end_ptr) for efficient iteration setup
     * @note Single switch statement to get both pointers, reducing branch overhead
     * @note Prefer this over separate begin_ptr()/end_ptr() calls when both are needed
     */
    [[nodiscard, gnu::always_inline]] constexpr auto begin_end_ptr() noexcept -> std::pair<Char*, Char*> {
        auto flag = internal.flag;
        switch (flag) {
            case 0:
                return {internal.data, &internal.data[internal.internal_size]};
            case 1: {
                auto ptr = reinterpret_cast<Char*>(external.c_str_ptr);
                return {ptr, ptr + external.cap_size.size};
            }
            default: {
                auto ptr = reinterpret_cast<Char*>(external.c_str_ptr);
                return {ptr, ptr + size_from_buffer_header()};
            }
        }
    }

    /**
     * @brief Returns pointer to one-past-end of string data
     * @return Mutable pointer to position after last character
     * @note Efficient one-pass calculation avoiding separate size() calls
     * @note Points to null terminator position for null-terminated strings
     * @note Used for iterator end() and range-based operations
     */
    [[nodiscard, gnu::always_inline]] constexpr auto end_ptr() noexcept -> Char* {
        auto flag = internal.flag;
        switch (flag) {
            case 0:
                return &internal.data[internal.internal_size];
            case 1:
                return reinterpret_cast<Char*>(external.c_str_ptr) + external.cap_size.size;
            default:
                return reinterpret_cast<Char*>(external.c_str_ptr) + size_from_buffer_header();
        }
    }

    [[nodiscard, gnu::always_inline]] constexpr auto end_ptr() const noexcept -> const Char* {
        auto flag = internal.flag;
        switch (flag) {
            case 0:
                return &internal.data[internal.internal_size];
            case 1:
                return reinterpret_cast<const Char*>(external.c_str_ptr) + external.cap_size.size;
            default:
                return reinterpret_cast<const Char*>(external.c_str_ptr) + size_from_buffer_header();
        }
    }

    /**
     * @brief Efficiently swaps two tiny_malloc_core instances
     * @param other The core to swap with
     * @note Uses simple 64-bit value swap for maximum performance
     * @note Swaps all storage state atomically
     */
    auto swap(tiny_malloc_core& other) noexcept -> void {
        auto temp_body = other.body;
        other.body = body;
        body = temp_body;
    }

    // Constructors and lifecycle management

    /**
     * @brief Default constructor creating empty string state
     * @param unused Allocator parameter (ignored for tiny_malloc_core)
     * @note Initializes to empty string with internal storage
     */
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init)
    constexpr tiny_malloc_core([[maybe_unused]] const std::allocator<Char>& unused = std::allocator<Char>{}) noexcept
        : body{0} {}

    /// Copy constructor - copies entire storage state
    constexpr tiny_malloc_core(const tiny_malloc_core& other) noexcept : body(other.body) {}

    /// Allocator-extended copy constructor (allocator ignored)
    constexpr tiny_malloc_core(const tiny_malloc_core& other,
                               [[maybe_unused]] const std::allocator<Char>& unused) noexcept
        : body(other.body) {}

    /// Move constructor - transfers ownership and resets source to empty
    constexpr tiny_malloc_core(tiny_malloc_core&& gone) noexcept : body{std::exchange(gone.body, 0)} {}
    ~tiny_malloc_core() = default;
    /// Copy assignment deleted - cores should not be reassigned after construction
    auto operator=(const tiny_malloc_core& other) -> tiny_malloc_core& = delete;
    /// Move assignment deleted - cores should not be reassigned after construction
    auto operator=(tiny_malloc_core&& other) noexcept -> tiny_malloc_core& = delete;
};  // struct tiny_malloc_core

static_assert(sizeof(tiny_malloc_core<char, true>) == 8, "tiny_malloc_core should be 8 bytes");

/**
 * @brief PMR-enabled 8-byte core extending tiny_malloc_core with polymorphic allocation
 * @tparam Char Character type (char, wchar_t, etc.)
 * @tparam NullTerminated Whether strings are null-terminated
 * @note Inherits all storage logic from tiny_malloc_core but uses PMR allocator
 */
template <typename Char, bool NullTerminated>
struct tiny_pmr_core : public tiny_malloc_core<Char, NullTerminated>
{
    /// PMR allocator for custom memory resource management
    std::pmr::polymorphic_allocator<Char> pmr_allocator = {};

    using use_std_allocator = std::false_type;  ///< Type trait: uses PMR instead of std::allocator
    /**
     * @brief Swaps two tiny_pmr_core instances with allocator validation
     * @param other The core to swap with
     */
    auto swap(tiny_pmr_core& other) noexcept -> void {
        Assert(pmr_allocator.resource() == other.pmr_allocator.resource(), "the swap's 2 allocator is not the same");
        tiny_malloc_core<Char, NullTerminated>::swap(other);
    }

    constexpr tiny_pmr_core(const std::pmr::polymorphic_allocator<Char>& allocator) noexcept
        : tiny_malloc_core<Char, NullTerminated>(), pmr_allocator(allocator) {}

    constexpr tiny_pmr_core() noexcept = delete;

    constexpr tiny_pmr_core(const tiny_pmr_core& other) noexcept
        : tiny_malloc_core<Char, NullTerminated>(other), pmr_allocator(other.pmr_allocator) {}

    constexpr tiny_pmr_core(const tiny_pmr_core& other, const std::pmr::polymorphic_allocator<Char>& allocator) noexcept
        : tiny_malloc_core<Char, NullTerminated>(other), pmr_allocator(allocator) {}

    constexpr tiny_pmr_core(tiny_pmr_core&& gone) noexcept
        : tiny_malloc_core<Char, NullTerminated>(std::move(gone)), pmr_allocator(gone.pmr_allocator) {}

    ~tiny_pmr_core() = default;
    auto operator=(const tiny_pmr_core& other) -> tiny_pmr_core& = delete;
    auto operator=(tiny_pmr_core&& other) noexcept -> tiny_pmr_core& = delete;

};  // struct tiny_pmr_core

/**
 * @brief Buffer management class for 8-byte tiny string optimization
 * @tparam Char Character type
 * @tparam Core Core storage type (tiny_malloc_core or tiny_pmr_core)
 * @tparam Traits Character traits (std::char_traits)
 * @tparam Allocator Allocator type for memory management
 * @tparam NullTerminated Whether strings maintain null termination
 * @tparam Growth Growth factor for buffer reallocation (default 1.5)
 */
template <typename Char, template <typename, bool> typename Core, class Traits, class Allocator, bool NullTerminated,
          float Growth = 1.5F>
class tiny_string_buffer
{
   protected:
    /// Standard STL container type definitions for compatibility
    using value_type = typename Traits::char_type;  ///< Character type from traits
    using traits_type = Traits;                     ///< Character traits for operations
    using allocator_type = Allocator;               ///< Memory allocator type
    using size_type = std::uint32_t;                ///< Size/index type (32-bit for efficiency)
    using difference_type = typename std::allocator_traits<Allocator>::difference_type;  ///< Iterator difference type

    /// Reference types for element access
    using reference = typename std::allocator_traits<Allocator>::value_type&;              ///< Mutable reference
    using const_reference = const typename std::allocator_traits<Allocator>::value_type&;  ///< Immutable reference
    using pointer = typename std::allocator_traits<Allocator>::pointer;                    ///< Mutable pointer
    using const_pointer = const typename std::allocator_traits<Allocator>::const_pointer;  ///< Immutable pointer

    /// Iterator types for STL compatibility
    using iterator = Char*;                                                ///< Mutable iterator (raw pointer)
    using const_iterator = const Char*;                                    ///< Immutable iterator (raw pointer)
    using reverse_iterator = std::reverse_iterator<iterator>;              ///< Reverse mutable iterator
    using const_reverse_iterator = std::reverse_iterator<const_iterator>;  ///< Reverse immutable iterator

    /// Standard "not found" position marker (maximum size_type value)
    constexpr static size_t npos = std::numeric_limits<size_type>::max();

    using core_type = Core<Char, NullTerminated>;

   private:
    core_type _core;  ///< The actual storage core containing all string data and metadata

    /**
     * @brief Validates that the allocator is properly initialized
     * @return true if allocator is valid, false otherwise
     * @note For standard allocators always returns true, for PMR checks initialization
     */
    [[nodiscard]] auto check_the_allocator() const -> bool {
        if constexpr (core_type::use_std_allocator::value) {
            return true;
        } else {
            return _core.pmr_allocator != std::pmr::polymorphic_allocator<Char>{};
        }
    }

    /**
     * @brief Out-of-line bad_alloc thrower to keep hot allocation paths small
     */
    [[noreturn, gnu::noinline]] static void throw_bad_alloc() { SMALLSTRING_THROW_BAD_ALLOC(); }

    /**
     * @brief Allocates raw bytes via std::malloc, throwing std::bad_alloc on failure
     * @param bytes Number of bytes to allocate
     * @return Non-null pointer to allocated storage
     * @throws std::bad_alloc if allocation fails
     */
    [[nodiscard, gnu::always_inline]] static auto allocate_raw(size_type bytes) -> void* {
        void* buf = std::malloc(bytes);
        if (buf == nullptr) [[unlikely]] {
            throw_bad_alloc();
        }
        return buf;
    }

    /**
     * @brief Allocates a new external buffer and sets up header metadata
     * @param type_and_size Buffer configuration (type and size)
     * @param old_str_size Size of existing string data to preserve
     * @param allocator_ptr Optional PMR allocator pointer
     * @return Configured external core structure with allocated buffer
     * @throws std::bad_alloc if allocation fails
     * @note Handles Short and Long buffer types with appropriate headers
     */
    inline static auto allocate_new_external_buffer(
      struct buffer_type_and_size<size_type> type_and_size, size_type old_str_size,
      std::pmr::polymorphic_allocator<Char>* allocator_ptr = nullptr) -> typename core_type::external_core {
        // make sure the old_str_size <= new_buffer_size
        auto type = type_and_size.core_type;
        auto new_buffer_size = type_and_size.buffer_size;
        #pragma GCC diagnostic push
        #pragma GCC diagnostic ignored "-Wconversion"

        switch (type) {
            case CoreType::Internal: {
                Assert(false, "the internal buffer should not be allocated");
                __builtin_unreachable();
            }
            case CoreType::Short: {
                Assert(type_and_size.buffer_size % 8 == 0, "the buffer_size should be aligned to 8");
                void* buf = nullptr;
                if constexpr (core_type::use_std_allocator::value) {
                    buf = allocate_raw(new_buffer_size);
                } else {
                    buf = allocator_ptr->allocate(new_buffer_size);
                }
                const size_type short_cap_units = safe::checked_sub_u32_or_trap(type_and_size.buffer_size / 8U, 1U);
                return {.c_str_ptr = reinterpret_cast<int64_t>(buf),
                        .cap_size = {.cap = safe::narrow_or_trap<uint8_t>(short_cap_units & 0x1FU),
                                     .size = safe::narrow_or_trap<uint16_t>(old_str_size),
                                     .flag = kIsShort}};
            }
            case CoreType::Long: {
                void* buf = nullptr;
                if constexpr (core_type::use_std_allocator::value) {
                    buf = allocate_raw(new_buffer_size);
                } else {
                    buf = allocator_ptr->allocate(new_buffer_size);
                }
                auto* head = reinterpret_cast<capacity_and_size<size_type>*>(buf);
                head->capacity = new_buffer_size;
                head->size = old_str_size;
                return {.c_str_ptr = reinterpret_cast<int64_t>(head + 1),
                        .idle = {.idle_or_ignore = 0, .flag = kIsLong}};
                #pragma GCC diagnostic pop
            }
            default:
                __builtin_unreachable();
        }
    }

   protected:
    /**
     * @brief Maximum string size whose 8-byte aligned long buffer size still fits in size_type
     * @return Maximum representable string size for CoreType::Long
     */
    [[nodiscard, gnu::always_inline]] consteval static inline auto max_aligned_long_buffer_size() noexcept -> size_t {
        constexpr size_t kMaxAlignedBuffer = std::numeric_limits<size_type>::max() & ~size_type{7};
        constexpr size_t kHeaderSize = core_type::median_long_buffer_header_size();
        constexpr size_t kMaxAlignedByHeader = kMaxAlignedBuffer - kHeaderSize;
        constexpr size_t kMaxLongSize = core_type::max_long_buffer_size();
        return kMaxAlignedByHeader < kMaxLongSize ? kMaxAlignedByHeader : kMaxLongSize;
    }

    /**
     * @brief Determines optimal buffer size and type for a given string size
     * @param size Required string capacity
     * @return Buffer configuration with type (Internal/Short/Long) and aligned size
     * @note Uses size thresholds to select most efficient storage strategy
     */
    [[nodiscard, gnu::always_inline]] constexpr static inline auto calculate_new_buffer_size(size_t size) noexcept
      -> buffer_type_and_size<size_type> {
        if (size <= core_type::internal_buffer_size()) [[unlikely]] {
            return {.buffer_size = core_type::internal_buffer_size(), .core_type = CoreType::Internal};
        }
        if (size <= core_type::max_short_buffer_size()) [[likely]] {
            if constexpr (NullTerminated) {
                return {.buffer_size =
                          safe::narrow_or_trap<size_type>(AlignUpTo<8>(safe::checked_add_or_trap(size, size_t{1}))),
                        .core_type = CoreType::Short};
            } else {
                return {.buffer_size = safe::narrow_or_trap<size_type>(AlignUpTo<8>(size)),
                        .core_type = CoreType::Short};
            }
        }
        [[maybe_unused]] constexpr size_t kMaxAlignedLongSize = max_aligned_long_buffer_size();
        SMALLSTRING_CHECK(size <= kMaxAlignedLongSize);
        constexpr size_t kHeaderSize = core_type::median_long_buffer_header_size();
        const uint64_t aligned = AlignUpTo<8>(safe::checked_add_or_trap(size, kHeaderSize));
        SMALLSTRING_CHECK(aligned <= std::numeric_limits<size_type>::max());
        return {.buffer_size = safe::narrow_or_trap<size_type>(aligned), .core_type = CoreType::Long};
    }

    /**
     * @brief Calculates buffer size with growth factor applied
     * @param size Base string size
     * @param growth Growth multiplier (e.g., 1.5 for 50% growth)
     * @return Buffer configuration for grown capacity
     * @note Used when reallocating for capacity expansion
     */
    [[nodiscard, gnu::always_inline]] constexpr static inline auto calculate_new_buffer_size(size_t size,
                                                                                             float growth) noexcept
      -> buffer_type_and_size<size_type> {
        constexpr size_t kMaxAlignedLongSize = max_aligned_long_buffer_size();
        SMALLSTRING_CHECK(size <= kMaxAlignedLongSize);
        const size_t grown = safe::scale_capacity(size, growth, kMaxAlignedLongSize);
        return calculate_new_buffer_size(grown < size ? size : grown);
    }

    /**
     * @brief Returns the current storage type of the string buffer
     * @return Core type (Internal/Short/Long) as uint8_t
     * @note Used for debugging and optimization decisions
     */
    [[nodiscard]] auto get_core_type() const -> uint8_t { return _core.get_core_type(); }

    /**
     * @brief Fast initial allocation with predetermined buffer configuration
     * @param cap_and_type Pre-calculated buffer type and capacity
     * @param size String size to initialize
     * @throws std::bad_alloc if allocation fails
     * @note Optimized path - caller must ensure cap_and_type is valid for size
     * @note Handles Internal, Short, and Long buffer allocation strategies
     */
    constexpr void initial_allocate(buffer_type_and_size<size_type> cap_and_type, size_type size) {
        auto type = cap_and_type.core_type;
        auto new_buffer_size = cap_and_type.buffer_size;
        #pragma GCC diagnostic push
        #pragma GCC diagnostic ignored "-Wconversion"
        switch (type) {
            case CoreType::Internal:
                _core.internal.flag = kIsInternal;
                _core.internal.internal_size = safe::narrow_or_trap<uint8_t>(size);
                if constexpr (NullTerminated) {
                    _core.internal.data[size] = '\0';
                }
                break;
            case CoreType::Short: {
                Assert(new_buffer_size % 8 == 0, "the buffer_size should be aligned to 8");
                void* buf = nullptr;
                if constexpr (core_type::use_std_allocator::value) {
                    buf = allocate_raw(new_buffer_size);
                } else {
                    buf = _core.pmr_allocator.allocate(new_buffer_size);
                }
                if constexpr (NullTerminated) {
                    reinterpret_cast<Char*>(buf)[size] = '\0';
                }
                const size_type short_cap_units = safe::checked_sub_u32_or_trap(new_buffer_size / 8U, 1U);
                _core.external = {.c_str_ptr = reinterpret_cast<int64_t>(buf),
                                  .cap_size = {.cap = safe::narrow_or_trap<uint8_t>(short_cap_units & 0x1FU),
                                               .size = safe::narrow_or_trap<uint16_t>(size),
                                               .flag = kIsShort}};
                break;
            }
            case CoreType::Long: {
                void* buf = nullptr;
                if constexpr (core_type::use_std_allocator::value) {
                    buf = allocate_raw(new_buffer_size);
                } else {
                    buf = _core.pmr_allocator.allocate(new_buffer_size);
                }
                auto* head = reinterpret_cast<capacity_and_size<size_type>*>(buf);
                head->capacity = new_buffer_size;
                head->size = size;
                if constexpr (NullTerminated) {
                    reinterpret_cast<Char*>(buf)[size + sizeof(struct capacity_and_size<size_type>)] = '\0';
                }
                _core.external = {.c_str_ptr = reinterpret_cast<int64_t>(head + 1),
                                  .idle = {.idle_or_ignore = 0, .flag = kIsLong}};
                break;
                #pragma GCC diagnostic pop
            }
        }
        return;
    }

    /**
     * @brief Convenient initial allocation that calculates optimal buffer configuration
     * @param new_string_size Size of string to allocate space for
     * @throws std::bad_alloc if allocation fails
     * @note Automatically determines best buffer type and size for given capacity
     */
    [[gnu::always_inline]] constexpr inline void initial_allocate(size_t new_string_size) {
        // Assert(new_string_size <= std::numeric_limits<size_type>::max(),
        Assert(new_string_size < core_type::max_long_buffer_size(),
               "the new_string_size should be less than the max value of size_type");
        auto cap_and_type = calculate_new_buffer_size(new_string_size);
        initial_allocate(cap_and_type, safe::narrow_or_trap<size_type>(new_string_size));
    }

    /**
     * @brief Cold reallocation path for allocate_more / prepare_append
     * @tparam Term Whether to add null termination at old_size
     * @param new_append_size Additional capacity needed
     * @throws std::bad_alloc if allocation fails (strong exception guarantee)
     */
    [[gnu::noinline]] void grow_for_append(size_type new_append_size) {
        auto old_size = size();
        const size_t needed = safe::checked_add_or_trap(old_size, new_append_size);
        // if need allocate a new buffer, always an external buffer
        typename core_type::external_core new_external;
        if constexpr (core_type::use_std_allocator::value) {
            new_external =
              allocate_new_external_buffer(calculate_new_buffer_size(needed, Growth), old_size);
        } else {
            new_external = allocate_new_external_buffer(calculate_new_buffer_size(needed, Growth),
                                                        old_size, &_core.pmr_allocator);
        }

        // copy the old data to the new buffer
        if (old_size > 0) [[likely]] {
            std::memcpy(reinterpret_cast<Char*>(new_external.c_str_ptr), get_buffer(), old_size);
        }
        if constexpr (NullTerminated) {
            reinterpret_cast<Char*>(new_external.c_str_ptr)[old_size] = '\0';
        }
        // deallocate the old buffer
        if (_core.is_external()) [[likely]] {
            if constexpr (core_type::use_std_allocator::value) {
                std::free(_core.external.get_buffer_ptr());
            } else {
                // the size is not used, so just set it to 0
                _core.pmr_allocator.deallocate(_core.external.get_buffer_ptr(), 0);
            }
        }
        // replace the old external with the new one
        _core.external = new_external;
    }

    [[gnu::always_inline]] void allocate_more(size_type new_append_size) {
        if (_core.idle_capacity() >= new_append_size) [[likely]] {
            return;
        }
        grow_for_append(new_append_size);
    }

    /**
     * @brief Single-switch fused capacity check + size advance for append / push_back
     * @param count Number of characters to append (> 0)
     * @return Pointer to the start of the newly appended region [old_size, old_size + count)
     * @note Avoids redundant flag decodes and buffer header loads across allocate_more + end + increase_size
     */
    [[nodiscard, gnu::always_inline]] auto prepare_append(size_type count) -> Char* {
        #pragma GCC diagnostic push
        #pragma GCC diagnostic ignored "-Wconversion"
        const auto flag = _core.external.idle.flag;
        if (flag == kIsLong) {
            auto* head = reinterpret_cast<capacity_and_size<size_type>*>(_core.external.c_str_ptr) - 1;
            const size_type old_size = head->size;
            const size_type max_cap =
              safe::checked_sub_u32_or_trap(head->capacity, core_type::median_long_buffer_header_size());
            const size_t next_size = safe::checked_add_or_trap(old_size, count);
            if (next_size <= max_cap) [[likely]] {
                head->size = safe::narrow_or_trap<size_type>(next_size);
                auto* dst = reinterpret_cast<Char*>(_core.external.c_str_ptr) + old_size;
                if constexpr (NullTerminated) {
                    dst[count] = '\0';
                }
                return dst;
            }
        } else if (flag == kIsShort) {
            const size_type old_size = _core.external.cap_size.size;
            const size_type cap_u32 = _core.external.cap_size.cap;
            const size_type max_cap = (cap_u32 + 1U) * 8U - (NullTerminated ? 1U : 0U);
            const size_t next_size = safe::checked_add_or_trap(old_size, count);
            if (next_size <= max_cap) [[likely]] {
                _core.external.cap_size.size = safe::narrow_or_trap<uint16_t>(next_size & 0x1FFU);
                auto* dst = reinterpret_cast<Char*>(_core.external.c_str_ptr) + old_size;
                if constexpr (NullTerminated) {
                    dst[count] = '\0';
                }
                return dst;
            }
        } else {
            const size_type old_size = _core.internal.internal_size;
            const size_t next_size = safe::checked_add_or_trap(old_size, count);
            if (next_size <= core_type::internal_buffer_size()) [[likely]] {
                _core.internal.internal_size = safe::narrow_or_trap<uint8_t>(next_size & 0x3FU);
                auto* dst = _core.internal.data + old_size;
                if constexpr (NullTerminated) {
                    dst[count] = '\0';
                }
                return dst;
            }
        }
        grow_for_append(count);
        // After grow_for_append, storage is guaranteed external (Short or Long) with sufficient capacity
        if (_core.external.idle.flag == kIsShort) {
            const size_type old_size = _core.external.cap_size.size;
            const size_type next_size = safe::checked_add_u32_or_trap(old_size, count);
            _core.external.cap_size.size = safe::narrow_or_trap<uint16_t>(next_size & 0x1FFU);
            auto* dst = reinterpret_cast<Char*>(_core.external.c_str_ptr) + old_size;
            if constexpr (NullTerminated) {
                dst[count] = '\0';
            }
            return dst;
        }
        auto* head = reinterpret_cast<capacity_and_size<size_type>*>(_core.external.c_str_ptr) - 1;
        const size_type old_size = head->size;
        head->size = safe::checked_add_u32_or_trap(old_size, count);
        auto* dst = reinterpret_cast<Char*>(_core.external.c_str_ptr) + old_size;
        if constexpr (NullTerminated) {
            dst[count] = '\0';
        }
        return dst;
        #pragma GCC diagnostic pop
    }

   public:
    template <bool PreserveData = true>
    constexpr void reserve_capacity(size_type new_cap) {
#ifndef NDEBUG
        auto origin_core_type = _core.get_core_type();
#endif
        auto [old_cap, old_size] = get_capacity_and_size();
        if (new_cap > old_cap) [[likely]] {
            typename core_type::external_core new_external;

            auto new_buffer_type_and_size = calculate_new_buffer_size(new_cap);
            if constexpr (core_type::use_std_allocator::value) {
                new_external = allocate_new_external_buffer(new_buffer_type_and_size, old_size);
            } else {
                new_external = allocate_new_external_buffer(new_buffer_type_and_size, old_size, &_core.pmr_allocator);
            }
            if constexpr (PreserveData) {
                if (old_size > 0) [[likely]] {
                    std::memcpy(reinterpret_cast<Char*>(new_external.c_str_ptr), get_buffer(), old_size);
                }
                if constexpr (NullTerminated) {
                    reinterpret_cast<Char*>(new_external.c_str_ptr)[old_size] = '\0';
                }
            }
            if (_core.is_external()) [[likely]] {
                if constexpr (core_type::use_std_allocator::value) {
                    std::free(_core.external.get_buffer_ptr());
                } else {
                    _core.pmr_allocator.deallocate(_core.external.get_buffer_ptr(), 0);
                }
            }
            _core.external = new_external;
        }
#ifndef NDEBUG
        auto new_core_type = _core.get_core_type();
        Assert(origin_core_type <= new_core_type, "the core type should stay or grow");
#endif
    }

    constexpr void shrink_to_fit() {
        auto [cap, sz] = get_capacity_and_size();
        Assert(cap >= sz, "cap should always be greater or equal to size");
        auto cap_and_type = calculate_new_buffer_size(sz);
        if (cap > cap_and_type.buffer_size) {
            tiny_string_buffer shrunk{get_allocator()};
            shrunk.initial_allocate(cap_and_type, sz);
            if (sz > 0) [[likely]] {
                std::memcpy(shrunk.get_buffer(), get_buffer(), sz);
            }
            swap(shrunk);
        }
    }

    constexpr void move_assign(tiny_string_buffer&& other) noexcept {
        if (_core.is_external()) [[likely]] {
            if constexpr (core_type::use_std_allocator::value) {
                std::free(reinterpret_cast<void*>(_core.external.get_buffer_ptr()));
            } else {
                _core.pmr_allocator.deallocate(_core.external.get_buffer_ptr(), 0);
            }
        }
        _core.body = std::exchange(other._core.body, 0);
        if constexpr (!core_type::use_std_allocator::value) {
            using pmr_alloc_t = std::pmr::polymorphic_allocator<Char>;
            _core.pmr_allocator.~pmr_alloc_t();
            ::new (&_core.pmr_allocator) pmr_alloc_t(other._core.pmr_allocator);
        }
    }

    [[nodiscard, gnu::always_inline]] auto is_inline() const noexcept -> bool { return _core.is_inline(); }
    [[nodiscard, gnu::always_inline]] auto is_external() const noexcept -> bool { return _core.is_external(); }

    [[nodiscard, gnu::always_inline]] auto has_spare_capacity(size_type add) const noexcept -> bool {
        return _core.idle_capacity() >= add;
    }

    [[nodiscard, gnu::always_inline]] auto idle_capacity() const noexcept -> size_type { return _core.idle_capacity(); }

    [[nodiscard]] auto get_capacity_and_size() const noexcept -> capacity_and_size<size_type> {
        return _core.get_capacity_and_size();
    }

    // increase the size, and won't change the capacity, so the internal/exteral'type or ptr will not change
    // you should always call the allocate_new_external_buffer first, then call this function
    [[gnu::always_inline]] inline void clear_buffer() noexcept { set_size(0); }
    [[gnu::always_inline]] inline void pop_back_one() noexcept { decrease_size(1); }
    [[gnu::always_inline]] inline void increase_size(size_type delta) noexcept {
#ifndef NDEBUG
        auto origin_core_type = _core.get_core_type();
#endif
        _core.increase_size_and_idle_and_set_term(delta);
#ifndef NDEBUG
        auto new_core_type = _core.get_core_type();
        Assert(origin_core_type == new_core_type, "the core type should not change");
#endif
    }

    [[gnu::always_inline]] inline void set_size(size_type new_size) noexcept {
#ifndef NDEBUG
        auto origin_core_type = _core.get_core_type();
#endif
        _core.set_size_and_idle_and_set_term(new_size);
#ifndef NDEBUG
        auto new_core_type = _core.get_core_type();
        Assert(origin_core_type == new_core_type, "the core type should not change");
#endif
    }

    [[gnu::always_inline]] inline void decrease_size(size_type delta) noexcept {
#ifndef NDEBUG
        auto origin_core_type = _core.get_core_type();
#endif
        _core.decrease_size_and_idle_and_set_term(delta);
#ifndef NDEBUG
        auto new_core_type = _core.get_core_type();
        Assert(origin_core_type == new_core_type, "the core type should not change");
#endif
    }

   public:
    constexpr tiny_string_buffer([[maybe_unused]] const Allocator& allocator) noexcept : _core{allocator} {
#ifdef SMALL_STD_PMR_CHECK
        if constexpr (not core_type::use_std_allocator::value) {
            Assert(check_the_allocator(), "the pmr default allocator is not allowed to be used in small_string");
        }
#endif
    }

    constexpr tiny_string_buffer(const tiny_string_buffer& other) = delete;
    constexpr tiny_string_buffer(const tiny_string_buffer& other,
                                 [[maybe_unused]] const Allocator& allocator) = delete;

    constexpr tiny_string_buffer(tiny_string_buffer&& other) noexcept = delete;

    // move constructor
    constexpr tiny_string_buffer(tiny_string_buffer&& other, [[maybe_unused]] const Allocator& /*unused*/) noexcept
        : _core(std::move(other._core)) {
#ifdef SMALL_STD_PMR_CHECK
        Assert(
          check_the_allocator(),
          "the pmr default allocator is not allowed to be used in small_string");  // very important, check the
                                                                                   // allocator incorrect injected into.
#endif
    }

    ~tiny_string_buffer() noexcept {
        if constexpr (core_type::use_std_allocator::value) {
            if (_core.is_external()) [[likely]] {
                std::free(reinterpret_cast<void*>(_core.external.get_buffer_ptr()));
            }
        } else {
            if (_core.is_external()) [[likely]] {
                // the size is not used, so just set it to 0
                _core.pmr_allocator.deallocate(_core.external.get_buffer_ptr(), 0);
            }
        }
    }

    constexpr auto swap(tiny_string_buffer& other) noexcept -> void { _core.swap(other._core); }

    constexpr auto operator=(const tiny_string_buffer& other) noexcept = delete;
    constexpr auto operator=(tiny_string_buffer&& other) noexcept = delete;

    // Fast path for inline assignment without decoding capacity, data and size separately.
    // memmove preserves self-overlapping assignment.
    bool assign_inline(const Char* source, size_type count) noexcept {
        if (count > core_type::internal_buffer_size() || _core.get_core_type() != 0) {
            return false;
        }
        if (count != 0) {
            std::memmove(_core.internal.data, source, count);
        }
        #pragma GCC diagnostic push
        #pragma GCC diagnostic ignored "-Wconversion"
        _core.internal.internal_size = safe::narrow_or_trap<uint8_t>(count & 0x3FU);
        #pragma GCC diagnostic pop
        if constexpr (NullTerminated) {
            _core.internal.data[count] = '\0';
        }
        return true;
    }

    [[nodiscard]] constexpr auto get_buffer() noexcept -> Char* { return _core.begin_ptr(); }

    [[nodiscard]] constexpr auto get_buffer() const noexcept -> const Char* { return _core.begin_ptr(); }

    [[nodiscard]] constexpr auto end() noexcept -> Char* { return _core.end_ptr(); }

    [[nodiscard]] constexpr auto end() const noexcept -> const Char* { return _core.end_ptr(); }

    [[nodiscard]] constexpr auto size() const noexcept -> size_type { return _core.size(); }

    [[nodiscard]] constexpr auto capacity() const noexcept -> size_type { return _core.capacity(); }

    [[nodiscard]] constexpr auto get_allocator() const -> Allocator {
        if constexpr (core_type::use_std_allocator::value) {
            return Allocator();
        } else {
            return _core.pmr_allocator;
        }
    }

    [[gnu::always_inline]] constexpr void init_from_bytes(const Char* s, size_t count) {
        initial_allocate(count);
        if (count > 0) [[likely]] {
            std::memcpy(get_buffer(), s, count);
        }
    }

    [[gnu::always_inline]] constexpr void init_fill(size_t count, Char ch) {
        initial_allocate(count);
        if (count > 0) [[likely]] {
            std::memset(get_buffer(), ch, count);
        }
    }

    [[gnu::always_inline]] constexpr void init_copy_from(const tiny_string_buffer& other) {
        if (!other._core.is_external()) {
            _core.body = other._core.body;
            return;
        }
        const auto sv = other._core.get_string_view();
        initial_allocate(sv.size());
        if (!sv.empty()) [[likely]] {
            std::memcpy(get_buffer(), sv.data(), sv.size());
        }
    }

    [[nodiscard, gnu::always_inline]] auto equals(const tiny_string_buffer& rhs) const noexcept -> bool {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
        if constexpr (sizeof(Char) == 1 && std::is_same_v<Traits, std::char_traits<Char>>) {
            if ((_core.internal.flag | rhs._core.internal.flag) == 0) {
                const uint32_t sz = _core.internal.internal_size;
                if (sz != rhs._core.internal.internal_size) {
                    return false;
                }
                if (sz == 0) {
                    return true;
                }
                const uint64_t mask = detail::kLowByteMask[sz & 7U];
                return ((_core.body ^ rhs._core.body) & mask) == 0;
            }
        }
#endif
        return get_string_view() == rhs.get_string_view();
    }

    [[nodiscard, gnu::always_inline]] auto equals(const Char* rhs_data, size_t rhs_size) const noexcept -> bool {
        return get_string_view() == std::basic_string_view<Char, Traits>(rhs_data, rhs_size);
    }

    [[nodiscard, gnu::always_inline]] auto compare(const tiny_string_buffer& rhs) const noexcept -> int {
        return get_string_view().compare(rhs.get_string_view());
    }

    [[nodiscard, gnu::always_inline]] constexpr inline auto get_string_view() const noexcept
      -> std::basic_string_view<Char, Traits> {
        const auto sv = _core.get_string_view();
        return {sv.data(), sv.size()};
    }

};  // class tiny_string_buffer

}  // namespace small
