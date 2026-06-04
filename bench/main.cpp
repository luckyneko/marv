/*
 *  Distributed under the MIT Software License
 *  (See accompanying file LICENSE)
 *
 *  bench-marv — microbenchmarks for the marv allocators against malloc/free.
 *  Build:  cmake -B build -DMARV_BUILD_BENCHMARK=ON && cmake --build build
 *  Run:    ./build/bench-marv            (all)   ./build/bench-marv "[pool]"
 *
 *  Note: build Release (the default) for meaningful numbers — a Debug build
 *  enables Tier-2 tracking, which takes a lock per alloc and dominates timing.
 */

#include <catch2/catch_all.hpp>
#include <cstdlib>
#include <marv/marv.h>
#include <vector>

using namespace marv;

TEST_CASE("Pool vs malloc: single-size alloc/free churn", "[pool][bench]")
{
	Pool pool;

	BENCHMARK("marv::Pool  256B alloc+free")
	{
		void* p = pool.allocate(256);
		pool.deallocate(p);
		return p;
	};

	BENCHMARK("malloc      256B alloc+free")
	{
		void* p = std::malloc(256);
		auto addr = reinterpret_cast<uintptr_t>(p);
		std::free(p);
		return addr;
	};
}

TEST_CASE("Pool vs malloc: batched alloc then free", "[pool][bench]")
{
	constexpr int N = 1000;
	Pool pool;
	std::vector<void*> ptrs(N);

	BENCHMARK("marv::Pool  1000x 128B")
	{
		for (int i = 0; i < N; ++i)
			ptrs[static_cast<size_t>(i)] = pool.allocate(128);
		for (int i = 0; i < N; ++i)
			pool.deallocate(ptrs[static_cast<size_t>(i)]);
		return ptrs[0];
	};

	BENCHMARK("malloc      1000x 128B")
	{
		for (int i = 0; i < N; ++i)
			ptrs[static_cast<size_t>(i)] = std::malloc(128);
		auto addr = reinterpret_cast<uintptr_t>(ptrs[0]);
		for (int i = 0; i < N; ++i)
			std::free(ptrs[static_cast<size_t>(i)]);
		return addr;
	};
}

TEST_CASE("Pool vs malloc: mixed sizes", "[pool][bench]")
{
	constexpr int N = 1000;
	Pool pool;
	std::vector<void*> ptrs(N);
	auto sizeOf = [](int i) -> size_t { return static_cast<size_t>(16 + (i % 32) * 64); };

	BENCHMARK("marv::Pool  mixed")
	{
		for (int i = 0; i < N; ++i)
			ptrs[static_cast<size_t>(i)] = pool.allocate(sizeOf(i));
		for (int i = 0; i < N; ++i)
			pool.deallocate(ptrs[static_cast<size_t>(i)]);
		return ptrs[0];
	};

	BENCHMARK("malloc      mixed")
	{
		for (int i = 0; i < N; ++i)
			ptrs[static_cast<size_t>(i)] = std::malloc(sizeOf(i));
		auto addr = reinterpret_cast<uintptr_t>(ptrs[0]);
		for (int i = 0; i < N; ++i)
			std::free(ptrs[static_cast<size_t>(i)]);
		return addr;
	};
}

TEST_CASE("Arena vs malloc: many small bump allocations", "[arena][bench]")
{
	constexpr int N = 1000;

	BENCHMARK("marv::Arena 1000x 64B + reset")
	{
		Arena arena = makeArena(N * 128, 64);
		void* last = nullptr;
		for (int i = 0; i < N; ++i)
			last = arena.allocate(64);
		arena.reset();
		return last;
	};

	BENCHMARK("malloc      1000x 64B + free")
	{
		std::vector<void*> ptrs(N);
		for (int i = 0; i < N; ++i)
			ptrs[static_cast<size_t>(i)] = std::malloc(64);
		void* last = ptrs[N - 1];
		for (int i = 0; i < N; ++i)
			std::free(ptrs[static_cast<size_t>(i)]);
		return last;
	};
}
