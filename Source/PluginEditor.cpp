#include "PluginEditor.h"

using namespace juce;
using namespace GainColours;

GainEditor::GainEditor (GainProcessor& p) : AudioProcessorEditor (&p), processor (p)
{
    auto& apvts = processor.apvts;
    themeIndex = roundToInt (apvts.getRawParameterValue (ParamID::theme)->load());
    th = &themeFor (themeIndex);
    tint = th->blue;
    lnf.setTheme (th);
    meter.setTheme (th);
    setLookAndFeel (&lnf);

    gainKnob.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
    gainKnob.setTextBoxStyle (Slider::TextBoxBelow, false, 120, 22);
    gainKnob.setRotaryParameters (-0.75f * MathConstants<float>::pi, 0.75f * MathConstants<float>::pi, true);
    gainKnob.setMouseDragSensitivity (260);
    gainKnob.setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
    gainKnob.setTooltip ("Gain +/-35 dB (double-click = 0 dB)");
    addAndMakeVisible (gainKnob);
    gainAtt = std::make_unique<SA> (apvts, ParamID::gain, gainKnob);
    gainKnob.setDoubleClickReturnValue (true, 0.0);

    addAndMakeVisible (meter);
    meter.onTargetDrag = [this] (int phase, float db)
    {
        if (auto* par = processor.apvts.getParameter (ParamID::target))
        {
            if (phase == 0) par->beginChangeGesture();
            par->setValueNotifyingHost (par->convertTo0to1 (db));
            if (phase == 2) par->endChangeGesture();
        }
    };

    meter.onModeChange = [this] (int m)
    {
        if (auto* par = processor.apvts.getParameter (ParamID::meterMode))
        {
            par->beginChangeGesture();
            par->setValueNotifyingHost (par->convertTo0to1 ((float) m));
            par->endChangeGesture();
        }
    };

    monoBtn.getProperties().set ("label", "MONO");
    lowBtn.getProperties().set ("label", "LOW CUT");
    highBtn.getProperties().set ("label", "HIGH CUT");
    monoBtn.setTooltip ("Mono: sums left and right to (L+R)/2, before the meter and the gain");
    lowBtn.setTooltip ("Low cut: off / 25 Hz / 100 Hz (12 dB/oct)");
    highBtn.setTooltip ("High cut: off / 18 kHz / 10 kHz (12 dB/oct)");
    monoBtn.onClick = [this]
    {
        if (auto* par = processor.apvts.getParameter (ParamID::mono))
        {
            par->beginChangeGesture();
            par->setValueNotifyingHost (par->getValue() > 0.5f ? 0.0f : 1.0f);
            par->endChangeGesture();
        }
    };
    lowBtn.onClick  = [this] { cycleChoice (ParamID::lowCut); };
    highBtn.onClick = [this] { cycleChoice (ParamID::highCut); };
    calBtn.setTooltip ("Listens for 5 s and sets GAIN so the average (RMS) level lands on the triangle");
    calBtn.onClick = [this]
    {
        auto& e = processor.getEngine();
        if (e.isCalibrating()) e.cancelCalibration(); else e.startCalibration();
    };
    addAndMakeVisible (monoBtn);
    addAndMakeVisible (lowBtn);
    addAndMakeVisible (highBtn);
    addAndMakeVisible (calBtn);

    // Ducking: Klick schaltet ein/aus, Rechtsklick (oder Alt-Klick) oeffnet Depth / Threshold / Release
    duckBtn.getProperties().set ("pill", true);
    duckBtn.setTooltip ("Duck: lowers the volume when the sidechain input is loud (route a kick to this plugin's sidechain). "
                        "Right-click for depth, threshold and release");
    duckBtn.onClick = [this]
    {
        if (ModifierKeys::currentModifiers.isPopupMenu() || ModifierKeys::currentModifiers.isAltDown()) { showDuckPanel(); return; }
        if (auto* par = processor.apvts.getParameter (ParamID::duck))
        {
            par->beginChangeGesture();
            par->setValueNotifyingHost (par->getValue() > 0.5f ? 0.0f : 1.0f);
            par->endChangeGesture();
        }
    };
    duckBtn.addMouseListener (this, false);
    addAndMakeVisible (duckBtn);

    setResizable (true, true);
    getConstrainer()->setFixedAspectRatio ((double) designW / (double) designH);
    setResizeLimits (270, (int) (270.0f * designH / designW), 720, (int) (720.0f * designH / designW));
    setSize ((int) designW, (int) designH);

    startTimerHz (30);
}

GainEditor::~GainEditor()
{
    setLookAndFeel (nullptr);
}

void GainEditor::applyTheme (int index)
{
    themeIndex = index;
    th = &themeFor (index);
    lnf.setTheme (th);
    meter.setTheme (th);
    tint = th->blue;
    slowDb = -200.0f;
    sendLookAndFeelChange();   // Textfeld des Knobs neu aufbauen
    resized();
    repaint();
}

void GainEditor::showThemeMenu()
{
    PopupMenu m;
    m.addSectionHeader ("Theme");
    const auto names = themeNames();
    for (int i = 0; i < names.size(); ++i)
        m.addItem (i + 1, names[i], true, i == themeIndex);

    const bool dcOn = processor.apvts.getRawParameterValue (ParamID::dcFilter)->load() > 0.5f;
    m.addSeparator();
    m.addSectionHeader ("Signal");
    m.addItem (1000, "DC filter (5 Hz)", true, dcOn);

    m.showMenuAsync (PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (R (110, 10, 140, 48))).withMinimumWidth (180),
                     [safe = Component::SafePointer<GainEditor> (this)] (int result)
    {
        if (safe == nullptr || result <= 0) return;
        if (result == 1000)
        {
            if (auto* par = safe->processor.apvts.getParameter (ParamID::dcFilter))
            {
                par->beginChangeGesture();
                par->setValueNotifyingHost (par->getValue() > 0.5f ? 0.0f : 1.0f);
                par->endChangeGesture();
            }
            return;
        }
        if (auto* par = safe->processor.apvts.getParameter (ParamID::theme))
        {
            par->beginChangeGesture();
            par->setValueNotifyingHost (par->convertTo0to1 ((float) (result - 1)));
            par->endChangeGesture();
        }
    });
}

void GainEditor::mouseDown (const MouseEvent& e)
{
    if (e.originalComponent == &duckBtn && e.mods.isPopupMenu()) { showDuckPanel(); return; }
    // Klick (links oder rechts) auf die Kopfzeile: Theme waehlen, Menue direkt unter dem Titel
    if (e.position.y < 72.0f * scale) showThemeMenu();
}

namespace
{
    // Kleines Fenster mit den drei Duck-Reglern (an die Parameter gebunden)
    struct DuckPanel : public Component
    {
        DuckPanel (AudioProcessorValueTreeState& a, LookAndFeel& l, const GainColours::Theme& t) : th (t)
        {
            setLookAndFeel (&l);
            const char* ids[3] = { ParamID::duckDepth, ParamID::duckThresh, ParamID::duckRelease };
            const char* names[3] = { "DEPTH", "THRESHOLD", "RELEASE" };
            for (int i = 0; i < 3; ++i)
            {
                auto& sl = sliders[i];
                sl.setSliderStyle (Slider::LinearHorizontal);
                sl.setTextBoxStyle (Slider::TextBoxRight, false, 74, 20);
                sl.setColour (Slider::thumbColourId, GainColours::duckColour (th));
                sl.setColour (Slider::trackColourId, GainColours::duckColour (th).withAlpha (0.55f));
                sl.setColour (Slider::backgroundColourId, th.knobTrack);
                sl.setColour (Slider::textBoxTextColourId, th.text);
                sl.setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
                addAndMakeVisible (sl);
                att[i] = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (a, ids[i], sl);
                labels[i].setText (names[i], dontSendNotification);
                labels[i].setFont (gainFont (th, 10.5f, true));
                labels[i].setColour (Label::textColourId, th.textDim);
                labels[i].setInterceptsMouseClicks (false, false);
                addAndMakeVisible (labels[i]);
            }
            setSize (300, 128);
        }
        ~DuckPanel() override { setLookAndFeel (nullptr); }
        void paint (Graphics& g) override { g.fillAll (th.card); }
        void resized() override
        {
            auto r = getLocalBounds().reduced (12, 10);
            for (int i = 0; i < 3; ++i)
            {
                auto row = r.removeFromTop (34);
                labels[i].setBounds (row.removeFromLeft (84));
                sliders[i].setBounds (row);
            }
        }
        const GainColours::Theme& th;
        Slider sliders[3];
        Label labels[3];
        std::unique_ptr<AudioProcessorValueTreeState::SliderAttachment> att[3];
    };
}

void GainEditor::showDuckPanel()
{
    auto panel = std::make_unique<DuckPanel> (processor.apvts, lnf, *th);
    CallOutBox::launchAsynchronously (std::move (panel), localAreaToGlobal (duckBtn.getBounds()), nullptr);
}

void GainEditor::cycleChoice (const char* id)
{
    if (auto* par = processor.apvts.getParameter (id))
    {
        const int cur = roundToInt (par->convertFrom0to1 (par->getValue()));
        par->beginChangeGesture();
        par->setValueNotifyingHost (par->convertTo0to1 ((float) ((cur + 1) % 3)));
        par->endChangeGesture();
    }
}

Rectangle<int> GainEditor::R (float x, float y, float w, float h) const
{
    return { roundToInt (x * scale), roundToInt (y * scale), roundToInt (w * scale), roundToInt (h * scale) };
}

void GainEditor::resized()
{
    scale = (float) getWidth() / designW;

    gainKnob.setBounds (R (0, 74, 262, 300));
    gainKnob.setTextBoxStyle (Slider::TextBoxBelow, false, roundToInt (120 * scale), roundToInt (24 * scale));
    meter.setBounds (R (268, 84, 76, 276));
    duckBtn.setBounds (R (16, 322, 62, 26));

    monoBtn.setBounds (R (16, 392, 76, 44));
    lowBtn.setBounds  (R (100, 392, 76, 44));
    highBtn.setBounds (R (184, 392, 76, 44));
    calBtn.setBounds  (R (268, 392, 76, 44));
}

void GainEditor::timerCallback()
{
    auto& e = processor.getEngine();
    const int wantTheme = roundToInt (processor.apvts.getRawParameterValue (ParamID::theme)->load());
    if (wantTheme != themeIndex) applyTheme (wantTheme);

    const float target = processor.apvts.getRawParameterValue (ParamID::target)->load();
    const float rms = e.rmsDb.load(), peak = e.peakDb.load();

    // Anzeigewerte, Farbe und Glow folgen dem RMS-Pegel relativ zum Zielpegel
    rmsShown = rms; peakShown = peak; targetShown = target;
    // Plugin-Farbe folgt einem langsam gemittelten Pegel (ca. 2 s), damit sie nicht im Takt flackert
    const float rmsIn = rms < -70.0f ? target - 20.0f : rms;   // Stille = blau; rms = echter RMS in dBFS
    if (slowDb < -150.0f) slowDb = rmsIn;
    slowDb += (rmsIn - slowDb) * 0.0165f;
    const float db = peak > -1.0f ? jmax (slowDb, -2.0f) : slowDb;   // echte Spitzen nahe 0 dBFS faerben trotzdem rot
    const Colour wanted = levelColour (*th, db, target);
    tint = tint.interpolatedWith (wanted, 0.25f);

    // Sweet Spot der letzten Calibration: beim Ueberfahren blitzt das Plugin kurz gruen, am Punkt bleibt es etwas heller
    {
        const float sweet = processor.sweetGainDb.load();
        const float gainNow = processor.apvts.getRawParameterValue (ParamID::gain)->load();
        bool atSweet = false;
        if (! std::isnan (sweet))
        {
            atSweet = std::abs (gainNow - sweet) < 0.15f;
            const bool crossed = sweetInit && (prevGain - sweet) * (gainNow - sweet) < 0.0f;
            if (sweetInit && (crossed || (atSweet && ! wasAtSweet)) && gainNow != prevGain) flash = 1.0f;
        }
        const float rest = atSweet ? 0.3f : 0.0f;
        flash = rest + (flash - rest) * 0.88f;
        wasAtSweet = atSweet;
        prevGain = gainNow;
        sweetInit = true;
        gainKnob.getProperties().set ("sweet", (double) (std::isnan (sweet) ? -1000.0f : sweet));
    }
    shownTint = tint.interpolatedWith (th->green, jlimit (0.0f, 1.0f, flash));

    const float wantGlow = db > -4.0f ? 0.95f : db > target + 2.0f ? 0.5f : db > target - 2.0f ? 0.4f : 0.2f;
    glow += (wantGlow - glow) * 0.2f;
    shownGlow = jmax (glow, flash * 0.95f);

    meter.setTarget (target);
    meter.setMode (roundToInt (processor.apvts.getRawParameterValue (ParamID::meterMode)->load()));
    const float rmsCh[2] = { e.rmsDbCh[0].load(), e.rmsDbCh[1].load() };
    const float pkCh[2] = { e.peakDbCh[0].load(), e.peakDbCh[1].load() };
    meter.setLevels (rmsCh, pkCh);

    {
        const bool duckOn = processor.apvts.getRawParameterValue (ParamID::duck)->load() > 0.5f;
        const float depth = jmax (1.0f, processor.apvts.getRawParameterValue (ParamID::duckDepth)->load());
        const float f = jlimit (0.0f, 1.0f, e.duckGrDb.load() / depth);
        duckFrac = f > duckFrac ? f : duckFrac * 0.82f;   // schnell hoch, sichtbar ausklingen
        gainKnob.getProperties().set ("duckOn", duckOn);
        gainKnob.getProperties().set ("duckFrac", (double) (duckOn ? duckFrac : 0.0f));
        duckBtn.getProperties().set ("active", duckOn);
        duckBtn.getProperties().set ("tint", GainColours::duckColour (*th).toString());
        duckBtn.repaint();
    }
    gainKnob.getProperties().set ("tint", shownTint.toString());
    gainKnob.getProperties().set ("glow", (double) (shownGlow * th->glowScale));
    gainKnob.repaint();

    auto setupChoice = [&] (TextButton& b, const char* id, const StringArray& names)
    {
        const int v = roundToInt (processor.apvts.getRawParameterValue (id)->load());
        b.getProperties().set ("state", names[jlimit (0, 2, v)]);
        b.getProperties().set ("active", v != 0);
        b.getProperties().set ("tint", shownTint.toString());
        b.repaint();
    };
    {
        const bool on = processor.apvts.getRawParameterValue (ParamID::mono)->load() > 0.5f;
        monoBtn.getProperties().set ("state", on ? "ON" : "OFF");
        monoBtn.getProperties().set ("active", on);
        monoBtn.getProperties().set ("tint", shownTint.toString());
        monoBtn.repaint();
    }
    setupChoice (lowBtn, ParamID::lowCut, { "OFF", "25 Hz", "100 Hz" });
    setupChoice (highBtn, ParamID::highCut, { "OFF", "18 kHz", "10 kHz" });

    const bool cal = e.isCalibrating();
    int ticks = processor.noSignalTicks.load();
    if (ticks > 0) processor.noSignalTicks = --ticks;
    calBtn.getProperties().set ("calibrating", cal);
    calBtn.getProperties().set ("progress", (double) e.getCalProgress());
    calBtn.getProperties().set ("tint", shownTint.toString());
    int limTicks = processor.peakLimitTicks.load();
    if (limTicks > 0) processor.peakLimitTicks = --limTicks;
    calBtn.setButtonText (cal ? "LISTENING" : ticks > 0 ? "NO SIGNAL" : limTicks > 0 ? "PEAK LIMIT" : "CALIBRATE");
    calBtn.repaint();

    repaint (R (0, 84, designW, 300));
}

void GainEditor::paint (Graphics& g)
{
    GAIN_LOCALS (*th);
    const float gs = th->glowScale;
    const auto bounds = getLocalBounds().toFloat();
    g.setGradientFill (ColourGradient (bgTop, 0.0f, 0.0f, bgBottom, 0.0f, bounds.getBottom(), false));
    g.fillAll();

    // Schein hinter dem Knob in der aktuellen Pegelfarbe
    const auto c = Point<float> (134.0f * scale, 224.0f * scale);
    const float rad = (150.0f + 260.0f * shownGlow) * scale;
    g.setGradientFill (ColourGradient (shownTint.withAlpha ((0.03f + 0.36f * shownGlow) * gs), c.x, c.y,
                                       shownTint.withAlpha (0.0f), c.x + rad, c.y, true));
    g.fillAll();

    // Kopfzeile wie bei den anderen Plugins: Titel gross, klein daneben "by Dani Koenig . v1.x" auf der Grundlinie
    const String byText = String::fromUTF8 ("by Dani Koenig  \xc2\xb7  v") + JucePlugin_VersionString;
    {
        const String title = "GAIN";
        const float titleSize = 60.0f * scale, spacing = th->titleSpacing * scale, smallSize = 11.0f * scale, gapW = 14.0f * scale;
        Font big (gainFont (*th, titleSize, true)), small (gainFont (*th, smallSize));
        float titleW = 0.0f;
        for (int i = 0; i < title.length(); ++i)
            titleW += big.getStringWidthFloat (String::charToString (title[i])) + spacing;
        titleW -= spacing;
        const float smallW = small.getStringWidthFloat (byText);
        float x = ((float) getWidth() - (titleW + gapW + smallW)) * 0.5f;

        g.setColour (text);
        g.setFont (big);
        for (int i = 0; i < title.length(); ++i)
        {
            const auto ch = String::charToString (title[i]);
            const float gw = big.getStringWidthFloat (ch);
            g.drawText (ch, Rectangle<float> (x, 8.0f * scale, gw + 4.0f, 62.0f * scale), Justification::centredLeft);
            x += gw + spacing;
        }
        x = x - spacing + gapW;
        g.setColour (textDim);
        g.setFont (small);
        g.drawText (byText, Rectangle<float> (x, 44.0f * scale, smallW + 6.0f, 16.0f * scale), Justification::centredLeft);
    }

    // Fester Rahmen wie bei den anderen Plugins. Oben eckig (Titelleiste des Hosts), unten mit dem Eckenradius
    // der macOS-Fenster gerundet, damit der Rahmen die Fensterecken nahtlos nachzeichnet
    if (th->frame.getAlpha() > 0)
    {
        const float fw = frameWidth(), cr = 10.0f * scale;
        const auto full = getLocalBounds().toFloat();
        Path ring;
        ring.addRoundedRectangle (full.getX(), full.getY(), full.getWidth(), full.getHeight(), cr, cr, false, false, true, true);
        ring.addRoundedRectangle (full.getX() + fw, full.getY() + fw, full.getWidth() - 2 * fw, full.getHeight() - 2 * fw,
                                  jmax (2.0f, cr - fw), jmax (2.0f, cr - fw), false, false, true, true);
        ring.setUsingNonZeroWinding (false);
        g.setColour (th->frame);
        g.fillPath (ring);
    }

    // Trennlinie
    g.setColour (cardBorder);
    g.drawHorizontalLine (roundToInt (380.0f * scale), 16.0f * scale, (designW - 16.0f) * scale);

}

void GainEditor::paintOverChildren (Graphics& g)
{
    GAIN_LOCALS (*th);
    const float gs = th->glowScale;
    if (meter.isTargetActive())
    {
        const float db = targetShown;
        const auto mb = meter.getBounds().toFloat();
        const float cy = mb.getY() + meter.getTargetY();
        const String line1 = "TARGET  " + String (db, 1) + " dBFS RMS";
        Font f1 (gainFont (*th, 12.0f * scale, true));
        const float w = f1.getStringWidthFloat (line1) + 20.0f * scale, h = 24.0f * scale;
        auto box = Rectangle<float> (mb.getX() - 18.0f * scale - w, cy - h * 0.5f, w, h);
        g.setColour (inset.withAlpha (0.96f));
        g.fillRoundedRectangle (box, 6.0f * scale);
        g.setColour (shownTint.withAlpha (0.9f));
        g.drawRoundedRectangle (box, 6.0f * scale, 1.2f);
        g.setColour (text);
        g.setFont (f1);
        g.drawText (line1, box, Justification::centred);
    }

    auto r = getLocalBounds().toFloat();
    if (th->frame.getAlpha() > 0)
        r = r.reduced (frameWidth() + 2.0f * scale);
    else
        r = r.reduced (1.0f);
    g.setColour (shownTint.withAlpha ((0.08f + 0.6f * shownGlow * shownGlow) * jmax (gs, 0.5f)));
    g.drawRoundedRectangle (r, th->radius * scale, 1.5f);
}
