# Level 4 — Memory management and file systems

Problems 32–36. System coding rounds often go beyond threads: allocate space without fragmenting it, cache pages without loading one twice, copy a file that can fail halfway. Each problem here is single-threaded first, then made thread-safe.

| # | Problem | What you build | Follow-ups covered | Practise online |
|---|---|---|---|---|
| 32 | [Car and Truck Parking](32_car_truck_parking.cpp) | Park cars (1 slot) and trucks (2 adjacent slots) in a row: memory allocation in disguise | Waiting for a spot with a timeout; fragmentation; trucks starving | — |
| 33 | [Page Cache / Logical Memory Unit](33_page_cache.cpp) | Pages loaded from a slow disk into a fixed-size cache with LRU eviction | Not holding the lock during disk reads; two threads missing the same page; dirty pages; evicting a page in use | — |
| 34 | [Backup Dependency Graph](34_backup_dependency_graph.cpp) | Backups that depend on earlier backups: add, find the recovery chain, expire old ones | Parallel lookups with a reader–writer lock; deleting a backup others depend on; automatic expiry | — |
| 35 | [`cp` on a Custom File Interface](35_cp_custom_file_interface.cpp) | `cp` using only `open`/`read`/`write` at offsets, then a reader–writer pipeline | Flaky reads and writes; checking the copy is correct; Ctrl-C; parallel writes | — |
| 36 | [Parallel File Copy](36_parallel_file_copy.cpp) | Copy a file in chunks with several threads (`pread`/`pwrite`) | A real file; per-chunk checksums; retries; resuming after a crash; choosing threads and chunk size | — |

**Suggested order:** 32 → 33 → 35 → 36 → 34.

**What to be able to say after this level:** why short reads and writes need a loop; how to avoid doing slow I/O while holding a lock; how a log of per-item states lets a job resume after a crash without repeating steps that aren't safe to repeat; and how to choose the number of threads for disk-bound work.
