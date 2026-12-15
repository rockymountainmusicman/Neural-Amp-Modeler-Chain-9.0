#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <memory>
#include <atomic>

namespace nc
{
enum class NodeType { Nam, Ir, Vst3, Gain };

// One slot in the signal chain. Audio-thread methods must not allocate or lock.
class Node
{
public:
    virtual ~Node() = default;
    virtual NodeType type() const = 0;
    virtual juce::String displayName() const = 0;
    virtual void prepare (double sampleRate, int maxBlock, int numChannels) = 0;
    virtual void process (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) = 0;
    virtual void reset() {}
    virtual int latencySamples() const { return 0; }

    // Persistence. 'source' = file path / plugin id, 'state' = opaque blob (VST3 state, gain, ...).
    virtual juce::String source() const { return {}; }
    virtual juce::MemoryBlock saveState() const { return {}; }
    virtual void loadState (const juce::MemoryBlock&) {}

    std::atomic<bool> bypassed { false };
};

// Neural Amp Modeler (.nam). Loading happens off the audio thread; the model is swapped in atomically.
class NamNode : public Node
{
public:
    NamNode();
    ~NamNode() override;
    bool loadModel (const juce::File& file, juce::String& error);

    NodeType type() const override { return NodeType::Nam; }
    juce::String displayName() const override;
    void prepare (double sr, int maxBlock, int ch) override;
    void process (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override;
    juce::String source() const override { return file.getFullPathName(); }

    std::atomic<float> inputGainDb { 0.0f }, outputGainDb { 0.0f };

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
    juce::File file;
};

// Cabinet / impulse response.
class IrNode : public Node
{
public:
    bool loadIr (const juce::File& file);
    NodeType type() const override { return NodeType::Ir; }
    juce::String displayName() const override { return file.getFileNameWithoutExtension(); }
    void prepare (double sr, int maxBlock, int ch) override;
    void process (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override;
    void reset() override { conv.reset(); }
    int latencySamples() const override { return conv.getLatency(); }
    juce::String source() const override { return file.getFullPathName(); }

private:
    juce::dsp::Convolution conv;
    juce::File file;
};

// Hosted third-party VST3.
class Vst3Node : public Node
{
public:
    explicit Vst3Node (std::unique_ptr<juce::AudioPluginInstance> inst, juce::PluginDescription d);
    NodeType type() const override { return NodeType::Vst3; }
    juce::String displayName() const override { return desc.name; }
    void prepare (double sr, int maxBlock, int ch) override;
    void process (juce::AudioBuffer<float>& b, juce::MidiBuffer& m) override;
    void reset() override { instance->reset(); }
    int latencySamples() const override { return instance->getLatencySamples(); }
    juce::String source() const override { return desc.fileOrIdentifier; }
    juce::MemoryBlock saveState() const override;
    void loadState (const juce::MemoryBlock& m) override;
    juce::AudioPluginInstance& plugin() { return *instance; }
    const juce::PluginDescription& description() const { return desc; }

    // Mono insert: the plugin runs on a single channel (CPU saver, and needed for mono-only plugins).
    // Returns false if the plugin refuses that layout. Call while holding the chain lock.
    bool setMono (bool mono);
    bool isMono() const { return monoMode; }

private:
    std::unique_ptr<juce::AudioPluginInstance> instance;
    juce::PluginDescription desc;
    bool monoMode = false;
    double lastSr = 48000.0;
    int lastBlock = 512;
};

class GainNode : public Node
{
public:
    NodeType type() const override { return NodeType::Gain; }
    juce::String displayName() const override { return "Gain"; }
    void prepare (double, int, int) override {}
    void process (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override;
    juce::MemoryBlock saveState() const override;
    void loadState (const juce::MemoryBlock&) override;
    std::atomic<float> gainDb { 0.0f };
};
}
