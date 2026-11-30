/*
  ==============================================================================

    This file contains the basic framework code for a JUCE plugin processor.

  ==============================================================================
*/

#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "SynthVoice.h"
#include "SynthSound.h"
#include <cmath>

//==============================================================================
CSC475SynthesizerAudioProcessor::CSC475SynthesizerAudioProcessor()
#ifndef JucePlugin_PreferredChannelConfigurations
     : AudioProcessor (BusesProperties()
                     #if ! JucePlugin_IsMidiEffect
                       .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                     #endif
                       ), apvts(*this, nullptr, "Parameters", makeParameters())
#endif
{
    synthesizer.addSound(new SynthSound());

    for (int i = 0; i < 16; ++i)
    {
        synthesizer.addVoice(new SynthVoice());
    }

    synthesizer.setNoteStealingEnabled(false);
}

CSC475SynthesizerAudioProcessor::~CSC475SynthesizerAudioProcessor()
{
}

//==============================================================================
const juce::String CSC475SynthesizerAudioProcessor::getName() const
{
    return JucePlugin_Name;
}

bool CSC475SynthesizerAudioProcessor::acceptsMidi() const
{
   #if JucePlugin_WantsMidiInput
    return true;
   #else
    return false;
   #endif
}

bool CSC475SynthesizerAudioProcessor::producesMidi() const
{
   #if JucePlugin_ProducesMidiOutput
    return true;
   #else
    return false;
   #endif
}

bool CSC475SynthesizerAudioProcessor::isMidiEffect() const
{
   #if JucePlugin_IsMidiEffect
    return true;
   #else
    return false;
   #endif
}

double CSC475SynthesizerAudioProcessor::getTailLengthSeconds() const
{
    return 0.0;
}

int CSC475SynthesizerAudioProcessor::getNumPrograms()
{
    return 1;   // NB: some hosts don't cope very well if you tell them there are 0 programs,
                // so this should be at least 1, even if you're not really implementing programs.
}

int CSC475SynthesizerAudioProcessor::getCurrentProgram()
{
    return 0;
}

void CSC475SynthesizerAudioProcessor::setCurrentProgram (int index)
{
}

const juce::String CSC475SynthesizerAudioProcessor::getProgramName (int index)
{
    return {};
}

void CSC475SynthesizerAudioProcessor::changeProgramName (int index, const juce::String& newName)
{
}

//==============================================================================
void CSC475SynthesizerAudioProcessor::prepareToPlay(
                                    
    double sampleRate, int samplesPerBlock)
{
    keyboardState.reset();
    testMidiCycleSample = 0;
    

    smoothedVoiceLevel = 0.0f;

    voiceAnalysisSamples.fill(0.0f);
    voiceFftData.fill(0.0f);
    voiceAnalysisWritePosition = 0;
    voiceCentroidHz = 0.0f;
    inputCentroidHz.store(0.0f);
    smoothedVoiceBrightness = 0.0f;
    voiceSpectralFlatness = 0.0f;
    inputSpectralFlatness.store(0.0f);
    smoothedResonanceBoost = 0.0f;
    hasValidSpectralFlatness = false;
    effectiveResonanceForDisplay.store(
        apvts.getRawParameterValue("FILTERRESONANCE")->load());

    synthesizer.setCurrentPlaybackSampleRate(sampleRate);

    const float manualResonance =
        apvts.getRawParameterValue("FILTERRESONANCE")->load();

    const float effectiveResonance = juce::jlimit(
        1.0f,
        10.0f,
        manualResonance + smoothedResonanceBoost);

    effectiveResonanceForDisplay.store(effectiveResonance);

    for (int i = 0; i < synthesizer.getNumVoices(); ++i)
    {
        if (auto voice = dynamic_cast<SynthVoice*>(synthesizer.getVoice(i)))
        {
            voice->prepareToPlay(
                sampleRate,
                samplesPerBlock,
                getTotalNumOutputChannels());
        }
    }
    
    



}

void CSC475SynthesizerAudioProcessor::releaseResources()
{
    // When playback stops, you can use this as an opportunity to free up any
    // spare memory, etc.
}

#ifndef JucePlugin_PreferredChannelConfigurations
bool CSC475SynthesizerAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
  #if JucePlugin_IsMidiEffect
    juce::ignoreUnused (layouts);
    return true;
  #else
    // This is the place where you check if the layout is supported.
    // In this template code we only support mono or stereo.
    // Some plugin hosts, such as certain GarageBand versions, will only
    // load plugins that support stereo bus layouts.
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::mono()
     && layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;

    const auto inputChannels = layouts.getMainInputChannelSet();

    if (inputChannels != juce::AudioChannelSet::disabled()
     && inputChannels != juce::AudioChannelSet::mono()
     && inputChannels != juce::AudioChannelSet::stereo())
        return false;

    // This checks if the input layout matches the output layout
   #if ! JucePlugin_IsSynth
    if (layouts.getMainOutputChannelSet() != layouts.getMainInputChannelSet())
        return false;
   #endif

    return true;
  #endif
}
#endif

void CSC475SynthesizerAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    auto totalNumInputChannels  = getTotalNumInputChannels();
    auto totalNumOutputChannels = getTotalNumOutputChannels();

    float measuredRms = 0.0f;
    if (totalNumInputChannels > 0 && buffer.getNumSamples() > 0)
    {
        measuredRms = buffer.getRMSLevel(0, 0, buffer.getNumSamples());
    }

    inputRms.store(measuredRms);

    // we smooth the voice before we use it to map to fmDepth

    constexpr float noiseFloorRms = 0.005f;
   // constexpr float centroidNoiseFloorRms = 0.001f;
    // Background noise was passing the low RMS threshold (0.001), causing its
    // spectral centroid to increase the filter cutoff even when I wasn't making noise.
    // I raised the threshold to 0.005 so only louder audio can affect the filter.
    constexpr float centroidNoiseFloorRms = 0.005f;
    constexpr float fullVoiceRms = 0.1f;

    constexpr double smoothingSeconds = 0.05;

    const float targetVoiceLevel = juce::jlimit(0.0f,1.0f,(measuredRms - noiseFloorRms)/ (fullVoiceRms-noiseFloorRms));

    const double blockSeconds = static_cast<double>(buffer.getNumSamples()/ getSampleRate());

    const float smoothingAmount = static_cast<float>(
        1.0 - std::exp(-blockSeconds / smoothingSeconds));

    smoothedVoiceLevel +=
        smoothingAmount * (targetVoiceLevel - smoothedVoiceLevel);

    constexpr float tonalFlatness = 0.03f;
    constexpr float noisyFlatness = 0.12f;
    constexpr float maxResonanceBoost = 2.0f;

    float targetResonanceBoost = 0.0f;

    if (hasValidSpectralFlatness && measuredRms > centroidNoiseFloorRms)
    {
        const float normalizedFlatness = juce::jlimit(
            0.0f,
            1.0f,
            (voiceSpectralFlatness - tonalFlatness)
                / (noisyFlatness - tonalFlatness));

        targetResonanceBoost =
            maxResonanceBoost * (1.0f - normalizedFlatness);
    }

    // Smooth resonance changes over time.
    constexpr double resonanceSmoothingSeconds = 0.12;

    const float resonanceSmoothingAmount =
        static_cast<float>(
            1.0 - std::exp(
                -blockSeconds / resonanceSmoothingSeconds));

    smoothedResonanceBoost += resonanceSmoothingAmount
        * (targetResonanceBoost - smoothedResonanceBoost);

    if (totalNumInputChannels > 0)
    {
        const float* inputSamples = buffer.getReadPointer(0);

        for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
        {
            voiceAnalysisSamples[voiceAnalysisWritePosition] = inputSamples[sample];
            ++voiceAnalysisWritePosition;

            if (voiceAnalysisWritePosition == fftSize)
            {
                voiceFftData.fill(0.0f);

                juce::FloatVectorOperations::copy(
                    voiceFftData.data(),
                    voiceAnalysisSamples.data(),
                    fftSize);

                voiceWindow.multiplyWithWindowingTable(
                    voiceFftData.data(),
                    fftSize);

                voiceFft.performFrequencyOnlyForwardTransform(
                    voiceFftData.data(),
                    true);

                double sumSquares = 0.0;

                for (int sample = 0; sample < fftSize; ++sample)
                {
                    const double value = voiceAnalysisSamples[sample];
                    sumSquares += value * value;
                }

                const double frameRms = std::sqrt(sumSquares / fftSize);


                double weightedFrequencySum = 0.0;
                double magnitudeSum = 0.0;
                double logMagnitudeSum = 0.0;

                const double binWidthHz = getSampleRate()/ fftSize;

                for (int bin = 1; bin <= fftSize / 2; ++bin)
                {
                    const double frequencyHz = bin * binWidthHz;
                    const double magnitude = voiceFftData[bin];

                    weightedFrequencySum += frequencyHz * magnitude;
                    magnitudeSum += magnitude;
                    logMagnitudeSum += std::log(magnitude + 1.0e-12);
                }

                if (frameRms > centroidNoiseFloorRms && magnitudeSum > 0.0)
                {
                    voiceCentroidHz = static_cast<float>(
                        weightedFrequencySum / magnitudeSum);
                }
                else
                {
                    voiceCentroidHz = 0.0f;
                }

                inputCentroidHz.store(voiceCentroidHz);

                if (frameRms > centroidNoiseFloorRms && magnitudeSum > 1.0e-12)
                {
                    const double binCount = static_cast<double>(fftSize / 2);

                    const double geometricMean =
                        std::exp(logMagnitudeSum / binCount);

                    const double arithmeticMean = magnitudeSum / binCount;

                    voiceSpectralFlatness = juce::jlimit(
                        0.0f,
                        1.0f,
                        static_cast<float>(geometricMean / arithmeticMean));

                    hasValidSpectralFlatness = true;
                }
                else
                {
                    voiceSpectralFlatness = 0.0f;
                    hasValidSpectralFlatness = false;
                }

                inputSpectralFlatness.store(voiceSpectralFlatness);




                voiceAnalysisWritePosition = 0;
            }
        }
    }

    constexpr float darkVoiceCentroidHz = 500.0f;
    constexpr float brightVoiceCentroidHz = 4000.0f;
    constexpr double brightnessSmoothingSeconds = 0.05;

    const float targetBrightness =
        voiceCentroidHz > 0.0f && measuredRms > centroidNoiseFloorRms
            ? juce::jlimit(
                0.0f,
                1.0f,
                (voiceCentroidHz - darkVoiceCentroidHz)
                    / (brightVoiceCentroidHz - darkVoiceCentroidHz))
            : 0.0f;

    const float brightnessSmoothingAmount = static_cast<float>(
        1.0 - std::exp(-blockSeconds / brightnessSmoothingSeconds));

    smoothedVoiceBrightness +=
        brightnessSmoothingAmount
            * (targetBrightness - smoothedVoiceBrightness);

    // we are writing the input samples for our waveform display into a buffer so that they can be read

    if (totalNumInputChannels > 0 && buffer.getNumSamples() > 0)
    {
        int start1 = 0;
        int size1 = 0;
        int start2 = 0;
        int size2 = 0;

        waveformFifo.prepareToWrite(buffer.getNumSamples(), start1, size1, start2, size2);

        const float* inputSamples = buffer.getReadPointer(0);

        if (size1 > 0 )
        {
            juce::FloatVectorOperations::copy (waveformSamples.data() + start1, inputSamples, size1);
        }

        if (size2 > 0)
        {
            juce::FloatVectorOperations::copy (
                waveformSamples.data() + start2,
                inputSamples + size1,
                size2);
        }

        waveformFifo.finishedWrite(size1 + size2);
    }

    for (auto i = 0; i < totalNumOutputChannels; ++i)
        buffer.clear (i, 0, buffer.getNumSamples());

    // Calculate the values that live voice control would produce.
    constexpr float voiceAmount = 200.0f;
    constexpr float voiceFilterOctaves = 2.0f;

    const float manualFmDepth =
        apvts.getRawParameterValue("FMDEPTH")->load();

    const float manualFilterFrequency =
        apvts.getRawParameterValue("FILTERFREQUENCY")->load();

    const float manualResonance =
        apvts.getRawParameterValue("FILTERRESONANCE")->load();

    const float liveFmDepth = juce::jlimit(
        0.0f,
        1000.0f,
        manualFmDepth + voiceAmount * smoothedVoiceLevel);

    const float frequencyMultiplier = std::pow(
        2.0f,
        voiceFilterOctaves * smoothedVoiceBrightness);

    const float maximumCutoffHz = juce::jmin(
        20000.0f,
        static_cast<float>(getSampleRate() * 0.45));

    const float liveFilterFrequency = juce::jlimit(
        20.0f,
        maximumCutoffHz,
        manualFilterFrequency * frequencyMultiplier);

    const float liveResonance = juce::jlimit(
        1.0f,
        10.0f,
        manualResonance + smoothedResonanceBoost);

    // Read the button's requested mode once for this audio block.
    const bool shouldCapture = captureRequested.load();

    // Save values only when entering captured mode.
    if (shouldCapture && !captureActive)
    {
        capturedFmDepth = liveFmDepth;
        capturedFilterFrequency = liveFilterFrequency;
        capturedResonance = liveResonance;
    }

    captureActive = shouldCapture;

    // Choose the values that will actually drive the synthesizer.
    const float effectiveFmDepth =
        captureActive ? capturedFmDepth : liveFmDepth;

    const float effectiveFilterFrequency = juce::jlimit(
        20.0f,
        maximumCutoffHz,
        captureActive ? capturedFilterFrequency : liveFilterFrequency);

    const float effectiveResonance =
        captureActive ? capturedResonance : liveResonance;

    // Visual markers show the values actually being used.
    effectiveFmDepthForDisplay.store(effectiveFmDepth);
    effectiveFilterFrequencyForDisplay.store(effectiveFilterFrequency);
    effectiveResonanceForDisplay.store(effectiveResonance);
    captureActiveForDisplay.store(captureActive);

    // Apply the chosen values to every synth voice.
    for (int i = 0; i < synthesizer.getNumVoices(); ++i)
    {
        if (auto* voice =
                dynamic_cast<SynthVoice*>(synthesizer.getVoice(i)))
        {
            auto& attack = *apvts.getRawParameterValue("ATTACK");
            auto& decay = *apvts.getRawParameterValue("DECAY");
            auto& sustain = *apvts.getRawParameterValue("SUSTAIN");
            auto& release = *apvts.getRawParameterValue("RELEASE");

            auto& oscWave = *apvts.getRawParameterValue("OSC1WAVETYPE");
            auto& fmFrequency = *apvts.getRawParameterValue("FMFREQUENCY");

            auto& modAttack = *apvts.getRawParameterValue("MODATTACK");
            auto& modDecay = *apvts.getRawParameterValue("MODDECAY");
            auto& modSustain = *apvts.getRawParameterValue("MODSUSTAIN");
            auto& modRelease = *apvts.getRawParameterValue("MODRELEASE");

            auto& filterType = *apvts.getRawParameterValue("FILTERTYPE");

            voice->getOscillator().setWaveType(
                static_cast<int>(oscWave.load()));

            voice->getOscillator().setFMParameters(
                effectiveFmDepth,
                fmFrequency.load());

            voice->updateAdsr(
                attack.load(), decay.load(),
                sustain.load(), release.load());

            voice->updateFilter(
                static_cast<int>(filterType.load()),
                effectiveFilterFrequency,
                effectiveResonance);

            voice->updateModAdsr(
                modAttack.load(), modDecay.load(),
                modSustain.load(), modRelease.load());
        }
    }
    
    // TEMPORARY TEST: Play middle C every 2 seconds
   #if JUCE_DEBUG
    constexpr bool enableTestMidiNote = false;

    if (enableTestMidiNote && getSampleRate() > 0.0)
    {
        const int cycleSamples =
            static_cast<int>(getSampleRate() * 2.0);

        const int noteLength =
            static_cast<int>(getSampleRate() * 1.25);

        for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
        {
            if (testMidiCycleSample == 0)
            {
                midiMessages.addEvent(
                    juce::MidiMessage::noteOn(1, 60, 0.6f),
                    sample);
            }

            if (testMidiCycleSample == noteLength)
            {
                midiMessages.addEvent(
                    juce::MidiMessage::noteOff(1, 60),
                    sample);
            }

            ++testMidiCycleSample;

            if (testMidiCycleSample >= cycleSamples)
                testMidiCycleSample = 0;
        }
    }
   #endif

    
    keyboardState.processNextMidiBuffer(
        midiMessages,
        0,
        buffer.getNumSamples(),
        true);

    synthesizer.renderNextBlock(buffer, midiMessages, 0, buffer.getNumSamples()); // renders the synths sounds
    
    // Save the synthesized audio for the output waveform display
    if (totalNumOutputChannels > 0 && buffer.getNumSamples() > 0)
    {
        int start1 = 0;
        int size1 = 0;
        int start2 = 0;
        int size2 = 0;

        synthWaveformFifo.prepareToWrite(
            buffer.getNumSamples(), start1, size1, start2, size2);

        const float* outputSamples = buffer.getReadPointer(0);

        if (size1 > 0)
        {
            juce::FloatVectorOperations::copy(
                synthWaveformSamples.data() + start1,
                outputSamples,
                size1);
        }

        if (size2 > 0)
        {
            juce::FloatVectorOperations::copy(
                synthWaveformSamples.data() + start2,
                outputSamples + size1,
                size2);
        }

        synthWaveformFifo.finishedWrite(size1 + size2);
    }


    // we filter here
};

//==============================================================================
bool CSC475SynthesizerAudioProcessor::hasEditor() const
{
    return true; // (change this to false if you choose to not supply an editor)
}

juce::AudioProcessorEditor* CSC475SynthesizerAudioProcessor::createEditor()
{
    return new CSC475SynthesizerAudioProcessorEditor (*this);
}

//==============================================================================
void CSC475SynthesizerAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    // You should use this method to store your parameters in the memory block.
    // You could do that either as raw data, or use the XML or ValueTree classes
    // as intermediaries to make it easy to save and load complex data.
}

void CSC475SynthesizerAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    // You should use this method to restore your parameters from this memory block,
    // whose contents will have been created by the getStateInformation() call.
}

//==============================================================================
// This creates new instances of the plugin..
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new CSC475SynthesizerAudioProcessor();
}

juce::AudioProcessorValueTreeState::ParameterLayout CSC475SynthesizerAudioProcessor::makeParameters()
{

    std::vector<std::unique_ptr<juce::RangedAudioParameter>> parameters;

    parameters.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{"OSC", 1}, "Oscillator",
        juce::StringArray{"Sine", "Saw", "Square"}, 0));

    parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"FMFREQUENCY", 1}, "FM Frequency",
        juce::NormalisableRange<float>{0.0f, 1000.0f, 0.01f, 0.3f}, 0.0f));

    parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"FMDEPTH", 1}, "FM Depth",
        juce::NormalisableRange<float>{0.0f, 1000.0f, 0.01f, 0.3f}, 0.0f));



    parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"ATTACK", 1}, "attack",
        juce::NormalisableRange<float>{0.1f, 1.0f}, 0.1f));

    parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"DECAY", 1}, "decay",
        juce::NormalisableRange<float>{0.1f, 1.0f}, 0.1f));

    parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"SUSTAIN", 1}, "sustain",
        juce::NormalisableRange<float>{0.1f, 1.0f}, 1.0f));

    parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"RELEASE", 1}, "release",
        juce::NormalisableRange<float>{0.1f, 3.0f}, 0.4f));

    parameters.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{"OSC1WAVETYPE", 1}, "Oscillator 1 Wave Type",
        juce::StringArray{"Sin", "Saw", "Square"}, 0));

    // filter adsr

    parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"MODATTACK", 1}, "Mod Attack",
        juce::NormalisableRange<float>{0.1f, 1.0f}, 0.1f));

    parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"MODDECAY", 1}, "Mod Decay",
        juce::NormalisableRange<float>{0.1f, 1.0f}, 0.1f));

    parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"MODSUSTAIN", 1}, "Mod Sustain",
        juce::NormalisableRange<float>{0.1f, 1.0f}, 1.0f));

    parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"MODRELEASE", 1}, "Mod Release",
        juce::NormalisableRange<float>{0.1f, 3.0f}, 0.4f));


    parameters.push_back(std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID{"FILTERTYPE", 1}, "Filter Type",
        juce::StringArray{"Low-Pass", "Band-Pass", "High-Pass"}, 0));

    parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"FILTERFREQUENCY", 1}, "Filter Frequency",
        juce::NormalisableRange<float>{20.0f, 20000.0f, 0.1f, 0.6f}, 200.0f));

    parameters.push_back(std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{"FILTERRESONANCE", 1}, "Filter Resonance",
        juce::NormalisableRange<float>{1.0f, 10.0f, 0.1f}, 1.0f));

    return {parameters.begin(), parameters.end()};}

int CSC475SynthesizerAudioProcessor::readWaveformSamples(float* destination, int maxSamples)
{
    if (destination == nullptr || maxSamples <= 0)
        return 0;

    int start1 = 0;
    int size1 = 0;
    int start2 = 0;
    int size2 = 0;

    waveformFifo.prepareToRead(maxSamples,start1,size1, start2,size2);

    if (size1 > 0)
    {
        juce::FloatVectorOperations::copy(destination, waveformSamples.data() + start1, size1);
    }

    if (size2 > 0)
    {
        juce::FloatVectorOperations::copy (
            destination + size1,
            waveformSamples.data() + start2,
            size2);
    }

    const int samplesRead = size1 + size2;

    waveformFifo.finishedRead(samplesRead);

    return samplesRead;
}


int CSC475SynthesizerAudioProcessor::readSynthWaveformSamples(
    float* destination, int maxSamples)
{
    if (destination == nullptr || maxSamples <= 0)
        return 0;

    int start1 = 0;
    int size1 = 0;
    int start2 = 0;
    int size2 = 0;

    synthWaveformFifo.prepareToRead(
        maxSamples, start1, size1, start2, size2);

    if (size1 > 0)
    {
        juce::FloatVectorOperations::copy(
            destination,
            synthWaveformSamples.data() + start1,
            size1);
    }

    if (size2 > 0)
    {
        juce::FloatVectorOperations::copy(
            destination + size1,
            synthWaveformSamples.data() + start2,
            size2);
    }

    const int samplesRead = size1 + size2;

    synthWaveformFifo.finishedRead(samplesRead);

    return samplesRead;
}
