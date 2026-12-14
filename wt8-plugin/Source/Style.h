// Colours, fonts and small drawing helpers of the "gold sections" panel, taken from particledots' Anamnesis panel
// (github.com/particledots/Anamnesis-, plugin/Source/Style.h): black panel, gold hairline frames and flow lines,
// cream knob caps on black skirts, blue lamps meaning on or chosen. Fonts: Space Grotesk and Marcellus (OFL, see Fonts/).

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <WT8FontData.h>

namespace PdStyle
{
    inline juce::Colour panel()     { return juce::Colour(0xff0b0b0c); }
    inline juce::Colour gold()      { return juce::Colour(0xffb08d57); }   // frames, lines, outlines
    inline juce::Colour goldText()  { return juce::Colour(0xffd4b27a); }   // the title, section and row titles
    inline juce::Colour text()      { return juce::Colour(0xffe8e1d0); }   // labels, chosen settings
    inline juce::Colour muted()     { return juce::Colour(0xffa39886); }   // values, choices not chosen
    inline juce::Colour faint()     { return juce::Colour(0xff5e574b); }
    inline juce::Colour lamp()      { return juce::Colour(0xff4c9bff); }   // on / chosen / playing now
    inline juce::Colour lampFill()  { return juce::Colour(0xff1b3a66); }
    inline juce::Colour rec()       { return juce::Colour(0xffe0605a); }   // the one other colour: recording
    inline juce::Colour recFill()   { return juce::Colour(0xff4a1c1a); }
    inline juce::Colour cell()      { return juce::Colour(0xff1a1917); }   // a step that is in use
    inline juce::Colour skirt()     { return juce::Colour(0xff121212); }
    inline juce::Colour skirtLine() { return juce::Colour(0xff2e2a22); }
    inline juce::Colour cap()       { return juce::Colour(0xffe9e2d2); }
    inline juce::Colour capLine()   { return juce::Colour(0xffbfb6a2); }
    inline juce::Colour pointer()   { return juce::Colour(0xff161514); }
    inline juce::Colour menu()      { return juce::Colour(0xff16161a); }

    inline constexpr float dimAlpha = 0.38f;   // a control that does nothing at the moment

    struct Faces
    {
        juce::Typeface::Ptr regular = load(WT8FontData::SpaceGroteskRegular_ttf, WT8FontData::SpaceGroteskRegular_ttfSize);
        juce::Typeface::Ptr medium  = load(WT8FontData::SpaceGroteskMedium_ttf, WT8FontData::SpaceGroteskMedium_ttfSize);
        juce::Typeface::Ptr title   = load(WT8FontData::MarcellusRegular_ttf, WT8FontData::MarcellusRegular_ttfSize);
        static juce::Typeface::Ptr load(const char* data, int size) { return juce::Typeface::createSystemTypefaceFor(data, (size_t) size); }
    };

    inline juce::Font make(juce::Typeface::Ptr face, float size, float spacing)
    {
        juce::FontOptions o = face != nullptr ? juce::FontOptions(face) : juce::FontOptions();
        juce::Font f(o.withPointHeight(size));
        if (spacing > 0.0f) f = f.withExtraKerningFactor(spacing / f.getHeight());
        return f;
    }
    // size = point size; spacing = extra space between letters, in the same units
    inline juce::Font font(float size, float spacing = 0.0f, bool medium = false)
    {
        juce::SharedResourcePointer<Faces> faces; // (the look-and-feel holds one, so the files are read once per open window)
        return make(medium ? faces->medium : faces->regular, size, spacing);
    }
    inline juce::Font titleFont(float size, float spacing)
    {
        juce::SharedResourcePointer<Faces> faces;
        return make(faces->title, size, spacing);
    }

    inline float widthOf(const juce::String& s, const juce::Font& f)
    {
        juce::GlyphArrangement ga;
        ga.addLineOfText(f, s, 0.0f, 0.0f);
        return ga.getBoundingBox(0, -1, true).getWidth();
    }

    // the given size, or a smaller one if the text would not fit in `room` (never below `least` x the size)
    inline juce::Font fitted(const juce::String& s, float room, float size, float spacing, bool medium = false, float least = 0.72f)
    {
        float z = size, sp = spacing;
        auto f = font(z, sp, medium);
        while (widthOf(s, f) > room && z > size * least)
        {
            z -= size * 0.025f;
            sp = juce::jmax(0.0f, sp - spacing * 0.06f);
            f = font(z, sp, medium);
        }
        return f;
    }

    // text on the baseline y, centred on x (or starting / ending at x)
    inline void textAt(juce::Graphics& g, const juce::String& s, const juce::Font& f, float x, float y, juce::Colour c,
                       juce::Justification just = juce::Justification::centred)
    {
        const float w = widthOf(s, f);
        const float left = just == juce::Justification::centredLeft ? x : just == juce::Justification::centredRight ? x - w : x - w * 0.5f;
        juce::GlyphArrangement ga;
        ga.addLineOfText(f, s, left, y);
        g.setColour(c);
        ga.draw(g);
    }

    // lit = blue with a soft halo; off = a thin ring
    inline void drawLamp(juce::Graphics& g, float cx, float cy, bool lit, float r, juce::Colour on = lamp())
    {
        if (lit)
        {
            g.setColour(on.withMultipliedAlpha(0.22f));
            g.fillEllipse(cx - r * 2.1f, cy - r * 2.1f, r * 4.2f, r * 4.2f);
            g.setColour(on);
            g.fillEllipse(cx - r, cy - r, r * 2.0f, r * 2.0f);
        }
        else
        {
            g.setColour(muted());
            g.drawEllipse(cx - r + 0.3f, cy - r + 0.3f, r * 2.0f - 0.6f, r * 2.0f - 0.6f, juce::jmax(0.8f, r * 0.34f));
        }
    }

    // A section frame: gold hairline with its title set into the top line. s = window scale.
    inline void drawFrame(juce::Graphics& g, juce::Rectangle<float> r, const juce::String& title, float s)
    {
        const auto f = font(10.5f * s, 1.8f * s);
        const float tw = widthOf(title, f);
        juce::Path p;
        p.addRoundedRectangle(r.reduced(0.5f), 10.0f * s);
        {
            juce::Graphics::ScopedSaveState save(g);
            g.excludeClipRegion(juce::Rectangle<float>(r.getX() + 12.0f * s, r.getY() - 6.0f * s, tw + 12.0f * s, 12.0f * s).toNearestInt());
            g.setColour(gold());
            g.strokePath(p, juce::PathStrokeType(0.9f * juce::jmax(1.0f, s)));
        }
        textAt(g, title, f, r.getX() + 18.0f * s, r.getY() + 3.8f * s, goldText(), juce::Justification::centredLeft);
    }

    // The header line, in design units (window at its default size): the title in Marcellus between two ornament lines,
    // PARTICLEDOTS at the left. The check program measures the drawn pixels against this.
    struct Header
    {
        float centre, y;            // the title's centre and the ornament lines' height
        float size, spacing;        // the title's font
        float titleLeft, titleRight;
        float lineLeft, lineRight;  // outer ends of the ornament lines; they stop 12 units short of the title
        float brandLeft, brandRight;
    };
    inline Header header(bool midiFx)
    {
        Header h;
        h.centre = midiFx ? 333.0f : 420.0f;
        h.y = midiFx ? 24.0f : 22.0f;
        h.size = 24.0f;
        h.spacing = midiFx ? 2.5f : 8.0f;
        const float w = widthOf(midiFx ? "dotriaconta-tone" : "IPMOK", titleFont(h.size, h.spacing)) - h.spacing;
        h.titleLeft = h.centre - w * 0.5f;
        h.titleRight = h.centre + w * 0.5f;
        const float line = midiFx ? 60.0f : 90.0f;
        h.lineLeft = h.titleLeft - 12.0f - line;
        h.lineRight = h.titleRight + 12.0f + line;
        h.brandLeft = 18.0f;
        h.brandRight = h.brandLeft + widthOf("PARTICLEDOTS", font(10.5f, 2.2f));
        return h;
    }
}
