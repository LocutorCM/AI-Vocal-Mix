#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    constexpr auto hpId = "highpass";
    constexpr auto warmthId = "warmth";
    constexpr auto presenceId = "presence";
    constexpr auto airId = "air";
    constexpr auto compId = "compression";
    constexpr auto thresholdId = "threshold";
    constexpr auto reverbId = "reverb";
    constexpr auto delayId = "delay";
    constexpr auto outputId = "output";
    constexpr auto bypassId = "bypass";

    float valueOf (juce::AudioProcessorValueTreeState& state, const char* id)
    {
        if (auto* value = state.getRawParameterValue (id))
            return value->load();
        return 0.0f;
    }
}

AIVocalMixAudioProcessor::AIVocalMixAudioProcessor()
    : AudioProcessor (BusesProperties()
        .withInput ("Input", juce::AudioChannelSet::stereo(), true)
        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, "EC_AUDIO_STATE", createParameterLayout())
{
}

juce::AudioProcessorValueTreeState::ParameterLayout AIVocalMixAudioProcessor::createParameterLayout()
{
    using APF = juce::AudioParameterFloat;
    using R = juce::NormalisableRange<float>;
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
    p.push_back (std::make_unique<APF> (hpId, "High Pass", R (20.0f, 250.0f, 1.0f), 75.0f, " Hz"));
    p.push_back (std::make_unique<APF> (warmthId, "Warmth", R (-12.0f, 12.0f, 0.1f), 0.0f, " dB"));
    p.push_back (std::make_unique<APF> (presenceId, "Presence", R (-12.0f, 12.0f, 0.1f), 1.5f, " dB"));
    p.push_back (std::make_unique<APF> (airId, "Air", R (0.0f, 12.0f, 0.1f), 1.0f, " dB"));
    p.push_back (std::make_unique<APF> (compId, "Compression", R (1.0f, 20.0f, 0.1f), 3.0f, " :1"));
    p.push_back (std::make_unique<APF> (thresholdId, "Threshold", R (-36.0f, 0.0f, 0.1f), -18.0f, " dB"));
    p.push_back (std::make_unique<APF> (reverbId, "Reverb", R (0.0f, 100.0f, 0.1f), 8.0f, " %"));
    p.push_back (std::make_unique<APF> (delayId, "Delay", R (0.0f, 100.0f, 0.1f), 0.0f, " %"));
    p.push_back (std::make_unique<APF> (outputId, "Output", R (-18.0f, 12.0f, 0.1f), 0.0f, " dB"));
    p.push_back (std::make_unique<juce::AudioParameterBool> (bypassId, "Bypass", false));
    return { p.begin(), p.end() };
}

bool AIVocalMixAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto mainIn = layouts.getMainInputChannelSet();
    const auto mainOut = layouts.getMainOutputChannelSet();
    return mainIn == mainOut && (mainOut == juce::AudioChannelSet::mono() || mainOut == juce::AudioChannelSet::stereo());
}

void AIVocalMixAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    juce::dsp::ProcessSpec spec { sampleRate, static_cast<juce::uint32> (samplesPerBlock), 1 };
    for (int ch = 0; ch < 2; ++ch)
    {
        highPass[(size_t) ch].reset();
        warmth[(size_t) ch].reset();
        presence[(size_t) ch].reset();
        air[(size_t) ch].reset();
        highPass[(size_t) ch].prepare (spec);
        warmth[(size_t) ch].prepare (spec);
        presence[(size_t) ch].prepare (spec);
        air[(size_t) ch].prepare (spec);
        compressors[(size_t) ch].prepare (spec);
        delayMemory[(size_t) ch].assign (static_cast<size_t> (sampleRate * 1.5), 0.0f);
        delayWritePosition[(size_t) ch] = 0;
    }
    reverb.reset();
    updateFilters();
}

void AIVocalMixAudioProcessor::releaseResources()
{
    reverb.reset();
    for (auto& channel : delayMemory)
        channel.clear();
}

void AIVocalMixAudioProcessor::updateFilters()
{
    const auto hp = valueOf (parameters, hpId);
    const auto low = valueOf (parameters, warmthId);
    const auto mid = valueOf (parameters, presenceId);
    const auto high = valueOf (parameters, airId);
    auto hpCoeffs = juce::dsp::IIR::Coefficients<float>::makeHighPass (currentSampleRate, hp);
    auto lowCoeffs = juce::dsp::IIR::Coefficients<float>::makePeakFilter (currentSampleRate, 180.0f, 0.8f, juce::Decibels::decibelsToGain (low));
    auto midCoeffs = juce::dsp::IIR::Coefficients<float>::makePeakFilter (currentSampleRate, 4200.0f, 0.9f, juce::Decibels::decibelsToGain (mid));
    auto airCoeffs = juce::dsp::IIR::Coefficients<float>::makeHighShelf (currentSampleRate, 11000.0f, 0.7f, juce::Decibels::decibelsToGain (high));
    for (int ch = 0; ch < 2; ++ch)
    {
        highPass[(size_t) ch].coefficients = hpCoeffs;
        warmth[(size_t) ch].coefficients = lowCoeffs;
        presence[(size_t) ch].coefficients = midCoeffs;
        air[(size_t) ch].coefficients = airCoeffs;
    }
}

void AIVocalMixAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const auto totalIn = getTotalNumInputChannels();
    const auto totalOut = getTotalNumOutputChannels();
    for (int ch = totalIn; ch < totalOut; ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());

    if (valueOf (parameters, bypassId) > 0.5f)
        return;

    updateFilters();
    const auto ratio = valueOf (parameters, compId);
    const auto threshold = valueOf (parameters, thresholdId);
    const auto reverbAmount = valueOf (parameters, reverbId) / 100.0f;
    const auto delayAmount = valueOf (parameters, delayId) / 100.0f;
    const auto outputGain = juce::Decibels::decibelsToGain (valueOf (parameters, outputId));
    const auto delaySamples = juce::jlimit (1, static_cast<int> (currentSampleRate * 1.4),
        static_cast<int> (currentSampleRate * 0.28));

    juce::dsp::Reverb::Parameters rv;
    rv.roomSize = 0.42f;
    rv.damping = 0.58f;
    rv.wetLevel = reverbAmount * 0.32f;
    rv.dryLevel = 1.0f - reverbAmount * 0.18f;
    rv.width = 1.0f;
    rv.freezeMode = 0.0f;
    reverb.setParameters (rv);

    for (int ch = 0; ch < juce::jmin (2, buffer.getNumChannels()); ++ch)
    {
        auto* data = buffer.getWritePointer (ch);
        auto& hp = highPass[(size_t) ch];
        auto& lo = warmth[(size_t) ch];
        auto& pr = presence[(size_t) ch];
        auto& hi = air[(size_t) ch];
        auto& comp = compressors[(size_t) ch];
        comp.setThreshold (threshold);
        comp.setRatio (ratio);
        comp.setAttack (12.0f);
        comp.setRelease (95.0f);

        auto& memory = delayMemory[(size_t) ch];
        auto& write = delayWritePosition[(size_t) ch];
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            auto x = data[i];
            x = hp.processSample (x);
            x = lo.processSample (x);
            x = pr.processSample (x);
            x = hi.processSample (x);
            x = comp.processSample (x);
            if (! memory.empty())
            {
                const auto read = (write + memory.size() - static_cast<size_t> (delaySamples)) % memory.size();
                const auto delayed = memory[read];
                memory[write] = x + delayed * 0.18f;
                write = (write + 1) % memory.size();
                x += delayed * delayAmount * 0.55f;
            }
            data[i] = x * outputGain;
        }
    }

    if (buffer.getNumChannels() >= 2 && reverbAmount > 0.0001f)
        reverb.processStereo (buffer.getWritePointer (0), buffer.getWritePointer (1), buffer.getNumSamples());
    else if (buffer.getNumChannels() == 1 && reverbAmount > 0.0001f)
        reverb.processMono (buffer.getWritePointer (0), buffer.getNumSamples());
}

void AIVocalMixAudioProcessor::applyPrompt (const juce::String& rawPrompt)
{
    const auto prompt = rawPrompt.toLowerCase();
    auto set = [this] (const char* id, float v) { parameters.getParameterAsValue (id).setValue (v); };

    if (prompt.contains ("radio") || prompt.contains ("broadcast") || prompt.contains ("locutor"))
    {
        set (hpId, 95.0f); set (warmthId, 1.5f); set (presenceId, 3.5f);
        set (airId, 2.0f); set (compId, 5.0f); set (thresholdId, -21.0f);
        set (reverbId, 3.0f); set (delayId, 0.0f);
    }
    else if (prompt.contains ("suave") || prompt.contains ("soft") || prompt.contains ("natural"))
    {
        set (hpId, 70.0f); set (warmthId, 1.5f); set (presenceId, 1.0f);
        set (airId, 1.5f); set (compId, 2.2f); set (thresholdId, -15.0f);
        set (reverbId, 10.0f); set (delayId, 0.0f);
    }
    else if (prompt.contains ("rap") || prompt.contains ("agresiv") || prompt.contains ("potente"))
    {
        set (hpId, 85.0f); set (warmthId, 1.0f); set (presenceId, 4.0f);
        set (airId, 2.5f); set (compId, 6.0f); set (thresholdId, -23.0f);
        set (reverbId, 5.0f); set (delayId, 8.0f);
    }
    else
    {
        set (hpId, 80.0f); set (warmthId, 0.5f); set (presenceId, 2.0f);
        set (airId, 2.0f); set (compId, 3.5f); set (thresholdId, -18.0f);
        set (reverbId, 8.0f); set (delayId, 2.0f);
    }

    if (prompt.contains ("mas aire") || prompt.contains ("más aire")) set (airId, 6.0f);
    if (prompt.contains ("mas compresion") || prompt.contains ("más compresión") || prompt.contains ("mas comprim")) set (compId, 8.0f);
    if (prompt.contains ("menos reverb")) set (reverbId, 2.0f);
    if (prompt.contains ("sin reverb") || prompt.contains ("seca")) set (reverbId, 0.0f);
    if (prompt.contains ("mas delay") || prompt.contains ("más delay")) set (delayId, 18.0f);
}

void AIVocalMixAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = parameters.copyState();
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    copyXmlToBinary (*xml, destData);
}

void AIVocalMixAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml (getXmlFromBinary (data, sizeInBytes));
    if (xml != nullptr && xml->hasTagName (parameters.state.getType()))
        parameters.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* AIVocalMixAudioProcessor::createEditor()
{
    return new AIVocalMixAudioProcessorEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new AIVocalMixAudioProcessor();
}
