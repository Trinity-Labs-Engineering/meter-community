#pragma once

#include <juce_core/juce_core.h>

namespace meter::log
{

void configureStandardStreams();
void info (const juce::String& message);
void warn (const juce::String& message);
void error (const juce::String& message);

} // namespace meter::log
