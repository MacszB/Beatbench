#include "app/MainWindow.h"

#include "app/MainComponent.h"

namespace bb
{
MainWindow::MainWindow (const juce::String& name)
    : DocumentWindow (name, juce::Colour (0xff171a20), DocumentWindow::allButtons)
{
    setUsingNativeTitleBar (true);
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
