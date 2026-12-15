#include "Preset.h"

namespace nc
{
static const char* typeName (NodeType t)
{
    switch (t) { case NodeType::Nam: return "nam"; case NodeType::Ir: return "ir";
                 case NodeType::Vst3: return "vst3"; case NodeType::Gain: return "gain"; }
    return "";
}

std::unique_ptr<juce::XmlElement> Preset::nodeToXml (const Node& nodeRef)
{
    auto* n = const_cast<Node*> (&nodeRef);
    auto e = std::make_unique<juce::XmlElement> ("Node");
    e->setAttribute ("type", typeName (n->type()));
    e->setAttribute ("source", n->source());
    e->setAttribute ("bypass", n->bypassed.load() ? 1 : 0);
    e->setAttribute ("state", n->saveState().toBase64Encoding());
    if (auto* v = dynamic_cast<Vst3Node*> (n))
    {
        e->setAttribute ("mono", v->isMono() ? 1 : 0);
        if (auto d = v->description().createXml()) e->addChildElement (d.release());
    }
    if (auto* nam = dynamic_cast<NamNode*> (n))
    {
        e->setAttribute ("inDb", (double) nam->inputGainDb.load());
        e->setAttribute ("outDb", (double) nam->outputGainDb.load());
    }
    return e;
}

std::unique_ptr<juce::XmlElement> Preset::toXml (const ChainEngine& chain)
{
    auto root = std::make_unique<juce::XmlElement> ("Chain");
    root->setAttribute ("version", 1);
    for (int i = 0; i < chain.size(); ++i)
        root->addChildElement (nodeToXml (*chain.get (i)).release());
    return root;
}

bool Preset::save (const ChainEngine& chain, const juce::File& file)
{
    auto xml = toXml (chain);
    return xml != nullptr && xml->writeTo (file);
}

std::unique_ptr<Node> Preset::nodeFromXml (const juce::XmlElement& e0, const VstFactory& makeVst,
                                           juce::StringArray& warnings)
{
    const auto* e = &e0;
    const auto type = e->getStringAttribute ("type");
    const auto source = e->getStringAttribute ("source");
    std::unique_ptr<Node> node;

    if (type == "nam")
    {
        auto n = std::make_unique<NamNode>();
        juce::String err;
        if (! n->loadModel (juce::File (source), err))
            warnings.add ("NAM model missing: " + source + " (" + err + ")");
        n->inputGainDb = (float) e->getDoubleAttribute ("inDb", 0.0);
        n->outputGainDb = (float) e->getDoubleAttribute ("outDb", 0.0);
        node = std::move (n);
    }
    else if (type == "ir")
    {
        auto n = std::make_unique<IrNode>();
        if (! n->loadIr (juce::File (source))) warnings.add ("IR missing: " + source);
        node = std::move (n);
    }
    else if (type == "gain")
        node = std::make_unique<GainNode>();
    else if (type == "vst3")
    {
        juce::PluginDescription d;
        if (auto* dx = e->getChildByName ("PLUGIN"); dx != nullptr && d.loadFromXml (*dx))
        {
            juce::String err;
            node = makeVst (d, err);
            if (node == nullptr) { warnings.add ("VST3 failed: " + d.name + " (" + err + ")"); return nullptr; }
            if (e->getBoolAttribute ("mono"))
                if (auto* v = dynamic_cast<Vst3Node*> (node.get()))
                    if (! v->setMono (true)) warnings.add (d.name + " could not be set to mono");
        }
        else { warnings.add ("VST3 entry has no description: " + source); return nullptr; }
    }
    else return nullptr;

    juce::MemoryBlock mb;
    mb.fromBase64Encoding (e->getStringAttribute ("state"));
    node->loadState (mb);
    node->bypassed = e->getBoolAttribute ("bypass");
    return node;
}

std::unique_ptr<Node> Preset::cloneNode (const Node& src, const VstFactory& makeVst, juce::String& err)
{
    juce::StringArray w;
    auto xml = nodeToXml (src);
    auto n = nodeFromXml (*xml, makeVst, w);
    if (n == nullptr || ! w.isEmpty()) err = w.joinIntoString ("; ");
    return n;
}

bool Preset::load (ChainEngine& chain, const juce::XmlElement& xml, const VstFactory& makeVst,
                   juce::StringArray& warnings)
{
    if (! xml.hasTagName ("Chain")) return false;
    chain.clear();
    for (auto* e : xml.getChildWithTagNameIterator ("Node"))
        if (auto node = nodeFromXml (*e, makeVst, warnings))
            chain.add (std::move (node));
    return true;
}

bool Preset::loadFile (ChainEngine& chain, const juce::File& file, const VstFactory& makeVst,
                       juce::StringArray& warnings)
{
    if (auto xml = juce::XmlDocument::parse (file)) return load (chain, *xml, makeVst, warnings);
    return false;
}
}
