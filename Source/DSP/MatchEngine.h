#pragma once

#include "../Analysis/SpectralProfile.h"
#include <complex>

// Calcola la curva di correzione (dB per banda) che porta
// lo spettro corrente verso lo spettro target, e la raffina
// iterativamente misurando la risposta reale dei filtri.
namespace match
{
    constexpr float maxGainDb = 15.0f;
    constexpr double filterQ = 8.63; // banda ~1/6 di ottava sulla griglia a 61 bande

    // Prima banda correggibile: le bande interamente sotto 30 Hz vengono
    // escluse (rumble; risoluzione FFT insufficiente per correggerle).
    constexpr int firstCorrectableBand = 4; // bordo superiore ~31 Hz

    // Limite globale di intensita': se il delta RMS tra bande supera maxRms,
    // l'intera curva viene ridotta in proporzione (la forma resta). Impedisce
    // che sorgenti molto diverse generino muri di boost/cut udibili come
    // distorsione violenta.
    constexpr double maxCorrectionRmsDb = 6.0;

    inline void limitCorrectionRms (std::array<float, (size_t) SpectralProfile::numBands>& g)
    {
        constexpr int N = SpectralProfile::numBands;
        double sumSq = 0.0;
        for (int i = 0; i < N; ++i)
            sumSq += (double) g[(size_t) i] * g[(size_t) i];
        const double rms = std::sqrt (sumSq / (double) N);
        if (rms > maxCorrectionRmsDb)
        {
            const float scale = (float) (maxCorrectionRmsDb / rms);
            for (int i = 0; i < N; ++i)
                g[(size_t) i] *= scale;
        }
    }

    // Limite nel dominio del segnale: l'energia AGGIUNTA dal filtro, ponderata
    // con la distribuzione energetica reale del segnale per banda, non supera
    // +4 dB (fattore ~1,6 di RMS). Questo e' cio' che l'orecchio sente.
    inline void limitCorrectionEnergy (const std::array<float, (size_t) SpectralProfile::numBands>& current,
                                       std::array<float, (size_t) SpectralProfile::numBands>& g)
    {
        constexpr int N = SpectralProfile::numBands;
        std::array<double, (size_t) N> w {};
        double tot = 0.0;
        for (int b = 0; b < N; ++b)
        {
            w[(size_t) b] = std::pow (10.0, current[(size_t) b] / 10.0);
            tot += w[(size_t) b];
        }
        if (tot <= 0.0)
            return;
        for (int b = 0; b < N; ++b)
            w[(size_t) b] /= tot;

        const double maxExcess = std::pow (10.0, 4.0 / 10.0) - 1.0; // +4 dB di energia
        auto excess = [&]()
        {
            double e = 0.0;
            for (int b = 0; b < N; ++b)
            {
                const double G = std::pow (10.0, g[(size_t) b] / 20.0);
                e += w[(size_t) b] * std::max (0.0, G * G - 1.0);
            }
            return e;
        };

        int guard = 0;
        while (excess() > maxExcess && guard++ < 80)
            for (int b = 0; b < N; ++b)
                g[(size_t) b] *= 0.92f;
    }

    // ===== versioni su array (usate da Mid e Side) =====

    inline std::array<float, (size_t) SpectralProfile::numBands>
    computeCorrection (const std::array<float, (size_t) SpectralProfile::numBands>& target,
                       const std::array<float, (size_t) SpectralProfile::numBands>& current)
    {
        constexpr int N = SpectralProfile::numBands;
        std::array<float, (size_t) N> g {};

        for (int i = 0; i < N; ++i)
            g[(size_t) i] = i < firstCorrectableBand ? 0.0f
                          : juce::jlimit (-maxGainDb, maxGainDb,
                                          target[(size_t) i] - current[(size_t) i]);

        // Smussatura adiacente (3 passaggi, kernel 1/4-1/2-1/4).
        for (int pass = 0; pass < 3; ++pass)
        {
            std::array<float, (size_t) N> s {};
            for (int i = 0; i < N; ++i)
            {
                const float prev = g[(size_t) juce::jmax (0, i - 1)];
                const float next = g[(size_t) juce::jmin (N - 1, i + 1)];
                s[(size_t) i] = 0.25f * prev + 0.5f * g[(size_t) i] + 0.25f * next;
            }
            g = s;
        }

        for (int i = 0; i < N; ++i)
            g[(size_t) i] = juce::jlimit (-maxGainDb, maxGainDb, g[(size_t) i]);

        // Gate SNR: le bande del sorgente oltre 45 dB sotto il suo massimo sono
        // pavimento di rumore: potenziarle amplificherebbe rumore puro. Tagli ammessi.
        float curMax = -1.0e30f;
        for (int i = 0; i < N; ++i)
            curMax = juce::jmax (curMax, current[(size_t) i]);
        const float noiseFloor = curMax - 45.0f;
        for (int i = firstCorrectableBand; i < N; ++i)
            if (current[(size_t) i] < noiseFloor && g[(size_t) i] > 0.0f)
                g[(size_t) i] = 0.0f;

        limitCorrectionRms (g);
        limitCorrectionEnergy (current, g);
        return g;
    }

    inline std::array<float, (size_t) SpectralProfile::numBands>
    refineCorrection (const std::array<float, (size_t) SpectralProfile::numBands>& target,
                      const std::array<float, (size_t) SpectralProfile::numBands>& current,
                      const std::array<float, (size_t) SpectralProfile::numBands>& initialGains,
                      double sampleRate,
                      float amount,
                      int maxIterations = 12)
    {
        constexpr int N = SpectralProfile::numBands;
        constexpr int gridPoints = 2400;
        std::array<float, (size_t) N> g = initialGains;

        if (sampleRate <= 0.0)
            return g;

        // griglia log di valutazione + banda di appartenenza
        std::array<double, (size_t) gridPoints> cos1 {}, sin1 {}, cos2 {}, sin2 {};
        std::array<int, (size_t) gridPoints> gridBand {};
        for (int i = 0; i < gridPoints; ++i)
        {
            const double f = SpectralProfile::minFreq
                           * std::pow (SpectralProfile::maxFreq / SpectralProfile::minFreq,
                                       (double) i / (double) (gridPoints - 1));
            const double w = juce::MathConstants<double>::twoPi * f / sampleRate;
            cos1[(size_t) i] = std::cos (w);
            sin1[(size_t) i] = std::sin (w);
            cos2[(size_t) i] = std::cos (2.0 * w);
            sin2[(size_t) i] = std::sin (2.0 * w);
            gridBand[(size_t) i] = SpectralProfile::bandIndexForFrequency (f);
        }

        std::array<int, (size_t) N> gridCount {};
        for (int i = 0; i < gridPoints; ++i)
            ++gridCount[(size_t) gridBand[(size_t) i]];

        // stesso gate SNR di computeCorrection: niente boost delle bande rumorose
        float curMax = -1.0e30f;
        for (int b = 0; b < N; ++b)
            curMax = juce::jmax (curMax, current[(size_t) b]);
        const float noiseFloor = curMax - 45.0f;

        for (int iteration = 0; iteration < maxIterations; ++iteration)
        {
            // coefficienti dei filtri con i guadagni correnti
            std::array<juce::dsp::IIR::Coefficients<double>::Ptr, (size_t) N> coeffs;
            for (int b = firstCorrectableBand; b < N; ++b)
                if (std::abs (g[(size_t) b] * amount) > 0.01f)
                    coeffs[(size_t) b] = juce::dsp::IIR::Coefficients<double>::makePeakFilter (
                        sampleRate, SpectralProfile::bandCenter (b), filterQ,
                        (double) juce::Decibels::decibelsToGain (g[(size_t) b] * amount));

            // energia per banda della risposta composita
            std::array<double, (size_t) N> acc {};
            for (int i = 0; i < gridPoints; ++i)
            {
                const size_t gi = (size_t) i;
                const double c1 = cos1[gi], s1 = sin1[gi], c2 = cos2[gi], s2 = sin2[gi];
                double h2 = 1.0;
                for (int b = firstCorrectableBand; b < N; ++b)
                {
                    const auto& c = coeffs[(size_t) b];
                    if (c == nullptr)
                        continue;
                    const auto* r = c->getRawCoefficients();
                    const double num = (r[0] + r[1] * c1 + r[2] * c2) * (r[0] + r[1] * c1 + r[2] * c2)
                                     + (r[1] * s1 + r[2] * s2) * (r[1] * s1 + r[2] * s2);
                    const double den = (1.0 + r[3] * c1 + r[4] * c2) * (1.0 + r[3] * c1 + r[4] * c2)
                                     + (r[3] * s1 + r[4] * s2) * (r[3] * s1 + r[4] * s2);
                    h2 *= num / den;
                }
                acc[(size_t) gridBand[gi]] += h2;
            }

            // filtro in dB della banda, smussato come farebbe l'analisi
            std::array<double, (size_t) N> filtDb {};
            double filtMean = 0.0;
            for (int b = 0; b < N; ++b)
            {
                filtDb[(size_t) b] = gridCount[(size_t) b] > 0
                                   ? 10.0 * std::log10 (acc[(size_t) b] / (double) gridCount[(size_t) b])
                                   : 0.0;
                filtMean += filtDb[(size_t) b];
            }
            filtMean /= (double) N;

            // residuo verso il target e aggiornamento dei guadagni
            double worst = 0.0;
            for (int b = firstCorrectableBand; b < N; ++b)
            {
                const double achieved = current[(size_t) b] + (filtDb[(size_t) b] - filtMean);
                const double residual = target[(size_t) b] - achieved;
                worst = juce::jmax (worst, std::abs (residual));
                if (current[(size_t) b] < noiseFloor && residual > 0.0)
                    continue; // non potenziare il pavimento di rumore
                g[(size_t) b] = juce::jlimit (-maxGainDb, maxGainDb,
                                              g[(size_t) b] + (float) (0.9 * residual));
            }

            limitCorrectionRms (g);
            limitCorrectionEnergy (current, g);

            if (worst < 0.05)
                break;
        }

        // Sicurezza d'ascolto: la risposta composita (bande sovrapposte si
        // sommano) non deve superare +18 dB rispetto alla media; se la supera,
        // tutti i guadagni vengono ridotti in proporzione.
        double peakRel = 0.0;
        {
            // rivaluta la risposta composita finale
            std::array<juce::dsp::IIR::Coefficients<double>::Ptr, (size_t) N> coeffs;
            for (int b = firstCorrectableBand; b < N; ++b)
                if (std::abs (g[(size_t) b] * amount) > 0.01f)
                    coeffs[(size_t) b] = juce::dsp::IIR::Coefficients<double>::makePeakFilter (
                        sampleRate, SpectralProfile::bandCenter (b), filterQ,
                        (double) juce::Decibels::decibelsToGain (g[(size_t) b] * amount));

            std::array<double, (size_t) N> acc {};
            for (int i = 0; i < gridPoints; ++i)
            {
                const size_t gi = (size_t) i;
                const double c1 = cos1[gi], s1 = sin1[gi], c2 = cos2[gi], s2 = sin2[gi];
                double h2 = 1.0;
                for (int b = firstCorrectableBand; b < N; ++b)
                {
                    const auto& c = coeffs[(size_t) b];
                    if (c == nullptr)
                        continue;
                    const auto* r = c->getRawCoefficients();
                    const double num = (r[0] + r[1] * c1 + r[2] * c2) * (r[0] + r[1] * c1 + r[2] * c2)
                                     + (r[1] * s1 + r[2] * s2) * (r[1] * s1 + r[2] * s2);
                    const double den = (1.0 + r[3] * c1 + r[4] * c2) * (1.0 + r[3] * c1 + r[4] * c2)
                                     + (r[3] * s1 + r[4] * s2) * (r[3] * s1 + r[4] * s2);
                    h2 *= num / den;
                }
                acc[(size_t) gridBand[gi]] += h2;
            }

            double filtMean = 0.0;
            std::array<double, (size_t) N> filtDbFinal {};
            for (int b = 0; b < N; ++b)
            {
                filtDbFinal[(size_t) b] = gridCount[(size_t) b] > 0
                                   ? 10.0 * std::log10 (acc[(size_t) b] / (double) gridCount[(size_t) b])
                                   : 0.0;
                filtMean += filtDbFinal[(size_t) b];
            }
            filtMean /= (double) N;
            for (int b = 0; b < N; ++b)
                peakRel = juce::jmax (peakRel, filtDbFinal[(size_t) b] - filtMean);
        }

        constexpr double compositeCapDb = 18.0;
        if (peakRel > compositeCapDb)
        {
            const float scale = (float) (compositeCapDb / peakRel);
            for (int b = 0; b < N; ++b)
                g[(size_t) b] *= scale;
        }

        return g;
    }

    // ===== versioni su struct (delegano) =====

    inline std::array<float, (size_t) SpectralProfile::numBands>
    computeCorrection (const SpectralProfile& target, const SpectralProfile& current)
    {
        return computeCorrection (target.bandsDb, current.bandsDb);
    }

    inline std::array<float, (size_t) SpectralProfile::numBands>
    refineCorrection (const SpectralProfile& target,
                      const SpectralProfile& current,
                      const std::array<float, (size_t) SpectralProfile::numBands>& initialGains,
                      double sampleRate,
                      float amount,
                      int maxIterations = 12)
    {
        return refineCorrection (target.bandsDb, current.bandsDb, initialGains, sampleRate, amount, maxIterations);
    }
}
