# PATCH 0010 (C-006 completion) — encrypted per-window fsync coalescing at ordering points

## Problem
`WriteWindowMgr::sync_all_mappings()` called `window->sync()` per window. For encrypted
mappings that is `do_flush()` + bare `fsync(fd)` — and every window shares the same fd.
A commit touching N encrypted windows therefore paid N redundant fsyncs per ordering
point, plus the 2 essential file-level barriers of the commit sequence. fsync is per-fd:
after the first one, the rest duplicate identical coverage. (The call even ignored the
return value — the redundancy never carried error handling either.)

## Correctness argument
Both callers of sync_all_mappings are inside the commit sequence, which always reaches
the pre-selector file barrier (`File::barrier()` = F_BARRIERFSYNC = fsync+barrier on
Apple, fsync-class on other POSIX) BEFORE the commit becomes durable/visible via the
selector flip. That barrier covers all file data written by the flush phase, including
ciphertext pages written through normal write() syscalls. A crash between the ordering
point and the barrier loses the commit wholesale (selector never flips) — correct
atomicity semantics — so the intermediate per-window fsyncs never carried independent
meaning. The flush itself remains REQUIRED: encrypted dirty data lives in userspace
crypto staging until flushed to the file. Plaintext windows unaffected (per-range msync
is distinct coverage in the legacy protocol and is retained there).

Transformation: encrypted → flush-only at ordering points, zero replacement fsync.

## Validation
- [x] crash matrix post-change: **8/8 PASS legacy + 8/8 PASS minimal2** (encrypted+plain
  x tiny+large, SIGKILL at random mid-stream points; zero durability violations)
- [x] instrumentation: enc_sync dropped to ~3/commit (provenance: 1 essential
  post-selector header sync + ~2 window-eviction syncs which serve writeback
  backpressure, not ordering) from N-windows+2 per commit previously; barrier count
  unchanged at 2/commit as expected (they ARE the ordering points)
- [x] correctness suites: writeAsync 11/11 + compaction + encrypted smoke re-validated
  on the final binary in the same build configuration
