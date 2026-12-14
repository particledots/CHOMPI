// panel_check: a console program that looks at the plugin's window and saved data without a host. Built twice:
// panel_check (IPMOK) and panel_check_fx (dotriaconta-tone). The build workflow runs both.
//
//   panel_check                   run the checks against the recorded files in tests/golden
//   panel_check --write-golden    record them again (only when a change to controls or saved data is INTENDED)
//   panel_check --snapshot DIR    draw pictures of every view of the window into DIR
//
// What is checked: the control list Logic sees (ids, names, ranges, defaults, choices), the controls on screen (none added,
// removed or renamed; the window's sizes), that each control still drives its setting, and that a project and presets saved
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

// ------------------------------------------------------------------------------------------------ pictures of the window

struct View
{
    const char* name;
    const char* lane = "PITCH";
    const char* view = "GRID";
    int page = 0, hover = 0, width = 0;
    bool chance = false, rec = false, queued = false, chain = false, copy = false, userTable = false;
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
    return v;
}

static void writeSnapshots(const juce::File& dir)
{
    dir.createDirectory();
    for (const auto& v : allViews())
    {
        if (WT8_MIDI_FX && v.userTable) continue;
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
    testSavedProject(golden, write);
    testPresets(golden, write);

    std::printf("panel checks (%s): %d checks, %d failed\n", flavour(), checks, failures);
    return failures == 0 ? 0 : 1;
}
