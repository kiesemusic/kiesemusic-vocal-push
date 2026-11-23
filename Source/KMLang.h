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

// Auswahl-Listen (Parameter sind deutsch benannt) für die Anzeige übersetzen
inline juce::String item (const juce::String& s)
{
    if (de()) return s;
    static const char* map[][2] = {
        { "TONART", "KEY" }, { "FEST", "FIXED" }, { "TERZ +", "3RD UP" }, { "TERZ -", "3RD DOWN" }, { "QUINTE +", "5TH UP" }, { "QUINTE -", "5TH DOWN" },
        { "OKTAVE +", "OCT UP" }, { "OKTAVE -", "OCT DOWN" }, { "GRUNDTON", "ROOT" }, { "1 OKTAVE", "1 OCTAVE" }, { "2 OKTAVEN", "2 OCTAVES" },
        { "DREIKLANG", "TRIAD" }, { "GROSSER AKKORD", "BIG CHORD" }, { "UNISONO", "UNISON" }, { "ENG", "CLOSE" }, { "WEIT", "WIDE" },
        { "AUF DEN AKKORD", "ON CHORD" }, { "VORAUS", "AHEAD" }, { "GLEITET MIT", "GLIDES ALONG" }, { "BLENDET AUS", "FADES OUT" }, { "1 TAKT", "1 BAR" }, { "2 TAKTE", "2 BARS" } };
    for (auto& m : map) if (s == juce::String::fromUTF8 (m[0])) return m[1];
    return s;
}
inline juce::StringArray items (const juce::StringArray& a) { juce::StringArray r; for (auto& s : a) r.add (item (s)); return r; }
}
