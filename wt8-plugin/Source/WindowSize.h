// The window's size (the ZOOM menu at the top right, and the drag corner). It is remembered per computer and per plugin in a
// small settings file, never in a project or a preset. The first time (no file yet) the size is picked to fit the screen.
// The menu follows the one in particledots' Anamnesis panel.

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace WindowSize
{
    inline constexpr int kZooms[] = {60, 70, 75, 80, 90, 100, 110, 125, 150}; // percent of the design size
    inline constexpr double kMin = 0.6, kMax = 1.5;                           // also the drag corner's limits
    inline constexpr int kHostBars = 90;  // height of the host's own bars around a plug-in window (title bar + plug-in header)
    inline constexpr int kHostSides = 20;

    // the largest menu size, up to 100 %, at which a w x h window fits the screen area (the smallest if none does)
    inline double fit(juce::Rectangle<int> screen, int w, int h)
    {
        if (screen.isEmpty()) return 1.0;
        int best = kZooms[0];
        for (int z : kZooms)
            if (z <= 100 && w * z <= (screen.getWidth() - kHostSides) * 100 && h * z <= (screen.getHeight() - kHostBars) * 100)
                best = z;
        return best / 100.0;
    }

    // the usable area (without menu bar and Dock) of the screen the mouse is on: the one the window is being opened on
    inline juce::Rectangle<int> screenInUse()
    {
        const auto& displays = juce::Desktop::getInstance().getDisplays();
        auto* d = displays.getDisplayForPoint(juce::Desktop::getInstance().getMainMouseSource().getScreenPosition().roundToInt());
        if (d == nullptr) d = displays.getPrimaryDisplay();
        return d != nullptr ? d->userArea : juce::Rectangle<int>();
    }

    // 0 = nothing remembered (no file, or one that cannot be read)
    inline double load(const juce::File& file)
    {
        const auto xml = juce::parseXML(file);
        if (xml == nullptr || !xml->hasTagName("window")) return 0.0;
        const double z = xml->getDoubleAttribute("zoom", 0.0);
        return z > 0.0 ? juce::jlimit(kMin, kMax, z) : 0.0;
    }

    inline void save(const juce::File& file, double zoom)
    {
        juce::XmlElement xml("window");
        xml.setAttribute("zoom", juce::jlimit(kMin, kMax, zoom));
        if (file.getParentDirectory().createDirectory()) xml.writeTo(file);
    }

    // the drag corner's limits, plus word of when a drag has changed the size
    struct Corner : public juce::ComponentBoundsConstrainer
    {
        std::function<int()> width;
        std::function<void()> dragged;
        int startWidth = 0;
        void resizeStart() override { startWidth = width ? width() : 0; }
        void resizeEnd() override { if (width && dragged && width() != startWidth) dragged(); } // a mere click changes nothing
    };
}
