# PATCH 0003 (P-008) — Write-mutex recovery on commit failure
**Type**: correctness fix (P1) · **Risk**: careful-path, additive recovery-only change · **Format change**: NONE

## Problem (audit P-002-A, Source-Verified at cccb3ca)
If any failure occurs inside `DB::do_commit` — writeout pwrite/msync/sync failure, realistically ENOSPC (mobile disk-full) or EIO — the exception propagated out of all three commit entry points (`Transaction::commit`, `commit_and_continue_as_read`, `commit_and_continue_writing`) WITHOUT cleanup:
1. interprocess write mutex never released (`end_write_on_correct_thread` skipped) — all future writers in every attached process block indefinitely;
2. transaction stage left `transact_Writing`, free-space tracking state stale — instance permanently poisoned;
3. object-store layers above have no compensating catch — exception correctly reaches the application, but the only recovery is process restart, an undocumented requirement.

Disk-full is a real mobile scenario, not an exotic one.

## Fix
Added `Transaction::recover_from_commit_failure()` and wrapped all three `do_commit` call sites. On failure it best-effort mirrors `rollback()`'s shared-state cleanup:
- `reset_free_space_tracking()` — in-memory free-space state discarded; it is reconstructed from committed file state on the next write;
- conditional `end_write_on_correct_thread()` — same ownership guard rollback uses (skips when the async machinery owns the mutex);
- `do_end_read()` — noexcept; releases the read lock and correctly handles the unpersisted-version leak case;
- stage reset to `transact_Ready` — the transaction remains unusable, matching the existing post-commit-failure contract ("further use unsafe").
Recovery never masks the original exception (nested catch), and is a no-op behavioral change for the async commit path, which already handles sync failures correctly via `complete_async_commit` (audit P-002-D).

## Explicitly documented semantic (P-002-B)
After ANY commit exception, durability is inherently ambiguous: failure of the second sync round does not prove the selector flip won't reach durable storage later. Application contract: **commit exception = maybe committed**. This patch makes the instance/file recoverable; it does not and cannot remove the ambiguity. Documented for the B-001 writeAsync contract work.

## Validation
- [x] compile+link green (macOS arm64, clang 21)
- [x] **fault-injection proof PASSED (2025-12-09)**: REALM_FAIL_SYNC_AT=30 (PATCH 0004 instrumentation) injected EIO into msync mid-commit-sequence: commit 4/15 threw "msync() failed (injected)", and ALL 14 subsequent commits succeeded — pre-fix behavior was permanent instance poisoning. Post-failure write+readback verified, close clean.
- [x] recovery semantics: full continuation (transaction returns to transact_Reading at pre-write version, mirroring rollback_and_continue_as_read), superseding the initial close-only design. Degraded path (close-only) retained as fallback if continuation steps themselves throw.
- [ ] multi-process writer-proceeds validation — same machinery, lower marginal value; deferred

## Rollback
`git revert` restores upstream behavior (mutex leak on commit failure) — only acceptable if this patch itself is shown to corrupt state, which the fault-injection validation gates.
