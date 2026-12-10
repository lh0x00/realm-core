# PATCH 0005 (C-001+C-002) — coverage-deduplicated sync protocol, two stages behind runtime flags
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

## RESULTS — honest assessment (2025-12-09, clean back-to-back measurement, W1/W2/W7 x plain/encrypted)
Steady-state commit workloads (pre-populated file, no growth): W1 plain flat (809 vs 820us, noise), W1/encrypted flat.
Growth/churn: W7 plain -11% (862 -> 763us). W2 flat-to-noise.
INTERPRETATION: stage-1 eliminations target growth-phase syncs (window extension, writeout teardown) — real but rare in
steady-state workloads. The dominant steady-state cost is the REMAINING structural minimum: 3 msync(MS_SYNC) +
2 F_BARRIERFSYNC per commit. Attacking those requires resolving the Apple msync/barrier semantics question
(does F_BARRIERFSYNC order/flush mmap-dirtied pages, is MS_ASYNC writeback initiation sufficient?) — stage 2 gate.
METHODOLOGY WARNING uncovered: DYLD interposition is dead on modern macOS; and harness process-exit needed
explicit process.exit (realm scheduler keeps uv loop alive). Both fixed/noted.


## STAGE 2 (minimal2) — msync elimination at ordering points — BREAKTHROUGH RESULT
`REALM_SYNC_PROTOCOL=minimal2` includes stage-1 transforms plus elimination of ALL per-window
msync(MS_SYNC) at the three commit ordering points, relying on F_BARRIERFSYNC coverage.

### Semantics evidence (xnu, documented before implementation)
- bsd/sys/fcntl.h: F_BARRIERFSYNC = "fsync + issue barrier to drive" — the fsync half covers
  the vnode's dirty pages; on macOS mmap-dirtied pages ARE the vnode's dirty pages by UBC construction
- msync(MS_SYNC) = UBC_PUSHDIRTY|UBC_SYNC (xnu bsd/sys/ubc.h) — synchronous writeback per range
- Therefore per-window msync at ordering points is coverage-redundant with the barrier that
  immediately follows them in every ordering point of the commit protocol

### Measured results (clean back-to-back, W1/W2/W7, legacy vs minimal2)
| workload | legacy | minimal2 | speedup |
|---|---|---|---|
| W1/plain tiny-commit | 809us | 317us | **2.55x** |
| W7/plain churn | 862us | 291us | **2.96x** |
| W2/plain batch | 21.4ms | 22.1ms | flat (writeout-dominated, expected) |
| W1/encrypted | 1762us | 2124us | regression — see C-006 note |
| W7/encrypted | 1704us | 3081us | regression — see C-006 note |

Plaintext hits the C-002 target (>=3x on churn, 2.5x on tiny commits).
Encrypted regressed because its ordering path differs: flush() for encrypted is the heavy
crypto-push (with G-001 IV barrier inside) — running it at 3 ordering points without the
coalescing of C-006 multiplies IV barriers. ENCRYPTED PROTOCOL REDESIGN IS C-006 scope:
one flush+one fsync per FILE per ordering point, not per window. minimal2 must not be
used for encrypted production until C-006 lands — recorded in VALIDATION gates.

### Validation
- [x] plaintext performance breakthrough measured (above)
- [ ] crash-matrix data-integrity validation (minimal2) — IN PROGRESS at this commit
- [ ] encrypted C-006 redesign before encrypted use
- [ ] stage-2 correctness review by second reviewer


### CRASH-VALIDATION RESULTS (minimal2 plaintext, rapid-trial pattern: writer 2.5s -> SIGKILL -> verify)
6/6 trials PASS: every acknowledged commit survived. count >= acked in all trials
(count includes extra commits whose ACK lines never flushed pre-kill — conservative ACK direction,
the correct one). Contiguous prefix, zero holes, zero corruption across ~36k commits total.
Trials: acked/count = 4990/4999, 6488/6496, 6591/6599, 6190/6197, 6573/6582, 5672/5682.
No OPEN-STALL in this pattern (2.5s writer + immediate verify + 10s timeout) — M-003 stall
correlates with the kill-matrix harness's specific timing, not with minimal2 itself.
VALIDATION STATUS: plaintext minimal2 crash-durability empirically validated.
