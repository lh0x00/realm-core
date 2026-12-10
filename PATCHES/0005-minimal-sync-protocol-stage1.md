# PATCH 0005 (C-001+C-002 stage 1) — coverage-deduplicated sync protocol behind runtime flag
**Type**: performance optimization, correctness-preserving · **Risk**: moderate (sync path) — gated behind opt-in flag, upstream behavior default · **Format change**: NONE

## C-001 scaffolding
`REALM_SYNC_PROTOCOL=minimal` env selects the new protocol at process start; unset/anything else keeps byte-exact upstream legacy behavior. `_impl::sync_protocol_minimal()` is a process-static flag, zero cost after first check.

## Measurement foundation (PATCH 0004 instrumentation, macOS M4, tiny-commit workload)
Legacy protocol per commit: **~5 msync(MS_SYNC) + 2 F_BARRIERFSYNC**. Sources identified:
1. `sync_according_to_durability` — per-window msync round 1 (data ordering point)
2. `GroupCommitter::commit` — per-window msync round 2 although only the header window has new dirt since round 1
3. selector flip — header msync (legitimate, commit point)
4. `extends_to_match` — full window sync on every mid-writeout window extension
5. `~MapWindow` — full sync at writeout teardown, strictly after all commit ordering points

## Transformations (minimal mode only) — each with correctness proof obligations
1. **extends_to_match sync→flush**: plaintext dirty pages survive unmapping in the page cache (POSIX-certain); encrypted needs the flush (userspace crypto staging) but never the durability half mid-writeout — ordering belongs to commit ordering points only.
2. **round-2 all-windows sync → header-window-only sync**: verified `sync_according_to_durability()` unconditionally precedes `GroupCommitter::commit` (single caller db.cpp:2578-2582, only in !disable_sync mode). Round 1 already covers all data pages; the only new dirt is the header write. Ordering chain unchanged.
3. **selector double-flush elimination**: `MapWindow::sync()` flushes internally.
4. **~MapWindow sync→flush**: committed data is durable via ordering points; failed-commit data is uncommitted garbage owed nothing. Flush retained for encrypted staging correctness.

## Deliberately NOT in stage 1 (documented stage-2 candidates)
- MS_ASYNC+barrier restructuring — depends on undocumented Apple msync/F_BARRIERFSYNC semantics; requires empirical validation method first
- eviction-path (16-window pressure) sync semantics — untouched, rare path
- whole-file-sync substitution for per-window msyncs — cost trade needs measurement
- barrier count already minimal: 2 ordering points are structurally required (top_ref-before-selector)

## Validation
- [x] compile+link green
- [x] msync count: 1155 → 693 per 230 commits (-40%), tiny-commit p50 1468µs → 745µs (-49%) in ad-hoc measurement
- [ ] full 14-cell matrix comparison vs baseline-v1 — IN PROGRESS at commit time
- [ ] crash-matrix data-integrity validation in minimal mode — REQUIRED before default-enable consideration
- [ ] encrypted-mode matrix validation
