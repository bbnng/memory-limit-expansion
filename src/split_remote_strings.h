// Translates raw server-process string_t pointers received in networked RecvProps (DT_Func_Dust::m_iszSpriteName)
// into writable client-local strings. No engine or Windows calls here so offline unit tests can drive it.
//
// In single player, client and server share an address space so DT_Func_Dust's 32-bit int m_iszSpriteName
// (vampire.dll's string_t pointer) works directly. In split mode it points into the server process's memory:
// C_Func_Dust::OnDataChanged (client.dll+0xBA9C0) dereferences it and writes '\0' over ".vmt", crashing with
// 0xC0000005 or loading garbage materials. The string is read from the server process (page-boundary safe), and
// a writable copy is interned in a stable deque so pointers never move; remote_addr -> local char * is cached per
// level and server generation.
#pragma once
#include <cstdint>
#include <cstring>
#include <deque>
#include <string>
#include <unordered_map>

namespace memx {

// Page-safe read of a NUL-terminated C string from another process (or test reader).
// `read_chunk(addr, dst, len)` returns bytes actually read (0 on failure).
// Returns true iff a NUL terminator was found within out_size bytes.
template <class ReadChunk>
inline bool read_remote_cstring(uintptr_t addr, char *out, size_t out_size, ReadChunk read_chunk) {
    if (!out || out_size == 0) return false;
    out[0] = '\0';
    if (addr < 0x10000u) return false;
    size_t total = 0;
    while (total < out_size) {
        uintptr_t cur = addr + total;
        if (cur < addr) {
            out[0] = '\0';
            return false;
        }
        size_t page_rem = 0x1000u - (size_t)(cur & 0xFFFu);
        size_t want = out_size - total;
        if (want > page_rem) want = page_rem;
        size_t got = read_chunk(cur, out + total, want);
        if (got == 0) {
            out[0] = '\0';
            return false;
        }
        if (got > want) got = want;
        if (memchr(out + total, '\0', got) != nullptr) return true;
        total += got;
        if (got < want) {
            out[0] = '\0';
            return false;
        }
    }
    out[0] = '\0';
    return false;
}

struct RemoteStringTable {
    static constexpr size_t kMaxStringBytes = 260;
    static constexpr size_t kMaxUnique = 512;
    static constexpr size_t kMaxAddrCache = 2048;

    struct Slot {
        char text[kMaxStringBytes];
    };

    long generation = 0;
    std::deque<Slot> slots;                                 // stable addresses for the process lifetime
    std::unordered_map<std::string, char *> by_text;        // raw server string -> writable local slot
    std::unordered_map<uintptr_t, char *> by_remote_addr;   // cleared on level change / server restart

    void clear_addr_cache() { by_remote_addr.clear(); }

    char *intern(const char *s) {
        if (!s || !*s) return nullptr;
        size_t len = strnlen(s, kMaxStringBytes);
        if (len == 0 || len >= kMaxStringBytes) return nullptr;
        std::string key(s, len);
        auto it = by_text.find(key);
        if (it != by_text.end()) return it->second;
        if (slots.size() >= kMaxUnique) return nullptr;
        slots.emplace_back();
        char *dst = slots.back().text;
        memcpy(dst, s, len + 1);
        by_text.emplace(std::move(key), dst);
        return dst;
    }

    template <class ReadChunk>
    char *resolve(long gen, uintptr_t remote_addr, ReadChunk read_chunk, bool *was_cached = nullptr, bool *read_ok = nullptr) {
        if (was_cached) *was_cached = false;
        if (read_ok) *read_ok = false;
        if (remote_addr < 0x10000u) return nullptr;
        if (gen != generation) {
            generation = gen;
            by_remote_addr.clear();
        }
        auto it = by_remote_addr.find(remote_addr);
        if (it != by_remote_addr.end()) {
            if (was_cached) *was_cached = true;
            if (read_ok) *read_ok = true;
            return it->second;
        }
        char buf[kMaxStringBytes];
        if (!read_remote_cstring(remote_addr, buf, sizeof(buf), read_chunk)) return nullptr;
        if (read_ok) *read_ok = true;
        char *local = intern(buf);
        if (by_remote_addr.size() < kMaxAddrCache) by_remote_addr.emplace(remote_addr, local);
        return local;
    }
};

} // namespace memx
