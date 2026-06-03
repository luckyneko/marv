/*
 *  Distributed under the MIT Software License
 *  (See accompanying file LICENSE)
 */

#pragma once

#include "marv/config.h"

#if defined(_MSC_VER)
#	include <intrin.h>
#endif

namespace marv
{
	namespace details
	{
		namespace bits
		{
			// Number of set bits in v.
			inline int popcount(uint64_t v)
			{
#if defined(__GNUC__) || defined(__clang__)
				return __builtin_popcountll(v);
#elif defined(_MSC_VER)
				return static_cast<int>(__popcnt64(v));
#else
				int c = 0;
				while (v)
				{
					v &= v - 1;
					++c;
				}
				return c;
#endif
			}

			// Count leading zero bits. Undefined for v == 0 — callers guard.
			inline int countLeadingZeros(uint64_t v)
			{
#if defined(__GNUC__) || defined(__clang__)
				return __builtin_clzll(v);
#elif defined(_MSC_VER)
				unsigned long idx = 0;
				_BitScanReverse64(&idx, v);
				return 63 - static_cast<int>(idx);
#else
				int n = 0;
				for (int i = 63; i >= 0; --i)
				{
					if (v & (uint64_t(1) << i))
						break;
					++n;
				}
				return n;
#endif
			}

			// Bit width: position of the highest set bit + 1.
			//   width(0)=0, width(1)=1, width(2)=2, width(3)=2, width(4)=3, ...
			// For a power of two 2^k this returns k+1, which is what the Pool's
			// size-class bucketing relies on.
			inline int width(uint64_t v)
			{
				return v == 0 ? 0 : 64 - countLeadingZeros(v);
			}

			// True if v is a non-zero power of two.
			inline bool isPow2(uint64_t v)
			{
				return v != 0 && (v & (v - 1)) == 0;
			}
		} // namespace bits
	} // namespace details
} // namespace marv
