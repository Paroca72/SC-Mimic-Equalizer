#include "PluginEditor.h"

// ---------- CurveDisplay ----------

double CurveDisplay::mapX (double freq)
{
    return std::log (freq / SpectralProfile::minFreq)
         / std::log (SpectralProfile::maxFreq / SpectralProfile::minFreq);
}

double CurveDisplay::mapY (double db)
{
    return (24.0 - juce::jlimit (-24.0, 24.0, db)) / 48.0;
}

void CurveDisplay::paint (juce::Graphics& g)
{
    juce::ColourGradient bg { juce::Colour (0xff161b22), 0.0f, 0.0f, juce::Colour (0xff0d1117), 0.0f, (float) getHeight(), false };
    g.setGradientFill (bg);
    g.fillAll();
    const auto bounds = getLocalBounds().toFloat();

    g.setColour (juce::Colours::grey.withAlpha (0.14f));
    for (double f : { 50.0, 200.0, 500.0, 2000.0, 5000.0, 20000.0 })
        g.drawLine ({ (float) (mapX (f) * bounds.getWidth()), 0.0f, (float) (mapX (f) * bounds.getWidth()), bounds.getHeight() }, 1.0f);

    g.setColour (juce::Colours::grey.withAlpha (0.10f));
    for (double db : { 12.0, -12.0 })
        g.drawLine ({ 0.0f, (float) (mapY (db) * bounds.getHeight()), bounds.getWidth(), (float) (mapY (db) * bounds.getHeight()) }, 1.0f);

    g.setColour (juce::Colours::grey.withAlpha (0.30f));
    g.drawLine ({ 0.0f, (float) (mapY (0.0) * bounds.getHeight()), bounds.getWidth(), (float) (mapY (0.0) * bounds.getHeight()) }, 1.0f);

    g.setColour (juce::Colours::grey.withAlpha (0.55f));
    g.setFont (juce::FontOptions (11.0f));
    const std::pair<double, const char*> labels[] = { { 100.0, "100" }, { 1000.0, "1k" }, { 10000.0, "10k" } };
    for (const auto& [freq, label] : labels)
        g.drawText (label, (int) (mapX (freq) * bounds.getWidth()) - 22, getHeight() - 18, 44, 14, juce::Justification::centred);
    g.drawText ("+12", 4, (int) (mapY (12.0) * bounds.getHeight()) - 8, 34, 14, juce::Justification::left);
    g.drawText ("0", 4, (int) (mapY (0.0) * bounds.getHeight()) - 8, 34, 14, juce::Justification::left);
    g.drawText ("-12", 4, (int) (mapY (-12.0) * bounds.getHeight()) - 8, 34, 14, juce::Justification::left);

    auto drawSeries = [&] (const SpectralProfile& profile, juce::Colour colour, float thickness, bool filled)
    {
        juce::Path path;
        for (int i = 0; i <= SpectralProfile::numBands; ++i)
        {
            const int idx = juce::jlimit (0, SpectralProfile::numBands - 1, i);
            const double freq = (i == SpectralProfile::numBands)
                              ? SpectralProfile::maxFreq
                              : SpectralProfile::bandCenter (idx);
            const float x = (float) (mapX (freq) * bounds.getWidth());
            const float y = (float) (mapY (profile.bandsDb[(size_t) idx]) * bounds.getHeight());
            if (i == 0) path.startNewSubPath (x, y); else path.lineTo (x, y);
        }
        if (filled)
        {
            auto closed = path;
            closed.lineTo ((float) bounds.getWidth(), (float) bounds.getHeight());
            closed.lineTo (0.0f, (float) bounds.getHeight());
            closed.closeSubPath();
            g.setColour (colour.withAlpha (0.15f));
            g.fillPath (closed);
        }
        g.setColour (colour);
        g.strokePath (path, juce::PathStrokeType (thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };

    const auto st = processor.getState();
    const bool capturing = st == SCEqualizerAudioProcessor::State::learning
                        || st == SCEqualizerAudioProcessor::State::analyzing;

    // input spectrum (pre-EQ): bright cyan, filled
    if (capturing || processor.getAnalyzer().hasData())
        drawSeries (processor.getAnalyzer().getDisplayProfile(), juce::Colour (0xff39c5cf), 1.6f, true);

    // output spectrum (post-EQ): same hue, lighter tone, thin line
    if (processor.isMatched() && processor.isEqActive() && processor.getOutputAnalyzer().hasData())
        drawSeries (processor.getOutputAnalyzer().getDisplayProfile(), juce::Colour (0xffa8e8ee), 1.4f, false);

    // learned curve: rebuilt live during Learn (cumulative average)
    if (st == SCEqualizerAudioProcessor::State::learning && processor.getAnalyzer().hasData())
        drawSeries (processor.getAnalyzer().getAveragedProfile(), juce::Colours::white, 1.8f, false);

    if (processor.isTargetLoaded())
        drawSeries (processor.getTarget(), juce::Colours::white, 1.8f, false);

    if (processor.isMatched())
    {
        SpectralProfile correctionShape;
        correctionShape.bandsDb = processor.getCorrection();
        drawSeries (correctionShape, juce::Colour (0xff4caf50), 2.4f, false);
    }

    g.setFont (juce::FontOptions (11.0f));
    const float lx = 44.0f;
    auto legend = [&] (juce::Colour c, const juce::String& text, float x)
    {
        g.setColour (c);
        g.fillEllipse (x, 10.0f, 7.0f, 7.0f);
        g.setColour (juce::Colours::grey.withAlpha (0.8f));
        g.drawText (text, (int) x + 10, 4, 100, 18, juce::Justification::left);
    };
    legend (juce::Colour (0xff39c5cf), "in", lx);
    if (processor.isMatched() && processor.isEqActive())
        legend (juce::Colour (0xffa8e8ee), "out", lx + 30.0f);
    legend (juce::Colours::white, "learned", lx + 64.0f);
    if (processor.isMatched())
        legend (juce::Colour (0xff4caf50), "correction", lx + 140.0f);
}

// ---------- IconButton ----------

void IconButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    auto b = getLocalBounds().toFloat().reduced (3.0f);
    g.setColour (down ? juce::Colour (0xff171c22) : over ? juce::Colour (0xff2c343e) : juce::Colour (0xff212830));
    g.fillRoundedRectangle (b, 7.0f);
    g.setColour (over ? juce::Colour (0xff3d4854) : juce::Colour (0xff2c343e));
    g.drawRoundedRectangle (b, 7.0f, 1.0f);

    const juce::Colour ink = getToggleState() ? juce::Colour (0xff39c5cf) : juce::Colour (0xffc9d4de);
    juce::Path p;
    g.setColour (ink);

    const auto box = b.reduced (b.getWidth() * 0.28f, b.getHeight() * 0.30f);
    const float x = box.getX(), y = box.getY(), w = box.getWidth(), h = box.getHeight();

    switch (icon)
    {
        case Icon::learn:
        {
            g.drawEllipse (box, 1.7f);
            g.fillEllipse (x + w * 0.30f, y + h * 0.30f, w * 0.40f, h * 0.40f);
            break;
        }
        case Icon::match:
        {
            p.startNewSubPath (x, y + h * 0.80f);
            p.cubicTo (x + w * 0.25f, y + h * 0.10f, x + w * 0.55f, y + h * 0.10f, x + w, y + h * 0.55f);
            g.strokePath (p, juce::PathStrokeType (1.7f));
            juce::Path p2;
            p2.startNewSubPath (x, y + h * 0.45f);
            p2.cubicTo (x + w * 0.3f, y + h * 0.95f, x + w * 0.6f, y + h * 0.95f, x + w, y + h * 0.15f);
            g.setColour (ink.withAlpha (0.55f));
            g.strokePath (p2, juce::PathStrokeType (1.7f));
            break;
        }
        case Icon::folder:
        {
            g.drawRoundedRectangle (x, y + h * 0.18f, w, h * 0.74f, 2.0f, 1.7f);
            juce::Path tab;
            tab.startNewSubPath (x, y + h * 0.30f);
            tab.lineTo (x + w * 0.36f, y + h * 0.30f);
            tab.lineTo (x + w * 0.46f, y + h * 0.18f);
            g.strokePath (tab, juce::PathStrokeType (1.7f));
            break;
        }
        case Icon::save:
        {
            g.drawRoundedRectangle (box, 2.0f, 1.7f);
            g.drawRoundedRectangle (x + w * 0.24f, y, w * 0.52f, h * 0.42f, 2.0f, 1.4f);
            g.drawRect (x + w * 0.24f, y + h * 0.68f, w * 0.52f, h * 0.32f, 1.4f);
            break;
        }
        case Icon::presets:
        {
            for (int i = 0; i < 3; ++i)
            {
                const float ly = y + h * (0.16f + 0.34f * i);
                g.fillEllipse (x, ly - h * 0.05f, w * 0.14f, h * 0.10f);
                g.drawLine ({ x + w * 0.24f, ly, x + w, ly }, 1.7f);
            }
            break;
        }
        case Icon::live:
        {
            juce::Path pulse;
            pulse.startNewSubPath (x, y + h * 0.55f);
            pulse.lineTo (x + w * 0.28f, y + h * 0.55f);
            pulse.lineTo (x + w * 0.40f, y + h * 0.15f);
            pulse.lineTo (x + w * 0.58f, y + h * 0.90f);
            pulse.lineTo (x + w * 0.70f, y + h * 0.55f);
            pulse.lineTo (x + w, y + h * 0.55f);
            g.strokePath (pulse, juce::PathStrokeType (1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            break;
        }
    }
}

// ---------- Editor ----------

SCEqualizerAudioProcessorEditor::SCEqualizerAudioProcessorEditor (SCEqualizerAudioProcessor& p)
    : AudioProcessorEditor (p),
      processor (p),
      display (p),
      progressBar (progressValue),
      amountAttachment (p.getAmountParameter(), amountSlider)
{
    setSize (760, 560);

    addAndMakeVisible (display);
    addAndMakeVisible (learnButton);
    addAndMakeVisible (matchButton);
    addAndMakeVisible (loadFileButton);
    addAndMakeVisible (saveButton);
    addAndMakeVisible (presetsButton);
    addAndMakeVisible (abToggle);
    addAndMakeVisible (amountSlider);
    addAndMakeVisible (stateLabel);
    addAndMakeVisible (progressBar);
    progressBar.setVisible (false);

    learnButton.setClickingTogglesState (false);
    matchButton.setClickingTogglesState (false);

    learnButton.onClick = [this]
    {
        if (processor.getState() == SCEqualizerAudioProcessor::State::learning)
        {
            juce::String error;
            if (processor.finalizeLearning ("Reference", error))
                showMessage ("Learned: curve acquired", false);
            else
                showMessage (error, true);
        }
        else
        {
            processor.startLearning();
        }
        updateControls();
    };

    matchButton.onClick = [this]
    {
        if (processor.getState() == SCEqualizerAudioProcessor::State::analyzing)
        {
            processor.stopMatchAndApply();
            showMessage ("Match applied", false);
        }
        else
        {
            juce::String error;
            if (! processor.startMatch (error))
                showMessage (error, true);
        }
        updateControls();
    };

    loadFileButton.onClick = [safeThis = juce::Component::SafePointer<SCEqualizerAudioProcessorEditor> (this)]
    {
        if (safeThis == nullptr)
            return;
        auto chooser = std::make_shared<juce::FileChooser> ("Choose an audio file",
            juce::File(), "*.wav;*.aiff;*.flac;*.mp3");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safeThis, chooser] (const juce::FileChooser& fc)
            {
                if (safeThis == nullptr)
                    return;
                auto& editor = *safeThis;
                const auto file = fc.getResult();
                if (file == juce::File())
                    return;
                juce::String error;
                if (editor.processor.loadProfileFromFile (file, error))
                    editor.showMessage ("Target from file: '" + editor.processor.getTargetName() + "'", false);
                else
                    editor.showMessage (error, true);
                editor.updateControls();
            });
    };

    saveButton.onClick = [this] { showSavePopup(); };
    presetsButton.onClick = [this] { showPresetsPopup(); };

    abToggle.setButtonText ("B");
    abToggle.setClickingTogglesState (true);
    abToggle.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff212830));
    abToggle.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff2e5d33));
    abToggle.setTooltip ("A/B: compare with (B) and without (A) correction");
    abToggle.onStateChange = [this]
    {
        processor.setEqActive (abToggle.getToggleState());
        display.repaint();
    };

    amountSlider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    amountSlider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 52, 16);
    amountSlider.setMouseDragSensitivity (120);
    amountSlider.setColour (juce::Slider::rotarySliderFillColourId, juce::Colour (0xff39c5cf));
    amountSlider.setColour (juce::Slider::rotarySliderOutlineColourId, juce::Colour (0xff3d4854));
    amountSlider.setColour (juce::Slider::thumbColourId, juce::Colour (0xffc9d4de));
    amountSlider.setColour (juce::Slider::textBoxTextColourId, juce::Colour (0xffc9d4de));
    amountSlider.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    amountSlider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    amountSlider.setTooltip ("Amount: correction intensity (0-150%)");

    stateLabel.setJustificationType (juce::Justification::centredLeft);
    stateLabel.setColour (juce::Label::textColourId, juce::Colours::grey);

    progressBar.setColour (juce::ProgressBar::backgroundColourId, juce::Colour (0xff212830));
    progressBar.setColour (juce::ProgressBar::foregroundColourId, juce::Colour (0xff39c5cf));

    updateControls();
    startTimerHz (20);
}

void SCEqualizerAudioProcessorEditor::showSavePopup()
{
    if (! processor.isTargetLoaded())
    {
        showMessage ("Nothing to save yet - run Learn or Load file first", true);
        return;
    }

    auto* aw = new juce::AlertWindow ("Save preset", "Preset name:", juce::MessageBoxIconType::NoIcon);
    aw->addTextEditor ("nome", processor.getTargetName().isNotEmpty() ? processor.getTargetName() : juce::String ("Reference"));
    aw->addButton ("Save", 1);
    aw->addButton ("Save and export", 2);
    aw->addButton ("Cancel", 0);

    aw->enterModalState (true,
        juce::ModalCallbackFunction::create (
            [safeThis = juce::Component::SafePointer<SCEqualizerAudioProcessorEditor> (this),
             awRef = juce::Component::SafePointer<juce::AlertWindow> (aw)] (int result)
            {
                if (safeThis == nullptr || awRef == nullptr || result == 0)
                    return;
                auto& editor = *safeThis;
                const auto name = awRef->getTextEditorContents ("nome").trim();
                if (name.isEmpty())
                {
                    editor.showMessage ("Enter a name", true);
                    return;
                }
                auto profile = editor.processor.getTarget();
                profile.name = name;
                if (PresetLibrary().savePreset (profile))
                    editor.showMessage ("Saved: '" + name + "'", false);

                if (result == 2)
                {
                    auto profileToExport = profile;
                    auto chooser = std::make_shared<juce::FileChooser> ("Export preset",
                        juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                            .getChildFile (name + ".scpreset"), "*.scpreset");
                    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                        [safeThis, chooser, profileToExport] (const juce::FileChooser& fc)
                        {
                            if (safeThis == nullptr)
                                return;
                            const auto file = fc.getResult();
                            if (file == juce::File())
                                return;
                            if (PresetLibrary::exportProfile (profileToExport, file))
                                safeThis->showMessage ("Exported", false);
                        });
                }
            }),
        true);
}

void SCEqualizerAudioProcessorEditor::showPresetsPopup()
{
    auto* aw = new juce::AlertWindow ("Presets", "Saved presets:", juce::MessageBoxIconType::NoIcon);
    aw->addComboBox ("preset", PresetLibrary().presetNames(), "Preset");
    aw->addButton ("Load", 1);
    aw->addButton ("Delete", 2);
    aw->addButton ("Import from file...", 3);
    aw->addButton ("Close", 0);

    aw->enterModalState (true,
        juce::ModalCallbackFunction::create (
            [safeThis = juce::Component::SafePointer<SCEqualizerAudioProcessorEditor> (this),
             awRef = juce::Component::SafePointer<juce::AlertWindow> (aw)] (int result)
            {
                if (safeThis == nullptr || awRef == nullptr)
                    return;
                auto& editor = *safeThis;
                const auto name = awRef->getComboBoxComponent ("preset") != nullptr
                                ? awRef->getComboBoxComponent ("preset")->getText() : juce::String();

                if (result == 1 && name.isNotEmpty())
                {
                    SpectralProfile p;
                    if (PresetLibrary().loadPreset (name, p))
                    {
                        editor.processor.setTargetFromProfile (p, name);
                        editor.showMessage ("Target: '" + name + "'", false);
                        editor.updateControls();
                    }
                }
                else if (result == 2 && name.isNotEmpty())
                {
                    PresetLibrary().deletePreset (name);
                    editor.showMessage ("Deleted: '" + name + "'", false);
                }
                else if (result == 3)
                {
                    auto chooser = std::make_shared<juce::FileChooser> ("Import preset", juce::File(), "*.scpreset");
                    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                        [safeThis, chooser] (const juce::FileChooser& fc)
                        {
                            if (safeThis == nullptr)
                                return;
                            auto& editor = *safeThis;
                            const auto file = fc.getResult();
                            if (file == juce::File())
                                return;
                            SpectralProfile p;
                            if (PresetLibrary::importProfile (file, p))
                            {
                                const auto inName = file.getFileNameWithoutExtension();
                                editor.processor.setTargetFromProfile (p, inName);
                                editor.showMessage ("Imported: '" + inName + "'", false);
                                editor.updateControls();
                            }
                            else
                            {
                                editor.showMessage ("Invalid preset file", true);
                            }
                        });
                }
            }),
        true);
}

void SCEqualizerAudioProcessorEditor::timerCallback()
{
    display.repaint();

    const int events = processor.pollEvents();
    if (events & SCEqualizerAudioProcessor::matchFailed)
        showMessage ("Analysis failed: no signal", true);
    if (events & SCEqualizerAudioProcessor::matchDone)
    {
        // secondo passaggio: il filtro viene misurato e il residuo corretto
        // finche' ogni banda non matcha il target (pochi millisecondi)
        const auto refined = match::refineCorrection (processor.getTarget(),
                                                      processor.getMatchedSource(),
                                                      processor.getCorrection(),
                                                      processor.getSampleRate(),
                                                      processor.getAppliedAmount());
        processor.applyRefinedCorrection (refined);

        if (processor.isSideMatched())
        {
            const auto refinedSide = match::refineCorrection (processor.getTargetSide(),
                                                              processor.getMatchedSourceSide(),
                                                              processor.getCorrectionSide(),
                                                              processor.getSampleRate(),
                                                              processor.getAppliedAmount());
            processor.applyRefinedCorrectionSide (refinedSide);
        }
    }

    const double progress = processor.getProgress();
    progressValue = progress;
    progressBar.setVisible (progress >= 0.0);

    // barra gialla durante il minimo, verde una volta superato (Learn)
    if (processor.getState() == SCEqualizerAudioProcessor::State::learning)
        progressBar.setColour (juce::ProgressBar::foregroundColourId,
            processor.getLearnElapsedSeconds() >= SCEqualizerAudioProcessor::learnMinSeconds
                ? juce::Colour (0xff4caf50) : juce::Colour (0xffffc107));

    updateControls();

    // traccia il momento in cui inizia una fase busy (per l'attesa di playback)
    const bool busy = processor.getState() != SCEqualizerAudioProcessor::State::idle;
    if (busy && ! wasBusy)
        busyWallStart = juce::Time::getMillisecondCounterHiRes();
    wasBusy = busy;
}

void SCEqualizerAudioProcessorEditor::updateControls()
{
    const auto st = processor.getState();
    const bool busy = st != SCEqualizerAudioProcessor::State::idle;
    const double progress = processor.getProgress();

    learnButton.setToggleState (st == SCEqualizerAudioProcessor::State::learning, juce::dontSendNotification);
    matchButton.setToggleState (st == SCEqualizerAudioProcessor::State::analyzing, juce::dontSendNotification);
    matchButton.setEnabled (! busy || st == SCEqualizerAudioProcessor::State::analyzing);
    loadFileButton.setEnabled (! busy);
    saveButton.setEnabled (! busy && processor.isTargetLoaded());
    presetsButton.setEnabled (! busy);

    const bool abOn = processor.isMatched() && processor.isEqActive();
    abToggle.setEnabled (processor.isMatched());
    abToggle.setToggleState (abOn, juce::dontSendNotification);

    if (busy)
    {
        const double wallBusy = (juce::Time::getMillisecondCounterHiRes() - busyWallStart) / 1000.0;
        const bool noAudioYet = wallBusy > 1.5
            && ((st == SCEqualizerAudioProcessor::State::learning && processor.getLearnElapsedSeconds() <= 0.0)
             || (st == SCEqualizerAudioProcessor::State::analyzing && processor.getMatchElapsedSeconds() <= 0.0));

        if (noAudioYet)
        {
            stateLabel.setColour (juce::Label::textColourId, juce::Colour (0xffffc107));
            stateLabel.setText ("Waiting for audio... press Play in the DAW", juce::dontSendNotification);
        }
        else if (st == SCEqualizerAudioProcessor::State::learning)
        {
            const double elapsed = processor.getLearnElapsedSeconds();
            const bool minDone = elapsed >= SCEqualizerAudioProcessor::learnMinSeconds;
            stateLabel.setColour (juce::Label::textColourId, minDone ? juce::Colour (0xff4caf50) : juce::Colour (0xffffc107));
            stateLabel.setText (juce::String ("Learning reference... ") + juce::String (elapsed, 1) + " s"
                + (minDone ? "  -  minimum reached, stop when you want" : "  -  minimum " + juce::String (SCEqualizerAudioProcessor::learnMinSeconds, 0) + " s"),
                juce::dontSendNotification);
        }
        else
        {
            const double elapsed = processor.getMatchElapsedSeconds();
            const int total = (int) SCEqualizerAudioProcessor::matchCaptureSeconds;
            stateLabel.setColour (juce::Label::textColourId, juce::Colour (0xffffc107));
            stateLabel.setText ("Analyzing current mix... " + juce::String (elapsed, 1) + " / " + juce::String (total) + " s",
                juce::dontSendNotification);
        }
    }
    else
    {
        if (processor.isMatched())
        {
            const juce::String mode = processor.isSideMatched() ? "M+S" : "M";
            juce::String errorTxt;
            if (processor.getOutputAnalyzer().hasData())
            {
                const auto& outP = processor.getOutputAnalyzer().getAveragedProfile();
                const auto& tgt = processor.getTarget();
                double s = 0.0;
                for (int i = match::firstCorrectableBand; i < SpectralProfile::numBands; ++i)
                    s += std::abs (outP.bandsDb[(size_t) i] - tgt.bandsDb[(size_t) i]);
                const double err = s / (double) (SpectralProfile::numBands - match::firstCorrectableBand);
                errorTxt = "  -  error " + juce::String (err, 1) + " dB";
            }
            stateLabel.setColour (juce::Label::textColourId, juce::Colour (0xff81c784));
            stateLabel.setText ("Match applied (" + juce::String (processor.getTargetName()) + ", " + mode + ")  -  Amount " +
                juce::String ((int) (processor.getAmount() * 100.0f)) + "%" + errorTxt, juce::dontSendNotification);
        }
        else if (processor.isTargetLoaded())
        {
            stateLabel.setColour (juce::Label::textColourId, juce::Colour (0xffc9d4de));
            stateLabel.setText ("Target ready: " + juce::String (processor.getTargetName()) +
                "  -  switch to the mix to balance and press Match", juce::dontSendNotification);
        }
        else
        {
            stateLabel.setColour (juce::Label::textColourId, juce::Colours::grey);
            stateLabel.setText ("Press Learn on a reference track", juce::dontSendNotification);
        }
    }
}

void SCEqualizerAudioProcessorEditor::showMessage (const juce::String& text, bool isError)
{
    stateLabel.setColour (juce::Label::textColourId, isError ? juce::Colour (0xffe57373) : juce::Colour (0xff81c784));
    stateLabel.setText (text, juce::dontSendNotification);
}

void SCEqualizerAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced (10);

    auto toolbar = area.removeFromTop (64);
    const auto buttonSize = 48;
    learnButton.setBounds   (toolbar.removeFromLeft (buttonSize).withSizeKeepingCentre (buttonSize, buttonSize));
    toolbar.removeFromLeft (8);
    matchButton.setBounds   (toolbar.removeFromLeft (buttonSize).withSizeKeepingCentre (buttonSize, buttonSize));
    toolbar.removeFromLeft (14);
    loadFileButton.setBounds (toolbar.removeFromLeft (buttonSize).withSizeKeepingCentre (buttonSize, buttonSize));
    toolbar.removeFromLeft (14);
    saveButton.setBounds   (toolbar.removeFromLeft (buttonSize).withSizeKeepingCentre (buttonSize, buttonSize));
    toolbar.removeFromLeft (8);
    presetsButton.setBounds (toolbar.removeFromLeft (buttonSize).withSizeKeepingCentre (buttonSize, buttonSize));

    auto right = toolbar.removeFromRight (200);
    abToggle.setBounds (right.removeFromLeft (44).withSizeKeepingCentre (44, 34));
    right.removeFromLeft (12);
    amountSlider.setBounds (right.removeFromLeft (88));

    auto progressBarArea = toolbar;
    progressBar.setBounds (progressBarArea.withSizeKeepingCentre (progressBarArea.getWidth(), 10));
    progressBar.toBack();

    area.removeFromTop (6);
    stateLabel.setBounds (area.removeFromTop (22));
    area.removeFromTop (6);
    display.setBounds (area);
}
