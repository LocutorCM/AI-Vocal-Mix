#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"

class AIVocalMixAudioProcessorEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit AIVocalMixAudioProcessorEditor (AIVocalMixAudioProcessor&);
    ~AIVocalMixAudioProcessorEditor() override = default;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class NeonLookAndFeel final : public juce::LookAndFeel_V4
    {
    public:
        NeonLookAndFeel();
        void drawRotarySlider (juce::Graphics&, int, int, int, int, float,
                               float, float, juce::Slider&) override;
    };

    AIVocalMixAudioProcessor& processor;
    NeonLookAndFeel neonLook;
    juce::Label brandLabel, productLabel, statusLabel, promptLabel;
    juce::TextEditor promptEditor;
    juce::TextButton applyButton { "PROMPT MIX" };
    juce::TextButton analyzeButton { "ANALYZE VOICE" };
    void timerCallback() override;
    std::array<juce::Slider, 9> sliders;
    std::array<juce::Label, 9> knobLabels;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, 9> attachments;
    const std::array<const char*, 9> parameterIDs {
        "highpass", "warmth", "presence", "air", "compression",
        "threshold", "reverb", "delay", "output"
    };
    const std::array<const char*, 9> parameterNames {
        "HIGH PASS", "WARMTH", "PRESENCE", "AIR", "COMPRESSION",
        "THRESHOLD", "REVERB", "DELAY", "OUTPUT"
    };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AIVocalMixAudioProcessorEditor)
};
