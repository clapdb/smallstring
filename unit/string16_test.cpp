#include <algorithm>
#include <cstddef>
#include <cstring>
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
        s.append(100, 'x');
        CHECK(s.size() == 105);
        CHECK(s.c_str()[105] == '\0');
        s.resize(10);
        s.shrink_to_fit();
        CHECK(s.capacity() == 14);
        CHECK(s == "helloxxxxx");
        CHECK(s.c_str()[10] == '\0');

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
    }
}
