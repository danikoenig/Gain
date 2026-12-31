#pragma once

#include <atomic>
#include <cmath>
#include <vector>
#include <algorithm>

// Reiner C++-DSP ohne JUCE-Abhaengigkeit (damit er separat getestet werden kann)
namespace GainDSP
{
    constexpr float maxGainDb   = 35.0f;
    constexpr float meterMinDb  = -48.0f;   // unteres Ende der Meter-Skala
    constexpr float meterMaxDb  = 3.0f;     // oberes Ende (True Peak kann ueber 0 liegen)
    constexpr float calSeconds  = 5.0f;
    constexpr float rmsOffsetDb = 0.0f;     // Anzeige = normaler RMS in dBFS (Sinus mit -15 dBFS Spitze = -18 dBFS RMS)
    constexpr float calPeakCeilingDb = -3.0f;   // Sicherung: Calibration bringt die True Peaks nie ueber diesen Wert
    constexpr float calGateDb   = -55.0f;   // Bloecke leiser als das zaehlen bei der Messung nicht
    constexpr float lowCutHz[3]  = { 0.0f, 25.0f, 100.0f };
    constexpr float highCutHz[3] = { 0.0f, 18000.0f, 10000.0f };

    inline float toDb (float lin) { return 20.0f * std::log10 (std::max (lin, 1.0e-6f)); }
    inline float toLin (float db) { return std::pow (10.0f, db / 20.0f); }
}

struct GainParams
{
    float gainDb   = 0.0f;    // -35..+35
    int   lowCut   = 0;       // 0 = aus, 1 = 25 Hz, 2 = 100 Hz
    int   highCut  = 0;       // 0 = aus, 1 = 18 kHz, 2 = 10 kHz
    float targetDb = -18.0f;  // Zielpegel (RMS in dBFS) fuer Calibration und Farben
    bool  mono     = false;   // Stereo -> Mono ((L+R)/2), nach den Filtern, vor Messung und Gain
    bool  duck = false;          // Sidechain-Ducking (Lautstaerke folgt dem Sidechain-Eingang)
    float duckDepthDb = 8.0f;    // maximale Absenkung in dB (positiv)
    float duckThreshDb = -30.0f; // Schwelle am Sidechain-Eingang (dBFS)
    float duckReleaseMs = 160.0f;// Rueckkehr zum vollen Pegel
    bool  dcFilter = true;    // DC-Filter (1. Ordnung, 5 Hz) im Signalweg; aus = Gain ist bei 0 dB bit-identisch (nach 4 ms Ueberblendung)
};

class GainEngine
{
public:
    static constexpr int maxChannels = 2;

    void prepare (double sampleRate);
    void reset();
    // sidechain: optionaler zweiter Eingang (nur gelesen), numSc = Anzahl Kanaele (0 = keiner angeschlossen)
    void process (float* const* channels, int numChannels, int numSamples, const GainParams& p,
                  const float* const* sidechain = nullptr, int numSc = 0);

    // Calibration
    void startCalibration()  { calRequest = true; }
    void cancelCalibration() { calCancel = true; }
    bool isCalibrating() const { return calActive.load(); }
    float getCalProgress() const { return calProgress.load(); }
    // true, wenn ein neues Ergebnis da ist (gainDb), sonst false
    bool popCalibrationResult (float& gainDb)
    {
        if (! calDone.exchange (false)) return false;
        gainDb = calResultDb.load();
        return true;
    }
    bool popCalibrationFailed() { return calFailed.exchange (false); }
    bool popCalibrationLimited() { return calLimited.exchange (false); }   // Sicherung hat den Gain begrenzt

    // Anzeigen (dBFS, nach Filter und Gain)
    std::atomic<float> rmsDb { -100.0f }, peakDb { -100.0f };            // beide Kanaele zusammen
    std::atomic<float> rmsDbCh[2] = { { -100.0f }, { -100.0f } };      // je Kanal (links / rechts)
    std::atomic<float> peakDbCh[2] = { { -100.0f }, { -100.0f } };
    std::atomic<float> duckGrDb { 0.0f };   // aktuelle Absenkung durch das Ducking in dB (>= 0), fuer die Anzeige

private:
    struct Biquad
    {
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        double z1 = 0, z2 = 0;
        void setHighpass (double fs, double fc);
        void setLowpass (double fs, double fc);
        inline float process (float x)
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return (float) y;
        }
        void reset() { z1 = z2 = 0; }
    };

    struct Channel
    {
        double dcX1 = 0, dcY1 = 0;
        Biquad lc25, lc100, hc18, hc10;
        float hist[16] = {};      // True Peak nach dem Gain (Anzeige)
        int idx = 0;
        float histPre[16] = {};   // True Peak vor dem Gain (Calibration-Sicherung)
        int idxPre = 0;
        double ms = 0;   // gleitender Mittelwert der Leistung (x^2) -> echter RMS
    };

    // 4x True-Peak: gefensterte Sinc-Interpolation, 3 Zwischenwerte pro Sample
    float truePeakSample (float* hist, int& idx, float x);

    double fs = 48000.0;
    double dcR = 0.999;
    float kRamp = 0.01f, kGain = 0.001f;
    double kRms = 0.0001;
    float tpCoef[3][12] = {};

    Channel ch[maxChannels];
    float lcGain[3] = { 1, 0, 0 }, hcGain[3] = { 1, 0, 0 };
    // Ducking: Spitzenpegel-Folger am Sidechain, daraus die Absenkung, weich geglaettet
    float duckEnv = 0.0f, duckGainLin = 1.0f, duckAmt = 0.0f;
    float kDuckAtt = 0.1f, kEnvAtt = 0.1f, kEnvRel = 0.01f;
    float gainLin = 1.0f, monoMix = 0.0f, dcMix = 1.0f;
    bool  primed = false;   // erster Block nach prepare: Glaettungswerte direkt auf die Zielwerte setzen (kein Einschwingen von 0 dB)

    // Peak-Anzeige mit Halten und Abfall
    float peakLin[maxChannels] = {};
    double peakHold[maxChannels] = {};

    // Calibration
    std::atomic<bool> calRequest { false }, calCancel { false }, calActive { false }, calDone { false }, calFailed { false }, calLimited { false };
    std::atomic<float> calProgress { 0.0f }, calResultDb { 0.0f };
    long calSamplesLeft = 0, calBlockLen = 1, calBlockPos = 0, calValid = 0;
    double calBlockSum = 0, calTotalPower = 0;
    float calPeakPre = 0.0f;   // hoechster True Peak (linear) vor dem Gain waehrend der Messung
};
