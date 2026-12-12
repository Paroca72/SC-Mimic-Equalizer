#include "PluginProcessor.h"
#include "UI/PluginEditor.h"

SCEqualizerAudioProcessor::SCEqualizerAudioProcessor()
    : AudioProcessor (BusesProperties()
        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
        .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    amountParam = new juce::AudioParameterFloat (
        juce::ParameterID { "amount", 1 },
        "Amount",
        juce::NormalisableRange<float> (0.0f, 1.5f, 0.01f),
        1.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%"));
    addParameter (amountParam);
}

void SCEqualizerAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    analyzer.prepare (sampleRate);
    analyzer.reset();
    sideAnalyzer.prepare (sampleRate);
    sideAnalyzer.reset();
    outputAnalyzer.prepare (sampleRate);
    outputAnalyzer.reset();
    liveAnalyzer.prepare (sampleRate);
    liveAnalyzer.reset();
    eq.prepare (sampleRate, 2);
    eq.reset();
    eqSide.prepare (sampleRate, 1);
    eqSide.reset();

    const juce::dsp::ProcessSpec lspec { sampleRate, 2,
        (juce::uint32) juce::jmax (samplesPerBlock, 1024) };
    outputLimiter.prepare (lspec);
    outputLimiter.setThreshold (-0.5f);
    outputLimiter.setRelease (30.0f);
    outputLimiter.reset();

    const int capacity = juce::jmax (samplesPerBlock, 1024) + 64;
    midBuffer.setSize (1, capacity, false, false, false);
    sideBuffer.setSize (1, capacity, false, false, false);
    midBuffer.clear();
    sideBuffer.clear();

    analyzingSamples = 0;
    learningSamples = 0;
    liveSamples = 0;
    appliedAmount = -1.0f;
    if (state.load (std::memory_order_acquire) != SCEqualizerAudioProcessor::State::idle)
        state.store (SCEqualizerAudioProcessor::State::idle, std::memory_order_release);

    // Il match attivo sopravvive agli stop/play: ri-armo i guadagni
    // (prepare azzera i filtri; senza questo il match svanisce al primo stop).
    if (matched)
    {
        const juce::ScopedLock sl (correctionLock);
        const float a = amountParam->get();
        eq.setGains (correction, a);
        eqSide.setGains (correctionSide, a);
        appliedAmount = a;
    }
}

void SCEqualizerAudioProcessor::releaseResources() {}

bool SCEqualizerAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainInputChannelSet()  == juce::AudioChannelSet::stereo();
}

void SCEqualizerAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const float a = amountParam->get();
    const State s = state.load (std::memory_order_acquire);
    const int n = buffer.getNumSamples();
    const int numCh = juce::jmin (2, buffer.getNumChannels());

    // Scompatto Mid/Side: Mid = centro, Side = differenza tra canali.
    if (midBuffer.getNumSamples() < n)
        midBuffer.setSize (1, n, true, true, false);
    if (sideBuffer.getNumSamples() < n)
        sideBuffer.setSize (1, n, true, true, false);

    auto* mPtr = midBuffer.getWritePointer (0);
    auto* sPtr = sideBuffer.getWritePointer (0);
    float midPeak = 0.0f, sidePeak = 0.0f;

    if (numCh >= 2)
    {
        const auto* l = buffer.getReadPointer (0);
        const auto* r = buffer.getReadPointer (1);
        for (int i = 0; i < n; ++i)
        {
            const float m = (l[i] + r[i]) * 0.5f;
            const float sd = (l[i] - r[i]) * 0.5f;
            mPtr[i] = m;
            sPtr[i] = sd;
            midPeak = juce::jmax (midPeak, std::abs (m));
            sidePeak = juce::jmax (sidePeak, std::abs (sd));
        }
    }
    else
    {
        const auto* c0 = buffer.getReadPointer (0);
        for (int i = 0; i < n; ++i)
        {
            mPtr[i] = c0[i];
            sPtr[i] = 0.0f;
        }
        midPeak = buffer.getMagnitude (0, 0, n);
        sidePeak = 0.0f;
    }

    const bool hasSignal = midPeak > 1.0e-4f || sidePeak > 1.0e-4f;

    // Spettro live pre-EQ (display "in" = Mid): si congela nei silenzi.
    if (hasSignal)
    {
        const float* const midIn[] = { midBuffer.getReadPointer (0) };
        const float* const sideIn[] = { sideBuffer.getReadPointer (0) };
        analyzer.process (midIn, 1, n);
        sideAnalyzer.process (sideIn, 1, n);
    }

    if (s == State::analyzing)
    {
        if (hasSignal)
        {
            analyzingSamples += n;
            if (analyzingSamples >= (long long) (matchCaptureSeconds * getSampleRate()))
            {
                finalizeMatch();
                pendingEvents.fetch_or (matchDone, std::memory_order_release);
            }
        }
    }
    else if (s == State::learning)
    {
        // Il learning gira finche' l'utente non stoppa (minimo in finalizeLearning).
        if (hasSignal)
            learningSamples += n;
    }

    else if (liveEnabled.load (std::memory_order_acquire) && matched)
    {
        if (liveNeedsReset.exchange (false, std::memory_order_acq_rel))
        {
            liveAnalyzer.reset();
            liveSamples = 0;
        }

        // Analisi PRE-EQ: senza questo, il plugin si misurerebbe da solo
        // e la correzione tenderebbe al piatto.
        liveAnalyzer.process (buffer.getArrayOfReadPointers(), buffer.getNumChannels(), buffer.getNumSamples());
        liveSamples += buffer.getNumSamples();

        const double react = juce::jlimit (0.0f, 1.0f, reactivity.load (std::memory_order_acquire));
        const double interval = 1.0 - 0.85 * react;   // 1.0 .. 0.15 s
        const double glide    = 3.0 - 2.6  * react;   // 3.0 .. 0.4 s
        eq.setGlide ((float) glide);

        if (liveSamples >= (long long) (interval * getSampleRate()))
        {
            if (liveAnalyzer.hasData() && ! liveAnalyzer.isSilent())
            {
                const auto current = liveAnalyzer.getAveragedProfile();
                correction = match::computeCorrection (target, current);
                eq.setGains (correction, a);
            }
            liveSamples = 0;
            liveAnalyzer.reset();
        }
    }

    if (matched && eqActive.load (std::memory_order_acquire))
    {
        if (std::abs (a - appliedAmount) > 1.0e-3f)
        {
            std::array<float, (size_t) SpectralProfile::numBands> corrMid, corrS;
            {
                const juce::ScopedLock sl (correctionLock);
                corrMid = correction;
                corrS = correctionSide;
                appliedAmount = a;
            }
            eq.setGains (corrMid, a);
            eqSide.setGains (corrS, a);
        }
        // Viste esatte sui primi n campioni: l'EQ non deve mai processare
        // la coda non scritta dei buffer (stale) oltre il blocco corrente.
        juce::AudioBuffer<float> midView (midBuffer.getArrayOfWritePointers(), 1, 0, n);
        juce::AudioBuffer<float> sideView (sideBuffer.getArrayOfWritePointers(), 1, 0, n);
        eq.process (midView);
        eqSide.process (sideView);

        // Ricompone L/R: L = Mid + Side, R = Mid - Side.
        if (numCh >= 2)
        {
            auto* l = buffer.getWritePointer (0);
            auto* r = buffer.getWritePointer (1);
            for (int i = 0; i < n; ++i)
            {
                const float m = mPtr[i];
                const float sd = sPtr[i];
                l[i] = m + sd;
                r[i] = m - sd;
            }
        }
        else
        {
            buffer.copyFrom (0, 0, midBuffer, 0, 0, n);
        }

        // Sicurezza d'ascolto: nessun burst oltre -0.5 dBFS.
        juce::dsp::AudioBlock<float> block (buffer);
        juce::dsp::ProcessContextReplacing<float> lctx (block);
        outputLimiter.process (lctx);

        // Spettro live post-EQ (display "out").
        outputAnalyzer.process (buffer.getArrayOfReadPointers(), buffer.getNumChannels(), n);
    }
}

// -- flusso di lavoro --

void SCEqualizerAudioProcessor::startLearning()
{
    // Un nuovo Learn scarta il target precedente a schermo
    // (il preset resta comunque salvato su disco).
    targetLoaded = false;
    target = SpectralProfile();
    targetName = {};
    clearCorrection();

    state.store (State::learning, std::memory_order_release);
    learningSamples = 0;
    analyzer.reset();
}

bool SCEqualizerAudioProcessor::finalizeLearning (const juce::String& presetName, juce::String& error)
{
    if (state.load (std::memory_order_acquire) != State::learning)
    {
        error = "Learn not active";
        return false;
    }

    if ((double) learningSamples < learnMinSeconds * getSampleRate())
    {
        error = "Minimum " + juce::String (learnMinSeconds, 0) + " s not reached yet - keep playing";
        return false;
    }

    if (! analyzer.hasData() || analyzer.isSilent())
    {
        error = "No signal during Learn";
        return false;
    }

    state.store (State::idle, std::memory_order_release);
    target = analyzer.getAveragedProfile();
    targetSide = sideAnalyzer.getAveragedProfile();
    targetSideLoaded = ! sideAnalyzer.isSilent();
    target.hasSide = targetSideLoaded;
    target.name = presetName;
    targetName = presetName;
    targetLoaded = true;
    clearCorrection();
    return true;
}

bool SCEqualizerAudioProcessor::startMatch (juce::String& error)
{
    if (! targetLoaded)
    {
        error = "No reference loaded";
        return false;
    }
    state.store (State::analyzing, std::memory_order_release);
    analyzingSamples = 0;
    analyzer.reset();
    return true;
}

void SCEqualizerAudioProcessor::stopMatchAndApply()
{
    if (state.load (std::memory_order_acquire) != State::analyzing)
        return;
    finalizeMatch();
    pendingEvents.fetch_or (matchDone, std::memory_order_release);
}

void SCEqualizerAudioProcessor::cancelAnalysis()
{
    state.store (State::idle, std::memory_order_release);
}

void SCEqualizerAudioProcessor::setLive (bool enabled)
{
    if (enabled && ! liveEnabled.load (std::memory_order_acquire))
        liveNeedsReset.store (true, std::memory_order_release);
    liveEnabled.store (enabled, std::memory_order_release);
}

void SCEqualizerAudioProcessor::setReactivity (float value)
{
    reactivity.store (juce::jlimit (0.0f, 1.0f, value), std::memory_order_release);
}

void SCEqualizerAudioProcessor::setTargetFromProfile (const SpectralProfile& profile, const juce::String& name)
{
    target = profile;
    target.name = name;
    targetName = name;
    targetLoaded = true;
    targetSide = profile;
    targetSideLoaded = profile.hasSide;
    clearCorrection();
}

bool SCEqualizerAudioProcessor::loadProfileFromFile (const juce::File& file, juce::String& error)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();

    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));
    if (reader == nullptr)
    {
        error = "Unsupported file format";
        return false;
    }

    SpectrumAnalyzer fileAnalyzer;
    fileAnalyzer.prepare (reader->sampleRate);

    juce::AudioBuffer<float> buf ((int) reader->numChannels, 8192);
    const long long total = reader->lengthInSamples;
    long long pos = 0;
    while (pos < total)
    {
        const int n = (int) juce::jmin ((long long) buf.getNumSamples(), total - pos);
        reader->read (&buf, 0, n, pos, true, true);
        fileAnalyzer.process (buf.getArrayOfReadPointers(), buf.getNumChannels(), n);
        pos += n;
    }

    if (! fileAnalyzer.hasData() || fileAnalyzer.isSilent())
    {
        error = "File is empty or silent";
        return false;
    }

    auto profile = fileAnalyzer.getAveragedProfile();
    profile.name = file.getFileNameWithoutExtension();
    setTargetFromProfile (profile, profile.name);
    return true;
}

void SCEqualizerAudioProcessor::clearCorrection()
{
    matched = false;
    matchedSide = false;
    eqActive.store (false, std::memory_order_release);
    correction.fill (0.0f);
    correctionSide.fill (0.0f);
    appliedAmount = -1.0f;
    eq.setGains (correction, 1.0f);
    eqSide.setGains (correctionSide, 1.0f);
    state.store (State::idle, std::memory_order_release);
}

void SCEqualizerAudioProcessor::finalizeMatch()
{
    state.store (State::idle, std::memory_order_release);

    if (! analyzer.hasData() || analyzer.isSilent())
    {
        pendingEvents.fetch_or (matchFailed, std::memory_order_release);
        return;
    }

    const auto current = analyzer.getAveragedProfile();
    matchedSource = current;
    const auto gMid = match::computeCorrection (target, current);
    {
        const juce::ScopedLock sl (correctionLock);
        correction = gMid;
    }

    // Guardia anti-mono: side sotto -30 dB rispetto al Mid non si corregge.
    const double midPower = juce::jmax (analyzer.getTotalAveragePower(), 1.0e-30);
    const double sideRel = sideAnalyzer.getTotalAveragePower() / midPower;
    matchedSide = targetSideLoaded && sideRel > 1.0e-3;

    if (matchedSide)
    {
        const auto currentSide = sideAnalyzer.getAveragedProfile();
        matchedSourceSide = currentSide;
        const auto gSide = match::computeCorrection (targetSide, currentSide);
        const juce::ScopedLock sl (correctionLock);
        correctionSide = gSide;
    }
    else
    {
        const juce::ScopedLock sl (correctionLock);
        correctionSide.fill (0.0f);
        matchedSourceSide = SpectralProfile();
    }

    matched = true;
    eqActive.store (true, std::memory_order_release);
    appliedAmount = amountParam->get();
    // I guadagni vengono applicati dal thread di messaggi dopo il raffinamento:
    // niente burst della versione a formula.
}

void SCEqualizerAudioProcessor::applyRefinedCorrection (const std::array<float, (size_t) SpectralProfile::numBands>& refined)
{
    if (! matched)
        return;
    {
        const juce::ScopedLock sl (correctionLock);
        correction = refined;
        appliedAmount = amountParam->get();
    }
    eq.setGains (refined, appliedAmount);
}

void SCEqualizerAudioProcessor::applyRefinedCorrectionSide (const std::array<float, (size_t) SpectralProfile::numBands>& refined)
{
    if (! matchedSide)
        return;
    {
        const juce::ScopedLock sl (correctionLock);
        correctionSide = refined;
        appliedAmount = amountParam->get();
    }
    eqSide.setGains (refined, appliedAmount);
}

int SCEqualizerAudioProcessor::pollEvents()
{
    return pendingEvents.exchange (0, std::memory_order_acq_rel);
}

double SCEqualizerAudioProcessor::getProgress() const
{
    const double sr = getSampleRate() > 0.0 ? getSampleRate() : 48000.0;
    switch (state.load (std::memory_order_acquire))
    {
        case State::learning:  return juce::jlimit (0.0, 1.0, (double) learningSamples  / (learnMinSeconds    * sr));
        case State::analyzing: return juce::jlimit (0.0, 1.0, (double) analyzingSamples / (matchCaptureSeconds * sr));
        default: return -1.0;
    }
}

// -- stato --

void SCEqualizerAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::ValueTree tree ("SC_EQUALIZER");
    tree.setProperty ("amount", amountParam->get(), nullptr);
    if (targetLoaded)
    {
        tree.setProperty ("target", target.toJson(), nullptr);
        tree.setProperty ("targetName", targetName, nullptr);
    }
    if (matched)
    {
        juce::Array<juce::var> arr;
        for (int i = 0; i < SpectralProfile::numBands; ++i)
            arr.add (correction[(size_t) i]);
        tree.setProperty ("correction", arr, nullptr);
        if (matchedSide)
        {
            juce::Array<juce::var> arrS;
            for (int i = 0; i < SpectralProfile::numBands; ++i)
                arrS.add (correctionSide[(size_t) i]);
            tree.setProperty ("correctionSide", arrS, nullptr);
        }
    }
    juce::MemoryOutputStream mo (destData, false);
    tree.writeToStream (mo);
}

void SCEqualizerAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto tree = juce::ValueTree::readFromData (data, (int) sizeInBytes);
    if (! tree.isValid() || tree.getType() != juce::Identifier ("SC_EQUALIZER"))
        return;

    const float amount = (float) (double) tree.getProperty ("amount", 1.0);
    amountParam->setValueNotifyingHost (amountParam->convertTo0to1 (amount));

    if (tree.hasProperty ("target"))
    {
        SpectralProfile p;
        if (SpectralProfile::fromJson (tree.getProperty ("target"), p))
        {
            target = p;
            targetName = tree.getProperty ("targetName").toString();
            target.name = targetName;
            targetLoaded = true;
        }
    }

    clearCorrection();

    if (targetLoaded && tree.hasProperty ("correction"))
    {
        auto arr = tree.getProperty ("correction");
        if (arr.isArray() && arr.size() == SpectralProfile::numBands)
        {
            for (int i = 0; i < SpectralProfile::numBands; ++i)
                correction[(size_t) i] = (float) (double) arr[i];
            matched = true;
            eqActive.store (true, std::memory_order_release);
            appliedAmount = amount;
            eq.setGains (correction, amount);

            auto arrS = tree.getProperty ("correctionSide");
            if (arrS.isArray() && arrS.size() == SpectralProfile::numBands)
            {
                for (int i = 0; i < SpectralProfile::numBands; ++i)
                    correctionSide[(size_t) i] = (float) (double) arrS[i];
                matchedSide = true;
                eqSide.setGains (correctionSide, amount);
            }
        }
    }
}

juce::AudioProcessorEditor* SCEqualizerAudioProcessor::createEditor()
{
    return new SCEqualizerAudioProcessorEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SCEqualizerAudioProcessor();
}
