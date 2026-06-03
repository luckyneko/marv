// pool.cpp — the recycling Pool: allocate, free, observe reuse, read a report.
//
// Covers:
//   - marv::Pool with default config
//   - allocate / deallocate, and the fact that a freed chunk is recycled
//   - reservedBytes staying flat under churn (reuse, not OS round-trips)
//   - PoolReport for per-bucket usage

#include <cstdio>
#include <marv/marv.h>

int main()
{
	marv::Pool pool;

	// A freed allocation is handed straight back on the next request.
	void* a = pool.allocate(200);
	pool.deallocate(a);
	void* b = pool.allocate(200);
	const bool recycled = (a == b);
	std::printf("recycled the freed chunk: %s\n", recycled ? "yes" : "no");
	pool.deallocate(b);

	// Churn a single size class; reserved memory should not grow after warmup.
	for (int i = 0; i < 100000; ++i)
	{
		void* p = pool.allocate(300);
		pool.deallocate(p);
	}
	std::printf("after 100k alloc/free of 300B: reserved=%zu peak=%zu live=%zu\n",
	            pool.reservedBytes(), pool.peakReservedBytes(), pool.liveAllocations());

	// Hold a batch live and print a report.
	void* held[8];
	for (auto& h : held)
		h = pool.allocate(1024);
	marv::PoolReport report = pool.report();
	std::printf("report: activeBytes=%zu reservedBytes=%zu buckets=%zu\n",
	            report.activeBytes, report.reservedBytes, report.buckets.size());
	for (const auto& bucket : report.buckets)
		std::printf("  class %6zuB: live=%zu free=%zu pages=%zu usage=%.2f\n",
		            bucket.allocSize, bucket.liveCount, bucket.freeCount, bucket.pageCount,
		            static_cast<double>(bucket.usage));
	for (auto& h : held)
		pool.deallocate(h);

	const bool clean = (pool.liveAllocations() == 0);
	std::printf("all freed: %s\n", clean ? "yes" : "no");
	return (recycled && clean) ? 0 : 1;
}
