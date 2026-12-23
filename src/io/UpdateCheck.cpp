#include "io/UpdateCheck.h"

namespace bb::io
{
namespace
{
// "v0.1.10" -> { 0, 1, 10 }; nothing for anything else ("0.2.0-beta", "latest")
std::optional<juce::Array<int>> parts (const juce::String& version)
{
    auto s = version.trim();
    if (s.startsWithIgnoreCase ("v"))
        s = s.substring (1);
    if (s.isEmpty() || s.length() > 20 || ! s.containsOnly ("0123456789.") || s.startsWithChar ('.') || s.endsWithChar ('.') || s.contains (".."))
        return std::nullopt;
    juce::Array<int> out;
    for (auto& p : juce::StringArray::fromTokens (s, ".", {}))
        out.add (p.getIntValue());
    return out;
}
} // namespace

bool newerVersion (const juce::String& candidate, const juce::String& current)
{
    const auto a = parts (candidate), b = parts (current);
    if (! a || ! b)
        return false;
    for (int i = 0; i < std::max (a->size(), b->size()); ++i)
        if (const int x = i < a->size() ? (*a)[i] : 0, y = i < b->size() ? (*b)[i] : 0; x != y)
            return x > y;
    return false;
}

std::optional<juce::String> versionIn (const juce::String& releaseJson)
{
    const auto tag = juce::JSON::parse (releaseJson)["tag_name"].toString();
    if (! parts (tag))
        return std::nullopt;
    return tag.trim().trimCharactersAtStart ("vV");
}

juce::Result latestVersion (juce::String& version)
{
    juce::WebInputStream s (juce::URL ("https://api.github.com/repos/MacszB/Beatbench/releases/latest"), false);
    s.withExtraHeaders ("Accept: application/vnd.github+json\r\nUser-Agent: Beatbench").withConnectionTimeout (10000);
    if (! s.connect (nullptr))
        return juce::Result::fail ("Could not reach GitHub. Check your internet connection.");
    if (const int code = s.getStatusCode(); code != 200)
        return juce::Result::fail ("GitHub did not answer as expected (" + juce::String (code) + "). Try again later.");
    juce::MemoryBlock data;
    s.readIntoMemoryBlock (data, 1 << 20);
    const auto v = versionIn (data.toString());
    if (! v)
        return juce::Result::fail ("GitHub's answer could not be read. Try again later.");
    version = *v;
    return juce::Result::ok();
}
} // namespace bb::io
