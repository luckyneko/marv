# marv — work backlog

Rolling notebook for cross-session work. [CLAUDE.md](CLAUDE.md) is the
authoritative architecture reference; this file tracks what's next. Completed
work lives in `git log` (see the M0–M7 commits for the v1 build-out).

---

## Context

`marv` is a C++17 memory-management library: **reuse allocations for
performance**, with **tracking / verification tooling to detect and locate
leaks**. It does *not* override `new`/`delete` (opt-in only, deferred). It
follows the conventions of the sibling repos [`../multi`](../multi) and
[`../thorax`](../thorax).

Foundational decisions (locked 2026-06-02): standalone (zero thorax dependency);
**static library**, **object-based** primary API (cross-DSO sharing is a future
thorax plugin's job, not marv's linkage — the global facade is single-DSO-only);
no exceptions on the hot path; tiered, compile-time-gated tracking.

## Shipped (v1, M0–M7)

`Block`/`Buffer` (refcounted, sliceable) · `Chunk` primitive + tagged lock-free
`FreeList` · linear `Arena` (mark/rewind) · bucketed recycling `Pool`
(size-class buckets, page carving, oversize passthrough, Tier-1 stats, report,
flush, leak detection) · `std::allocator` adapter + container aliases +
`defaultPool`/`alloc`/`dealloc`/`realloc` facade · tracking tiers (2: call-site
capture + double-free blocking; 3: guard-byte overflow detection) · benchmarks
+ self-validating examples. Green under ASan/UBSan and TSan at every tier.

The opt-in global `new`/`delete` override shipped in M8 (`marv::global_new` /
`src/global_new.cpp`): a separate linkable TU routing all allocations through
`defaultPool()`. The "tell a marv pointer from a foreign one" problem that
blocked it dissolved — in the override's closed world every `delete` sees a
pointer we produced (header present). The Pool's bookkeeping is now malloc-
backed (`details/raw_allocator.h`) so it never re-enters `operator new`, and the
default Pool is immortal for shutdown safety. The override is exported for
`find_package` too (`marv::global_new`, via `EXPORT_NAME` + `OBJECTS DESTINATION`
on the OBJECT library), proven end-to-end by the `install.*` consumer smoke test
([test/consumer](test/consumer)).

---

## Deferred / parked

- **`new_handler` retry loop** — the override throws `std::bad_alloc` directly
  instead of looping through `std::get_new_handler()`. Add if a consumer relies
  on `set_new_handler`.
- **thorax memory-service plugin** — a *separate repo* that links marv once,
  owns one `Pool`, and shares it across DSOs via a thorax service (the reason
  marv stays object-based). Out of scope here.
- **Pool tuning** — `PoolConfig` defaults (pageSize/maxBlockSize), per-page
  liveness tracking so `flush()` can reclaim partially-used buckets, and a
  thread-local/sharded front cache to cut free-list contention. Measure first
  (`bench-marv`); the single-size hot path is already ~malloc-tied, the wins
  are in batched/mixed/fragmenting workloads.
- **FreeList ABA hardening** — the tagged 16-byte head is correct on x86-64 /
  AArch64; on platforms without a lock-free 16-byte CAS it falls back to a
  library lock. Revisit if a target needs lock-free there.
- **reallocate growth policy** — currently copy-on-grow; an in-place grow into a
  larger same-page region is possible but not worth it until measured.
- **Docs content** — **PAUSED (by request, 2026-06-03)** — pick up later. The
  docs *site* already ships ([.github/workflows/docs.yml](.github/workflows/docs.yml):
  Doxygen → GitHub Pages on push to `master`). **One-time setup still needed:**
  enable Pages (Settings → Pages → Source = "GitHub Actions") so the deploy step
  can publish to <https://luckyneko.github.io/marv/>. What remains is *content*:
  the public headers use plain `//` comments — convert to `///` / `/** @brief …
  */` incrementally so the reference carries prose, and consider `\defgroup`ing
  the API (allocators / views / tracking).

CI matrix shipped: [.github/workflows/ci.yml](.github/workflows/ci.yml) — Linux
gcc-13/14 + clang-17/18 x Debug/Release, ASan/UBSan, TSan, Tier-3, macOS,
Windows 2022/2025, and Android/iOS build-only.
