#include "BandEq.h"

void BandEq::prepare (double newSampleRate, int numChannels)
{
    currentSampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    currentNumChannels = juce::jlimit (1, maxChannels, numChannels);

    // Nessuna riallocazione: solo reset di stato (i coefficienti di default
    // costruiti inizializzati nel membro sono gia' pass-through validi).
    for (auto& chain : filters)
        for (auto& f : chain)
            f.reset();

    bandActive.fill (false);
    bypassAll = true;
    pendingValid = false;
    smoothedValid = false;
    smoothedGainsDb.fill (0.0f);
    targetGainsDb.fill (0.0f);
    samplesSinceLastGlide = 0;
    dirty.store (false, std::memory_order_release);
}

void BandEq::reset()
{
    for (int ch = 0; ch < currentNumChannels; ++ch)
        for (auto& f : filters[(size_t) ch])
            f.reset();
}

void BandEq::setGlide (float seconds)
{
    glideSeconds.store (juce::jlimit (0.0f, 10.0f, seconds), std::memory_order_release);
}

void BandEq::setGains (const std::array<float, (size_t) SpectralProfile::numBands>& gainsDb, float amount)
{
    {
        const juce::ScopedLock sl (pendingLock);
        pendingGainsDb = gainsDb;
        pendingAmount = amount;
        pendingValid = true;
    }
    dirty.store (true, std::memory_order_release);
}

void BandEq::rebuildCoefficients (const std::array<float, (size_t) SpectralProfile::numBands>& gainsDb)
{
    juce::ScopedLock sl (pendingLock);

    bool any = false;
    for (int b = match::firstCorrectableBand; b < SpectralProfile::numBands; ++b)
    {
        const float db = gainsDb[(size_t) b] * pendingAmount;
        bandActive[(size_t) b] = std::abs (db) > 0.01f;
        any |= bandActive[(size_t) b];
    }
    bypassAll = ! any;

    if (bypassAll)
        return;

    for (int b = 0; b < SpectralProfile::numBands; ++b)
    {
        // Le bande inattive ricevono i coefficienti passthrough: MAI nulli.
        juce::dsp::IIR::Coefficients<double>::Ptr coeff = passthroughCoeffs;
        if (bandActive[(size_t) b])
        {
            const double gainLinear = (double) juce::Decibels::decibelsToGain (gainsDb[(size_t) b] * pendingAmount);
            coeff = juce::dsp::IIR::Coefficients<double>::makePeakFilter (
                currentSampleRate, SpectralProfile::bandCenter (b), match::filterQ, gainLinear);
        }

        for (int ch = 0; ch < currentNumChannels; ++ch)
            filters[(size_t) ch][(size_t) b].coefficients = coeff;
    }
}

void BandEq::process (juce::AudioBuffer<float>& buffer)
{
    const float glide = glideSeconds.load (std::memory_order_acquire);

    if (dirty.exchange (false, std::memory_order_acq_rel))
    {
        {
            const juce::ScopedLock sl (pendingLock);
            targetGainsDb = pendingGainsDb;
            pendingValid = true;
        }

        if (glide < 0.01f || ! smoothedValid)
        {
            smoothedGainsDb = targetGainsDb;
            smoothedValid = true;
            rebuildCoefficients (targetGainsDb);
        }
    }

    if (! smoothedValid)
        return;

    if (bypassAll)
    {
        samplesSinceLastGlide = 0;
        return;
    }

    // Glide: i guadagni scivolano verso il target, ricostruendo i coefficienti
    // ogni ~20 ms con un passo esponenziale (costante di tempo = glide).
    if (glide >= 0.01f)
    {
        samplesSinceLastGlide += buffer.getNumSamples();
        const double stepSeconds = 0.02;
        const long long stepSamples = (long long) (stepSeconds * currentSampleRate);
        if (stepSamples > 0 && samplesSinceLastGlide >= stepSamples)
        {
            samplesSinceLastGlide = 0;
            const double k = 1.0 - std::exp (-stepSeconds / glide);
            for (int b = 0; b < SpectralProfile::numBands; ++b)
                smoothedGainsDb[(size_t) b] += (targetGainsDb[(size_t) b] - smoothedGainsDb[(size_t) b]) * (float) k;
            rebuildCoefficients (smoothedGainsDb);
        }
    }

    const int n = buffer.getNumSamples();
    const int chs = juce::jmin (buffer.getNumChannels(), currentNumChannels);

    for (int ch = 0; ch < chs; ++ch)
    {
        auto* data = buffer.getWritePointer (ch);
        for (int s = 0; s < n; ++s)
        {
            double x = (double) data[s];
            for (int b = 0; b < SpectralProfile::numBands; ++b)
                if (bandActive[(size_t) b])
                    x = filters[(size_t) ch][(size_t) b].processSample (x);
            data[s] = (float) x;
        }
    }
}
