#include "Nodes.h"
#include <NAM/dsp.h>
#include <NAM/get_dsp.h>
#include <NAM/container.h>
#include <NAM/wavenet/model.h>
#include <NAM/lstm.h>
#include <NAM/convnet.h>
#include <NAM/linear.h>

namespace nc
{
// ---------------- NAM ----------------
struct NamNode::Impl
{
    std::shared_ptr<nam::DSP> model;          // swapped via std::atomic_store
    std::vector<float> scratch;
    double sampleRate = 48000.0;
    int maxBlock = 512;
};

NamNode::NamNode() : impl (std::make_unique<Impl>())
{
    // The NAM core registers each model type (WaveNet, LSTM, SlimmableContainer, ...) from a
    // static initializer inside its own .cpp. The linker drops any .cpp that nothing references,
    // which silently removes that model type ("No config parser registered"). Taking the address
    // of one function from each file forces them all to be linked in.
    volatile auto keepContainer = &nam::container::create_config;
    volatile auto keepWavenet   = &nam::wavenet::create_config;
    volatile auto keepLstm      = &nam::lstm::create_config;
    volatile auto keepConvnet   = &nam::convnet::create_config;
    volatile auto keepLinear    = &nam::linear::create_config;
    (void) keepContainer; (void) keepWavenet; (void) keepLstm; (void) keepConvnet; (void) keepLinear;
}
NamNode::~NamNode() = default;

juce::String NamNode::displayName() const
{
    return file.existsAsFile() ? file.getFileNameWithoutExtension() : "NAM (empty)";
}

bool NamNode::loadModel (const juce::File& f, juce::String& error)
{
    try
    {
        // NOTE: API names track NeuralAmpModelerCore; adjust if you pin a different version.
        std::unique_ptr<nam::DSP> dsp = nam::get_dsp (std::filesystem::path (f.getFullPathName().toStdString()));
        if (dsp == nullptr) { error = "Could not parse model"; return false; }
        dsp->Reset (impl->sampleRate, impl->maxBlock);
        std::shared_ptr<nam::DSP> sp (std::move (dsp));
        std::atomic_store (&impl->model, sp);
        file = f;
        return true;
    }
    catch (const std::exception& e) { error = e.what(); return false; }
}

void NamNode::prepare (double sr, int maxBlock, int)
{
    impl->sampleRate = sr;
    impl->maxBlock = maxBlock;
    impl->scratch.assign ((size_t) maxBlock, 0.0f);
    if (auto m = std::atomic_load (&impl->model)) m->Reset (sr, maxBlock);
}

void NamNode::process (juce::AudioBuffer<float>& b, juce::MidiBuffer&)
{
    auto model = std::atomic_load (&impl->model);
    if (model == nullptr || bypassed) return;

    const int n = b.getNumSamples();
    auto* in = b.getWritePointer (0);               // NAM is mono: process ch0, copy to others
    const float ig = juce::Decibels::decibelsToGain (inputGainDb.load());
    const float og = juce::Decibels::decibelsToGain (outputGainDb.load());
    for (int i = 0; i < n; ++i) in[i] *= ig;

    // This core version takes arrays of channel pointers (NAM_SAMPLE**).
    float* inPtrs[1]  = { in };
    float* outPtrs[1] = { impl->scratch.data() };
    model->process (inPtrs, outPtrs, n);

    for (int i = 0; i < n; ++i) in[i] = impl->scratch[(size_t) i] * og;
    for (int ch = 1; ch < b.getNumChannels(); ++ch)
        b.copyFrom (ch, 0, b, 0, 0, n);
}

// ---------------- IR ----------------
bool IrNode::loadIr (const juce::File& f)
{
    if (! f.existsAsFile()) return false;
    file = f;
    conv.loadImpulseResponse (f, juce::dsp::Convolution::Stereo::yes,
                              juce::dsp::Convolution::Trim::yes, 0);
    return true;
}

void IrNode::prepare (double sr, int maxBlock, int ch)
{
    conv.prepare ({ sr, (juce::uint32) maxBlock, (juce::uint32) ch });
}

void IrNode::process (juce::AudioBuffer<float>& b, juce::MidiBuffer&)
{
    if (bypassed) return;
    juce::dsp::AudioBlock<float> block (b);
    conv.process (juce::dsp::ProcessContextReplacing<float> (block));
}

// ---------------- VST3 ----------------
Vst3Node::Vst3Node (std::unique_ptr<juce::AudioPluginInstance> inst, juce::PluginDescription d)
    : instance (std::move (inst)), desc (std::move (d)) {}

void Vst3Node::prepare (double sr, int maxBlock, int ch)
{
    lastSr = sr;
    lastBlock = maxBlock;
    const int n = monoMode ? 1 : ch;
    instance->setPlayConfigDetails (n, n, sr, maxBlock);
    instance->prepareToPlay (sr, maxBlock);
}

bool Vst3Node::setMono (bool mono)
{
    if (mono == monoMode) return true;

    auto layout = instance->getBusesLayout();
    const auto wanted = mono ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
    layout.getMainInputChannelSet()  = wanted;
    layout.getMainOutputChannelSet() = wanted;

    if (! instance->checkBusesLayoutSupported (layout)) return false;

    instance->releaseResources();
    if (! instance->setBusesLayout (layout)) { instance->prepareToPlay (lastSr, lastBlock); return false; }

    monoMode = mono;
    instance->setPlayConfigDetails (mono ? 1 : 2, mono ? 1 : 2, lastSr, lastBlock);
    instance->prepareToPlay (lastSr, lastBlock);
    return true;
}

void Vst3Node::process (juce::AudioBuffer<float>& b, juce::MidiBuffer& m)
{
    if (bypassed) return;

    // Hand the plugin blocks no larger than the size it was prepared for. Plugins size their internal buffers
    // (oversamplers, delay lines, ...) from that number, and a bigger block can overrun them and crash the host.
    const int total = b.getNumSamples();
    const int chunk = juce::jmax (1, lastBlock);
    const int use = monoMode ? 1 : juce::jmin (8, b.getNumChannels());

    for (int start = 0; start < total; start += chunk)
    {
        const int n = juce::jmin (chunk, total - start);
        float* p[8] = {};
        for (int c = 0; c < use; ++c) p[c] = b.getWritePointer (c) + start;
        juce::AudioBuffer<float> sub (p, use, n);
        instance->processBlock (sub, m);
    }

    if (monoMode)
        for (int c = 1; c < b.getNumChannels(); ++c)          // copy the mono result to the other channels
            b.copyFrom (c, 0, b, 0, 0, total);
}

juce::MemoryBlock Vst3Node::saveState() const
{
    juce::MemoryBlock mb;
    instance->getStateInformation (mb);
    return mb;
}

void Vst3Node::loadState (const juce::MemoryBlock& m)
{
    if (m.getSize() > 0) instance->setStateInformation (m.getData(), (int) m.getSize());
}

// ---------------- Gain ----------------
void GainNode::process (juce::AudioBuffer<float>& b, juce::MidiBuffer&)
{
    if (! bypassed) b.applyGain (juce::Decibels::decibelsToGain (gainDb.load()));
}

juce::MemoryBlock GainNode::saveState() const
{
    float v = gainDb.load();
    return { &v, sizeof (v) };
}

void GainNode::loadState (const juce::MemoryBlock& m)
{
    if (m.getSize() == sizeof (float)) { float v; memcpy (&v, m.getData(), sizeof (v)); gainDb = v; }
}
}
