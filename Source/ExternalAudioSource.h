#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

namespace arcblue
{
/**
    Extra audio that is mixed into the processor input *before* the EQ (the standalone's media deck).
    addAudio() is called on the audio thread and must be real-time safe (no locks, no allocation).
*/
struct ExternalAudioSource
{
    virtual ~ExternalAudioSource() = default;
    virtual void addAudio (juce::AudioBuffer<float>& buffer, int numChannels, int numSamples) noexcept = 0;
};

/**
    Receives the final output (after EQ, master and the limiter), e.g. the standalone's recorder.
    Called on the audio thread: must be real-time safe.
*/
struct ExternalAudioSink
{
    virtual ~ExternalAudioSink() = default;
    virtual void outputAudio (const juce::AudioBuffer<float>& buffer, int numChannels, int numSamples) noexcept = 0;
};

} // namespace arcblue
