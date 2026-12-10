// realm-js fork PATCH 0004 (O-001) — sync-path instrumentation + fault injection
//
// Lightweight always-compiled counters at the storage-sync choke points
// (File::sync / File::barrier / util::msync / EncryptedFileMapping::do_sync).
// Cost when unused: a few relaxed atomic increments per sync operation -
// negligible relative to the syscall itself. Output and fault injection are
// opt-in via environment variables:
//   REALM_SYNC_STATS=1     print counters at process exit (atexit)
//   REALM_FAIL_SYNC_AT=N   the Nth durable-sync operation (1-based, across
//                          File::sync + util::msync durable calls) fails once
//                          with EIO as if the device returned it - validates
//                          commit-failure recovery (backlog P-008) end-to-end.
#ifndef REALM_UTIL_SYNC_INSTRUMENT_HPP
#define REALM_UTIL_SYNC_INSTRUMENT_HPP

#include <atomic>
#include <cstdio>
#include <cstdlib>

namespace realm {
namespace util {
namespace sync_instrument {

inline std::atomic<long> file_sync_count{0};
inline std::atomic<long> barrier_count{0};
inline std::atomic<long> barrier_fallback_count{0};
inline std::atomic<long> msync_count{0};
inline std::atomic<long> msync_bytes{0};
inline std::atomic<long> encrypted_sync_count{0};
inline std::atomic<long> encrypted_barrier_count{0};
inline std::atomic<long> durable_ops{0}; // failure-injection clock
inline std::atomic<long> enc_iv_reads{0};   // G-002: IV-block reads through cryptor
inline std::atomic<long> enc_data_reads{0}; // G-002: data-page reads through cryptor

inline long fail_at()
{
    static long target = [] {
        const char* s = getenv("REALM_FAIL_SYNC_AT");
        return s ? atol(s) : 0;
    }();
    return target;
}

inline void maybe_register_stats()
{
    static bool once = [] {
        if (getenv("REALM_SYNC_STATS")) {
            atexit([] {
                fprintf(stderr,
                        "[sync_instrument] file_sync=%ld barrier=%ld barrier_fallback=%ld msync=%ld(%ldKB) "
                        "enc_sync=%ld enc_barrier=%ld durable_ops=%ld iv_reads=%ld data_reads=%ld\n",
                        file_sync_count.load(), barrier_count.load(), barrier_fallback_count.load(),
                        msync_count.load(), msync_bytes.load() / 1024, encrypted_sync_count.load(),
                        encrypted_barrier_count.load(), durable_ops.load(), enc_iv_reads.load(),
                        enc_data_reads.load());
            });
        }
        return true;
    }();
    (void)once;
}

// Returns true if this durable operation must simulate an EIO failure.
inline bool should_fail_durable_op()
{
    long target = fail_at();
    if (!target)
        return false;
    long n = durable_ops.fetch_add(1, std::memory_order_relaxed) + 1;
    return n == target;
}

} // namespace sync_instrument
} // namespace util
} // namespace realm

#endif
