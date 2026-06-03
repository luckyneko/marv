/*
 *  Smoke test for `find_package(marv)`: verifies the installed public headers
 *  are usable AND that linking the exported marv::global_new override actually
 *  routes the process's allocations through a marv Pool. Returns non-zero on a
 *  failed check.
 */

#include <cstdio>
#include <marv/marv.h>
#include <vector>

namespace
{
	// Defeat new-expression elision (see test/global_new_main.cpp).
	void* volatile g_sink;
} // namespace

int main()
{
	marv::Pool* pool = marv::defaultPool();
	bool ok = true;

	// Header surface is reachable from the installed package. (Note: makeArena
	// builds a shared_ptr<Block> via operator new, a persistent allocation — so
	// capture the live-count baseline *after* it, not before.)
	marv::Arena arena = marv::makeArena(1024, 64);
	ok = ok && (arena.allocate(64) != nullptr);

	const std::size_t base = pool->liveAllocations();

	// The exported override routes operator new through the pool.
	int* a = new int(7);
	g_sink = a;
	ok = ok && (*a == 7) && (pool->liveAllocations() == base + 1);
	delete a;
	ok = ok && (pool->liveAllocations() == base);

	// Containers too.
	std::vector<int> v;
	for (int i = 0; i < 5000; ++i)
		v.push_back(i);
	ok = ok && (v.size() == 5000) && (pool->liveAllocations() > base);

	std::printf("marv find_package consumer (+ global_new override): %s\n", ok ? "OK" : "FAILED");
	return ok ? 0 : 1;
}
