#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace juce;

AudioProcessorValueTreeState::ParameterLayout GainProcessor::createLayout()
{
    std::vector<std::unique_ptr<RangedAudioParameter>> p;

    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::gain, 1 }, "Gain",
                    NormalisableRange<float> (-GainDSP::maxGainDb, GainDSP::maxGainDb, 0.1f), 0.0f,
                    AudioParameterFloatAttributes()
                        .withStringFromValueFunction ([] (float v, int) { return (v > 0.04f ? "+" : "") + String (v, 1) + " dB"; })
                        .withValueFromStringFunction ([] (const String& t) { return t.getFloatValue(); })));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { ParamID::lowCut, 1 }, "Low Cut",
                    StringArray { "Off", "25 Hz", "100 Hz" }, 0));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { ParamID::highCut, 1 }, "High Cut",
                    StringArray { "Off", "18 kHz", "10 kHz" }, 0));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::target, 1 }, "Target Level",
                    NormalisableRange<float> (-36.0f, -6.0f, 0.5f), -18.0f,
                    AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " dBFS"; })));

    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { ParamID::mono, 1 }, "Mono", false));
    // Anzeige: 0 = RMS (Standard), 1 = True Peak, 2 = RMS + Peak
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { ParamID::meterMode, 1 }, "Meter Mode",
                    StringArray { "RMS", "True Peak", "RMS + Peak" }, 0));
    // Aussehen: 0 Init (Original), 1 Light Gray, 2 Dark, 3 Colorblind
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { ParamID::theme, 1 }, "Theme",
                    StringArray { "Init", "Light Gray", "Dark", "Colorblind" }, 0));

    // DC-Filter im Signalweg (5 Hz). Standard an, wie in allen frueheren Versionen
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { ParamID::dcFilter, 1 }, "DC Filter", true));

    // Sidechain-Ducking (aus, bis der Schalter an ist; ohne Sidechain-Signal passiert nichts)
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { ParamID::duck, 1 }, "Duck", false));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::duckDepth, 1 }, "Duck Depth",
                    NormalisableRange<float> (1.0f, 30.0f, 0.5f), 8.0f,
                    AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return "-" + String (v, 1) + " dB"; })));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::duckThresh, 1 }, "Duck Threshold",
                    NormalisableRange<float> (-60.0f, -6.0f, 0.5f), -30.0f,
                    AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " dBFS"; })));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::duckRelease, 1 }, "Duck Release",
                    NormalisableRange<float> (20.0f, 1000.0f, 1.0f, 0.5f), 160.0f,
                    AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v)) + " ms"; })));

    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { ParamID::duckMode, 1 }, "Duck Mode", StringArray { "Sidechain", "Sync" }, 1));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { ParamID::duckCurve, 1 }, "Duck Curve", StringArray { "Classic", "Smooth", "Pump", "Linear" }, 0));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::duckSlope, 1 }, "Duck Slope",
                    NormalisableRange<float> (0.05f, 1.0f, 0.005f), 0.5f,
                    AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v * 100.0f)) + " %"; })));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::duckShift, 1 }, "Duck Shift",
                    NormalisableRange<float> (-0.5f, 0.5f, 0.005f), 0.0f,
                    AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v > 0.0f ? "+" : "") + String (roundToInt (v * 100.0f)) + " %"; })));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { ParamID::duckLength, 1 }, "Duck Length", StringArray { "1/8", "1/4", "1/2", "1/1" }, 1));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { ParamID::duckBand, 1 }, "Duck Band", false));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ParamID::duckBandHz, 1 }, "Duck Band Frequency",
                    NormalisableRange<float> (20.0f, 5000.0f, 1.0f, 0.35f), 150.0f,
                    AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return v >= 1000.0f ? String (v / 1000.0f, 2) + " kHz" : String (roundToInt (v)) + " Hz"; })));

    return { p.begin(), p.end() };
}

GainProcessor::GainProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", AudioChannelSet::stereo(), true)
                                       .withInput ("Sidechain", AudioChannelSet::stereo(), false)
                                       .withOutput ("Output", AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "GAIN", createLayout())
{
    pGain   = apvts.getRawParameterValue (ParamID::gain);
    pLow    = apvts.getRawParameterValue (ParamID::lowCut);
    pHigh   = apvts.getRawParameterValue (ParamID::highCut);
    pTarget = apvts.getRawParameterValue (ParamID::target);
    pMono   = apvts.getRawParameterValue (ParamID::mono);
    pDc     = apvts.getRawParameterValue (ParamID::dcFilter);
    pDuck        = apvts.getRawParameterValue (ParamID::duck);
    pDuckDepth   = apvts.getRawParameterValue (ParamID::duckDepth);
    pDuckThresh  = apvts.getRawParameterValue (ParamID::duckThresh);
    pDuckRelease = apvts.getRawParameterValue (ParamID::duckRelease);
    pDuckMode    = apvts.getRawParameterValue (ParamID::duckMode);
    pDuckCurve   = apvts.getRawParameterValue (ParamID::duckCurve);
    pDuckSlope   = apvts.getRawParameterValue (ParamID::duckSlope);
    pDuckShift   = apvts.getRawParameterValue (ParamID::duckShift);
    pDuckLength  = apvts.getRawParameterValue (ParamID::duckLength);
    pDuckBand    = apvts.getRawParameterValue (ParamID::duckBand);
    pDuckBandHz  = apvts.getRawParameterValue (ParamID::duckBandHz);
}

bool GainProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto o = l.getMainOutputChannelSet();
    if (! ((o == AudioChannelSet::stereo() || o == AudioChannelSet::mono()) && o == l.getMainInputChannelSet()))
        return false;
    // Sidechain-Eingang: aus, mono oder stereo
    if (l.inputBuses.size() > 1)
    {
        const auto sc = l.getChannelSet (true, 1);
        if (! (sc.isDisabled() || sc == AudioChannelSet::mono() || sc == AudioChannelSet::stereo())) return false;
    }
    return true;
}

void GainProcessor::prepareToPlay (double sampleRate, int)
{
    engine.prepare (sampleRate);
}

void GainProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer&)
{
    ScopedNoDenormals noDenormals;
    const int mainIn = getMainBusNumInputChannels(), mainOut = getMainBusNumOutputChannels();
    for (int c = mainIn; c < mainOut; ++c)
        buffer.clear (c, 0, buffer.getNumSamples());

    GainParams p;
    p.gainDb   = pGain->load();
    p.lowCut   = (int) pLow->load();
    p.highCut  = (int) pHigh->load();
    p.targetDb = pTarget->load();
    p.mono     = pMono->load() > 0.5f;
    p.dcFilter = pDc->load() > 0.5f;

    p.duck          = pDuck->load() > 0.5f;
    p.duckDepthDb   = pDuckDepth->load();
    p.duckThreshDb  = pDuckThresh->load();
    p.duckReleaseMs = pDuckRelease->load();
    p.duckMode      = pDuckMode->load() > 0.5f ? 1 : 0;
    p.duckCurve     = jlimit (0, 3, roundToInt (pDuckCurve->load()));
    p.duckSlope     = pDuckSlope->load();
    p.duckShift     = pDuckShift->load();
    { static const float lens[4] = { 0.5f, 1.0f, 2.0f, 4.0f }; p.duckLenBeats = lens[jlimit (0, 3, roundToInt (pDuckLength->load()))]; }
    p.duckBand      = pDuckBand->load() > 0.5f;
    p.duckBandHz    = pDuckBandHz->load();

    // Takt-Position vom Host (fuer den Sync-Modus)
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto ppq = pos->getPpqPosition())
            {
                p.hostValid = true;
                p.hostPlaying = pos->getIsPlaying();
                p.hostPpq = *ppq;
                p.hostBpm = pos->getBpm().orFallback (120.0);
            }

    // Sidechain-Eingang (zweiter Bus), nur wenn der Host ihn angeschlossen hat
    const float* const* scPtrs = nullptr;
    int scCh = 0;
    AudioBuffer<float> scBuf;
    if (getBusCount (true) > 1 && getBus (true, 1) != nullptr && getBus (true, 1)->isEnabled())
    {
        scBuf = getBusBuffer (buffer, true, 1);
        scCh = scBuf.getNumChannels();
        if (scCh > 0) scPtrs = scBuf.getArrayOfReadPointers();
    }
    if (! p.duck) { scPtrs = nullptr; scCh = 0; }

    engine.process (buffer.getArrayOfWritePointers(), jmin (buffer.getNumChannels(), mainIn),
                    buffer.getNumSamples(), p, scPtrs, scCh);

    float db;
    if (engine.popCalibrationResult (db))
    {
        pendingGainDb = db;
        pendingFailed = false;
        pendingLimited = engine.popCalibrationLimited();
        triggerAsyncUpdate();
    }
    else if (engine.popCalibrationFailed())
    {
        pendingFailed = true;
        triggerAsyncUpdate();
    }
}

void GainProcessor::handleAsyncUpdate()
{
    if (pendingFailed.exchange (false))
    {
        noSignalTicks = 60;
        return;
    }

    if (pendingLimited.exchange (false)) peakLimitTicks = 75;   // ca. 2.5 s Hinweis am Button

    // Calibration fertig: Gain-Regler faehrt animiert auf den gemessenen Wert
    if (auto* par = apvts.getParameter (ParamID::gain))
    {
        animFrom = par->convertFrom0to1 (par->getValue());
        animTo = pendingGainDb.load();
        sweetGainDb = std::round (animTo * 10.0f) / 10.0f;   // so wie der Regler den Wert speichert (0.1-Schritte)
        animStep = 0;
        par->beginChangeGesture();
        startTimerHz (60);
    }
}

void GainProcessor::timerCallback()
{
    auto* par = apvts.getParameter (ParamID::gain);
    if (par == nullptr) { stopTimer(); return; }

    ++animStep;
    const float t = jmin (1.0f, (float) animStep / (float) animSteps);
    const float e = 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);   // ease-out
    par->setValueNotifyingHost (par->convertTo0to1 (animFrom + (animTo - animFrom) * e));
    if (t >= 1.0f)
    {
        par->endChangeGesture();
        stopTimer();
    }
}

AudioProcessorEditor* GainProcessor::createEditor() { return new GainEditor (*this); }

void GainProcessor::getStateInformation (MemoryBlock& dest)
{
    apvts.state.setProperty ("sweetGain", sweetGainDb.load(), nullptr);
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, dest);
}

void GainProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (apvts.state.getType()))
        {
            apvts.replaceState (ValueTree::fromXml (*xml));
            if (apvts.state.hasProperty ("sweetGain"))
                sweetGainDb = (float) (double) apvts.state.getProperty ("sweetGain");
        }
}

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new GainProcessor(); }
