/*
 *  Distributed under the MIT Software License
 *  (See accompanying file LICENSE)
 *
 *  Standalone driver for the opt-in global new/delete override
 *  (src/global_new.cpp), which routes all allocations through
 *  marv::defaultPool(). Not a Catch2 test: the override governs the whole
 *  process, so it gets its own isolated executable. Returns non-zero on any
 *  failed check.
 */

#include <cstdint>
#include <cstdio>
#include <marv/marv.h>
#include <memory>
#include <string>
#include <vector>

namespace
{
	// C++ permits the compiler to elide a new-expression's allocation
	// ([expr.new]/10), turning `new int` into a stack slot so operator new is
	// never called. Escaping the pointer through a volatile sink makes the
	// allocation observable, so it actually goes through our override.
	void* volatile g_sink;
	void escape(void* p) { g_sink = p; }
} // namespace

int main()
{
	using namespace marv;
	Pool* pool = defaultPool();

	bool ok = true;
	auto check = [&](bool cond, const char* what) {
		if (!cond)
		{
			std::printf("FAIL: %s\n", what);
			ok = false;
		}
	};

	const std::size_t base = pool->liveAllocations();

	// Scalar new/delete (escaped so it can't be elided).
	int* a = new int(42);
	escape(a);
	check(*a == 42, "new int value");
	check(pool->liveAllocations() == base + 1, "new routed to the pool");
	delete a;
	check(pool->liveAllocations() == base, "delete returned to the pool");

	// Array new/delete.
	int* arr = new int[256];
	escape(arr);
	arr[0] = 1;
	arr[255] = 7;
	check(arr[255] == 7, "new[] usable");
	check(pool->liveAllocations() == base + 1, "new[] routed to the pool");
	delete[] arr;
	check(pool->liveAllocations() == base, "delete[] returned to the pool");

	// Over-aligned new (finer than the pool's base alignment → passthrough path).
	struct alignas(128) Over
	{
		char bytes[128];
	};
	Over* o = new Over();
	escape(o);
	check((reinterpret_cast<std::uintptr_t>(o) % 128) == 0, "over-aligned new honoured");
	check(pool->liveAllocations() == base + 1, "over-aligned new routed to the pool");
	delete o;
	check(pool->liveAllocations() == base, "over-aligned delete returned to the pool");

	// Smart pointers and STL containers route through the override transparently
	// (these heap allocations are not elidable).
	{
		auto p = std::make_unique<double>(3.14);
		check(*p == 3.14, "make_unique through override");

		std::vector<int> v;
		for (int i = 0; i < 10000; ++i)
			v.push_back(i);
		check(v.size() == 10000 && v[9999] == 9999, "vector growth through override");

		std::string s = "marv's override handles std::string's heap buffer once it "
		                "spills past the small-string buffer";
		check(s.size() > 40, "string through override");

		check(pool->liveAllocations() > base, "container storage lives in the pool");
	}
	check(pool->liveAllocations() == base, "containers freed back to the pool");

	std::printf("global new/delete override: %s (pool peak reserved=%zu bytes)\n",
	            ok ? "OK" : "FAILED", pool->peakReservedBytes());
	return ok ? 0 : 1;
}
