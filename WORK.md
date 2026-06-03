# marv — work backlog

Rolling notebook for cross-session work. [CLAUDE.md](CLAUDE.md) is the
authoritative architecture reference; this file tracks the milestone plan and
follow-on tasks. Completed items drop to `git log` as they ship.

---

## Context

`marv` is a C++17 memory-management library. Its purpose: **reuse allocations to
improve performance**, with **tracking / verification tooling to detect and
locate leaks**. It does *not* override `new`/`delete` (opt-in only for advanced
users). It follows the conventions of the sibling repos [`../multi`](../multi)
(static, vendored, `pub::`/`details::` split, free-function facade → owner
object) and [`../thorax`](../thorax) (no exceptions, ABI discipline,
`version.h.in`, Catch2, Doxygen, Allman/tabs/`-Werror`).

Foundational decisions (locked 2026-06-02):

- **Standalone only** — zero thorax dependency. A thorax memory-service plugin
  is a *later, separate* repo.
- **Static library**, **object-based** primary API. Cross-DSO sharing is the
  future plugin's job (it links marv once, owns one instance, shares the pointer
  via a thorax service) — *not* marv's linkage. So the core must never rely on a
  hidden process-global to be shared; the global facade is single-DSO-only.
- **v1 scope:** bucketed recycling `Pool`; linear `Arena`; refcounted
  `Buffer`/`Block`; `std::allocator` adapter + container aliases.
- **Tiered, compile-time-gated tracking:** Tier 1 always-on cheap; Tier 2
  (debug) call-site capture; Tier 3 (opt-in) guard bytes / traces.
- **Errors:** `nullptr`/asserts on the hot path, no exceptions; simple
  `valid()`/`bool` for config validation (no `Result` dependency).

---

## Milestones

### M0 — Project scaffold &nbsp; ⏳ in progress

CMakeLists + cmake helpers (`addcatch2`, `marv_warnings`, `marv-config.cmake.in`),
`version.h.in`, `config.h`, `.gitignore`, README, Doxyfile, WORK.md, CLAUDE.md.
Static lib `marv` + `marv::marv` alias; `MARV_BUILD_TESTING/BENCHMARK/EXAMPLES`,
`MARV_INSTALL`, `MARV_SANITIZE`. Catch2 harness with a passing version smoke
test. **Done when:** `cmake -B build && cmake --build build && ctest` is green.

### M1 — Foundations

`align.h` (`alignUp`, `isAligned`, `sizeForAlloc`), `details/bits.h` (popcount,
bit-width, is-pow2 — C++17, no `<bit>`), `marv::Block` (refcounted `ptr+size+
deleter`, `BlockPtr`), `marv::Buffer` (offset/size view, `subBuffer`,
`operator[]`, `operator bool`). Tests: alignment maths, refcount lifetime,
sub-buffer bounds.

### M2 — Allocation primitive

`details/chunk.h` (header-prefixed allocation: `{root,data,size,user}` +
`valid()`; `initChunk`/`allocChunk`/`deallocChunk`), `details/freelist.h`
(lock-free Treiber stack of `Chunk*`). Tests: chunk header integrity,
alignment, foreign-pointer rejection, concurrent push/pop.

### M3 — Arena (linear allocator)

`marv::Arena` over a `Buffer`: `allocate<T>(n)`, `allocAndConstruct`,
`destruct`, `mark()`/`rewind(mark)`, alignment, `canAlloc`/`remaining`. Tests:
bump + rewind, alignment honoured, exhaustion returns null.

### M4 — Pool (bucketed recycling allocator) — the centerpiece

`marv::Pool` / `PoolConfig` / `PoolReport`: power-of-two size-class buckets,
page-backed sub-chunks served from the Treiber free list, per-bucket mutex only
for page expansion, oversize pass-through. `allocate(size, align)` /
`deallocate(void*)` / `reallocate(...)`. Tier-1 atomic stats (live / allocated /
peak), `report()`, `flush()` (release empty pages), leak warning on destroy.
Thread-safe. Tests: round-trips across size classes; **recycling proof** (freed
chunk reused, allocated-bytes stable under churn); oversize path; concurrency
stress; report numbers reconcile; deliberate-leak warning fires.

### M5 — std::allocator adapter + facade

`marv::Allocator<T>` (stateful, holds a `Pool*`), `marv::Vector`/`List`/… aliases.
`marv::defaultPool()` settable process-global + `marv::alloc/dealloc/realloc`
free functions (documented single-DSO-only). Tests: `Vector<T>` routes through a
given `Pool` and through the global; allocator equality/rebind.

### M6 — Debug tiers 2 & 3

Tier 2 (debug default): per-allocation registry keyed by pointer capturing
source location (`__builtin_FILE/LINE/FUNCTION` defaults) + optional tag;
`report()` lists outstanding allocations with origin. Tier 3 (opt-in): guard /
canary bytes → double-free + overflow detection; optional stack capture. All
gated by `MARV_TRACK_LEVEL`. Tests: debug build attributes a leak to its source
line; Tier-3 build catches a deliberate overflow / double-free.

### M7 — Benchmarks, examples, docs polish

`bench-marv` vs malloc / `std::allocator` (alloc/free churn, mixed sizes,
multithreaded). `examples/` worked programs. Doc-comment polish on public
headers. Update CLAUDE.md to reflect shipped state.

---

## Deferred / parked

- **`new`/`delete` override** — the advanced opt-in. Slots in as a separate
  header over the facade once a consumer needs it; out of v1 core.
- **Treiber-stack ABA** — start simple; if concurrency stress exposes ABA, add
  tagged pointers or a per-bucket epoch.
- **`reallocate` growth policy** — in-place-grow vs copy; finalised in M4.
- **CI matrix + docs site** — GitHub Actions (macOS/Linux/Windows, sanitizers)
  and Pages publish, mirroring the siblings. Add once the surface settles.
