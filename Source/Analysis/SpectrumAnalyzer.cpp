#include "SpectrumAnalyzer.h"

void SpectrumAnalyzer::prepare (double newSampleRate)
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    std::fill (fifo.begin(), fifo.end(), 0.0f);
    std::fill (windowed.begin(), windowed.end(), 0.0f);
    fifoPos = 0;
    resetCounters();

    for (int b = 0; b < SpectralProfile::numBands; ++b)
    {
        int lo = (int) std::floor (SpectralProfile::bandEdge (b) * (double) fftSize / sampleRate);
        int hi = (int) std::ceil (SpectralProfile::bandEdge (b + 1) * (double) fftSize / sampleRate);
        lo = juce::jlimit (1, fftSize / 2 - 1, lo);
        hi = juce::jlimit (lo + 1, fftSize / 2, hi);
        binRanges[(size_t) b] = { lo, hi };
    }
}

void SpectrumAnalyzer::reset()
{
    resetCounters();
}

void SpectrumAnalyzer::resetCounters()
{
    powerSum.fill (0.0);
    emaPower.fill (0.0);
    framesAccumulated = 0;
}

void SpectrumAnalyzer::process (const float* const* channelData, int numChannels, int numSamples)
{
    const int chCount = juce::jmax (1, numChannels);
    for (int s = 0; s < numSamples; ++s)
    {
        float mono = 0.0f;
        for (int ch = 0; ch < chCount; ++ch)
            mono += channelData[ch][s];
        mono /= (float) chCount;

        fifo[(size_t) fifoPos] = mono;
        ++fifoPos;

        if (fifoPos == fftSize)
        {
            handleFrame();
            std::copy (fifo.begin() + hopSize, fifo.end(), fifo.begin());
            fifoPos = hopSize;
        }
    }
}

void SpectrumAnalyzer::handleFrame()
{
    std::copy (fifo.begin(), fifo.end(), windowed.begin());
    window.multiplyWithWindowingTable (windowed.data(), (size_t) fftSize);
    std::fill (windowed.begin() + fftSize, windowed.end(), 0.0f);
    fft.performRealOnlyForwardTransform (windowed.data(), true);

    for (int b = 0; b < SpectralProfile::numBands; ++b)
    {
        const auto range = binRanges[(size_t) b];
        double p = 0.0;
        for (int k = range.first; k < range.second; ++k)
        {
            const float re = windowed[(size_t) (2 * k)];
            const float im = windowed[(size_t) (2 * k + 1)];
            p += (double) re * re + (double) im * im;
        }
        powerSum[(size_t) b] += p;
        emaPower[(size_t) b] = 0.9 * emaPower[(size_t) b] + 0.1 * p;
    }
    ++framesAccumulated;
}

bool SpectrumAnalyzer::isSilent() const
{
    if (framesAccumulated == 0)
        return true;
    double total = 0.0;
    for (auto v : powerSum)
        total += v;
    return total <= (double) framesAccumulated * 1.0e-9;
}

double SpectrumAnalyzer::getTotalAveragePower() const
{
    if (framesAccumulated == 0)
        return 0.0;
    double total = 0.0;
    for (auto v : powerSum)
        total += v;
    return total / (double) framesAccumulated;
}

SpectralProfile SpectrumAnalyzer::getAveragedProfile() const
{
    SpectralProfile p;
    if (framesAccumulated > 0)
    {
        std::array<double, (size_t) SpectralProfile::numBands> avg {};
        for (int i = 0; i < SpectralProfile::numBands; ++i)
            avg[(size_t) i] = powerSum[(size_t) i] / (double) framesAccumulated;
        p.bandsDb = SpectralProfile::normalizePowers (avg);
        SpectralProfile::smooth (p.bandsDb, 2);
    }
    return p;
}

SpectralProfile SpectrumAnalyzer::getDisplayProfile() const
{
    SpectralProfile p;
    p.bandsDb = SpectralProfile::normalizePowers (emaPower);
    SpectralProfile::smooth (p.bandsDb, 2);
    return p;
}
