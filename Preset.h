#pragma once
#include "ChainEngine.h"

namespace nc
{
class Vst3Host;   // fwd (see PluginProcessor.h)

// A preset is an XML tree: <Chain><Node type="nam" source="..." bypass="0" state="base64"/>...</Chain>
// VST3 nodes are re-created from their saved PluginDescription XML + state blob.
struct Preset
{
    static std::unique_ptr<juce::XmlElement> toXml (const ChainEngine& chain);
    static bool save (const ChainEngine& chain, const juce::File& file);
    static std::unique_ptr<juce::XmlElement> nodeToXml (const Node& node);

    // 'makeVst' creates a hosted plugin from a description (provided by the processor).
    using VstFactory = std::function<std::unique_ptr<Node> (const juce::PluginDescription&, juce::String& err)>;
    static std::unique_ptr<Node> nodeFromXml (const juce::XmlElement& e, const VstFactory& makeVst,
                                              juce::StringArray& warnings);
    // Independent copy of a slot (same model/IR/plugin + settings + bypass). Returns null on failure.
    static std::unique_ptr<Node> cloneNode (const Node& src, const VstFactory& makeVst, juce::String& err);
    static bool load (ChainEngine& chain, const juce::XmlElement& xml, const VstFactory& makeVst,
                      juce::StringArray& warnings);
    static bool loadFile (ChainEngine& chain, const juce::File& file, const VstFactory& makeVst,
                          juce::StringArray& warnings);
};
}
