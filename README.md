# Gain

Kleines Gain-Staging-Utility fuer den Kanalanfang (macOS Apple Silicon, VST3, Audio Unit, CLAP). Von Dani Koenig.

**Manual (PDF):** [English](https://github.com/danikoenig/Gain/releases/latest/download/Gain-Manual-EN.pdf) | [Deutsch](https://github.com/danikoenig/Gain/releases/latest/download/Gain-Manual-DE.pdf)

- Grosser Gain-Knopf, +/-35 dB
- Meter: zwei Balken (links/rechts) mit RMS und True Peak uebereinander, Skala in dB relativ zum Ziel, Zielpegel per Dreieck, Farben blau / gruen / gelb / rot
- Calibration: 5 Sekunden zuhoeren, Gain auf den Zielpegel setzen (Messung nach den Filtern)
- Mono-Schalter ((L+R)/2), Low Cut (aus / 25 / 100 Hz), High Cut (aus / 18 kHz / 10 kHz), DC-Filter (5 Hz, schaltbar im Menü oben rechts)
- Ducking (Taste DUCK öffnet die Einstellungen, dort steht der Ein/Aus-Schalter): Sync im Host-Takt (1/8 bis 1/1, vier Kurven, Slope, Shift) oder Sidechain-Eingang für einen Kick (Threshold, Release), Depth, Band-Split (nur Tiefen absenken), zweiter Ring am Knob zeigt die Gain Reduction

Installation: siehe INSTALL.txt. Build: GitHub Actions (siehe .github/workflows/build.yml).

Test des DSP-Kerns: `g++ -std=c++17 -O2 -o enginetest tests/EngineTest.cpp Source/Engine.cpp && ./enginetest`
