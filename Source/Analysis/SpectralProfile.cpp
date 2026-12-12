#include "SpectralProfile.h"

std::array<float, (size_t) SpectralProfile::numBands>
SpectralProfile::normalizePowers (const std::array<double, (size_t) numBands>& power)
{
    std::array<float, (size_t) numBands> out {};

    double maxP = 0.0;
    for (auto p : power)
        maxP = juce::jmax (maxP, p);

    if (maxP <= 0.0)
        return out;

    std::array<double, (size_t) numBands> db {};
    double sum = 0.0;
    for (int i = 0; i < numBands; ++i)
    {
        db[(size_t) i] = 10.0 * std::log10 (juce::jmax (power[(size_t) i], maxP * 1.0e-9));
        sum += db[(size_t) i];
    }

    const double mean = sum / (double) numBands;
    for (int i = 0; i < numBands; ++i)
        out[(size_t) i] = (float) (db[(size_t) i] - mean);

    return out;
}

void SpectralProfile::smooth (std::array<float, (size_t) numBands>& bands, int passes)
{
    for (int p = 0; p < passes; ++p)
    {
        const auto src = bands;
        for (int i = 0; i < numBands; ++i)
        {
            const float prev = src[(size_t) juce::jmax (0, i - 1)];
            const float next = src[(size_t) juce::jmin (numBands - 1, i + 1)];
            bands[(size_t) i] = 0.25f * prev + 0.5f * src[(size_t) i] + 0.25f * next;
        }
    }
}

juce::var SpectralProfile::toJson() const
{
    auto* obj = new juce::DynamicObject();
    obj->setProperty ("v", version);
    obj->setProperty ("name", name);
    juce::Array<juce::var> arr;
    for (int i = 0; i < numBands; ++i)
        arr.add (bandsDb[(size_t) i]);
    obj->setProperty ("bands", arr);

    if (hasSide)
    {
        juce::Array<juce::var> side;
        for (int i = 0; i < numBands; ++i)
            side.add (sideDb[(size_t) i]);
        obj->setProperty ("bandsSide", side);
    }
    return juce::var (obj);
}

bool SpectralProfile::fromJson (const juce::var& source, SpectralProfile& out)
{
    auto* obj = source.getDynamicObject();
    if (obj == nullptr)
        return false;

    const int v = (int) (double) obj->getProperty ("v");
    auto arr = obj->getProperty ("bands");
    if (! arr.isArray())
        return false;

    out.name = obj->getProperty ("name").toString();

    // Preset legacy v1 (31 bande, ~1/3 di ottava): ricampiona sulla griglia a 61.
    if (v == 1 && arr.size() == 31)
    {
        std::array<double, 31> oldDb {};
        for (int i = 0; i < 31; ++i)
            oldDb[(size_t) i] = (double) arr[i];

        for (int j = 0; j < numBands; ++j)
        {
            const double f = bandCenter (j);
            const double x = 31.0 * std::log (f / 20.0) / std::log (1000.0) - 0.5;
            const int i0 = juce::jlimit (0, 30, (int) std::floor (x));
            const int i1 = juce::jlimit (0, 30, i0 + 1);
            const double t = juce::jlimit (0.0, 1.0, x - (double) i0);
            out.bandsDb[(size_t) j] = (float) (oldDb[(size_t) i0] * (1.0 - t) + oldDb[(size_t) i1] * t);
        }
        out.version = 2;
        return true;
    }

    if (v != 2 || arr.size() != numBands)
        return false;

    for (int i = 0; i < numBands; ++i)
        out.bandsDb[(size_t) i] = (float) (double) arr[i];
    out.version = 2;

    // curva Side opzionale
    auto sideArr = obj->getProperty ("bandsSide");
    if (sideArr.isArray() && sideArr.size() == numBands)
    {
        for (int i = 0; i < numBands; ++i)
            out.sideDb[(size_t) i] = (float) (double) sideArr[i];
        out.hasSide = true;
    }
    return true;
}
