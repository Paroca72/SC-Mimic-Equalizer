#include <juce_dsp/juce_dsp.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <iostream>
#include "PluginProcessor.h"
#include "Analysis/SpectrumAnalyzer.h"
#include "DSP/MatchEngine.h"
#include "DSP/BandEq.h"

static int failures = 0;

#define CHECK(cond, msg) \
    do { if (! (cond)) { ++failures; std::cout << "FALLITO: " msg "\n"; } \
         else { std::cout << "ok: " msg "\n"; } } while (false)

static constexpr double fs = 48000.0;

static juce::AudioBuffer<float> makeSine (double freq, double seconds, float amplitude)
{
    juce::AudioBuffer<float> buf (2, (int) (fs * seconds));
    for (int ch = 0; ch < buf.getNumChannels(); ++ch)
    {
        auto* d = buf.getWritePointer (ch);
        for (int s = 0; s < buf.getNumSamples(); ++s)
            d[s] = amplitude * (float) std::sin (juce::MathConstants<double>::twoPi * freq * (double) s / fs);
    }
    return buf;
}

static juce::AudioBuffer<float> makeComb (double seconds, float amplitude)
{
    juce::AudioBuffer<float> buf (2, (int) (fs * seconds));
    for (int ch = 0; ch < buf.getNumChannels(); ++ch)
    {
        auto* d = buf.getWritePointer (ch);
        for (int s = 0; s < buf.getNumSamples(); ++s)
        {
            double v = 0.0;
            for (int b = 0; b < SpectralProfile::numBands; ++b)
                v += amplitude * std::sin (juce::MathConstants<double>::twoPi * SpectralProfile::bandCenter (b) * (double) s / fs);
            d[s] = (float) (v / (double) SpectralProfile::numBands);
        }
    }
    return buf;
}

static void feed (SpectrumAnalyzer& a, const juce::AudioBuffer<float>& buf)
{
    a.process (buf.getArrayOfReadPointers(), buf.getNumChannels(), buf.getNumSamples());
}

static double rms (const juce::AudioBuffer<float>& buf, int startSample, int numSamples)
{
    double acc = 0.0;
    for (int ch = 0; ch < buf.getNumChannels(); ++ch)
    {
        auto* d = buf.getReadPointer (ch);
        for (int s = startSample; s < startSample + numSamples; ++s)
            acc += (double) d[s] * d[s];
    }
    return std::sqrt (acc / (double) (numSamples * buf.getNumChannels()));
}

int main()
{
    std::cout << std::unitbuf; // flush immediato: serve se qualcosa crasha
    // --- Test 1: sine 100 Hz -> banda attesa ---
    {
        SpectrumAnalyzer a;
        a.prepare (fs);
        feed (a, makeSine (100.0, 2.0, 0.5f));
        const auto p = a.getAveragedProfile();
        int argmax = 0;
        for (int i = 0; i < SpectralProfile::numBands; ++i)
            if (p.bandsDb[(size_t) i] > p.bandsDb[(size_t) argmax]) argmax = i;
        CHECK (a.getFrameCount() > 20, "analyzer accumula frame");
        CHECK (argmax == SpectralProfile::bandIndexForFrequency (100.0), "sine 100 Hz cade nella banda attesa");
    }

    // --- Test 2: invarianza di livello della forma ---
    {
        SpectrumAnalyzer a1, a2;
        a1.prepare (fs);
        a2.prepare (fs);
        feed (a1, makeComb (2.0, 1.0f));
        feed (a2, makeComb (2.0, 0.25f));
        const auto p1 = a1.getAveragedProfile();
        const auto p2 = a2.getAveragedProfile();
        float maxDiff = 0.0f;
        for (int i = 0; i < SpectralProfile::numBands; ++i)
            maxDiff = juce::jmax (maxDiff, std::abs (p1.bandsDb[(size_t) i] - p2.bandsDb[(size_t) i]));
        CHECK (maxDiff < 1.0f, "forma invariante al livello (max diff " + std::to_string (maxDiff) + " dB)");
    }

    // --- Test 3: clamp e smussatura del MatchEngine ---
    {
        SpectralProfile target, current;
        target.bandsDb.fill (0.0f);
        current.bandsDb.fill (0.0f);
        target.bandsDb[15] = 30.0f;   // delta enorme -> deve essere clampato a +12
        target.bandsDb[20] = 3.0f;    // spike isolato -> smussatura lo riduce
        const auto g = match::computeCorrection (target, current);
        float maxAbs = 0.0f;
        for (int i = 0; i < SpectralProfile::numBands; ++i)
            maxAbs = juce::jmax (maxAbs, std::abs (g[(size_t) i]));
        CHECK (g[15] <= match::maxGainDb + 1.0e-4f, "clamp a +12 dB rispettato");
        CHECK (maxAbs <= match::maxGainDb + 1.0e-4f, "nessun guadagno oltre il clamp");
        CHECK (g[20] < 2.9f && g[20] > 0.7f, "spike isolato smussato (g[20] = " + std::to_string (g[20]) + ")");
    }

    // --- Test 4: BandEq in passthrough con guadagni a zero ---
    {
        BandEq eq;
        eq.prepare (fs, 2);
        auto buf = makeSine (440.0, 1.0, 0.4f);
        auto original = buf;
        std::array<float, (size_t) SpectralProfile::numBands> zeros {};
        eq.setGains (zeros, 1.0f);
        eq.process (buf);
        bool identical = true;
        for (int ch = 0; ch < 2 && identical; ++ch)
            for (int s = 0; s < buf.getNumSamples(); ++s)
                if (buf.getReadPointer (ch)[s] != original.getReadPointer (ch)[s]) { identical = false; break; }
        CHECK (identical, "guadagni a zero = passthrough esatto");
    }

    // --- Test 5: boost +12 dB sulla banda di 1 kHz ---
    {
        BandEq eq;
        eq.prepare (fs, 2);
        auto buf = makeSine (1000.0, 2.0, 0.2f);
        std::array<float, (size_t) SpectralProfile::numBands> gains {};
        gains[(size_t) SpectralProfile::bandIndexForFrequency (1000.0)] = 12.0f;
        eq.setGains (gains, 1.0f);
        eq.process (buf);
        const double inRms = 0.2 / std::sqrt (2.0);
        const double outRms = rms (buf, buf.getNumSamples() - fs, fs); // ultimo secondo
        const double ratio = outRms / inRms;
        const double expected = std::pow (10.0, 12.0 / 20.0); // ~3.98
        CHECK (ratio > expected * 0.9 && ratio < expected * 1.1,
               "boost +12 dB a 1 kHz (ratio " + std::to_string (ratio) + ")");
    }

    // --- Test 6: Amount riduce la correzione ---
    {
        BandEq eq;
        eq.prepare (fs, 2);
        auto buf1 = makeSine (1000.0, 2.0, 0.2f);
        auto buf2 = buf1;
        std::array<float, (size_t) SpectralProfile::numBands> gains {};
        gains[(size_t) SpectralProfile::bandIndexForFrequency (1000.0)] = 12.0f;
        eq.setGains (gains, 0.5f);
        eq.process (buf2);
        const double inRms = 0.2 / std::sqrt (2.0);
        const double r1 = rms (buf1, buf1.getNumSamples() - fs, fs) / inRms;
        const double r2 = rms (buf2, buf2.getNumSamples() - fs, fs) / inRms;
        std::cout << "  r1 (senza eq) = " << r1 << ", r2 (50%) = " << r2 << "\n";
        CHECK (r2 > 1.7 && r2 < 2.3, "Amount 50% = boost dimezzato (~+6 dB)");
    }

    // --- Test 7b: glide dei guadagni (meccanica Live) ---
    {
        BandEq eq;
        eq.prepare (fs, 2);
        eq.setGlide (0.5f);
        auto buf = makeSine (1000.0, 3.0, 0.2f);
        std::array<float, (size_t) SpectralProfile::numBands> gains {};
        gains[(size_t) SpectralProfile::bandIndexForFrequency (1000.0)] = 12.0f;
        eq.setGains (gains, 1.0f);
        eq.process (buf);
        const double inRms = 0.2 / std::sqrt (2.0);
        const double outRms = rms (buf, buf.getNumSamples() - fs, fs); // ultimo secondo
        const double ratio = outRms / inRms;
        const double expected = std::pow (10.0, 12.0 / 20.0);
        CHECK (ratio > 1.6 && ratio < expected * 1.05,
               "glide: boost in convergenza (ratio " + std::to_string (ratio) + ")");
    }

    // --- Test 8: convergenza in loop chiuso del match (flusso reale) ---
    {
        auto makeNoise = [] (double cutoff, double seconds)
        {
            juce::AudioBuffer<float> buf (2, (int) (fs * seconds));
            juce::Random rng (42);
            const double a = 1.0 - std::exp (-juce::MathConstants<double>::twoPi * cutoff / fs);
            for (int ch = 0; ch < buf.getNumChannels(); ++ch)
            {
                double y = 0.0;
                auto* d = buf.getWritePointer (ch);
                for (int s = 0; s < buf.getNumSamples(); ++s)
                {
                    const double x = rng.nextFloat() * 2.0f - 1.0f;
                    y += a * (x - y);
                    d[s] = (float) y;
                }
            }
            return buf;
        };

        SpectrumAnalyzer aT, aC;
        aT.prepare (fs);
        aC.prepare (fs);
        feed (aT, makeNoise (1500.0, 4.0));   // riferimento piu' scuro
        feed (aC, makeNoise (4000.0, 4.0));   // sorgente piu' chiara
        const auto target = aT.getAveragedProfile();
        const auto current = aC.getAveragedProfile();
        auto gains = match::computeCorrection (target, current);
        gains = match::refineCorrection (target, current, gains, fs, 1.0f, 20);

        BandEq eq;
        eq.prepare (fs, 2);
        eq.setGains (gains, 1.0f);
        auto buf = makeNoise (4000.0, 4.0);
        eq.process (buf);

        SpectrumAnalyzer aO;
        aO.prepare (fs);
        feed (aO, buf);
        const auto out = aO.getAveragedProfile();

        double sum = 0.0, maxErr = 0.0;
        for (int i = 0; i < SpectralProfile::numBands; ++i)
        {
            const double e = std::abs (out.bandsDb[(size_t) i] - target.bandsDb[(size_t) i]);
            sum += e;
            maxErr = juce::jmax (maxErr, e);
        }
        const double meanErr = sum / SpectralProfile::numBands;
        std::cout << "  errore medio = " << meanErr << " dB, max = " << maxErr << " dB\n";
        CHECK (meanErr < 2.0 && maxErr < 5.0, "match raffinato in loop chiuso converge (intensita' limitata)");
    }

    // --- Test 8b: loop chiuso su target a zigzag (case reale ostico) ---
    {
        auto makeCombAlt = [] (float oddScale, double seconds)
        {
            juce::AudioBuffer<float> buf (2, (int) (fs * seconds));
            for (int ch = 0; ch < buf.getNumChannels(); ++ch)
            {
                auto* d = buf.getWritePointer (ch);
                for (int s = 0; s < buf.getNumSamples(); ++s)
                {
                    double v = 0.0;
                    for (int b = 0; b < SpectralProfile::numBands; ++b)
                    {
                        const float amp = (b % 2 == 0) ? 1.0f : oddScale;
                        v += amp * std::sin (juce::MathConstants<double>::twoPi * SpectralProfile::bandCenter (b) * (double) s / fs);
                    }
                    d[s] = (float) (v / (double) SpectralProfile::numBands);
                }
            }
            return buf;
        };

        SpectrumAnalyzer aT, aC;
        aT.prepare (fs);
        aC.prepare (fs);
        feed (aT, makeCombAlt (0.35f, 4.0));   // riferimento a zigzag (parziali alterni)
        feed (aC, makeCombAlt (1.0f, 4.0));    // sorgente piatta
        const auto target = aT.getAveragedProfile();
        const auto current = aC.getAveragedProfile();
        auto gains = match::computeCorrection (target, current);
        gains = match::refineCorrection (target, current, gains, fs, 1.0f, 20);

        BandEq eq;
        eq.prepare (fs, 2);
        eq.setGains (gains, 1.0f);
        auto buf = makeCombAlt (1.0f, 4.0);
        eq.process (buf);

        SpectrumAnalyzer aO;
        aO.prepare (fs);
        feed (aO, buf);
        const auto out = aO.getAveragedProfile();

        double sum = 0.0, maxErr = 0.0;
        for (int i = 0; i < SpectralProfile::numBands; ++i)
        {
            const double e = std::abs (out.bandsDb[(size_t) i] - target.bandsDb[(size_t) i]);
            sum += e;
            maxErr = juce::jmax (maxErr, e);
        }
        const double meanErr = sum / SpectralProfile::numBands;
        std::cout << "  zigzag: errore medio = " << meanErr << " dB, max = " << maxErr << " dB\n";
        CHECK (meanErr < 2.0 && maxErr < 5.0, "match converge anche su curve dentate (intensita' limitata)");
    }

    // --- Test 10: loop chiuso Mid/Side completo ---
    {
        auto makeMSBuffer = [] (double midCutoff, double sideCutoff, double seconds)
        {
            juce::AudioBuffer<float> buf (2, (int) (fs * seconds));
            juce::Random rng (7);
            const double am = 1.0 - std::exp (-juce::MathConstants<double>::twoPi * midCutoff / fs);
            const double as = 1.0 - std::exp (-juce::MathConstants<double>::twoPi * sideCutoff / fs);
            double ym = 0.0, ys = 0.0;
            auto* l = buf.getWritePointer (0);
            auto* r = buf.getWritePointer (1);
            for (int s = 0; s < buf.getNumSamples(); ++s)
            {
                const double xm = rng.nextFloat() * 2.0f - 1.0f;
                const double xs = rng.nextFloat() * 2.0f - 1.0f;
                ym += am * (xm - ym);
                ys += as * (xs - ys);
                l[s] = (float) (ym + ys) * 0.5f;
                r[s] = (float) (ym - ys) * 0.5f;
            }
            return buf;
        };

        auto splitAndFeed = [] (const juce::AudioBuffer<float>& buf, SpectrumAnalyzer& am, SpectrumAnalyzer& asf)
        {
            const int n = buf.getNumSamples();
            juce::AudioBuffer<float> mid (1, n), side (1, n);
            const auto* l = buf.getReadPointer (0);
            const auto* r = buf.getReadPointer (1);
            for (int i = 0; i < n; ++i)
            {
                mid.setSample (0, i, (l[i] + r[i]) * 0.5f);
                side.setSample (0, i, (l[i] - r[i]) * 0.5f);
            }
            am.process (mid.getArrayOfReadPointers(), 1, n);
            asf.process (side.getArrayOfReadPointers(), 1, n);
        };

        SpectrumAnalyzer tM, tS, cM, cS, oM, oS;
        for (auto* a : { &tM, &tS, &cM, &cS, &oM, &oS })
            a->prepare (fs);

        const auto tgt = makeMSBuffer (1500.0, 600.0, 4.0);   // riferimento
        splitAndFeed (tgt, tM, tS);
        const auto cur = makeMSBuffer (3000.0, 250.0, 4.0);   // destinazione diversa
        splitAndFeed (cur, cM, cS);

        auto gM = match::computeCorrection (tM.getAveragedProfile(), cM.getAveragedProfile());
        auto gS = match::computeCorrection (tS.getAveragedProfile(), cS.getAveragedProfile());
        gM = match::refineCorrection (tM.getAveragedProfile(), cM.getAveragedProfile(), gM, fs, 1.0f, 20);
        gS = match::refineCorrection (tS.getAveragedProfile(), cS.getAveragedProfile(), gS, fs, 1.0f, 20);

        BandEq eqM, eqS;
        eqM.prepare (fs, 1);
        eqS.prepare (fs, 1);
        eqM.setGains (gM, 1.0f);
        eqS.setGains (gS, 1.0f);

        const int n = cur.getNumSamples();
        juce::AudioBuffer<float> mid (1, n), side (1, n);
        {
            const auto* l = cur.getReadPointer (0);
            const auto* r = cur.getReadPointer (1);
            for (int i = 0; i < n; ++i)
            {
                mid.setSample (0, i, (l[i] + r[i]) * 0.5f);
                side.setSample (0, i, (l[i] - r[i]) * 0.5f);
            }
        }
        eqM.process (mid);
        eqS.process (side);

        juce::AudioBuffer<float> out (2, n);
        {
            const auto* m = mid.getReadPointer (0);
            const auto* sd = side.getReadPointer (0);
            auto* l = out.getWritePointer (0);
            auto* r = out.getWritePointer (1);
            for (int i = 0; i < n; ++i)
            {
                l[i] = m[i] + sd[i];
                r[i] = m[i] - sd[i];
            }
        }
        splitAndFeed (out, oM, oS);

        auto bandError = [] (const SpectrumAnalyzer& a, const SpectrumAnalyzer& b)
        {
            const auto pa = a.getAveragedProfile();
            const auto pb = b.getAveragedProfile();
            double sum = 0.0, mx = 0.0;
            for (int i = 0; i < SpectralProfile::numBands; ++i)
            {
                const double e = std::abs (pa.bandsDb[(size_t) i] - pb.bandsDb[(size_t) i]);
                sum += e;
                mx = juce::jmax (mx, e);
            }
            return std::pair<double, double> { sum / SpectralProfile::numBands, mx };
        };

        const auto [em, xm] = bandError (oM, tM);
        const auto [es, xs] = bandError (oS, tS);
        std::cout << "  M/S: Mid medio = " << em << " dB, Side medio = " << es << " dB\n";
        CHECK (em < 2.0 && xm < 5.0, "loop chiuso M/S: Mid converge (intensita' limitata)");
        CHECK (es < 2.0 && xs < 5.0, "loop chiuso M/S: Side converge (intensita' limitata)");
    }

    // --- Test 11: gate SNR - le bande dentro una regione quasi muta larga non
    //     vengono potenziate (lo smussamento alza solo i bordi, perche' WYSIWYG) ---
    {
        auto makeCombSparse = [] (int quietFrom, int quietTo, double seconds)
        {
            juce::AudioBuffer<float> buf (2, (int) (fs * seconds));
            for (int ch = 0; ch < buf.getNumChannels(); ++ch)
            {
                auto* d = buf.getWritePointer (ch);
                for (int s = 0; s < buf.getNumSamples(); ++s)
                {
                    double v = 0.0;
                    for (int b = 0; b < SpectralProfile::numBands; ++b)
                    {
                        const float amp = (b >= quietFrom && b <= quietTo) ? 0.002f : 1.0f;
                        v += amp * std::sin (juce::MathConstants<double>::twoPi * SpectralProfile::bandCenter (b) * (double) s / fs);
                    }
                    d[s] = (float) (v / (double) SpectralProfile::numBands);
                }
            }
            return buf;
        };

        SpectrumAnalyzer aT, aC;
        aT.prepare (fs);
        aC.prepare (fs);
        feed (aT, makeCombSparse (-1, -1, 4.0));  // target piatto
        feed (aC, makeCombSparse (25, 40, 4.0));  // sorgente con regione 25-40 quasi muta
        const auto gains = match::computeCorrection (aT.getAveragedProfile(), aC.getAveragedProfile());
        CHECK (gains[(size_t) 30] <= 0.5f,
               "gate SNR: regione quasi muta non potenziata (g[30] = " + std::to_string (gains[(size_t) 30]) + ")");
    }

    // --- Test 13: flusso completo sul processor (come l'uso reale) ---
    if (true)
    {
        auto makeMSBuffer = [] (double midCutoff, double sideCutoff, double seconds, int startSeed = 7)
        {
            juce::AudioBuffer<float> buf (2, (int) (fs * seconds));
            juce::Random rng (startSeed);
            const double am = 1.0 - std::exp (-juce::MathConstants<double>::twoPi * midCutoff / fs);
            const double as = 1.0 - std::exp (-juce::MathConstants<double>::twoPi * sideCutoff / fs);
            double ym = 0.0, ys = 0.0;
            auto* l = buf.getWritePointer (0);
            auto* r = buf.getWritePointer (1);
            for (int s = 0; s < buf.getNumSamples(); ++s)
            {
                const double xm = rng.nextFloat() * 2.0f - 1.0f;
                const double xs = rng.nextFloat() * 2.0f - 1.0f;
                ym += am * (xm - ym);
                ys += as * (xs - ys);
                l[s] = (float) (ym + ys) * 0.5f;
                r[s] = (float) (ym - ys) * 0.5f;
            }
            return buf;
        };

        auto feedProcessor = [] (SCEqualizerAudioProcessor& proc, juce::AudioBuffer<float>& buf)
        {
            juce::MidiBuffer midi;
            const int n = buf.getNumSamples();
            for (int start = 0; start < n; start += 512)
            {
                const int count = juce::jmin (512, n - start);
                juce::AudioBuffer<float> chunk (2, count);
                for (int ch = 0; ch < 2; ++ch)
                    chunk.copyFrom (ch, 0, buf.getReadPointer (ch) + start, count);
                proc.processBlock (chunk, midi);
                for (int ch = 0; ch < 2; ++ch)
                    buf.copyFrom (ch, start, chunk.getReadPointer (ch), count);
            }
        };

        auto rmsOf = [] (const juce::AudioBuffer<float>& buf)
        {
            double acc = 0.0;
            for (int ch = 0; ch < buf.getNumChannels(); ++ch)
                for (int s = 0; s < buf.getNumSamples(); ++s)
                    acc += (double) buf.getReadPointer (ch)[s] * buf.getReadPointer (ch)[s];
            return std::sqrt (acc / (double) ((size_t) buf.getNumSamples() * (size_t) buf.getNumChannels()));
        };

        auto procOwner = std::make_unique<SCEqualizerAudioProcessor>(); // heap: ~500 KB di storage fisso
        auto& proc = *procOwner;
        proc.prepareToPlay (fs, 512);

        // 1) learn sul riferimento
        proc.startLearning();
        auto tgtSig = makeMSBuffer (1500.0, 600.0, 4.0, 7);
        feedProcessor (proc, tgtSig);
        juce::String err;
        CHECK (proc.finalizeLearning ("test", err), "learn completa nel processor");

        // 2) match sulla destinazione
        CHECK (proc.startMatch (err), "match parte nel processor");
        auto dstSig = makeMSBuffer (3000.0, 250.0, 3.0, 99);
        feedProcessor (proc, dstSig);
        proc.stopMatchAndApply();

        // raffinamento (come fa l'editor sul matchDone)
        auto refined = match::refineCorrection (proc.getTarget(), proc.getMatchedSource(),
                                                proc.getCorrection(), fs, proc.getAppliedAmount(), 20);
        {
            double s = 0.0;
            for (int i = 0; i < SpectralProfile::numBands; ++i)
                s += (double) refined[(size_t) i] * refined[(size_t) i];
            std::cout << "  rms guadagni raffinati = " << std::sqrt (s / SpectralProfile::numBands) << " dB\n";
            std::cout << "  guadagni Mid [0..60]: ";
            for (int i = 0; i < SpectralProfile::numBands; ++i) std::cout << (int) refined[(size_t) i] << ",";
            std::cout << "\n";
            if (proc.isSideMatched())
            {
                std::cout << "  guadagni Side [0..60]: ";
                for (int i = 0; i < SpectralProfile::numBands; ++i) std::cout << (int) proc.getCorrectionSide()[(size_t) i] << ",";
                std::cout << "\n";
            }
        }
        proc.applyRefinedCorrection (refined);
        if (proc.isSideMatched())
        {
            auto rs = match::refineCorrection (proc.getTargetSide(), proc.getMatchedSourceSide(),
                                               proc.getCorrectionSide(), fs, proc.getAppliedAmount(), 20);
            proc.applyRefinedCorrectionSide (rs);
        }

        // 3) riproduzione: l'output non deve essere silenzioso ne' urlare
        auto out = makeMSBuffer (3000.0, 250.0, 2.0, 99);
        const double inRms = rmsOf (out);
        feedProcessor (proc, out);
        {
            double s = 0.0;
            const auto& c = proc.getCorrection();
            for (int i = 0; i < SpectralProfile::numBands; ++i) s += (double) c[(size_t) i] * c[(size_t) i];
            std::cout << "  DOPO il feed: rms correzione = " << std::sqrt (s / SpectralProfile::numBands) << " dB\n";
        }
        const double outRms = rmsOf (out);
        // dove sta l'energia dell'output?
        {
            SpectrumAnalyzer aOut;
            aOut.prepare (fs);
            feed (aOut, out);
            const auto p = aOut.getAveragedProfile();
            std::cout << "  profilo OUT (dB): ";
            for (int i = 0; i < SpectralProfile::numBands; ++i) std::cout << (int) p.bandsDb[(size_t) i] << ",";
            std::cout << "\n";
        }
        std::cout << "  processor: inRms = " << inRms << ", outRms = " << outRms << "\n";
        CHECK (outRms > 0.05 * inRms, "output non silenzioso dopo il match");
        CHECK (outRms < 3.0 * inRms + 0.01, "output non esplode dopo il match");

        // 4) stop/play: il match deve sopravvivere al re-prepare
        proc.prepareToPlay (fs, 512);
        auto out2 = makeMSBuffer (3000.0, 250.0, 2.0, 99);
        const double inRms2 = rmsOf (out2);
        feedProcessor (proc, out2);
        const double outRms2 = rmsOf (out2);
        std::cout << "  dopo re-prepare: outRms = " << outRms2 << " (prima " << outRms << ")\n";
        CHECK (std::abs (outRms2 - outRms) < 0.05 * outRms + 0.001,
               "il match sopravvive allo stop/play (re-prepare)");

        // --- Test 14: limiter standalone (identico al processor) ---
        {
            juce::dsp::Limiter<float> lim;
            lim.prepare ({ fs, 2, 1024 });
            lim.setThreshold (-0.5f);
            lim.setRelease (30.0f);
            lim.reset();
            auto sig = makeMSBuffer (3000.0, 250.0, 2.0, 99);
            const double inR = rmsOf (sig);
            juce::MidiBuffer midi;
            for (int start = 0; start < sig.getNumSamples(); start += 512)
            {
                const int count = juce::jmin (512, sig.getNumSamples() - start);
                juce::AudioBuffer<float> chunk (2, count);
                for (int ch = 0; ch < 2; ++ch)
                    chunk.copyFrom (ch, 0, sig.getReadPointer (ch) + start, count);
                juce::dsp::AudioBlock<float> blk (chunk);
                lim.process (juce::dsp::ProcessContextReplacing<float> (blk));
                for (int ch = 0; ch < 2; ++ch)
                    sig.copyFrom (ch, start, chunk.getReadPointer (ch), count);
            }
            const double outR = rmsOf (sig);
            std::cout << "  limiter: inRms = " << inR << ", outRms = " << outR << "\n";
            CHECK (outR < 1.0, "limiter non esplode da solo");
        }
    }

    // --- Test 15: stabilita' di lungo periodo (30 s) con correzione reale ---
    {
        auto makeNoise = [] (double cutoff, double seconds)
        {
            juce::AudioBuffer<float> buf (2, (int) (fs * seconds));
            juce::Random rng (11);
            const double a = 1.0 - std::exp (-juce::MathConstants<double>::twoPi * cutoff / fs);
            for (int ch = 0; ch < buf.getNumChannels(); ++ch)
            {
                double y = 0.0;
                auto* d = buf.getWritePointer (ch);
                for (int s = 0; s < buf.getNumSamples(); ++s)
                {
                    const double x = rng.nextFloat() * 2.0f - 1.0f;
                    y += a * (x - y);
                    d[s] = (float) y;
                }
            }
            return buf;
        };

        SpectrumAnalyzer aT, aC;
        aT.prepare (fs);
        aC.prepare (fs);
        auto tgtSig = makeNoise (1500.0, 4.0);
        auto curSig = makeNoise (3000.0, 4.0);
        feed (aT, tgtSig);
        feed (aC, curSig);
        auto g = match::computeCorrection (aT.getAveragedProfile(), aC.getAveragedProfile());
        g = match::refineCorrection (aT.getAveragedProfile(), aC.getAveragedProfile(), g, fs, 1.0f, 20);

        BandEq eq;
        eq.prepare (fs, 2);
        eq.setGains (g, 1.0f);
        auto buf = makeNoise (3000.0, 30.0);
        juce::MidiBuffer midi;
        double lastRms = 0.0;
        bool okStable = true;
        for (int start = 0; start + 512 <= buf.getNumSamples(); start += 512)
        {
            juce::AudioBuffer<float> chunk (2, 512);
            for (int ch = 0; ch < 2; ++ch)
                chunk.copyFrom (ch, 0, buf.getReadPointer (ch) + start, 512);
            eq.process (chunk);
            double acc = 0.0;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < 512; ++i)
                { double v = chunk.getReadPointer (ch)[i]; acc += v * v; }
            const double r = std::sqrt (acc / (double) (512 * 2));
            if (r > 1.5) { okStable = false; std::cout << "  ESPLOSO al blocco " << (start / 512) << ": rms = " << r << "\n"; break; }
            lastRms = r;
        }
        std::cout << "  30 s di processamento: ultimo rms = " << lastRms << "\n";
        CHECK (okStable, "catena stabile su 30 secondi");
    }

    // --- Test 16: learn e match sul MEDesimo segnale: correzione ~0, output = input ---
    {
        auto makeMSBuffer = [] (double midCutoff, double sideCutoff, double seconds, int startSeed = 7)
        {
            juce::AudioBuffer<float> buf (2, (int) (fs * seconds));
            juce::Random rng (startSeed);
            const double am = 1.0 - std::exp (-juce::MathConstants<double>::twoPi * midCutoff / fs);
            const double as = 1.0 - std::exp (-juce::MathConstants<double>::twoPi * sideCutoff / fs);
            double ym = 0.0, ys = 0.0;
            auto* l = buf.getWritePointer (0);
            auto* r = buf.getWritePointer (1);
            for (int s = 0; s < buf.getNumSamples(); ++s)
            {
                const double xm = rng.nextFloat() * 2.0f - 1.0f;
                const double xs = rng.nextFloat() * 2.0f - 1.0f;
                ym += am * (xm - ym);
                ys += as * (xs - ys);
                l[s] = (float) (ym + ys) * 0.5f;
                r[s] = (float) (ym - ys) * 0.5f;
            }
            return buf;
        };

        auto feedProcessor = [] (SCEqualizerAudioProcessor& proc, juce::AudioBuffer<float>& buf)
        {
            juce::MidiBuffer midi;
            const int n = buf.getNumSamples();
            for (int start = 0; start < n; start += 512)
            {
                const int count = juce::jmin (512, n - start);
                juce::AudioBuffer<float> chunk (2, count);
                for (int ch = 0; ch < 2; ++ch)
                    chunk.copyFrom (ch, 0, buf.getReadPointer (ch) + start, count);
                proc.processBlock (chunk, midi);
                for (int ch = 0; ch < 2; ++ch)
                    buf.copyFrom (ch, start, chunk.getReadPointer (ch), count);
            }
        };

        auto rmsOf = [] (const juce::AudioBuffer<float>& buf)
        {
            double acc = 0.0;
            for (int ch = 0; ch < buf.getNumChannels(); ++ch)
                for (int s = 0; s < buf.getNumSamples(); ++s)
                    acc += (double) buf.getReadPointer (ch)[s] * buf.getReadPointer (ch)[s];
            return std::sqrt (acc / (double) ((size_t) buf.getNumSamples() * (size_t) buf.getNumChannels()));
        };

        SCEqualizerAudioProcessor proc2;
        proc2.prepareToPlay (fs, 512);
        proc2.startLearning();
        auto sigA = makeMSBuffer (2000.0, 400.0, 4.0, 5);
        feedProcessor (proc2, sigA);
        juce::String err2;
        proc2.finalizeLearning ("self", err2);
        proc2.startMatch (err2);
        auto sigB = makeMSBuffer (2000.0, 400.0, 3.0, 55);
        feedProcessor (proc2, sigB);
        proc2.stopMatchAndApply();

        auto refined = match::refineCorrection (proc2.getTarget(), proc2.getMatchedSource(),
                                                proc2.getCorrection(), fs, proc2.getAppliedAmount(), 20);
        proc2.applyRefinedCorrection (refined);

        double s = 0.0;
        const auto& c = proc2.getCorrection();
        for (int i = 0; i < SpectralProfile::numBands; ++i) s += (double) c[(size_t) i] * c[(size_t) i];
        std::cout << "  self-match: rms correzione = " << std::sqrt (s / SpectralProfile::numBands) << " dB\n";

        auto outS = makeMSBuffer (2000.0, 400.0, 2.0, 55);
        const double inR = rmsOf (outS);
        feedProcessor (proc2, outS);
        const double outR = rmsOf (outS);
        std::cout << "  self-match: inRms = " << inR << ", outRms = " << outR << "\n";
        CHECK (outR < 2.0 * inR, "self-match: nessuna esplosione (out " + std::to_string (outR) + " vs in " + std::to_string (inR) + ")");
    }

    // --- Test 7: round-trip JSON del preset ---
    {
        SpectralProfile p;
        p.name = "preset di prova";
        for (int i = 0; i < SpectralProfile::numBands; ++i)
            p.bandsDb[(size_t) i] = (float) i * 0.37f - 5.0f;
        const auto json = p.toJson();
        SpectralProfile q;
        const bool ok = SpectralProfile::fromJson (json, q);
        CHECK (ok, "fromJson ha successo");
        CHECK (q.name == p.name, "nome preset preservato");
        bool same = true;
        for (int i = 0; i < SpectralProfile::numBands; ++i)
            if (q.bandsDb[(size_t) i] != p.bandsDb[(size_t) i]) { same = false; break; }
        CHECK (same, "bande preservate dal round-trip JSON");
    }

    // --- Test 9: upgrade automatico preset legacy v1 (31 bande) ---
    {
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("v", 1);
        obj->setProperty ("name", "vecchio");
        juce::Array<juce::var> arr;
        for (int i = 0; i < 31; ++i)
            arr.add ((float) i * 0.5f - 8.0f);
        obj->setProperty ("bands", arr);

        SpectralProfile q;
        const bool ok = SpectralProfile::fromJson (juce::var (obj), q);
        CHECK (ok, "preset legacy v1 accettato");
        CHECK (q.name == "vecchio", "nome legacy preservato");
        CHECK ((int) q.version == 2, "versione aggiornata a 2");
        // campioni di interpolazione: basso e cima della nuova griglia
        CHECK (q.bandsDb[0] > -8.5f && q.bandsDb[0] < -6.5f, "interpolazione bassa plausibile");
        CHECK (std::abs (q.bandsDb[60] - 7.0f) < 0.8f, "interpolazione alta plausibile");
    }

    std::cout << (failures == 0 ? "\nTUTTI I TEST PASSATI" : "\nCI SONO FALLIMENTI") << "\n";
    return failures == 0 ? 0 : 1;
}
