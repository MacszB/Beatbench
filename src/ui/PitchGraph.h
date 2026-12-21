#pragma once

#include "model/ProjectState.h"
#include "ui/Theme.h"

#include "dsp/VocalDsp.h"

// The vocal studio's pitch graph (vocals.js drawGraph): the notes a take was sung on, where auto-tune
// moves them, and the harmony voices. Drag a note up or down to move it (a take edit, by semitones);
// double-click a moved note to put it back.
namespace bb::ui
{
class PitchGraph final : public juce::Component
{
public:
    explicit PitchGraph (model::ProjectState& state) : state (state) {}
    void setTake (const juce::String& id) { takeId = id; segFor = nullptr; repaint(); }
    const juce::String& take() const { return takeId; }
    juce::String status; // what the processor is doing, while it finds the notes

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    struct Geo { float KW, gw, rh; double dur, hop; int lo, hi; };
    float xOf (double s) const { return geo.KW + static_cast<float> (s / geo.dur) * geo.gw; }
    float yOf (double m) const { return static_cast<float> (geo.hi - m + .5) * geo.rh + 4; }
    const std::vector<dsp::vdsp::Segment>& segs();
    int hit (juce::Point<float> p);
    double editAt (const dsp::vdsp::Segment& s) const;
    void moveNote (const dsp::vdsp::Segment& s, int d);

    model::ProjectState& state;
    juce::String takeId;
    std::optional<Geo> valid;
    Geo geo {};
    std::vector<dsp::vdsp::Segment> segList;
    const void* segFor = nullptr;
    std::vector<float> curveKey;
    int hover = -1, drag = -1, dragDy = 0;
    float dragY0 = 0;
    juce::Point<float> mouse { -1, -1 };
};
} // namespace bb::ui
