# marv [![CI](https://github.com/luckyneko/marv/actions/workflows/ci.yml/badge.svg?branch=master)](https://github.com/luckyneko/marv/actions/workflows/ci.yml)&nbsp; [![Docs](https://github.com/luckyneko/marv/actions/workflows/docs.yml/badge.svg?branch=master)](https://luckyneko.github.io/marv/)

A C++ Memory Allocation, Recycling and Verification library.

`marv` is a C++17 library whose primary job is **performance through allocation
reuse** — a recycling pool that hands back freed allocations instead of
returning them to the OS — paired with **tracking and verification tooling** to
detect, locate, and help prevent memory leaks. It does *not* hijack global
`new`/`delete`; that remains an opt-in for advanced users.

## Status

v1 implemented: the `Pool`, `Arena`, `Buffer`/`Block`, the `std::allocator`
adapter + facade, and the tiered tracking are all in place, with benchmarks and
examples, validated under ASan/UBSan and TSan. The backlog and remaining ideas
are in [WORK.md](WORK.md); the architecture and conventions live in
[CLAUDE.md](CLAUDE.md).

## What's in the box (target v1)

- **`marv::Pool`** — a bucketed recycling allocator. Power-of-two size classes,
  page-backed free lists, oversize pass-through, live/peak/total stats, usage
  reports, and leak detection on shutdown.
- **`marv::Arena`** — a linear / bump allocator over a buffer, with mark/rewind
  for fast scratch and frame allocation.
- **`marv::Buffer` / `marv::Block`** — refcounted, sliceable shared buffers.
- **`marv::Allocator<T>`** + container aliases (`marv::Vector`, …) — route any
  STL container through a `marv` allocator.
- **Tiered tracking** — cheap always-on counters; debug-build call-site capture
  that points leaks back to source; opt-in guard bytes for double-free /
  overflow detection.
- **Opt-in global `new`/`delete` override** — link `marv::global_new` to route
  the whole process's allocations through a marv `Pool`. Off by default.

## Design notes

`marv` is a **static library** with an **object-based** API: you create an
allocator instance and pass it around (a convenience free-function facade over a
settable global exists for single-binary use). It is deliberately DSO-agnostic
so it can later back a shared allocation system across library boundaries (e.g.
fronted by a [thorax](../thorax) plugin) without changing its core.

## Build

```sh
cmake -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

In-source builds are blocked — always use a separate `build/` directory.
Warnings are errors on every supported compiler.

## License

MIT — see [LICENSE](LICENSE).
