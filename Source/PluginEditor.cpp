#include "PluginEditor.h"

AIVocalMixAudioProcessorEditor::NeonLookAndFeel::NeonLookAndFeel()
{
    setColour (juce::Slider::rotarySliderFillColourId, juce::Colour (0xff65e6ff));
    setColour (juce::Slider::rotarySliderOutlineColourId, juce::Colour (0xff29364b));
    setColour (juce::Slider::thumbColourId, juce::Colours::white);
    setColour (juce::Label::textColourId, juce::Colour (0xffa9b8ca));
}

void AIVocalMixAudioProcessorEditor::NeonLookAndFeel::drawRotarySlider (
    juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
    float startAngle, float endAngle, juce::Slider&)
{
    auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height).reduced (9.0f);
    const auto diameter = juce::jmin (bounds.getWidth(), bounds.getHeight());
    bounds = bounds.withSizeKeepingCentre (diameter, diameter);
    const auto radius = diameter * 0.5f;
    const auto centre = bounds.getCentre();
    const auto angle = startAngle + sliderPos * (endAngle - startAngle);

    g.setColour (juce::Colour (0xff111b2a));
    g.fillEllipse (bounds);
    g.setColour (juce::Colour (0xff29384e));
    g.drawEllipse (bounds, 5.0f);
    juce::Path arc;
    arc.addCentredArc (centre.x, centre.y, radius - 5.0f, radius - 5.0f, 0.0f,
                       startAngle, endAngle, true);
    g.setColour (juce::Colour (0xff25354a));
    g.strokePath (arc, juce::PathStrokeType (4.0f));
    juce::Path valueArc;
    valueArc.addCentredArc (centre.x, centre.y, radius - 5.0f, radius - 5.0f, 0.0f,
                            startAngle, angle, true);
    g.setColour (juce::Colour (0xff65e6ff));
    g.strokePath (valueArc, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    juce::Path pointer;
    pointer.addRoundedRectangle (-1.5f, -radius + 11.0f, 3.0f, 13.0f, 1.5f);
    g.setColour (juce::Colours::white);
    g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (centre.x, centre.y));
    g.setColour (juce::Colour (0xff65e6ff).withAlpha (0.12f));
    g.fillEllipse (bounds.reduced (radius * 0.31f));
}

AIVocalMixAudioProcessorEditor::AIVocalMixAudioProcessorEditor (AIVocalMixAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    setLookAndFeel (&neonLook);
    setSize (980, 660);

    brandLabel.setText ("EC  /  AUDIO", juce::dontSendNotification);
    brandLabel.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
    brandLabel.setColour (juce::Label::textColourId, juce::Colour (0xff65e6ff));
    addAndMakeVisible (brandLabel);

    productLabel.setText ("AI VOCAL MIX", juce::dontSendNotification);
    productLabel.setFont (juce::Font (juce::FontOptions (29.0f, juce::Font::bold)));
    productLabel.setColour (juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible (productLabel);

    statusLabel.setText ("LOCAL VOCAL ENGINE  •  UNIVERSAL AUDIO", juce::dontSendNotification);
    statusLabel.setFont (juce::Font (juce::FontOptions (11.0f)));
    statusLabel.setColour (juce::Label::textColourId, juce::Colour (0xff71869f));
    addAndMakeVisible (statusLabel);

    promptLabel.setText ("DESCRIBE YOUR SOUND", juce::dontSendNotification);
    promptLabel.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    promptLabel.setColour (juce::Label::textColourId, juce::Colour (0xffa9b8ca));
    addAndMakeVisible (promptLabel);

    promptEditor.setMultiLine (false);
    promptEditor.setReturnKeyStartsNewLine (false);
    promptEditor.setTextToShowWhenEmpty ("e.g. Warm, intimate vocal with more air and gentle compression...", juce::Colour (0xff64758b));
    promptEditor.setColour (juce::TextEditor::backgroundColourId, juce::Colour (0xff0d1624));
    promptEditor.setColour (juce::TextEditor::textColourId, juce::Colours::white);
    promptEditor.setColour (juce::TextEditor::outlineColourId, juce::Colour (0xff263a52));
    promptEditor.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (0xff65e6ff));
    addAndMakeVisible (promptEditor);

    applyButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff17647b));
    applyButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff238da5));
    applyButton.setColour (juce::TextButton::textColourOffId, juce::Colours::white);
    applyButton.onClick = [this]
    {
        processor.applyPrompt (promptEditor.getText());
        statusLabel.setText ("MIX PROFILE APPLIED  •  FINE-TUNE BELOW", juce::dontSendNotification);
    };
    addAndMakeVisible (applyButton);

    analyzeButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff164b61));
    analyzeButton.setColour (juce::TextButton::textColourOffId, juce::Colours::white);
    analyzeButton.onClick = [this]
    {
        processor.startVoiceAnalysis();
        statusLabel.setText ("LISTENING... PLAY 4 SECONDS OF YOUR VOCAL", juce::dontSendNotification);
        analyzeButton.setEnabled (false);
    };
    addAndMakeVisible (analyzeButton);
    startTimerHz (10);

    auto& state = processor.getParameters();
    for (size_t i = 0; i < sliders.size(); ++i)
    {
        auto& slider = sliders[i];
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 76, 20);
        slider.setColour (juce::Slider::textBoxTextColourId, juce::Colours::white);
        slider.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (0xff101b2a));
        slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colour (0xff263a52));
        addAndMakeVisible (slider);
        knobLabels[i].setText (parameterNames[i], juce::dontSendNotification);
        knobLabels[i].setJustificationType (juce::Justification::centred);
        knobLabels[i].setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
        knobLabels[i].setColour (juce::Label::textColourId, juce::Colour (0xff9aacc1));
        addAndMakeVisible (knobLabels[i]);
        attachments[i] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            state, parameterIDs[i], slider);
    }
}

void AIVocalMixAudioProcessorEditor::timerCallback()\n{\n    if (processor.isVoiceAnalysisComplete() && ! analyzeButton.isEnabled())\n    {\n        processor.applyVoiceAnalysis();\n        analyzeButton.setEnabled (true);\n        statusLabel.setText (\"VOICE ANALYZED  •  ADAPTIVE MIX APPLIED\", juce::dontSendNotification);\n    }\n}\n\nvoid AIVocalMixAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff080e18));
    juce::ColourGradient bg (juce::Colour (0xff111d2d), 0.0f, 0.0f,
                             juce::Colour (0xff080e18), (float) getWidth(), (float) getHeight(), false);
    g.setGradientFill (bg);
    g.fillRect (getLocalBounds());

    g.setColour (juce::Colour (0xff65e6ff).withAlpha (0.08f));
    g.fillEllipse (getWidth() - 230.0f, -180.0f, 390.0f, 390.0f);
    g.setColour (juce::Colour (0xff263a52));
    g.drawRoundedRectangle (juce::Rectangle<float> (22.0f, 108.0f, (float) getWidth() - 44.0f, 112.0f), 14.0f, 1.0f);
    g.drawRoundedRectangle (juce::Rectangle<float> (22.0f, 238.0f, (float) getWidth() - 44.0f, 398.0f), 14.0f, 1.0f);

    g.setColour (juce::Colour (0xff65e6ff).withAlpha (0.7f));
    g.fillRoundedRectangle (22.0f, 108.0f, 3.0f, 112.0f, 1.5f);
    g.setColour (juce::Colour (0xff8297b0).withAlpha (0.12f));
    for (int i = 0; i < 18; ++i)
        g.drawVerticalLine (35 + i * 54, 250.0f, 625.0f);
}

void AIVocalMixAudioProcessorEditor::resized()
{
    brandLabel.setBounds (28, 17, 160, 22);
    productLabel.setBounds (26, 38, 330, 46);
    statusLabel.setBounds (30, 78, 400, 18);

    promptLabel.setBounds (42, 120, 220, 18);
    promptEditor.setBounds (42, 145, getWidth() - 450, 48);
    analyzeButton.setBounds (getWidth() - 400, 145, 180, 48);
    applyButton.setBounds (getWidth() - 210, 145, 168, 48);

    const int panelX = 36;
    const int panelY = 250;
    const int cellW = (getWidth() - 72) / 3;
    const int cellH = 124;
    for (size_t i = 0; i < sliders.size(); ++i)
    {
        const int col = static_cast<int> (i % 3);
        const int row = static_cast<int> (i / 3);
        const int x = panelX + col * cellW;
        const int y = panelY + row * cellH;
        knobLabels[i].setBounds (x + 8, y, cellW - 16, 18);
        sliders[i].setBounds (x + (cellW - 108) / 2, y + 18, 108, 104);
    }
}
