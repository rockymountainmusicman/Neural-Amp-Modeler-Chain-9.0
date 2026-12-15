#pragma once
#include "Nodes.h"
#include <vector>

namespace nc
{
// Owns the ordered chain. GUI thread edits via the mutating calls; audio thread calls process().
// Edits take the lock; the audio thread uses try-lock and passes audio through if an edit is in flight.
class ChainEngine
{
public:
    void prepare (double sampleRate, int maxBlock, int numChannels);
    void process (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi);

    void add (std::unique_ptr<Node> n, int index = -1);
    void remove (int index);
    void move (int from, int to);
    void clear();

    // Run a function while holding the chain lock (audio passes dry meanwhile). Used for layout changes.
    void runLocked (const std::function<void()>& fn) { const juce::ScopedLock sl (lock); fn(); }

    int size() const;
    Node* get (int index) const;      // GUI thread only
    int totalLatency() const;

private:
    mutable juce::CriticalSection lock;
    std::vector<std::unique_ptr<Node>> nodes;
    double sr = 48000.0;
    int block = 512, channels = 2;
};
}
