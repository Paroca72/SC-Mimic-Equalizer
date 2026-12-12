#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "../PluginProcessor.h"

// Display principale: spettro vivo (ciano), curva appresa/in target (bianca),
// correzione (verde). Scala -24..+24 dB, asse log delle frequenze.
class CurveDisplay : public juce::Component
{
public:
    explicit CurveDisplay (SCEqualizerAudioProcessor& p) : processor (p) {}

    void paint (juce::Graphics& g) override;

private:
    static double mapX (double freq);
    static double mapY (double db);

    SCEqualizerAudioProcessor& processor;
};

// Pulsante a icona vettoriale, con tooltip.
class IconButton : public juce::Button
{
public:
    enum class Icon { learn, match, folder, save, presets, live };

    IconButton (Icon iconKind, const juce::String& tooltipText)
        : Button ({}), icon (iconKind)
    {
        setTooltip (tooltipText);
    }

    void paintButton (juce::Graphics& g, bool over, bool down) override;

private:
    Icon icon;
};

class SCEqualizerAudioProcessorEditor : public juce::AudioProcessorEditor,
                                        private juce::Timer
{
public:
    explicit SCEqualizerAudioProcessorEditor (SCEqualizerAudioProcessor&);
    ~SCEqualizerAudioProcessorEditor() override = default;

    void resized() override;

private:
    void timerCallback() override;
    void updateControls();
    void showMessage (const juce::String& text, bool isError);
    void showSavePopup();
    void showPresetsPopup();

    double busyWallStart = 0.0;
    bool wasBusy = false;

    SCEqualizerAudioProcessor& processor;

    CurveDisplay display;

    IconButton learnButton   { IconButton::Icon::learn,   "Learn: capture the reference balance (minimum 3 s, runs until you stop it)" };
    IconButton matchButton   { IconButton::Icon::match,   "Match: balance this mix toward the reference (up to 20 s; press again to apply early)" };
    IconButton loadFileButton{ IconButton::Icon::folder,  "Load file: analyze an audio file from disk as reference" };
    IconButton saveButton    { IconButton::Icon::save,    "Save the target as a preset" };
    IconButton presetsButton { IconButton::Icon::presets, "Manage presets: load, delete, import" };

    juce::TextButton abToggle { "B" };

    juce::Slider amountSlider;

    juce::Label stateLabel;
    juce::ProgressBar progressBar;
    double progressValue = -1.0;

    juce::TooltipWindow tooltipWindow { this, 350 };

    juce::SliderParameterAttachment amountAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SCEqualizerAudioProcessorEditor)
};
