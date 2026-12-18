#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include "ChainEngine.h"
#include "Preset.h"
#include "Tone3000Client.h"

// One fully independent channel strip: its own chain, input select, gains, meters, auto gain, pan, mute.
struct ChannelState
{
    nc::ChainEngine chain;

    // parameter handles (set once in the processor constructor)
    std::atomic<float>* inDb = nullptr;
    std::atomic<float>* outDb = nullptr;
    std::atomic<float>* autoOn = nullptr;
    std::atomic<float>* src = nullptr;      // 0 = input 1, 1 = input 2, 2 = sum of both
    std::atomic<float>* pan = nullptr;      // -1 (left) .. +1 (right)
    std::atomic<float>* mute = nullptr;
    std::atomic<float>* phase = nullptr;    // polarity invert
    std::atomic<float>* solo = nullptr;
    std::atomic<float>* gate = nullptr;     // input noise gate threshold in dB (-90 = off)
    std::atomic<float>* gateRel = nullptr;  // gate release in ms
    std::atomic<float>* vstMono = nullptr;  // new VST3 inserts load as mono (1) or stereo (0)

    // gate state (audio thread) + display
    float gEnv = 0.0f, gGain = 1.0f;
    int gHold = 0;
    bool gOpen = true;
    std::atomic<float> gateGainDisp { 1.0f };

    // meters / display (audio thread writes, UI reads)
    std::atomic<float> inPeak { 0.0f }, outPeak { 0.0f }, autoGainDb { 0.0f };

    // audio-thread state
    juce::SmoothedValue<float> inSm, outSm, autoSm, panLSm, panRSm;
    float inMS = 0.0f, outMS = 0.0f, autoDbTarget = 0.0f;
    std::vector<float> workL, workR, mono;
    std::vector<std::unique_ptr<juce::dsp::Oversampling<float>>> oversamplers;   // [i] = i+1 stages
};

class NamChainProcessor : public juce::AudioProcessor,
                          private juce::AudioProcessorValueTreeState::Listener,
                          private juce::AsyncUpdater
{
public:
    NamChainProcessor();
    ~NamChainProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "NamChain"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 1.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // Whole-rig presets (both channels + all settings), stored as XML.
    bool saveRigFile (const juce::File&);
    bool loadRigFile (const juce::File&, juce::StringArray& warnings);

    // --- chain / hosting API used by the editor (message thread) ---
    ChannelState channels[2];                 // [0] = channel A, [1] = channel B
    nc::ChainEngine busChain;                 // stereo bus: runs on the A+B mix, before the master fader
    nc::ChainEngine& chainOf (int index) { return index >= 2 ? busChain : channels[index].chain; }
    juce::AudioPluginFormatManager formats;
    juce::KnownPluginList knownPlugins;
    nc::Tone3000Client tone3000;

    void scanForVst3 (const juce::StringArray& extraFolders = {});
    std::atomic<int> lastScanSkipped { 0 };   // plugins that crashed/hung while scanning (listed in scan-blacklist.txt)
    void addVst3Async (int channelIndex, const juce::PluginDescription&, std::function<void (juce::String error)> done);
    std::unique_ptr<nc::Node> createVst3Sync (const juce::PluginDescription&, juce::String& err);
    std::unique_ptr<nc::Node> cloneNode (const nc::Node&, juce::String& err);
    juce::File dataDir() const;
    juce::File pluginListFile() const { return dataDir().getChildFile ("plugins.xml"); }
    void updateLatency();

    // "Open empty": when on, a saved session restores the knobs and gains but NOT the chains, so a project always
    // opens with empty chains (useful when a hosted plugin misbehaves). The setting is stored per user.
    bool getOpenEmpty() const { return openEmpty.load(); }
    void setOpenEmpty (bool on);

    // parameters: a_/b_ + inGain, outGain, autoGain, input, pan, mute; and a shared "oversampling"
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    juce::AudioProcessorValueTreeState apvts;

    // master bus meters (peak, UI reads with exchange (0))
    std::atomic<float> masterPeakL { 0.0f }, masterPeakR { 0.0f };

    // Tuner tap: while the tuner is open the audio thread copies the raw (pre-gain) selected input here.
    std::atomic<bool> tunerActive { false };
    std::atomic<bool> tunerMute { true };        // silence the master output while tuning
    std::atomic<int>  tunerSource { 0 };         // 0 = input 1, 1 = input 2
    void copyTunerSamples (float* dest, int n) const;     // the most recent n samples (n <= 8192)
    double currentSampleRate() const { return sr; }

private:
    void parameterChanged (const juce::String&, float) override { triggerAsyncUpdate(); }
    void handleAsyncUpdate() override { applyOversampling(); }
    void applyOversampling();
    void runChain (ChannelState&, juce::AudioBuffer<float>&, juce::MidiBuffer&);
    void processChannel (ChannelState&, const float* input, int n);
    void processSub (juce::AudioBuffer<float>&);
    std::unique_ptr<juce::XmlElement> buildStateXml (const juce::String& rootName);
    bool loadStateXml (const juce::XmlElement&, juce::StringArray& warnings, bool restoreChains = true);
    std::atomic<bool> openEmpty { false };
    juce::File settingsFile() const { return dataDir().getChildFile ("settings.xml"); }

    double sr = 48000.0;
    int block = 512;

    std::atomic<float>* osParam = nullptr;
    std::atomic<float>* masterParam = nullptr;
    juce::SmoothedValue<float> masterSm;
    std::atomic<int> activeOs { 0 };                  // 0 = off, 1 = 2x, 2 = 4x, 3 = 8x
    std::vector<float> inL, inR, inSum;

    static constexpr int kTunerBuf = 16384;               // power of two
    std::array<float, kTunerBuf> tunerBuf {};
    std::atomic<int> tunerWrite { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NamChainProcessor)
};
