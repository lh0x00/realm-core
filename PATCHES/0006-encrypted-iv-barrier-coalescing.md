# PATCH 0006 (C-006 partial) — encrypted IV-ordering barrier elimination for non-header pages

## Problem
`EncryptedFileMapping::do_flush()` (after PATCH 0002/G-001 restored the design-intent
IV-before-ciphertext ordering) issues one F_BARRIERFSYNC per chunk per flush. A commit
flushes every dirty window, so a commit pays multiple storage barriers inside round 1
alone, plus more in the header/selector rounds. These per-chunk barriers duplicate the
ordering coverage of the commit protocol's own file-level barriers.

## Correctness analysis (why elimination is safe for non-header pages)
Shadow paging: every data position is rewritten into freshly allocated space; the only
position rewritten in place is the file header (page 0). Consequences:
1. A crash before the commit's selector flip leaves the in-flight version UNREACHABLE —
   the order in which its IVs vs ciphertext persisted is irrelevant.
2. The commit protocol's pre-selector-flip barrier (both legacy and minimal2 protocols
   have it) orders ALL prior writes — round-1 IVs and ciphertext inclusive — before the
   selector update that publishes the version. Post-flip visibility therefore always
   has both IV and ciphertext durable.
3. The header page is the exception: rewritten in place every commit. If new header
   ciphertext persisted while its new IV was lost, even the PREVIOUS committed version
   would be unrecoverable — page 0 keeps the internal barrier unconditionally.

The IV table pages themselves are ordering-metadata, not protected data: their content
is the IVs; they require no protection of their own beyond what the protocol gives.

## Implementation
`do_flush()` checks whether the chunk contains page 0; the internal
encryption_write_ordering_barrier is issued only then. No signature changes, no protocol
flag dependency — valid for legacy and minimal2 alike.

## Validation
- [x] compiles + links
- [~] encrypted commit-performance comparison — measurement BLOCKED by external machine load
  (unrelated workspace processes at 99% CPU, loadavg 5-6); noise-dominated, must rerun on idle machine
- [x] encrypted crash-trials integrity: 5/5 PASS across BOTH protocols (rapid-trial pattern,
  writer 2.5s -> SIGKILL -> reopen): minimal2 x3 + legacy x2, all contiguous prefix,
  count >= acked (conservative ACK direction), zero loss across ~25k encrypted commits
- [ ] G-001 invariant review: page-0 chunk keeps barrier — the original design intent
      for in-place-rewritten pages is preserved exactly where it matters

## Interaction with other patches
- PATCH 0002 (G-001): restored the design-intent ordering; this patch refines WHERE the
  barrier is needed — the G-001 guarantee for the header page is unchanged.
- PATCH 0005 (minimal2): independent; both reduce redundant ordering operations in the
  encrypted commit path.
