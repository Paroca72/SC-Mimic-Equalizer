#pragma once

#include <juce_dsp/juce_dsp.h>
#include "SpectralProfile.h"

// Analizzatore STFT continuo: accumula l'energia media per banda
// (per il profilo) e mantiene una media mobile breve (per il display).
class SpectrumAnalyzer
{
public:
    void prepare (double newSampleRate);
    void reset();

    // Miscela i canali in mono e alimenta l'analisi. Chiamare dal thread audio.
    void process (const float* const* channelData, int numChannels, int numSamples);

    int getFrameCount() const { return framesAccumulated; }
    bool hasData() const { return framesAccumulated > 0; }
    bool isSilent() const;

    // Profilo medio accumulato dall'ultimo reset (forma in dB normalizzata).
    SpectralProfile getAveragedProfile() const;

    // Profilo breve per il display (insegue il segnale).
    SpectralProfile getDisplayProfile() const;

    // Potenza media totale (linear): per il guardia anti-mono del Side.
    double getTotalAveragePower() const;

private:
    void handleFrame();
    void resetCounters();

    static constexpr int fftOrder = 13; // 8192 punti: serve alle bande da 1/6 di ottava
    static constexpr int fftSize = 1 << fftOrder;
    static constexpr int hopSize = fftSize / 2;

    double sampleRate = 48000.0;
    juce::dsp::FFT fft { fftOrder };
    juce::dsp::WindowingFunction<float> window { (size_t) fftSize, juce::dsp::WindowingFunction<float>::hann };
    // Storage fisso: prepare non alloca nulla (il thread audio puo' essere attivo).
    std::array<float, (size_t) fftSize> fifo {};
    std::array<float, (size_t) (2 * fftSize)> windowed {};
    int fifoPos = 0;

    std::array<double, (size_t) SpectralProfile::numBands> powerSum {};
    std::array<double, (size_t) SpectralProfile::numBands> emaPower {};
    std::array<std::pair<int, int>, (size_t) SpectralProfile::numBands> binRanges {};
    int framesAccumulated = 0;
};
