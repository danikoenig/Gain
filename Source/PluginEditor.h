#pragma once

#include "PluginProcessor.h"
#include "Look.h"
#include <juce_audio_utils/juce_audio_utils.h>

// Drei-Striche-Schaltflaeche oben rechts (Theme und Signal)
class MenuButton : public juce::Button
{
public:
    MenuButton() : juce::Button ("menu") { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    void paintButton (juce::Graphics&, bool over, bool down) override;
    juce::Colour lineColour { juce::Colours::grey }, hoverColour { juce::Colours::white };
};

class GainEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit GainEditor (GainProcessor&);
    ~GainEditor() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    juce::Rectangle<int> R (float x, float y, float w, float h) const;
    void cycleChoice (const char* id);
    void applyTheme (int index);
    void showThemeMenu();
    void showDuckPanel();

    static constexpr float designW = 360.0f, designH = 452.0f;
    float frameWidth() const noexcept { return 4.0f * scale; }

    GainProcessor& processor;
    GainLookAndFeel lnf;

    juce::Slider gainKnob;
    GainMeter meter;
    juce::TextButton monoBtn, lowBtn, highBtn, calBtn { "CALIBRATE" };
    juce::TextButton duckBtn { "DUCK" };
    float duckFrac = 0.0f;
    MenuButton menuBtn;

    using SA = juce::AudioProcessorValueTreeState::SliderAttachment;
    std::unique_ptr<SA> gainAtt;

    int themeIndex = 0;
    const GainColours::Theme* th = &GainColours::themeFor (0);
    juce::Colour tint = GainColours::themeFor (0).blue;
    juce::Colour shownTint = GainColours::themeFor (0).blue;   // Pegelfarbe plus gruener Blitz am Sweet Spot
    float flash = 0.0f, prevGain = 0.0f, shownGlow = 0.2f;
    bool wasAtSweet = false, sweetInit = false;
    float slowDb = -200.0f, glow = 0.2f, scale = 1.0f, rmsShown = -100.0f, peakShown = -100.0f, targetShown = -18.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GainEditor)
};
