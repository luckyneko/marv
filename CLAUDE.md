# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with
code in this repository. General working discipline that applies to any agent —
not just Claude — lives in [AGENTS.md](AGENTS.md); the sections below are the
authoritative, project-specific reference and take precedence on anything
marv-specific.

> **Maintenance note.** This document is load-bearing for future contributors
> and for Claude itself. When you change one of the contracts described here —
> the allocator ownership model, the `Chunk` header layout, the tracking-tier
> behaviour, the public API surface, or the build/install layout — update the
> affected section in the same change. Milestone-by-milestone work is tracked in
> [WORK.md](WORK.md).

## Project

`marv` is a C++17 **memory allocation, recycling and verification** library. Its
reason to exist is **performance through allocation reuse**: a recycling pool
that hands freed allocations straight back out instead of returning them to the
OS, plus **tracking / verification tooling** to detect, locate, and help prevent
leaks. It does **not** override global `new`/`delete` — that stays an opt-in for
advanced users.

It is distributed as a **single static library**, designed to be vendored
(`add_subdirectory`) or consumed via `find_package(marv)`. Tests, benchmarks,
and examples only build when marv is the top-level CMake project.

> **Status:** v1 implemented (milestones M0–M8, see `git log`). Shipped:
> `Block`/`Buffer`, the `Chunk` primitive + lock-free `FreeList`, the linear
> `Arena`, the bucketed recycling `Pool`, the `std::allocator` adapter +
> container aliases + free-function facade, the tiered tracking/verification,
> benchmarks + examples, and the opt-in global `new`/`delete` override.
> Validated under ASan/UBSan and TSan.

## Scope & inclusion criteria

marv is a memory library, nothing more. To keep the surface sharp:

> A type belongs in marv only if it allocates, recycles, views, or verifies
> memory.

marv is **standalone** — it has *zero* dependency on the sibling repos. It is
written to be *compatible* with [thorax](../thorax) as a future shared-library
allocation backbone, but that integration is a **separate plugin in another
repo**, built later. Nothing thorax-specific (its `Result`, `log`, service ABI)
belongs here.

## The cross-DSO contract (why the API is shaped the way it is)

marv is static, but it may end up linked into a process that spans shared-library
boundaries. A static library's globals are **duplicated per DSO**: if two DSOs
each static-link marv and each reach a hidden process-global pool, "allocate in
DSO A, free in DSO B" hits *two different pools* and corrupts. marv avoids this
by being **object-based**: the real allocator is an explicit instance you create
and pass around (like `multi::Context`). Cross-DSO sharing is achieved by *one*
DSO owning *one* instance and sharing its pointer — which is exactly what the
future thorax plugin does (link marv once, register the instance as a service).

Consequence for all code here: **never make the core depend on a process-global
to function.** A convenience free-function facade (`marv::alloc`/`dealloc`/
`realloc`) over a *settable* global (`marv::defaultPool()`, multi's `context()`
pattern) exists for single-binary and test ergonomics, but it is documented
**single-DSO-only**. Anything that must work across boundaries takes an explicit
allocator reference.

## Architecture

Layered, public → private. Public API in `marv::`; implementation detail in
`marv::details::`.

### Foundations — `align.h`, `details/bits.h`
Alignment maths (`alignUp`, `isAligned`, `sizeForAlloc` — worst-case size to
place an aligned block) and bit helpers (popcount, bit-width, is-power-of-two),
hand-rolled for C++17 (no `<bit>`).

### `Block` / `Buffer` — `block.h`, `buffer.h`
`Block` owns a `{ptr, size, deleter}` triple and is refcounted via
`BlockPtr = std::shared_ptr<Block>`; its destructor runs the deleter. `Buffer`
is a cheap value-type *view* into a `Block` (offset + size) supporting
`subBuffer(offset, size)`, indexing, and `operator bool`. Sub-buffers share the
parent's refcount, so a slice keeps the backing alive.

### `Chunk` — `details/chunk.h`
The header-prefixed allocation primitive. A `Chunk` header `{signature, base,
payload, bytes, owner, next}` sits immediately *before* its aligned `payload`
pointer (always exactly `sizeof(Chunk)` bytes ahead, so `chunkFromData` recovers
the header from a payload). `valid()` checks the `signature` cookie
(`Chunk::Magic`) — a debug guard, not a classifier for foreign memory (marv only
frees what it allocated). `base` is the malloc base (null on a page sub-chunk,
which is freed with its page); `owner` back-points to the owning `Pool` bucket
(null marks a passthrough chunk for `deallocate`). `allocChunk`/`deallocChunk`
are the malloc-backed bottom layer the `Pool` builds pages from.

### `Arena` — `arena.h`
A single-threaded linear / bump allocator over a `Buffer`. Bumps an aligned
cursor on each `allocate`, supports `allocate<T>(n)` / `allocAndConstruct` /
`destruct`, and `mark()` / `rewind(mark)` to release everything since a marker in
O(1). Out of space → returns `nullptr`. No per-allocation free; the whole arena
is reclaimed (or rewound) at once.

### `Pool` — `pool.h` (the centerpiece)
The bucketed recycling allocator. Power-of-two **size-class buckets**; each
bucket carves large page `Chunk`s into fixed-size sub-chunks served from a
**lock-free Treiber free list** (`std::atomic<Chunk*>`). A per-bucket mutex
guards *only* page expansion, not the hot path. `deallocate` pushes a chunk back
onto its bucket's free list instead of freeing it — that reuse is the whole
point. Allocations larger than the biggest bucket fall through to a direct
(untracked-for-reuse) `Chunk`. Surface: `allocate(size, align)` /
`deallocate(void*)` / `reallocate(...)`, `report()` → `PoolReport`, `flush()`
(release empty pages). Thread-safe. Configured by `PoolConfig`; validated at
construction with `valid()` (no exceptions). On destruction it warns if live
allocations remain (leak detection).

### `Allocator<T>` — `allocator.h`
A stateful, standard-conforming `std::allocator` adapter holding a `Pool*` (so it
is DSO-agnostic and routes to an explicit instance). Container aliases
(`marv::Vector<T>`, …) wire STL containers through marv. Defaults to
`defaultPool()` when constructed without an explicit pool.

### Facade — declared in `facade.h`, implemented in `src/marv.cpp`
Kept out of `pool.h` (which stays purely the `Pool` class) so a class header
carries no global; `allocator.h` includes `facade.h` for its default-pool
fallback and `marv.h` re-exports it.
`marv::defaultPool()` returns a settable process-global `Pool*` (`setDefaultPool`
swaps it; the built-in default is lazily created and **immortal** — constructed
once in static storage and never destroyed, so it stays valid through static
destruction for the `new`/`delete` override). `marv::alloc/dealloc/realloc`
forward to it. **Single-DSO-only** (see the cross-DSO contract above).

### Global `new`/`delete` override — `src/global_new.cpp` (opt-in)
A separate TU (the `marv_global_new` OBJECT library, exposed as `marv::global_new`
both in-tree via an `ALIAS` and to `find_package` consumers via `EXPORT_NAME` —
**not** part of the marv library) that defines the full global `operator new`/
`delete` set to route every allocation through `defaultPool()`. Link it to opt
in; point `defaultPool()` at your chosen pool with `setDefaultPool()` at startup.
**Single-DSO / single-binary** (the override symbols are process-singular, so
`new`/`delete` stay consistent even though the static-lib global is per-DSO).
It exports as an OBJECT library (`OBJECTS DESTINATION`), so linking it pulls the
override objects straight into the consumer — the `install.*` smoke test
([test/consumer](test/consumer)) proves the `find_package` path end to end.

It needs no reentrancy guard or pointer tagging because two invariants hold:
(1) the `Pool` never calls `operator new` itself — its bookkeeping (`m_buckets`,
`Bucket::pages`, the tracker map and object) is malloc-backed via
`details::RawAllocator` / `details::rawNew` (`details/raw_allocator.h`), so
neither the default Pool's lazy construction nor its growth recurses into the
override; and (2) the default Pool is immortal. Every pointer `delete` sees was
produced through the Pool (marv chunk header present), so `deallocate` always
routes it. Allocation failure throws `std::bad_alloc` (nothrow forms return
null); the `new_handler` retry loop is not implemented.

### Tracking tiers — `details/tracking.h`, gated by `MARV_TRACK_LEVEL`
Compile-time tiered so you pay only for what you enable (default 2 in debug, 1
otherwise; override `-DMARV_TRACK_LEVEL=N`):

- **Tier 1 (always-on, cheap):** atomic live / allocated / peak counters,
  per-bucket usage in `report()`, leak-on-shutdown warning.
- **Tier 2 (debug default):** per-allocation registry keyed by pointer capturing
  source location via `__builtin_FILE/LINE/FUNCTION` defaults (so call sites stay
  clean) plus an optional tag; `report()` lists outstanding allocations with
  their origin — *where* the leak came from.
- **Tier 3 (opt-in):** guard / canary bytes around each allocation for
  double-free and overflow detection; optional stack capture.

Diagnostics route through a settable sink (`marv::setLogHandler`, default
stderr) — marv is standalone, so there is no thorax `log` dependency.

## Errors

No exceptions in library code. The allocation hot paths return `nullptr` on
failure and `assert` on programmer error (bad alignment, corrupt chunk).
Fallible *setup* (e.g. `PoolConfig` validation) reports via a `bool` / `valid()`
check, not a `Result` type — marv deliberately avoids pulling in thorax's
`Result` since it is standalone.

## Build & test

In-source builds are blocked by `CMakeLists.txt` — always use a separate
`build/` dir.

```sh
# Configure (Release is the default)
cmake -B build
cmake -B build-asan -DCMAKE_BUILD_TYPE=Debug -DMARV_SANITIZE=ON   # ASan + UBSan

# Build + test
cmake --build build --parallel
ctest --test-dir build --output-on-failure

# Single Catch2 case (ctest sees the "(marv) " prefix; the binary takes the raw name)
./build/test-marv "marv: version header agrees with itself"
./build/test-marv --list-tests
```

CMake options (all default ON when marv is top-level, OFF when consumed via
`add_subdirectory`, except as noted): `MARV_BUILD_TESTING`,
`MARV_BUILD_BENCHMARK`, `MARV_BUILD_EXAMPLES`, `MARV_INSTALL`, and
`MARV_BUILD_DOCS` (default OFF). `MARV_SANITIZE` defaults `OFF` and accepts `OFF`
/ `ON` (= `address,undefined`) / an explicit `-fsanitize` list (Clang/GCC only).
`MARV_TRACK_LEVEL` overrides the tracking tier (1/2/3); empty (default) lets
`config.h` pick 2 in Debug, 1 otherwise. It is propagated PUBLIC so the library
and its tests/benchmarks compile against the same tier — the tier must agree
across the whole build, and is fixed at library-build time (a consumer's own
`NDEBUG`/macros never change `Pool`'s layout or behaviour; see the tracking
note below). Examples are self-validating and registered as `example.*` CTest
cases; benchmarks build a separate `bench-marv` (run Release for real numbers —
Debug enables Tier-2 tracking, whose per-alloc lock dominates timing).

Catch2 v3.14.0 is auto-downloaded into `thirdparty/` by
[cmake/addcatch2.cmake](cmake/addcatch2.cmake) when `find_package(Catch2)` fails.
`thirdparty/` and `build*` are gitignored. Warnings are errors on every
compiler — `-Werror -Wall -Wextra` / `/WX /W4`, centralised in
[cmake/marv_warnings.cmake](cmake/marv_warnings.cmake) via
`marv_set_warnings(<target>)`.

`marv/version.h` is generated from
[include/marv/version.h.in](include/marv/version.h.in) into
`<build>/include/marv/version.h` and installed alongside the static headers.

When `MARV_INSTALL` is on, `ctest` also runs an `install.*` smoke test: it
installs marv into `<build>/test_install_prefix/`, then configures/builds/runs
[test/consumer/](test/consumer/) against it via `find_package(marv)` — exercising
both `marv::marv` and the exported `marv::global_new` override. The install/run
commands use `$<CONFIG>` so the smoke works on multi-config generators (Visual
Studio) as well as single-config (Make/Ninja).

CI lives in [.github/workflows/ci.yml](.github/workflows/ci.yml): Linux
(gcc-13/14, clang-17/18 × Debug/Release), a clang-18 ASan/UBSan job (Debug, so
Tier 2 tracking is live), a clang-18 TSan job (guards the lock-free FreeList/Pool
concurrency), a Tier-3 job (`-DMARV_TRACK_LEVEL=3`, the only one exercising the
guard-byte path), macOS (Apple Clang), Windows (MSVC 2022/2025), and Android/iOS
build-only cross-compiles. The portable test jobs run the full `ctest`
(unit + globalnew + install smoke).

API docs publish via [.github/workflows/docs.yml](.github/workflows/docs.yml)
(Doxygen on the repo-root `Doxyfile` → GitHub Pages, on push to `master`); the
output dir (`build/docs/html`) matches the workflow's upload path. Enabling
Pages (Settings → Pages → Source = "GitHub Actions") is a one-time repo setting.

> **libatomic note.** The lock-free `FreeList` tagged head is a 16-byte
> `std::atomic`; on platforms where that lowers to `__atomic_*_16` calls (GCC/
> Clang on Linux without inline `cmpxchg16b`) the build links `libatomic`
> (`find_library(MARV_LIBATOMIC ...)`, PUBLIC). It's inlined on macOS/AArch64 and
> MSVC, where the library is not found and not needed.

## Layout & conventions

```
include/marv/        public — installed
  marv.h             umbrella (pulls in the whole public surface)
  config.h  version.h.in  source_location.h
  align.h  block.h  buffer.h  arena.h  pool.h  allocator.h  facade.h
  details/           bits.h  chunk.h  freelist.h  log.h  raw_allocator.h  tracking.h
src/                 out-of-line definitions: pool.cpp, tracking.cpp, log.cpp,
                     marv.cpp (facade: defaultPool/alloc/dealloc/realloc)
                     global_new.cpp (opt-in override — its own target, not the lib)
                     (Block/Buffer/Arena/Allocator are header-only)
test/                Catch2 unit tests (test-marv): foundations, chunk, arena,
                     pool, allocator, tracking; plus test-marv-globalnew (the
                     override, a standalone exe — CTest case "globalnew")
test/consumer/       standalone find_package(marv) project for the install.*
                     smoke test (verifies the export, incl. marv::global_new)
bench/               bench-marv (opt-in, vs malloc)
examples/            pool.cpp, arena.cpp, containers.cpp (self-validating)
cmake/               addcatch2, marv_warnings, marv-config.cmake.in
CMakeLists.txt  Doxyfile  README.md  WORK.md  CLAUDE.md  AGENTS.md  LICENSE
```

Public headers live under `include/marv/`; `include/marv/details/` holds
implementation-only headers (still installed, but not the supported surface).

**Style** is enforced by [.clang-format](.clang-format): Allman braces, **tabs
for indent (width 4)**, no column limit, namespace contents indented, pointer-left
(`int* p`), access modifiers offset −4, `#`-directives indented after the hash.
Match the existing files when editing.

**Naming policy** (matches the siblings):

- **Methods / free functions:** camelCase (`allocate`, `subBuffer`,
  `defaultPool`, `setLogHandler`).
- **Private member variables:** `m_` + camelCase (`m_block`, `m_buckets`,
  `m_freeChunks`).
- **Public struct fields:** camelCase, no `m_` (`PoolConfig::pageSize`,
  `PoolReport::activeMemory`).
- **Type names:** PascalCase (`Pool`, `Arena`, `Buffer`, `Chunk`).
- **Enum values:** PascalCase.
- **Macros:** `MARV_` SCREAMING_SNAKE_CASE (`MARV_TRACK_LEVEL`, `MARV_VERSION`).
- **File names:** snake_case; template/impl-only code goes in `<name>.inl`
  alongside `<name>.h` (no `include/marv/detail/` split beyond `details/`).
- **Namespaces:** public `marv::`, internal `marv::details::`.

**Adding a test file** means appending it to the `add_executable(test-marv …)`
source list in [CMakeLists.txt](CMakeLists.txt). **Adding a public header** means
appending it to the library target's header list in the same file.
