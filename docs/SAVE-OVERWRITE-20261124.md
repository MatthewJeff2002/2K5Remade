# Save delete and overwrite fail silently (2026-11-24, rewritten 2026-11-27)

Reported by a player on Discord via another AI's analysis of their save folder.
Reproduced here and traced end to end.

> **Rewritten 2026-11-27.** Two earlier diagnoses were wrong: the first blamed
> the frontend state machine, the second blamed the kernel handle-close path.
> The delete works correctly at every level. **The cause is our own PC-side save
> library restoring the container 2.5 s after the game removes it** -- not an
> Xbox-era bug and not a recompilation bug. See
> [Corrections](#corrections-to-the-first-version) at the bottom. Everything
> below is measured.

## Symptom

Overwriting an existing save never replaces it. Instead the game either

- creates a second folder with the same name plus a counter -- `VIP1 (2)`,
  `Franchise1 (9)` -- or
- creates the folder, writes a name and a signature, and stops with an empty
  `SAVEGAME.DAT`, showing its generic "not enough blocks" error.

Deleting a save from inside the game reports success and the save is still
there afterwards.

## Evidence in this install

`saves\UDATA\53450030` holds 126 saves. 24 of them are counter duplicates, i.e.
failed overwrites:

| Name | Copies |
|---|---|
| Franchise1 | (2) through (9) |
| Franchise2 | (2) through (4) |
| NFL27Ros | (2) through (4) |
| VIP1, Team1, CribMax, Settings1 | (2) and (3) each |
| 2026 NFL Rosters Week 2 | (2) |
| Settings2 | (2), and its `SAVEGAME.DAT` is **0 bytes** |

`Settings2 (2)` is the damaged-stub case: `EXTRA`, `TYPE` and `SaveMeta.xbx`
are written, `SAVEGAME.DAT` is empty. Not yet explained; see Open items.

Nothing in this install is corrupted. Every existing save file is intact and
readable -- the bug loses deletes, it does not damage data.

## The real call chain

The title does **not** use `NtDeleteFile`, and does **not** use
`FILE_DELETE_ON_CLOSE`. It deletes by disposition. Traced from the DELETE screen
to the kernel:

```
DELETE screen sub_0016CAA0
  -> confirm modal sub_0014E440               (string 0xE82888, 2 = Yes)
  -> sub_0003B4B0   enqueue task: node->opcode = 4, node->state = 1,
                    linked on device+0x58
      -> sub_0003A1C0   synchronous pump (reentrancy guard 0xB057D0)
                        state 1 -> state 2, then sub_0003A0F0
          -> device->handlers[0x188][4] = sub_0004BD80   (HDD)
              -> MEM32(0xA7D300) = 6, name -> 0xA7D30C, sub_0004B930 signals
  -> I/O worker 0x0004D810 = nfl2k5_io_worker   (hand-written override)
      -> jump table 0x0004D8C0[6] = 0x4D85A -> sub_0004CFE0
          -> sub_0003A770 (MU vs HDD), sub_0004B990 (build path),
             sub_0004B0E0 (retry loop)
              -> sub_000202BB, the delete leaf:
                    NtOpenFile(DELETE 0x10000, share 7, options 0x4040)   ord 202
                    NtSetInformationFile(class 13, DeleteFile = TRUE)     ord 226
                    NtClose                                               ord 187
          -> MEM32(0xA7D368) = (result != 0) ? 0 : 0xB
  -> frontend reads device->field_0x54; 0 -> "Deleted %s from %s successfully."
```

`sub_000202BB` runs once per name: `EXTRA`, `SAVEGAME.DAT`, `SaveMeta.xbx`,
`TYPE`, then the save folder itself.

## Measured facts

Three instrumented runs in the `logs\savetest-root` sandbox (junctions to
`original\` and `mods\`, sparse copy of `saves\`). The real `saves\` was
untouched throughout: 126 folders before and after every run.

- The worker reaches state 6 with `name="VIP1"`, `handle=0x00A7DF38`.
- **5 DELETE-access opens, all succeed**: the folder `004900501403`
  (a=0x110101, b=0x4021) plus the four files (a=0x110100, b=0x4040).
- **5 `SetFileInformationByHandle(FileDispositionInfo, DeleteFile=1)` calls, all
  return TRUE.** Zero failures.
- **`DeletePending = 1` confirmed on all five handles** via
  `GetFileInformationByHandleEx(FileStandardInfo)`. The filesystem genuinely has
  the delete queued.
- `state 6 result: error=0x00000000` -- the game is told it succeeded.
- All four files remain on disk with their original timestamps, **surviving
  process termination**.
- Zero `[ICALL]` unresolved-target failures (so `RECOMP_ICALL_SAFE`'s
  silent-success-on-unresolved behaviour is not involved).

## Cause: our own save library put the save back

**The delete is not broken.** A probe added at the close site
(`xbox_savedel_post_close`, called from `bridge_NtClose`) calls
`GetFileAttributesW` on each marked path the instant `CloseHandle` returns:

```
[SAVEDEL-K] CloseHandle ok
[SAVEDEL-K] after close: GONE (delete committed)  ...\004900501403\EXTRA
[SAVEDEL-K] after close: GONE (delete committed)  ...\SAVEGAME.DAT
[SAVEDEL-K] after close: GONE (delete committed)  ...\SaveMeta.xbx
[SAVEDEL-K] after close: GONE (delete committed)  ...\TYPE
[SAVEDEL-K] after close: GONE (delete committed)  ...\004900501403   (the folder)
```

Five for five, every run. The files and the container are genuinely removed.
Then the save comes back. The timestamps say how:

| | |
|---|---|
| `CreationTime` | the moment of the run |
| `LastWriteTime` | the save's original date, unchanged |

Creation-now with write-time preserved is `CopyFile`, not a title writing a save.

The copier is `src/nfl2k5_save_library.cpp`, the PC-side save library started
from `main.c` (`nfl2k5_save_library_start`). It mirrors UDATA containers into
readable `saves\vip`, `saves\franchise`, `saves\rosters`, `saves\settings`
folders. Its `worker` thread fingerprints the save tree every 2500 ms and runs
`sync_once()` on any change; `sync_once` calls `import_library()`, which for
every library folder with a manifest container does:

```cpp
std::string dst = join(udata, id);
make_dirs(dst);        /* recreate the container the game just deleted */
...
sync_files(src, dst);  /* copy the four files back */
```

The mirror ran both ways and **had no notion of a delete**, so any container the
game removed was restored within 2.5 s. In the sandbox the sources were
`saves\vip\VIP1` *and* `saves\vip\VIP1 [004900501403]` -- two library folders
carrying the same container, so there were two resurrection sources, not one.

`import_library` was the only such path. `repair_save_folders` iterates only
containers that already exist, `process_import_inbox` touches only
`saves\import`, and `backup_changed` only backs up.

## Proof

| run | save library | folders before -> after | outcome |
|---|---|---|---|
| `postclose` | on (pre-fix) | 126 -> 126 | 5/5 `GONE`, then recreated by the mirror |
| `nolib` | **off** (`NFL2K5_SAVE_LIBRARY=0`) | 126 -> **125** | `DELETED: 004900501403`, gone and stays gone |
| `libfix` | on (post-fix) | 125 -> 125 | container deleted and *stays* deleted, tombstone logged |
| `final` | on (post-fix, container staged first) | 126 -> **125** | `DELETED: 004900501403`, library copy intact |

`NFL2K5_SAVE_LIBRARY=0` keeps the library out of the way entirely, so the game's
own behaviour can be measured. `DELTEST_NO_LIBRARY=1` sets it from the harness.

A caution on reading the counts: the harness counts folders before launching, but
the library's startup `sync_once` legitimately re-imports a save that was deleted
while the library was off. A run that starts from 125 therefore reads 125 -> 125
even though a delete happened and stuck. Stage the container first for an
unambiguous 126 -> 125.

## Fix

In `src/nfl2k5_save_library.cpp`, the mirror now respects a delete:

1. `g_seen_containers` records every container observed present in UDATA during
   this process (`mirror_udata`). A container that *was* there and is now gone
   was deleted by the game; one that was never there is an ordinary import. That
   distinction matters -- without it, pointing the library at an empty UDATA
   would tombstone every save.
2. `import_library` skips such a container and writes `deleted=1` into that
   library entry's manifest (`tombstone_library_entry`). **Nothing of the user's
   is removed**: the library copy stays on disk with all four files; only the
   automatic re-import stops.
3. `write_manifest` now rewrites a manifest that carries a tombstone even when
   its other four keys match, so the tombstone clears the moment the game writes
   that container again. This is what keeps an *overwrite* safe: an overwrite is
   a delete followed by a write, and if a sync lands in between, the tombstone is
   written and then immediately cleared.

Verified: `[SAVE-LIBRARY] "VIP1" was deleted in the game; keeping the library
copy but not restoring it`, container absent afterwards, library copy intact.

## Why the other symptoms follow from this

- **Duplicates.** An overwrite is a delete followed by a write. The resurrected
  container collides with the save being written, and the library's own
  duplicate-name handling (`unique_save_name`, `repair_save_folders`) mints
  `Name (2)`, `(3)` and so on -- which is exactly the `Franchise1 (2)`...`(9)`
  pattern in the report.
- **"Not enough blocks".** The save area fills with resurrected copies, so the
  title's own space check eventually refuses the write.
- **0-byte `SAVEGAME.DAT`.** Suspected, not shown: `sync_files` copying a save
  file while the game is mid-write. Not yet measured.

## Ruled out

- **The kernel file layer.** A standalone probe did exactly what the title does
  -- `CreateFileW(DELETE)` -> `SetFileInformationByHandle(FileDispositionInfo, 1)`
  -> verify `DeletePending` -> `CloseHandle` -- in that same save folder and on a
  byte copy of the real `EXTRA`. All three: `StillExists=False`. NTFS, fixed
  disk, and no junction or symlink anywhere on that path.
- **The handle bridge.** All five handles resolve through the tagged handle table
  (`0x48000011` / `0x48000012`), reach `bridge_NtClose`, and `CloseHandle`
  returns success on every one. The untagged-token path in `bridge_take_handle`
  never applies here.
- **Unresolved indirect calls.** `[ICALL] Unresolved` is 0. An earlier count of
  30 was a false positive: the pattern `ICALL` also matched unrelated
  `[SLOT] ... icall ret/node/vt:` lines. The harness pattern is now
  `\[ICALL\] Unresolved`.

One real divergence noticed in passing, unrelated to this bug: `bridge_NtClose`
calls `xbox_release_dir_context(h)` but not `xbox_overlay_detach(h)`, which
`xbox_NtClose` does.

## The earlier kernel changes

These are in the tree and are genuine NT-semantics fixes, but they are **not**
the cause of this bug and do not cure it. Keep or drop them on their own merits:

1. `XBOX_FILE_DELETE_ON_CLOSE` is defined and honoured in `xbox_NtCreateFile`
   (`FILE_FLAG_DELETE_ON_CLOSE` plus the `DELETE` access and `FILE_SHARE_DELETE`
   it requires; on POSIX, unlink after a successful open).
2. The `XboxFileDispositionInformation` path returns a real status
   (`STATUS_ACCESS_DENIED`, `STATUS_DIRECTORY_NOT_EMPTY`, `STATUS_UNSUCCESSFUL`)
   instead of unconditional success.
3. `NtDeleteFile` clears a read-only bit, picks `RemoveDirectoryW` or
   `DeleteFileW` by what the path is, and maps the Win32 error to an NTSTATUS.

A probe counted `FILE_DELETE_ON_CLOSE` requests across a boot, the save list and
a delete: **zero**. The title never takes either path.

## Reproducing

```powershell
.\logs\claude-deltest.ps1 -Tag <tag>
```

Sandboxes `NFL2K5_ROOT` to `logs\savetest-root`, sets `NFL2K5_SAVEDEL_LOG=1`,
drives Options > LOAD/SAVE > DELETE > VIP1 > Yes by press file, and reports the
save-folder count before and after plus the probe counts. A working delete drops
the count by one; the bug leaves it unchanged.

Menu navigation by press file is timing-sensitive and drifts: a run that reports
all-zero probe counts did not reach the delete and must be re-run, not read as
evidence.

## Instrumentation inventory

All gated, silent by default. Decide what to keep before committing.

| Where | What |
|---|---|
| `src/recomp_manual.c`, `nfl2k5_io_worker` | `[SAVEDEL-W]` state-6 entry (name, handle) and result (`0xA7D368`). Note `g_eax` is clobbered by the dispatched handler, so the state is saved to a local first. |
| `external/xboxrecomp/src/kernel/kernel_file.c` | `[SAVEDEL-K]` DELETE-open success/failure, disposition set, `GetFinalPathNameByHandleW` path capture, `DeletePending` verification, handle marking |
| `external/xboxrecomp/src/kernel/kernel_bridge.c` | `[SAVEDEL-K]` close of a marked handle, token-did-not-resolve, `CloseHandle` result |
| gen patches | 8 `DIAG_SAVEDEL_*` sites in `sub_0016CAA0` |

Gates: `NFL2K5_SAVEDEL_LOG`. Related: `XBOX_LOG_LEVEL` is forced to `0` by
`src/main.c:3058` unless set; `RECOMP_KERNEL_LOG_BUDGET` defaults to 200 kernel
calls and silently truncated an earlier run's traces.

## Corrections to the first version

| First version said | Actually |
|---|---|
| The delete never reaches the kernel file layer | It does, in full: open, disposition, close, five times |
| Cause is `FILE_DELETE_ON_CLOSE` not being implemented | The title never uses that flag |
| `0xE82928` is "Deleted %s from %s successfully." | `0xE82928` is "The %s was removed during use. Delete Failed."; the success string is `0xE82B88` |
| `edi+8` is the job's error code, read before anything runs | It is the device-present state, a small enum (`sub_0016A260` bounds it with `ja 5`). Nonzero means real work, so the real delete path *is* taken |
| The completion half of the screen is never re-entered | Not the issue; the frontend reads `device->field_0x54`, which is legitimately 0 because the worker wrote 0 |
| `NtClose` is never called on the delete handles | Drawn from zero traces in `xbox_NtClose`, which `bridge_NtClose` bypasses. The instrumentation was in dead code |
| The delete is lost in the close path, probably `bridge_take_handle` returning NULL for an untagged token | The close works. `CloseHandle` succeeds and the file is gone immediately afterwards. The save is then restored by our own save library |
| "The files survived process termination" means the delete never happened | It means the delete happened and something undid it. This was the fact that should have pointed at a writer, not at the delete |

## Open items

- The 0-byte `SAVEGAME.DAT` stubs: suspected to be `sync_files` copying a save
  file mid-write. Measure it.
- Two library folders can carry the same container (`VIP1` and
  `VIP1 [004900501403]`; likewise `CribMax`). The library's own folder naming may
  be part of what produced the duplicate mess; worth a separate look.
- Library folder names contain `[` and `]`, which are wildcards in PowerShell
  paths -- a tool that reads them must use `-LiteralPath` or it will silently
  skip those saves.
- Nothing here removes the 24 existing duplicates. `Franchise1 (9)` is the newest
  franchise save and the lower numbers are older states; cleaning them up is the
  user's call.
