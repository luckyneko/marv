/*
 *  Distributed under the MIT Software License
 *  (See accompanying file LICENSE)
 */

#pragma once

#include <cstddef>
#include <cstdint>

// MARV_TRACK_LEVEL — compile-time tracking / debug tier. See CLAUDE.md
// "Tracking tiers" for the full contract:
//   1 — always-on counters + per-bucket reports + leak-on-shutdown (cheap)
//   2 — + per-allocation call-site / tag capture (locate where leaks come from)
//   3 — + guard bytes (double-free / overflow) + optional stack traces
// Default: 2 in debug builds, 1 otherwise. Override with -DMARV_TRACK_LEVEL=N.
#if !defined(MARV_TRACK_LEVEL)
#	if defined(NDEBUG)
#		define MARV_TRACK_LEVEL 1
#	else
#		define MARV_TRACK_LEVEL 2
#	endif
#endif
