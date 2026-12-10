// Every control of Dichotomy Tree, as Logic sees it.
//
// IMPORTANT: these ids, their order, ranges and menu lists were fixed in the first build (0.1.0) and must never
// change. Saved projects and automation refer to them. If something must be added one day, add it at the END with a
// higher ParameterID version.

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <dichotomy/Engine.h>

namespace DtParams
{
    struct GateIds { const char *in, *chance, *toggle, *latch, *noteA, *noteB, *cv; };
    extern const GateIds gate[dichotomy::kNumGates];

    inline constexpr const char* sendAs     = "sendAs";
    inline constexpr const char* outChannel = "outChannel";
    inline constexpr const char* repeatable = "repeatable";
    inline constexpr const char* seed       = "seed";

    juce::String noteName (int note);                  // Logic's naming: 60 = C3

    const juce::StringArray& input1Names();            // Any note, C-2 .. G8
    const juce::StringArray& input2Names();            // Same as Gate 1, Any note, C-2 .. G8
    const juce::StringArray& outputNames();            // Off, As played, C-2 .. G8
    const juce::StringArray& cvNames();                // Off, CC 1 .. CC 119
    const juce::StringArray& sendAsNames();            // Note, CC, Both

    juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    // The current values, for the engine.
    dichotomy::Settings read (const juce::AudioProcessorValueTreeState& apvts);
}
