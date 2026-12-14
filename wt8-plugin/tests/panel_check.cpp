// panel_check: a console program that looks at the plugin's window and saved data without a host. Built twice:
// panel_check (IPMOK) and panel_check_fx (dotriaconta-tone). The build workflow runs both.
//
//   panel_check                   run the checks against the recorded files in tests/golden
//   panel_check --write-golden    record them again (only when a change to controls or saved data is INTENDED)
//   panel_check --snapshot DIR    draw pictures of every view of the window into DIR
//
// The window itself: controls do not overlap and sit inside their section frames at every size, every text fits, the title
// keeps clear of its ornament lines in the drawn pixels, and a moving step is much cheaper to draw than the whole window.
//
// What is also checked: the control list Logic sees (ids, names, ranges, defaults, choices), the controls on screen (none added,
// removed or renamed; the window's sizes, the ZOOM menu and drag corner), that each control still drives its setting, and that a project and presets saved
// by v0.30.0 still load with the same values.
#include "PluginEditor.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>

static int checks = 0, failures = 0;
#define CHECK(cond, ...) do { ++checks; if (!(cond)) { ++failures; std::printf("FAIL: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static const char* flavour() { return WT8_MIDI_FX ? "dotriaconta-tone" : "ipmok"; }
static const int kBaseW = WT8_MIDI_FX ? 666 : 840, kBaseH = WT8_MIDI_FX ? 694 : 970;

static juce::File scratchDir()
{
    auto d = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(juce::String("panel_check_") + flavour());
    d.createDirectory();
    return d;
}

static void useEmptyPresetFolder(WT8AudioProcessor& p)
{
    auto d = scratchDir().getChildFile("empty-presets");
    d.deleteRecursively();
    d.createDirectory();
    p.setPresetFolder(d);
    // and its own window-size file, on a pretend screen big enough for the default size
    const auto window = scratchDir().getChildFile("window.xml");
    window.deleteFile();
    p.setWindowFile(window);
    p.setScreenArea({0, 0, 2560, 1400});
}

static void setParam(WT8AudioProcessor& p, const char* id, float real)
{
    if (auto* r = dynamic_cast<juce::RangedAudioParameter*>(p.apvts.getParameter(id))) r->setValueNotifyingHost(r->convertTo0to1(real));
}

static std::vector<juce::RangedAudioParameter*> allParams(WT8AudioProcessor& p)
{
    std::vector<juce::RangedAudioParameter*> v;
    for (auto* q : p.getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*>(q)) v.push_back(r);
    return v;
}

// ------------------------------------------------------------------------------------------------ golden files

static void compareText(const juce::File& file, const juce::String& now, const char* what, bool write)
{
    if (write) { file.replaceWithText(now, false, false, "\n"); return; }
    CHECK(file.existsAsFile(), "%s: missing %s", what, file.getFileName().toRawUTF8());
    juce::StringArray a, b;
    a.addLines(file.loadFileAsString().trimEnd());
    b.addLines(now.trimEnd());
    int shown = 0;
    for (auto& line : a) if (!b.contains(line) && shown++ < 8) std::printf("  gone or changed: %s\n", line.toRawUTF8());
    for (auto& line : b) if (!a.contains(line) && shown++ < 16) std::printf("  new or changed:  %s\n", line.toRawUTF8());
    CHECK(a == b, "%s differs from %s", what, file.getFileName().toRawUTF8());
}

// "key=value" lines; numbers may differ by 1e-4 (float rounding between machines)
static void compareValues(const juce::File& file, const juce::String& now, const char* what, bool write)
{
    if (write) { file.replaceWithText(now, false, false, "\n"); return; }
    CHECK(file.existsAsFile(), "%s: missing %s", what, file.getFileName().toRawUTF8());
    juce::StringArray a, b;
    a.addLines(file.loadFileAsString().trimEnd());
    b.addLines(now.trimEnd());
    int bad = a.size() == b.size() ? 0 : 1;
    for (int i = 0; i < juce::jmin(a.size(), b.size()); ++i)
    {
        const auto ka = a[i].upToFirstOccurrenceOf("=", false, false), kb = b[i].upToFirstOccurrenceOf("=", false, false);
        const auto va = a[i].fromFirstOccurrenceOf("=", false, false), vb = b[i].fromFirstOccurrenceOf("=", false, false);
        const bool number = va.containsOnly("0123456789.-") && va.isNotEmpty();
        const bool same = ka == kb && (number ? std::abs(va.getDoubleValue() - vb.getDoubleValue()) < 1.0e-4 : va == vb);
        if (!same) { if (bad < 8) std::printf("  was %s, now %s\n", a[i].toRawUTF8(), b[i].toRawUTF8()); ++bad; }
    }
    CHECK(bad == 0, "%s differs from %s (%d lines)", what, file.getFileName().toRawUTF8(), bad);
}

// ------------------------------------------------------------------------------------------------ 1. the control list

static juce::String controlList(WT8AudioProcessor& p)
{
    juce::String s;
    s << "plugin " << p.getName() << "\n";
    const auto folder = p.getPresetFolder().getFullPathName().replaceCharacter('\\', '/');
    s << "preset folder ends " << folder.fromLastOccurrenceOf("particledots/", true, false) << "\n";
    for (auto* r : allParams(p))
    {
        s << r->paramID << " | " << r->getName(100) << " | " << r->getLabel() << " | default " << juce::String(r->getDefaultValue(), 4)
          << " | steps " << r->getNumSteps() << " | hint " << r->getVersionHint();
        if (auto* c = dynamic_cast<juce::AudioParameterChoice*>(r)) s << " | " << c->choices.joinIntoString(", ");
        else s << " | " << juce::String(r->convertFrom0to1(0.0f), 3) << " .. " << juce::String(r->convertFrom0to1(1.0f), 3)
               << " middle " << juce::String(r->convertFrom0to1(0.5f), 3);
        s << "\n";
    }
    return s;
}

// ------------------------------------------------------------------------------------------------ 2. the controls on screen

static void walk(juce::Component& c, const std::function<void(juce::Component&)>& f)
{
    for (auto* child : c.getChildren())
    {
        f(*child);
        if (dynamic_cast<juce::Slider*>(child) || dynamic_cast<juce::ComboBox*>(child) || dynamic_cast<juce::Button*>(child)) continue;
        walk(*child, f);
    }
}

static juce::String screenList(WT8AudioProcessor& p)
{
    std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
    juce::StringArray lines;
    walk(*ed, [&](juce::Component& c) {
        const juce::String state = juce::String(c.isVisible() ? "shown" : "hidden") + (c.isEnabled() ? "" : " greyed");
        if (auto* s = dynamic_cast<juce::Slider*>(&c))
            lines.add("knob " + s->getComponentID() + " " + juce::String(s->getMinimum(), 3) + ".." + juce::String(s->getMaximum(), 3) + " " + state);
        else if (auto* b = dynamic_cast<juce::TextButton*>(&c))
            lines.add("button \"" + b->getButtonText() + "\" " + (b->getClickingTogglesState() ? "switch" : "press") + " group "
                      + juce::String(b->getRadioGroupId()) + " " + state);
        else if (auto* box = dynamic_cast<juce::ComboBox*>(&c))
        {
            juce::StringArray items;
            for (int i = 0; i < box->getNumItems(); ++i) items.add(box->getItemText(i));
            lines.add("list " + box->getComponentID() + " [" + items.joinIntoString(", ") + "] " + state);
        }
        else if (auto* l = dynamic_cast<juce::Label*>(&c))
            lines.add("text \"" + l->getText() + "\" " + state);
    });
    lines.sort(false);
    juce::String s;
    auto* lim = ed->getConstrainer();
    s << "window " << ed->getWidth() << " x " << ed->getHeight() << ", resizable " << (ed->isResizable() ? "yes" : "no")
      << ", " << lim->getMinimumWidth() << " x " << lim->getMinimumHeight() << " to " << lim->getMaximumWidth() << " x " << lim->getMaximumHeight()
      << ", shape " << juce::String(lim->getFixedAspectRatio(), 4) << "\n";
    s << lines.joinIntoString("\n") << "\n";
    return s;
}

// ------------------------------------------------------------------------------------------------ 3. controls drive settings

static void testControlsDrive()
{
    WT8AudioProcessor p;
    useEmptyPresetFolder(p);
    std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
    int knobs = 0, lists = 0, switches = 0;
    walk(*ed, [&](juce::Component& c) {
        auto* par = c.getComponentID().isNotEmpty() ? p.apvts.getParameter(c.getComponentID()) : nullptr;
        if (par == nullptr) return;
        const char* id = c.getComponentID().toRawUTF8();
        if (auto* s = dynamic_cast<juce::Slider*>(&c))
        {
            s->setValue(s->getMinimum(), juce::sendNotificationSync);
            CHECK(std::abs(par->getValue()) < 1.0e-3f, "knob %s to its lowest", id);
            s->setValue(s->getMaximum(), juce::sendNotificationSync);
            CHECK(std::abs(par->getValue() - 1.0f) < 1.0e-3f, "knob %s to its highest", id);
            ++knobs;
        }
        else if (auto* box = dynamic_cast<juce::ComboBox*>(&c))
        {
            const int n = box->getNumItems();
            bool ok = n > 1;
            for (int i = n - 1; i >= 0 && ok; --i)
            {
                box->setSelectedItemIndex(i, juce::sendNotificationSync);
                ok = std::abs(par->getValue() - (float) i / (float) (n - 1)) < 1.0e-3f;
            }
            CHECK(ok, "list %s sets its setting", id);
            ++lists;
        }
        else if (auto* b = dynamic_cast<juce::TextButton*>(&c))
        {
            const bool was = b->getToggleState();
            b->setToggleState(!was, juce::sendNotificationSync);
            CHECK((par->getValue() > 0.5f) == !was, "switch %s sets its setting", id);
            b->setToggleState(was, juce::sendNotificationSync);
            ++switches;
        }
    });
    std::printf("controls that drive a setting: %d knobs, %d lists, %d switches\n", knobs, lists, switches);
    CHECK(knobs >= 14 && lists >= 6 && switches == 4, "expected controls were found (%d, %d, %d)", knobs, lists, switches);
}

// ------------------------------------------------------------------------------------------------ 4. saved projects and presets

static void fillProject(WT8AudioProcessor& p)
{
    p.prepareToPlay(48000.0, 512);
    int i = 0;
    for (auto* r : allParams(p)) r->setValueNotifyingHost(std::fmod(0.137f * (float) (++i) * 7.0f, 1.0f));
    auto& q = p.sequencer();
    for (int n : {60, 64, 67, 72, 65, 62, 59}) q.recordNote(n, 100);
    q.addRest();
    for (int n : {55, 57, 60, 64}) q.recordNote(n, 80);
    q.setProb(2, 70); q.setRatchet(0, 3); q.setStepGate(1, 40); q.toggleAccent(3); q.setOctChance(4, 55); q.setCondition(5, 2, 4);
    p.copyPatternSlot(0, 2);
    p.copyPatternSlot(0, 5);
    p.selectPatternSlot(5); p.sequencer().recordNote(48, 90); p.selectPatternSlot(0);
    p.setSlotRepeats(2, 3);
    p.setChain(true);
    p.setUiView(1);
    p.setSeqTranspose(3);
    p.setSlotAtLoopEnd(true);
}

static juce::String dumpProject(WT8AudioProcessor& p)
{
    juce::String s;
    for (auto* r : allParams(p)) s << r->paramID << "=" << juce::String(r->getValue(), 5) << "\n";
    const int cur = p.getPatternSlot();
    s << "current slot=" << cur << "\nchain=" << (p.getChain() ? 1 : 0) << "\nview=" << p.getUiView() << "\ntranspose=" << p.getSeqTranspose()
      << "\nat loop end=" << (p.getSlotAtLoopEnd() ? 1 : 0) << "\n";
    for (int i = 0; i < WT8AudioProcessor::kPatternSlots; ++i)
    {
        p.selectPatternSlot(i);
        s << "slot " << (i + 1) << "=" << juce::String(p.sequencer().serialize()) << " x" << p.getSlotRepeats(i) << "\n";
    }
    p.selectPatternSlot(cur);
    return s;
}

static void testSavedProject(const juce::File& golden, bool write)
{
    const auto file = golden.getChildFile(juce::String("project-v0.30-") + flavour() + ".state");
    if (write)
    {
        WT8AudioProcessor p;
        fillProject(p);
        juce::MemoryBlock m;
        p.getStateInformation(m);
        file.replaceWithData(m.getData(), m.getSize());
    }
    juce::MemoryBlock m;
    CHECK(file.loadFileAsData(m), "missing %s", file.getFileName().toRawUTF8());
    WT8AudioProcessor p;
    p.prepareToPlay(48000.0, 512);
    p.setStateInformation(m.getData(), (int) m.getSize());
    compareValues(golden.getChildFile(juce::String("project-v0.30-") + flavour() + ".txt"), dumpProject(p), "the v0.30 project loaded", write);

    // and what this build saves loads back the same
    juce::MemoryBlock again;
    p.getStateInformation(again);
    WT8AudioProcessor p2;
    p2.prepareToPlay(48000.0, 512);
    p2.setStateInformation(again.getData(), (int) again.getSize());
    CHECK(dumpProject(p) == dumpProject(p2), "save and reopen gives the same project");
}

static juce::String dumpSound(WT8AudioProcessor& p)
{
    juce::String s;
    for (const auto& id : WT8AudioProcessor::presetParameterIds())
        if (auto* r = p.apvts.getParameter(id)) s << id << "=" << juce::String(r->getValue(), 5) << "\n";
    return s;
}

static void testPresets(const juce::File& golden, bool write)
{
    if (WT8_MIDI_FX) return; // dotriaconta-tone has no sound settings and no presets
    const auto folder = golden.getChildFile("presets");
    if (write)
    {
        folder.createDirectory();
        WT8AudioProcessor p;
        p.setPresetFolder(folder);
        fillProject(p);
        juce::String err;
        CHECK(p.savePreset("Golden v030", err), "saving the preset: %s", err.toRawUTF8());
    }
    {
        WT8AudioProcessor p;
        p.setPresetFolder(folder);
        CHECK(p.listPresets().contains("Golden v030"), "the v0.30 preset is listed");
        CHECK(p.loadPreset("Golden v030"), "the v0.30 preset loads");
        compareValues(golden.getChildFile("preset-v0.30.txt"), dumpSound(p), "the v0.30 preset loaded", write);
    }
    juce::String starters;
    for (int i = 0; i < WT8AudioProcessor::numStarterPresets(); ++i)
    {
        WT8AudioProcessor p;
        CHECK(p.loadStarterPreset(i), "starter preset %d loads", i + 1);
        juce::StringArray lines;
        lines.addLines(dumpSound(p).trimEnd());
        for (auto& l : lines) starters << WT8AudioProcessor::starterPresetName(i) << " " << l << "\n";
    }
    compareValues(golden.getChildFile("starter-presets.txt"), starters, "the starter presets", write);
}

// ------------------------------------------------------------------------------------------------ the window's size

static juce::ComboBox* zoomBox(juce::Component& ed)
{
    for (auto* c : ed.getChildren())
        if (auto* b = dynamic_cast<juce::ComboBox*>(c)) if (b->getName() == "Zoom") return b;
    return nullptr;
}

// drags the real corner piece by (dx, dy), with the same mouse calls a host's window would make
static bool dragCorner(juce::Component& ed, int dx, int dy)
{
    for (auto* c : ed.getChildren())
        if (auto* corner = dynamic_cast<juce::ResizableCornerComponent*>(c))
        {
            const auto src = juce::Desktop::getInstance().getMainMouseSource();
            const auto now = juce::Time::getCurrentTime();
            const juce::Point<float> down(4.0f, 4.0f), up = down + juce::Point<float>((float) dx, (float) dy);
            auto event = [&](juce::Point<float> at, bool moved) {
                return juce::MouseEvent(src, at, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                        corner, corner, now, down, now, 1, moved);
            };
            static_cast<juce::Component*>(corner)->mouseDown(event(down, false));
            if (dx != 0 || dy != 0) static_cast<juce::Component*>(corner)->mouseDrag(event(up, true));
            static_cast<juce::Component*>(corner)->mouseUp(event(up, dx != 0 || dy != 0));
            return corner->isVisible();
        }
    return false;
}

static void testWindowSize()
{
    // the first size, on the usable areas (screen less menu bar and Dock) of the screens it has to fit
    struct Screen { const char* name; int w, h, ipmok, fx; };
    for (const Screen s : {Screen{"1280 x 800", 1280, 705, 60, 80}, Screen{"1440 x 900 laptop", 1440, 805, 70, 100},
                           Screen{"14 inch laptop", 1512, 875, 80, 100}, Screen{"large monitor", 2560, 1400, 100, 100},
                           Screen{"tiny", 800, 500, 60, 60}})
    {
        WT8AudioProcessor p;
        useEmptyPresetFolder(p);
        p.setScreenArea({0, 0, s.w, s.h});
        const int want = WT8_MIDI_FX ? s.fx : s.ipmok;
        {
            std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
            CHECK(ed->getWidth() == juce::roundToInt(kBaseW * want / 100.0) && ed->getHeight() == juce::roundToInt(kBaseH * want / 100.0),
                  "%s: first size %d x %d, expected %d%%", s.name, ed->getWidth(), ed->getHeight(), want);
            CHECK(juce::String(s.name) == "tiny" || (ed->getWidth() <= s.w && ed->getHeight() + WindowSize::kHostBars <= s.h), "%s: does not fit", s.name);
            auto* z = zoomBox(*ed);
            CHECK(z != nullptr && z->getText() == "ZOOM " + juce::String(want) + "%", "%s: the ZOOM box names the size", s.name);
        }
        CHECK(!p.getWindowFile().existsAsFile(), "%s: opening and closing alone remembers nothing", s.name);
    }

    WT8AudioProcessor p;
    useEmptyPresetFolder(p);
    fillProject(p);
    juce::MemoryBlock before, after;
    p.getStateInformation(before);
    auto open = [&p] { return std::unique_ptr<juce::AudioProcessorEditor>(p.createEditor()); };
    { // every menu size is applied and comes back on reopening, whatever the screen
        for (int want : WindowSize::kZooms)
        {
            {
                auto ed = open();
                zoomBox(*ed)->setSelectedId(want, juce::sendNotificationSync);
                if (want == 100) { zoomBox(*ed)->setSelectedId(60, juce::sendNotificationSync); zoomBox(*ed)->setSelectedId(100, juce::sendNotificationSync); }
                CHECK(ed->getWidth() == juce::roundToInt(kBaseW * want / 100.0), "menu %d%%: width %d", want, ed->getWidth());
            }
            p.setScreenArea({0, 0, 1280, 705});
            auto ed = open();
            CHECK(ed->getWidth() == juce::roundToInt(kBaseW * want / 100.0) && zoomBox(*ed)->getSelectedId() == want,
                  "%d%% is remembered (reopened %d wide)", want, ed->getWidth());
            p.setScreenArea({0, 0, 2560, 1400});
        }
    }
    { // the drag corner: still there, still resizes, and its size is remembered; a click alone changes nothing
        p.getWindowFile().deleteFile();
        p.setScreenArea({0, 0, 1440, 805});
        int dragged = 0;
        {
            auto ed = open();
            const int first = ed->getWidth();
            CHECK(dragCorner(*ed, 0, 0) && ed->getWidth() == first && !p.getWindowFile().existsAsFile(), "a click on the corner");
            CHECK(dragCorner(*ed, 67, 80) && ed->getWidth() > first, "the corner drags (%d to %d)", first, ed->getWidth());
            dragged = ed->getWidth();
            CHECK(p.getWindowFile().existsAsFile(), "a drag is remembered");
        }
        auto ed = open();
        CHECK(std::abs(ed->getWidth() - dragged) <= 1, "dragged size comes back (%d, was %d)", ed->getWidth(), dragged);
        CHECK(zoomBox(*ed)->getText().startsWith("ZOOM "), "the box names a dragged size");
        dragCorner(*ed, -2000, -2000);
        CHECK(ed->getWidth() == juce::roundToInt(kBaseW * 0.6), "the corner stops at 60%% (%d)", ed->getWidth());
        dragCorner(*ed, 4000, 4000);
        CHECK(ed->getWidth() == juce::roundToInt(kBaseW * 1.5), "the corner stops at 150%% (%d)", ed->getWidth());
    }
    { // a damaged file falls back to the fitting size
        p.getWindowFile().replaceWithText("not a window file");
        auto ed = open();
        CHECK(ed->getWidth() == juce::roundToInt(kBaseW * (WT8_MIDI_FX ? 1.0 : 0.7)), "damaged file: %d wide", ed->getWidth());
    }
    p.getStateInformation(after);
    CHECK(before == after, "changing the window size changes nothing in the saved project");
    CHECK(WT8AudioProcessor().getWindowFile().getFullPathName().replaceCharacter('\\', '/').endsWith(
              juce::String("particledots/") + (WT8_MIDI_FX ? "dotriaconta-tone" : "ipmohc") + "/window.xml"), "where the size is kept");
}

// ------------------------------------------------------------------------------------------------ pictures of the window

struct View
{
    const char* name;
    const char* lane = "PITCH";
    const char* view = "GRID";
    int page = 0, hover = 0, width = 0;
    bool chance = false, rec = false, queued = false, chain = false, copy = false, userTable = false, preset = false;
};

static juce::TextButton* findButton(juce::Component& root, const juce::String& text, int group = -1)
{
    juce::TextButton* found = nullptr;
    walk(root, [&](juce::Component& c) {
        if (auto* b = dynamic_cast<juce::TextButton*>(&c))
            if (b->getButtonText() == text && (group < 0 || b->getRadioGroupId() == group)) found = b;
    });
    return found;
}

static std::unique_ptr<juce::AudioProcessorEditor> openView(WT8AudioProcessor& p, const View& v)
{
    useEmptyPresetFolder(p);
    p.prepareToPlay(48000.0, 512);
    setParam(p, "table", 3); setParam(p, "cycle", 8); setParam(p, "octave", 1); setParam(p, "cutoff", 0.7f); setParam(p, "pan", 0.3f);
    auto& q = p.sequencer();
    for (int n : {60, 64, 67, 72}) q.recordNote(n, 100);
    q.addRest();
    for (int n : {65, 62, 59, 55, 57, 60, 64}) q.recordNote(n, 90);
    for (int i = 12; i < 20; ++i) q.recordNote(55 + (i * 7) % 19, 90);
    for (int i = 0; i < 20; ++i) q.setProb(i, i % 4 == 0 ? 100 : 100 - (i * 7) % 70);
    for (int i : {0, 4, 8, 12}) q.setRatchet(i, i == 0 ? 3 : (i == 4 ? 2 : (i == 8 ? 4 : 8)));
    q.setStepGate(2, 80); q.setStepGate(6, 25); q.setStepGate(9, 100);
    for (int i : {1, 3, 6, 10}) q.toggleAccent(i);
    q.setOctChance(5, 40); q.setOctChance(7, 100); q.setOctChance(11, 15);
    q.setCondition(3, 1, 3); q.setCondition(7, 2, 4); q.setCondition(9, 3, 8);
    setParam(p, "seq_dir", v.chance ? 10.0f : 2.0f); setParam(p, "seq_loop", 18); setParam(p, "seq_swing", 66.7f);
    setParam(p, "seq_accent", 0.5f); setParam(p, "seq_octmode", 2); setParam(p, "seq_scale", 6); setParam(p, "seq_root", 9);
    setParam(p, "seq_xpose", 1);
    p.setSeqTranspose(2);
    p.copyPatternSlot(0, 2); p.copyPatternSlot(0, 5);
    setParam(p, "seq_play", 1);
    juce::AudioBuffer<float> b(WT8_MIDI_FX ? 0 : 2, 512);
    juce::MidiBuffer m;
    for (int i = 0; i < 26; ++i) { m.clear(); p.processBlock(b, m); }
    if (v.queued) { p.setSlotAtLoopEnd(true); p.requestPatternSlot(5); }
    if (v.chain) p.setChain(true);
    if (v.rec) p.setSeqRecording(true);
    if (v.userTable && !WT8_MIDI_FX)
    {
        auto wav = scratchDir().getChildFile("My long wavetable name.wav");
        wav.deleteFile();
        juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatWriter> w(format.createWriterFor(new juce::FileOutputStream(wav), 48000.0, 1, 16, {}, 0));
        juce::AudioBuffer<float> tone(1, 2048 * 8);
        for (int i = 0; i < tone.getNumSamples(); ++i)
            tone.setSample(0, i, 0.8f * std::sin(6.2831853f * (float) (i % 2048) * (1.0f + (float) (i / 2048)) / 2048.0f));
        w->writeFromAudioSampleBuffer(tone, 0, tone.getNumSamples());
        w.reset();
        juce::String msg;
        p.loadUserTable(2, wav, msg);
    }
    if (v.preset && !WT8_MIDI_FX) { p.loadStarterPreset(0); setParam(p, "cutoff", 0.33f); } // "* Starter 01": changed since it was loaded
    p.setUiView(juce::String(v.view) == "GRID" ? 0 : juce::String(v.view) == "RING" ? 1 : 2);

    std::unique_ptr<juce::AudioProcessorEditor> ed(p.createEditor());
    const int width = v.width > 0 ? v.width : kBaseW;
    ed->setSize(width, juce::roundToInt((double) width * kBaseH / kBaseW));
    if (auto* lane = findButton(*ed, v.lane, 1001)) lane->setToggleState(true, juce::sendNotificationSync);
    walk(*ed, [&](juce::Component& c) {
        if (auto* grid = dynamic_cast<StepGrid*>(&c)) { grid->setPage(v.page); grid->setHover(v.hover - 1); }
    });
    if (v.copy) if (auto* c = findButton(*ed, "COPY")) c->setToggleState(true, juce::sendNotificationSync);
    if (v.chance) if (auto* c = findButton(*ed, "CHANCE")) c->setToggleState(true, juce::sendNotificationSync);
    return ed;
}

static std::vector<View> allViews()
{
    std::vector<View> v;
    v.push_back({"01-grid-pitch"});
    for (const char* lane : {"PROB", "RATCH", "GATE", "ACCENT", "OCT", "COND"})
    {
        View x{"02-grid"}; x.lane = lane; v.push_back(x);
    }
    { View x{"03-ring-page1-pitch"}; x.view = "RING"; x.hover = 3; v.push_back(x); }
    { View x{"04-ring-page2-prob"}; x.view = "RING"; x.lane = "PROB"; x.page = 1; x.hover = 19; v.push_back(x); }
    { View x{"05-2rings-pitch"}; x.view = "2 RINGS"; x.hover = 3; v.push_back(x); }
    { View x{"06-2rings-gate"}; x.view = "2 RINGS"; x.lane = "GATE"; x.hover = 12; v.push_back(x); }
    { View x{"07-chance-popover"}; x.chance = true; x.view = "2 RINGS"; v.push_back(x); }
    { View x{"08-rec-chain-waiting-slot"}; x.rec = true; x.queued = true; x.chain = true; v.push_back(x); }
    { View x{"09-copy-armed"}; x.copy = true; v.push_back(x); }
    { View x{"10-own-wavetable"}; x.userTable = true; v.push_back(x); }
    { View x{"11-smallest"}; x.width = kBaseW * 3 / 4; v.push_back(x); }
    { View x{"12-largest"}; x.width = kBaseW * 3 / 2; v.push_back(x); }
    { View x{"13-smallest-chance"}; x.width = kBaseW * 3 / 4; x.chance = true; v.push_back(x); }
    { View x{"14-changed-preset"}; x.preset = true; v.push_back(x); }
    { View x{"15-zoom-60"}; x.width = kBaseW * 3 / 5; v.push_back(x); }
    { View x{"16-zoom-60-chance"}; x.width = kBaseW * 3 / 5; x.chance = true; x.view = "2 RINGS"; v.push_back(x); }
    return v;
}

static void writeSnapshots(const juce::File& dir)
{
    dir.createDirectory();
    for (const auto& v : allViews())
    {
        if (WT8_MIDI_FX && (v.userTable || v.preset)) continue;
        WT8AudioProcessor p;
        auto ed = openView(p, v);
        const auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
        juce::String name = juce::String(flavour()) + "-" + v.name;
        if (juce::String(v.name) == "02-grid") name << "-" << juce::String(v.lane).toLowerCase();
        auto f = dir.getChildFile(name + ".png");
        f.deleteFile();
        juce::FileOutputStream out(f);
        juce::PNGImageFormat().writeImageToStream(img, out);
    }
}

// ------------------------------------------------------------------------------------------------ 5. layout and words

static bool isControl(juce::Component& c)
{
    return dynamic_cast<juce::Slider*>(&c) || dynamic_cast<juce::Button*>(&c) || dynamic_cast<juce::ComboBox*>(&c)
        || dynamic_cast<juce::Label*>(&c) || dynamic_cast<StepGrid*>(&c) || dynamic_cast<TableView*>(&c);
}

static juce::String describeControl(juce::Component& c)
{
    juce::String what = "part";
    if (auto* b = dynamic_cast<juce::Button*>(&c)) what = "button " + b->getButtonText();
    else if (auto* l = dynamic_cast<juce::Label*>(&c)) what = "text " + l->getText();
    else if (c.getComponentID().isNotEmpty()) what = c.getComponentID();
    else if (dynamic_cast<StepGrid*>(&c)) what = "steps";
    else if (dynamic_cast<TableView*>(&c)) what = "table picture";
    return what + " " + c.getBounds().toString();
}

static void checkLayout(juce::Component& parent, const juce::String& where)
{
    std::vector<juce::Component*> v;
    for (auto* c : parent.getChildren())
        if (c->isVisible() && isControl(*c)) v.push_back(c);
    for (size_t i = 0; i < v.size(); ++i)
    {
        CHECK(!v[i]->getBounds().isEmpty() && parent.getLocalBounds().contains(v[i]->getBounds()),
              "%s: %s is not inside its area", where.toRawUTF8(), describeControl(*v[i]).toRawUTF8());
        for (size_t j = i + 1; j < v.size(); ++j)
            CHECK(!v[i]->getBounds().intersects(v[j]->getBounds()), "%s: %s overlaps %s", where.toRawUTF8(),
                  describeControl(*v[i]).toRawUTF8(), describeControl(*v[j]).toRawUTF8());
    }
    for (auto* c : parent.getChildren())
        if (c->isVisible() && !isControl(*c)) checkLayout(*c, where);
}

static void checkWords(juce::Component& c, const juce::String& where)
{
    if (!c.isVisible()) return;
    if (auto* b = dynamic_cast<juce::TextButton*>(&c))
    {
        if (auto* laf = dynamic_cast<IpmohcLookAndFeel*>(&b->getLookAndFeel()); laf != nullptr && dynamic_cast<SlotButton*>(b) == nullptr)
        {
            const float w = PdStyle::widthOf(b->getButtonText(), laf->getTextButtonFont(*b, b->getHeight()));
            CHECK(w <= laf->buttonTextRoom(*b) + 0.5f, "%s: \"%s\" does not fit its button (%.1f > %.1f)", where.toRawUTF8(),
                  b->getButtonText().toRawUTF8(), w, laf->buttonTextRoom(*b));
        }
        return;
    }
    if (auto* box = dynamic_cast<juce::ComboBox*>(&c))
    {
        const float s = dynamic_cast<IpmohcLookAndFeel&>(box->getLookAndFeel()).scale;
        const float room = (float) box->getWidth() - 30.0f * s;
        for (int i = 0; i < box->getNumItems(); ++i)
        {
            const auto item = box->getItemText(i);
            const float w = PdStyle::widthOf(item, PdStyle::fitted(item, room, 11.0f * s, 0.4f * s));
            CHECK(w <= room + 0.5f, "%s: \"%s\" does not fit its list (%.1f > %.1f)", where.toRawUTF8(), item.toRawUTF8(), w, room);
        }
        return;
    }
    if (auto* s = dynamic_cast<juce::Slider*>(&c))
    {
        for (auto* child : s->getChildren())
            if (auto* l = dynamic_cast<juce::Label*>(child))
            {
                const auto f = l->getLookAndFeel().getLabelFont(*l);
                for (double p : {0.0, 0.2, 0.5, 0.8, 1.0})
                {
                    const auto t = s->getTextFromValue(s->proportionOfLengthToValue(p));
                    const float w = PdStyle::widthOf(t, f);
                    CHECK(w <= (float) l->getWidth() - 2.0f, "%s: value \"%s\" does not fit (%.1f > %d)", where.toRawUTF8(), t.toRawUTF8(), w, l->getWidth());
                }
            }
        return;
    }
    if (auto* l = dynamic_cast<juce::Label*>(&c))
    {
        const auto t = l->getText();
        if (!t.startsWith("USER: ") && !t.contains(" x1  >")) // a file name, and the chain order, may be cut short
        {
            const float room = (float) l->getBorderSize().subtractedFrom(l->getLocalBounds()).getWidth();
            const float w = PdStyle::widthOf(t, l->getLookAndFeel().getLabelFont(*l));
            CHECK(w <= room + 0.5f, "%s: \"%s\" does not fit (%.1f > %.1f)", where.toRawUTF8(), t.toRawUTF8(), w, room);
        }
        return;
    }
    for (auto* child : c.getChildren()) checkWords(*child, where);
}

static void testLayout()
{
    std::vector<View> views;
    for (auto& v : allViews())
        if (juce::String(v.name) != "02-grid" || juce::String(v.lane) == "PROB") views.push_back(v);
    for (const float zoom : {0.6f, 0.7f, 0.75f, 0.8f, 0.85f, 0.9f, 1.0f, 1.1f, 1.25f, 1.5f})
        for (auto v : views)
        {
            if (v.width != 0 || (WT8_MIDI_FX && (v.userTable || v.preset))) continue;
            v.width = juce::roundToInt(kBaseW * zoom);
            WT8AudioProcessor p;
            auto ed = openView(p, v);
            const juce::String where = juce::String(v.name) + " at " + juce::String(juce::roundToInt(zoom * 100)) + "%";
            checkLayout(*ed, where);
            checkWords(*ed, where);
            // everything under the header sits inside one section frame
            const auto frames = dynamic_cast<WT8Editor&>(*ed).frameBounds();
            for (auto* c : ed->getChildren())
            {
                if (!c->isVisible() || !isControl(*c) || c->getY() < juce::roundToInt(60 * zoom * (WT8_MIDI_FX ? 0.9f : 1.0f))) continue;
                bool in = false;
                for (auto& f : frames) in = in || f.reduced(1).contains(c->getBounds());
                CHECK(in, "%s: %s is not inside a section frame", where.toRawUTF8(), describeControl(*c).toRawUTF8());
            }
        }
}

// ------------------------------------------------------------------------------------------------ 6. the title, in the drawn pixels

static void testTitle()
{
    for (const float zoom : {0.6f, 0.7f, 0.75f, 0.8f, 0.85f, 0.9f, 1.0f, 1.1f, 1.25f, 1.5f})
    {
        WT8AudioProcessor p;
        View v{"title"};
        v.width = juce::roundToInt(kBaseW * zoom);
        auto ed = openView(p, v);
        const auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.0f);
        const auto h = PdStyle::header(WT8_MIDI_FX != 0);
        const float s = (float) ed->getWidth() / (float) kBaseW;
        auto lit = [&](float fromX, float toX) { // pixels that are not the black panel, in the title's row
            int n = 0;
            for (int x = juce::roundToInt(std::ceil(fromX * s)); x < juce::roundToInt(std::floor(toX * s)); ++x)
                for (int y = juce::roundToInt((h.y - 11.0f) * s); y < juce::roundToInt((h.y + 9.0f) * s); ++y)
                    if (img.getPixelAt(x, y).getRed() > 60) ++n;
            return n;
        };
        const int pc = juce::roundToInt(zoom * 100);
        CHECK(h.brandRight + 8.0f < h.lineLeft - 2.0f, "the left ornament line runs into PARTICLEDOTS");
        CHECK(lit(h.brandRight + 3.0f, h.lineLeft - 3.0f) == 0, "%d%%: something drawn between PARTICLEDOTS and the line", pc);
        CHECK(lit(h.titleLeft - 9.0f, h.titleLeft - 2.0f) == 0, "%d%%: the title touches the left ornament", pc);
        CHECK(lit(h.titleRight + 2.0f, h.titleRight + 9.0f) == 0, "%d%%: the title touches the right ornament", pc);
        CHECK(lit(h.titleLeft - 1.0f, h.titleLeft + 8.0f) > 0 && lit(h.titleRight - 8.0f, h.titleRight + 1.0f) > 0,
              "%d%%: the title is not where it was measured", pc);
        CHECK(h.lineRight + 6.0f < (float) kBaseW - 18.0f - 96.0f && lit(h.lineRight + 3.0f, (float) kBaseW - 18.0f - 96.0f - 3.0f) == 0,
              "%d%%: the right ornament line runs into ZOOM", pc);
        CHECK(lit(h.lineLeft, h.titleLeft - 13.0f) > 0 && lit(h.titleRight + 13.0f, h.lineRight) > 0, "%d%%: ornament lines missing", pc);
    }
}

// ------------------------------------------------------------------------------------------------ 7. drawing cost

static double paintMs(juce::Component& c, juce::Rectangle<int> clip, int times)
{
    juce::Image img(juce::Image::ARGB, c.getWidth(), c.getHeight(), true, juce::SoftwareImageType());
    { juce::Graphics g(img); c.paintEntireComponent(g, true); } // fills the backdrop's cache first
    const double t0 = juce::Time::getMillisecondCounterHiRes();
    for (int i = 0; i < times; ++i)
    {
        juce::Graphics g(img);
        g.reduceClipRegion(clip);
        c.paintEntireComponent(g, true);
    }
    return (juce::Time::getMillisecondCounterHiRes() - t0) / times;
}

static void testDrawingCost()
{
    for (const char* view : {"GRID", "2 RINGS"})
    {
        WT8AudioProcessor p;
        View v{"cost"};
        v.view = view;
        auto ed = openView(p, v);
        juce::Component* grid = nullptr;
        for (auto* c : ed->getChildren()) if (dynamic_cast<StepGrid*>(c)) grid = c;
        auto* backdrop = ed->getChildComponent(0);
        juce::Component* knob = nullptr;
        for (auto* c : ed->getChildren()) if (c->getComponentID() == "seq_gate") knob = c;
        const double step = paintMs(*ed, grid->getBounds(), 40), turn = paintMs(*ed, knob->getBounds(), 40);
        backdrop->setBufferedToImage(false);
        const double whole = paintMs(*ed, ed->getLocalBounds(), 20);
        std::printf("drawing (%s, %s): a step %.2f ms, a knob %.2f ms, the whole window %.2f ms\n", flavour(), view, step, turn, whole);
        CHECK(step < 0.75 * whole, "drawing the steps again costs nearly as much as the whole window (%.2f of %.2f ms)", step, whole);
        CHECK(turn < 0.25 * whole, "drawing a knob again costs too much (%.2f of %.2f ms)", turn, whole);
    }
}

// ------------------------------------------------------------------------------------------------

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File golden(WT8_GOLDEN_DIR);
    bool write = false;
    for (int i = 1; i < argc; ++i)
    {
        if (juce::String(argv[i]) == "--write-golden") write = true;
        if (juce::String(argv[i]) == "--snapshot" && i + 1 < argc)
        {
            writeSnapshots(juce::File::getCurrentWorkingDirectory().getChildFile(argv[i + 1]));
            return 0;
        }
    }
    if (write) golden.createDirectory();

    {
        WT8AudioProcessor p;
        useEmptyPresetFolder(p);
        WT8AudioProcessor fresh; // the preset folder as the plugin really chooses it
        compareText(golden.getChildFile(juce::String("control-list-") + flavour() + ".txt"), controlList(fresh), "the control list", write);
        compareText(golden.getChildFile(juce::String("screen-") + flavour() + ".txt"), screenList(p), "the controls on screen", write);
    }
    testControlsDrive();
    testWindowSize();
    testSavedProject(golden, write);
    testPresets(golden, write);
    testLayout();
    testTitle();
    testDrawingCost();

    std::printf("panel checks (%s): %d checks, %d failed\n", flavour(), checks, failures);
    return failures == 0 ? 0 : 1;
}
