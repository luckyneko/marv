/*
 *  Distributed under the MIT Software License
 *  (See accompanying file LICENSE)
 */

#include "marv/details/log.h"

#include <cstdarg>
#include <cstdio>

namespace marv
{
	namespace
	{
		const char* levelTag(LogLevel level)
		{
			switch (level)
			{
				case LogLevel::Info:
					return "marv [info] ";
				case LogLevel::Warn:
					return "marv [warn] ";
				case LogLevel::Error:
					return "marv [error] ";
			}
			return "marv ";
		}

		void defaultHandler(LogLevel level, const char* message)
		{
			std::fprintf(stderr, "%s%s\n", levelTag(level), message);
		}

		// Single-DSO global sink (see setLogHandler contract in log.h).
		LogHandler g_handler = &defaultHandler;
	} // namespace

	void setLogHandler(LogHandler handler)
	{
		g_handler = handler != nullptr ? handler : &defaultHandler;
	}

	namespace details
	{
		void logMessage(LogLevel level, const char* message)
		{
			if (g_handler != nullptr)
				g_handler(level, message);
		}

		void logf(LogLevel level, const char* fmt, ...)
		{
			char buffer[512];
			va_list args;
			va_start(args, fmt);
			std::vsnprintf(buffer, sizeof(buffer), fmt, args);
			va_end(args);
			logMessage(level, buffer);
		}
	} // namespace details
} // namespace marv
