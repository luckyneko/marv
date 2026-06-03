/*
 *  Distributed under the MIT Software License
 *  (See accompanying file LICENSE)
 */

#include <catch2/catch_all.hpp>
#include <marv/marv.h>
#include <string>

// ---------------------------------------------------------------------------
// Scaffold smoke test. Real coverage (Block/Buffer, Chunk, Arena, Pool, the
// allocator adapter, and the tracking tiers) lands alongside each milestone.
// ---------------------------------------------------------------------------

TEST_CASE("marv: version header agrees with itself")
{
	// Macros and inline-constexpr accessors must report the same numbers, the
	// string must format as M.N.P, and the encoded MARV_VERSION must equal the
	// formula advertised in the header so `#if MARV_VERSION >= 10203` works.
	CHECK(marv::version_major == MARV_VERSION_MAJOR);
	CHECK(marv::version_minor == MARV_VERSION_MINOR);
	CHECK(marv::version_patch == MARV_VERSION_PATCH);

	const std::string expected = std::to_string(MARV_VERSION_MAJOR) + "." +
	                             std::to_string(MARV_VERSION_MINOR) + "." +
	                             std::to_string(MARV_VERSION_PATCH);
	CHECK(expected == marv::version_string);
	CHECK(MARV_VERSION == MARV_VERSION_MAJOR * 10000 + MARV_VERSION_MINOR * 100 + MARV_VERSION_PATCH);
}
