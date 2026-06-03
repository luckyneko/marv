// arena.cpp — the linear Arena for fast scratch / per-frame allocation.
//
// Covers:
//   - marv::makeArena over a malloc-backed buffer
//   - typed create<T>() / destroy<T>()
//   - mark() / rewind() to reclaim a frame's worth of work in O(1)

#include <cstdio>
#include <marv/marv.h>

int main()
{
	marv::Arena arena = marv::makeArena(64 * 1024, 64);

	// Simulate three "frames": each allocates scratch, then rewinds to reuse it.
	int checksum = 0;
	for (int frame = 0; frame < 3; ++frame)
	{
		const marv::Arena::Marker frameStart = arena.mark();

		int* scratch = arena.create<int>(256, frame); // 256 ints, all = frame
		for (int i = 0; i < 256; ++i)
			checksum += scratch[i];

		char* text = arena.allocate<char>(64);
		std::snprintf(text, 64, "frame %d used %zu bytes", frame, arena.used());
		std::printf("%s\n", text);

		arena.destroy(scratch, 256); // run dtors (no-op for int, shown for form)
		arena.rewind(frameStart);    // reclaim everything this frame allocated
	}

	std::printf("checksum=%d, arena used after rewinds=%zu\n", checksum, arena.used());
	// 0*256 + 1*256 + 2*256 = 768; cursor back to 0 after the last rewind.
	return (checksum == 768 && arena.used() == 0) ? 0 : 1;
}
