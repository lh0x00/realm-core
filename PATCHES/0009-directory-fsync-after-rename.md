# PATCH 0009 (P-009) — directory fsync after compaction rename

## Problem
`DB::compact()` writes the compacted database to a temp file, syncs its contents, then
renames it over the live database. The rename only modifies a directory entry; on POSIX
systems that entry is not durable until the containing directory itself is fsynced.
A power loss after the rename could revert it — the pre-compaction file reappears
(intact but uncompacted) or, worse, the freshly written compacted inode is orphaned.
No directory synchronization existed anywhere in core (P-005 audit, verdict CONFIRMED gap).

## Implementation
- `File::sync_parent_dir(path)`: opens the containing directory (O_RDONLY/O_DIRECTORY),
  fsyncs it, closes it. No-op on Windows where the filesystem manages directory metadata
  durability without userland control.
- Called in `DB::compact()` immediately after `File::move()` when durable commits are
  configured (skipped for MemOnly/Unsafe, consistent with the existing content-sync guard).
- fsync (not F_FULLFSYNC) is the correct primitive for directory metadata on Apple platforms.

## Validation
- [x] compiles (file.cpp, db.cpp clean)
- [x] compaction correctness: 2000 objects/200KB churn -> compact=true, 524288->68360 bytes,
  500/500 survivors intact, post-compact writes work, reopen clean (bench/test-compact.mjs)
- [ ] power-loss rename-revert fault injection — requires hardware/vm-level powercut harness;
  semantics rest on POSIX specification (fsync on dirfd is the documented mechanism)
- [ ] initial file creation sites — the same treatment for first-create is lower-severity
  (creation failure is immediately visible rather than silently lossy); tracked in backlog
