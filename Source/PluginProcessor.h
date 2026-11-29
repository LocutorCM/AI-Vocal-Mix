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
    void startVoiceAnalysis() noexcept;
    bool isVoiceAnalysisComplete() const noexcept { return analysisComplete.load(); }
    void applyVoiceAnalysis();
    juce::AudioProcessorValueTreeState& getParameters() noexcept { return parameters; }

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

private:
    juce::AudioProcessorValueTreeState parameters;
    struct Biquad
    {
        float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
        float z1 = 0.0f, z2 = 0.0f;
        void set (float nb0, float nb1, float nb2, float a0, float na1, float na2) noexcept;
        float process (float input) noexcept;
        void reset() noexcept { z1 = z2 = 0.0f; }
    };
    std::array<Biquad, 2> highPass;
    std::array<Biquad, 2> warmth;
    std::array<Biquad, 2> presence;
    std::array<Biquad, 2> air;
    std::array<juce::dsp::Compressor<float>, 2> compressors;
    std::array<float, 2> compressorEnvelope { 0.0f, 0.0f };
    juce::dsp::Reverb reverb;
    std::array<std::vector<float>, 2> delayMemory;
    std::array<size_t, 2> delayWritePosition { 0, 0 };
    double currentSampleRate = 44100.0;
    std::atomic<int> analysisSamplesRemaining { 0 };
    std::atomic<bool> analysisComplete { false };
    std::atomic<double> analysisTotalEnergy { 0.0 }, analysisLowEnergy { 0.0 }, analysisMidEnergy { 0.0 }, analysisHighEnergy { 0.0 };
    std::array<float, 2> analysisLowState { 0.0f, 0.0f }, analysisBodyState { 0.0f, 0.0f };
    void updateFilters();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AIVocalMixAudioProcessor)
};
