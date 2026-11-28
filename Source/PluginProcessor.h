#pragma once
#include <JuceHeader.h>
#include <array>
#include <vector>

class AIVocalMixAudioProcessor final : public juce::AudioProcessor
{
public:
    AIVocalMixAudioProcessor();
    ~AIVocalMixAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 4.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void applyPrompt (const juce::String& prompt);
    juce::AudioProcessorValueTreeState& getParameters() noexcept { return parameters; }

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

private:
    juce::AudioProcessorValueTreeState parameters;
    std::array<juce::dsp::IIR::Filter<float>, 2> highPass;
    std::array<juce::dsp::IIR::Filter<float>, 2> warmth;
    std::array<juce::dsp::IIR::Filter<float>, 2> presence;
    std::array<juce::dsp::IIR::Filter<float>, 2> air;
    std::array<juce::dsp::Compressor<float>, 2> compressors;
    juce::dsp::Reverb reverb;
    std::array<std::vector<float>, 2> delayMemory;
    std::array<size_t, 2> delayWritePosition { 0, 0 };
    double currentSampleRate = 44100.0;
    void updateFilters();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AIVocalMixAudioProcessor)
};
