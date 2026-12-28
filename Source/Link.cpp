#include "Link.h"

namespace AudioMakersLink {

juce::File folder() {
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
#if JUCE_MAC
        .getChildFile("Application Support")
#endif
        .getChildFile("Audio Makers").getChildFile("Link");
}

juce::File channelFile(int channel) { return folder().getChildFile("canal-" + juce::String(juce::jlimit(1, channelCount, channel)) + ".json"); }

namespace {
juce::var ints(const std::vector<int>& values) { juce::Array<juce::var> a; for (int v : values) a.add(v); return a; }
std::vector<int> ints(const juce::var& v) { std::vector<int> out; if (auto* a = v.getArray()) for (const auto& x : *a) out.push_back((int) x); return out; }
}

juce::String toJson(const LinkState& s) {
    auto root = std::make_unique<juce::DynamicObject>();
    root->setProperty("format", "audiomakers.link");
    root->setProperty("version", s.version);
    root->setProperty("source", s.source);
    root->setProperty("sourceVersion", s.sourceVersion);
    root->setProperty("instance", s.instance);
    root->setProperty("updated", s.updated);
    root->setProperty("serial", s.serial);
    root->setProperty("key", s.key);
    root->setProperty("keyName", s.keyName);
    root->setProperty("scale", s.scale);
    root->setProperty("scaleName", s.scaleName);
    root->setProperty("scaleNotes", ints(s.scaleNotes));
    root->setProperty("bpm", s.bpm);
    root->setProperty("bars", s.bars);
    root->setProperty("beatsPerBar", s.beatsPerBar);
    root->setProperty("loopBeats", s.loopBeats);
    root->setProperty("style", s.style);
    root->setProperty("mood", s.mood);
    juce::Array<juce::var> chords;
    for (const auto& c : s.chords) {
        auto o = std::make_unique<juce::DynamicObject>();
        o->setProperty("start", c.start);
        o->setProperty("length", c.length);
        o->setProperty("name", c.name);
        o->setProperty("root", c.root);
        o->setProperty("notes", ints(c.notes));
        o->setProperty("bass", c.bass);
        o->setProperty("degree", c.degree);
        o->setProperty("function", c.function);
        chords.add(juce::var(o.release()));
    }
    root->setProperty("chords", chords);
    juce::Array<juce::var> bass;
    for (const auto& n : s.bassLine) {
        auto o = std::make_unique<juce::DynamicObject>();
        o->setProperty("start", n.start); o->setProperty("length", n.length);
        o->setProperty("note", n.note); o->setProperty("velocity", n.velocity);
        bass.add(juce::var(o.release()));
    }
    root->setProperty("bassLine", bass);
    return juce::JSON::toString(juce::var(root.release()), false);
}

bool fromJson(const juce::String& text, LinkState& s) {
    const auto v = juce::JSON::parse(text);
    if (! v.isObject() || v["format"].toString() != "audiomakers.link" || (int) v["version"] > formatVersion) return false;
    s = {};
    s.version = (int) v["version"];
    s.source = v["source"].toString(); s.sourceVersion = v["sourceVersion"].toString(); s.instance = v["instance"].toString();
    s.updated = (juce::int64) v["updated"]; s.serial = (juce::int64) v["serial"];
    s.key = (int) v["key"]; s.keyName = v["keyName"].toString(); s.scale = v["scale"].toString(); s.scaleName = v["scaleName"].toString();
    s.scaleNotes = ints(v["scaleNotes"]);
    s.bpm = (double) v["bpm"]; s.bars = (int) v["bars"]; s.beatsPerBar = (int) v["beatsPerBar"]; s.loopBeats = (double) v["loopBeats"];
    s.style = v["style"].toString(); s.mood = v["mood"].toString();
    if (auto* chords = v["chords"].getArray())
        for (const auto& c : *chords) {
            LinkChord lc;
            lc.start = (double) c["start"]; lc.length = (double) c["length"]; lc.name = c["name"].toString(); lc.root = (int) c["root"];
            lc.notes = ints(c["notes"]); lc.bass = (int) c["bass"]; lc.degree = c["degree"].toString(); lc.function = c["function"].toString();
            s.chords.push_back(std::move(lc));
        }
    if (auto* bass = v["bassLine"].getArray())
        for (const auto& n : *bass) s.bassLine.push_back({ (double) n["start"], (double) n["length"], (int) n["note"], (int) n["velocity"] });
    return ! s.chords.empty();
}

bool write(int channel, const LinkState& s) {
    const auto file = channelFile(channel);
    if (! file.getParentDirectory().createDirectory()) return false;
    const auto temp = file.getSiblingFile(file.getFileNameWithoutExtension() + ".tmp");
    if (! temp.replaceWithText(toJson(s), false, false, "\n")) return false;
    return temp.moveFileTo(file);
}

bool read(int channel, LinkState& s) {
    const auto file = channelFile(channel);
    return file.existsAsFile() && fromJson(file.loadFileAsString(), s);
}

}
