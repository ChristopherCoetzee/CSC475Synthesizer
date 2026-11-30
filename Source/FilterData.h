/*
  ==============================================================================

    FilterData.h
    Created: 25 Oct 2026 2:52:28pm
    Author:  Christopher Luke Coetzee

  ==============================================================================
*/
#pragma once

#include <JuceHeader.h>

class FilterData
{
public:
    void prepareToPlay(
        double sampleRate,
        int samplesPerBlock,
        int numChannels);

    void process(
        juce::AudioBuffer<float>& buffer,
        juce::ADSR& modulationEnvelope);

    void reset();

    void updateParameters(
        int filterType,
        float frequency,
        float resonance);

private:
    juce::dsp::StateVariableTPTFilter<float> filter;

    float baseCutoffHz { 200.0f };
    float maximumCutoffHz { 20000.0f };

    static constexpr float modulationDepthOctaves = 2.0f;

    bool isPrepared { false };
};
