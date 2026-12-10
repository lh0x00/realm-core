# PATCH 0002 (G-001) — Encryption IV/ciphertext write-ordering barrier
**Type**: correctness fix (P0) · **Risk**: high-care path, change itself low-complexity · **Format change**: NONE (file layout, IV/HMAC structure, recovery protocol all unchanged)

## Problem
`AESCryptor::write()` wrote the IV table entry and then the ciphertext with no storage barrier between them (FIXME acknowledged in source since upstream, still present in latest upstream master). Device-level write reordering can therefore persist ciphertext while its IV update is lost.

Analysis of the corruption vector (verified in source):
- Data pages are copy-on-written, so mid-batch crashes for uncommitted versions are benign for them.
- BUT the file header page is rewritten **in place** every commit (top_ref slot write + selector flip) and is itself encrypted. Its readability depends on its IV entry. If the ciphertext of a selector-flipped header persists while the corresponding IV write is lost, the database header decrypts as garbage/HMAC-failure — a fully committed version becomes unrecoverable.
- IV table entries themselves are updated in place with small writes; sector-granularity device writes can additionally corrupt neighboring entries belonging to committed versions when reordered.

The original design documented in this very file (steps 6-8 of the write protocol) specified `fsync() (or F_BARRIERFSYNC on Apple)` between the IV write and the data write **per page**. The implementation omitted it — most likely because a per-page barrier is prohibitively expensive.

## Fix
Restored the documented ordering protocol in batch-amortized form:

1. `AESCryptor::write()` split into two phases (public API in aes_cryptor.hpp):
   - `encrypt_and_write_iv()` — compute IV/HMAC, encrypt page into caller-provided staging, write IV entry, mark write, update IV cache.
   - `write_encrypted_data()` — write staged ciphertext, unmark.
   - `write()` retained as a convenience composition (API/test compat), with explicit documentation that it lacks the inter-phase barrier and must not be used for multi-page flush rounds.
2. `EncryptedFileMapping::do_flush()` restructured:
   - Phase 1: encrypt all dirty pages of a chunk into a bounded staging buffer (1024 pages = 4MB cap), write all IV entries.
   - Single storage barrier (`encryption_write_ordering_barrier`): F_BARRIERFSYNC on Apple (with exFAT-style fsync fallback, mirroring File::barrier), FlushFileBuffers on Windows, fsync on POSIX.
   - Phase 2: write all staged ciphertexts, clear dirty state.
3. Chunking bounds memory while keeping barrier count low: at most one barrier per 4MB of dirty data per window flush round.

Guarantee restoration: identical per-page ordering invariant as the original per-page design — no ciphertext can reach stable storage before the IV entry it depends on.

## Validation (performed / planned)
- [x] Syntax-clean compile on clang 21 / macOS 27 (syntax-only, exact build flags)
- [ ] Full-link build validation (in progress via realm-js build chain)
- [ ] Existing encrypted unit tests (realm-core test suite) — pending build
- [ ] Cost measurement: ≤ +1 barrier per flush round per window — benchmark gate per backlog Q-002
- [ ] Fault-injection proof: pre-fix reorder failure reproduction + post-fix recovery — pending Q-003 harness
- [ ] Reviewer correctness review — pending

## Interactions
- C-006 (encrypted fsync dedup) will hoist both the fsync and this barrier to per-file scope in a later patch — the composition is intentional; this patch is self-contained correct regardless.
- P-002/P-008 note: sync failure inside this noexcept path terminates the process — same failure model as the pre-existing do_sync(); documented in audit P-002.

## Rollback
`git revert` — restores upstream (vulnerable) behavior. Rollback only acceptable if a correctness regression in this patch itself is demonstrated.
