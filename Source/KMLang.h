// KieseMusic Vocal Push – Sprache der Oberfläche (EN Standard, DE umschaltbar; gilt für alle Projekte auf diesem Rechner)
#pragma once
#include <JuceHeader.h>
#include <atomic>

namespace kmlang
{
inline std::atomic<int>& flag() { static std::atomic<int> l { -1 }; return l; }   // 0 = EN, 1 = DE, -1 = noch nicht gelesen
inline juce::File settingsFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("KieseMusic").getChildFile ("VocalPush_Einstellungen.xml");
}
inline bool de()
{
    int l = flag().load();
    if (l < 0)
    {
        l = 0;
        if (auto xml = juce::parseXML (settingsFile())) l = xml->getStringAttribute ("language", "en") == "de" ? 1 : 0;
        flag() = l;
    }
    return l == 1;
}
inline void set (bool german)
{
    flag() = german ? 1 : 0;
    auto f = settingsFile();
    f.getParentDirectory().createDirectory();
    std::unique_ptr<juce::XmlElement> xml (juce::parseXML (f));
    if (xml == nullptr) xml = std::make_unique<juce::XmlElement> ("KieseMusicVocalPush");
    xml->setAttribute ("language", german ? "de" : "en");
    xml->writeTo (f);
}
// Text in beiden Sprachen: tr ("English", "Deutsch")
inline juce::String tr (const char* en, const char* deText) { return juce::String::fromUTF8 (de() ? deText : en); }

// Auswahl-Listen für die Anzeige übersetzen (Tabelle Englisch ↔ Deutsch, in beide Richtungen)
inline juce::String item (const juce::String& s)
{
    static const char* map[][2] = {
        { "KEY", "TONART" }, { "FIXED", "FEST" }, { "3RD UP", "TERZ +" }, { "3RD DOWN", "TERZ -" }, { "5TH UP", "QUINTE +" }, { "5TH DOWN", "QUINTE -" },
        { "OCT UP", "OKTAVE +" }, { "OCT DOWN", "OKTAVE -" }, { "ROOT", "GRUNDTON" }, { "1 OCTAVE", "1 OKTAVE" }, { "2 OCTAVES", "2 OKTAVEN" },
        { "TRIAD", "DREIKLANG" }, { "BIG CHORD", "GROSSER AKKORD" }, { "UNISON", "UNISONO" }, { "RANDOM", "ZUFALL" },
        { "1 BAR", "1 TAKT" }, { "2 BARS", "2 TAKTE" },
        { "PUSH", "DRUCK" }, { "OPTO", "OPTO" }, { "VELVET", "SAMT" },
        { "POP EDGE", "POP-KANTE" }, { "TAPE", "BAND" }, { "TUBE", "RÖHRE" }, { "CONSOLE", "MISCHPULT" }, { "CRUNCH", "ZERRE" },
        { "PHONE", "TELEFON" }, { "RADIO", "RADIO" }, { "DISTANT VOID", "FERNE LEERE" }, { "COMMS", "FUNK" },
        { "STEREO", "STEREO" }, { "PING-PONG", "PING-PONG" }, { "WIDE", "BREIT" }, { "DUB", "DUB" }, { "SLAPBACK", "KURZECHO" },
        { "HALL", "SAAL" }, { "PLATE", "PLATTE" }, { "ROOM", "RAUM" }, { "CHAMBER", "KAMMER" }, { "CATHEDRAL", "KATHEDRALE" },
        { "WARM HALL", "WARMER SAAL" }, { "VELVET PLATE", "SAMT-PLATTE" }, { "PAD", "FLÄCHE" }, { "MAIN", "HAUPT" }, { "MONO", "MONO" } };
    const bool d = de();
    for (auto& m : map)
        if (s == juce::String::fromUTF8 (m[0]) || s == juce::String::fromUTF8 (m[1])) return juce::String::fromUTF8 (m[d ? 1 : 0]);
    return s;
}
inline juce::StringArray items (const juce::StringArray& a) { juce::StringArray r; for (auto& s : a) r.add (item (s)); return r; }
}
