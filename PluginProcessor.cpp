#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>

// ---------- small helpers ----------
static float meanSquare (const float* d, int n)
{
    double s = 0.0;
    for (int i = 0; i < n; ++i) s += (double) d[i] * d[i];
    return (float) (s / juce::jmax (1, n));
}

static void updatePeak (std::atomic<float>& a, float v)
{
    if (v > a.load()) a.store (v);
}

static void applyGain (juce::AudioBuffer<float>& b, juce::SmoothedValue<float>& sm)
{
    const int n = b.getNumSamples(), c = b.getNumChannels();
    if (sm.isSmoothing())
    {
        for (int i = 0; i < n; ++i)
        {
            const float g = sm.getNextValue();
            for (int ch = 0; ch < c; ++ch) b.getWritePointer (ch)[i] *= g;
        }
    }
    else
        b.applyGain (sm.getTargetValue());
}

static const char* const kPrefix[2] = { "a_", "b_" };

// ---------- parameters ----------
static void addChannelParams (juce::AudioProcessorValueTreeState::ParameterLayout& l,
                              const juce::String& prefix, const juce::String& name, int defaultSrc, float defaultPan)
{
    using namespace juce;
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { prefix + "inGain", 1 }, name + " Input Gain",
                                                  NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f,
                                                  AudioParameterFloatAttributes().withLabel ("dB")));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { prefix + "outGain", 1 }, name + " Output Gain",
                                                  NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f,
                                                  AudioParameterFloatAttributes().withLabel ("dB")));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { prefix + "autoGain", 1 }, name + " Auto Gain", false));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { prefix + "input", 1 }, name + " Input",
                                                   StringArray { "Input 1", "Input 2", "Input 1+2" }, defaultSrc));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { prefix + "pan", 1 }, name + " Pan",
                                                  NormalisableRange<float> (-1.0f, 1.0f, 0.01f), defaultPan));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { prefix + "mute", 1 }, name + " Mute", false));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { prefix + "phase", 1 }, name + " Phase Invert", false));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { prefix + "solo", 1 }, name + " Solo", false));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { prefix + "gate", 1 }, name + " Noise Gate",
                                                  NormalisableRange<float> (-90.0f, -20.0f, 0.1f), -90.0f,
                                                  AudioParameterFloatAttributes()
                                                      .withStringFromValueFunction ([] (float v, int) { return v <= -89.5f ? String ("Off") : String (v, 1) + " dB"; })
                                                      .withValueFromStringFunction ([] (const String& s) { return s.containsIgnoreCase ("off") ? -90.0f : s.retainCharacters ("-0123456789.").getFloatValue(); })));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { prefix + "gateRel", 1 }, name + " Gate Release",
                                                  NormalisableRange<float> (10.0f, 1000.0f, 1.0f, 0.5f), 150.0f,
                                                  AudioParameterFloatAttributes().withLabel ("ms")));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { prefix + "vstMono", 1 }, name + " New VST3 as Mono", true));
}

juce::AudioProcessorValueTreeState::ParameterLayout NamChainProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    addChannelParams (l, "a_", "Ch A", 0, -1.0f);     // channel A: input 1, panned left
    addChannelParams (l, "b_", "Ch B", 1,  1.0f);     // channel B: input 2, panned right
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "masterGain", 1 }, "Master Gain",
                                                  NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f,
                                                  AudioParameterFloatAttributes().withLabel ("dB")));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "oversampling", 1 }, "Oversampling",
                                                   StringArray { "Off", "2x", "4x", "8x" }, 0));
    return l;
}

NamChainProcessor::NamChainProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
    formats.addFormat (new juce::VST3PluginFormat());
    if (auto xml = juce::XmlDocument::parse (pluginListFile()))
        knownPlugins.recreateFromXml (*xml);
    if (auto xml = juce::XmlDocument::parse (settingsFile()))
        openEmpty = xml->getBoolAttribute ("openEmpty", false);

    for (int i = 0; i < 2; ++i)
    {
        const juce::String p (kPrefix[i]);
        auto& cs = channels[i];
        cs.inDb   = apvts.getRawParameterValue (p + "inGain");
        cs.outDb  = apvts.getRawParameterValue (p + "outGain");
        cs.autoOn = apvts.getRawParameterValue (p + "autoGain");
        cs.src    = apvts.getRawParameterValue (p + "input");
        cs.pan    = apvts.getRawParameterValue (p + "pan");
        cs.mute   = apvts.getRawParameterValue (p + "mute");
        cs.phase  = apvts.getRawParameterValue (p + "phase");
        cs.solo   = apvts.getRawParameterValue (p + "solo");
        cs.gate    = apvts.getRawParameterValue (p + "gate");
        cs.gateRel = apvts.getRawParameterValue (p + "gateRel");
        cs.vstMono = apvts.getRawParameterValue (p + "vstMono");
    }
    masterParam = apvts.getRawParameterValue ("masterGain");
    osParam = apvts.getRawParameterValue ("oversampling");
    apvts.addParameterListener ("oversampling", this);
}

NamChainProcessor::~NamChainProcessor()
{
    cancelPendingUpdate();
    apvts.removeParameterListener ("oversampling", this);
}

void NamChainProcessor::setOpenEmpty (bool on)
{
    openEmpty = on;
    juce::XmlElement xml ("Settings");
    xml.setAttribute ("openEmpty", on ? 1 : 0);
    xml.writeTo (settingsFile());
}

juce::File NamChainProcessor::dataDir() const
{
    auto d = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("NamChain");
    d.createDirectory();
    return d;
}

bool NamChainProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && l.getMainInputChannelSet()  == juce::AudioChannelSet::stereo();
}

// ---------- oversampling / latency ----------
void NamChainProcessor::applyOversampling()
{
    const int idx = juce::jlimit (0, 3, (int) osParam->load());
    for (auto& cs : channels)
        if (idx > 0 && cs.oversamplers.size() < (size_t) idx) return;      // not prepared yet

    const int factor = 1 << idx;
    for (auto& cs : channels)
    {
        // Nodes are always prepared for the largest possible block (8x) so switching never overflows buffers.
        cs.chain.prepare (sr * factor, block * 8, 2);
        if (idx > 0) cs.oversamplers[(size_t) idx - 1]->reset();
    }
    activeOs.store (idx);
    updateLatency();
}

void NamChainProcessor::updateLatency()
{
    const int idx = activeOs.load();
    int worst = 0;
    for (auto& cs : channels)
    {
        int lat = cs.chain.totalLatency() / (1 << idx);
        if (idx > 0 && cs.oversamplers.size() >= (size_t) idx)
            lat += (int) std::ceil (cs.oversamplers[(size_t) idx - 1]->getLatencyInSamples());
        worst = juce::jmax (worst, lat);
    }
    setLatencySamples (worst + busChain.totalLatency());
}

void NamChainProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    sr = sampleRate;
    block = samplesPerBlock;

    inL.assign ((size_t) block, 0.0f);
    inR.assign ((size_t) block, 0.0f);
    inSum.assign ((size_t) block, 0.0f);

    masterSm.reset (sampleRate, 0.05);
    masterSm.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (masterParam->load()));

    for (auto& cs : channels)
    {
        cs.workL.assign ((size_t) block, 0.0f);
        cs.workR.assign ((size_t) block, 0.0f);
        cs.mono.assign ((size_t) block, 0.0f);

        cs.oversamplers.clear();
        for (int stages = 1; stages <= 3; ++stages)
        {
            auto o = std::make_unique<juce::dsp::Oversampling<float>> (
                (size_t) 2, (size_t) stages,
                juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, false);
            o->initProcessing ((size_t) block);
            cs.oversamplers.push_back (std::move (o));
        }

        cs.inSm.reset (sampleRate, 0.05);
        cs.outSm.reset (sampleRate, 0.05);
        cs.autoSm.reset (sampleRate, 0.3);
        cs.panLSm.reset (sampleRate, 0.03);
        cs.panRSm.reset (sampleRate, 0.03);
        cs.inSm.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (cs.inDb->load()));
        cs.outSm.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (cs.outDb->load()));
        cs.autoSm.setCurrentAndTargetValue (1.0f);
        cs.panLSm.setCurrentAndTargetValue (0.0f);
        cs.panRSm.setCurrentAndTargetValue (0.0f);
        cs.inMS = cs.outMS = 0.0f;
        cs.gEnv = 0.0f; cs.gGain = 1.0f; cs.gHold = 0; cs.gOpen = true;
        cs.autoDbTarget = 0.0f;
    }

    busChain.prepare (sampleRate, block, 2);        // the stereo bus always runs at the normal sample rate
    applyOversampling();
}

void NamChainProcessor::runChain (ChannelState& cs, juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const int idx = activeOs.load();
    if (idx == 0 || cs.oversamplers.size() < (size_t) idx || buffer.getNumSamples() > block)
    {
        cs.chain.process (buffer, midi);
        return;
    }

    auto& os = *cs.oversamplers[(size_t) idx - 1];
    juce::dsp::AudioBlock<float> in (buffer);
    auto up = os.processSamplesUp (in);

    float* ptrs[8] = {};
    const int ch = (int) juce::jmin ((size_t) 8, up.getNumChannels());
    for (int c = 0; c < ch; ++c) ptrs[c] = up.getChannelPointer ((size_t) c);
    juce::AudioBuffer<float> upBuf (ptrs, ch, (int) up.getNumSamples());

    cs.chain.process (upBuf, midi);
    os.processSamplesDown (in);
}

// Noise gate on the (mono) channel signal: instant-open, 40 ms hold, adjustable release, 4 dB hysteresis.
static void applyGate (ChannelState& cs, float* l, float* r, int n, double sr)
{
    const float thrDb = cs.gate->load();
    if (thrDb <= -89.5f)
    {
        cs.gOpen = true; cs.gGain = 1.0f; cs.gHold = 0; cs.gEnv = 0.0f;
        cs.gateGainDisp.store (1.0f);
        return;
    }
    const float openThr = juce::Decibels::decibelsToGain (thrDb);
    const float closeThr = openThr * 0.63f;
    const float envDecay = std::exp (-1.0f / (float) (sr * 0.010));
    const int holdSamples = (int) (sr * 0.040);
    const float atk = 1.0f - std::exp (-1.0f / (float) (sr * 0.001));
    const float rel = 1.0f - std::exp (-1.0f / (float) (sr * juce::jmax (0.005, (double) cs.gateRel->load() * 0.001)));

    for (int i = 0; i < n; ++i)
    {
        cs.gEnv = juce::jmax (std::abs (l[i]), cs.gEnv * envDecay);
        if (! cs.gOpen)
        {
            if (cs.gEnv > openThr) { cs.gOpen = true; cs.gHold = holdSamples; }
        }
        else if (cs.gEnv > closeThr) cs.gHold = holdSamples;
        else if (--cs.gHold <= 0) cs.gOpen = false;

        cs.gGain += ((cs.gOpen ? 1.0f : 0.0f) - cs.gGain) * (cs.gOpen ? atk : rel);
        l[i] *= cs.gGain;
        r[i] *= cs.gGain;
    }
    cs.gateGainDisp.store (cs.gGain);
}

// One channel strip: mono input -> input gain -> chain -> auto gain -> output gain -> cs.mono
void NamChainProcessor::processChannel (ChannelState& cs, const float* input, int n)
{
    float* ptrs[2] = { cs.workL.data(), cs.workR.data() };
    juce::AudioBuffer<float> w (ptrs, 2, n);
    juce::FloatVectorOperations::copy (cs.workL.data(), input, n);
    juce::FloatVectorOperations::copy (cs.workR.data(), input, n);   // chain nodes expect a stereo buffer

    const float alpha = 1.0f - std::exp (-(float) n / (float) (sr * 1.0));     // ~1 s loudness averaging

    cs.inSm.setTargetValue (juce::Decibels::decibelsToGain (cs.inDb->load()));
    applyGain (w, cs.inSm);
    updatePeak (cs.inPeak, w.getMagnitude (0, n));

    applyGate (cs, cs.workL.data(), cs.workR.data(), n, sr);                    // input noise gate (after input gain)

    {   // dry loudness, measured after the gate and without the input gain (so auto gain ignores both)
        const float g = juce::Decibels::decibelsToGain (cs.inDb->load());
        cs.inMS += alpha * (meanSquare (cs.workL.data(), n) / (g * g) - cs.inMS);
    }

    juce::MidiBuffer noMidi;
    runChain (cs, w, noMidi);

    cs.outMS += alpha * (meanSquare (cs.workL.data(), n) - cs.outMS);          // wet loudness
    if (cs.autoOn->load() > 0.5f)
    {
        if (cs.inMS > 1.0e-6f && cs.outMS > 1.0e-9f)                           // only adapt while there is signal
            cs.autoDbTarget = juce::jlimit (-18.0f, 18.0f, 10.0f * std::log10 (cs.inMS / cs.outMS));
    }
    else
        cs.autoDbTarget = 0.0f;
    cs.autoGainDb.store (cs.autoDbTarget);
    cs.autoSm.setTargetValue (juce::Decibels::decibelsToGain (cs.autoDbTarget));
    applyGain (w, cs.autoSm);

    cs.outSm.setTargetValue (juce::Decibels::decibelsToGain (cs.outDb->load()));
    applyGain (w, cs.outSm);
    updatePeak (cs.outPeak, w.getMagnitude (0, n));

    for (int i = 0; i < n; ++i)
        cs.mono[(size_t) i] = 0.5f * (cs.workL[(size_t) i] + cs.workR[(size_t) i]);
}

// ---------- audio ----------
void NamChainProcessor::processSub (juce::AudioBuffer<float>& sub)
{
    const int n = sub.getNumSamples();

    juce::FloatVectorOperations::copy (inL.data(), sub.getReadPointer (0), n);
    juce::FloatVectorOperations::copy (inR.data(), sub.getReadPointer (1), n);
    for (int i = 0; i < n; ++i) inSum[(size_t) i] = 0.5f * (inL[(size_t) i] + inR[(size_t) i]);

    if (tunerActive.load())                                   // tuner tap: raw input, before any gain
    {
        const float* t = tunerSource.load() == 1 ? inR.data() : inL.data();
        const int w = tunerWrite.load (std::memory_order_relaxed);
        for (int i = 0; i < n; ++i) tunerBuf[(size_t) ((w + i) & (kTunerBuf - 1))] = t[i];
        tunerWrite.store ((w + n) & (kTunerBuf - 1), std::memory_order_release);
    }

    sub.clear();

    float* outL = sub.getWritePointer (0);
    float* outR = sub.getWritePointer (1);

    const bool anySolo = channels[0].solo->load() > 0.5f || channels[1].solo->load() > 0.5f;

    for (auto& cs : channels)
    {
        const int src = (int) cs.src->load();
        const float* in = src == 0 ? inL.data() : src == 1 ? inR.data() : inSum.data();
        processChannel (cs, in, n);

        // constant-power pan (centre = -3 dB each side), mute fades to silence
        const float p = juce::jlimit (-1.0f, 1.0f, cs.pan->load());
        const float angle = (p + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
        const bool muted = cs.mute->load() > 0.5f;
        const bool soloed = cs.solo->load() > 0.5f;
        const bool audible = ! muted && (! anySolo || soloed);
        const float live = audible ? 1.0f : 0.0f;
        const float polarity = cs.phase->load() > 0.5f ? -1.0f : 1.0f;     // phase invert (after the chain)
        cs.panLSm.setTargetValue (std::cos (angle) * live * polarity);
        cs.panRSm.setTargetValue (std::sin (angle) * live * polarity);

        for (int i = 0; i < n; ++i)
        {
            const float gl = cs.panLSm.getNextValue();
            const float gr = cs.panRSm.getNextValue();
            outL[i] += cs.mono[(size_t) i] * gl;
            outR[i] += cs.mono[(size_t) i] * gr;
        }
    }

    // stereo bus: plugins here see the real stereo mix of A + B
    if (busChain.size() > 0)
    {
        juce::MidiBuffer noMidi;
        busChain.process (sub, noMidi);
    }

    // master fader + master meters
    const bool silenced = tunerActive.load() && tunerMute.load();
    masterSm.setTargetValue (silenced ? 0.0f : juce::Decibels::decibelsToGain (masterParam->load()));
    for (int i = 0; i < n; ++i)
    {
        const float g = masterSm.getNextValue();
        outL[i] *= g;
        outR[i] *= g;
    }
    updatePeak (masterPeakL, sub.getMagnitude (0, 0, n));
    updatePeak (masterPeakR, sub.getMagnitude (1, 0, n));
}

void NamChainProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int total = buffer.getNumSamples();
    if (total == 0) return;
    if (buffer.getNumChannels() < 2) { buffer.clear(); return; }

    // Hosts may send more samples than the prepared block size: process in chunks.
    for (int start = 0; start < total; start += block)
    {
        const int len = juce::jmin (block, total - start);
        float* p[2] = { buffer.getWritePointer (0) + start, buffer.getWritePointer (1) + start };
        juce::AudioBuffer<float> sub (p, 2, len);
        processSub (sub);
    }
}

void NamChainProcessor::copyTunerSamples (float* dest, int n) const
{
    n = juce::jlimit (1, kTunerBuf / 2, n);
    const int end = tunerWrite.load (std::memory_order_acquire);
    const int start = end - n;
    for (int i = 0; i < n; ++i) dest[i] = tunerBuf[(size_t) ((start + i) & (kTunerBuf - 1))];
}

juce::AudioProcessorEditor* NamChainProcessor::createEditor() { return new NamChainEditor (*this); }

// ---------- state / presets ----------
std::unique_ptr<juce::XmlElement> NamChainProcessor::buildStateXml (const juce::String& rootName)
{
    auto root = std::make_unique<juce::XmlElement> (rootName);
    for (int i = 0; i < 3; ++i)
        if (auto x = nc::Preset::toXml (chainOf (i)))
        {
            x->setAttribute ("channel", i);
            root->addChildElement (x.release());
        }
    if (auto paramXml = apvts.copyState().createXml())
        root->addChildElement (paramXml.release());
    return root;
}

bool NamChainProcessor::loadStateXml (const juce::XmlElement& xml, juce::StringArray& warnings, bool restoreChains)
{
    auto factory = [this] (const juce::PluginDescription& d, juce::String& e) { return createVst3Sync (d, e); };

    if (xml.hasTagName ("Chain"))                       // oldest single-chain format: goes to channel A
        return ! restoreChains || nc::Preset::load (channels[0].chain, xml, factory, warnings);

    if (! (xml.hasTagName ("NamChainState") || xml.hasTagName ("NamChainRig"))) return false;

    if (auto* p = xml.getChildByName (apvts.state.getType().toString()))
        apvts.replaceState (juce::ValueTree::fromXml (*p));

    for (auto* c : xml.getChildWithTagNameIterator ("Chain"))
    {
        if (! restoreChains) break;
        const int i = c->getIntAttribute ("channel", 0);
        if (i >= 0 && i < 3) nc::Preset::load (chainOf (i), *c, factory, warnings);
    }
    updateLatency();
    return true;
}

void NamChainProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    if (auto xml = buildStateXml ("NamChainState")) copyXmlToBinary (*xml, dest);
}

void NamChainProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
    {
        juce::StringArray warnings;
        loadStateXml (*xml, warnings, ! openEmpty.load());   // "Open empty" skips the saved chains
    }
}

bool NamChainProcessor::saveRigFile (const juce::File& f)
{
    auto xml = buildStateXml ("NamChainRig");
    return xml != nullptr && xml->writeTo (f);
}

bool NamChainProcessor::loadRigFile (const juce::File& f, juce::StringArray& warnings)
{
    if (auto xml = juce::XmlDocument::parse (f)) return loadStateXml (*xml, warnings);
    return false;
}

// ---------- VST3 hosting ----------
static juce::File findScannerExe()
{
#if JUCE_WINDOWS
    const juce::String exeName ("NamChainScanner.exe");
#else
    const juce::String exeName ("NamChainScanner");
#endif
    juce::Array<juce::File> candidates;
    candidates.add (juce::File::getSpecialLocation (juce::File::currentExecutableFile).getSiblingFile (exeName));
    candidates.add (juce::File::getSpecialLocation (juce::File::globalApplicationsDirectory).getChildFile ("NamChain").getChildFile (exeName));
    candidates.add (juce::File::getSpecialLocation (juce::File::currentApplicationFile).getSiblingFile (exeName));
    for (auto& f : candidates)
        if (f.existsAsFile()) return f;
    return {};
}

void NamChainProcessor::scanForVst3 (const juce::StringArray& extra)
{
    juce::VST3PluginFormat fmt;
    juce::FileSearchPath paths = fmt.getDefaultLocationsToSearch();
    for (auto& f : extra) paths.add (juce::File (f));

    const auto scanner = findScannerExe();
    auto blacklistFile = dataDir().getChildFile ("scan-blacklist.txt");

    if (! scanner.existsAsFile())
    {
        // Helper missing: fall back to scanning inside this process (a crashing plugin can still crash us).
        juce::PluginDirectoryScanner dirScanner (knownPlugins, fmt, paths, true, dataDir().getChildFile ("scan-deadmans"));
        juce::String name;
        while (dirScanner.scanNextFile (true, name)) {}
        if (auto xml = knownPlugins.createXml()) xml->writeTo (pluginListFile());
        return;
    }

    juce::StringArray blacklist;
    blacklistFile.readLines (blacklist);
    blacklist.removeEmptyStrings();

    const auto outFile = dataDir().getChildFile ("scan-result.xml");
    const auto files = fmt.searchPathsForPlugins (paths, true, false);

    for (auto& path : files)
    {
        if (blacklist.contains (path)) continue;
        if (knownPlugins.isListingUpToDate (path, fmt)) continue;

        outFile.deleteFile();
        juce::ChildProcess child;
        const auto cmd = scanner.getFullPathName().quoted() + " " + path.quoted() + " " + outFile.getFullPathName().quoted();
        bool ok = child.start (cmd) && child.waitForProcessToFinish (40000);

        if (! ok)                         // hung (or could not start): kill it and remember the plugin as bad
        {
            child.kill();
            blacklist.addIfNotAlreadyThere (path);
            continue;
        }
        if (child.getExitCode() != 0 || ! outFile.existsAsFile())   // crashed
        {
            blacklist.addIfNotAlreadyThere (path);
            continue;
        }
        if (auto xml = juce::XmlDocument::parse (outFile))
            for (auto* e : xml->getChildIterator())
            {
                juce::PluginDescription d;
                if (d.loadFromXml (*e)) knownPlugins.addType (d);
            }
    }
    outFile.deleteFile();
    lastScanSkipped = blacklist.size();
    blacklistFile.replaceWithText (blacklist.joinIntoString ("\n"));
    if (auto xml = knownPlugins.createXml()) xml->writeTo (pluginListFile());
}

std::unique_ptr<nc::Node> NamChainProcessor::createVst3Sync (const juce::PluginDescription& d, juce::String& err)
{
    auto inst = formats.createPluginInstance (d, sr, block, err);
    if (inst == nullptr) return nullptr;
    return std::make_unique<nc::Vst3Node> (std::move (inst), d);
}

std::unique_ptr<nc::Node> NamChainProcessor::cloneNode (const nc::Node& n, juce::String& err)
{
    auto factory = [this] (const juce::PluginDescription& d, juce::String& e) { return createVst3Sync (d, e); };
    return nc::Preset::cloneNode (n, factory, err);
}

void NamChainProcessor::addVst3Async (int channelIndex, const juce::PluginDescription& d,
                                      std::function<void (juce::String)> done)
{
    const int ci = juce::jlimit (0, 2, channelIndex);          // 0 = A, 1 = B, 2 = stereo bus
    formats.createPluginInstanceAsync (d, sr, block,
        [this, d, done, ci] (std::unique_ptr<juce::AudioPluginInstance> inst, const juce::String& err)
        {
            if (inst == nullptr) { done (err); return; }
            auto node = std::make_unique<nc::Vst3Node> (std::move (inst), d);
            if (ci < 2 && channels[ci].vstMono->load() > 0.5f)    // channel strips: mono insert by default
                node->setMono (true);
            chainOf (ci).add (std::move (node));
            updateLatency();
            done ({});
        });
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new NamChainProcessor(); }
