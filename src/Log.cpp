#include "Log.h"

#include <iostream>
#include <mutex>

namespace meter::log
{

namespace
{
std::mutex& logMutex()
{
    static std::mutex mutex;
    return mutex;
}

void writeLine (std::ostream& stream,
                const char* level,
                const juce::String& message)
{
    const auto timestamp = juce::Time::getCurrentTime().toISO8601 (true);
    const auto line = "[" + timestamp + "][" + juce::String (level) + "] " + message;

    std::lock_guard<std::mutex> lock (logMutex());
    stream << line << '\n';
    stream.flush();
}
}

void configureStandardStreams()
{
    std::cout.setf (std::ios::unitbuf);
    std::cerr.setf (std::ios::unitbuf);
}

void info (const juce::String& message)
{
    writeLine (std::cout, "info", message);
}

void warn (const juce::String& message)
{
    writeLine (std::cout, "warn", message);
}

void error (const juce::String& message)
{
    writeLine (std::cerr, "error", message);
}

} // namespace meter::log
