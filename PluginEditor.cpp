#include "PluginEditor.h"

namespace
{
struct PluginWindow : juce::DocumentWindow
{
    explicit PluginWindow (const juce::String& t) : DocumentWindow (t, juce::Colours::black, closeButton) {}
    void closeButtonPressed() override { setVisible (false); }
};
}

// ===== ChainModel: rows of one channel's chain =====
void ChainModel::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected)
{
    auto* n = proc.chainOf (channel).get (row);
    if (n == nullptr) return;

    g.setColour (selected ? juce::Colour (0xff3a3f4b) : juce::Colour (0xff262a33));
    g.fillRoundedRectangle (2.f, 2.f, (float) w - 4.f, (float) h - 4.f, 6.f);

    const char* tag = n->type() == nc::NodeType::Nam ? "NAM" : n->type() == nc::NodeType::Ir ? "IR"
                    : n->type() == nc::NodeType::Vst3 ? "VST3" : "GAIN";
    juce::String name = n->displayName();
    if (auto* v = dynamic_cast<nc::Vst3Node*> (n)) name += v->isMono() ? "  [mono]" : "  [stereo]";

    g.setColour (juce::Colours::darkorange);
    g.drawText (tag, 12, 0, 46, h, juce::Justification::centredLeft);
    g.setColour (n->bypassed ? juce::Colours::grey : juce::Colours::white);
    g.drawText (name, 62, 0, juce::jmax (20, w - 62 - 190), h, juce::Justification::centredLeft);
    g.setColour (juce::Colours::lightgrey);
    g.drawText (n->bypassed ? "bypassed" : "on", w - 188, 0, 64, h, juce::Justification::centredRight);

    const float by = ((float) h - 20.f) * 0.5f;
    const int count = proc.chainOf (channel).size();
    auto button = [&] (float x, juce::Colour bg, juce::Colour fg, int kind, bool enabled)
    {
        auto r = juce::Rectangle<float> (x, by, 24.f, 20.f);
        g.setColour (enabled ? bg : bg.withAlpha (0.35f));
        g.fillRoundedRectangle (r, 4.f);
        g.setColour (enabled ? fg : fg.withAlpha (0.35f));
        auto c = r.getCentre();
        if (kind == 0)      // up arrow
        {
            juce::Path p; p.addTriangle (c.x, c.y - 5.f, c.x - 5.f, c.y + 4.f, c.x + 5.f, c.y + 4.f); g.fillPath (p);
        }
        else if (kind == 1) // down arrow
        {
            juce::Path p; p.addTriangle (c.x, c.y + 5.f, c.x - 5.f, c.y - 4.f, c.x + 5.f, c.y - 4.f); g.fillPath (p);
        }
        else                // X
        {
            g.drawLine (c.x - 4.f, c.y - 4.f, c.x + 4.f, c.y + 4.f, 2.f);
            g.drawLine (c.x - 4.f, c.y + 4.f, c.x + 4.f, c.y - 4.f, 2.f);
        }
    };
    const juce::Colour grey (0xff3a3f4b), light (0xffd0d4dc);
    button ((float) w - 120.f, grey, light, 0, row > 0);
    button ((float) w - 90.f,  grey, light, 1, row < count - 1);
    button ((float) w - 34.f,  juce::Colour (0xff3a2326), juce::Colour (0xffff7b72), 2, true);
}

void ChainModel::listBoxItemClicked (int row, const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu())
    {
        const int rowWidth = e.eventComponent != nullptr ? e.eventComponent->getWidth() : 0;
        if (rowWidth <= 0) return;
        if (e.x >= rowWidth - 38)
            juce::MessageManager::callAsync ([this, row] { removeRow (row); });
        else if (e.x >= rowWidth - 94 && e.x < rowWidth - 64)
            juce::MessageManager::callAsync ([this, row] { moveBy (row, +1); });
        else if (e.x >= rowWidth - 124 && e.x < rowWidth - 94)
            juce::MessageManager::callAsync ([this, row] { moveBy (row, -1); });
        return;
    }
    auto& chain = proc.chainOf (channel);
    auto* n = chain.get (row);
    if (n == nullptr) return;
    auto* v = dynamic_cast<nc::Vst3Node*> (n);

    juce::PopupMenu m;
    m.addItem (1, n->bypassed ? "Enable" : "Bypass");
    if (v != nullptr)
    {
        m.addItem (2, "Open plugin window", v->plugin().hasEditor());
        m.addItem (3, "Mono insert", true, v->isMono());
        m.addItem (4, "Stereo insert", true, ! v->isMono());
    }
    m.addSeparator();
    m.addItem (6, "Move up", row > 0);
    m.addItem (7, "Move down", row < chain.size() - 1);
    m.addSeparator();
    m.addItem (5, "Remove");

    m.showMenuAsync (juce::PopupMenu::Options(), [this, row] (int r)
    {
        if (r <= 0) return;
        auto& ch = proc.chainOf (channel);
        auto* node = ch.get (row);              // look the slot up again: it may have changed meanwhile
        if (node == nullptr) return;

        if (r == 1)      { node->bypassed = ! node->bypassed.load(); if (list != nullptr) list->repaint(); }
        else if (r == 2) showEditor (row);
        else if (r == 3 || r == 4)
        {
            if (auto* vv = dynamic_cast<nc::Vst3Node*> (node))
            {
                bool ok = true;
                ch.runLocked ([&] { ok = vv->setMono (r == 3); });
                if (! ok) say (vv->displayName() + " does not support that channel layout");
                if (list != nullptr) list->repaint();
                onChange();
            }
        }
        else if (r == 5) removeRow (row);
        else if (r == 6) moveBy (row, -1);
        else if (r == 7) moveBy (row, +1);
    });
}

void ChainModel::listBoxItemDoubleClicked (int row, const juce::MouseEvent&)
{
    auto* n = proc.chainOf (channel).get (row);
    if (n == nullptr) return;
    if (dynamic_cast<nc::Vst3Node*> (n) != nullptr) showEditor (row);
    else { n->bypassed = ! n->bypassed.load(); if (list != nullptr) list->repaint(); }
}

void ChainModel::removeRow (int row)
{
    windows.clear();                      // plugin windows must go before the plugin does
    proc.chainOf (channel).remove (row);
    onChange();
}

void ChainModel::showEditor (int row)
{
    auto* v = dynamic_cast<nc::Vst3Node*> (proc.chainOf (channel).get (row));
    if (v == nullptr || ! v->plugin().hasEditor()) return;

    windows.erase (row);
    auto win = std::make_unique<PluginWindow> (v->displayName());
    win->setContentOwned (v->plugin().createEditorIfNeeded(), true);
    win->setUsingNativeTitleBar (true);
    win->setVisible (true);
    windows[row] = std::move (win);
}

// ===== ChannelPanel =====
ChannelPanel::ChannelPanel (NamChainProcessor& p, int idx, const juce::String& title,
                            std::function<void (const juce::String&)> sayFn, std::function<void()> changedFn)
    : proc (p), index (idx), say (std::move (sayFn)), onChanged (std::move (changedFn)),
      model (idx, p, [this] { onChanged(); }, [this] (const juce::String& s) { say (s); },
             [this] (int row, int delta) { moveBy (row, delta); }),
      list ([this] (int srcCh, int srcRow, int insertIdx) { dropSlot (srcCh, srcRow, insertIdx); }),
      inMeter (p.channels[juce::jmin (idx, 1)].inPeak), outMeter (p.channels[juce::jmin (idx, 1)].outPeak)
{
    isBus = idx >= 2;
    const juce::String prefix = idx == 0 ? "a_" : "b_";

    titleLabel.setText (title, juce::dontSendNotification);
    inLabel.setText ("INPUT", juce::dontSendNotification);
    outLabel.setText ("OUTPUT", juce::dontSendNotification);
    panLabel.setText ("PAN", juce::dontSendNotification);
    for (auto* l : { &titleLabel, &inLabel, &outLabel, &panLabel, &autoLabel })
    {
        l->setColour (juce::Label::textColourId, juce::Colours::lightgrey);
        addAndMakeVisible (*l);
    }
    titleLabel.setColour (juce::Label::textColourId, juce::Colours::darkorange);

    list.setModel (&model);
    model.list = &list;
    list.setRowHeight (34);
    list.setColour (juce::ListBox::backgroundColourId, juce::Colour (0xff1a1d23));
    addAndMakeVisible (list);

    for (auto* b : { &nam, &ir, &vst, &clearBtn }) addAndMakeVisible (*b);
    nam.setVisible (! isBus);                              // NAM models are mono: not offered on the stereo bus
    monoBtn.setClickingTogglesState (true);
    monoBtn.setTooltip ("New VST3 plugins on this channel load as MONO (on) or STEREO (off)");
    monoBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff2f6f3a));
    addChildComponent (monoBtn);
    monoBtn.setVisible (! isBus);
    monoBtn.onClick = [this] { updateMonoText(); };
    clearBtn.setTooltip ("Remove everything from this channel");
    clearBtn.onClick = [this]
    {
        model.closeWindows();
        proc.chainOf (index).clear();
        onChanged();
    };
    nam.onClick = [this] { addNam(); };
    ir.onClick  = [this] { addIr(); };
    vst.onClick = [this] { addVst3(); };

    for (auto* s : { &inSlider, &outSlider })
    {
        s->setSliderStyle (juce::Slider::LinearHorizontal);
        s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 70, 20);
        s->setTextValueSuffix (" dB");
        s->setDoubleClickReturnValue (true, 0.0);
        addAndMakeVisible (*s);
    }
    panSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    panSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    panSlider.setDoubleClickReturnValue (true, 0.0);
    addAndMakeVisible (panSlider);

    srcBox.addItemList ({ "Input 1", "Input 2", "Input 1+2" }, 1);
    addAndMakeVisible (srcBox);
    addAndMakeVisible (autoButton);
    addAndMakeVisible (inMeter);
    addAndMakeVisible (outMeter);

    for (auto* b : { &muteButton, &soloButton, &phaseButton })
    {
        b->setClickingTogglesState (true);
        addAndMakeVisible (*b);
    }
    muteButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffd0453d));
    soloButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffd29922));
    phaseButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff3b82f6));
    phaseButton.setButtonText (juce::String::fromUTF8 ("\xc3\x98"));      // O with a stroke = phase invert

    for (auto* s : { &gateSlider, &relSlider })
    {
        s->setSliderStyle (juce::Slider::LinearHorizontal);
        addAndMakeVisible (*s);
    }
    gateSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 20);
    relSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 56, 20);
    gateSlider.setDoubleClickReturnValue (true, -90.0);
    relSlider.setDoubleClickReturnValue (true, 150.0);
    gateSlider.setTooltip ("Noise gate threshold. Far left = Off");
    relSlider.setTooltip ("Gate release time");
    gateLabel.setText ("GATE", juce::dontSendNotification);
    gateLabel.setColour (juce::Label::textColourId, juce::Colours::lightgrey);
    addAndMakeVisible (gateLabel);

    if (isBus)
    {
        for (juce::Component* comp : std::initializer_list<juce::Component*> { &inLabel, &outLabel, &panLabel, &autoLabel, &gateLabel,
                 &inSlider, &outSlider, &panSlider, &srcBox, &autoButton, &inMeter, &outMeter, &muteButton, &soloButton,
                 &phaseButton, &gateSlider, &relSlider })
            comp->setVisible (false);
        titleLabel.setColour (juce::Label::textColourId, juce::Colour (0xff58a6ff));
        return;                                            // the bus has no strip controls / parameters
    }

    using APVTS = juce::AudioProcessorValueTreeState;
    gateAtt  = std::make_unique<APVTS::SliderAttachment>   (proc.apvts, prefix + "gate",    gateSlider);
    relAtt   = std::make_unique<APVTS::SliderAttachment>   (proc.apvts, prefix + "gateRel", relSlider);
    monoAtt  = std::make_unique<APVTS::ButtonAttachment>   (proc.apvts, prefix + "vstMono", monoBtn);
    updateMonoText();
    inAtt    = std::make_unique<APVTS::SliderAttachment>   (proc.apvts, prefix + "inGain",   inSlider);
    outAtt   = std::make_unique<APVTS::SliderAttachment>   (proc.apvts, prefix + "outGain",  outSlider);
    panAtt   = std::make_unique<APVTS::SliderAttachment>   (proc.apvts, prefix + "pan",      panSlider);
    autoAtt  = std::make_unique<APVTS::ButtonAttachment>   (proc.apvts, prefix + "autoGain", autoButton);
    muteAtt  = std::make_unique<APVTS::ButtonAttachment>   (proc.apvts, prefix + "mute",     muteButton);
    soloAtt  = std::make_unique<APVTS::ButtonAttachment>   (proc.apvts, prefix + "solo",     soloButton);
    phaseAtt = std::make_unique<APVTS::ButtonAttachment>   (proc.apvts, prefix + "phase",    phaseButton);
    srcAtt   = std::make_unique<APVTS::ComboBoxAttachment> (proc.apvts, prefix + "input",    srcBox);
}

void ChannelPanel::paint (juce::Graphics& g)
{
    g.setColour (juce::Colour (0xff1c1f26));
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);
}

void ChannelPanel::resized()
{
    auto r = getLocalBounds().reduced (8);
    auto top = r.removeFromTop (28);
    titleLabel.setBounds (top.removeFromLeft (isBus ? 90 : 76));
    clearBtn.setBounds (top.removeFromRight (56));
    for (auto* b : { &nam, &ir, &vst })
        if (b->isVisible()) { b->setBounds (top.removeFromLeft (72)); top.removeFromLeft (4); }
    if (monoBtn.isVisible()) { top.removeFromLeft (4); monoBtn.setBounds (top.removeFromLeft (112)); }
    r.removeFromTop (6);

    if (isBus) { list.setBounds (r); return; }

    auto strip = r.removeFromBottom (182);
    r.removeFromBottom (6);
    list.setBounds (r);

    auto row1 = strip.removeFromTop (24);
    inLabel.setBounds (row1.removeFromLeft (48));
    srcBox.setBounds (row1.removeFromLeft (112));
    row1.removeFromLeft (8);
    autoButton.setBounds (row1.removeFromLeft (100));
    autoLabel.setBounds (row1);
    inSlider.setBounds (strip.removeFromTop (26));
    inMeter.setBounds (strip.removeFromTop (14));
    auto gateRow = strip.removeFromTop (26);
    gateLabel.setBounds (gateRow.removeFromLeft (44));
    relSlider.setBounds (gateRow.removeFromRight (140));
    gateSlider.setBounds (gateRow);
    strip.removeFromTop (8);

    auto row4 = strip.removeFromTop (24);
    outLabel.setBounds (row4.removeFromLeft (56));
    for (auto* b : { &muteButton, &soloButton, &phaseButton }) { b->setBounds (row4.removeFromLeft (30)); row4.removeFromLeft (4); }
    row4.removeFromLeft (4);
    panLabel.setBounds (row4.removeFromLeft (32));
    panSlider.setBounds (row4);
    outSlider.setBounds (strip.removeFromTop (26));
    outMeter.setBounds (strip.removeFromTop (14));
}

void ChannelPanel::updateMonoText()
{
    monoBtn.setButtonText (monoBtn.getToggleState() ? "New VST3: Mono" : "New VST3: Stereo");
}

void ChannelPanel::tick()
{
    if (isBus) return;
    updateMonoText();
    {
        const bool gateOn = proc.channels[index].gate->load() > -89.5f;
        const float gg = proc.channels[index].gateGainDisp.load();
        gateLabel.setColour (juce::Label::textColourId,
                             ! gateOn ? juce::Colours::grey : gg > 0.5f ? juce::Colour (0xff3fb950) : juce::Colour (0xffd29922));
    }
    inMeter.tick();
    outMeter.tick();
    const float g = proc.channels[index].autoGainDb.load();
    autoLabel.setText (autoButton.getToggleState() ? juce::String (g, 1) + " dB" : juce::String(),
                       juce::dontSendNotification);
}

void ChannelPanel::refresh()
{
    list.updateContent();
    list.repaint();
}

void ChannelPanel::moveSlot (int from, int to)
{
    const int n = proc.chainOf (index).size();
    if (n == 0) return;
    const int dest = juce::jlimit (0, n - 1, to > from ? to - 1 : to);
    model.closeWindows();
    proc.chainOf (index).move (from, dest);
    onChanged();
}

void ChannelPanel::moveBy (int row, int delta)
{
    const int n = proc.chainOf (index).size();
    const int to = row + delta;
    if (row < 0 || row >= n || to < 0 || to >= n) return;
    model.closeWindows();
    proc.chainOf (index).move (row, to);
    onChanged();
}

// Drop from this channel = move; from the other channel = copy (the original stays where it is).
void ChannelPanel::dropSlot (int srcChannel, int srcRow, int insertIndex)
{
    if (srcChannel == index)
    {
        if (insertIndex < 0) insertIndex = proc.chainOf (index).size();
        moveSlot (srcRow, insertIndex);
        return;
    }
    auto* src = proc.chainOf (srcChannel).get (srcRow);
    if (src == nullptr) return;

    juce::String err;
    auto copy = proc.cloneNode (*src, err);
    if (copy == nullptr) { say ("Could not copy: " + err); return; }

    auto& chain = proc.chainOf (index);
    chain.add (std::move (copy), insertIndex < 0 ? -1 : juce::jlimit (0, chain.size(), insertIndex));
    onChanged();
    say (err.isEmpty() ? "Copied to " + juce::String (index == 0 ? "A" : index == 1 ? "B" : "the stereo bus")
                       : "Copied with warning: " + err);
}

bool ChannelPanel::replaceWithCopyOf (int srcChannel)
{
    if (srcChannel == index) return false;
    auto& src = proc.chainOf (srcChannel);
    std::vector<std::unique_ptr<nc::Node>> copies;
    juce::String firstErr;
    for (int i = 0; i < src.size(); ++i)
    {
        juce::String err;
        if (auto c = proc.cloneNode (*src.get (i), err)) copies.push_back (std::move (c));
        if (err.isNotEmpty() && firstErr.isEmpty()) firstErr = err;
    }
    model.closeWindows();                       // plugin windows must go before their plugins do
    proc.chainOf (index).clear();
    for (auto& c : copies) proc.chainOf (index).add (std::move (c));
    onChanged();
    say (firstErr.isEmpty() ? "Chain copied to " + juce::String (index == 0 ? "A" : index == 1 ? "B" : "the stereo bus")
                            : "Chain copied with warning: " + firstErr);
    return true;
}

void ChannelPanel::addNam()
{
    juce::Component::SafePointer<ChannelPanel> safe (this);
    chooser = std::make_unique<juce::FileChooser> ("Choose a NAM model", juce::File(), "*.nam");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe] (const juce::FileChooser& fc)
        {
            auto* self = safe.getComponent();
            if (self == nullptr) return;
            auto f = fc.getResult();
            if (! f.existsAsFile()) return;
            auto n = std::make_unique<nc::NamNode>();
            juce::String err;
            if (n->loadModel (f, err)) { self->proc.chainOf (self->index).add (std::move (n)); self->onChanged(); }
            else self->say (err);
        });
}

void ChannelPanel::addIr()
{
    juce::Component::SafePointer<ChannelPanel> safe (this);
    chooser = std::make_unique<juce::FileChooser> ("Choose an impulse response", juce::File(), "*.wav;*.aif;*.aiff;*.flac");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe] (const juce::FileChooser& fc)
        {
            auto* self = safe.getComponent();
            if (self == nullptr) return;
            auto f = fc.getResult();
            if (! f.existsAsFile()) return;
            auto n = std::make_unique<nc::IrNode>();
            if (n->loadIr (f)) { self->proc.chainOf (self->index).add (std::move (n)); self->onChanged(); }
        });
}


// ===== Searchable VST3 picker =====
namespace
{
struct SearchBox : juce::TextEditor
{
    std::function<void (int)> onArrow;
    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::downKey) { if (onArrow) onArrow (1);  return true; }
        if (k == juce::KeyPress::upKey)   { if (onArrow) onArrow (-1); return true; }
        return juce::TextEditor::keyPressed (k);
    }
};

class Vst3Picker : public juce::Component, private juce::ListBoxModel
{
public:
    Vst3Picker (std::vector<juce::PluginDescription> all, std::function<void (const juce::PluginDescription&)> pick)
        : plugins (std::move (all)), onPick (std::move (pick))
    {
        std::sort (plugins.begin(), plugins.end(), [] (const juce::PluginDescription& a, const juce::PluginDescription& b)
                   { return a.name.compareIgnoreCase (b.name) < 0; });

        search.setTextToShowWhenEmpty ("Type to search by name or maker...", juce::Colours::grey);
        search.setFont (juce::FontOptions (16.0f));
        search.onTextChange = [this] { refilter(); };
        search.onReturnKey  = [this] { choose (list.getSelectedRow() >= 0 ? list.getSelectedRow() : 0); };
        search.onEscapeKey  = [this] { close(); };
        search.onArrow = [this] (int d)
        {
            const int n = (int) shown.size();
            if (n > 0) list.selectRow (juce::jlimit (0, n - 1, list.getSelectedRow() + d));
        };
        addAndMakeVisible (search);

        list.setModel (this);
        list.setRowHeight (26);
        list.setColour (juce::ListBox::backgroundColourId, juce::Colour (0xff14161b));
        addAndMakeVisible (list);

        count.setColour (juce::Label::textColourId, juce::Colours::grey);
        addAndMakeVisible (count);
        addBtn.onClick = [this] { choose (list.getSelectedRow()); };
        cancelBtn.onClick = [this] { close(); };
        addAndMakeVisible (addBtn);
        addAndMakeVisible (cancelBtn);

        setSize (520, 580);
        refilter();
        juce::Component::SafePointer<juce::Component> sp (&search);
        juce::MessageManager::callAsync ([sp] { if (sp != nullptr) sp->grabKeyboardFocus(); });
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (10);
        search.setBounds (r.removeFromTop (30));
        r.removeFromTop (8);
        auto bottom = r.removeFromBottom (30);
        r.removeFromBottom (8);
        list.setBounds (r);
        cancelBtn.setBounds (bottom.removeFromRight (80));
        bottom.removeFromRight (6);
        addBtn.setBounds (bottom.removeFromRight (80));
        count.setBounds (bottom);
    }

private:
    int getNumRows() override { return (int) shown.size(); }

    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (row < 0 || row >= (int) shown.size()) return;
        const auto& d = plugins[(size_t) shown[(size_t) row]];
        if (selected) { g.setColour (juce::Colour (0xff2f4f7f)); g.fillRect (0, 0, w, h); }
        g.setColour (juce::Colours::white);
        g.setFont (juce::FontOptions (15.0f));
        g.drawText (d.name, 8, 0, w / 2 + 40, h, juce::Justification::centredLeft, true);
        g.setColour (juce::Colours::grey);
        g.drawText (d.manufacturerName, w / 2 + 50, 0, w / 2 - 58, h, juce::Justification::centredRight, true);
    }

    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override { choose (row); }
    void returnKeyPressed (int row) override { choose (row); }

    void refilter()
    {
        const auto words = juce::StringArray::fromTokens (search.getText().trim(), " ", "");
        shown.clear();
        for (size_t i = 0; i < plugins.size(); ++i)
        {
            const auto hay = plugins[i].name + " " + plugins[i].manufacturerName;
            bool ok = true;
            for (auto& w : words) if (! hay.containsIgnoreCase (w)) { ok = false; break; }
            if (ok) shown.push_back ((int) i);
        }
        list.updateContent();
        list.repaint();
        if (! shown.empty()) list.selectRow (0);
        count.setText (juce::String ((int) shown.size()) + " of " + juce::String ((int) plugins.size()) + " plugins",
                       juce::dontSendNotification);
    }

    void choose (int row)
    {
        if (row < 0 || row >= (int) shown.size()) return;
        const auto d = plugins[(size_t) shown[(size_t) row]];
        close();
        onPick (d);
    }

    void close()
    {
        if (auto* dw = findParentComponentOfClass<juce::DialogWindow>()) dw->exitModalState (0);
    }

    std::vector<juce::PluginDescription> plugins;
    std::vector<int> shown;
    std::function<void (const juce::PluginDescription&)> onPick;
    SearchBox search;
    juce::ListBox list;
    juce::Label count;
    juce::TextButton addBtn { "Add" }, cancelBtn { "Cancel" };
};
}

void ChannelPanel::addVst3()
{
    auto types = proc.knownPlugins.getTypes();
    if (types.isEmpty()) { say ("No plugins known - press Rescan VST3"); return; }

    std::vector<juce::PluginDescription> all (types.begin(), types.end());
    juce::Component::SafePointer<ChannelPanel> safe (this);

    auto* picker = new Vst3Picker (std::move (all), [safe] (const juce::PluginDescription& d)
    {
        auto* self = safe.getComponent();
        if (self == nullptr) return;
        self->say ("Loading " + d.name + "...");
        self->proc.addVst3Async (self->index, d, [safe] (juce::String err)
        {
            auto* s2 = safe.getComponent();
            if (s2 == nullptr) return;
            s2->say (err.isNotEmpty() ? err : juce::String());
            s2->onChanged();
        });
    });

    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (picker);
    o.dialogTitle = "Add a VST3 plugin";
    o.dialogBackgroundColour = juce::Colour (0xff1c1f26);
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar = true;
    o.resizable = true;
    o.launchAsync();
}

// ===== Tuner =====
namespace
{
const char* const kNoteNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
}

TunerPanel::TunerPanel (NamChainProcessor& p) : proc (p), samples (8192, 0.0f)
{
    srcBox.addItemList ({ "Input 1", "Input 2" }, 1);
    srcBox.setSelectedId (1, juce::dontSendNotification);
    srcBox.onChange = [this] { proc.tunerSource = srcBox.getSelectedId() - 1; };
    addAndMakeVisible (srcBox);

    refSlider.setSliderStyle (juce::Slider::IncDecButtons);
    refSlider.setRange (430.0, 450.0, 1.0);
    refSlider.setValue (440.0, juce::dontSendNotification);
    refSlider.setTextValueSuffix (" Hz");
    refSlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 70, 24);
    addAndMakeVisible (refSlider);

    refLabel.setText ("A =", juce::dontSendNotification);
    refLabel.setColour (juce::Label::textColourId, juce::Colours::lightgrey);
    addAndMakeVisible (refLabel);

    muteBox.setToggleState (true, juce::dontSendNotification);
    muteBox.onClick = [this] { proc.tunerMute = muteBox.getToggleState(); };
    addAndMakeVisible (muteBox);

    proc.tunerMute = true;
    proc.tunerSource = 0;
}

void TunerPanel::resized()
{
    auto r = getLocalBounds().reduced (10, 8);
    auto col = r.removeFromRight (230);
    srcBox.setBounds (col.removeFromTop (26));
    col.removeFromTop (6);
    auto row = col.removeFromTop (26);
    refLabel.setBounds (row.removeFromLeft (34));
    refSlider.setBounds (row);
    col.removeFromTop (6);
    muteBox.setBounds (col.removeFromTop (24));
}

// YIN pitch detection (de Cheveigne & Kawahara). Returns Hz, or 0 when there is no clear pitch.
float TunerPanel::detectPitch (const float* x, int n, double sr, float& clarity)
{
    clarity = 0.0f;
    const int tauMin = juce::jmax (2, (int) (sr / 1400.0));
    const int tauMax = juce::jmin (n / 2, (int) (sr / 35.0));
    const int W = juce::jmin (4096, n - tauMax);
    if (W < 512 || tauMax <= tauMin + 2) return 0.0f;

    std::vector<float> d ((size_t) tauMax + 1, 0.0f), cm ((size_t) tauMax + 1, 1.0f);
    for (int tau = 1; tau <= tauMax; ++tau)
    {
        double sum = 0.0;
        for (int j = 0; j < W; ++j)
        {
            const float diff = x[j] - x[j + tau];
            sum += (double) diff * diff;
        }
        d[(size_t) tau] = (float) sum;
    }

    double running = 0.0;
    for (int tau = 1; tau <= tauMax; ++tau)
    {
        running += d[(size_t) tau];
        cm[(size_t) tau] = running > 0.0 ? (float) (d[(size_t) tau] * tau / running) : 1.0f;
    }

    constexpr float threshold = 0.15f;
    int best = -1;
    for (int tau = tauMin; tau < tauMax; ++tau)
    {
        if (cm[(size_t) tau] < threshold)
        {
            while (tau + 1 < tauMax && cm[(size_t) tau + 1] < cm[(size_t) tau]) ++tau;
            best = tau;
            break;
        }
    }
    if (best < 0) return 0.0f;

    float refined = (float) best;                                  // parabolic interpolation
    if (best > 1 && best < tauMax)
    {
        const float a = cm[(size_t) best - 1], b = cm[(size_t) best], c = cm[(size_t) best + 1];
        const float den = a - 2.0f * b + c;
        if (std::abs (den) > 1.0e-9f) refined += 0.5f * (a - c) / den;
    }
    clarity = 1.0f - cm[(size_t) best];
    return (float) (sr / refined);
}

void TunerPanel::tick()
{
    if (! isVisible()) return;
    if (++tickCount % 3 != 0) { return; }                          // analyse about 10 times a second

    proc.copyTunerSamples (samples.data(), (int) samples.size());

    double e = 0.0;
    for (float s : samples) e += (double) s * s;
    const float rms = (float) std::sqrt (e / (double) samples.size());

    float clarity = 0.0f, f = 0.0f;
    if (rms > 0.002f)                                              // about -54 dBFS: ignore silence and hiss
        f = detectPitch (samples.data(), (int) samples.size(), proc.currentSampleRate(), clarity);

    if (f > 30.0f && f < 1500.0f && clarity > 0.8f)
    {
        const float ref = (float) refSlider.getValue();
        const float midi = 69.0f + 12.0f * std::log2 (f / ref);
        const int nearest = juce::roundToInt (midi);
        const float newCents = 100.0f * (midi - (float) nearest);
        const int idx = ((nearest % 12) + 12) % 12;
        const int oct = nearest / 12 - 1;

        shownCents = (hasPitch && idx == noteIndex && oct == octave) ? shownCents + 0.5f * (newCents - shownCents) : newCents;
        noteIndex = idx; octave = oct; cents = newCents; freq = f;
        hasPitch = true; missCount = 0;
    }
    else if (hasPitch && ++missCount > 4)                          // hold the last reading briefly
        hasPitch = false;

    repaint();
}

void TunerPanel::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xff1c1f26));
    g.fillRoundedRectangle (b, 8.0f);

    const bool inTune = hasPitch && std::abs (shownCents) < 5.0f;
    const juce::Colour accent = ! hasPitch ? juce::Colour (0xff6b7280)
                              : inTune ? juce::Colour (0xff3fb950)
                              : std::abs (shownCents) < 20.0f ? juce::Colour (0xffd29922) : juce::Colour (0xfff85149);

    auto area = getLocalBounds().reduced (10, 8);
    area.removeFromRight (240);

    auto noteBox = area.removeFromLeft (190);
    g.setColour (accent);
    g.setFont (juce::FontOptions (54.0f, juce::Font::bold));
    g.drawText (hasPitch ? juce::String (kNoteNames[noteIndex]) : juce::String ("--"),
                noteBox.removeFromLeft (110), juce::Justification::centredRight);
    g.setFont (juce::FontOptions (22.0f));
    g.setColour (accent.withAlpha (0.85f));
    g.drawText (hasPitch ? juce::String (octave) : juce::String(), noteBox.removeFromLeft (30), juce::Justification::centredLeft);

    // cents bar: -50 .. +50 with a centre zone
    auto bar = area.reduced (10, 0).toFloat();
    const float cy = bar.getCentreY();
    auto track = juce::Rectangle<float> (bar.getX(), cy - 10.0f, bar.getWidth(), 20.0f);
    g.setColour (juce::Colour (0xff0e1014));
    g.fillRoundedRectangle (track, 5.0f);

    auto xOf = [&] (float c) { return track.getX() + track.getWidth() * (juce::jlimit (-50.0f, 50.0f, c) + 50.0f) / 100.0f; };
    g.setColour (juce::Colour (0xff3fb950).withAlpha (0.25f));
    g.fillRect (xOf (-5.0f), track.getY(), xOf (5.0f) - xOf (-5.0f), track.getHeight());
    for (int c = -50; c <= 50; c += 10)
    {
        g.setColour (juce::Colours::white.withAlpha (c == 0 ? 0.7f : 0.25f));
        g.fillRect (xOf ((float) c) - 0.5f, track.getY() - (c % 50 == 0 ? 8.0f : 3.0f), 1.0f,
                    track.getHeight() + (c % 50 == 0 ? 16.0f : 6.0f));
    }
    if (hasPitch)
    {
        g.setColour (accent);
        g.fillRoundedRectangle (xOf (shownCents) - 3.0f, track.getY() - 6.0f, 6.0f, track.getHeight() + 12.0f, 3.0f);
    }

    g.setFont (juce::FontOptions (15.0f));
    g.setColour (juce::Colours::lightgrey);
    g.drawText (hasPitch ? juce::String (freq, 1) + " Hz     " + (shownCents >= 0 ? "+" : "") + juce::String (shownCents, 0) + " cents"
                         : juce::String ("Play a single note"),
                juce::Rectangle<int> ((int) bar.getX(), (int) (cy + 20.0f), (int) bar.getWidth(), 22), juce::Justification::centred);
    g.setColour (juce::Colours::grey);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText ("flat", juce::Rectangle<int> ((int) bar.getX(), (int) (cy + 20.0f), 60, 22), juce::Justification::centredLeft);
    g.drawText ("sharp", juce::Rectangle<int> ((int) (bar.getRight() - 60.0f), (int) (cy + 20.0f), 60, 22), juce::Justification::centredRight);
}

// ===== Editor =====
NamChainEditor::NamChainEditor (NamChainProcessor& p)
    : AudioProcessorEditor (&p), proc (p),
      panelA (p, 0, "CHANNEL A", [this] (const juce::String& s) { say (s); }, [this] { refreshAll(); }),
      panelB (p, 1, "CHANNEL B", [this] (const juce::String& s) { say (s); }, [this] { refreshAll(); }),
      panelBus (p, 2, "STEREO BUS", [this] (const juce::String& s) { say (s); }, [this] { refreshAll(); }),
      tuner (p),
      masterMeterL (p.masterPeakL), masterMeterR (p.masterPeakR)
{
    // Resizable window (drag the corner / edges, or maximise in the standalone app).
    setResizable (true, true);
    setResizeLimits (1180, 640, 7680, 4320);
    setWantsKeyboardFocus (true);
    setSize (1560, 760);

    addAndMakeVisible (panelA); addAndMakeVisible (panelB); addAndMakeVisible (panelBus); addAndMakeVisible (tuner);
    tuner.setVisible (false);
    addAndMakeVisible (tunerBtn); addAndMakeVisible (copyAB); addAndMakeVisible (copyBA);
    addAndMakeVisible (masterMeterL); addAndMakeVisible (masterMeterR);
    for (auto* b : { &rescan, &save, &load }) addAndMakeVisible (*b);
    tunerBtn.setClickingTogglesState (true);
    tunerBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff2f6f3a));
    tunerBtn.onClick = [this]
    {
        const bool on = tunerBtn.getToggleState();
        tuner.setVisible (on);
        proc.tunerActive = on;
        resized();
    };

    status.setColour (juce::Label::textColourId, juce::Colours::lightgrey);
    masterLabel.setText ("MASTER", juce::dontSendNotification);
    osLabel.setText ("Oversampling", juce::dontSendNotification);
    for (auto* l : { &status, &masterLabel, &osLabel })
    {
        l->setColour (juce::Label::textColourId, juce::Colours::lightgrey);
        addAndMakeVisible (*l);
    }

    masterSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    masterSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 70, 20);
    masterSlider.setTextValueSuffix (" dB");
    masterSlider.setDoubleClickReturnValue (true, 0.0);
    addAndMakeVisible (masterSlider);
    osBox.addItemList ({ "Off", "2x", "4x", "8x" }, 1);
    addAndMakeVisible (osBox);
    masterAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "masterGain", masterSlider);
    osAtt     = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "oversampling", osBox);

    copyAB.onClick = [this] { panelB.replaceWithCopyOf (0); };
    copyBA.onClick = [this] { panelA.replaceWithCopyOf (1); };
    rescan.onClick = [this] { rescanPlugins(); };
    save.onClick   = [this] { saveRig(); };
    load.onClick   = [this] { loadRig(); };
    addAndMakeVisible (fullBtn); addAndMakeVisible (clearAllBtn); addAndMakeVisible (openEmptyBtn);
    fullBtn.setTooltip ("Fill the screen (F11). Press F11 or Esc to go back.");
    clearAllBtn.setTooltip ("Remove everything from channels A, B and the stereo bus");
    openEmptyBtn.setTooltip ("When on, saved sessions open with empty chains (settings are still restored)");
    openEmptyBtn.setToggleState (proc.getOpenEmpty(), juce::dontSendNotification);
    openEmptyBtn.onClick = [this]
    {
        proc.setOpenEmpty (openEmptyBtn.getToggleState());
        say (openEmptyBtn.getToggleState() ? "Saved sessions will now open with empty chains"
                                           : "Saved sessions will restore their chains");
    };
    fullBtn.onClick = [this] { toggleFullScreen(); };
    clearAllBtn.onClick = [this] { clearAll(); };
    startTimerHz (30);
}

NamChainEditor::~NamChainEditor()
{
    stopTimer();
    if (isFull && juce::JUCEApplicationBase::isStandaloneApp())
        juce::Desktop::getInstance().setKioskModeComponent (nullptr);
    proc.tunerActive = false;                 // never leave the output muted by the tuner
    if (scanThread) scanThread->stopThread (5000);
}

void NamChainEditor::paint (juce::Graphics& g) { g.fillAll (juce::Colour (0xff14161b)); }

void NamChainEditor::resized()
{
    auto r = getLocalBounds().reduced (8);

    auto top = r.removeFromTop (28);
    rescan.setBounds (top.removeFromLeft (110)); top.removeFromLeft (4);
    save.setBounds (top.removeFromLeft (90));    top.removeFromLeft (4);
    load.setBounds (top.removeFromLeft (90));    top.removeFromLeft (4);
    tunerBtn.setBounds (top.removeFromLeft (80)); top.removeFromLeft (4);
    copyAB.setBounds (top.removeFromLeft (90));  top.removeFromLeft (4);
    copyBA.setBounds (top.removeFromLeft (90));  top.removeFromLeft (16);
    osLabel.setBounds (top.removeFromLeft (96));
    osBox.setBounds (top.removeFromLeft (70));   top.removeFromLeft (12);
    fullBtn.setBounds (top.removeFromRight (100));      top.removeFromRight (4);
    clearAllBtn.setBounds (top.removeFromRight (80));   top.removeFromRight (4);
    openEmptyBtn.setBounds (top.removeFromRight (110)); top.removeFromRight (8);
    status.setBounds (top);
    r.removeFromTop (6);

    if (tuner.isVisible()) { tuner.setBounds (r.removeFromTop (120)); r.removeFromTop (6); }

    auto master = r.removeFromBottom (56);
    r.removeFromBottom (6);

    panelBus.setBounds (r.removeFromRight (juce::jlimit (330, 420, r.getWidth() / 4)));
    r.removeFromRight (8);
    auto left = r.removeFromLeft ((r.getWidth() - 8) / 2);
    r.removeFromLeft (8);
    panelA.setBounds (left);
    panelB.setBounds (r);

    masterLabel.setBounds (master.removeFromLeft (70));
    masterSlider.setBounds (master.removeFromLeft (340));
    master.removeFromLeft (12);
    masterMeterL.setBounds (master.removeFromTop (22).reduced (0, 3));
    masterMeterR.setBounds (master.removeFromTop (22).reduced (0, 3));
}

void NamChainEditor::clearAll()
{
    panelA.closeEditors(); panelB.closeEditors(); panelBus.closeEditors();
    for (int i = 0; i < 3; ++i) proc.chainOf (i).clear();
    refreshAll();
    say ("All chains cleared");
}

bool NamChainEditor::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::F11Key) { toggleFullScreen(); return true; }
    if (k == juce::KeyPress::escapeKey && isFull) { toggleFullScreen(); return true; }
    return false;
}

// Standalone app: real full screen. Plugin: the host owns the window, so the editor grows to fill the screen it is on
// (and returns to its old size) - hosts that refuse the size change simply keep the old size.
void NamChainEditor::toggleFullScreen()
{
    auto& desktop = juce::Desktop::getInstance();
    if (juce::JUCEApplicationBase::isStandaloneApp())
    {
        isFull = desktop.getKioskModeComponent() != getTopLevelComponent();
        desktop.setKioskModeComponent (isFull ? getTopLevelComponent() : nullptr, false);
    }
    else if (! isFull)
    {
        savedW = getWidth(); savedH = getHeight();
        const auto* d = desktop.getDisplays().getDisplayForRect (getScreenBounds());
        const auto area = d != nullptr ? d->userArea : desktop.getDisplays().getPrimaryDisplay()->userArea;
        setSize (juce::jlimit (1180, 7680, area.getWidth() - 40), juce::jlimit (640, 4320, area.getHeight() - 90));
        isFull = true;
    }
    else
    {
        setSize (savedW > 0 ? savedW : 1560, savedH > 0 ? savedH : 760);
        isFull = false;
    }
    fullBtn.setButtonText (isFull ? "Exit full screen" : "Full screen");
    grabKeyboardFocus();
}

void NamChainEditor::timerCallback()
{
    panelA.tick();
    panelB.tick();
    panelBus.tick();
    tuner.tick();
    masterMeterL.tick();
    masterMeterR.tick();
}

void NamChainEditor::refreshAll()
{
    panelA.refresh();
    panelB.refresh();
    panelBus.refresh();
    proc.updateLatency();
}

void NamChainEditor::rescanPlugins()
{
    say ("Scanning VST3...");
    struct Scan : juce::Thread
    {
        explicit Scan (NamChainEditor& e) : Thread ("scan"), ed (e) {}
        void run() override
        {
            ed.proc.scanForVst3();
            juce::MessageManager::callAsync ([&e = ed]
            { e.say ("Found " + juce::String (e.proc.knownPlugins.getNumTypes()) + " plugins"
                       + (e.proc.lastScanSkipped > 0 ? ", skipped " + juce::String (e.proc.lastScanSkipped.load()) + " that crashed or hung while scanning" : juce::String())); });
        }
        NamChainEditor& ed;
    };
    scanThread = std::make_unique<Scan> (*this);
    scanThread->startThread();
}

void NamChainEditor::saveRig()
{
    chooser = std::make_unique<juce::FileChooser> ("Save rig", proc.dataDir().getChildFile ("presets"), "*.nrig");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
        [this] (const juce::FileChooser& fc)
        {
            auto f = fc.getResult();
            if (f != juce::File()) say (proc.saveRigFile (f.withFileExtension ("nrig")) ? "Rig saved" : "Could not save rig");
        });
}

void NamChainEditor::loadRig()
{
    chooser = std::make_unique<juce::FileChooser> ("Load rig", proc.dataDir().getChildFile ("presets"), "*.nrig;*.nchain");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [this] (const juce::FileChooser& fc)
        {
            auto f = fc.getResult();
            if (! f.existsAsFile()) return;
            panelA.closeEditors(); panelB.closeEditors(); panelBus.closeEditors();   // plugin windows must close before chains are replaced
            juce::StringArray warnings;
            const bool ok = proc.loadRigFile (f, warnings);
            say (! ok ? "Could not read that file" : warnings.isEmpty() ? "Rig loaded" : warnings.joinIntoString ("; "));
            refreshAll();
        });
}
