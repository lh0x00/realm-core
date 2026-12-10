# PATCH 0008 (P-010 partial) — async sync-failure robustness fixes

## Root causes found (fault-injection evidence, bench/test-wa-syncfail.mjs)

1. **Process termination via throwing destructor** [FIXED]: `~MapWindow()` called
   `m_map.sync()` which throws on sync failure (ENOSPC/EIO/injection). Destructors are
   implicitly noexcept -> std::terminate -> process death. Crash-report evidence:
   terminate inside `~MapWindow` <- `~GroupWriter` teardown chain. In async mode this
   teardown runs on the helper sync thread where no recovery is possible.
   FIX: destructor now best-effort — sync errors absorbed. Correctness proof in the
   comment: teardown sync is coverage-redundant in every scenario (committed data is
   already durable via ordering points; uncommitted data owes no durability).

2. **Secondary throw inside run_writes catch handler** [FIXED]: after a commit-time
   sync failure, PATCH 0003 recovery ends the write transaction; the catch handler then
   called transaction::cancel() unconditionally, which throws WrongTransactionState
   inside the catch -> escapes uncaught -> terminate. FIX: cancel only when still in
   transact_Writing stage.

3. **Writeout-failure exception escaping the write block** [MITIGATED in realm-js layer]:
   an msync failure during the batched writeout surfaces inside async_commit_transaction
   on the write-block stack; if it escapes the write block it lands on the scheduler
   stack uncaught. realm-js writeAsync now catches commit errors inside the write block
   and rejects the promise instead (no core change needed for the JS surface).

## Remaining known-limitations (P-010 stays open)
- Final-batch-sync failure delivery (helper thread) reaches completion callbacks but a
  residual uncaught-exception path exists in the interaction with close()/redriven sync.
- Deepest correct repair is mode-aware commit-failure recovery (P-008 recovery was
  designed for the sync path; async batching holds the write mutex across the batch).
- These failure modes are pre-existing core behavior affecting all SDK async users;
  they require fault injection with precise counts to trigger (real-world: ENOSPC/EIO).

## Validation status
- [x] count=12/14 injection: process survives cleanly, correct outcomes
- [x] count=8: converted from terminate-via-state-corruption to surfaced error (improved)
- [ ] count=10 (final sync failure): error delivered but residual uncaught path remains
- [ ] full matrix green — requires mode-aware recovery redesign
