/*
  ==============================================================================

    FilterData.cpp
    Created: 25 Oct 2026 2:52:28pm
    Author:  Christopher Luke Coetzee

  ==============================================================================
*/

#include "FilterData.h"
#include <cmath>


void FilterData::prepareToPlay (double sampleRate, int samplesPerBlock, int numChannels)
{
    filter.reset();
    juce::dsp::ProcessSpec specification;
    specification.maximumBlockSize = samplesPerBlock;
    specification.sampleRate = sampleRate;
    specification.numChannels = numChannels;
    
    filter.prepare(specification);
    maximumCutoffHz = juce::jmin(
        20000.0f,
        static_cast<float>(sampleRate * 0.45));

    baseCutoffHz = juce::jlimit(
        20.0f, maximumCutoffHz, baseCutoffHz);

    filter.setCutoffFrequency(baseCutoffHz);
    isPrepared = true;
}
void FilterData::process(
    juce::AudioBuffer<float>& buffer,
    juce::ADSR& modulationEnvelope)
{
    jassert(isPrepared);

    auto* const* channels = buffer.getArrayOfWritePointers();

    for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
    {
        // Advance the envelope once per audio sample.
        const float envelopeValue =
            modulationEnvelope.getNextSample();

        // Convert envelope height into a frequency multiplier.
        const float multiplier = std::pow(
            2.0f,
            modulationDepthOctaves * envelopeValue);

        const float cutoffHz = juce::jlimit(
            20.0f,
            maximumCutoffHz,
            baseCutoffHz * multiplier);

        filter.setCutoffFrequency(cutoffHz);

        // Both channels use the same envelope value.
        for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        {
            channels[channel][sample] = filter.processSample(
                channel,
                channels[channel][sample]);
        }
    }

    filter.snapToZero();
}
void FilterData::reset()
{
    filter.reset();
}
void FilterData::updateParameters(  int filterType,
                                  float frequency,
                                  float resonance)
{
    switch (filterType)
    {
        case 0:
            filter.setType(
                juce::dsp::StateVariableTPTFilterType::lowpass);
            break;

        case 1:
            filter.setType(
                juce::dsp::StateVariableTPTFilterType::bandpass);
            break;

        case 2:
            filter.setType(
                juce::dsp::StateVariableTPTFilterType::highpass);
            break;

        default:
            jassertfalse;
            break;
    }
    
    baseCutoffHz = juce::jlimit(
        20.0f,
        maximumCutoffHz,
        frequency);

    filter.setResonance(resonance);
}
