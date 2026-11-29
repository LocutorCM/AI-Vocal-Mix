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

    void atomicAdd (std::atomic<double>& target, double amount) noexcept
    {
        auto current = target.load();
        while (! target.compare_exchange_weak (current, current + amount)) {}
    }

    float valueOf (juce::AudioProcessorValueTreeState& state, const char* id)
    {
        if (auto* value = state.getRawParameterValue (id))
            return value->load();
        return 0.0f;
    }
}

void AIVocalMixAudioProcessor::Biquad::set (float nb0, float nb1, float nb2, float a0, float na1, float na2) noexcept
{
    const auto invA0 = 1.0f / juce::jmax (a0, 1.0e-9f);
    b0 = nb0 * invA0; b1 = nb1 * invA0; b2 = nb2 * invA0;
    a1 = na1 * invA0; a2 = na2 * invA0;
}

float AIVocalMixAudioProcessor::Biquad::process (float input) noexcept
{
    const auto output = b0 * input + z1;
    z1 = b1 * input - a1 * output + z2;
    z2 = b2 * input - a2 * output;
    return output;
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
    juce::dsp::ProcessSpec spec { sampleRate, static_cast<juce::uint32> (samplesPerBlock), 2 };
    reverb.prepare (spec);
    for (int ch = 0; ch < 2; ++ch)
    {
        highPass[(size_t) ch].reset();
        warmth[(size_t) ch].reset();
        presence[(size_t) ch].reset();
        air[(size_t) ch].reset();
        compressorEnvelope[(size_t) ch] = 0.0f;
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
    // RBJ biquad coefficients are calculated in-place: no heap allocation on the audio thread.
    const auto sampleRate = static_cast<float> (currentSampleRate);
    const auto omegaFor = [sampleRate] (float hz) { return juce::MathConstants<float>::twoPi * juce::jlimit (10.0f, sampleRate * 0.45f, hz) / sampleRate; };
    const auto setHighPass = [&] (Biquad& filter, float cutoff)
    {
        const auto w = omegaFor (cutoff);
        const auto cosine = std::cos (w);
        const auto alpha = std::sin (w) / (2.0f * 0.7071f);
        filter.set ((1.0f + cosine) * 0.5f, -(1.0f + cosine), (1.0f + cosine) * 0.5f,
                    1.0f + alpha, -2.0f * cosine, 1.0f - alpha);
    };
    const auto setPeak = [&] (Biquad& filter, float frequency, float q, float gainDb)
    {
        const auto w = omegaFor (frequency);
        const auto cosine = std::cos (w);
        const auto a = std::pow (10.0f, gainDb / 40.0f);
        const auto alpha = std::sin (w) / (2.0f * juce::jmax (0.1f, q));
        filter.set (1.0f + alpha * a, -2.0f * cosine, 1.0f - alpha * a,
                    1.0f + alpha / a, -2.0f * cosine, 1.0f - alpha / a);
    };

    const auto hp = valueOf (parameters, hpId);
    const auto low = valueOf (parameters, warmthId);
    const auto mid = valueOf (parameters, presenceId);
    const auto high = valueOf (parameters, airId);
    for (int ch = 0; ch < 2; ++ch)
    {
        setHighPass (highPass[(size_t) ch], hp);
        setPeak (warmth[(size_t) ch], 180.0f, 0.8f, low);
        setPeak (presence[(size_t) ch], 4200.0f, 0.9f, mid);
        setPeak (air[(size_t) ch], 11000.0f, 0.7f, high);
    }
}

void AIVocalMixAudioProcessor::startVoiceAnalysis() noexcept
{
    analysisTotalEnergy.store (0.0);
    analysisLowEnergy.store (0.0);
    analysisMidEnergy.store (0.0);
    analysisHighEnergy.store (0.0);
    analysisComplete.store (false);
    analysisSamplesRemaining.store (static_cast<int> (currentSampleRate * 4.0));
}

void AIVocalMixAudioProcessor::applyVoiceAnalysis()
{
    if (! analysisComplete.load())
        return;

    const auto total = analysisTotalEnergy.load();
    if (total < 1.0e-8)
        return;

    const auto lowRatio = analysisLowEnergy.load() / total;
    const auto midRatio = analysisMidEnergy.load() / total;
    const auto highRatio = analysisHighEnergy.load() / total;
    const auto rms = std::sqrt (total / juce::jmax (1, static_cast<int> (currentSampleRate * 4.0)));

    auto set = [this] (const char* id, float value)
    {
        if (auto* parameter = parameters.getParameter (id))
            parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
    };

    // Conservative adaptive starting points derived from the measured vocal spectrum.
    const auto hp = lowRatio > 0.34 ? 115.0f : (lowRatio > 0.20 ? 90.0f : 70.0f);
    const auto warmthDb = lowRatio < 0.12 ? 1.8f : (lowRatio > 0.36 ? -1.5f : 0.5f);
    const auto presenceDb = midRatio < 0.48 ? 3.0f : (midRatio > 0.78 ? 0.5f : 1.8f);
    const auto airDb = highRatio < 0.035 ? 3.5f : (highRatio > 0.16 ? 0.5f : 2.0f);
    const auto ratio = rms < 0.055 ? 4.5f : (rms > 0.20 ? 2.5f : 3.5f);
    const auto threshold = rms < 0.055 ? -25.0f : (rms > 0.20 ? -14.0f : -19.0f);
    const auto outputDb = juce::jlimit (-4.0f, 4.0f,
        static_cast<float> (juce::Decibels::gainToDecibels (0.12 / juce::jmax (rms, 0.001))));

    set (hpId, hp);
    set (warmthId, warmthDb);
    set (presenceId, presenceDb);
    set (airId, airDb);
    set (compId, ratio);
    set (thresholdId, threshold);
    set (reverbId, 5.0f);
    set (delayId, 0.0f);
    set (outputId, outputDb);
}

void AIVocalMixAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const auto totalIn = getTotalNumInputChannels();
    const auto totalOut = getTotalNumOutputChannels();
    for (int ch = totalIn; ch < totalOut; ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());

    // Capture four seconds of input statistics on the audio thread; no locks or allocations.
    const auto remaining = analysisSamplesRemaining.load();
    if (remaining > 0)
    {
        const auto frames = juce::jmin (remaining, buffer.getNumSamples());
        double totalEnergy = 0.0, lowEnergy = 0.0, midEnergy = 0.0, highEnergy = 0.0;
        const auto channels = juce::jmax (1, juce::jmin (totalIn, buffer.getNumChannels()));
        const auto lowCoeff = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 180.0f / static_cast<float> (currentSampleRate));
        const auto bodyCoeff = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * 4200.0f / static_cast<float> (currentSampleRate));
        for (int i = 0; i < frames; ++i)
        {
            float sample = 0.0f;
            for (int ch = 0; ch < channels; ++ch)
                sample += buffer.getReadPointer (ch)[i];
            sample /= static_cast<float> (channels);
            const auto low = analysisLowState[0] += lowCoeff * (sample - analysisLowState[0]);
            const auto body = analysisBodyState[0] += bodyCoeff * (sample - analysisBodyState[0]);
            const auto mid = body - low;
            const auto high = sample - body;
            totalEnergy += static_cast<double> (sample) * sample;
            lowEnergy += static_cast<double> (low) * low;
            midEnergy += static_cast<double> (mid) * mid;
            highEnergy += static_cast<double> (high) * high;
        }
        atomicAdd (analysisTotalEnergy, totalEnergy);
        atomicAdd (analysisLowEnergy, lowEnergy);
        atomicAdd (analysisMidEnergy, midEnergy);
        atomicAdd (analysisHighEnergy, highEnergy);
        const auto left = analysisSamplesRemaining.fetch_sub (frames) - frames;
        if (left <= 0)
            analysisComplete.store (true);
    }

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
        auto& envelope = compressorEnvelope[(size_t) ch];
        const auto attackCoeff = std::exp (-1.0f / (0.012f * static_cast<float> (currentSampleRate)));
        const auto releaseCoeff = std::exp (-1.0f / (0.095f * static_cast<float> (currentSampleRate)));

        auto& memory = delayMemory[(size_t) ch];
        auto& write = delayWritePosition[(size_t) ch];
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            auto x = data[i];
            x = hp.process (x);
            x = lo.process (x);
            x = pr.process (x);
            x = hi.process (x);
            const auto inputLevel = std::abs (x);
            const auto detectorCoeff = inputLevel > envelope ? attackCoeff : releaseCoeff;
            envelope = detectorCoeff * envelope + (1.0f - detectorCoeff) * inputLevel;
            const auto levelDb = juce::Decibels::gainToDecibels (juce::jmax (envelope, 1.0e-6f));
            const auto overDb = juce::jmax (0.0f, levelDb - threshold);
            const auto gainReductionDb = overDb * (1.0f / juce::jmax (1.0f, ratio) - 1.0f);
            x *= juce::Decibels::decibelsToGain (gainReductionDb);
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

    if (reverbAmount > 0.0001f)
    {
        juce::dsp::AudioBlock<float> audioBlock (buffer);
        juce::dsp::ProcessContextReplacing<float> context (audioBlock);
        reverb.process (context);
    }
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
