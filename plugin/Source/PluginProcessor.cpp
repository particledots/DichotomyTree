#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Parameters.h"

#include <random>

DichotomyAudioProcessor::DichotomyAudioProcessor()
    : AudioProcessor (BusesProperties()),   // a MIDI effect: no audio buses
      apvts (*this, nullptr, "DichotomyTree", DtParams::createLayout())
{
    std::random_device rd;   // a different run of coin tosses every time (Repeatable off)
    engine.setSeed ((uint32_t) rd() ^ (uint32_t) juce::Time::getHighResolutionTicks());
}

bool DichotomyAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet().isDisabled() && layouts.getMainInputChannelSet().isDisabled();
}

// Logic may call these when it stops, resets or rebuilds the plugin. A MIDI effect cannot send MIDI from here, so
// the next block starts by switching off every note the plugin has sent.
void DichotomyAudioProcessor::prepareToPlay (double rate, int)
{
    sampleRate = rate > 0.0 ? rate : 44100.0;
    pendingAllOff = true;
    out.ensureSize (8192);
}
void DichotomyAudioProcessor::releaseResources() { pendingAllOff = true; }
void DichotomyAudioProcessor::reset()            { pendingAllOff = true; }

void DichotomyAudioProcessor::processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer& m)          { process (m, b.getNumSamples(), false); }
void DichotomyAudioProcessor::processBlock (juce::AudioBuffer<double>& b, juce::MidiBuffer& m)         { process (m, b.getNumSamples(), false); }
void DichotomyAudioProcessor::processBlockBypassed (juce::AudioBuffer<float>& b, juce::MidiBuffer& m)  { process (m, b.getNumSamples(), true); }
void DichotomyAudioProcessor::processBlockBypassed (juce::AudioBuffer<double>& b, juce::MidiBuffer& m) { process (m, b.getNumSamples(), true); }

namespace
{
    struct BufferSink final : dichotomy::Sink
    {
        juce::MidiBuffer& buffer;
        int last;
        BufferSink (juce::MidiBuffer& b, int lastSample) : buffer (b), last (lastSample) {}
        void send (int offset, int status, int d1, int d2) override
        {
            buffer.addEvent (juce::MidiMessage (status, d1, d2), juce::jlimit (0, last, offset));
        }
    };
}

dichotomy::Transport DichotomyAudioProcessor::readTransport()
{
    dichotomy::Transport t;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            t.playing = pos->getIsPlaying();
            const auto ppq = pos->getPpqPosition();
            const auto bpm = pos->getBpm();
            if (ppq.hasValue() && bpm.hasValue() && *bpm > 0.0)
            {
                t.havePosition = true;
                t.ppq = *ppq;
                t.ppqPerSample = *bpm / (60.0 * sampleRate);
            }
            if (auto loop = pos->getLoopPoints(); loop.hasValue() && pos->getIsLooping())
            {
                t.looping = true;
                t.loopStart = loop->ppqStart;
                t.loopEnd = loop->ppqEnd;
            }
        }
    return t;
}

// The whole MIDI path. Every event keeps its sample position; nothing is delayed.
//   Note-on   -> a trigger is used up and its outputs go on; any other note passes on unchanged
//   Note-off  -> the note-offs recorded for that key; a key that was not a trigger passes on unchanged
//   Poly AT   -> copied to the key's output notes; otherwise passed on
//   A CV controller is used up. All Notes Off / All Sound Off switch off everything the plugin sent, then pass on.
//   Everything else (other controllers, pitch bend, channel pressure, program changes, ...) passes on, in order.
void DichotomyAudioProcessor::process (juce::MidiBuffer& midi, int numSamples, bool bypassed)
{
    out.clear();
    const int last = juce::jmax (0, numSamples - 1);
    BufferSink sink (out, last);

    if (pendingAllOff.exchange (false))
        engine.allOff (0, sink);

    engine.setSettings (DtParams::read (apvts), 0, sink);
    engine.setTransport (readTransport(), sink);    // a stop switches everything off
    if (bypassed)
        engine.releaseLatched (0, sink);            // nothing could ever release a latched note

    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        const int at = juce::jlimit (0, last, meta.samplePosition);
        const int ch = m.getChannel() - 1;   // 0..15 (0 is never used for channel messages)
        bool pass = true;

        if (m.isNoteOn())   // velocity 1..127 (JUCE counts velocity 0 as a note-off)
        {
            if (bypassed) engine.forgetKey (ch, m.getNoteNumber());
            else pass = ! engine.noteOn (ch, m.getNoteNumber(), m.getVelocity(), at, sink);
        }
        else if (m.isNoteOff())
            pass = ! engine.noteOff (ch, m.getNoteNumber(), m.getVelocity(), at, sink);
        else if (m.isAftertouch())
            pass = bypassed || ! engine.polyPressure (ch, m.getNoteNumber(), m.getAfterTouchValue(), at, sink);
        else if (m.isAllNotesOff() || m.isAllSoundOff())
            engine.allOff (at, sink);
        else if (m.isController())
            pass = bypassed || ! engine.controller (m.getControllerNumber(), m.getControllerValue());

        if (pass) out.addEvent (m, at);
    }
    midi.swapWith (out);

    for (int o = 0; o < dichotomy::kNumOutputs; ++o)
    {
        display.on[o] = engine.outputOn (o);
        display.hits[o] = engine.hits (o);
    }
    for (int g = 0; g < dichotomy::kNumGates; ++g) display.cv[g] = engine.cv (g);
}

void DichotomyAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    if (auto xml = state.createXml())
    {
        xml->setAttribute ("pluginVersion", JucePlugin_VersionString);
        xml->setAttribute ("zoom", zoom.load());
        copyXmlToBinary (*xml, destData);
    }
}

void DichotomyAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            if (xml->hasAttribute ("zoom")) setZoom (xml->getIntAttribute ("zoom"));
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
        }
}

juce::AudioProcessorEditor* DichotomyAudioProcessor::createEditor() { return new DichotomyAudioProcessorEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new DichotomyAudioProcessor(); }
