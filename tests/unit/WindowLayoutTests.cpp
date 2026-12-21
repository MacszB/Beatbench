#include "ui/WindowLayout.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>

using bb::ui::WindowLayout;

TEST_CASE ("WindowLayout: defaults, opening, closing and the front window", "[ui][windows]")
{
    WindowLayout L;
    L.setWorkspaceSize (1400, 800);
    CHECK (L.win ("list").open);
    CHECK (L.win ("rack").open);
    CHECK (L.front() == "rack");
    L.open ("roll");
    CHECK (L.front() == "roll");
    L.close ("roll");
    CHECK (L.front() == "rack");
    L.toggle ("rack"); // front and not buried: closes
    CHECK_FALSE (L.win ("rack").open);
}

TEST_CASE ("WindowLayout: pinned windows stay above, and never hide each other", "[ui][windows]")
{
    WindowLayout L;
    L.setWorkspaceSize (1400, 800);
    L.pin ("rack", true);
    L.pin ("list", true); // the playlist fills the workspace; clicking it must not bury the rack
    L.focus ("list");
    CHECK (L.win ("rack").z > L.win ("list").z);
    L.open ("mix"); // unpinned: below both pinned windows
    CHECK (L.win ("mix").z < L.win ("list").z);
    CHECK (L.win ("mix").z < L.win ("rack").z);
}

TEST_CASE ("WindowLayout: edges, resizing with snapping, Alt places freely", "[ui][windows]")
{
    WindowLayout L;
    L.setWorkspaceSize (1400, 800);
    L.close ("rack");
    L.open ("roll");
    auto& w = L.win ("roll");
    w.x = 100; w.y = 100; w.w = 600; w.h = 400;
    const auto e = L.edgeAt (700 + 3, 300); // just outside the right edge
    REQUIRE (e.has_value());
    CHECK (e->id == "roll");
    CHECK (e->e == "e");
    CHECK (L.edgeAt (102, 102)->e == "nw");

    L.beginResize (*e, 703, 300);
    L.moveTo (1396, 300, false); // the edge lands at 1393, within 9 px of the right side: snaps to 1400
    CHECK (L.win ("roll").w == 1300);
    L.moveTo (1396, 300, true);  // Alt: free
    CHECK (L.win ("roll").w == 1293);
    L.end();
    CHECK_FALSE (L.interacting());
}

TEST_CASE ("WindowLayout: dragging snaps a side to the workspace; double-click on an edge stretches", "[ui][windows]")
{
    WindowLayout L;
    L.setWorkspaceSize (1400, 800);
    L.close ("rack");
    L.open ("mix");
    auto& w = L.win ("mix");
    w.x = 100; w.y = 200; w.w = 500; w.h = 300;
    L.beginDrag ("mix", 300, 210);
    L.moveTo (300 - 95, 210, false); // left side to x = 5: snaps to 0
    CHECK (L.win ("mix").x == 0);
    L.end();
    L.stretch ({ "mix", "s" });
    CHECK (L.win ("mix").y + L.win ("mix").h == 800);
}

TEST_CASE ("WindowLayout: saves and restores", "[ui][windows]")
{
    WindowLayout a;
    a.setWorkspaceSize (1400, 800);
    a.pin ("mix", true);
    WindowLayout b;
    b.setWorkspaceSize (1400, 800);
    b.fromVar (a.toVar());
    CHECK (b.win ("mix").open);
    CHECK (b.win ("mix").top);
    CHECK (b.front() == a.front());
}

TEST_CASE ("WindowLayout: asking for a window before the first size still gives the defaults", "[ui][windows]")
{
    WindowLayout L;
    CHECK_FALSE (L.win ("rack").top); // e.g. the toolbar's pin dots, before the workspace has a size
    L.setWorkspaceSize (1400, 800);
    CHECK (L.win ("rack").open);
    CHECK (L.win ("list").w == 1400);
}

TEST_CASE ("WindowLayout: windows scale with the workspace and stay inside it", "[ui][windows]")
{
    WindowLayout L;
    L.setWorkspaceSize (1560, 900);
    auto& mix = L.win ("mix");
    mix = { 300, 450, 1000, 450 };   // fits, the bottom half
    auto& roll = L.win ("roll");
    roll = { 1060, 0, 500, 450 };    // snapped to the right edge, the top half
    auto& sc = L.win ("sc");
    sc = { 1500, 100, 400, 300 };    // hangs off the right on purpose
    L.setWorkspaceSize (1280, 720);  // a laptop
    CHECK (mix.x + mix.w <= 1280);
    CHECK (std::abs (mix.y + mix.h - 720) < .01);  // still at the bottom
    CHECK (std::abs (roll.x + roll.w - 1280) < .01); // still snapped right
    CHECK (std::abs (roll.y + roll.h - mix.y) < .01); // the two still meet
    CHECK (sc.x == 1280 - 80);       // only kept reachable (80 px), as before
    L.setWorkspaceSize (1560, 900);
    CHECK (std::abs (roll.x + roll.w - 1560) < .01); // and back
}

TEST_CASE ("WindowLayout: windows snap to the playlist's track list", "[ui][windows]")
{
    WindowLayout L;
    L.setWorkspaceSize (1400, 800);
    L.innerEdges["list"] = 113; // its 1 px border and 112 px track names
    auto& list = L.win ("list");
    list = { 0, 0, 1400, 800 };
    list.open = true;
    auto& rack = L.win ("rack");
    rack.open = true;
    rack.x = 300;
    rack.y = 300;
    L.beginDrag ("rack", 310, 310);
    L.moveTo (310 - 180, 310, false); // left side to 120: within 9 px of the track list
    L.end();
    CHECK (rack.x == 113);
    list.max = true; // filling the workspace by maximize: the same
    L.beginDrag ("rack", 400, 310);
    L.moveTo (400 + 6, 310, false); // 113 -> 119
    L.end();
    CHECK (rack.x == 113);
}

TEST_CASE ("WindowLayout: windows hidden behind another give no snap stops", "[ui][windows]")
{
    WindowLayout L;
    L.setWorkspaceSize (1400, 800);
    L.innerEdges["list"] = 113;
    auto& list = L.win ("list");
    list = { 0, 0, 1400, 800 };
    list.open = true;
    list.z = 6;
    auto& sc = L.win ("sc"); // open, but behind the playlist: out of sight
    sc = { 82, 300, 900, 400 };
    sc.open = true;
    sc.z = 3;
    auto& rack = L.win ("rack");
    rack = { 400, 300, 600, 400 };
    rack.open = true;
    rack.z = 7;
    L.close ("mix");
    L.close ("roll");
    L.beginDrag ("rack", 410, 310);
    L.moveTo (410 - 400 + 86, 310, false); // left side to 86: near the hidden window's 82, no stop there
    L.end();
    CHECK (rack.x == 86);
    sc.z = 8; // in front: its edge counts
    L.beginDrag ("rack", 96, 310);
    L.moveTo (96 - 1, 310, false); // 85: snaps to 82
    L.end();
    CHECK (rack.x == 82);
}
