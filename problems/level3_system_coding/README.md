# Level 3 — System coding

Problems 21–31. Build a small piece of real infrastructure — a thread pool, a scheduler, a rate limiter — in about 45 minutes, then answer follow-ups about failures, shutdown and load. This is what "system coding" or "concurrency" rounds at infrastructure companies look like.

| # | Problem | What you build | Follow-ups covered | Practise online |
|---|---|---|---|---|
| 21 | [Thread Pool Executor](21_thread_pool_executor.cpp) | A fixed pool of workers running tasks from a queue | A task throws; timeouts (you can't kill a thread); growing and reclaiming idle threads | — |
| 22 | [Semaphore-Controlled Thread Pool](22_semaphore_thread_pool.cpp) | A pool that limits how much work can wait | Timed submit; rejection policies; per-resource limits; shut down now | — |
| 23 | [Work-Stealing Thread Pool](23_work_stealing_pool.cpp) | One deque per worker; idle workers steal from busy ones | Lock contention; tasks creating tasks; sleeping without missing work; knowing when all work is done | — |
| 24 | [Delayed Task Scheduler](24_delayed_task_scheduler.cpp) | Run each job at its time: a min-heap plus `wait_until` | `schedule(job, delay)` API; a new job due earlier; slow jobs; shutdown | — |
| 25 | [Job Scheduler with Dependencies](25_job_scheduler_dag.cpp) | Run jobs on threads, each only after its parents finish (parallel topological sort) | A job fails (skip its dependents, or stop everything); retries; which ready job first | [LC 210](https://leetcode.com/problems/course-schedule-ii/) (single-threaded part) |
| 26 | [Multithreaded Web Crawler](26_multithreaded_web_crawler.cpp) | Crawl every page on one site with several threads, no page twice | Depth limit; retries; page limit; per-site limit; knowing the crawl is finished | [LC 1242](https://leetcode.com/problems/web-crawler-multithreaded/) (Premium) |
| 27 | [Token-bucket Rate Limiter](27_token_bucket_rate_limiter.cpp) | Allow N requests per second, refilling lazily | Per-user limits; cleaning up idle users; waiting for a token; many servers | — |
| 28 | [Request Counter over a Time Window](28_request_counter_time_window.cpp) | Count requests per IP over the last N seconds | Reading the clock inside; any key, not just IP; memory that keeps growing | — |
| 29 | [Striped Concurrent HashMap](29_striped_concurrent_hashmap.cpp) | A hash map with one lock per group of buckets | Resizing safely; fewer locks; `remove`; shared reads | — |
| 30 | [Tasks across Worker Nodes](30_worker_node_tasks.cpp) | Per-node task queues with add, run, rebalance and print | Rebalancing ping-pong; a node dying; lock per node; shutdown order | — |
| 31 | [Restaurant Delivery](31_restaurant_delivery.cpp) | A two-stage pipeline: chefs cook, drivers deliver | Orders piling up (back-pressure); VIP orders; cancellation; shutdown order | — |

**Suggested order:** 21 → 24 → 25 → 26 → 28, then the rest. The first five are the questions reported most often in real loops.

**What to be able to say after this level:** how a worker thread knows to stop; in what order to shut down a pipeline so nothing is lost; why you release the lock before running a task; how to tell "nothing queued" from "nothing running"; and what to do when work arrives faster than it can be done.
