#pragma once
#include <JuceHeader.h>

/** UTF-8 string literal for UI text with accents: "Música"_u */
inline juce::String operator""_u (const char* text, size_t length)
{
    return juce::String::fromUTF8 (text, (int) length);
}
