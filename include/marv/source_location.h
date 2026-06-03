/*
 *  Distributed under the MIT Software License
 *  (See accompanying file LICENSE)
 */

#pragma once

namespace marv
{
	// A lightweight source location captured at a call site. Used by the
	// allocation-tracking tiers to attribute leaks back to where they were
	// allocated. Capture it as a defaulted argument so call sites stay clean:
	//
	//   void* allocate(size_t size, SourceLocation loc = SourceLocation::current());
	//
	// The default is evaluated in the *caller's* translation unit, so it points
	// at the user's line, not this header.
	struct SourceLocation
	{
		const char* file = "";
		const char* function = "";
		int line = 0;

		static constexpr SourceLocation current(
#if defined(__GNUC__) || defined(__clang__) || (defined(_MSC_VER) && _MSC_VER >= 1926)
			const char* file = __builtin_FILE(),
			const char* function = __builtin_FUNCTION(),
			int line = __builtin_LINE()
#else
			const char* file = "",
			const char* function = "",
			int line = 0
#endif
				) noexcept
		{
			SourceLocation loc;
			loc.file = file;
			loc.function = function;
			loc.line = line;
			return loc;
		}
	};
} // namespace marv
