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

    // Ducking: Klick oeffnet die Einstellungen, Ein/Aus steht oben im Fenster
    duckBtn.getProperties().set ("pill", true);
    duckBtn.setTooltip ("Duck: lowers the volume in time with the host tempo (Sync) or when the sidechain input is loud (Sidechain). "
                        "Click for the settings, switch it on and off there");
    duckBtn.onClick = [this] { showDuckPanel(); };
    addAndMakeVisible (duckBtn);

    menuBtn.setTooltip ("Theme and signal settings");
    menuBtn.onClick = [this] { showThemeMenu(); };
    addAndMakeVisible (menuBtn);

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

void MenuButton::paintButton (Graphics& g, bool over, bool down)
{
    g.setColour ((over || down) ? hoverColour : lineColour);
    const auto r = getLocalBounds().toFloat().reduced (5.0f, 0.0f);
    const float lw = jmax (2.0f, getHeight() * 0.09f), gap = getHeight() * 0.25f, cy = getHeight() * 0.5f;
    for (int i = -1; i <= 1; ++i)
        g.fillRoundedRectangle (r.getX(), cy + i * gap - lw * 0.5f, r.getWidth(), lw, lw * 0.5f);
}

void GainEditor::applyTheme (int index)
{
    themeIndex = index;
    th = &themeFor (index);
    lnf.setTheme (th);
    meter.setTheme (th);
    tint = th->blue;
    menuBtn.lineColour = th->textDim; menuBtn.hoverColour = th->text;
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

    m.showMenuAsync (PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (menuBtn.getBounds())).withMinimumWidth (180),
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

namespace
{
    void setParamValue (AudioProcessorValueTreeState& a, const char* id, float plainValue)
    {
        if (auto* par = a.getParameter (id))
        {
            par->beginChangeGesture();
            par->setValueNotifyingHost (par->convertTo0to1 (plainValue));
            par->endChangeGesture();
        }
    }

    // Kurvenbild (Sync): zeigt die Absenkung ueber einen Zyklus; Ziehen links/rechts stellt die Slope (Dauer) ein
    struct CurveView : public Component
    {
        CurveView (AudioProcessorValueTreeState& a, GainEngine& e, const GainColours::Theme& t) : apvts (a), engine (e), th (t) {}

        void paint (Graphics& g) override
        {
            const auto r = getLocalBounds().toFloat();
            g.setColour (th.inset);
            g.fillRoundedRectangle (r, 4.0f);
            const int curve = roundToInt (apvts.getRawParameterValue (ParamID::duckCurve)->load());
            const float slope = apvts.getRawParameterValue (ParamID::duckSlope)->load();
            const float pad = 8.0f, w = r.getWidth() - 2 * pad, h = r.getHeight() - 2 * pad;
            const Colour dc = GainColours::duckColour (th);

            Path line, fill;
            for (int i = 0; i <= 120; ++i)
            {
                const float ph = (float) i / 120.0f;
                const float x = pad + ph * w, y = pad + GainDSP::duckAmount (curve, slope, ph) * h;
                if (i == 0) { line.startNewSubPath (x, y); fill.startNewSubPath (x, pad + h); fill.lineTo (x, y); }
                else { line.lineTo (x, y); fill.lineTo (x, y); }
            }
            fill.lineTo (pad + w, pad + h); fill.closeSubPath();
            // Bereich der Absenkung
            g.setColour (dc.withAlpha (0.10f));
            g.fillRect (pad, pad, slope * w, h);
            g.setColour (dc.withAlpha (0.18f));
            g.fillPath (fill);
            g.setColour (dc);
            g.strokePath (line, PathStrokeType (2.0f, PathStrokeType::curved, PathStrokeType::rounded));
            g.setColour (dc.withAlpha (0.45f));
            g.drawVerticalLine ((int) (pad + slope * w), pad, pad + h);

            const float ph = engine.duckPhase.load();
            if (ph >= 0.0f)
            {
                g.setColour (th.text.withAlpha (0.8f));
                g.fillRect (pad + ph * w - 0.5f, pad, 1.5f, h);
            }
            g.setColour (th.textDim);
            g.setFont (gainFont (th, 9.5f, false));
            g.drawText ("drag left / right", getLocalBounds().reduced (8, 3), Justification::bottomRight);
        }

        void mouseDown (const MouseEvent& e) override { if (auto* par = apvts.getParameter (ParamID::duckSlope)) par->beginChangeGesture(); set (e); }
        void mouseDrag (const MouseEvent& e) override { set (e); }
        void mouseUp (const MouseEvent&) override { if (auto* par = apvts.getParameter (ParamID::duckSlope)) par->endChangeGesture(); }
        void mouseDoubleClick (const MouseEvent&) override { setParamValue (apvts, ParamID::duckSlope, 0.5f); }

        void set (const MouseEvent& e)
        {
            const float pad = 8.0f, w = (float) getWidth() - 2 * pad;
            const float v = jlimit (0.05f, 1.0f, ((float) e.x - pad) / w);
            if (auto* par = apvts.getParameter (ParamID::duckSlope)) par->setValueNotifyingHost (par->convertTo0to1 (v));
            repaint();
        }

        AudioProcessorValueTreeState& apvts;
        GainEngine& engine;
        const GainColours::Theme& th;
    };

    // Pegel am Sidechain-Eingang mit Linie fuer den Threshold
    struct SidechainBar : public Component
    {
        SidechainBar (AudioProcessorValueTreeState& a, GainEngine& e, const GainColours::Theme& t) : apvts (a), engine (e), th (t) {}
        void paint (Graphics& g) override
        {
            const auto r = getLocalBounds().toFloat();
            g.setColour (th.inset);
            g.fillRoundedRectangle (r, 3.0f);
            auto pos = [&] (float db) { return r.getX() + 3.0f + jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f) * (r.getWidth() - 6.0f); };
            const float lvl = engine.scLevelDb.load();
            const Colour dc = GainColours::duckColour (th);
            g.setColour (dc.withAlpha (0.7f));
            g.fillRoundedRectangle (r.getX() + 3.0f, r.getY() + 4.0f, jmax (0.0f, pos (lvl) - r.getX() - 3.0f), r.getHeight() - 8.0f, 2.0f);
            const float thr = apvts.getRawParameterValue (ParamID::duckThresh)->load();
            g.setColour (th.text);
            g.fillRect (pos (thr) - 0.75f, r.getY() + 2.0f, 1.5f, r.getHeight() - 4.0f);
        }
        AudioProcessorValueTreeState& apvts;
        GainEngine& engine;
        const GainColours::Theme& th;
    };

    // Fenster mit allen Duck-Einstellungen (an die Parameter gebunden)
    struct DuckPanel : public Component, private Timer
    {
        DuckPanel (AudioProcessorValueTreeState& a, GainEngine& e, LookAndFeel& l, const GainColours::Theme& t)
            : apvts (a), th (t), curveView (a, e, t), scBar (a, e, t)
        {
            setLookAndFeel (&l);
            const Colour dc = GainColours::duckColour (th);

            auto prepButton = [&] (TextButton& b, const String& text)
            {
                b.setButtonText (text);
                b.getProperties().set ("pill", true);
                b.getProperties().set ("tint", dc.toString());
                addAndMakeVisible (b);
            };
            auto prepSlider = [&] (Slider& sl, int i, const char* id, const char* name)
            {
                sl.setSliderStyle (Slider::LinearHorizontal);
                sl.setTextBoxStyle (Slider::TextBoxRight, false, 74, 20);
                sl.setColour (Slider::thumbColourId, dc);
                sl.setColour (Slider::trackColourId, dc.withAlpha (0.55f));
                sl.setColour (Slider::backgroundColourId, th.knobTrack);
                sl.setColour (Slider::textBoxTextColourId, th.text);
                sl.setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
                addAndMakeVisible (sl);
                att[i] = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (apvts, id, sl);
                prepLabel (labels[i], name);
            };

            prepButton (onBtn, "");
            onBtn.onClick = [this] { setParamValue (apvts, ParamID::duck, apvts.getRawParameterValue (ParamID::duck)->load() > 0.5f ? 0.0f : 1.0f); refresh(); };
            prepButton (modeBtn[0], "SIDECHAIN");
            prepButton (modeBtn[1], "SYNC");
            for (int i = 0; i < 2; ++i)
                modeBtn[i].onClick = [this, i] { setParamValue (apvts, ParamID::duckMode, (float) i); refresh(); };

            prepSlider (depth,   0, ParamID::duckDepth,   "DEPTH");
            prepSlider (thresh,  1, ParamID::duckThresh,  "THRESHOLD");
            prepSlider (release, 2, ParamID::duckRelease, "RELEASE");
            prepSlider (shift,   3, ParamID::duckShift,   "SHIFT");
            prepSlider (bandHz,  4, ParamID::duckBandHz,  "");
            prepLabel (labels[5], "LENGTH");
            prepLabel (labels[6], "CURVE");
            prepLabel (labels[7], "SIDECHAIN");

            const char* lenNames[4] = { "1/8", "1/4", "1/2", "1/1" };
            const char* curveNames[4] = { "Classic", "Smooth", "Pump", "Linear" };
            for (int i = 0; i < 4; ++i)
            {
                prepButton (lenBtn[i], lenNames[i]);
                lenBtn[i].onClick = [this, i] { setParamValue (apvts, ParamID::duckLength, (float) i); refresh(); };
                prepButton (curveBtn[i], curveNames[i]);
                curveBtn[i].onClick = [this, i] { setParamValue (apvts, ParamID::duckCurve, (float) i); refresh(); };
            }
            prepButton (bandBtn, "BAND");
            bandBtn.setTooltip ("Duck only the frequencies below the cutoff");
            bandBtn.onClick = [this]
            {
                setParamValue (apvts, ParamID::duckBand, apvts.getRawParameterValue (ParamID::duckBand)->load() > 0.5f ? 0.0f : 1.0f);
                refresh();
            };
            addAndMakeVisible (curveView);
            addAndMakeVisible (scBar);

            setSize (332, 334);
            refresh();
            startTimerHz (30);
        }
        ~DuckPanel() override { stopTimer(); setLookAndFeel (nullptr); }

        void paint (Graphics& g) override { g.fillAll (th.card); }

        void resized() override
        {
            auto r = getLocalBounds().reduced (12, 10);
            onBtn.setBounds (r.removeFromTop (26));
            r.removeFromTop (10);
            auto row = r.removeFromTop (26);
            modeBtn[0].setBounds (row.removeFromLeft (row.getWidth() / 2 - 3));
            row.removeFromLeft (6);
            modeBtn[1].setBounds (row);
            r.removeFromTop (8);

            auto place = [&] (Label& lb, Component& c, int h)
            {
                auto rw = r.removeFromTop (h);
                lb.setBounds (rw.removeFromLeft (84));
                c.setBounds (rw);
            };
            place (labels[0], depth, 30);
            r.removeFromTop (4);
            const auto area = r.removeFromTop (156);   // Bereich, in dem je nach Modus Sync- oder Sidechain-Regler stehen

            // Sidechain
            {
                auto a = area;
                auto t = a.removeFromTop (30); labels[1].setBounds (t.removeFromLeft (84)); thresh.setBounds (t);
                auto rl = a.removeFromTop (30); labels[2].setBounds (rl.removeFromLeft (84)); release.setBounds (rl);
                a.removeFromTop (8);
                auto sb = a.removeFromTop (22); labels[7].setBounds (sb.removeFromLeft (84)); scBar.setBounds (sb);
            }
            // Sync
            {
                auto a = area;
                auto l = a.removeFromTop (26); labels[5].setBounds (l.removeFromLeft (84));
                const int bw = (l.getWidth() - 3 * 5) / 4;
                for (int i = 0; i < 4; ++i) { lenBtn[i].setBounds (l.removeFromLeft (bw)); l.removeFromLeft (5); }
                a.removeFromTop (4);
                auto c = a.removeFromTop (26); labels[6].setBounds (c.removeFromLeft (84));
                for (int i = 0; i < 4; ++i) { curveBtn[i].setBounds (c.removeFromLeft (bw)); c.removeFromLeft (5); }
                a.removeFromTop (6);
                curveView.setBounds (a.removeFromTop (58));
                auto sh = a.removeFromTop (30); labels[3].setBounds (sh.removeFromLeft (84)); shift.setBounds (sh);
            }
            r.removeFromTop (6);
            auto bandRow = r.removeFromTop (28);
            bandBtn.setBounds (bandRow.removeFromLeft (72));
            bandRow.removeFromLeft (10);
            bandHz.setBounds (bandRow);
        }

        void timerCallback() override { refresh(); }

        void refresh()
        {
            const bool sync = apvts.getRawParameterValue (ParamID::duckMode)->load() > 0.5f;
            const int len = roundToInt (apvts.getRawParameterValue (ParamID::duckLength)->load());
            const int curve = roundToInt (apvts.getRawParameterValue (ParamID::duckCurve)->load());
            const bool band = apvts.getRawParameterValue (ParamID::duckBand)->load() > 0.5f;
            auto mark = [] (TextButton& b, bool on)
            {
                if ((bool) b.getProperties().getWithDefault ("active", false) != on) { b.getProperties().set ("active", on); b.repaint(); }
            };
            const bool on = apvts.getRawParameterValue (ParamID::duck)->load() > 0.5f;
            if (onBtn.getButtonText() != (on ? "DUCK  ON" : "DUCK  OFF")) onBtn.setButtonText (on ? "DUCK  ON" : "DUCK  OFF");
            mark (onBtn, on);
            mark (modeBtn[0], ! sync); mark (modeBtn[1], sync);
            for (int i = 0; i < 4; ++i) { mark (lenBtn[i], i == len); mark (curveBtn[i], i == curve); }
            mark (bandBtn, band);
            for (auto* c : std::initializer_list<Component*> { &thresh, &release, &scBar, &labels[1], &labels[2], &labels[7] }) c->setVisible (! sync);
            for (auto* c : std::initializer_list<Component*> { &shift, &curveView, &labels[3], &labels[5], &labels[6] }) c->setVisible (sync);
            for (int i = 0; i < 4; ++i) { lenBtn[i].setVisible (sync); curveBtn[i].setVisible (sync); }
            bandHz.setEnabled (band);
            bandHz.setAlpha (band ? 1.0f : 0.45f);
            if (sync) curveView.repaint(); else scBar.repaint();
        }

        void prepLabel (Label& lb, const String& text)
        {
            lb.setText (text, dontSendNotification);
            lb.setFont (gainFont (th, 10.5f, true));
            lb.setColour (Label::textColourId, th.textDim);
            lb.setInterceptsMouseClicks (false, false);
            addAndMakeVisible (lb);
        }

        AudioProcessorValueTreeState& apvts;
        const GainColours::Theme& th;
        TextButton onBtn, modeBtn[2], lenBtn[4], curveBtn[4], bandBtn;
        Slider depth, thresh, release, shift, bandHz;
        Label labels[8];
        CurveView curveView;
        SidechainBar scBar;
        std::unique_ptr<AudioProcessorValueTreeState::SliderAttachment> att[5];
    };
}

void GainEditor::showDuckPanel()
{
    auto panel = std::make_unique<DuckPanel> (processor.apvts, processor.getEngine(), lnf, *th);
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
    menuBtn.setBounds (R (316, 14, 30, 26));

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
