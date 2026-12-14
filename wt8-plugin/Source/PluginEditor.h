#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "RingLayout.h"
#include "Style.h"
#include "WindowSize.h"
#include <functional>
#include <memory>
#include <vector>

// The "gold sections" look (see Style.h). Pure JUCE drawing; the only assets are the two fonts.
class IpmohcLookAndFeel : public juce::LookAndFeel_V4
{
  public:
    IpmohcLookAndFeel();
    void drawRotarySlider(juce::Graphics&, int x, int y, int w, int h, float sliderPos,
                          float startAngle, float endAngle, juce::Slider&) override;
    juce::Font getLabelFont(juce::Label&) override;
    juce::Font getTextButtonFont(juce::TextButton&, int buttonHeight) override;
    juce::Font getComboBoxFont(juce::ComboBox&) override;
    juce::Font getPopupMenuFont() override { return PdStyle::font(13.0f); }
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText(juce::Graphics&, juce::TextButton&, bool over, bool down) override;
    float buttonTextRoom(const juce::Button&) const;
    float scale = 1.0f; // window size / default size, set by the editor's resized()
    // v0.15: JUCE reserves a fixed 30 px for the arrow, so at the small window sizes (boxes < 50 px) almost no room was left for the text
    void drawComboBox(juce::Graphics&, int width, int height, bool isButtonDown, int buttonX, int buttonY,
                      int buttonW, int buttonH, juce::ComboBox&) override;
    void positionComboBoxText(juce::ComboBox&, juce::Label&) override;
    void drawComboBoxTextWhenNothingSelected(juce::Graphics&, juce::ComboBox&, juce::Label&) override; // "PRESET"

  private:
    juce::SharedResourcePointer<PdStyle::Faces> faces_; // keeps the two fonts loaded while a window is open
};

// 32 clickable steps (2 rows of 16, or since v0.7 optionally one ring of 16 per page, or two rings side by side) with seven lanes.
// Which lane is shown and edited is chosen with the EDIT buttons:
//   PITCH:  click = note/rest, drag up/down or mouse wheel = pitch (in scale steps when a scale is set).
//   PROB:   drag up/down or wheel = that step's probability, double-click = back to 100%.
//   RATCH:  drag up/down or wheel = number of repeats (1-8), double-click = 1.
//   GATE:   drag up/down or wheel = that step's own gate, double-click = follow the GATE knob again.
//   ACCENT: click = accent on/off.
//   OCT:    drag up/down or wheel = chance (0-100 %) that the step jumps by the OCT JUMP setting, double-click = 0.
//   COND:   drag up/down or wheel = trigger condition ("pass 2 of every 3"), double-click = ALL (every pass).
class StepGrid : public juce::Component
{
  public:
    enum class Lane { Pitch, Prob, Ratchet, Gate, Accent, Oct, Cond };

    /** GRID = the 2 x 16 cells. RING (v0.7) = the same steps on one ring of 16 (page 1-16 / 17-32). 2 RINGS (v0.7) = all 32 steps
        on two rings side by side as a figure-eight (see RingLayout.h: 1-9 and 26-32 on the left ring, 10-25 on the right).
        In the ring views each step's value for the chosen lane is the fill level of its button, and the exact value of the step
        under the mouse is written in the middle of its ring. Display only: click / vertical drag / wheel / double-click edit the
        same things in every view, and switching views does not change the pattern. */
    enum class View { Grid, Ring, TwoRings };

    explicit StepGrid(StepSequencer& s);
    void refresh(); // pulls the pattern from the sequencer, repaints if anything changed
    void setLane(Lane l) { if (l != lane_) { lane_ = l; repaint(); } }
    void setView(View v);
    void setScale(int scale, int root) { scale_ = scale; root_ = root; } // scale -1 = off: pitch editing is chromatic
    void setGlobalGate(float g) { if (g != globalGate_) { globalGate_ = g; if (lane_ == Lane::Gate) repaint(); } } // 0.05..1, the GATE knob
    void setLoopLength(int n) { if (n != loopLen_) { loopLen_ = n; if (view_ != View::Grid) repaint(); } } // the LOOP knob (0 = whole pattern)
    void setPage(int p);     // ring view: 0 = steps 1-16, 1 = steps 17-32
    void setHover(int step); // the step the readout in the middle of its ring describes (-1 = none). The mouse sets it itself; editor_snapshot sets it too
    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

  private:
    static constexpr int kRingSlots = 16;
    struct RingGeometry { juce::Point<float> centre; float outerR, buttonR, trackR; };
    int numRings() const { return view_ == View::TwoRings ? 2 : 1; }
    RingGeometry makeGeometry(juce::Point<float> centre, float outerR) const;
    RingGeometry singleGeometry() const;                 // the one big ring of the RING view (also where its page buttons are placed)
    RingGeometry ringGeometry(int ring) const;           // RING view: ring 0 only; 2 RINGS view: 0 = left, 1 = right
    juce::Point<float> ringSlotCentre(int ring, int slot) const;
    int slotToStep(int ring, int slot) const;            // the step a slot shows in the current view
    bool stepToSlot(int step, int& ring, int& slot) const; // where a step is shown; false when it is not on screen (RING view, other page)
    void paintGrid(juce::Graphics&);
    void paintRing(juce::Graphics&);
    void paintRingReadout(juce::Graphics&, int ring);
    /** What a lane shows for one step: its text, the bar fill 0..1, whether the value is a non-default one and whether the bar
        is dimmed (a gate that follows the GATE knob). Both views use this, so they always agree. */
    juce::String describe(const SeqStep&, float& fill, bool& bright, bool& dimBar) const;
    int cellAt(juce::Point<int>) const;      // global step index under the point (-1 = none); in the ring view the button under the point
    juce::Rectangle<float> cellBounds(int i) const;
    int effectiveGate(const SeqStep&) const; // the gate % the step really uses (its own, or the GATE knob's)
    int laneValue(const SeqStep&) const;     // the number a drag starts from in the current lane
    void setLaneValue(int index, int value); // writes `value` into the current lane (no-op for PITCH / ACCENT)
    static const char* laneName(Lane);

    StepSequencer& seq_;
    SeqStep steps_[StepSequencer::kMaxSteps];
    int len_ = 0, playing_ = -1;
    int dragIdx_ = -1, dragStartY_ = 0, dragStartValue_ = 0;
    bool dragged_ = false;
    Lane lane_ = Lane::Pitch;
    View view_ = View::Grid;
    int scale_ = -1, root_ = 0;
    float globalGate_ = 0.5f;
    int loopLen_ = 0;  // 0 = whole pattern; the ring view dims the steps beyond the loop
    int page_ = 0;     // ring view page
    int hover_ = -1;
    juce::TextButton page1Btn_{"1-16"}, page2Btn_{"17-32"};
};

/** v0.9: one of the 16 pattern-slot buttons. The lit one is the slot the sequencer plays; a small dot under the number
    means the slot holds a pattern. (State is set by the editor's timer from the processor, never by clicking: a click only asks
    the processor to switch.) */
class SlotButton : public juce::TextButton
{
  public:
    SlotButton() = default;
    void paintButton(juce::Graphics&, bool isMouseOverButton, bool isButtonDown) override;
    bool filled = false;
    bool queued = false; // v0.13: this slot is waiting for the end of the loop (outlined)
};

/** The preset box. JUCE only reports a pick that changes the selection, so opening the list first clears the shown selection:
    picking the preset that is already current (the one marked as modified) then loads it again, which is how changes made
    since it was loaded are undone. The editor's timer puts the selection back if the list is closed without a pick. */
class PresetCombo : public juce::ComboBox
{
  public:
    std::function<void()> onOpen;
    void showPopup() override { if (onOpen) onOpen(); juce::ComboBox::showPopup(); }
};

/** v0.12: draws a wavetable (33 frames x 2048 samples): the frame at the FRAME knob large, and all 33 frames as an offset stack
    (frame 0 in front) with the current one lit. Display only; no mouse handling. */
class TableView : public juce::Component
{
public:
    void setTable(const std::vector<float>& t) { table_ = t; repaint(); }
    void setFrame(int f) { if (f != frame_) { frame_ = f; repaint(); } }
    void paint(juce::Graphics& g) override;
private:
    std::vector<float> table_;
    int frame_ = 0;
};

// v0.29: the small pop-over that holds the controls of the "Chance mix" direction (six weights, shortest / longest run).
// It only draws its own background; the knobs are children placed by WT8Editor::resized().
class ChancePanel : public juce::Component
{
  public:
    void paint(juce::Graphics&) override;
    juce::Rectangle<int> dividerBounds; // thin line between the weights and the run lengths
    float scale = 1.0f;
};

class WT8Editor : public juce::AudioProcessorEditor, private juce::Timer
{
  public:
    explicit WT8Editor(WT8AudioProcessor&);
    ~WT8Editor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    std::vector<juce::Rectangle<int>> frameBounds() const; // the section frames as laid out (for tests/panel_check.cpp)

  private:
    void timerCallback() override;
    void applyZoom(double zoom);    // sets the window to that share of its design size
    void showZoomInMenu();          // the ZOOM box names the size the window has now, also after a drag
    enum class Kind { Int, Octave, Pitch, Percent, Pan, Decibels, LoopLength, Seed, Swing };

    struct Knob
    {
        juce::Slider slider;
        juce::Label name;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attach;
    };

    struct Group
    {
        juce::String title;
        std::vector<Knob*> knobs;
        juce::Rectangle<int> bounds; // filled in by resized()
        int extraCells = 0;          // v0.12: room (in knob widths) kept free at the right of the group, for the table picture
        bool centre = false;         // v0.27: no box under the dials in this group: centre name / value / dial vertically instead of leaving an empty band at the bottom
    };

    // Presets (sound settings, chosen from the header): INIT, the compiled-in STARTER presets (v0.9) and the user's files (v0.8).
    // Combo item ids: 1 = INIT, 100.. = starter presets, 200.. = files in the preset folder (index into presetNames_).
    static constexpr int kInitId = 1, kStarterId0 = 100, kUserId0 = 200;
    void refreshPresetList();                  // rebuilds the items from the folder (and the starter list), then refreshPresetBox()
    void refreshPresetBox();                   // selection and the "modified" marker, from what the processor says is current
    juce::String presetItemText(int id) const; // the item's own text, without the modified marker
    void stepPreset(int dir);
    void promptSavePreset();
    void savePresetAs(const juce::String& name);

    // v0.10 user wavetables: LOAD puts a .wav into the table slot the WAVETABLE knob points at, RESET brings the built-in one back
    void refreshTableControls();
    void loadTableFromFile();
    juce::TextButton loadTableBtn_{"LOAD"}, resetTableBtn_{"RESET"};
    // v0.12: a picture of the table in the selected slot: the frame at the FRAME knob, and all 33 frames as a stack
    TableView tableView_;
    int shownTableSlot_ = -1, shownTableRevision_ = -1, shownTableFrame_ = -1;
    int shownView_ = -1;                 // v0.18: which step view the editor shows (0 grid, 1 ring, 2 two rings), see syncViewFromProcessor()
    void syncViewFromProcessor();
    Knob* tableKnob_ = nullptr;
    Knob* lfoKnobs_[4] = {nullptr, nullptr, nullptr, nullptr}; // v0.17: pitch depth, pitch rate, filter depth, filter rate (shape boxes sit under them)
    juce::ComboBox pitchShapeBox_, filterShapeBox_;
    juce::ComboBox pitchSyncBox_, filterSyncBox_; // v0.24: tempo-synced LFO rate (under the shape boxes)
    Knob* filterKnobs_[2] = {nullptr, nullptr};  // v0.19: cutoff, resonance (the TYPE box sits under them)
    juce::ComboBox filterTypeBox_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> filterTypeAtt_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> pitchShapeAtt_, filterShapeAtt_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> pitchSyncAtt_, filterSyncAtt_;
    juce::String shownTableLabel_;
    std::unique_ptr<juce::FileChooser> tableChooser_;

    // v0.9 pattern slots (row E): 16 buttons choose the slot, COPY then a slot copies the current pattern into that slot
    void refreshSlotButtons();
    void onSlotClicked(int slot);
    void copyCurrentSlotTo(int target);
    void setCopyMode(bool on);

    Knob& addKnob(const juce::String& paramId, const juce::String& label, Kind kind, bool bipolar = false);
    void addGroup(const juce::String& title, std::initializer_list<Knob*> knobs);
    void styleKnobValue(Knob& k, int boxW, float scale);

    WT8AudioProcessor& proc_;
    IpmohcLookAndFeel laf_;
    WindowSize::Corner corner_; // the drag corner's limits
    juce::ComboBox zoomBox_;    // ZOOM, top right

    // the fixed artwork (title, frames, flow lines), kept as an image so that live parts repaint cheaply
    struct Backdrop : public juce::Component
    {
        explicit Backdrop(WT8Editor& e) : editor(e) { setOpaque(true); setBufferedToImage(true); setInterceptsMouseClicks(false, false); }
        void paint(juce::Graphics& g) override { editor.paintBackdrop(g); }
        WT8Editor& editor;
    };
    Backdrop backdrop_{*this};
    void paintBackdrop(juce::Graphics&);
    void paintFlowLines(juce::Graphics&, float scale);

    std::vector<std::unique_ptr<Knob>> knobs_;
    std::vector<Group> row1_, row2_;

    // sequencer strip
    StepGrid grid_;
    juce::TextButton recBtn_{"REC"}, restBtn_{"REST"}, delBtn_{"DEL"}, clearBtn_{"CLEAR"}, randomBtn_{"RANDOM"}, playBtn_{"PLAY"}, muteBtn_{"MUTE"};
    juce::TextButton pitchLaneBtn_{"PITCH"}, probLaneBtn_{"PROB"}, ratchLaneBtn_{"RATCH"}, gateLaneBtn_{"GATE"},
                     accentLaneBtn_{"ACCENT"}, octLaneBtn_{"OCT"}, condLaneBtn_{"COND"}, pendBtn_{"ENDS x2"};
    juce::TextButton gridViewBtn_{"GRID"}, ringViewBtn_{"RING"}, twoRingsViewBtn_{"2 RINGS"}; // v0.7: which view the steps are shown in (v0.18: kept in the processor and saved with the project)
    juce::TextButton xposeBtn_{"MIDI XPOSE"}, xposeResetBtn_{"RESET"};
    // presets (header) and pattern slots (row E)
    PresetCombo presetBox_;
    juce::TextButton presetPrevBtn_{"<"}, presetNextBtn_{">"}, presetSaveBtn_{"SAVE"}, presetFolderBtn_{"FOLDER"};
    juce::StringArray presetNames_;   // the files in the preset folder; combo item id = kUserId0 + index
    std::vector<int> presetIds_;      // the item ids in the order the box lists them (what < and > step through)
    int boxSetId_ = 0;                // the id the editor itself last put in the box; a different one means the user just picked something
    int shownPresetId_ = -1;          // what the box currently shows (0 = nothing), -1 = unknown: refreshPresetBox() redoes it
    bool shownModified_ = false;      // whether the shown item carries the "modified" marker
    juce::Label patLabel_;            // "PATTERN", or "COPY n TO" while COPY is armed
    SlotButton slotBtn_[WT8AudioProcessor::kPatternSlots];
    juce::TextButton copyBtn_{"COPY"};
    // v0.13: RETRIG = back to step 1 (Free sync); AT LOOP END = the slot buttons wait for the end of the loop instead of switching at once
    juce::TextButton retrigBtn_{"RETRIG"}, loopEndBtn_{"AT LOOP END"};
    juce::ComboBox syncBox_, divBox_, dirBox_, scaleBox_, rootBox_, octBox_;
    juce::Label syncLabel_, divLabel_, laneLabel_, dirLabel_, scaleLabel_, rootLabel_, octLabel_, xposeReadout_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> playAtt_, muteAtt_, pendAtt_, xposeAtt_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> syncAtt_, divAtt_, dirAtt_, scaleAtt_, rootAtt_, octAtt_;
    std::vector<Knob*> seqKnobs_; // GATE PROB / LOOP SEED / SWING ACCENT (dotriaconta-tone, v0.29: a strip of three pairs under the panel; IPMOK: 2 columns x 3 rows at the right of the strip)
    // v0.29: "Chance mix" direction. CHANCE opens the pop-over (only while Direction is Chance mix); DONE or CHANCE closes it.
    ChancePanel chancePanel_;
    juce::TextButton chanceBtn_{"CHANCE"}, chanceDoneBtn_{"DONE"};
    std::vector<Knob*> chanceKnobs_; // six weights (FWD BACK PEND PING RAND DRUNK), then SHORTEST and LONGEST run
    juce::Rectangle<int> chanceAnchor_; // where resized() wants the pop-over (top left of the row under DIRECTION)
    void layoutChancePanel();
    void showChancePanel(bool show);
    struct Frame { juce::String title; juce::Rectangle<int> bounds; };
    std::vector<Frame> seqFrames_;
    std::vector<juce::Rectangle<int>> seqDividers_; // v0.15: thin lines between control groups in a sequencer row
    juce::Label rowEditLabel_, rowPlayLabel_;       // v0.15 (six-row layout only): captions for the two new rows
    // v0.16 slot chaining (the CHAIN row): CHAIN on / off, how many passes the playing slot plays, and the order the chain will follow
    juce::Label rowChainLabel_, repeatLabel_, chainOrderLabel_;
    juce::TextButton chainBtn_{"OFF"};
    juce::ComboBox repeatBox_;
    void refreshChainControls();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(WT8Editor)
};
