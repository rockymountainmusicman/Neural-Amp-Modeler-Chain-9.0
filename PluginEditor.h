#pragma once
#include "PluginProcessor.h"
#include <map>

// Horizontal peak meter (-60 dB .. +6 dB) with peak-hold tick and a 0 dB marker.
class LevelMeter : public juce::Component
{
public:
    explicit LevelMeter (std::atomic<float>& src) : source (src) {}

    void tick()   // called ~30x per second by the editor
    {
        const float peak = source.exchange (0.0f);
        const float db = juce::Decibels::gainToDecibels (peak, -60.0f);
        level = db > level ? db : juce::jmax (db, level - 2.5f);
        if (db >= hold) { hold = db; holdTicks = 45; }
        else if (--holdTicks < 0) hold = juce::jmax (-60.0f, hold - 1.0f);
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        g.setColour (juce::Colour (0xff0e1014));
        g.fillRoundedRectangle (b, 3.0f);

        auto toX = [&] (float db) { return b.getX() + b.getWidth() * juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 66.0f); };
        const float xLevel = toX (level);
        auto fill = [&] (float fromDb, float toDb, juce::Colour c)
        {
            const float x0 = toX (fromDb), x1 = juce::jmin (xLevel, toX (toDb));
            if (x1 > x0) { g.setColour (c); g.fillRect (x0, b.getY(), x1 - x0, b.getHeight()); }
        };
        fill (-60.0f, -12.0f, juce::Colour (0xff3fb950));
        fill (-12.0f,  -3.0f, juce::Colour (0xffd29922));
        fill ( -3.0f,   6.0f, juce::Colour (0xfff85149));

        g.setColour (juce::Colours::white.withAlpha (0.35f));
        g.fillRect (toX (0.0f), b.getY(), 1.0f, b.getHeight());       // 0 dBFS marker
        g.setColour (juce::Colours::white);
        g.fillRect (toX (hold) - 1.0f, b.getY(), 2.0f, b.getHeight()); // peak hold
    }

private:
    std::atomic<float>& source;
    float level = -60.0f, hold = -60.0f;
    int holdTicks = 0;
};

// Rows of one channel's chain. Right-click a slot for bypass / mono-stereo / remove.
class ChainModel : public juce::ListBoxModel
{
public:
    ChainModel (int channelIndex, NamChainProcessor& p, std::function<void()> changed,
                std::function<void (const juce::String&)> sayFn, std::function<void (int, int)> moveByFn)
        : channel (channelIndex), proc (p), onChange (std::move (changed)), say (std::move (sayFn)),
          moveBy (std::move (moveByFn)) {}

    int getNumRows() override { return proc.channels[channel].chain.size(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override;
    juce::var getDragSourceDescription (const juce::SparseSet<int>& rows) override
    {
        return rows.isEmpty() ? juce::var() : juce::var (juce::String (channel) + ":" + juce::String (rows[0]));
    }
    void listBoxItemClicked (int row, const juce::MouseEvent&) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;
    void deleteKeyPressed (int row) override { removeRow (row); }
    void closeWindows() { windows.clear(); }

    juce::ListBox* list = nullptr;

private:
    void removeRow (int row);
    void showEditor (int row);

    int channel;
    NamChainProcessor& proc;
    std::function<void()> onChange;
    std::function<void (const juce::String&)> say;
    std::function<void (int, int)> moveBy;     // (row, +1 / -1)
    std::map<int, std::unique_ptr<juce::DocumentWindow>> windows;
};

// ListBox that accepts slot drops from either channel:
// same channel = move, other channel = copy. Callback: (sourceChannel, sourceRow, insertIndex).
class ChainList : public juce::ListBox, public juce::DragAndDropTarget
{
public:
    explicit ChainList (std::function<void (int, int, int)> dropFn) : onDrop (std::move (dropFn)) {}

    static bool parseDrag (const juce::var& d, int& ch, int& row)
    {
        const auto s = d.toString();
        if (! s.containsChar (':')) return false;
        ch  = s.upToFirstOccurrenceOf (":", false, false).getIntValue();
        row = s.fromFirstOccurrenceOf (":", false, false).getIntValue();
        return ch >= 0 && ch < 3 && row >= 0;
    }
    bool isInterestedInDragSource (const SourceDetails& d) override
    {
        int c, r; return parseDrag (d.description, c, r);
    }
    void itemDropped (const SourceDetails& d) override
    {
        int c, r;
        if (! parseDrag (d.description, c, r)) return;
        onDrop (c, r, getInsertionIndexForPosition (d.localPosition.x, d.localPosition.y));
    }

private:
    std::function<void (int, int, int)> onDrop;
};

// One mixer channel strip: chain list + input select + gains + meters + auto gain + mute/solo/phase + pan.
class ChannelPanel : public juce::Component, public juce::DragAndDropTarget
{
public:
    ChannelPanel (NamChainProcessor& p, int idx, const juce::String& title,
                  std::function<void (const juce::String&)> sayFn, std::function<void()> changedFn);
    void paint (juce::Graphics&) override;
    void resized() override;
    void tick();
    void refresh();
    void closeEditors() { model.closeWindows(); }
    // Replace this channel's chain with copies of channel 'srcChannel's chain. Returns false on failure.
    bool replaceWithCopyOf (int srcChannel);

    bool isInterestedInDragSource (const SourceDetails& d) override
    {
        int c, r; return ChainList::parseDrag (d.description, c, r);
    }
    void itemDropped (const SourceDetails& d) override
    {
        int c, r;
        if (ChainList::parseDrag (d.description, c, r)) dropSlot (c, r, -1);
    }

private:
    void dropSlot (int srcChannel, int srcRow, int insertIndex);
    void moveBy (int row, int delta);
    void addNam();
    void addIr();
    void addVst3();
    void updateMonoText();
    void moveSlot (int from, int to);

    NamChainProcessor& proc;
    int index;
    std::function<void (const juce::String&)> say;
    std::function<void()> onChanged;

    ChainModel model;
    ChainList list;
    LevelMeter inMeter, outMeter;

    juce::Label titleLabel, inLabel, outLabel, panLabel, autoLabel, gateLabel;
    juce::Slider gateSlider, relSlider;
    juce::TextButton monoBtn { "New VST3: Mono" };
    bool isBus = false;
    juce::TextButton nam { "+ NAM" }, ir { "+ IR" }, vst { "+ VST3" }, clearBtn { "Clear" };
    juce::ToggleButton autoButton { "Auto gain" };
    juce::TextButton muteButton { "M" }, soloButton { "S" }, phaseButton { "P" };
    juce::Slider inSlider, outSlider, panSlider;
    juce::ComboBox srcBox;

    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> inAtt, outAtt, panAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> autoAtt, muteAtt, soloAtt, phaseAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> srcAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> gateAtt, relAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> monoAtt;
    std::unique_ptr<juce::FileChooser> chooser;
};

// Chromatic tuner strip: detects the pitch of a chosen raw input (YIN algorithm) and shows note + cents.
class TunerPanel : public juce::Component
{
public:
    explicit TunerPanel (NamChainProcessor& p);
    void paint (juce::Graphics&) override;
    void resized() override;
    void tick();                         // called ~30x per second by the editor while visible

private:
    static float detectPitch (const float* x, int n, double sr, float& clarity);

    NamChainProcessor& proc;
    std::vector<float> samples;
    juce::ComboBox srcBox;
    juce::Slider refSlider;
    juce::Label refLabel;
    juce::ToggleButton muteBox { "Mute output" };

    bool hasPitch = false;
    int noteIndex = 0, octave = 4, missCount = 0, tickCount = 0;
    float freq = 0.0f, cents = 0.0f, shownCents = 0.0f;
};

class NamChainEditor : public juce::AudioProcessorEditor,
                       public juce::DragAndDropContainer,
                       private juce::Timer
{
public:
    explicit NamChainEditor (NamChainProcessor&);
    ~NamChainEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    void timerCallback() override;
    void toggleFullScreen();
    void clearAll();
    void say (const juce::String& s) { status.setText (s, juce::dontSendNotification); }
    void refreshAll();
    void rescanPlugins();
    void saveRig();
    void loadRig();

    NamChainProcessor& proc;
    ChannelPanel panelA, panelB, panelBus;
    TunerPanel tuner;
    LevelMeter masterMeterL, masterMeterR;

    juce::TextButton rescan { "Rescan VST3" }, save { "Save rig" }, load { "Load rig" };
    juce::TextButton tunerBtn { "Tuner" }, copyAB { "Copy A > B" }, copyBA { "Copy B > A" };
    juce::TextButton fullBtn { "Full screen" }, clearAllBtn { "Clear all" };
    juce::ToggleButton openEmptyBtn { "Open empty" };
    bool isFull = false;
    int savedW = 0, savedH = 0;
    juce::Label status, masterLabel, osLabel, mLabel, rLabel;
    juce::Slider masterSlider;
    juce::ComboBox osBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> masterAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> osAtt;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<juce::Thread> scanThread;
};
