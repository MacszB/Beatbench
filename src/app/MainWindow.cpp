#include "app/MainWindow.h"
#include "app/StartupMarks.h"

#include "app/MainComponent.h"

namespace bb
{
MainWindow::MainWindow (const juce::String& name)
    : DocumentWindow (name, juce::Colour (0xff171a20), DocumentWindow::allButtons)
{
    app::startupMark ("w: document window made");
    setUsingNativeTitleBar (true);
    app::startupMark ("w: native title bar");
    setContentOwned (new MainComponent(), true);
    setResizable (true, true);
    setResizeLimits (640, 420, 10000, 10000);
    // the screen it opens on, without the taskbar: a smaller screen (a 1366 x 768 laptop, 125% scaling)
    // can't hold 1560 x 900 plus the title bar, and the window's top went above the screen. Then it opens
    // maximized, and its normal size fits too (for when it is restored).
    const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
    const auto area = display != nullptr ? display->userBounds.toNearestInt() : juce::Rectangle<int> (0, 0, 1920, 1040);
    constexpr int frameW = 16, frameH = 40; // the native frame and title bar around the content
    const bool fits = getWidth() + frameW <= area.getWidth() && getHeight() + frameH <= area.getHeight();
    if (! fits)
        setSize (std::min (getWidth(), area.getWidth() - frameW), std::min (getHeight(), area.getHeight() - frameH));
    setBounds (area.withSizeKeepingCentre (getWidth(), getHeight()).withY (std::max (area.getY() + frameH - 8, area.getCentreY() - getHeight() / 2)));
    setVisible (true);
    if (! fits)
        setFullScreen (true); // (with the native title bar: maximized, the taskbar left visible)
}

void MainWindow::closeButtonPressed()
{
    juce::JUCEApplication::getInstance()->systemRequestedQuit();
}
} // namespace bb
