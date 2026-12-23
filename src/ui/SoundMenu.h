#pragma once

#include "model/SoundCatalog.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

// A menu of every built-in sound by category; where a category has both kinds, the synthesized ones and the recorded
// (organic) ones under their own headings. The current sound is ticked.
namespace bb::ui
{
inline void addSoundMenus (juce::PopupMenu& menu, const juce::String& current, std::function<void (const model::SoundInfo&)> pick)
{
    const auto& cat = model::SoundCatalog::builtIn();
    const auto* now = cat.find (current);
    for (auto& c : cat.categories())
    {
        juce::PopupMenu sub;
        const auto organic = cat.inCategory (c.name, model::SoundNature::organic), synthetic = cat.inCategory (c.name, model::SoundNature::synthetic);
        const auto list = [&] (const std::vector<const model::SoundInfo*>& sounds, const char* heading)
        {
            if (sounds.empty())
                return;
            if (! organic.empty() && ! synthetic.empty())
                sub.addSectionHeader (heading);
            for (auto* s : sounds)
                sub.addItem (s->name, true, s == now, [pick, s] { pick (*s); });
        };
        list (organic, "Organic (recorded)");
        list (synthetic, "Synthetic");
        menu.addSubMenu (c.name, sub, true, nullptr, now != nullptr && now->cat == c.name);
    }
}
} // namespace bb::ui
