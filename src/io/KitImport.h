#pragma once

#include <juce_core/juce_core.h>

#include <vector>

// Sound kits as beat-battle.net hands them out: beat_battle_<genre>_kit.zip with a folder of sounds in
// it ("kicks_1.mp3"; MP3, WAV or OGG), or single sounds. While a battle is on they are picked up from
// the Downloads folder. Beatbench itself never talks to the site.
namespace bb::io
{
inline constexpr const char* battleSite = "https://beat-battle.net/";

bool isZip (const juce::File& f);
bool isBattleKit (const juce::File& f);          // by its name
juce::String kitNameFor (const juce::File& zip); // "Trap kit"

// The audio files in a zip, written into `folder` under names of their own (never the paths in the
// zip). At most 200 sounds and 600 MB; a zip that says one size and unpacks to another stops there.
juce::Result unpackSounds (const juce::File& zip, const juce::File& folder, std::vector<juce::File>& out);

// Where a downloaded file came from, as the browser noted it (the Zone.Identifier stream).
enum class Origin { battleSite, elsewhere, unknown, notDownloaded };
Origin originOf (const juce::File& f);
Origin originFrom (const juce::String& zoneIdentifier);

// The new files in Downloads that belong to the battle: kits by their name or site, and sounds the
// browser downloaded from the site (or without saying from where). Your own exports are not downloads.
struct Arrival
{
    juce::File file;
    juce::String key; // name, size and time: the same download is taken once
};
std::vector<Arrival> battleDownloads (const juce::File& downloads, juce::int64 sinceMs);
} // namespace bb::io
