#include "Tone3000Client.h"

namespace nc
{
juce::var Tone3000Client::getJson (const juce::String& path, const juce::StringPairArray& query, juce::String& error)
{
    juce::URL url (baseUrl + path);
    for (auto& k : query.getAllKeys()) url = url.withParameter (k, query[k]);

    auto opts = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                    .withExtraHeaders ("Authorization: Bearer " + token + "\r\nAccept: application/json")
                    .withConnectionTimeoutMs (10000);
    if (auto in = url.createInputStream (opts))
    {
        auto parsed = juce::JSON::parse (in->readEntireStreamAsString());
        if (parsed.isVoid()) error = "Bad JSON from server";
        return parsed;
    }
    error = "Network error (offline, or invalid/expired token)";
    return {};
}

juce::Array<Tone3000Client::Tone> Tone3000Client::searchTones (const juce::String& q, juce::String& error)
{
    juce::Array<Tone> out;
    juce::StringPairArray qs;
    qs.set ("query", q);
    qs.set ("format", "nam");
    auto json = getJson ("/tones", qs, error);
    auto* data = json.getProperty ("data", {}).getArray();
    if (data == nullptr) { if (error.isEmpty()) error = "Unexpected response"; return out; }
    for (auto& t : *data)
        out.add ({ t["id"].toString(), t["title"].toString(), t["url"].toString(), t["format"].toString() });
    return out;
}

juce::Array<Tone3000Client::Model> Tone3000Client::modelsForTone (const juce::String& toneId, juce::String& error)
{
    juce::Array<Model> out;
    // The API serves one architecture version at a time (default v1); query each you support.
    for (auto arch : { "1", "2" })
    {
        juce::StringPairArray qs;
        qs.set ("tone_id", toneId);
        qs.set ("architecture_version", arch);
        auto json = getJson ("/models", qs, error);
        if (auto* data = json.getProperty ("data", {}).getArray())
            for (auto& m : *data)
                out.add ({ m["id"].toString(), m["name"].toString(), m["size"].toString(), m["model_url"].toString() });
    }
    return out;
}

juce::File Tone3000Client::download (const Model& m, const juce::File& dir, juce::String& error)
{
    dir.createDirectory();
    auto dest = dir.getChildFile (juce::File::createLegalFileName (m.name) + ".nam");
    juce::URL url (m.modelUrl);
    auto opts = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                    .withExtraHeaders ("Authorization: Bearer " + token)
                    .withConnectionTimeoutMs (15000);
    if (auto in = url.createInputStream (opts))
    {
        juce::FileOutputStream out (dest);
        if (out.openedOk()) { out.setPosition (0); out.truncate(); out.writeFromInputStream (*in, -1); return dest; }
        error = "Cannot write " + dest.getFullPathName();
        return {};
    }
    error = "Download failed";
    return {};
}
}
