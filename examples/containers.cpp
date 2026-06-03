// containers.cpp — route STL containers and the free-function facade through marv.
//
// Covers:
//   - marv::Allocator<T> binding a container to a specific Pool
//   - marv::Vector / marv::String aliases
//   - the marv::alloc / marv::dealloc facade over the default Pool

#include <cstdio>
#include <marv/marv.h>
#include <numeric>

int main()
{
	marv::Pool pool;

	// A vector whose heap buffer lives in our Pool.
	marv::Vector<int> values{marv::Allocator<int>(&pool)};
	for (int i = 1; i <= 100; ++i)
		values.push_back(i);
	const long long sum = std::accumulate(values.begin(), values.end(), 0LL);
	std::printf("sum 1..100 = %lld (vector buffer in pool, live allocs=%zu)\n",
	            sum, pool.liveAllocations());

	// A string through the same pool.
	marv::String greeting{marv::Allocator<char>(&pool)};
	greeting = "allocated by ";
	greeting += "marv";
	std::printf("%s\n", greeting.c_str());

	// The free-function facade over the process default Pool.
	void* raw = marv::alloc(1024);
	std::printf("facade alloc 1024B -> %s\n", raw != nullptr ? "ok" : "failed");
	marv::dealloc(raw);

	return (sum == 5050 && raw != nullptr) ? 0 : 1;
}
