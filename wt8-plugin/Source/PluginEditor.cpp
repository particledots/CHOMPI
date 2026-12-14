#include "PluginEditor.h"
#include "WavetableImport.h"

using namespace PdStyle;

namespace
{
// v0.15: six sequencer rows (EDIT, PLAY, DIRECTION, SCALE, LANE, PATTERN) made the window 36 px taller than v0.14 (840 x 898);
// v0.16: a seventh row (CHAIN) makes it another 36 px taller
#if WT8_MIDI_FX
// the MIDI effect build has no sound knobs: the two knob rows (378 px) and the gap below them are gone
// v0.29: the six sequencer knobs (GATE PROB / LOOP SEED / SWING ACCENT) sit in a strip under the sequencer panel instead of in a column inside it
constexpr int kKnobStripH = 112;
constexpr int kWindowW = 666, kWindowH = 970 - 378 - 10 + kKnobStripH; // v0.29.1: 666 wide (was 840): the rows end about 640 units from the left, so a wider panel only left an empty band at its right
constexpr int kKnobRowsH = 0;
#else
constexpr int kKnobStripH = 0;
constexpr int kWindowW = 840, kWindowH = 970;
constexpr int kKnobRowsH = 378;
#endif
} // namespace

// ---------------------------------------------------------------------------------------------
IpmohcLookAndFeel::IpmohcLookAndFeel()
{
    setColour(juce::Slider::textBoxTextColourId, muted());
    setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour(juce::Slider::textBoxHighlightColourId, lampFill());
    setColour(juce::Label::textColourId, text());
    setColour(juce::TextEditor::backgroundColourId, panel());
    setColour(juce::TextEditor::textColourId, text());
    setColour(juce::TextEditor::highlightColourId, lampFill());
    setColour(juce::TextEditor::outlineColourId, gold());
    setColour(juce::TextEditor::focusedOutlineColourId, gold());
    setColour(juce::CaretComponent::caretColourId, text());
    setColour(juce::TextButton::textColourOffId, text());
    setColour(juce::TextButton::textColourOnId, text());
    setColour(juce::ComboBox::backgroundColourId, panel());
    setColour(juce::ComboBox::textColourId, text());
    setColour(juce::ComboBox::outlineColourId, gold());
    setColour(juce::ComboBox::arrowColourId, gold());
    setColour(juce::PopupMenu::backgroundColourId, menu());
    setColour(juce::PopupMenu::textColourId, text());
    setColour(juce::PopupMenu::highlightedBackgroundColourId, lampFill());
    setColour(juce::PopupMenu::highlightedTextColourId, text());
    setColour(juce::PopupMenu::headerTextColourId, goldText()); // v0.9: the STARTER / USER headings in the preset list
    setColour(juce::AlertWindow::backgroundColourId, menu());
    setColour(juce::AlertWindow::textColourId, text());
    setColour(juce::AlertWindow::outlineColourId, gold());
}

juce::Font IpmohcLookAndFeel::getTextButtonFont(juce::TextButton& b, int)
{
    return fitted(b.getButtonText(), buttonTextRoom(b), 10.5f * scale, 1.0f * scale);
}

// the width a button has for its words (a switch gives some of it to its lamp)
float IpmohcLookAndFeel::buttonTextRoom(const juce::Button& b) const
{
    const bool lamped = (bool) b.getProperties().getWithDefault("lamp", false);
    const int seg = b.getProperties().getWithDefault("seg", 0);
    const float pad = seg != 0 ? 6.0f : 8.0f;
    const bool showsLamp = seg != 0 ? b.getToggleState() : lamped;
    return (float) b.getWidth() - (pad + (showsLamp ? 11.0f : 0.0f)) * scale;
}

juce::Font IpmohcLookAndFeel::getComboBoxFont(juce::ComboBox& c)
{
    return fitted(c.getText(), (float) c.getWidth() - 30.0f * scale, 11.0f * scale, 0.4f * scale);
}

void IpmohcLookAndFeel::drawComboBox(juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto r = juce::Rectangle<float>(0.0f, 0.0f, (float) width, (float) height).reduced(0.7f);
    const float a = box.isEnabled() ? 1.0f : dimAlpha;
    g.setColour(gold().withAlpha(a));
    g.drawRoundedRectangle(r, r.getHeight() * 0.5f, 0.8f * juce::jmax(1.0f, scale));
    juce::Path chevron;
    const float cx = (float) width - 12.0f * scale, cy = (float) height * 0.5f;
    chevron.startNewSubPath(cx - 4.0f * scale, cy - 2.0f * scale);
    chevron.lineTo(cx, cy + 2.5f * scale);
    chevron.lineTo(cx + 4.0f * scale, cy - 2.0f * scale);
    g.strokePath(chevron, juce::PathStrokeType(juce::jmax(0.9f, 1.0f * scale)));
}

void IpmohcLookAndFeel::positionComboBoxText(juce::ComboBox& box, juce::Label& label)
{
    const int left = juce::roundToInt(10.0f * scale), right = juce::roundToInt(20.0f * scale);
    label.setBorderSize(juce::BorderSize<int>(0));
    label.setBounds(left, 0, box.getWidth() - left - right, box.getHeight());
    label.setFont(getComboBoxFont(box));
}

void IpmohcLookAndFeel::drawComboBoxTextWhenNothingSelected(juce::Graphics& g, juce::ComboBox& box, juce::Label& label)
{
    g.setColour(muted());
    g.setFont(fitted(box.getTextWhenNothingSelected(), (float) label.getWidth(), 11.0f * scale, 0.4f * scale));
    g.drawText(box.getTextWhenNothingSelected(), label.getBounds(), juce::Justification::centredLeft); // (JUCE's own draws at the box's edge)
}

// Three kinds of label: a list's chosen text, a knob's value box, and everything else (names and captions), which
// carry their size and letter spacing as properties and shrink a little when the words would not fit.
juce::Font IpmohcLookAndFeel::getLabelFont(juce::Label& l)
{
    const float room = (float) l.getBorderSize().subtractedFrom(l.getLocalBounds()).getWidth();
    if (dynamic_cast<juce::ComboBox*>(l.getParentComponent()) != nullptr)
        return fitted(l.getText(), room, 11.0f * scale, 0.4f * scale);
    const float size = l.getProperties().getWithDefault("fontHeight", 12.0f);
    const float spacing = (float) l.getProperties().getWithDefault("spacing", 0.0f) * scale;
    const bool medium = l.getProperties().getWithDefault("bold", false);
    if (dynamic_cast<juce::Slider*>(l.getParentComponent()) != nullptr) return font(size, spacing, medium);
    // (a loaded wavetable's file name is cut short rather than shrunk until it cannot be read)
    return fitted(l.getText(), room, size, spacing, medium, l.getText().startsWith("USER: ") ? 0.9f : 0.72f);
}

// Action buttons are gold pills. Switches carry a lamp (blue when on; red for REC). The LANE and view choices are
// joined into one pill each, the chosen one marked by its lamp.
void IpmohcLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
{
    const bool lamped = (bool) b.getProperties().getWithDefault("lamp", false);
    const bool red = (bool) b.getProperties().getWithDefault("red", false);
    const int seg = b.getProperties().getWithDefault("seg", 0); // 1 first, 2 middle, 3 last of a joined pill
    const bool lit = lamped && seg == 0 && b.getToggleState();
    const float a = b.isEnabled() ? 1.0f : dimAlpha;
    auto r = b.getLocalBounds().toFloat().reduced(0.7f);
    const float radius = r.getHeight() * 0.5f, line = juce::jmax(1.0f, scale);
    if (seg == 1) r = r.withRight(r.getRight() + r.getHeight());       // the open sides run out of the button and are clipped
    if (seg == 2) r = r.withLeft(r.getX() - r.getHeight()).withRight(r.getRight() + r.getHeight());
    if (seg == 3) r = r.withLeft(r.getX() - r.getHeight());

    if (lit) { g.setColour((red ? recFill() : lampFill()).withMultipliedAlpha(a)); g.fillRoundedRectangle(r, radius); }
    else if (b.isEnabled() && (over || down)) { g.setColour(gold().withAlpha(down ? 0.22f : 0.10f)); g.fillRoundedRectangle(r, radius); }
    g.setColour((lit ? (red ? rec() : lamp()) : gold()).withMultipliedAlpha(a));
    g.drawRoundedRectangle(r, radius, (lit ? 1.2f : 0.8f) * line);
    if (seg == 2 || seg == 3) g.fillRect(0.0f, 1.0f, 0.8f * line, (float) b.getHeight() - 2.0f);
}

void IpmohcLookAndFeel::drawButtonText(juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    const bool lamped = (bool) b.getProperties().getWithDefault("lamp", false);
    const bool red = (bool) b.getProperties().getWithDefault("red", false);
    const int seg = b.getProperties().getWithDefault("seg", 0);
    const bool on = b.getToggleState();
    const float a = b.isEnabled() ? 1.0f : dimAlpha;
    const auto f = getTextButtonFont(b, b.getHeight());
    const float w = widthOf(b.getButtonText(), f);
    const bool showsLamp = seg != 0 ? on : lamped;
    const float lampW = showsLamp ? 11.0f * scale : 0.0f;
    const float x = ((float) b.getWidth() - w - lampW) * 0.5f, cy = (float) b.getHeight() * 0.5f;
    if (showsLamp) drawLamp(g, x + 3.0f * scale, cy, on, 2.6f * scale, (red ? rec() : lamp()).withMultipliedAlpha(a));
    textAt(g, b.getButtonText(), f, x + lampW, cy + 3.8f * scale,
           (seg != 0 && !on ? muted() : text()).withMultipliedAlpha(a), juce::Justification::centredLeft);
}

// A black skirt with a cream cap and a dark pointer inside a thin gold range arc; a gold tick at 12 o'clock on the
// knobs that work both ways from the middle.
void IpmohcLookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos,
                                         float startAngle, float endAngle, juce::Slider& s)
{
    // v0.25: when the cell is taller than the dial is wide, the dial sits directly under its value (top of the cell) instead of floating in the middle
    const auto bounds = juce::Rectangle<int>(x, y, w, juce::jmin(h, w)).toFloat().reduced(4.0f);
    const float radius = juce::jmin(bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto c = bounds.getCentre();
    const float u = radius / 27.0f, k = radius / 31.0f;
    const bool bipolar = (bool) s.getProperties().getWithDefault("bipolar", false);
    const float a = s.isEnabled() ? 1.0f : dimAlpha;

    juce::Path range;
    range.addCentredArc(c.x, c.y, radius, radius, 0.0f, startAngle, endAngle, true);
    g.setColour(gold().withAlpha(a));
    g.strokePath(range, juce::PathStrokeType(juce::jmax(0.8f, 0.9f * u)));
    for (float end : {startAngle, endAngle})
        g.fillEllipse(c.x + radius * std::sin(end) - 1.6f * u, c.y - radius * std::cos(end) - 1.6f * u, 3.2f * u, 3.2f * u);
    if (bipolar) g.fillRect(c.x - 0.8f * u, c.y - radius - 2.5f * u, 1.6f * u, 5.0f * u);

    auto disc = [&](float rad, juce::Colour fill, juce::Colour line, float lw)
    {
        g.setColour(fill.withAlpha(a));
        g.fillEllipse(c.x - rad, c.y - rad, rad * 2.0f, rad * 2.0f);
        g.setColour(line.withAlpha(a));
        g.drawEllipse(c.x - rad, c.y - rad, rad * 2.0f, rad * 2.0f, lw);
    };
    disc(24.0f * k, skirt(), skirtLine(), 1.2f * k);
    disc(18.0f * k, cap(), capLine(), 0.8f);

    const float angle = startAngle + pos * (endAngle - startAngle);
    const float sx = std::sin(angle), sy = -std::cos(angle);
    juce::Path p;
    p.startNewSubPath(c.x + 6.0f * k * sx, c.y + 6.0f * k * sy);
    p.lineTo(c.x + 16.0f * k * sx, c.y + 16.0f * k * sy);
    g.setColour(pointer().withAlpha(a));
    g.strokePath(p, juce::PathStrokeType(2.4f * k, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}


// ---------------------------------------------------------------------------------------------
static juce::String noteName(int n)
{
    static const char* names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    return juce::String(names[n % 12]) + juce::String(n / 12 - 2); // Logic's naming: MIDI 60 = C3
}

void StepGrid::refresh()
{
    SeqStep fresh[StepSequencer::kMaxSteps];
    int len = 0, playing = -1;
    seq_.snapshot(fresh, len, playing);
    bool changed = (len != len_) || (playing != playing_);
    for (int i = 0; i < StepSequencer::kMaxSteps && !changed; ++i)
        changed = fresh[i].note != steps_[i].note || fresh[i].rest != steps_[i].rest || fresh[i].prob != steps_[i].prob
                  || fresh[i].ratchet != steps_[i].ratchet || fresh[i].gate != steps_[i].gate || fresh[i].accent != steps_[i].accent
                  || fresh[i].octChance != steps_[i].octChance || fresh[i].condA != steps_[i].condA || fresh[i].condB != steps_[i].condB;
    if (!changed) return;
    for (int i = 0; i < StepSequencer::kMaxSteps; ++i) steps_[i] = fresh[i];
    len_ = len; playing_ = playing;
    repaint();
}

StepGrid::StepGrid(StepSequencer& s) : seq_(s)
{
    for (auto* b : {&page1Btn_, &page2Btn_})
    {
        b->setClickingTogglesState(true);
        b->setRadioGroupId(1003);
        b->getProperties().set("lamp", true);
        addChildComponent(*b); // only shown in the ring view
    }
    page1Btn_.setToggleState(true, juce::dontSendNotification);
    page1Btn_.onClick = [this] { if (page1Btn_.getToggleState()) setPage(0); };
    page2Btn_.onClick = [this] { if (page2Btn_.getToggleState()) setPage(1); };
}

void StepGrid::setView(View v)
{
    if (v == view_) return;
    view_ = v;
    hover_ = -1;
    page1Btn_.setVisible(v == View::Ring);
    page2Btn_.setVisible(v == View::Ring);
    repaint();
}

void StepGrid::setPage(int p)
{
    p = juce::jlimit(0, 1, p);
    if (p == page_) return;
    page_ = p;
    hover_ = -1;
    (p == 0 ? page1Btn_ : page2Btn_).setToggleState(true, juce::dontSendNotification);
    repaint();
}

void StepGrid::setHover(int step)
{
    if (step == hover_) return;
    hover_ = step;
    if (view_ != View::Grid) repaint();
}

const char* StepGrid::laneName(Lane l)
{
    switch (l)
    {
        case Lane::Pitch: return "PITCH";   case Lane::Prob: return "PROB";   case Lane::Ratchet: return "RATCH";
        case Lane::Gate: return "GATE";     case Lane::Accent: return "ACCENT"; case Lane::Oct: return "OCT";
        case Lane::Cond: return "COND";
    }
    return "";
}

// ---- ring geometry: rings of 16 buttons, slot 0 at 12 o'clock, clockwise; as big as the component allows ----
StepGrid::RingGeometry StepGrid::makeGeometry(juce::Point<float> centre, float outerR) const
{
    RingGeometry g;
    g.centre = centre;
    g.outerR = juce::jmax(10.0f, outerR);
    g.buttonR = g.outerR * 0.140f;
    g.trackR = g.outerR - g.buttonR - g.outerR * 0.04f;
    return g;
}

StepGrid::RingGeometry StepGrid::singleGeometry() const
{
    // the margin leaves room for the playing step's glow
    return makeGeometry(getLocalBounds().toFloat().getCentre(), (float) juce::jmin(getWidth(), getHeight()) * 0.5f - 8.0f);
}

StepGrid::RingGeometry StepGrid::ringGeometry(int ring) const
{
    if (view_ != View::TwoRings) return singleGeometry();
    // two rings side by side, as big as the height allows (and the width: two diameters and a small gap must fit)
    const float W = (float) getWidth(), H = (float) getHeight();
    const float gap = juce::jmax(6.0f, W * 0.02f);
    const float R = juce::jmax(10.0f, juce::jmin(H * 0.5f - 8.0f, (W - gap) * 0.25f));
    const float cx = W * 0.5f + (ring == 0 ? -1.0f : 1.0f) * (R + gap * 0.5f);
    return makeGeometry({cx, H * 0.5f}, R);
}

juce::Point<float> StepGrid::ringSlotCentre(int ring, int slot) const
{
    const auto g = ringGeometry(ring);
    const float a = -juce::MathConstants<float>::halfPi + juce::MathConstants<float>::twoPi * (float) slot / (float) kRingSlots;
    return {g.centre.x + g.trackR * std::cos(a), g.centre.y + g.trackR * std::sin(a)};
}

int StepGrid::slotToStep(int ring, int slot) const
{
    return view_ == View::TwoRings ? RingLayout::twoRingsStep(ring, slot) : RingLayout::singleRingStep(slot, page_);
}

bool StepGrid::stepToSlot(int step, int& ring, int& slot) const
{
    if (step < 0 || step >= StepSequencer::kMaxSteps) return false;
    if (view_ == View::TwoRings) { RingLayout::twoRingsSlot(step, ring, slot); return true; }
    if (step < page_ * kRingSlots || step >= (page_ + 1) * kRingSlots) return false;
    ring = 0; slot = step - page_ * kRingSlots;
    return true;
}

void StepGrid::resized()
{
    // the two page buttons (RING view) sit to the right of the ring, one above the other
    const auto g = singleGeometry();
    const float sc = getWidth() / 612.0f;
    const int bw = juce::roundToInt(64.0f * sc), bh = juce::roundToInt(26.0f * sc), gap = juce::roundToInt(6.0f * sc);
    const int x = juce::roundToInt(g.centre.x + g.outerR + 24.0f * sc);
    const int top = juce::roundToInt(g.centre.y) - bh - gap / 2;
    page1Btn_.setBounds(x, top, bw, bh);
    page2Btn_.setBounds(x, top + bh + gap, bw, bh);
}

juce::Rectangle<float> StepGrid::cellBounds(int i) const
{
    const float w = getWidth() / 16.0f, h = getHeight() / 2.0f;
    return juce::Rectangle<float>((i % 16) * w, (i / 16) * h, w, h).reduced(2.0f);
}

int StepGrid::cellAt(juce::Point<int> p) const
{
    if (!getLocalBounds().contains(p)) return -1;
    if (view_ != View::Grid) // the button whose centre is nearest, if the point is within (a little more than) its radius
    {
        const float maxD = singleGeometry().buttonR * 1.2f; // both views use the same button size
        int best = -1;
        float bestD = maxD;
        const auto pf = p.toFloat();
        for (int ring = 0; ring < numRings(); ++ring)
            for (int slot = 0; slot < kRingSlots; ++slot)
            {
                const float d = pf.getDistanceFrom(ringSlotCentre(ring, slot));
                if (d <= bestD) { bestD = d; best = slotToStep(ring, slot); }
            }
        return best;
    }
    const int col = juce::jlimit(0, 15, (int) (p.x / (getWidth() / 16.0f)));
    const int row = juce::jlimit(0, 1, (int) (p.y / (getHeight() / 2.0f)));
    return row * 16 + col;
}

int StepGrid::effectiveGate(const SeqStep& st) const
{
    return st.gate > 0 ? (int) st.gate : juce::jlimit(5, 100, juce::roundToInt(globalGate_ * 100.0f));
}

int StepGrid::laneValue(const SeqStep& st) const
{
    switch (lane_)
    {
        case Lane::Pitch:   return st.note;
        case Lane::Prob:    return st.prob;
        case Lane::Ratchet: return st.ratchet;
        case Lane::Gate:    return effectiveGate(st);
        case Lane::Oct:     return st.octChance;
        case Lane::Cond:    return StepSequencer::conditionToIndex(st.condA, st.condB);
        case Lane::Accent:  return st.accent ? 1 : 0;
    }
    return 0;
}

void StepGrid::setLaneValue(int i, int v)
{
    switch (lane_)
    {
        case Lane::Prob:    seq_.setProb(i, juce::jlimit(0, 100, v)); break;
        case Lane::Ratchet: seq_.setRatchet(i, juce::jlimit(1, StepSequencer::kMaxRatchet, v)); break;
        case Lane::Gate:    seq_.setStepGate(i, juce::jlimit(5, 100, v)); break;
        case Lane::Oct:     seq_.setOctChance(i, juce::jlimit(0, 100, v)); break;
        case Lane::Cond:
        {
            int a = 1, b = 1;
            StepSequencer::conditionFromIndex(juce::jlimit(0, StepSequencer::kNumConditions - 1, v), a, b);
            seq_.setCondition(i, a, b);
            break;
        }
        case Lane::Pitch: case Lane::Accent: break;
    }
}

juce::String StepGrid::describe(const SeqStep& st, float& fill, bool& bright, bool& dimBar) const
{
    fill = 0.0f; bright = true; dimBar = false;
    juce::String text;
    switch (lane_)
    {
        case Lane::Pitch:   text = noteName(st.note); break;
        case Lane::Prob:    fill = st.prob / 100.0f; text = juce::String(st.prob) + "%"; break;
        case Lane::Ratchet: fill = (st.ratchet - 1) / 7.0f; bright = st.ratchet > 1; text = "x" + juce::String(st.ratchet); break;
        case Lane::Gate:    fill = effectiveGate(st) / 100.0f; bright = st.gate > 0; dimBar = st.gate == 0; text = juce::String(effectiveGate(st)) + "%"; break;
        case Lane::Accent:  fill = st.accent ? 1.0f : 0.0f; bright = st.accent; text = st.accent ? "ACC" : "-"; break;
        case Lane::Oct:     fill = st.octChance / 100.0f; bright = st.octChance > 0; text = juce::String(st.octChance) + "%"; break;
        case Lane::Cond:    bright = st.condB > 1; text = st.condB > 1 ? juce::String(st.condA) + ":" + juce::String(st.condB) : juce::String("ALL"); break;
    }
    return text;
}

void StepGrid::paint(juce::Graphics& g)
{
    if (view_ != View::Grid) paintRing(g); else paintGrid(g);
}

// Gold fill = the step's value, blue = the step playing now, dash = rest, dotted outline = no step there.
void StepGrid::paintGrid(juce::Graphics& g)
{
    const float scale = getWidth() / 612.0f;
    const bool barLane = lane_ != Lane::Pitch;
    const float line = juce::jmax(1.0f, scale), corner = 6.0f * scale;
    for (int i = 0; i < StepSequencer::kMaxSteps; ++i)
    {
        const auto r = cellBounds(i);
        const bool inUse = i < len_;
        const bool isPlaying = i == playing_ && inUse;
        if (!inUse)
        {
            juce::Path p, dotted;
            p.addRoundedRectangle(r.reduced(0.5f), corner);
            const float dashes[] = {2.0f * scale, 3.0f * scale};
            juce::PathStrokeType(0.8f * line).createDashedStroke(dotted, p, dashes, 2);
            g.setColour(faint().withAlpha(0.75f));
            g.fillPath(dotted);
        }
        else
        {
            const SeqStep& st = steps_[i];
            const bool rest = st.rest;

            // what this lane shows for the step: a bar (fill 0..1), a text, and whether the value is a non-default one
            float fill = 0.0f; bool bright = true, dimBar = false;
            const juce::String words = describe(st, fill, bright, dimBar);

            // in the PITCH lane the playing step is filled solid; in the other lanes the fill is the value bar
            g.setColour(isPlaying && !barLane ? lampFill() : (rest ? panel() : cell()));
            g.fillRoundedRectangle(r, corner);
            if (barLane && !rest && fill > 0.0f)
            {
                juce::Path clip; clip.addRoundedRectangle(r, corner);
                g.saveState();
                g.reduceClipRegion(clip);
                const float h = r.getHeight() * fill;
                g.setColour((isPlaying ? lamp() : gold()).withAlpha(isPlaying ? 0.55f : (dimBar ? 0.22f : 0.45f)));
                g.fillRect(r.getX(), r.getBottom() - h, r.getWidth(), h);
                g.setColour((isPlaying ? lamp() : goldText()).withAlpha(dimBar && !isPlaying ? 0.45f : 1.0f));
                g.fillRect(r.getX(), r.getBottom() - h, r.getWidth(), 1.6f * line);
                g.restoreState();
            }
            if (isPlaying)
            {
                g.setColour(lamp().withAlpha(0.25f));
                g.drawRoundedRectangle(r, corner, 5.0f * scale);
                g.setColour(lamp());
                g.drawRoundedRectangle(r, corner, 2.0f * line);
            }
            else
            {
                g.setColour(gold().withAlpha(rest ? 0.35f : 0.9f));
                g.drawRoundedRectangle(r.reduced(0.5f), corner, 0.8f * line);
            }
            g.setColour(rest || !bright ? muted() : text());
            g.setFont(font(juce::jmax(9.0f, 12.0f * scale), 0.0f, true));
            g.drawText(rest ? juce::String("-") : words, r, juce::Justification::centred);
        }
        g.setColour((isPlaying ? text() : muted()).withAlpha(inUse ? 1.0f : 0.6f));
        g.setFont(font(juce::jmax(7.0f, 8.5f * scale)));
        g.drawText(juce::String(i + 1), r.reduced(4.0f * scale, 2.0f * scale), juce::Justification::topLeft);
    }
}

// ---- ring views (v0.7). Same colours as the grid: the lane value is the gold fill level of the button, the playing step is blue
// with a soft glow; steps beyond the LOOP length are faded; the exact value is in the middle. ----
void StepGrid::paintRing(juce::Graphics& g)
{
    const bool barLane = lane_ != Lane::Pitch;
    const int effLoop = loopLen_ <= 0 ? len_ : juce::jmin(loopLen_, len_);
    const int rings = numRings();
    const int pointed = dragIdx_ >= 0 ? dragIdx_ : hover_;
    const float line = juce::jmax(1.0f, getWidth() / 612.0f);

    for (int ring = 0; ring < rings; ++ring) // the tracks
    {
        const auto geo = ringGeometry(ring);
        g.setColour(gold().withAlpha(0.4f));
        g.drawEllipse(geo.centre.x - geo.trackR, geo.centre.y - geo.trackR, geo.trackR * 2.0f, geo.trackR * 2.0f, 0.9f * line);
    }

    if (view_ == View::TwoRings) // arrows where the path hops between the rings: step 9 -> 10 and step 25 -> 26
    {
        for (int from : {8, 24})
        {
            int r0 = 0, s0 = 0, r1 = 0, s1 = 0;
            stepToSlot(from, r0, s0); stepToSlot(from + 1, r1, s1);
            const float rb = ringGeometry(0).buttonR;
            const juce::Line<float> hop(ringSlotCentre(r0, s0), ringSlotCentre(r1, s1));
            g.setColour(gold());
            g.drawArrow(hop.withShortenedStart(rb + 3.0f).withShortenedEnd(rb + 3.0f), 1.0f * line, 7.0f * line, 6.0f * line);
        }
    }

    {   // soft glow behind the playing step
        int r = 0, sl = 0;
        if (playing_ >= 0 && playing_ < len_ && stepToSlot(playing_, r, sl))
        {
            const auto c = ringSlotCentre(r, sl);
            const float gr = ringGeometry(r).buttonR * 1.8f;
            g.setGradientFill(juce::ColourGradient(lamp().withAlpha(0.45f), c, lamp().withAlpha(0.0f), c.translated(gr, 0.0f), true));
            g.fillEllipse(c.x - gr, c.y - gr, gr * 2.0f, gr * 2.0f);
        }
    }

    for (int ring = 0; ring < rings; ++ring)
        for (int slot = 0; slot < kRingSlots; ++slot)
        {
            const int i = slotToStep(ring, slot);
            const auto c = ringSlotCentre(ring, slot);
            const float r = ringGeometry(ring).buttonR;
            const juce::Rectangle<float> box(c.x - r, c.y - r, r * 2.0f, r * 2.0f);
            const bool inUse = i < len_;
            const bool outsideLoop = inUse && i >= effLoop;
            const bool isPlaying = i == playing_ && inUse;

            if (outsideLoop) g.beginTransparencyLayer(0.4f);
            bool rest = true;
            if (!inUse)
            {
                juce::Path p, dotted;
                p.addEllipse(box.reduced(0.5f));
                const float dashes[] = {2.0f * line, 3.0f * line};
                juce::PathStrokeType(0.8f * line).createDashedStroke(dotted, p, dashes, 2);
                g.setColour(faint().withAlpha(0.8f));
                g.fillPath(dotted);
            }
            else
            {
                const SeqStep& st = steps_[i];
                rest = st.rest;
                float fill = 0.0f; bool bright = true, dimBar = false;
                describe(st, fill, bright, dimBar);

                g.setColour(isPlaying && !barLane ? lampFill() : (rest ? panel() : cell()));
                g.fillEllipse(box);
                if (barLane && !rest && fill > 0.0f)
                {
                    juce::Path clip; clip.addEllipse(box);
                    g.saveState();
                    g.reduceClipRegion(clip);
                    const float h = box.getHeight() * fill;
                    g.setColour((isPlaying ? lamp() : gold()).withAlpha(isPlaying ? 0.6f : (dimBar ? 0.25f : 0.5f)));
                    g.fillRect(box.getX(), box.getBottom() - h, box.getWidth(), h);
                    g.restoreState();
                }
                g.setColour(isPlaying ? lamp() : gold().withAlpha(rest ? 0.35f : 0.9f));
                g.drawEllipse(box.reduced(0.5f), (isPlaying ? 2.0f : 0.8f) * line);
            }
            if (i == pointed) // the step the readout describes
            {
                g.setColour(text());
                g.drawEllipse(box.reduced(2.0f * line), 1.6f * line);
            }
            g.setColour(!inUse || rest ? muted() : text());
            g.setFont(font(juce::jmax(7.0f, r * 0.8f), 0.0f, true));
            g.drawText(juce::String(i + 1), box, juce::Justification::centred);
            if (outsideLoop) g.endTransparencyLayer();
        }

    for (int ring = 0; ring < rings; ++ring) paintRingReadout(g, ring);
}

void StepGrid::paintRingReadout(juce::Graphics& g, int ring)
{
    const auto geo = ringGeometry(ring);
    const float R = geo.outerR;
    const auto c = geo.centre;

    // Which step this ring's middle describes. The step under the mouse (or being dragged) goes to the ring that holds it; in the
    // 2 RINGS view the other ring then shows the playing step if that is on it, else just the lane name.
    const int pointed = dragIdx_ >= 0 ? dragIdx_ : hover_;
    auto onThisRing = [&](int step) { int r = 0, sl = 0; return stepToSlot(step, r, sl) && r == ring; };
    int shown = -1;
    if (view_ == View::TwoRings)
    {
        if (pointed >= 0 && onThisRing(pointed)) shown = pointed;
        else if (playing_ >= 0 && playing_ < len_ && onThisRing(playing_)) shown = playing_;
    }
    else
        shown = pointed >= 0 ? pointed : (playing_ >= 0 && playing_ < len_ ? playing_ : -1); // the single ring also describes a playing step on the other page

    auto row = [&](const juce::String& words, float cy, float height, juce::Colour col)
    {
        juce::Font f = font(height, 0.0f, true);
        const float w = widthOf(words, f), maxW = R * 1.25f;
        if (w > maxW) f = font(height * maxW / w, 0.0f, true); // long texts shrink to fit inside the ring
        g.setColour(col);
        g.setFont(f);
        g.drawText(words, juce::Rectangle<float>(c.x - R * 0.7f, cy - height, R * 1.4f, height * 2.0f), juce::Justification::centred);
    };

    if (shown < 0) { row(laneName(lane_), c.y, R * 0.15f, goldText()); return; } // nothing to describe: just the lane name

    row("STEP " + juce::String(shown + 1), c.y - R * 0.30f, R * 0.12f, muted());
    row(laneName(lane_), c.y - R * 0.13f, R * 0.12f, goldText());
    if (shown >= len_) { row("EMPTY", c.y + R * 0.17f, R * 0.21f, muted()); return; }
    const SeqStep& st = steps_[shown];
    if (st.rest) { row("REST", c.y + R * 0.17f, R * 0.24f, muted()); return; }
    float fill = 0.0f; bool bright = true, dimBar = false;
    row(describe(st, fill, bright, dimBar), c.y + R * 0.17f, R * 0.28f, bright ? text() : muted());
    if (lane_ == Lane::Gate && st.gate == 0) row("FOLLOWS KNOB", c.y + R * 0.42f, R * 0.095f, muted());
}

void StepGrid::paintOverChildren(juce::Graphics& g)
{
    // ring view: a blue dot on the page button of the other page when the playing step is over there
    if (view_ != View::Ring || playing_ < 0 || playing_ >= len_) return;
    const int playPage = playing_ / kRingSlots;
    if (playPage == page_) return;
    const auto& b = playPage == 0 ? page1Btn_ : page2Btn_;
    const float d = 7.0f * getWidth() / 612.0f;
    drawLamp(g, (float) b.getRight() - d, (float) b.getY() + d * 0.8f, true, d * 0.5f);
}

void StepGrid::mouseDown(const juce::MouseEvent& e)
{
    dragIdx_ = cellAt(e.getPosition());
    dragged_ = false;
    dragStartY_ = e.y;
    dragStartValue_ = (dragIdx_ >= 0 && dragIdx_ < len_) ? laneValue(steps_[dragIdx_]) : (lane_ == Lane::Pitch ? 60 : 0);
    if (view_ != View::Grid) { setHover(dragIdx_); repaint(); } // the readout follows the step being pressed (vertical drag, as in the grid)
}

void StepGrid::mouseMove(const juce::MouseEvent& e)
{
    if (view_ != View::Grid) setHover(cellAt(e.getPosition()));
}

void StepGrid::mouseExit(const juce::MouseEvent&)
{
    if (view_ != View::Grid && dragIdx_ < 0) setHover(-1);
}

void StepGrid::mouseDrag(const juce::MouseEvent& e)
{
    if (dragIdx_ < 0 || dragIdx_ >= len_ || steps_[dragIdx_].rest || lane_ == Lane::Accent) return;
    const int dy = dragStartY_ - e.y;
    if (std::abs(dy) > 4) dragged_ = true;
    if (!dragged_) return;
    switch (lane_)
    {
        case Lane::Pitch: // with a scale set the stored note snaps to a scale tone while dragging
            seq_.setNote(dragIdx_, StepSequencer::quantizeNote(juce::jlimit(0, 127, dragStartValue_ + dy / 6), root_, scale_));
            break;
        case Lane::Prob: case Lane::Gate: case Lane::Oct: setLaneValue(dragIdx_, dragStartValue_ + dy); break; // 1 pixel = 1 %
        case Lane::Ratchet: setLaneValue(dragIdx_, dragStartValue_ + dy / 12); break;                          // 12 pixels per repeat
        case Lane::Cond:    setLaneValue(dragIdx_, dragStartValue_ + dy / 6); break;                           // 6 pixels per condition
        case Lane::Accent:  break;
    }
    refresh();
}

void StepGrid::mouseUp(const juce::MouseEvent& e)
{
    if (!dragged_ && dragIdx_ >= 0)
    {
        if (lane_ == Lane::Pitch) { seq_.toggleRest(dragIdx_); refresh(); }
        else if (lane_ == Lane::Accent) { seq_.toggleAccent(dragIdx_); refresh(); } // in the other lanes a plain click does nothing
    }
    dragIdx_ = -1;
    if (view_ != View::Grid) { setHover(cellAt(e.getPosition())); repaint(); }
}

void StepGrid::mouseDoubleClick(const juce::MouseEvent& e)
{
    const int i = cellAt(e.getPosition());
    if (i < 0 || i >= len_) return;
    switch (lane_)
    {
        case Lane::Prob:    seq_.setProb(i, 100); break;
        case Lane::Ratchet: seq_.setRatchet(i, 1); break;
        case Lane::Gate:    seq_.setStepGate(i, 0); break;      // back to following the GATE knob
        case Lane::Oct:     seq_.setOctChance(i, 0); break;
        case Lane::Cond:    seq_.setCondition(i, 1, 1); break;  // ALL
        case Lane::Pitch: case Lane::Accent: return;
    }
    refresh();
}

void StepGrid::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const int i = cellAt(e.getPosition());
    if (i < 0 || i >= len_ || steps_[i].rest || w.deltaY == 0.0f) return;
    const int up = w.deltaY > 0 ? 1 : -1;
    switch (lane_)
    {
        case Lane::Pitch:   seq_.setNote(i, StepSequencer::scaleStep(steps_[i].note, up, root_, scale_)); break; // one scale step per notch
        case Lane::Prob:    setLaneValue(i, laneValue(steps_[i]) + 5 * up); break;
        case Lane::Gate:    setLaneValue(i, laneValue(steps_[i]) + 5 * up); break;
        case Lane::Oct:     setLaneValue(i, laneValue(steps_[i]) + 5 * up); break;
        case Lane::Ratchet: setLaneValue(i, laneValue(steps_[i]) + up); break;
        case Lane::Cond:    setLaneValue(i, laneValue(steps_[i]) + up); break;
        case Lane::Accent:  return;
    }
    refresh();
}

// ---------------------------------------------------------------------------------------------
WT8Editor::Knob& WT8Editor::addKnob(const juce::String& id, const juce::String& label, Kind kind, bool bipolar)
{
    auto k = std::make_unique<Knob>();
    auto& s = k->slider;

    s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    s.setRotaryParameters(juce::MathConstants<float>::pi * 1.2f, juce::MathConstants<float>::pi * 2.8f, true);
    s.setTextBoxStyle(juce::Slider::TextBoxAbove, false, 74, 18); // v0.25: name, value, dial (the value used to sit under the dial, nearer the next knob's name than its own)
    s.setMouseDragSensitivity(kind == Kind::Pitch ? 800 : 250); // Pitch spans a lot of range: slower drag
    s.setScrollWheelEnabled(true);
    s.getProperties().set("bipolar", bipolar);
    s.setLookAndFeel(&laf_);
    s.setComponentID(id); // the parameter this knob drives (tests/panel_check.cpp finds it by this)

    // Attach first: the attachment installs its own text functions, which we then replace.
    if (proc_.apvts.getParameter(id) != nullptr) // (the MIDI effect build has no sound parameters: its hidden knobs stay unattached)
        k->attach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc_.apvts, id, s);

    switch (kind)
    {
        case Kind::Int:
            s.textFromValueFunction = [](double v) { return juce::String(juce::roundToInt(v)); };
            s.valueFromTextFunction = [](const juce::String& t) { return (double) t.getIntValue(); };
            break;
        case Kind::Octave:
            s.textFromValueFunction = [](double v) {
                const int n = juce::roundToInt(v);
                return n > 0 ? "+" + juce::String(n) : juce::String(n);
            };
            s.valueFromTextFunction = [](const juce::String& t) { return (double) t.getIntValue(); };
            break;
        case Kind::Pitch:
            s.textFromValueFunction = [](double v) {
                return juce::String(v >= 0.005 ? "+" : "") + juce::String(v, 2) + " st";
            };
            s.valueFromTextFunction = [](const juce::String& t) { return (double) t.getFloatValue(); };
            break;
        case Kind::Percent:
            s.textFromValueFunction = [](double v) { return juce::String(juce::roundToInt(v * 100.0)) + "%"; }; // v0.25: shows its unit like SWING, dB, st
            s.valueFromTextFunction = [](const juce::String& t) { return (double) t.getFloatValue() / 100.0; };
            break;
        case Kind::Pan:
            s.textFromValueFunction = [](double v) {
                const int n = juce::roundToInt(std::abs(v - 0.5) * 200.0);
                return n == 0 ? juce::String("C") : juce::String(v < 0.5 ? "L" : "R") + juce::String(n);
            };
            s.valueFromTextFunction = [](const juce::String& t) {
                const auto u = t.trim().toUpperCase();
                const double n = u.substring(1).getDoubleValue() / 200.0;
                if (u.startsWithChar('L')) return 0.5 - n;
                if (u.startsWithChar('R')) return 0.5 + n;
                return 0.5;
            };
            break;
        case Kind::Decibels:
            s.textFromValueFunction = [](double v) {
                return juce::String(v >= 0.05 ? "+" : "") + juce::String(v, 1) + " dB";
            };
            s.valueFromTextFunction = [](const juce::String& t) { return (double) t.getFloatValue(); };
            break;
        case Kind::LoopLength: // 0 = the whole pattern
            s.textFromValueFunction = [](double v) { const int n = juce::roundToInt(v); return n == 0 ? juce::String("ALL") : juce::String(n); };
            s.valueFromTextFunction = [](const juce::String& t) { return t.trim().equalsIgnoreCase("all") ? 0.0 : (double) t.getIntValue(); };
            break;
        case Kind::Swing: // 50..75 %, shown without a trailing ".0"
            s.textFromValueFunction = [](double v) { return juce::String(v, 1).trimCharactersAtEnd("0").trimCharactersAtEnd(".") + "%"; };
            s.valueFromTextFunction = [](const juce::String& t) { return (double) t.retainCharacters("0123456789.").getFloatValue(); };
            break;
        case Kind::Seed: // 0 = different every time
            s.textFromValueFunction = [](double v) { const int n = juce::roundToInt(v); return n == 0 ? juce::String("RANDOM") : juce::String(n); };
            s.valueFromTextFunction = [](const juce::String& t) { return t.trim().startsWithIgnoreCase("r") ? 0.0 : (double) t.getIntValue(); };
            break;
    }

    s.updateText();

    if (auto* param = proc_.apvts.getParameter(id))
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(param))
            s.setDoubleClickReturnValue(true, ranged->convertFrom0to1(ranged->getDefaultValue()));


    auto& n = k->name;
    n.setText(label, juce::dontSendNotification);
    n.setJustificationType(juce::Justification::centred);
    n.setColour(juce::Label::textColourId, text());
    n.getProperties().set("fontHeight", 10.0f);
    n.getProperties().set("spacing", 0.5f);
    n.getProperties().set("bold", true); // v0.27
    n.setBorderSize(juce::BorderSize<int>(0));
    n.setLookAndFeel(&laf_);
    n.setInterceptsMouseClicks(false, false);

    addAndMakeVisible(s);
    addAndMakeVisible(n);

    knobs_.push_back(std::move(k));
    return *knobs_.back();
}

WT8Editor::WT8Editor(WT8AudioProcessor& p) : juce::AudioProcessorEditor(&p), proc_(p), grid_(p.sequencer())
{
    setLookAndFeel(&laf_);
    setOpaque(true);
    addAndMakeVisible(backdrop_); // first child: everything else is drawn over the fixed artwork
    auto& table   = addKnob("table",  "WAVETABLE", Kind::Int);
    tableKnob_ = &table; // (before the first resized(), which places the LOAD / RESET buttons under it)
    table.name.setMinimumHorizontalScale(1.0f); // a long file name is cut short, not squashed
    auto& frame   = addKnob("cycle",  "FRAME",     Kind::Int);
    auto& octave  = addKnob("octave", "OCTAVE",    Kind::Octave, true);
    auto& pitch   = addKnob("pitch",  "PITCH",     Kind::Pitch,  true);

    auto& attack  = addKnob("attack",  "ATTACK",  Kind::Percent);
    auto& release = addKnob("release", "RELEASE", Kind::Percent);

    auto& cutoff  = addKnob("cutoff",    "CUTOFF",    Kind::Percent);
    auto& reso    = addKnob("resonance", "RESONANCE", Kind::Percent);

    auto& plfoD   = addKnob("pitchlfodepth",  "PITCH DEPTH",  Kind::Percent);
    auto& plfoR   = addKnob("pitchlforate",   "PITCH RATE",   Kind::Percent);
    auto& flfoD   = addKnob("filterlfodepth", "FILTER DEPTH", Kind::Percent);
    auto& flfoR   = addKnob("filterlforate",  "FILTER RATE",  Kind::Percent);

    auto& fkey    = addKnob("filterkey", "KEY", Kind::Percent); // v0.19
    auto& fvel    = addKnob("filtervel", "VEL", Kind::Percent);
    auto& fenv    = addKnob("filterenv", "FILT ENV", Kind::Percent, true); // v0.20
    auto& fdec    = addKnob("filterdecay", "FILT DECAY", Kind::Percent);

    auto& fx      = addKnob("fx",     "DELAY / REVERB", Kind::Percent);
    auto& fxTime  = addKnob("fxtime", "TIME",           Kind::Percent);
    auto& comp    = addKnob("comp",   "COMP / SAT",     Kind::Percent);

    auto& gain    = addKnob("gain",   "GAIN",  Kind::Percent);
    auto& pan     = addKnob("pan",    "PAN",   Kind::Pan, true);
    auto& boost   = addKnob("output", "BOOST", Kind::Decibels, true);

    filterKnobs_[0] = &cutoff; filterKnobs_[1] = &reso;
    lfoKnobs_[0] = &plfoD; lfoKnobs_[1] = &plfoR; lfoKnobs_[2] = &flfoD; lfoKnobs_[3] = &flfoR;
    row1_.push_back({"OSCILLATOR", {&table, &frame, &octave, &pitch}, {}, 2});
    row1_.push_back({"ENVELOPE",   {&attack, &release, &fenv, &fdec}, {}, 0, true}); // v0.20: the filter envelope's two knobs sit with the amp envelope
    row1_.push_back({"FILTER",     {&cutoff, &reso}, {}});
    row2_.push_back({"LFO",        {&plfoD, &plfoR, &flfoD, &flfoR}, {}});
    row2_.push_back({"FILTER MOD", {&fkey, &fvel}, {}, 0, true});
    row2_.push_back({"EFFECTS",    {&fx, &fxTime, &comp}, {}, 0, true});
    row2_.push_back({"OUTPUT",     {&gain, &pan, &boost}, {}, 0, true});

    // ---- sequencer strip ----
    seqKnobs_ = {&addKnob("seq_gate",  "GATE",   Kind::Percent),    &addKnob("seq_prob",   "PROB",   Kind::Percent),
                 &addKnob("seq_loop",  "LOOP",   Kind::LoopLength), &addKnob("seq_seed",   "SEED",   Kind::Seed),
                 &addKnob("seq_swing", "SWING",  Kind::Swing),      &addKnob("seq_accent", "ACCENT", Kind::Percent)};

    // v0.29: Chance mix controls (in the pop-over; the knobs are moved into it below, once the editor's other children exist)
    chanceKnobs_ = {&addKnob("seq_cw_fwd",   "FWD",      Kind::Int), &addKnob("seq_cw_back",  "BACK",     Kind::Int),
                    &addKnob("seq_cw_pend",  "PEND",     Kind::Int), &addKnob("seq_cw_ping",  "PING-PONG", Kind::Int),
                    &addKnob("seq_cw_rand",  "RANDOM",   Kind::Int), &addKnob("seq_cw_drunk", "DRUNK",    Kind::Int),
                    &addKnob("seq_run_min",  "SHORTEST", Kind::Int), &addKnob("seq_run_max",  "LONGEST",  Kind::Int)};

    for (auto* b : {&recBtn_, &restBtn_, &delBtn_, &clearBtn_, &playBtn_, &muteBtn_}) addAndMakeVisible(*b);
    recBtn_.setClickingTogglesState(true);
    recBtn_.onClick = [this] { proc_.setSeqRecording(recBtn_.getToggleState()); };
    restBtn_.onClick = [this] { proc_.sequencer().addRest(); grid_.refresh(); };
    delBtn_.onClick = [this] { proc_.sequencer().deleteLast(); grid_.refresh(); };
    clearBtn_.onClick = [this] { proc_.sequencer().clear(); grid_.refresh(); };
    // v0.14: fill the pattern with random notes and rests (asks first when the pattern already holds something)
    addAndMakeVisible(randomBtn_);
    randomBtn_.onClick = [this] {
        auto doIt = [this] { proc_.randomizePattern(); grid_.refresh(); refreshSlotButtons(); };
        if (proc_.sequencer().length() == 0) { doIt(); return; }
        juce::Component::SafePointer<WT8Editor> self(this);
        juce::AlertWindow::showAsync(juce::MessageBoxOptions::makeOptionsOkCancel(
                                         juce::MessageBoxIconType::NoIcon, "REPLACE PATTERN?",
                                         "Pattern " + juce::String(proc_.getPatternSlot() + 1) + " will be replaced with random notes and rests.",
                                         "REPLACE", "CANCEL", this),
                                     juce::ModalCallbackFunction::create([self, doIt](int r) { if (self != nullptr && r == 1) doIt(); }));
    };
    playBtn_.setClickingTogglesState(true);
    muteBtn_.setClickingTogglesState(true);
    playBtn_.setComponentID("seq_play");
    muteBtn_.setComponentID("seq_mute");
    playAtt_ = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc_.apvts, "seq_play", playBtn_);
    muteAtt_ = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc_.apvts, "seq_mute", muteBtn_);

    auto fillCombo = [this](juce::ComboBox& box, const char* id) {
        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*>(proc_.apvts.getParameter(id)))
            box.addItemList(choice->choices, 1);
        box.setComponentID(id);
        addAndMakeVisible(box);
    };
    fillCombo(syncBox_, "seq_sync");
    fillCombo(divBox_, "seq_div");
    fillCombo(dirBox_, "seq_dir");
    fillCombo(scaleBox_, "seq_scale");
    fillCombo(rootBox_, "seq_root");
    fillCombo(octBox_, "seq_octmode");
    fillCombo(filterTypeBox_, "filtertype");
    if (proc_.apvts.getParameter("filtertype") != nullptr)
        filterTypeAtt_ = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc_.apvts, "filtertype", filterTypeBox_);
    fillCombo(pitchShapeBox_, "pitchlfoshape");
    fillCombo(filterShapeBox_, "filterlfoshape");
    if (proc_.apvts.getParameter("pitchlfoshape") != nullptr)
        pitchShapeAtt_ = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc_.apvts, "pitchlfoshape", pitchShapeBox_);
    if (proc_.apvts.getParameter("filterlfoshape") != nullptr)
        filterShapeAtt_ = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc_.apvts, "filterlfoshape", filterShapeBox_);
    fillCombo(pitchSyncBox_, "pitchlfosync");
    fillCombo(filterSyncBox_, "filterlfosync");
    if (proc_.apvts.getParameter("pitchlfosync") != nullptr)
        pitchSyncAtt_ = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc_.apvts, "pitchlfosync", pitchSyncBox_);
    if (proc_.apvts.getParameter("filterlfosync") != nullptr)
        filterSyncAtt_ = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc_.apvts, "filterlfosync", filterSyncBox_);
    octAtt_ = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc_.apvts, "seq_octmode", octBox_);
    scaleAtt_ = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc_.apvts, "seq_scale", scaleBox_);
    rootAtt_ = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc_.apvts, "seq_root", rootBox_);
    syncAtt_ = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc_.apvts, "seq_sync", syncBox_);
    divAtt_ = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc_.apvts, "seq_div", divBox_);
    dirAtt_ = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc_.apvts, "seq_dir", dirBox_);

    // switches carry a lamp; the LANE and view choices are joined into one pill each
    for (juce::Button* b : std::initializer_list<juce::Button*>{&recBtn_, &playBtn_, &muteBtn_, &loopEndBtn_, &pendBtn_, &chanceBtn_, &xposeBtn_, &chainBtn_})
        b->getProperties().set("lamp", true);
    recBtn_.getProperties().set("red", true);
    for (juce::Button* b : std::initializer_list<juce::Button*>{&pitchLaneBtn_, &gridViewBtn_}) b->getProperties().set("seg", 1);
    for (juce::Button* b : std::initializer_list<juce::Button*>{&probLaneBtn_, &ratchLaneBtn_, &gateLaneBtn_, &accentLaneBtn_, &octLaneBtn_, &ringViewBtn_})
        b->getProperties().set("seg", 2);
    for (juce::Button* b : std::initializer_list<juce::Button*>{&condLaneBtn_, &twoRingsViewBtn_}) b->getProperties().set("seg", 3);

    // lane switch (which per-step value the grid shows and edits) - editor state only, not saved
    auto addLane = [this](juce::TextButton& btn, StepGrid::Lane lane) {
        btn.setClickingTogglesState(true);
        btn.setRadioGroupId(1001);
        addAndMakeVisible(btn);
        btn.onClick = [this, &btn, lane] { if (btn.getToggleState()) grid_.setLane(lane); };
    };
    addLane(pitchLaneBtn_, StepGrid::Lane::Pitch);   addLane(probLaneBtn_, StepGrid::Lane::Prob);
    addLane(ratchLaneBtn_, StepGrid::Lane::Ratchet); addLane(gateLaneBtn_, StepGrid::Lane::Gate);
    addLane(accentLaneBtn_, StepGrid::Lane::Accent); addLane(octLaneBtn_, StepGrid::Lane::Oct);
    addLane(condLaneBtn_, StepGrid::Lane::Cond);
    pitchLaneBtn_.setToggleState(true, juce::dontSendNotification);

    // v0.7 view switch: the same steps as the 2 x 16 grid or as one ring (editor state only, like the lane; a reopened editor starts in GRID)
    for (auto* b : {&gridViewBtn_, &ringViewBtn_, &twoRingsViewBtn_})
    {
        b->setClickingTogglesState(true);
        b->setRadioGroupId(1002);
        addAndMakeVisible(*b);
    }
    // v0.18: the view is kept in the processor (saved with the project); a click tells it, the editor opens in the saved view
    gridViewBtn_.onClick = [this] { if (gridViewBtn_.getToggleState()) { grid_.setView(StepGrid::View::Grid); proc_.setUiView(0); } };
    ringViewBtn_.onClick = [this] { if (ringViewBtn_.getToggleState()) { grid_.setView(StepGrid::View::Ring); proc_.setUiView(1); } };
    twoRingsViewBtn_.onClick = [this] { if (twoRingsViewBtn_.getToggleState()) { grid_.setView(StepGrid::View::TwoRings); proc_.setUiView(2); } };
    shownView_ = -1;
    syncViewFromProcessor();

    pendBtn_.setClickingTogglesState(true);
    pendBtn_.setComponentID("seq_pendrep");
    addAndMakeVisible(pendBtn_);
    addAndMakeVisible(chanceBtn_); // v0.29
    chanceBtn_.setClickingTogglesState(true);
    chanceBtn_.onClick = [this] { showChancePanel(chanceBtn_.getToggleState()); };
    chanceDoneBtn_.onClick = [this] { showChancePanel(false); };
    pendAtt_ = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc_.apvts, "seq_pendrep", pendBtn_);

    // MIDI XPOSE: while on, the last key played sets the pattern transpose (C3 = none); RESET puts it back to 0
    addAndMakeVisible(xposeBtn_);
    xposeBtn_.setClickingTogglesState(true);
    xposeBtn_.setComponentID("seq_xpose");
    xposeAtt_ = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(proc_.apvts, "seq_xpose", xposeBtn_);
    addAndMakeVisible(xposeResetBtn_);
    xposeResetBtn_.onClick = [this] { proc_.setSeqTranspose(0); };
    addAndMakeVisible(xposeReadout_);
    xposeReadout_.setJustificationType(juce::Justification::centred);
    xposeReadout_.getProperties().set("fontHeight", 12.0f);
    xposeReadout_.setBorderSize(juce::BorderSize<int>(0));
    xposeReadout_.setInterceptsMouseClicks(false, false);

    for (auto* l : {&syncLabel_, &divLabel_, &laneLabel_, &dirLabel_, &scaleLabel_, &rootLabel_, &octLabel_, &rowEditLabel_, &rowPlayLabel_})
    {
        l->setJustificationType(juce::Justification::centredRight);
        l->setColour(juce::Label::textColourId, muted());
        l->setBorderSize(juce::BorderSize<int>(0));
        l->setInterceptsMouseClicks(false, false);
        addAndMakeVisible(*l);
    }
    syncLabel_.setText("SYNC", juce::dontSendNotification);
    divLabel_.setText("STEP", juce::dontSendNotification);
    laneLabel_.setText("LANE", juce::dontSendNotification); // v0.15: was "EDIT"; EDIT is now the caption of the REC / REST / DEL / CLEAR / RANDOM row
    rowEditLabel_.setText("EDIT", juce::dontSendNotification);
    rowPlayLabel_.setText("PLAY", juce::dontSendNotification);
    dirLabel_.setText("DIRECTION", juce::dontSendNotification);
    scaleLabel_.setText("SCALE", juce::dontSendNotification);
    rootLabel_.setText("ROOT", juce::dontSendNotification);
    octLabel_.setText("OCT JUMP", juce::dontSendNotification);

    // v0.9 pattern slots (row E): 16 patterns kept inside the project. A click on a slot button plays that slot from now on;
    // COPY, then a click on another slot, copies the current pattern into it (and asks first if that slot already holds one).
    addAndMakeVisible(patLabel_);
    patLabel_.setText("PATTERN", juce::dontSendNotification);
    patLabel_.setJustificationType(juce::Justification::centredRight);
    patLabel_.setBorderSize(juce::BorderSize<int>(0));
    patLabel_.setInterceptsMouseClicks(false, false);
    for (int i = 0; i < WT8AudioProcessor::kPatternSlots; ++i)
    {
        slotBtn_[i].setButtonText(juce::String(i + 1));
        slotBtn_[i].onClick = [this, i] { onSlotClicked(i); };
        addAndMakeVisible(slotBtn_[i]);
    }
    addAndMakeVisible(copyBtn_);
    copyBtn_.onClick = [this] { setCopyMode(copyBtn_.getToggleState()); };
    copyBtn_.setClickingTogglesState(true);

    // v0.13: RETRIG goes back to step 1 (the step that is sounding plays out first); AT LOOP END makes the slot buttons wait for the end of the loop
    addAndMakeVisible(retrigBtn_);
    retrigBtn_.onClick = [this] { proc_.requestStep1(); };
    addAndMakeVisible(loopEndBtn_);
    loopEndBtn_.setClickingTogglesState(true);
    loopEndBtn_.setToggleState(proc_.getSlotAtLoopEnd(), juce::dontSendNotification);
    loopEndBtn_.onClick = [this] { proc_.setSlotAtLoopEnd(loopEndBtn_.getToggleState()); refreshSlotButtons(); };

    // v0.16 slot chaining: CHAIN on / off, the pass count of the playing slot, and the order the chain follows (display only)
    for (auto* l : {&rowChainLabel_, &repeatLabel_, &chainOrderLabel_})
    {
        l->setColour(juce::Label::textColourId, muted());
        l->setBorderSize(juce::BorderSize<int>(0));
        l->setInterceptsMouseClicks(false, false);
        addAndMakeVisible(*l);
    }
    // row captions in gold, the small captions beside a list in the muted colour
    for (auto* l : {&rowEditLabel_, &rowPlayLabel_, &dirLabel_, &scaleLabel_, &laneLabel_, &patLabel_, &rowChainLabel_})
    {
        l->setColour(juce::Label::textColourId, goldText());
        l->getProperties().set("spacing", 1.4f);
    }
    for (auto* l : {&syncLabel_, &divLabel_, &rootLabel_, &octLabel_, &repeatLabel_}) l->getProperties().set("spacing", 1.0f);
    chainOrderLabel_.getProperties().set("spacing", 0.3f);
    rowChainLabel_.setJustificationType(juce::Justification::centredRight);
    repeatLabel_.setJustificationType(juce::Justification::centredRight);
    chainOrderLabel_.setJustificationType(juce::Justification::centredLeft);
    rowChainLabel_.setText("CHAIN", juce::dontSendNotification);
    addAndMakeVisible(chainBtn_);
    chainBtn_.setClickingTogglesState(true);
    chainBtn_.onClick = [this] { proc_.setChain(chainBtn_.getToggleState()); refreshChainControls(); };
    for (int n = 1; n <= StepSequencer::kMaxRepeats; ++n) repeatBox_.addItem(juce::String(n) + "x", n);
    addAndMakeVisible(repeatBox_);
    repeatBox_.onChange = [this] { proc_.setSlotRepeats(proc_.getPatternSlot(), repeatBox_.getSelectedId()); refreshChainControls(); };
    refreshChainControls();
    refreshSlotButtons();

    // presets (header): the sound settings - INIT, the starter presets built into the plugin, and the files in the preset folder,
    // so every project can use them
    for (auto* b : {&presetPrevBtn_, &presetNextBtn_, &presetSaveBtn_, &presetFolderBtn_}) addAndMakeVisible(*b);
    addAndMakeVisible(presetBox_);
    presetBox_.setTextWhenNothingSelected("PRESET");
    presetBox_.onOpen = [this] { presetBox_.setSelectedId(0, juce::dontSendNotification); boxSetId_ = 0; }; // see PresetCombo
    presetBox_.onChange = [this] {
        const int id = presetBox_.getSelectedId();
        boxSetId_ = id; // the pick is being handled now: refreshPresetBox() may update the box again
        bool ok = true;
        juce::String name;
        if (id == kInitId) proc_.loadInitPreset();
        else if (id >= kStarterId0 && id < kStarterId0 + WT8AudioProcessor::numStarterPresets()) ok = proc_.loadStarterPreset(id - kStarterId0);
        else if (id >= kUserId0 && id - kUserId0 < presetNames_.size()) { name = presetNames_[id - kUserId0]; ok = proc_.loadPreset(name); }
        else return;
        if (!ok)
        {
            // nothing changed (the previous preset and the sound are still as they were): say so; the box shows the previous one again below
            juce::AlertWindow::showAsync(juce::MessageBoxOptions::makeOptionsOk(juce::MessageBoxIconType::NoIcon, "PRESET",
                                         "Could not load the preset \"" + name + "\". The file may have been moved or edited.", "OK", this), nullptr);
        }
        refreshPresetBox();
    };
    presetPrevBtn_.onClick = [this] { stepPreset(-1); };
    presetNextBtn_.onClick = [this] { stepPreset(+1); };
    presetSaveBtn_.onClick = [this] { promptSavePreset(); };
    presetFolderBtn_.onClick = [this] { auto f = proc_.getPresetFolder(); f.createDirectory(); f.revealToUser(); };
    refreshPresetList();

    addAndMakeVisible(grid_);

    // ZOOM (top right) and the drag corner. The size is this computer's choice, or the first time one that fits the screen.
    zoomBox_.setName("Zoom");
    for (int z : WindowSize::kZooms) zoomBox_.addItem("ZOOM " + juce::String(z) + "%", z);
    zoomBox_.onChange = [this]
    {
        const int z = zoomBox_.getSelectedId();
        if (z <= 0) return;
        applyZoom(z / 100.0);
        WindowSize::save(proc_.getWindowFile(), z / 100.0);
    };
    addAndMakeVisible(zoomBox_);
    corner_.width = [this] { return getWidth(); };
    corner_.dragged = [this] { WindowSize::save(proc_.getWindowFile(), getWidth() / (double) kWindowW); };
    corner_.setSizeLimits(juce::roundToInt(WindowSize::kMin * kWindowW), juce::roundToInt(WindowSize::kMin * kWindowH),
                          juce::roundToInt(WindowSize::kMax * kWindowW), juce::roundToInt(WindowSize::kMax * kWindowH));
    corner_.setFixedAspectRatio((double) kWindowW / kWindowH);
    setConstrainer(&corner_);
    setResizable(true, true);
    const double remembered = WindowSize::load(proc_.getWindowFile());
    applyZoom(remembered > 0.0 ? remembered : WindowSize::fit(proc_.getScreenArea(), kWindowW, kWindowH));
    grid_.refresh();
    timerCallback(); // fill in the transpose readout and scale state straight away
    // v0.10: LOAD / RESET under the WAVETABLE knob
    for (auto* b : {&loadTableBtn_, &resetTableBtn_}) addAndMakeVisible(*b);
    addAndMakeVisible(tableView_);
    loadTableBtn_.onClick = [this] { loadTableFromFile(); };
    resetTableBtn_.onClick = [this] {
        proc_.resetUserTable(juce::jlimit(0, WT8AudioProcessor::kTableSlots - 1, juce::roundToInt(proc_.apvts.getRawParameterValue("table")->load()) - 1));
        refreshTableControls();
    };
    refreshTableControls();
#if WT8_MIDI_FX
    // MIDI effect build: only the sequencer is shown (the sound controls stay as parameters, but have no place here)
    for (auto* grp : {&row1_, &row2_})
        for (auto& g : *grp)
            for (auto* k : g.knobs) { k->slider.setVisible(false); k->name.setVisible(false); }
    for (juce::Component* c : std::initializer_list<juce::Component*>{&tableView_, &loadTableBtn_, &resetTableBtn_, &filterTypeBox_, &pitchShapeBox_, &filterShapeBox_, &pitchSyncBox_, &filterSyncBox_,
                                                                       &presetBox_, &presetPrevBtn_, &presetNextBtn_, &presetSaveBtn_, &presetFolderBtn_})
        c->setVisible(false);
#endif
    // v0.29: the pop-over is the last child, so it floats above the rows and the rings; it starts closed
    addChildComponent(chancePanel_);
    for (auto* k : chanceKnobs_) { chancePanel_.addAndMakeVisible(k->slider); chancePanel_.addAndMakeVisible(k->name); }
    chancePanel_.addAndMakeVisible(chanceDoneBtn_);
    chancePanel_.setVisible(false);
    startTimerHz(15);
}

void WT8Editor::showChancePanel(bool show)
{
    if (show) { layoutChancePanel(); chancePanel_.toFront(false); }
    chancePanel_.setVisible(show);
    if (chanceBtn_.getToggleState() != show) chanceBtn_.setToggleState(show, juce::dontSendNotification);
}

void WT8Editor::syncViewFromProcessor()
{
    const int v = proc_.getUiView();
    if (v == shownView_) return;
    shownView_ = v;
    (v == 0 ? gridViewBtn_ : v == 1 ? ringViewBtn_ : twoRingsViewBtn_).setToggleState(true, juce::dontSendNotification);
    grid_.setView(v == 0 ? StepGrid::View::Grid : v == 1 ? StepGrid::View::Ring : StepGrid::View::TwoRings);
}

void WT8Editor::timerCallback()
{
    syncViewFromProcessor(); // a project was opened while the editor is showing
    grid_.refresh();
    refreshTableControls();
    recBtn_.setToggleState(proc_.isSeqRecording(), juce::dontSendNotification);
    playBtn_.setEnabled(syncBox_.getSelectedItemIndex() == 0); // in "Logic" sync, Logic's transport is the play button
    retrigBtn_.setEnabled(syncBox_.getSelectedItemIndex() == 0); // v0.13: like PLAY, a Free-sync control (in Logic sync the bar decides where step 1 is)
    if (loopEndBtn_.getToggleState() != proc_.getSlotAtLoopEnd()) loopEndBtn_.setToggleState(proc_.getSlotAtLoopEnd(), juce::dontSendNotification); // a project was opened
    pendBtn_.setEnabled(dirBox_.getSelectedItemIndex() == 2);  // end-repeat only applies to the pendulum
    {   // v0.29: the Chance mix controls only apply to Direction "Chance mix"; leaving that direction closes the pop-over
        const bool chance = dirBox_.getSelectedItemIndex() == 10; // Chance mix (item 6 before v0.30)
        chanceBtn_.setEnabled(chance);
        if (!chance && chancePanel_.isVisible()) showChancePanel(false);
    }
    // v0.24: while an LFO is tempo-synced its RATE knob has no effect (the knob keeps its value for when it is set back to Free), so show it dimmed
    if (lfoKnobs_[1] != nullptr && lfoKnobs_[3] != nullptr)
    {
        auto* ps = proc_.apvts.getRawParameterValue("pitchlfosync");
        auto* fs = proc_.apvts.getRawParameterValue("filterlfosync");
        if (ps != nullptr) lfoKnobs_[1]->slider.setAlpha(ps->load() > 0.5f ? 0.4f : 1.0f);
        if (fs != nullptr) lfoKnobs_[3]->slider.setAlpha(fs->load() > 0.5f ? 0.4f : 1.0f);
    }

    refreshSlotButtons();
    refreshChainControls();
    refreshPresetBox(); // the "modified" marker follows the knobs (and the host's automation)
    grid_.setGlobalGate(*proc_.apvts.getRawParameterValue("seq_gate")); // the GATE lane shows this for steps without their own gate
    grid_.setLoopLength(juce::roundToInt(proc_.apvts.getRawParameterValue("seq_loop")->load())); // the ring view dims the steps beyond the loop

    // scale (item 0 of the box = Off) for the grid's pitch editing
    grid_.setScale(scaleBox_.getSelectedItemIndex() - 1, rootBox_.getSelectedItemIndex());

    // transpose readout: lit while MIDI XPOSE is on, dim (the pattern plays as recorded) while it is off
    const int xp = proc_.getSeqTranspose();
    const bool xposeOn = xposeBtn_.getToggleState();
    xposeReadout_.setText((xp > 0 ? "+" : "") + juce::String(xp) + " st", juce::dontSendNotification);
    xposeReadout_.setColour(juce::Label::textColourId, xposeOn ? text() : muted());
}

// ---- v0.10 user wavetables -------------------------------------------------------------------------------------------
void WT8Editor::refreshTableControls()
{
    if (proc_.apvts.getRawParameterValue("table") == nullptr) return; // the MIDI effect build has no wavetable
    const int slot = juce::jlimit(0, WT8AudioProcessor::kTableSlots - 1, juce::roundToInt(proc_.apvts.getRawParameterValue("table")->load()) - 1);
    const bool user = proc_.slotHasUserTable(slot);
    const juce::String label = user ? "USER: " + proc_.userTableName(slot) : juce::String("WAVETABLE");
    if (label != shownTableLabel_ && tableKnob_ != nullptr)
    {
        shownTableLabel_ = label;
        tableKnob_->name.setText(label, juce::dontSendNotification);
        tableKnob_->name.setColour(juce::Label::textColourId, user ? goldText() : text());
    }
    resetTableBtn_.setEnabled(user);

    // v0.12: the picture follows the slot, the table's data and the FRAME knob (also when the host automates them)
    const int rev = proc_.tableRevision();
    if (slot != shownTableSlot_ || rev != shownTableRevision_)
    {
        std::vector<float> t;
        if (proc_.getTableData(slot, t)) tableView_.setTable(t);
        shownTableSlot_ = slot;
        shownTableRevision_ = rev;
    }
    const int frame = juce::roundToInt(proc_.apvts.getRawParameterValue("cycle")->load());
    if (frame != shownTableFrame_) { shownTableFrame_ = frame; tableView_.setFrame(frame); }
}

void TableView::paint(juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    const float s = juce::jmax(0.5f, r.getWidth() / 150.0f);
    g.setColour(panel());
    g.fillRoundedRectangle(r, 5.0f * s);
    g.setColour(gold().withAlpha(0.6f));
    g.drawRoundedRectangle(r.reduced(0.5f), 5.0f * s, 0.8f);
    constexpr int kFr = wtimport::kFrames, kLen = wtimport::kFrameSize;
    if (table_.size() < (size_t) wtimport::kTableFloats) return;
    const int cur = juce::jlimit(0, kFr - 1, frame_);

    auto inner = r.reduced(6.0f * s, 5.0f * s);
    auto top = inner.removeFromTop(inner.getHeight() * 0.56f);
    inner.removeFromTop(4.0f * s);
    const auto stack = inner;

    auto wavePath = [&](int frame, juce::Rectangle<float> box, float amp, int points) {
        juce::Path p;
        const float* d = &table_[(size_t) frame * kLen];
        for (int i = 0; i <= points; ++i)
        {
            const float v = juce::jlimit(-1.0f, 1.0f, d[(i * kLen / points) % kLen] / 0.95f);
            const float x = box.getX() + box.getWidth() * (float) i / (float) points;
            const float y = box.getCentreY() - v * amp;
            if (i == 0) p.startNewSubPath(x, y); else p.lineTo(x, y);
        }
        return p;
    };

    // the frame at the FRAME knob
    g.setColour(gold().withAlpha(0.35f));
    g.drawHorizontalLine((int) top.getCentreY(), top.getX(), top.getRight());
    g.setColour(lamp());
    g.strokePath(wavePath(cur, top, top.getHeight() * 0.46f, 512), juce::PathStrokeType(1.4f * s, juce::PathStrokeType::curved));
    g.setColour(muted());
    g.setFont(font(8.5f * s, 0.8f * s));
    g.drawText("FRAME " + juce::String(cur) + " / 32", top.toNearestInt().removeFromTop(int(12 * s)), juce::Justification::topLeft);

    // all 33 frames: frame 0 in front (bottom), frame 32 at the back (top), the current one lit
    const float amp = stack.getHeight() * 0.16f;
    const float step = (stack.getHeight() - 2.0f * amp) / (float) (kFr - 1);
    auto box = [&](int f) { return juce::Rectangle<float>(stack.getX(), stack.getBottom() - amp - (float) f * step - amp, stack.getWidth(), 2.0f * amp); };
    // back to front; each frame is filled with the background below its line, so the frames in front hide the ones behind
    for (int f = kFr - 1; f >= 0; --f)
    {
        auto p = wavePath(f, box(f), amp, 128);
        juce::Path filled(p);
        filled.lineTo(stack.getRight(), stack.getBottom());
        filled.lineTo(stack.getX(), stack.getBottom());
        filled.closeSubPath();
        g.setColour(panel());
        g.fillPath(filled);
        g.setColour(f == cur ? lamp() : text().withAlpha(0.32f));
        g.strokePath(p, juce::PathStrokeType((f == cur ? 1.4f : 0.8f) * s));
    }
    // the current frame once more, on top, so the frames in front never hide it
    g.setColour(lamp());
    g.strokePath(wavePath(cur, box(cur), amp, 128), juce::PathStrokeType(1.4f * s));
}

void WT8Editor::loadTableFromFile()
{
    const int slot = juce::jlimit(0, WT8AudioProcessor::kTableSlots - 1, juce::roundToInt(proc_.apvts.getRawParameterValue("table")->load()) - 1);
    tableChooser_ = std::make_unique<juce::FileChooser>("Load a wavetable (WAV file) into table " + juce::String(slot + 1),
                                                        juce::File(), "*.wav");
    juce::Component::SafePointer<WT8Editor> safe(this);
    tableChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                               [safe, slot](const juce::FileChooser& fc) {
        if (safe == nullptr) return;
        const juce::File f = fc.getResult();
        if (!f.existsAsFile()) return; // cancelled
        // v0.11: ask for the frame size before loading. Auto (the default) behaves exactly as in v0.10.
        auto* ask = new juce::AlertWindow("Load \"" + f.getFileNameWithoutExtension() + "\" into table " + juce::String(slot + 1),
                                          "FRAME SIZE: how many samples one frame of the file has. Leave it on Auto unless the table sounds like chopped-up audio "
                                          "(common sizes: 2048 for Serum / Vital, 256 or 512 for others).",
                                          juce::MessageBoxIconType::QuestionIcon);
        ask->addComboBox("frame", {"Auto", "256", "512", "1024", "2048", "4096", "8192"}, "Frame size (samples)");
        ask->getComboBoxComponent("frame")->setSelectedItemIndex(0);
        ask->addButton("LOAD", 1, juce::KeyPress(juce::KeyPress::returnKey));
        ask->addButton("CANCEL", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        juce::Component::SafePointer<juce::AlertWindow> askSafe(ask);
        ask->enterModalState(true, juce::ModalCallbackFunction::create([safe, askSafe, slot, f](int result) {
            if (result != 1 || safe == nullptr || askSafe == nullptr) return;
            const int idx = askSafe->getComboBoxComponent("frame")->getSelectedItemIndex();
            static const int sizes[] = {0, 256, 512, 1024, 2048, 4096, 8192};
            const int frameSize = sizes[juce::jlimit(0, 6, idx)];
            juce::String msg;
            const bool ok = safe->proc_.loadUserTable(slot, f, msg, frameSize);
            safe->refreshTableControls();
            juce::AlertWindow::showMessageBoxAsync(ok ? juce::MessageBoxIconType::InfoIcon : juce::MessageBoxIconType::WarningIcon,
                                                   ok ? "Wavetable loaded" : "Could not load the wavetable",
                                                   ok ? "Table " + juce::String(slot + 1) + " now holds \"" + f.getFileNameWithoutExtension() + "\": " + msg + "."
                                                      : msg);
        }), true);
    });
}

// ---- v0.9 pattern slots --------------------------------------------------------------------------------------------
// Blue = the slot that is playing, cream dot = it holds a pattern, dashed blue outline = waiting for the end of the loop.
void SlotButton::paintButton(juce::Graphics& g, bool over, bool down)
{
    const auto r = getLocalBounds().toFloat().reduced(0.7f);
    const float s = (float) getHeight() / 28.0f, corner = 7.0f * s;
    const bool on = getToggleState();
    if (on) { g.setColour(lampFill()); g.fillRoundedRectangle(r, corner); }
    else if (over || down) { g.setColour(gold().withAlpha(down ? 0.22f : 0.10f)); g.fillRoundedRectangle(r, corner); }
    g.setColour(on ? lamp() : gold());
    g.drawRoundedRectangle(r, corner, (on ? 1.3f : 0.8f) * juce::jmax(1.0f, s));
    if (queued) // v0.13: waiting for the end of the loop
    {
        juce::Path p, dashed;
        p.addRoundedRectangle(r.reduced(0.8f), corner);
        const float dashes[] = {3.5f * s, 2.5f * s};
        juce::PathStrokeType(1.8f * juce::jmax(1.0f, s)).createDashedStroke(dashed, p, dashes, 2);
        g.setColour(lamp());
        g.fillPath(dashed);
    }
    g.setColour(PdStyle::text()); // (Button has its own "text")
    g.setFont(font(10.5f * s));
    g.drawText(getButtonText(), getLocalBounds().translated(0, juce::roundToInt(-2.0f * s)), juce::Justification::centred);
    if (filled) // a small dot under the number: this slot holds a pattern
    {
        const float d = 2.1f * s;
        g.setColour(PdStyle::text()); // (Button has its own "text")
        g.fillEllipse((float) getWidth() * 0.5f - d, (float) getHeight() - 7.5f * s, d * 2.0f, d * 2.0f);
    }
}

void WT8Editor::refreshSlotButtons()
{
    const int cur = proc_.getPatternSlot();
    const int queued = proc_.getQueuedPatternSlot();
    for (int i = 0; i < WT8AudioProcessor::kPatternSlots; ++i)
    {
        const bool filled = proc_.patternSlotHasSteps(i);
        if (slotBtn_[i].filled != filled) { slotBtn_[i].filled = filled; slotBtn_[i].repaint(); }
        if (slotBtn_[i].queued != (i == queued)) { slotBtn_[i].queued = (i == queued); slotBtn_[i].repaint(); }
        if (slotBtn_[i].getToggleState() != (i == cur)) slotBtn_[i].setToggleState(i == cur, juce::dontSendNotification);
    }
    // an empty pattern has nothing to copy; if it became empty while COPY was armed (CLEAR), the arming is dropped
    const bool canCopy = proc_.patternSlotHasSteps(cur);
    if (copyBtn_.isEnabled() != canCopy) copyBtn_.setEnabled(canCopy);
    if (!canCopy && copyBtn_.getToggleState()) setCopyMode(false);
    // the label: COPY n TO while COPY is armed; NEXT n while a slot waits for the end of the loop; otherwise PATTERN
    const juce::String label = copyBtn_.getToggleState() ? "COPY " + juce::String(cur + 1) + " TO"
                             : queued >= 0               ? "NEXT " + juce::String(queued + 1)
                                                         : juce::String("PATTERN");
    if (patLabel_.getText() != label) patLabel_.setText(label, juce::dontSendNotification);
}

// v0.16: the CHAIN row follows the processor (a project that was opened, a chain that moved to another slot)
void WT8Editor::refreshChainControls()
{
    const int cur = proc_.getPatternSlot();
    const bool on = proc_.getChain();
    if (chainBtn_.getToggleState() != on) chainBtn_.setToggleState(on, juce::dontSendNotification);
    const juce::String btnText = on ? "ON" : "OFF";
    if (chainBtn_.getButtonText() != btnText) chainBtn_.setButtonText(btnText);
    const juce::String lbl = "SLOT " + juce::String(cur + 1) + " PLAYS";
    if (repeatLabel_.getText() != lbl) repeatLabel_.setText(lbl, juce::dontSendNotification);
    const int rep = proc_.getSlotRepeats(cur);
    if (repeatBox_.getSelectedId() != rep) repeatBox_.setSelectedId(rep, juce::dontSendNotification);
    // the order the chain follows: every slot that holds a pattern, with its pass count ("1 x2 > 3 x1 > ...", then back to the first)
    juce::String order;
    for (int i = 0; i < WT8AudioProcessor::kPatternSlots; ++i)
        if (proc_.patternSlotHasSteps(i)) order += (order.isEmpty() ? "" : "  >  ") + juce::String(i + 1) + " x" + juce::String(proc_.getSlotRepeats(i));
    if (order.isNotEmpty()) order += "  > ...";
    if (chainOrderLabel_.getText() != order) chainOrderLabel_.setText(order, juce::dontSendNotification);
    const auto col = on ? text() : muted();
    if (chainOrderLabel_.findColour(juce::Label::textColourId) != col) chainOrderLabel_.setColour(juce::Label::textColourId, col);
}

void WT8Editor::setCopyMode(bool on)
{
    copyBtn_.setToggleState(on, juce::dontSendNotification);
    copyBtn_.setButtonText(on ? "CANCEL" : "COPY");
    patLabel_.setText(on ? "COPY " + juce::String(proc_.getPatternSlot() + 1) + " TO" : juce::String("PATTERN"), juce::dontSendNotification);
}

void WT8Editor::onSlotClicked(int slot)
{
    if (copyBtn_.getToggleState())
    {
        if (slot == proc_.getPatternSlot()) setCopyMode(false); // "copy to itself": just leave COPY
        else copyCurrentSlotTo(slot);
        return;
    }
    proc_.requestPatternSlot(slot); // v0.13: at once, or queued for the end of the loop, depending on the AT LOOP END switch
    grid_.refresh();
    refreshSlotButtons();
}

void WT8Editor::copyCurrentSlotTo(int target)
{
    const int from = proc_.getPatternSlot();
    auto doCopy = [this, from, target] {
        proc_.copyPatternSlot(from, target); // the current slot keeps playing; the copy waits in the target slot
        setCopyMode(false);
        refreshSlotButtons();
    };
    if (!proc_.patternSlotHasSteps(target)) { doCopy(); return; }
    juce::Component::SafePointer<WT8Editor> self(this);
    juce::AlertWindow::showAsync(juce::MessageBoxOptions::makeOptionsOkCancel(
                                     juce::MessageBoxIconType::NoIcon, "REPLACE PATTERN?",
                                     "Pattern " + juce::String(target + 1) + " already holds a pattern. Replace it with a copy of pattern " + juce::String(from + 1) + "?",
                                     "REPLACE", "CANCEL", this),
                                 juce::ModalCallbackFunction::create([self, doCopy](int r) {
                                     if (self == nullptr) return;
                                     if (r == 1) doCopy(); else self->setCopyMode(false);
                                 }));
}

// ---- presets ----------------------------------------------------------------------------------------------------------
juce::String WT8Editor::presetItemText(int id) const
{
    if (id == kInitId) return "INIT (defaults)";
    if (id >= kStarterId0 && id < kStarterId0 + WT8AudioProcessor::numStarterPresets()) return WT8AudioProcessor::starterPresetName(id - kStarterId0);
    if (id >= kUserId0 && id - kUserId0 < presetNames_.size()) return presetNames_[id - kUserId0];
    return {};
}

void WT8Editor::refreshPresetList()
{
    presetNames_ = proc_.listPresets();
    presetBox_.clear(juce::dontSendNotification);
    boxSetId_ = 0; // (clear() left nothing selected)
    presetIds_.clear();
    presetBox_.addItem(presetItemText(kInitId), kInitId);
    presetIds_.push_back(kInitId);
    presetBox_.addSeparator();
    presetBox_.addSectionHeading("STARTER");
    for (int i = 0; i < WT8AudioProcessor::numStarterPresets(); ++i)
    {
        presetBox_.addItem(presetItemText(kStarterId0 + i), kStarterId0 + i);
        presetIds_.push_back(kStarterId0 + i);
    }
    if (presetNames_.size() > 0)
    {
        presetBox_.addSeparator();
        presetBox_.addSectionHeading("USER");
        for (int i = 0; i < presetNames_.size(); ++i)
        {
            presetBox_.addItem(presetItemText(kUserId0 + i), kUserId0 + i);
            presetIds_.push_back(kUserId0 + i);
        }
    }
    shownPresetId_ = -1; // the items were rebuilt: show the selection and marker again
    refreshPresetBox();
}

void WT8Editor::refreshPresetBox()
{
    if (presetBox_.isPopupActive()) return; // the list is open (PresetCombo cleared the selection on purpose): leave it alone
    if (presetBox_.getSelectedId() != boxSetId_) return; // the user has just picked an item: its onChange is on its way and refreshes the box itself
    // Which item the processor says is current (0 = none: a fresh editor, or after a project was loaded)
    int wantId = 0;
    switch (proc_.getCurrentPresetKind())
    {
        case WT8AudioProcessor::PresetKind::None: break;
        case WT8AudioProcessor::PresetKind::Init: wantId = kInitId; break;
        case WT8AudioProcessor::PresetKind::Starter:
            for (int i = 0; i < WT8AudioProcessor::numStarterPresets(); ++i)
                if (WT8AudioProcessor::starterPresetName(i) == proc_.getCurrentPresetName()) wantId = kStarterId0 + i;
            break;
        case WT8AudioProcessor::PresetKind::User:
        {
            const int idx = presetNames_.indexOf(proc_.getCurrentPresetName(), true); // (file names are not case sensitive on the Mac)
            if (idx >= 0) wantId = kUserId0 + idx; // a file that was removed from the folder meanwhile: nothing is shown
            break;
        }
    }
    const bool modified = wantId != 0 && proc_.isPresetModified();
    if (wantId == shownPresetId_ && modified == shownModified_ && presetBox_.getSelectedId() == wantId) return;

    // "* name" in gold = the sound has been changed since this preset was loaded (the marker leads, so a long name cannot cut it off)
    if (shownPresetId_ > 0 && shownModified_) presetBox_.changeItemText(shownPresetId_, presetItemText(shownPresetId_));
    shownPresetId_ = wantId;
    shownModified_ = modified;
    if (wantId != 0) presetBox_.changeItemText(wantId, (modified ? "* " : "") + presetItemText(wantId));
    presetBox_.setSelectedId(wantId, juce::dontSendNotification); // (0 shows "PRESET"; the call also refreshes the shown text)
    boxSetId_ = wantId;
    presetBox_.setColour(juce::ComboBox::textColourId, modified ? goldText() : text());
}

void WT8Editor::stepPreset(int dir)
{
    refreshPresetList(); // (new files may have been added in the folder)
    const int n = (int) presetIds_.size();
    int cur = -1;
    for (int i = 0; i < n; ++i) if (presetIds_[(size_t) i] == presetBox_.getSelectedId()) cur = i;
    const int next = cur < 0 ? (dir > 0 ? 0 : n - 1) : ((cur + dir) % n + n) % n; // nothing shown yet: > goes to INIT, < to the last one
    presetBox_.setSelectedId(presetIds_[(size_t) next], juce::sendNotificationSync);
}

void WT8Editor::promptSavePreset()
{
    auto* w = new juce::AlertWindow("SAVE PRESET", "Name for this sound (the filter, oscillator, envelope, LFO and effect settings):",
                                    juce::MessageBoxIconType::NoIcon, this);
    // suggest the name of the user preset that is current (saving then replaces it); for INIT / a starter preset the field starts empty
    w->addTextEditor("name", proc_.getCurrentPresetKind() == WT8AudioProcessor::PresetKind::User ? proc_.getCurrentPresetName() : juce::String());
    w->addButton("SAVE", 1, juce::KeyPress(juce::KeyPress::returnKey));
    w->addButton("CANCEL", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    juce::Component::SafePointer<WT8Editor> self(this);
    juce::Component::SafePointer<juce::AlertWindow> win(w);
    w->enterModalState(true, juce::ModalCallbackFunction::create([self, win](int result) {
        if (result != 1 || self == nullptr || win == nullptr) return;
        self->savePresetAs(win->getTextEditorContents("name"));
    }), true);
}

void WT8Editor::savePresetAs(const juce::String& rawName)
{
    const auto name = rawName.trim();
    auto say = [this](const juce::String& msg) {
        juce::AlertWindow::showAsync(juce::MessageBoxOptions::makeOptionsOk(juce::MessageBoxIconType::NoIcon, "PRESET", msg, "OK", this), nullptr);
    };
    if (WT8AudioProcessor::presetFileName(name).isEmpty()) { say("Please type a name."); return; }
    if (name.equalsIgnoreCase("INIT") || name.startsWithIgnoreCase("INIT (")) { say("INIT is the built-in default sound; please pick another name."); return; }
    auto doSave = [this](const juce::String& n) {
        juce::String err;
        if (!proc_.savePreset(n, err))
        {
            juce::AlertWindow::showAsync(juce::MessageBoxOptions::makeOptionsOk(juce::MessageBoxIconType::NoIcon, "PRESET", err, "OK", this), nullptr);
            return;
        }
        refreshPresetList(); // the saved preset is now the current one (the processor says so), so the box selects it
    };
    if (proc_.listPresets().contains(WT8AudioProcessor::presetStem(name), true))
    {
        juce::Component::SafePointer<WT8Editor> self(this);
        juce::AlertWindow::showAsync(juce::MessageBoxOptions::makeOptionsOkCancel(juce::MessageBoxIconType::NoIcon, "REPLACE PRESET?",
                                         "A preset called \"" + name + "\" already exists. Replace it?", "REPLACE", "CANCEL", this),
                                     juce::ModalCallbackFunction::create([self, name, doSave](int r) { if (r == 1 && self != nullptr) doSave(name); }));
        return;
    }
    doSave(name);
}

void WT8Editor::applyZoom(double zoom)
{
    setSize(juce::roundToInt(kWindowW * zoom), juce::roundToInt(kWindowH * zoom));
}

void WT8Editor::showZoomInMenu()
{
    int percent = juce::roundToInt(100.0 * getWidth() / kWindowW);
    for (int z : WindowSize::kZooms)
        if (std::abs(getWidth() - juce::roundToInt(kWindowW * (z / 100.0))) <= 1) { zoomBox_.setSelectedId(z, juce::dontSendNotification); return; }
    zoomBox_.setSelectedId(0, juce::dontSendNotification); // a dragged size between the menu's steps
    zoomBox_.setText("ZOOM " + juce::String(percent) + "%", juce::dontSendNotification);
}

WT8Editor::~WT8Editor()
{
    stopTimer();
    setResizable(false, false);
    setConstrainer(nullptr); // corner_ goes before the base class does
    setLookAndFeel(nullptr);
    for (auto& k : knobs_)
    {
        k->slider.setLookAndFeel(nullptr);
        k->name.setLookAndFeel(nullptr);
    }
}

void ChancePanel::paint(juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.fillRoundedRectangle(r.translated(0.0f, 4.0f * scale), 10.0f * scale); // a soft shadow: this panel floats above the rows
    g.setColour(menu());
    g.fillRoundedRectangle(r, 10.0f * scale);
    g.setColour(gold());
    g.drawRoundedRectangle(r.reduced(0.6f), 10.0f * scale, 1.1f * juce::jmax(1.0f, scale));
    textAt(g, "CHANCE MIX", font(10.5f * scale, 1.8f * scale), 14.0f * scale, 19.0f * scale, goldText(), juce::Justification::centredLeft);
    g.setColour(muted());
    g.setFont(font(9.5f * scale));
    g.drawFittedText("How likely each order is to come next (0 = never), and how many steps it plays before the next is picked",
                     juce::Rectangle<int>(int(116 * scale), int(3 * scale), getWidth() - int(192 * scale), int(28 * scale)),
                     juce::Justification::centredLeft, 2, 0.9f);
    g.setColour(gold().withAlpha(0.5f));
    g.fillRect(dividerBounds);
}

void WT8Editor::paint(juce::Graphics& g) { g.fillAll(panel()); }

std::vector<juce::Rectangle<int>> WT8Editor::frameBounds() const
{
    std::vector<juce::Rectangle<int>> v;
    if (!WT8_MIDI_FX)
        for (auto* row : {&row1_, &row2_})
            for (auto& grp : *row) v.push_back(grp.bounds);
    for (auto& f : seqFrames_) v.push_back(f.bounds);
    return v;
}

// Everything that never moves or changes: drawn once into the backdrop's image, so a moving step or knob costs little.
void WT8Editor::paintBackdrop(juce::Graphics& g)
{
    g.fillAll(panel());
    const float scale = getWidth() / (float) kWindowW;
    const float line = juce::jmax(1.0f, scale);

    // header: the title between two ornament lines, PARTICLEDOTS at the left
    const auto h = header(WT8_MIDI_FX != 0);
    textAt(g, WT8_MIDI_FX ? "dotriaconta-tone" : "IPMOK", titleFont(h.size * scale, h.spacing * scale),
           (h.centre + h.spacing * 0.5f) * scale, (h.y + 8.0f) * scale, goldText());
    g.setColour(gold());
    for (auto ends : {std::pair<float, float>{h.lineLeft, h.titleLeft - 12.0f}, std::pair<float, float>{h.titleRight + 12.0f, h.lineRight}})
        g.fillRect(juce::Rectangle<float>(ends.first * scale, (h.y - 0.4f) * scale, (ends.second - ends.first) * scale, 0.8f * line));
    for (float x : {h.lineLeft, h.lineRight})
        g.fillEllipse((x - 1.8f) * scale, (h.y - 1.8f) * scale, 3.6f * scale, 3.6f * scale);
    textAt(g, "PARTICLEDOTS", font(10.5f * scale, 2.2f * scale), h.brandLeft * scale, (h.y + 4.0f) * scale, muted(),
           juce::Justification::centredLeft);

    if (!WT8_MIDI_FX)
    {
        for (auto* row : {&row1_, &row2_})
            for (auto& grp : *row) drawFrame(g, grp.bounds.toFloat(), grp.title, scale);
        paintFlowLines(g, scale);
    }
    for (auto& f : seqFrames_) drawFrame(g, f.bounds.toFloat(), f.title, scale);
    g.setColour(gold().withAlpha(0.5f));
    for (auto& d : seqDividers_) g.fillRect(d);
}

// Flow lines, only where they are true: solid = the sound (oscillator > envelope > filter > effects), dotted = what
// moves it. There is no line to OUTPUT: GAIN acts before COMP / SAT, so the order there is not left to right.
void WT8Editor::paintFlowLines(juce::Graphics& g, float scale)
{
    const float line = juce::jmax(1.0f, scale);
    const auto& osc = row1_[0].bounds; const auto& env = row1_[1].bounds; const auto& flt = row1_[2].bounds;
    const auto& lfo = row2_[0].bounds; const auto& mod = row2_[1].bounds; const auto& fx = row2_[2].bounds;
    const float top1 = (float) osc.getY(), bottom1 = (float) osc.getBottom(), top2 = (float) lfo.getY();
    const float modY = bottom1 + 7.0f * scale, soundY = bottom1 + 15.0f * scale; // two lanes in the gap between the rows

    auto draw = [&](std::initializer_list<juce::Point<float>> points, bool dotted, bool arrow)
    {
        juce::Path p;
        juce::Point<float> before, last;
        int n = 0;
        for (auto pt : points) { if (n++ == 0) p.startNewSubPath(pt); else p.lineTo(pt); before = last; last = pt; }
        g.setColour(gold());
        if (dotted)
        {
            juce::Path d;
            const float dashes[] = {2.0f * line, 2.5f * line};
            juce::PathStrokeType(1.0f * line).createDashedStroke(d, p, dashes, 2);
            g.fillPath(d);
        }
        else
            g.strokePath(p, juce::PathStrokeType(1.0f * line));
        if (arrow)
        {
            const float a = std::atan2(last.y - before.y, last.x - before.x), len = 6.0f * scale;
            juce::Path head;
            head.addTriangle(last.x, last.y, last.x - len * std::cos(a - 0.5f), last.y - len * std::sin(a - 0.5f),
                             last.x - len * std::cos(a + 0.5f), last.y - len * std::sin(a + 0.5f));
            g.fillPath(head);
        }
    };
    const float soundLine = top1 + 74.0f * scale, envLine = top1 + 104.0f * scale;
    draw({{(float) osc.getRight(), soundLine}, {(float) env.getX(), soundLine}}, false, true);
    draw({{(float) env.getRight(), soundLine}, {(float) flt.getX(), soundLine}}, false, true);
    draw({{(float) env.getRight(), envLine}, {(float) flt.getX(), envLine}}, true, true);        // filter envelope
    const float pitchX = (float) lfo.getX() + 86.0f * scale, filterLfoX = (float) lfo.getX() + 192.0f * scale;
    const float modInX = (float) flt.getX() + 26.0f * scale, keyX = (float) mod.getRight() - 16.0f * scale;
    draw({{pitchX, top2}, {pitchX, bottom1}}, true, true);                                        // pitch LFO > oscillator
    draw({{filterLfoX, top2}, {filterLfoX, modY}, {modInX, modY}, {modInX, bottom1}}, true, true); // filter LFO > filter
    draw({{keyX, top2}, {keyX, modY}}, true, false);                                              // key / velocity > filter
    g.fillEllipse(keyX - 2.2f * scale, modY - 2.2f * scale, 4.4f * scale, 4.4f * scale);
    const float outX = (float) flt.getRight() - 26.0f * scale, fxX = (float) fx.getX() + 142.0f * scale;
    draw({{outX, bottom1}, {outX, soundY}, {fxX, soundY}, {fxX, top2}}, false, true);             // filter > effects
}

// v0.25: the value box sits ABOVE the dial, directly under the knob's name, and is a little bigger than the name
void WT8Editor::styleKnobValue(Knob& k, int boxW, float scale)
{
    k.slider.setTextBoxStyle(juce::Slider::TextBoxAbove, false, boxW, int(18 * scale));
    for (auto* c : k.slider.getChildren())
        if (auto* l = dynamic_cast<juce::Label*>(c))
            l->getProperties().set("fontHeight", 12.0f * scale);
}

void WT8Editor::resized()
{
    const float scale = getWidth() / (float) kWindowW;
    const int gap = int(10 * scale);
    laf_.scale = scale;
    // a rectangle in design units; edges are rounded one by one, so neighbours that touch still touch at every size
    auto at = [scale](int x, int y, int w, int h) {
        return juce::Rectangle<int>::leftTopRightBottom(juce::roundToInt(x * scale), juce::roundToInt(y * scale),
                                                        juce::roundToInt((x + w) * scale), juce::roundToInt((y + h) * scale));
    };
    backdrop_.setBounds(getLocalBounds());

    auto layoutRow = [&](std::vector<Group>& row, juce::Rectangle<int> r)
    {
        int total = 0;
        for (auto& g : row) total += (int) g.knobs.size() + g.extraCells;
        const int usable = r.getWidth() - gap * ((int) row.size() - 1);
        int x = r.getX();
        for (size_t i = 0; i < row.size(); ++i)
        {
            auto& grp = row[i];
            const int cells = (int) grp.knobs.size() + grp.extraCells;
            const int w = (i + 1 == row.size()) ? r.getRight() - x
                                                : usable * cells / total;
            grp.bounds = {x, r.getY(), w, r.getHeight()};
            auto inner = grp.bounds.withTrimmedTop(int(10 * scale)).reduced(int(4 * scale), int(4 * scale));
            const int cellW = inner.getWidth() / cells;
            if (grp.extraCells > 0) // v0.12: the table picture takes the cells after the knobs
                tableView_.setBounds(juce::Rectangle<int>(inner.getX() + (int) grp.knobs.size() * cellW, inner.getY(),
                                                          inner.getRight() - (inner.getX() + (int) grp.knobs.size() * cellW), inner.getHeight())
                                         .reduced(int(4 * scale), int(2 * scale)));
            for (size_t j = 0; j < grp.knobs.size(); ++j)
            {
                auto cell = inner.withX(inner.getX() + (int) j * cellW).withWidth(cellW);
                const int labelH = int(14 * scale); // v0.25: name, value and dial are one tight group (value directly under its own name)
                if (grp.centre) // v0.27: name + value + dial (a dial is as tall as its cell is wide) sit in the middle of the panel
                {
                    const int contentH = labelH + int(18 * scale) + cellW;
                    if (cell.getHeight() > contentH) cell = cell.withTrimmedTop((cell.getHeight() - contentH) / 2).withHeight(contentH);
                }
                grp.knobs[j]->name.setBounds(cell.removeFromTop(labelH).reduced(int(2 * scale), 0)); // a little air between neighbouring names
                grp.knobs[j]->name.getProperties().set("fontHeight", (cellW < int(72 * scale) ? 9.5f : 10.0f) * scale);
                styleKnobValue(*grp.knobs[j], juce::jmax(48, int(cellW * 0.9f)), scale);
                grp.knobs[j]->slider.setBounds(cell);
            }
            if (grp.title == "EFFECTS") // uneven, so that DELAY / REVERB has room for its name
            {
                const int centres[] = {42, 103, 163}, names[] = {82, 38, 58};
                for (size_t j = 0; j < grp.knobs.size(); ++j)
                {
                    const int cx = grp.bounds.getX() + juce::roundToInt(centres[j] * scale);
                    auto name = grp.knobs[j]->name.getBounds();
                    grp.knobs[j]->name.setBounds(name.withWidth(juce::roundToInt(names[j] * scale)).withX(cx - juce::roundToInt(names[j] * scale) / 2));
                    auto dial = grp.knobs[j]->slider.getBounds().withWidth(juce::roundToInt(60 * scale));
                    grp.knobs[j]->slider.setBounds(dial.withX(cx - dial.getWidth() / 2));
                }
            }
            x += w + gap;
        }
    };

#if !WT8_MIDI_FX
    layoutRow(row1_, at(14, 70, 812, 172));
    layoutRow(row2_, at(14, 264, 812, 172));
#endif

    // v0.10: LOAD / RESET sit under the WAVETABLE knob (its slider gives up the space)
    if (!WT8_MIDI_FX && tableKnob_ != nullptr)
    {
        auto b = tableKnob_->slider.getBounds();
        auto strip = b.removeFromBottom(int(28 * scale));
        strip.setWidth(strip.getWidth() + int(30 * scale)); // v0.20: the top row's cells are narrower, so the pair may reach a little into the free space to its right
        tableKnob_->slider.setBounds(b);
        // the pair reaches under FRAME, whose dial ends higher up: FRAME gives up the same strip
        for (auto* k : row1_[0].knobs)
            if (k != tableKnob_) k->slider.setBounds(k->slider.getBounds().withBottom(strip.getY()));
        const int bw = (strip.getWidth() - int(6 * scale)) / 2;
        loadTableBtn_.setBounds(strip.removeFromLeft(bw).reduced(0, int(3 * scale)));
        strip.removeFromLeft(int(6 * scale));
        resetTableBtn_.setBounds(strip.reduced(0, int(3 * scale)));
    }

    // v0.19: the filter TYPE box sits under CUTOFF / RESONANCE
    if (!WT8_MIDI_FX && filterKnobs_[0] != nullptr)
    {
        juce::Rectangle<int> strips[2];
        for (int n = 0; n < 2; ++n)
        {
            auto b = filterKnobs_[n]->slider.getBounds();
            strips[n] = b.removeFromBottom(int(28 * scale));
            filterKnobs_[n]->slider.setBounds(b);
        }
        filterTypeBox_.setBounds(strips[0].getUnion(strips[1]).reduced(int(6 * scale), int(2 * scale)));
    }

    // v0.17: the LFO shape boxes sit under the knob pairs (the four knobs give up the bottom strip)
    if (!WT8_MIDI_FX && lfoKnobs_[0] != nullptr)
    {
        juce::Rectangle<int> strips[4], syncStrips[4]; // v0.24: a second strip under the first (the sync box)
        for (int n = 0; n < 4; ++n)
        {
            auto b = lfoKnobs_[n]->slider.getBounds();
            syncStrips[n] = b.removeFromBottom(int(28 * scale));
            strips[n] = b.removeFromBottom(int(28 * scale));
            lfoKnobs_[n]->slider.setBounds(b);
        }
        const int pad = int(5 * scale);
        pitchShapeBox_.setBounds(strips[0].getUnion(strips[1]).reduced(pad, int(2 * scale)));
        filterShapeBox_.setBounds(strips[2].getUnion(strips[3]).reduced(pad, int(2 * scale)));
        pitchSyncBox_.setBounds(syncStrips[0].getUnion(syncStrips[1]).reduced(pad, int(2 * scale)));
        filterSyncBox_.setBounds(syncStrips[2].getUnion(syncStrips[3]).reduced(pad, int(2 * scale)));
    }

    // ---- sequencer: four frames, named after what their controls do ----
    const int panelW = WT8_MIDI_FX ? 638 : 626;      // the three row frames
    const int top = WT8_MIDI_FX ? 56 : 450;
    const int left = WT8_MIDI_FX ? 24 : 22;          // where the row captions start
    seqFrames_.clear();
    seqFrames_.push_back({"RECORD & PLAY", at(14, top, panelW, 74)});
    seqFrames_.push_back({"ORDER & PITCH", at(14, top + 84, panelW, 74)});
    seqFrames_.push_back({"STEPS & PATTERNS", at(14, top + 168, panelW, WT8_MIDI_FX ? 350 : 344)});
    seqFrames_.push_back({"TIMING & CHANCE", WT8_MIDI_FX ? at(14, 584, 638, 104) : at(648, 450, 178, 512)});

    for (size_t n = 0; n < seqKnobs_.size(); ++n)
    {
        auto* k = seqKnobs_[n];
        juce::Rectangle<int> name, dial;
#if WT8_MIDI_FX
        const int cx = 14 + int((638.0f / 6.0f) * ((float) n + 0.5f)); // six knobs, equally spaced across the window
        name = at(cx - 45, 592, 90, 14);
        dial = at(cx - 38, 606, 76, 78);
#else
        const int cx = 737 + (n % 2 == 0 ? -1 : 1) * 42, y = 494 + (int) (n / 2) * 166; // 2 columns x 3 rows
        name = at(cx - 41, y, 82, 14);
        dial = at(cx - 41, y + 14, 82, 89);
#endif
        k->name.setBounds(name);
        k->name.getProperties().set("fontHeight", 10.5f * scale);
        styleKnobValue(*k, juce::roundToInt(76 * scale), scale);
        k->slider.setBounds(dial);
    }

    for (auto* l : {&syncLabel_, &divLabel_, &laneLabel_, &dirLabel_, &scaleLabel_, &rootLabel_, &octLabel_, &patLabel_, &rowEditLabel_, &rowPlayLabel_, &rowChainLabel_, &repeatLabel_})
        l->getProperties().set("fontHeight", 9.5f * scale);
    chainOrderLabel_.getProperties().set("fontHeight", 11.0f * scale);
    xposeReadout_.getProperties().set("fontHeight", 12.0f * scale);

    // header: ZOOM at the top right, level with the title
    zoomBox_.setBounds(at(kWindowW - 18 - 96, juce::roundToInt(header(WT8_MIDI_FX != 0).y) - 11, 96, 22));
    showZoomInMenu();

    // header: the preset bar on a second line, centred under the title
    {
        const int by = 36;
        presetPrevBtn_.setBounds(at(242, by, 24, 22));
        presetBox_.setBounds(at(272, by, 190, 22));
        presetNextBtn_.setBounds(at(468, by, 24, 22));
        presetSaveBtn_.setBounds(at(502, by, 46, 22));
        presetFolderBtn_.setBounds(at(554, by, 60, 22));
    }

    // v0.15 layout: one job per row; every row's controls start at the same x after its caption
    seqDividers_.clear();
    int x = 0, y = 0;
    auto row = [&](int rowY, juce::Label& caption) { y = rowY; x = left + 72; caption.setBounds(at(left - 6, y, 70, 28)); };
    auto put = [&](juce::Component& c, int w, int after = 6) { c.setBounds(at(x, y, w, 28)); x += w + after; };
    auto div = [&] { seqDividers_.push_back(at(x + 2, y + 4, 1, 20)); x += 10; }; // a thin line between two control groups
    auto small = [&](juce::Label& c, int w) { c.setBounds(at(x, y, w, 28)); x += w + 6; };

    row(top + 8, rowEditLabel_); // pattern editing, RANDOM on its own
    put(recBtn_, 54); put(restBtn_, 48); put(delBtn_, 44); put(clearBtn_, 54); div(); put(randomBtn_, 66);

    row(top + 40, rowPlayLabel_); // transport, restart, timing, and when a slot switch happens
    put(playBtn_, 58); put(muteBtn_, 58); put(retrigBtn_, 60); div();
    small(syncLabel_, 34); put(syncBox_, 74); small(divLabel_, 34); put(divBox_, 66); div();
    put(loopEndBtn_, 94);

    row(top + 92, dirLabel_); // how the pattern is walked, and the octave jump
    put(dirBox_, 146); put(pendBtn_, 72); put(chanceBtn_, 76); div();
    small(octLabel_, 58); put(octBox_, 142);
    chanceAnchor_ = at(14, top + 124, panelW, 0); // the pop-over opens in the row under DIRECTION (centred by layoutChancePanel)

    row(top + 124, scaleLabel_); // which scale the notes are snapped to, and the transpose from MIDI in
    put(scaleBox_, 184); small(rootLabel_, 34); put(rootBox_, 54); div();
    put(xposeBtn_, 96); put(xposeReadout_, 50); put(xposeResetBtn_, 58);

    row(top + 176, laneLabel_); // which per-step value the grid shows and edits, and the view
    {
        juce::TextButton* lanes[] = {&pitchLaneBtn_, &probLaneBtn_, &ratchLaneBtn_, &gateLaneBtn_, &accentLaneBtn_, &octLaneBtn_, &condLaneBtn_};
        const int widths[] = {53, 50, 55, 50, 62, 42, 50};
        for (int i = 0; i < 7; ++i) { lanes[i]->setBounds(at(x, y + 1, widths[i], 26)); x += widths[i]; }
        x += 10;
        juce::TextButton* views[] = {&gridViewBtn_, &ringViewBtn_, &twoRingsViewBtn_};
        const int viewW[] = {46, 46, 66};
        for (int i = 0; i < 3; ++i) { views[i]->setBounds(at(x, y + 1, viewW[i], 26)); x += viewW[i]; }
    }

    row(top + 208, patLabel_); // v0.9: the 16 pattern slots, and COPY
    for (auto& b : slotBtn_) put(b, 28, 2);
    x += 4;
    put(copyBtn_, 54);

    row(top + 240, rowChainLabel_); // v0.16: on / off, how many passes the playing slot plays, and the order the chain follows
    put(chainBtn_, 58, 10);
    small(repeatLabel_, 90); put(repeatBox_, 62, 12);
    chainOrderLabel_.setBounds(at(x, y, 14 + panelW - 8 - x, 28));

    grid_.setBounds(at(left, top + 272, WT8_MIDI_FX ? 618 : 610, WT8_MIDI_FX ? 240 : 234));
    layoutChancePanel();
    backdrop_.repaint();
}

// v0.29: size and place the Chance mix pop-over (always laid out, so it is right when it opens) and its knobs
void WT8Editor::layoutChancePanel()
{
    const float scale = getWidth() / (float) kWindowW;
    const int w = juce::jmin(chanceAnchor_.getWidth(), int(640 * scale)), h = int(150 * scale);
    chancePanel_.scale = scale;
    chancePanel_.setBounds(chanceAnchor_.getX() + (chanceAnchor_.getWidth() - w) / 2, chanceAnchor_.getY(), w, h); // centred, so the two sides match
    chanceDoneBtn_.setBounds(w - int(66 * scale), int(5 * scale), int(54 * scale), int(22 * scale));
    // six weights, a gap, two run lengths; cells shrink when the panel is narrow (IPMOK has less room)
    const int pad = int(12 * scale), gapW = int(18 * scale);
    const int cell = juce::jmin(int(76 * scale), (w - 2 * pad - gapW) / 8);
    int x = (w - (8 * cell + gapW)) / 2; // the eight knobs and the gap are centred in the panel (same space left and right)
    for (size_t n = 0; n < chanceKnobs_.size(); ++n)
    {
        if (n == 6) { chancePanel_.dividerBounds = juce::Rectangle<int>(x + gapW / 2, int(36 * scale), 1, h - int(46 * scale)); x += gapW; }
        auto c = juce::Rectangle<int>(x, int(36 * scale), cell, int(92 * scale));
        auto* k = chanceKnobs_[n];
        k->name.setBounds(c.removeFromTop(int(14 * scale)));
        k->name.getProperties().set("fontHeight", (cell < int(64 * scale) ? 9.5f : 11.0f) * scale);
        styleKnobValue(*k, juce::jmax(40, int(cell * 0.9f)), scale);
        k->slider.setBounds(c);
        x += cell;
    }
}
