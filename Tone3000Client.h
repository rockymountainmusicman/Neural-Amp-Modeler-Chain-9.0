#pragma once
#include <juce_core/juce_core.h>

namespace nc
{
// Thin client for the TONE3000 API (v1). Auth is OAuth 2.0 + PKCE with a partner public key
// (see https://www.tone3000.com/api, which also sets design requirements and commercial terms
// your integration must follow). Endpoint paths/params below follow the community Rust client
// docs and MUST be verified against the official docs before shipping.
// All calls are blocking: run them on a background thread (juce::Thread / ThreadPool).
class Tone3000Client
{
public:
    struct Tone  { juce::String id, title, url, format; };
    struct Model { juce::String id, name, size, modelUrl; };

    void setAccessToken (const juce::String& t) { token = t; }
    void setBaseUrl (const juce::String& u) { baseUrl = u; }

    juce::Array<Tone>  searchTones (const juce::String& query, juce::String& error);
    juce::Array<Model> modelsForTone (const juce::String& toneId, juce::String& error);
    // Downloads model_url into destDir and returns the file (invalid File on failure).
    juce::File download (const Model& m, const juce::File& destDir, juce::String& error);

private:
    juce::var getJson (const juce::String& path, const juce::StringPairArray& query, juce::String& error);
    juce::String token;
    juce::String baseUrl { "https://www.tone3000.com/api/v1" };   // verify
};
}
