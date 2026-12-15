#include "ChainEngine.h"

namespace nc
{
void ChainEngine::prepare (double s, int b, int c)
{
    const juce::ScopedLock sl (lock);
    sr = s; block = b; channels = c;
    for (auto& n : nodes) n->prepare (sr, block, channels);
}

void ChainEngine::process (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const juce::ScopedTryLock tl (lock);
    if (! tl.isLocked()) return;               // edit in progress: pass dry for one block
    for (auto& n : nodes) n->process (buffer, midi);
}

void ChainEngine::add (std::unique_ptr<Node> n, int index)
{
    n->prepare (sr, block, channels);          // prepare outside the lock where possible
    const juce::ScopedLock sl (lock);
    if (index < 0 || index > (int) nodes.size()) nodes.push_back (std::move (n));
    else nodes.insert (nodes.begin() + index, std::move (n));
}

void ChainEngine::remove (int i)
{
    std::unique_ptr<Node> dead;
    {
        const juce::ScopedLock sl (lock);
        if (i < 0 || i >= (int) nodes.size()) return;
        dead = std::move (nodes[(size_t) i]);
        nodes.erase (nodes.begin() + i);
    }                                          // destroyed outside the lock
}

void ChainEngine::move (int from, int to)
{
    const juce::ScopedLock sl (lock);
    const int n = (int) nodes.size();
    if (from < 0 || from >= n || to < 0 || to >= n || from == to) return;
    auto node = std::move (nodes[(size_t) from]);
    nodes.erase (nodes.begin() + from);
    nodes.insert (nodes.begin() + to, std::move (node));
}

void ChainEngine::clear()
{
    std::vector<std::unique_ptr<Node>> old;
    { const juce::ScopedLock sl (lock); old.swap (nodes); }
}

int ChainEngine::size() const { const juce::ScopedLock sl (lock); return (int) nodes.size(); }
Node* ChainEngine::get (int i) const
{
    const juce::ScopedLock sl (lock);
    return (i >= 0 && i < (int) nodes.size()) ? nodes[(size_t) i].get() : nullptr;
}

int ChainEngine::totalLatency() const
{
    const juce::ScopedLock sl (lock);
    int t = 0;
    for (auto& n : nodes) t += n->latencySamples();
    return t;
}
}
