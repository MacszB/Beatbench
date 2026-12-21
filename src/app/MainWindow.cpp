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
    centreWithSize (getWidth(), getHeight());
    setVisible (true);
}

void MainWindow::closeButtonPressed()
{
    juce::JUCEApplication::getInstance()->systemRequestedQuit();
}
} // namespace bb
