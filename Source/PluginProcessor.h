#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include "Analysis/SpectrumAnalyzer.h"
#include "Analysis/SpectralProfile.h"
#include "DSP/MatchEngine.h"
#include "DSP/BandEq.h"
#include "Preset/PresetLibrary.h"

class SCEqualizerAudioProcessorEditor;

class SCEqualizerAudioProcessor : public juce::AudioProcessor
{
public:
    SCEqualizerAudioProcessor();
    ~SCEqualizerAudioProcessor() override = default;

    enum class State { idle, learning, analyzing };

    State getState() const { return state; }
    bool isTargetLoaded() const { return targetLoaded; }
    bool isMatched() const { return matched; }
    bool isEqActive() const { return eqActive; }
    void setEqActive (bool active) { eqActive = active; }

    // -- Live: ri-match continuo verso il target --
    void setLive (bool enabled);
    bool isLive() const { return liveEnabled.load (std::memory_order_acquire); }
    void setReactivity (float value);
    float getReactivity() const { return reactivity.load (std::memory_order_acquire); }

    const SpectralProfile& getTarget() const { return target; }
    const SpectralProfile& getMatchedSource() const { return matchedSource; }
    const juce::String& getTargetName() const { return targetName; }
    const std::array<float, (size_t) SpectralProfile::numBands>& getCorrection() const { return correction; }
    SpectrumAnalyzer& getAnalyzer() { return analyzer; }
    SpectrumAnalyzer& getOutputAnalyzer() { return outputAnalyzer; }
    juce::AudioParameterFloat& getAmountParameter() { return *amountParam; }
    float getAmount() const { return amountParam->get(); }

    // -- flusso di lavoro (chiamato dal thread di messaggi) --
    void startLearning();
    bool finalizeLearning (const juce::String& presetName, juce::String& error); // stop manuale
    bool startMatch (juce::String& error);
    void stopMatchAndApply();   // stop manuale: applica quanto raccolto finora
    void cancelAnalysis();
    void setTargetFromProfile (const SpectralProfile& profile, const juce::String& name);
    bool loadProfileFromFile (const juce::File& file, juce::String& error);

    // Raffinamento iterativo del match (thread di messaggi, dopo il matchDone).
    void applyRefinedCorrection (const std::array<float, (size_t) SpectralProfile::numBands>& refined);

    // Eventi maturati sul thread audio, da consumare nel timer della GUI.
    enum Event { none = 0, matchDone = 2, matchFailed = 4 };
    int pollEvents();

    // Progresso (0..1) durante Learn/Match, oppure -1 quando inattivo.
    double getProgress() const;

    // Secondi effettivi di learning raccolti finora.
    double getLearnElapsedSeconds() const
    {
        return (double) learningSamples / (getSampleRate() > 0.0 ? getSampleRate() : 48000.0);
    }

    // Secondi effettivi di analisi match raccolti finora.
    double getMatchElapsedSeconds() const
    {
        return (double) analyzingSamples / (getSampleRate() > 0.0 ? getSampleRate() : 48000.0);
    }

    static constexpr double matchCaptureSeconds = 20.0;
    static constexpr double learnMinSeconds = 3.0;

    // -- AudioProcessor --
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "SC Equalizer"; }
    bool acceptsMidi() const override  { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

private:
    void finalizeMatch();
    void clearCorrection();

    juce::AudioParameterFloat* amountParam = nullptr;
    SpectrumAnalyzer analyzer;        // pre-EQ: spettro live "in"
    SpectrumAnalyzer outputAnalyzer;  // post-EQ: spettro live "out"
    SpectrumAnalyzer liveAnalyzer;    // finestra continua della modalita' Live
    BandEq eq;

    std::atomic<State> state { State::idle };
    bool targetLoaded = false;   // thread di messaggi
    bool matched = false;        // thread di messaggi
    std::atomic<bool> eqActive { false };

    SpectralProfile target;      // thread di messaggi (letto dal thread audio in finalize)
    SpectralProfile matchedSource; // spettro del mix al momento del match (per il raffinamento)
    juce::String targetName;
    std::array<float, (size_t) SpectralProfile::numBands> correction {};
    float appliedAmount = -1.0f;

    long long analyzingSamples = 0;
    long long learningSamples = 0;
    long long liveSamples = 0;
    std::atomic<bool> liveEnabled { false };
    std::atomic<bool> liveNeedsReset { false };
    std::atomic<float> reactivity { 0.5f };
    std::atomic<int> pendingEvents { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SCEqualizerAudioProcessor)
};
