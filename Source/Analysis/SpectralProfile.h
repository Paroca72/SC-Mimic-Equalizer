#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <cmath>

// Forma spettrale appresa: 61 bande logaritmiche 20 Hz - 20 kHz (~1/6 di ottava),
// espressa in dB con la media sottratta (indipendente dal livello).
struct SpectralProfile
{
    static constexpr int numBands = 61;
    static constexpr float minFreq = 20.0f;
    static constexpr float maxFreq = 20000.0f;

    std::array<float, (size_t) numBands> bandsDb {};
    std::array<float, (size_t) numBands> sideDb {};  // curva Side (se hasSide)
    bool hasSide = false;
    juce::String name;
    int version = 2;

    // Bordo inferiore della banda i (0..numBands), in Hz.
    static double bandEdge (int i)
    {
        const double r = (double) maxFreq / (double) minFreq;
        return (double) minFreq * std::pow (r, (double) i / (double) numBands);
    }

    // Frequenza centrale della banda i, in Hz.
    static double bandCenter (int i)
    {
        return std::sqrt (bandEdge (i) * bandEdge (i + 1));
    }

    // Indice della banda che contiene la frequenza f.
    static int bandIndexForFrequency (double f)
    {
        const double r = (double) maxFreq / (double) minFreq;
        const double fClamped = juce::jlimit ((double) minFreq, (double) maxFreq, f);
        const double x = (double) numBands * std::log (fClamped / (double) minFreq) / std::log (r);
        return juce::jlimit (0, numBands - 1, (int) std::floor (x));
    }

    // Converte somme di potenza mediate (linear) nella forma in dB normalizzata.
    static std::array<float, (size_t) numBands> normalizePowers (const std::array<double, (size_t) numBands>& power);

    // Smussa la curva lungo le bande (kernel 1/4-1/2-1/4, n passaggi):
    // rende il profilo realizzabile con filtri musicali e riduce il rumore
    // di analisi per banda.
    static void smooth (std::array<float, (size_t) numBands>& bands, int passes);

    juce::var toJson() const;
    static bool fromJson (const juce::var& source, SpectralProfile& out);
};
