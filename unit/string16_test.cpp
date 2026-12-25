#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <memory_resource>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <vector>

#include "doctest/doctest/doctest.h"
#include "include/smallstring.hpp"
#include "include/smallstring_fmt.hpp"
#include "include/umbra_string.hpp"

namespace {

auto build_exhaustive_corpus() -> std::vector<std::string> {
    std::vector<std::string> corpus;
    corpus.emplace_back("");
    corpus.emplace_back("\0", 1);
    corpus.emplace_back("\0\0", 2);
    corpus.emplace_back("\0a", 2);
    corpus.emplace_back("a");
    corpus.emplace_back("a\0", 2);
    corpus.emplace_back("a\0\0", 3);
    corpus.emplace_back("a\x01", 2);
    corpus.emplace_back("ab");
    corpus.emplace_back("ab\0", 3);
    corpus.emplace_back("ab\0\0", 4);
    corpus.emplace_back("ab\0c", 4);
    corpus.emplace_back("ab\x01", 3);
    corpus.emplace_back("abcd");
    corpus.emplace_back("abcd\0", 5);
    corpus.emplace_back("abcd\0\0\0\0", 8);
    corpus.emplace_back("abcdefgh");
    corpus.emplace_back("abcdefghijk");                // 11B
    corpus.emplace_back("abcdefghijkl");               // 12B
    corpus.emplace_back("abcdefghijkl\0", 13);         // 13B with trailing NUL
    corpus.emplace_back("abcdefghijklm");              // 13B
    corpus.emplace_back("abcdefghijklmn");             // 14B
    corpus.emplace_back("abcdefghijklmno");            // 15B
    corpus.emplace_back("abcdefghijklmnop");           // 16B
    corpus.emplace_back("abcdefghijklmnoq");           // 16B diff at tail
    corpus.emplace_back("bbcdefghijklmnop");           // 16B diff at byte 0
    corpus.emplace_back("abxdefghijklmnop");           // 16B diff at byte 2
    corpus.emplace_back("abcxefghijklmnop");           // 16B diff at byte 3
    corpus.emplace_back("abcdxfghijklmnop");           // 16B diff at byte 4
    corpus.emplace_back("http://example.com/a");       // shared URL prefix
    corpus.emplace_back("http://example.com/b");       // shared URL prefix
    corpus.emplace_back("http://example.com/a/12345"); // shared URL prefix, longer
    corpus.emplace_back(std::string("\xff\xfe\xfd\xfc", 4));
    corpus.emplace_back(std::string("\xff\xfe\xfd\xfc\x00\x01\x02\x03\x04\x05\x06\x07\x08", 13));
    corpus.emplace_back(300, 'm');
    corpus.emplace_back(std::string(299, 'm') + "n");
    return corpus;
}

template <typename S>
void verify_exhaustive_ordering_and_equality() {
    const auto corpus = build_exhaustive_corpus();
    std::vector<S> wrapped;
    wrapped.reserve(corpus.size());
    for (const auto& s : corpus) {
        wrapped.emplace_back(s.data(), s.size());
    }

    for (size_t i = 0; i < corpus.size(); ++i) {
        CHECK(wrapped[i].size() == corpus[i].size());
        CHECK(wrapped[i].view() == std::string_view(corpus[i]));
        CHECK(wrapped[i] == std::string_view(corpus[i]));
        CHECK(wrapped[i] == corpus[i]);
        for (size_t j = 0; j < corpus.size(); ++j) {
            const bool eq = (corpus[i] == corpus[j]);
            const auto ord = (corpus[i] <=> corpus[j]);
            CHECK((wrapped[i] == wrapped[j]) == eq);
            CHECK((wrapped[i] != wrapped[j]) == !eq);
            CHECK((wrapped[i] <=> wrapped[j]) == ord);
            CHECK((wrapped[i] < wrapped[j]) == (corpus[i] < corpus[j]));
            CHECK((wrapped[i] <= wrapped[j]) == (corpus[i] <= corpus[j]));
            CHECK((wrapped[i] > wrapped[j]) == (corpus[i] > corpus[j]));
            CHECK((wrapped[i] >= wrapped[j]) == (corpus[i] >= corpus[j]));
            CHECK((wrapped[i] == std::string_view(corpus[j])) == eq);
            CHECK((wrapped[i] <=> std::string_view(corpus[j])) == ord);
        }
    }
}

}  // namespace

TEST_CASE("small_string (16B) / tiny_string (8B) exhaustive semantics") {
    static_assert(sizeof(small::small_string) == 16);
    static_assert(sizeof(small::small_byte_string) == 16);
    static_assert(sizeof(small::tiny_string) == 8);
    static_assert(sizeof(small::tiny_byte_string) == 8);
    static_assert(sizeof(small::pmr::small_string) == 24);
    static_assert(sizeof(small::pmr::small_byte_string) == 24);
    static_assert(sizeof(small::pmr::tiny_string) == 16);
    static_assert(sizeof(small::pmr::tiny_byte_string) == 16);

    SUBCASE("exhaustive ordering and equality including embedded NULs") {
        verify_exhaustive_ordering_and_equality<small::small_string>();
        verify_exhaustive_ordering_and_equality<small::small_byte_string>();
        verify_exhaustive_ordering_and_equality<small::tiny_string>();
        verify_exhaustive_ordering_and_equality<small::tiny_byte_string>();
    }

    SUBCASE("16B SSO boundaries, stale tail bytes, shrink_to_fit, self-aliasing, NUL termination") {
        for (size_t len : {size_t{0}, size_t{1}, size_t{4}, size_t{7}, size_t{8}, size_t{14}, size_t{15}, size_t{16},
                           size_t{64}, size_t{300}, size_t{20000}}) {
            std::string ref(len, 'a');
            for (size_t k = 0; k < len; ++k) ref[k] = static_cast<char>('a' + (k % 26));

            small::small_string s(ref);
            CHECK(s.size() == len);
            CHECK(s.c_str()[len] == '\0');
            CHECK(s == ref);
            if (len <= 14) CHECK(s.capacity() == 14);
            else CHECK(s.capacity() >= len);

            small::small_byte_string b(ref);
            CHECK(b.size() == len);
            CHECK(b == ref);
            if (len <= 15) CHECK(b.capacity() == 15);
            else CHECK(b.capacity() >= len);
        }

        // Stale tail bytes after shrink inside SSO
        for (size_t len = 0; len <= 15; ++len) {
            small::small_byte_string shrunk("0123456789abcde");
            shrunk.resize(len);
            small::small_byte_string fresh("0123456789abcde", len);
            CHECK(shrunk == fresh);
            CHECK(fresh == shrunk);
            CHECK((shrunk <=> fresh) == std::strong_ordering::equal);
        }

        // Grow -> shrink_to_fit back into inline SSO
        small::small_string s("hello");
        CHECK(s.is_inline());
        CHECK(!s.is_external());
        s.append(100, 'x');
        CHECK(!s.is_inline());
        CHECK(s.is_external());
        CHECK(s.size() == 105);
        CHECK(s.c_str()[105] == '\0');
        s.resize(10);
        s.shrink_to_fit();
        CHECK(s.is_inline());
        CHECK(s.capacity() == 14);
        CHECK(s == "helloxxxxx");
        CHECK(s.c_str()[10] == '\0');

        // Unsigned-byte UTF-8 iterator construction must preserve high-bit bytes without trapping
        const unsigned char utf8_bytes[] = {0xC3U, 0xA9U, 0xF0U, 0x9FU, 0x98U, 0x80U};
        small::small_string utf8_s(utf8_bytes, utf8_bytes + sizeof(utf8_bytes));
        CHECK(utf8_s.size() == sizeof(utf8_bytes));
        CHECK(std::memcmp(utf8_s.data(), utf8_bytes, sizeof(utf8_bytes)) == 0);
        small::tiny_string utf8_t(utf8_bytes, utf8_bytes + sizeof(utf8_bytes));
        CHECK(utf8_t.size() == sizeof(utf8_bytes));
        CHECK(std::memcmp(utf8_t.data(), utf8_bytes, sizeof(utf8_bytes)) == 0);

        // Self-aliased append across reallocation
        small::small_byte_string self("abcdefghij");  // 10B inline
        self.append(self.data(), self.size());         // 20B external!
        CHECK(self == "abcdefghijabcdefghij");

        // create_uninitialized_string
        auto uninit = small::small_byte_string::create_uninitialized_string(20);
        std::memcpy(uninit.data(), "0123456789abcdefghij", 20);
        CHECK(uninit == "0123456789abcdefghij");

        // Move, copy, hash, fmt
        small::small_string cpy(s);
        CHECK(cpy == s);
        small::small_string mv(std::move(cpy));
        CHECK(mv == s);
        CHECK(cpy.empty());
        CHECK(fmt::format("{:>12}", mv) == "  helloxxxxx");

        std::unordered_map<small::small_byte_string, int> mp;
        mp[small::small_byte_string("alpha")] = 1;
        mp[small::small_byte_string("beta_long_key_exceeds_inline")] = 2;
        CHECK(mp[small::small_byte_string("alpha")] == 1);
        CHECK(mp[small::small_byte_string("beta_long_key_exceeds_inline")] == 2);
    }
}

TEST_CASE("umbra_string / umbra_byte_string (16B Arena-backed German String) exhaustive semantics") {
    static_assert(sizeof(small::umbra_string) == 16);
    static_assert(sizeof(small::umbra_byte_string) == 16);
    static_assert(std::is_trivially_copyable_v<small::umbra_string>);
    static_assert(std::is_trivially_copyable_v<small::umbra_byte_string>);
    static_assert(std::is_trivially_destructible_v<small::umbra_string>);
    static_assert(std::is_trivially_destructible_v<small::umbra_byte_string>);

    SUBCASE("exhaustive ordering and equality including embedded NULs (Arena-backed)") {
        const auto corpus = build_exhaustive_corpus();
        std::pmr::monotonic_buffer_resource arena(64 * 1024);

        std::vector<small::umbra_string> nstrs;
        std::vector<small::umbra_byte_string> bstrs;
        std::vector<small::umbra_byte_string> views;
        nstrs.reserve(corpus.size());
        bstrs.reserve(corpus.size());
        views.reserve(corpus.size());
        for (const auto& s : corpus) {
            nstrs.emplace_back(s.data(), s.size(), &arena);
            bstrs.emplace_back(s.data(), s.size(), &arena);
            views.push_back(small::umbra_byte_string::from_view(s));
        }

        for (size_t i = 0; i < corpus.size(); ++i) {
            CHECK(nstrs[i].size() == corpus[i].size());
            CHECK(nstrs[i].c_str()[corpus[i].size()] == '\0');
            CHECK(nstrs[i].view() == std::string_view(corpus[i]));
            CHECK(bstrs[i].view() == std::string_view(corpus[i]));
            CHECK(views[i].view() == std::string_view(corpus[i]));
            for (size_t j = 0; j < corpus.size(); ++j) {
                const bool eq = (corpus[i] == corpus[j]);
                const auto ord = (corpus[i] <=> corpus[j]);
                CHECK((nstrs[i] == nstrs[j]) == eq);
                CHECK((nstrs[i] <=> nstrs[j]) == ord);
                CHECK((bstrs[i] == bstrs[j]) == eq);
                CHECK((bstrs[i] <=> bstrs[j]) == ord);
                CHECK((views[i] == views[j]) == eq);
                CHECK((views[i] <=> views[j]) == ord);
                CHECK((bstrs[i] == std::string_view(corpus[j])) == eq);
                CHECK((bstrs[i] <=> std::string_view(corpus[j])) == ord);
            }
        }
    }

    SUBCASE("inline zero-allocation, zero-header Arena allocation, from_view, concat, create_and_overwrite, fmt") {
        struct CountingResource : std::pmr::memory_resource
        {
            size_t allocs = 0;
            size_t total_bytes = 0;
            std::pmr::monotonic_buffer_resource backing{64 * 1024};
            auto do_allocate(size_t bytes, size_t align) -> void* override {
                ++allocs;
                total_bytes += bytes;
                return backing.allocate(bytes, align);
            }
            void do_deallocate(void*, size_t, size_t) override {}
            auto do_is_equal(const std::pmr::memory_resource& o) const noexcept -> bool override { return this == &o; }
        };

        CountingResource arena;

        // Inline strings allocate 0 bytes from Arena!
        for (size_t len = 0; len <= 12; ++len) {
            std::string ref(len, 'a');
            small::umbra_byte_string b(ref, &arena);
            CHECK(b.is_inline());
            CHECK(b == ref);
        }
        CHECK(arena.allocs == 0);
        CHECK(arena.total_bytes == 0);

        for (size_t len = 0; len <= 11; ++len) {
            std::string ref(len, 'b');
            small::umbra_string s(ref, &arena);
            CHECK(s.is_inline());
            CHECK(s.c_str()[len] == '\0');
            CHECK(s == ref);
        }
        CHECK(arena.allocs == 0);
        CHECK(arena.total_bytes == 0);

        // External string allocates exact payload size (ZERO 8B heap header!)
        small::umbra_byte_string ext("abcdefghijklmnop", &arena);  // 16B
        CHECK(ext.is_external());
        CHECK(arena.allocs == 1);
        CHECK(arena.total_bytes == 16);

        // Copy is O(1) 16B register move with ZERO Arena allocations!
        small::umbra_byte_string cpy = ext;
        CHECK(cpy == ext);
        CHECK(cpy.data() == ext.data());
        CHECK(arena.allocs == 1);

        // Polymorphic allocator constructor (matches ClapDB Arena::Construct)
        std::pmr::polymorphic_allocator<small::umbra_byte_string> pmr_alloc(&arena);
        small::umbra_byte_string via_pmr("https://clapdb.com/docs", pmr_alloc);
        CHECK(via_pmr == "https://clapdb.com/docs");
        CHECK(arena.allocs == 2);

        // from_literal & from_cstr & substr_view
        auto lit = small::umbra_byte_string::from_literal("0123456789abcdef");
        CHECK(lit == "0123456789abcdef");
        CHECK(lit.substr_view(2, 6) == "234567");
        CHECK(lit.substr_view(2, 6).is_inline());
        auto cstr = small::umbra_string::from_cstr("hello_umbra_cstr_12345");
        CHECK(cstr == "hello_umbra_cstr_12345");
        CHECK(cstr.c_str()[22] == '\0');

        // create_and_overwrite & concat
        auto built = small::umbra_string::create_and_overwrite(20, &arena, [](char* dst, size_t n) {
            std::memcpy(dst, "hello_umbra_world_20", n);
            return n;
        });
        CHECK(built == "hello_umbra_world_20");
        CHECK(built.c_str()[20] == '\0');

        auto joined = small::umbra_byte_string::concat("hello_", "arena_umbra_world", &arena);
        CHECK(joined == "hello_arena_umbra_world");
        CHECK(fmt::format("[{:>8}]", small::umbra_string("umbra", &arena)) == "[   umbra]");

        // copy_to_arena detaches a borrowed view into target Arena
        std::pmr::monotonic_buffer_resource arena2(4096);
        small::umbra_byte_string detached;
        {
            std::string tmp = "ephemeral_long_source_string_for_copy_to_arena";
            auto borrowed = small::umbra_byte_string::from_view(tmp);
            detached = borrowed.copy_to_arena(&arena2);
        }
        CHECK(detached == "ephemeral_long_source_string_for_copy_to_arena");

        // Hash map with transparent lookup (uses Umbra 64-bit (size, prefix) fast-path ==)
        std::unordered_map<small::umbra_byte_string, int, small::transparent_string_hash,
                           small::transparent_string_equal>
          mp;
        mp[small::umbra_byte_string("short_key", &arena)] = 10;
        mp[small::umbra_byte_string("very_long_umbra_key_12345", &arena)] = 20;
        CHECK(mp.find(std::string_view("short_key"))->second == 10);
        CHECK(mp.find(std::string_view("very_long_umbra_key_12345"))->second == 20);
        CHECK(mp.find(std::string_view("miss_long_umbra_key_12345")) == mp.end());

        // Duck-typed Arena& support (ClapDB Arena pattern), prefix accessors, prefix-accelerated starts_with, builder
        struct MockClapArena
        {
            std::pmr::monotonic_buffer_resource mr{64 * 1024};
            auto get_memory_resource() noexcept -> std::pmr::memory_resource* { return &mr; }
        } clap_arena;

        small::umbra_byte_string url("https://clapdb.com/clickbench", clap_arena);
        CHECK(url.prefix_view() == "http");
        CHECK(url.prefix_be() == 0x68747470U);  // 'h','t','t','p'
        CHECK(url.starts_with(""));
        CHECK(url.starts_with("h"));
        CHECK(url.starts_with('h'));
        CHECK(!url.starts_with('x'));
        CHECK(url.starts_with("ht"));
        CHECK(url.starts_with("http"));
        CHECK(url.starts_with("https://clapdb.com"));
        CHECK(!url.starts_with("http://clapdb.com"));
        CHECK(!url.starts_with("ftp://"));
        CHECK(url.compare(std::string_view("http")) > 0);
        CHECK(url.compare(std::string_view("https://clapdb.com/clickbench")) == 0);
        CHECK(url.compare(std::string_view("https://clapdb.com/clickbenci")) < 0);
        CHECK(url.compare(std::string_view("a")) > 0);
        CHECK(url.compare(std::string_view("z")) < 0);

        small::umbra_byte_string_builder bld(clap_arena);
        CHECK(bld.empty());
        bld.reserve(64);
        bld.append("SELECT ").append("count(*) ").append("FROM ").append(1, 'h').push_back('i');
        bld.append("ts", 2);
        CHECK(bld.size() == 25);
        auto sql = bld.finish(clap_arena);
        CHECK(sql == "SELECT count(*) FROM hits");
        CHECK(sql.substr(7, 8, clap_arena) == "count(*)");
        bld.clear();
        CHECK(bld.empty());

        // Cover remaining Umbra branches: create_and_overwrite inline & shrink-to-inline, copy_to_arena inline,
        // starts_with shorter-than-pattern, out_of_range, OOM bad_alloc, length_error, stream operator<<, accessors
        auto inl_built = small::umbra_byte_string::create_and_overwrite(8, clap_arena, [](char* dst, size_t) {
            std::memcpy(dst, "tiny!", 5);
            return size_t{5};
        });
        CHECK(inl_built == "tiny!");
        CHECK(inl_built.is_inline());
        CHECK(inl_built.copy_to_arena(clap_arena) == "tiny!");
        CHECK(!inl_built.starts_with("tiny!_longer_than_5"));

        auto shrunk_built = small::umbra_byte_string::create_and_overwrite(32, clap_arena, [](char* dst, size_t) {
            std::memcpy(dst, "shrunk", 6);
            return size_t{6};
        });
        CHECK(shrunk_built == "shrunk");
        CHECK(shrunk_built.is_inline());

        CHECK(url.front() == 'h');
        CHECK(url.back() == 'h');
        CHECK(url.at(0) == 'h');
        CHECK(url.ends_with("clickbench"));
        CHECK(url.find("clapdb") == 8);
        CHECK(url.prefix_u32() != 0);
        CHECK(url.header_u64() != 0);
        CHECK(url.tail_u64() != 0);
        CHECK_THROWS_AS((void)url.at(999), std::out_of_range);
        CHECK_THROWS_AS((void)url.substr(999, 1, clap_arena), std::out_of_range);
        CHECK_THROWS_AS((void)url.substr_view(999, 1), std::out_of_range);

        std::ostringstream oss;
        oss << url;
        CHECK(oss.str() == "https://clapdb.com/clickbench");

        small::umbra_byte_string sw_a("alpha", clap_arena);
        small::umbra_byte_string sw_b("beta_long_external_string", clap_arena);
        sw_a.swap(sw_b);
        CHECK(sw_a == "beta_long_external_string");
        CHECK(sw_b == "alpha");
        sw_a.clear();
        CHECK(sw_a.empty());

        struct FailingResource : std::pmr::memory_resource
        {
            auto do_allocate(size_t, size_t) -> void* override { throw std::bad_alloc(); }
            void do_deallocate(void*, size_t, size_t) override {}
            auto do_is_equal(const std::pmr::memory_resource& o) const noexcept -> bool override { return this == &o; }
        } fail_res;
        CHECK_THROWS_AS((void)small::umbra_byte_string("very_long_string_triggers_oom", &fail_res), std::bad_alloc);
        const size_t huge_len = static_cast<size_t>(small::umbra_byte_string::kMaxSize) + 1U;
        CHECK_THROWS_AS((void)small::umbra_byte_string::from_view("x", huge_len), std::length_error);
        CHECK_THROWS_AS((void)small::umbra_byte_string("x", huge_len, clap_arena), std::length_error);
        CHECK_THROWS_AS((void)small::small_byte_string::create_uninitialized_string(
                          static_cast<size_t>(small::small_byte_string().max_size()) + 1U),
                        std::length_error);

        // Short inline literal vs long external literal (exercises both from_literal constexpr branches)
        auto short_lit = small::umbra_string::from_literal("short_lit");
        CHECK(short_lit.is_inline());
        CHECK(short_lit == "short_lit");
        CHECK(short_lit.c_str()[9] == '\0');
    }
}

TEST_CASE("basic_umbra_string_builder aliased append across stack and heap growth") {
    std::pmr::monotonic_buffer_resource arena(64 * 1024);

    SUBCASE("intra-stack, stack-to-heap, and heap-to-heap self-append with default scratch resource") {
        small::umbra_byte_string_builder b;  // uses std::pmr::get_default_resource() (real heap dealloc)

        // Intra-stack (no reallocation): 10B -> 20B
        b.append("0123456789", 10);
        b.append(b.data(), b.size());
        CHECK(b.size() == 20);
        CHECK(std::string_view(b.data(), b.size()) == "01234567890123456789");

        // Grow to 40B still on 64B inline stack buffer, then spill stack -> heap (40B -> 80B)
        b.append(b.data(), b.size());
        CHECK(b.size() == 40);
        std::string expected(b.data(), b.size());

        b.append(b.data(), b.size());  // 40B -> 80B: spills from _inline to _ext
        expected += expected;
        CHECK(b.size() == 80);
        CHECK(std::string_view(b.data(), b.size()) == expected);

        // Heap -> heap reallocations: 80B -> 160B -> 320B
        b.append(b.data(), b.size());
        expected += expected;
        CHECK(b.size() == 160);
        CHECK(std::string_view(b.data(), b.size()) == expected);

        b.append(b.data(), b.size());
        expected += expected;
        CHECK(b.size() == 320);
        CHECK(std::string_view(b.data(), b.size()) == expected);

        auto finished = b.finish(&arena);
        CHECK(finished == expected);
    }

    SUBCASE("partial aliased slice across heap growth via pointer and string_view overloads") {
        small::umbra_string_builder b;
        std::string expected;
        for (int i = 0; i < 80; ++i) {
            expected.push_back(static_cast<char>('a' + (i % 26)));
        }
        b.append(expected);  // 80B external buffer (cap == 128)
        CHECK(b.size() == 80);

        // 80 + 50 = 130 > 128 triggers external reallocation while source points inside old buffer!
        b.append(b.data() + 10, 50);
        expected.append(expected.data() + 10, 50);
        CHECK(b.size() == 130);
        CHECK(std::string_view(b.data(), b.size()) == expected);

        // Also test string_view overload aliasing an interior slice across another reallocation (130 + 130 = 260 > 256)
        b.append(std::string_view(b.data() + 15, 115));
        expected.append(expected.data() + 15, 115);
        b.append(std::string_view(b.data() + 5, 60));  // 245 + 60 = 305 > 256 triggers realloc
        expected.append(expected.data() + 5, 60);
        CHECK(b.size() == expected.size());
        CHECK(std::string_view(b.data(), b.size()) == expected);

        auto finished = b.finish(&arena);
        CHECK(finished == expected);
        CHECK(finished.c_str()[finished.size()] == '\0');
    }
}

TEST_CASE("transparent_string_equal and transparent_string_less retain content comparison for C-strings") {
    std::pmr::monotonic_buffer_resource arena(16 * 1024);

    // Distinct stack buffers holding equal content (guaranteed distinct addresses)
    char buf1[] = "key";
    char buf2[] = "key";
    const char* p1 = buf1;
    const char* p2 = buf2;
    CHECK(p1 != p2);

    small::transparent_string_equal eq{};
    small::transparent_string_less lt{};

    CHECK(eq(p1, p2));
    CHECK(eq(buf1, buf2));
    CHECK(eq(p1, buf2));
    CHECK(eq(buf1, p2));
    CHECK(!lt(p1, p2));
    CHECK(!lt(p2, p1));

    // Arrange addresses opposite to lexicographical order: lo_bbb < hi_aaa as pointers,
    // but "aaa" < "bbb" lexicographically!
    char storage[16]{};
    std::memcpy(storage, "bbb", 4);
    std::memcpy(storage + 8, "aaa", 4);
    const char* lo_bbb = storage;
    const char* hi_aaa = storage + 8;
    CHECK(lo_bbb < hi_aaa);
    CHECK(lt(hi_aaa, lo_bbb));
    CHECK(!lt(lo_bbb, hi_aaa));
    CHECK(!eq(hi_aaa, lo_bbb));

    // User-defined type convertible only to const char* (no operator== or operator<)
    struct CStrWrapper
    {
        const char* ptr;
        operator const char*() const noexcept { return ptr; }
    };
    CStrWrapper w1{p1};
    CStrWrapper w2{p2};
    CStrWrapper w_aaa{hi_aaa};
    CStrWrapper w_bbb{lo_bbb};
    CHECK(eq(w1, w2));
    CHECK(eq(w1, p2));
    CHECK(lt(w_aaa, w_bbb));
    CHECK(!lt(w_bbb, w_aaa));

    // unordered_map<const char*, ..., transparent_string_hash, transparent_string_equal>
    std::unordered_map<const char*, int, small::transparent_string_hash, small::transparent_string_equal> umap;
    umap.emplace(p1, 42);
    CHECK(umap.find(p2) != umap.end());
    CHECK(umap.find(p2)->second == 42);
    CHECK(umap.find(buf2) != umap.end());
    CHECK(umap.find(std::string_view("key")) != umap.end());
    CHECK(umap.find(std::string("key")) != umap.end());
    CHECK(umap.find(small::small_string("key")) != umap.end());
    CHECK(umap.find(small::tiny_string("key")) != umap.end());
    CHECK(umap.find(small::umbra_byte_string("key", &arena)) != umap.end());
    CHECK(umap.find("missing") == umap.end());

    // map<const char*, ..., transparent_string_less>
    std::map<const char*, int, small::transparent_string_less> omap;
    omap.emplace(lo_bbb, 2);
    omap.emplace(hi_aaa, 1);
    REQUIRE(omap.size() == 2);
    auto it = omap.begin();
    CHECK(std::string_view(it->first) == "aaa");
    CHECK(it->second == 1);
    ++it;
    CHECK(std::string_view(it->first) == "bbb");
    CHECK(it->second == 2);

    char lookup_aaa[] = "aaa";
    CHECK(omap.find(static_cast<const char*>(lookup_aaa)) != omap.end());
    CHECK(omap.find(static_cast<const char*>(lookup_aaa))->second == 1);
    CHECK(omap.find(std::string_view("bbb"))->second == 2);
    CHECK(omap.find(small::small_string("aaa"))->second == 1);
    CHECK(omap.find(small::tiny_string("bbb"))->second == 2);
    CHECK(omap.find(small::umbra_byte_string("aaa", &arena))->second == 1);

    // Mixed string type comparisons
    small::small_string ss("hello_mixed_world");
    small::tiny_string ts("hello_mixed_world");
    small::umbra_byte_string us("hello_mixed_world", &arena);
    small::umbra_byte_string us_hi("zello_mixed_world", &arena);
    CHECK(eq(ss, ts));
    CHECK(eq(ss, us));
    CHECK(eq(ts, us));
    CHECK(eq(us, "hello_mixed_world"));
    CHECK(eq("hello_mixed_world", us));
    CHECK(lt(ss, us_hi));
    CHECK(lt(us, us_hi));
    CHECK(!lt(us_hi, us));
    CHECK(lt("aello_mixed_world", ss));
    CHECK(lt(ss, "zello_mixed_world"));
}

namespace {

struct ci_char_traits : public std::char_traits<char>
{
    static constexpr auto to_lower(char c) noexcept -> unsigned char {
        return (c >= 'A' && c <= 'Z') ? static_cast<unsigned char>(c - 'A' + 'a') : static_cast<unsigned char>(c);
    }

    static constexpr auto eq(char a, char b) noexcept -> bool { return to_lower(a) == to_lower(b); }
    static constexpr auto lt(char a, char b) noexcept -> bool { return to_lower(a) < to_lower(b); }

    static constexpr auto compare(const char* s1, const char* s2, size_t n) noexcept -> int {
        for (size_t i = 0; i < n; ++i) {
            const auto c1 = to_lower(s1[i]);
            const auto c2 = to_lower(s2[i]);
            if (c1 < c2) return -1;
            if (c1 > c2) return 1;
        }
        return 0;
    }

    static constexpr auto find(const char* s, size_t n, char a) noexcept -> const char* {
        const auto target = to_lower(a);
        for (size_t i = 0; i < n; ++i) {
            if (to_lower(s[i]) == target) return s + i;
        }
        return nullptr;
    }
};

template <typename CiStr>
void verify_custom_traits_semantics() {
    using ci_sv = std::basic_string_view<char, ci_char_traits>;
    using ci_std = std::basic_string<char, ci_char_traits>;

    // Short inline strings (<= 6B fits inline in both 8B tiny_string and 16B small_string)
    CiStr s_hello("Hello");
    CiStr s_lower("hello");
    CiStr s_upper("HELLO");
    CiStr s_less("abc");
    CiStr s_greater("ABD");

    CHECK(s_hello == s_lower);
    CHECK(s_hello == s_upper);
    CHECK(!(s_hello != s_lower));
    CHECK((s_hello <=> s_lower) == std::strong_ordering::equal);
    CHECK(s_hello.compare(s_lower) == 0);
    CHECK(s_hello.compare(0, 5, s_lower) == 0);
    CHECK(s_hello.compare("heLLo") == 0);
    CHECK(s_hello.compare(ci_sv("hElLo")) == 0);
    CHECK(s_hello == "heLLo");
    CHECK(s_hello == ci_sv("hElLo"));
    CHECK(s_hello == ci_std("HeLlO"));
    CHECK((s_hello <=> "heLLo") == std::strong_ordering::equal);
    CHECK((s_hello <=> ci_sv("hElLo")) == std::strong_ordering::equal);
    CHECK((s_hello <=> ci_std("HeLlO")) == std::strong_ordering::equal);
    CHECK(s_hello.view() == ci_sv("hElLo"));

    // Ordering: 'c' < 'D' under case-insensitive traits (whereas ASCII 'c' > 'D'!)
    CHECK(s_less < s_greater);
    CHECK(s_greater > s_less);
    CHECK(s_less.compare(s_greater) < 0);
    CHECK((s_less <=> s_greater) == std::strong_ordering::less);
    CHECK(s_less < "ABD");
    CHECK(s_less < ci_sv("ABD"));

    // starts_with, ends_with, contains, find, rfind
    CHECK(s_hello.starts_with("he"));
    CHECK(s_hello.starts_with(ci_sv("HE")));
    CHECK(s_hello.starts_with('h'));
    CHECK(s_hello.ends_with("LO"));
    CHECK(s_hello.ends_with(ci_sv("lo")));
    CHECK(s_hello.ends_with('O'));
    CHECK(s_hello.contains("ELL"));
    CHECK(s_hello.contains(ci_sv("eLl")));
    CHECK(s_hello.contains('L'));
    CHECK(s_hello.find("LL") == 2);
    CHECK(s_hello.find(ci_sv("lO")) == 3);
    CHECK(s_hello.find('L') == 2);
    CHECK(s_hello.rfind("L") == 3);

    // Long external strings (> 32B -> external storage in both small_string and tiny_string)
    CiStr long_a("This_Is_A_Long_External_String_For_Custom_Traits_0123456789");
    CiStr long_b("this_is_a_long_external_string_for_custom_traits_0123456789");
    CiStr long_c("THIS_IS_A_LONG_EXTERNAL_STRING_FOR_CUSTOM_TRAITS_0123456790");
    CiStr long_case_ord_a("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaac");
    CiStr long_case_ord_b("AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAD");

    CHECK(long_a == long_b);
    CHECK(!(long_a != long_b));
    CHECK(long_a.compare(long_b) == 0);
    CHECK(long_a.compare(0, long_a.size(), long_b) == 0);
    CHECK((long_a <=> long_b) == std::strong_ordering::equal);
    CHECK(long_a == "THIS_IS_A_LONG_EXTERNAL_STRING_FOR_CUSTOM_TRAITS_0123456789");
    CHECK(long_a == ci_sv("THIS_IS_A_LONG_EXTERNAL_STRING_FOR_CUSTOM_TRAITS_0123456789"));
    CHECK(long_a < long_c);
    CHECK(long_a.compare(long_c) < 0);
    CHECK(long_case_ord_a < long_case_ord_b);
    CHECK(long_case_ord_a.compare(long_case_ord_b) < 0);
    CHECK((long_case_ord_a <=> long_case_ord_b) == std::strong_ordering::less);
    CHECK(long_a.starts_with("this_is_a_long"));
    CHECK(long_a.ends_with("CUSTOM_TRAITS_0123456789"));
    CHECK(long_a.find("external_string") == 15);

    // Mixed inline vs external
    CHECK(s_hello < long_a);
    CHECK(s_hello != long_a);
    CHECK(s_hello.compare(long_a) < 0);

    // StringViewLike overloads (assign, append, find_first_of) with custom Traits string_view
    CiStr mut;
    mut.assign(ci_sv("HeL"));
    mut.append(ci_sv("lO"));
    CHECK(mut == s_hello);
    CHECK(mut.find_first_of(ci_sv("XYZL")) == 2);
}

}  // namespace

TEST_CASE("custom character traits honored across small_string (16B) and tiny_string (8B)") {
    using ci_small_string = small::basic_small_string<char, small::small_string_buffer, small::malloc_core,
                                                      ci_char_traits, std::allocator<char>, true>;
    using ci_small_byte_string = small::basic_small_string<char, small::small_string_buffer, small::malloc_core,
                                                           ci_char_traits, std::allocator<char>, false>;
    using ci_tiny_string = small::basic_small_string<char, small::tiny_string_buffer, small::tiny_malloc_core,
                                                     ci_char_traits, std::allocator<char>, true>;
    using ci_tiny_byte_string = small::basic_small_string<char, small::tiny_string_buffer, small::tiny_malloc_core,
                                                          ci_char_traits, std::allocator<char>, false>;

    verify_custom_traits_semantics<ci_small_string>();
    verify_custom_traits_semantics<ci_small_byte_string>();
    verify_custom_traits_semantics<ci_tiny_string>();
    verify_custom_traits_semantics<ci_tiny_byte_string>();

    // Also sanity-check basic_umbra_string with custom traits
    std::pmr::monotonic_buffer_resource arena(4096);
    using ci_umbra = small::basic_umbra_string<char, ci_char_traits, true>;
    ci_umbra u1("Hello", &arena);
    ci_umbra u2("hello", &arena);
    ci_umbra u3("This_Is_A_Long_External_Umbra_String_12345", &arena);
    ci_umbra u4("this_is_a_long_external_umbra_string_12345", &arena);
    CHECK(u1 == u2);
    CHECK(u1.compare(u2) == 0);
    CHECK(u3 == u4);
    CHECK(u3.compare(u4) == 0);
}

TEST_CASE("signed char ordering respects signed char_traits in basic_small_string and basic_umbra_string") {
    using signed_small_string = small::basic_small_string<signed char>;
    using signed_small_byte_string =
      small::basic_small_string<signed char, small::small_string_buffer, small::malloc_core,
                                std::char_traits<signed char>, std::allocator<signed char>, false>;
    using signed_sv = std::basic_string_view<signed char>;

    const signed char neg_one[] = {static_cast<signed char>(-1)};
    const signed char pos_one[] = {static_cast<signed char>(1)};
    const signed_sv sv_neg(neg_one, 1);
    const signed_sv sv_pos(pos_one, 1);
    REQUIRE(sv_neg < sv_pos);
    REQUIRE(sv_neg.compare(sv_pos) < 0);

    // Inline small_string<signed char> and after reserve(100) (external storage) must agree with string_view
    auto check_signed_small = [&](auto s_neg, auto s_pos) {
        CHECK(s_neg.compare(s_pos) < 0);
        CHECK(s_pos.compare(s_neg) > 0);
        CHECK(s_neg < s_pos);
        CHECK((s_neg <=> s_pos) == std::strong_ordering::less);
        CHECK((s_neg <=> sv_pos) == std::strong_ordering::less);
        CHECK(s_neg.view().compare(s_pos.view()) < 0);

        s_neg.reserve(100);
        CHECK(s_neg.compare(s_pos) < 0);
        CHECK(s_pos.compare(s_neg) > 0);
        CHECK(s_neg < s_pos);
        CHECK((s_neg <=> s_pos) == std::strong_ordering::less);

        s_pos.reserve(100);
        CHECK(s_neg.compare(s_pos) < 0);
        CHECK(s_pos.compare(s_neg) > 0);
        CHECK(s_neg < s_pos);
        CHECK((s_neg <=> s_pos) == std::strong_ordering::less);
    };

    check_signed_small(signed_small_string(neg_one, 1), signed_small_string(pos_one, 1));
    check_signed_small(signed_small_byte_string(neg_one, 1), signed_small_byte_string(pos_one, 1));

    // basic_umbra_string<signed char>: inline, external differing in prefix, and external differing in tail
    std::pmr::monotonic_buffer_resource arena(4096);
    using signed_umbra = small::basic_umbra_string<signed char, std::char_traits<signed char>, false>;

    signed_umbra u_inl_neg(neg_one, 1, &arena);
    signed_umbra u_inl_pos(pos_one, 1, &arena);
    CHECK(u_inl_neg.is_inline());
    CHECK(u_inl_pos.is_inline());
    CHECK(u_inl_neg.compare(u_inl_pos) < 0);
    CHECK(u_inl_pos.compare(u_inl_neg) > 0);
    CHECK(u_inl_neg < u_inl_pos);
    CHECK((u_inl_neg <=> u_inl_pos) == std::strong_ordering::less);
    CHECK(u_inl_neg.compare(sv_pos) < 0);
    CHECK((u_inl_neg <=> sv_pos) == std::strong_ordering::less);

    // External (> 12B) differing in prefix byte 0: -1 vs +1
    signed char ext_prefix_neg[16]{};
    signed char ext_prefix_pos[16]{};
    ext_prefix_neg[0] = static_cast<signed char>(-1);
    ext_prefix_pos[0] = static_cast<signed char>(1);
    signed_umbra u_ext_neg(ext_prefix_neg, 16, &arena);
    signed_umbra u_ext_pos(ext_prefix_pos, 16, &arena);
    CHECK(u_ext_neg.is_external());
    CHECK(u_ext_pos.is_external());
    CHECK(u_ext_neg.compare(u_ext_pos) < 0);
    CHECK(u_ext_neg < u_ext_pos);
    CHECK((u_ext_neg <=> u_ext_pos) == std::strong_ordering::less);
    CHECK(u_ext_neg.compare(signed_sv(ext_prefix_pos, 16)) < 0);
    CHECK((u_ext_neg <=> signed_sv(ext_prefix_pos, 16)) == std::strong_ordering::less);

    // External (> 12B) with equal 4B prefix and -1 vs +1 in tail
    signed char ext_tail_neg[16]{1, 2, 3, 4, 5, static_cast<signed char>(-1)};
    signed char ext_tail_pos[16]{1, 2, 3, 4, 5, static_cast<signed char>(1)};
    signed_umbra u_tail_neg(ext_tail_neg, 16, &arena);
    signed_umbra u_tail_pos(ext_tail_pos, 16, &arena);
    CHECK(u_tail_neg.compare(u_tail_pos) < 0);
    CHECK(u_tail_neg < u_tail_pos);
    CHECK((u_tail_neg <=> u_tail_pos) == std::strong_ordering::less);
    CHECK(u_tail_neg.compare(signed_sv(ext_tail_pos, 16)) < 0);
    CHECK((u_tail_neg <=> signed_sv(ext_tail_pos, 16)) == std::strong_ordering::less);
}

TEST_CASE("basic_umbra_string_builder rejects size overflow and oversized reserve") {
    auto verify_builder_overflow = [](auto& b) {
        using string_type = typename std::remove_reference_t<decltype(b)>::string_type;
        constexpr size_t kMaxSize = static_cast<size_t>(string_type::kMaxSize);
        constexpr size_t kSizeMax = std::numeric_limits<size_t>::max();

        b.push_back('a');
        CHECK_THROWS_AS((void)b.append(kSizeMax, 'x'), std::length_error);
        CHECK_THROWS_AS((void)b.append(kMaxSize, 'x'), std::length_error);
        CHECK_THROWS_AS((void)b.append("x", kSizeMax), std::length_error);
        CHECK_THROWS_AS(b.reserve(kMaxSize + 1U), std::length_error);
        CHECK_THROWS_AS(b.reserve(kSizeMax), std::length_error);

        // Builder remains intact with original content after rejected oversized operations
        CHECK(b.size() == 1);
        CHECK(std::string_view(b.data(), b.size()) == "a");
    };

    small::umbra_byte_string_builder byte_bld;
    verify_builder_overflow(byte_bld);

    small::umbra_string_builder nul_bld;
    verify_builder_overflow(nul_bld);
}

TEST_CASE("safecpp arithmetic overflow regressions in small_string, tiny_string, and umbra_string") {
    constexpr size_t kSizeMax = std::numeric_limits<size_t>::max();
    std::pmr::monotonic_buffer_resource arena(4096);

    // 1. basic_umbra_string::concat rejects lhs.size() + rhs.size() wraparound / > kMaxSize
    {
        const std::string_view huge_lhs("x", kSizeMax);
        const std::string_view small_rhs("abcdefghij");
        CHECK_THROWS_AS((void)small::umbra_byte_string::concat(huge_lhs, small_rhs, &arena), std::length_error);
        CHECK_THROWS_AS((void)small::umbra_string::concat(huge_lhs, small_rhs, &arena), std::length_error);
    }

    // 2. basic_small_string::append(string_view, pos, count) rejects pos > size and handles pos + count wraparound
    auto verify_string_overflow = [&]<typename S>() {
        S s("hello");
        std::string_view sv("world");
        // pos=2, count=SIZE_MAX-1 wraps pos+count to 0 if added naively; must clamp to remaining ("rld")
        s.append(sv, 2, kSizeMax - 1U);
        CHECK(s == "hellorld");
        CHECK_THROWS_AS((void)s.append(sv, 6, 1), std::out_of_range);

        // copy(dest, count, pos) with pos + count wraparound must clamp to remaining bytes
        char buf[16]{};
        const size_t copied = s.copy(buf, kSizeMax - 1U, 3);
        CHECK(copied == 5);
        CHECK(std::string_view(buf, copied) == "lorld");

        // replace with count2 overflowing old_size - count + count2 must throw length_error
        CHECK_THROWS_AS((void)s.replace(1, 2, kSizeMax, 'z'), std::length_error);
        CHECK_THROWS_AS((void)s.replace(1, 2, "z", kSizeMax), std::length_error);
        CHECK(s == "hellorld");
    };

    verify_string_overflow.template operator()<small::small_string>();
    verify_string_overflow.template operator()<small::small_byte_string>();
    verify_string_overflow.template operator()<small::tiny_string>();
    verify_string_overflow.template operator()<small::tiny_byte_string>();
}
