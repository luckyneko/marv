/*
 *  Distributed under the MIT Software License
 *  (See accompanying file LICENSE)
 */

#pragma once

#include "marv/config.h"

namespace marv
{
	enum class LogLevel
	{
		Info,
		Warn,
		Error
	};

	// A diagnostics sink. marv routes leak warnings and verification failures
	// here. The default writes to stderr.
	using LogHandler = void (*)(LogLevel level, const char* message);

	// Install a custom log sink, or pass nullptr to restore the stderr default.
	// Single-DSO global, deliberately unsynchronised: set it once at startup,
	// before concurrent allocation begins.
	void setLogHandler(LogHandler handler);

	namespace details
	{
		// Emit a preformatted message to the installed sink.
		void logMessage(LogLevel level, const char* message);

		// printf-style emit to the installed sink.
#if defined(__GNUC__) || defined(__clang__)
		__attribute__((format(printf, 2, 3)))
#endif
		void logf(LogLevel level, const char* fmt, ...);
	} // namespace details
} // namespace marv
