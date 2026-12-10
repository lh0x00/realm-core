# PATCH 0004 (O-001) — sync-path instrumentation + fault injection
**Type**: measurement infrastructure · **Risk**: near-zero (atomic counters only on sync paths; no behavioral change unless env vars set) · **Format change**: NONE

## What
`util/sync_instrument.hpp` — always-compiled relaxed-atomic counters at the four storage-sync choke points:
- `File::sync` (F_FULLFSYNC/fsync/FlushFileBuffers), `File::barrier` (+fallback counter), `util::msync` (+bytes), `EncryptedFileMapping::do_sync`
- opt-in reporting: `REALM_SYNC_STATS=1` prints counts at process exit
- opt-in fault injection: `REALM_FAIL_SYNC_AT=N` makes the Nth durable sync op (msync/File::sync) fail once with EIO — exactly as a device error would surface

## First decisive measurement (macOS M4, 100 tiny plaintext commits)
`file_sync=3 barrier=202 msync=506(8416KB)` → **~5 msync + ~2 F_BARRIERFSYNC per tiny commit**. With W1 baseline mean 1035µs/commit, sync-syscall structure is the dominant cost — quantitative confirmation of the C-002 redundancy analysis (extends_to_match sync + double sync_all_mappings rounds + per-window msyncs). One file-level flush+barrier per ordering point suffices (coverage subsumption).

## Validation
- [x] counters verified end-to-end (output above)
- [x] injection verified end-to-end (P-008 fault proof)
