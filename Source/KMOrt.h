#pragma once
// ONNX-Runtime-Anbindung für die Harmony Engine.
// Die Runtime (onnxruntime.dll / libonnxruntime.dylib) liegt im Plugin-Paket und wird erst zur Laufzeit geladen.
#include <JuceHeader.h>
#include "dsp/KMHarmony.h"

namespace kmort
{
    // Lädt die Runtime einmal pro Prozess. Gibt false + Fehlermeldung zurück, wenn es nicht geht.
    bool ensureRuntime (juce::String& error);
    bool runtimeAvailable();
    juce::String backendInfo();
    void setPreferGpu (bool gpu);    // Grafikkarte oder CPU (gilt für neu geladene Modelle)
    bool preferGpu();
    // KI-Rechenleistung pro Rechner: 0 = schonend (2 Kerne), 1 = normal (4), 2 = schnell (8) – gilt für neu geladene Stimmen
    void setCpuPower (int level);
    int cpuPower();
    bool gpuAvailable();             // Runtime mit Grafikkarten-Unterstützung geladen?     // "GRAFIKKARTE" oder "CPU n Kerne"

    std::shared_ptr<km::ContentModel> loadContent (const juce::File& onnx, juce::String& error);
    std::shared_ptr<km::VoiceModel> loadVoice (const juce::File& onnx, juce::String& error);

    // wie oben, aber ein schon geladenes Modell wird wiederverwendet (Echtzeit-Engine und ARA teilen sich die Modelle)
    std::shared_ptr<km::ContentModel> cachedContent (const juce::File& onnx, juce::String& error);
    std::shared_ptr<km::VoiceModel> cachedVoice (const juce::File& onnx, juce::String& error);
}
