#pragma once

#include <juce_dsp/juce_dsp.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include "../Analysis/SpectralProfile.h"
#include "MatchEngine.h"

// Equalizzatore statico: una cascata di biquad peaking per banda,
// guadagni scalati da Amount, stereo linked.
class BandEq
{
public:
    void prepare (double newSampleRate, int numChannels);
    void reset();

    // Chiamato dal thread di messaggi: i coefficienti vengono
    // ricostruiti al primo processo successivo (sul thread audio).
    void setGains (const std::array<float, (size_t) SpectralProfile::numBands>& gainsDb, float amount);

    // Tempo di scorrimento dei guadagni (s). 0 = immediato (match statico).
    void setGlide (float seconds);

    void process (juce::AudioBuffer<float>& buffer);

private:
    void rebuildCoefficients (const std::array<float, (size_t) SpectralProfile::numBands>& gainsDb);

    double currentSampleRate = 48000.0;
    int currentNumChannels = 2;

    juce::CriticalSection pendingLock;
    std::array<float, (size_t) SpectralProfile::numBands> pendingGainsDb {};
    float pendingAmount = 1.0f;
    bool pendingValid = false;

    std::array<float, (size_t) SpectralProfile::numBands> targetGainsDb {};
    std::array<float, (size_t) SpectralProfile::numBands> smoothedGainsDb {};
    bool smoothedValid = false;
    long long samplesSinceLastGlide = 0;
    std::atomic<float> glideSeconds { 0.0f };

    std::atomic<bool> dirty { false };
    std::array<bool, (size_t) SpectralProfile::numBands> bandActive {};
    bool bypassAll = true;

    // Storage fisso (16 canali max): prepare non rialloca mai
    // (il thread audio puo' stare dentro process mentre prepare gira).
    static constexpr int maxChannels = 16;
    std::array<std::array<juce::dsp::IIR::Filter<double>, (size_t) SpectralProfile::numBands>, (size_t) maxChannels> filters;

    // Mai nulli: il reset e il processo non devono mai dereferenziare un puntatore nullo.
    juce::dsp::IIR::Coefficients<double>::Ptr passthroughCoeffs { new juce::dsp::IIR::Coefficients<double> (1.0, 0.0, 1.0, 0.0) };
};
