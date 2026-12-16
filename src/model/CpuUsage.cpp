#include "model/CpuUsage.h"
#include "model/Racks.h"

namespace imp
{
namespace CpuUsage
{
double ofPlugin (te::Plugin& p)
{
    double usage = p.getCpuUsage();
    if (auto type = Racks::getType (p))
        for (auto inner : type->getPlugins())
            if (inner != nullptr && inner != &p)
                usage += inner->getCpuUsage();
    return usage;
}

double ofTrack (te::Track& t)
{
    if (t.isFrozen (te::Track::anyFreeze))
        return 0.0;
    if (auto at = dynamic_cast<te::AudioTrack*> (&t))
        if (at->isMuted (true) && ! at->processAudioNodesWhileMuted())
            return 0.0;

    double usage = 0.0;
    for (auto p : t.pluginList.getPlugins())
        usage += ofPlugin (*p);
    return usage;
}

double total (te::Engine& engine)
{
    return engine.getDeviceManager().getCpuUsage();
}

std::vector<Load> heaviest (te::Edit& edit, int maxCount, double minUsage)
{
    std::vector<Load> loads;
    for (auto t : te::getAllTracks (edit))
    {
        if (ofTrack (*t) <= 0.0)
            continue;
        for (auto p : t->pluginList.getPlugins())
        {
            const double u = ofPlugin (*p);
            if (u >= minUsage)
                loads.push_back ({ t, p, u });
        }
    }
    std::sort (loads.begin(), loads.end(), [] (const Load& a, const Load& b) { return a.usage > b.usage; });
    if ((int) loads.size() > maxCount)
        loads.resize ((size_t) std::max (0, maxCount));
    return loads;
}

juce::String describe (double usage)
{
    if (usage <= 0.0)  return {};
    if (usage < 0.01)  return "<1%";
    return juce::String (juce::roundToInt (usage * 100.0)) + "%";
}

int severity (double usage)
{
    return usage > 0.6 ? 2 : usage > 0.25 ? 1 : 0;
}
}

//==============================================================================
namespace PowerSaving
{
static std::atomic<bool> on { false };
static juce::File& settingsFileOverride()
{
    static juce::File f;
    return f;
}

juce::File getSettingsFile()
{
    if (settingsFileOverride() != juce::File())
        return settingsFileOverride();
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Imp").getChildFile ("economia.xml");
}

void setSettingsFile (const juce::File& f)   { settingsFileOverride() = f; }

bool isOn()   { return on.load(); }

int chooseBufferSize (const juce::Array<int>& available, int current)
{
    int best = 0;
    for (auto size : available)
        if (size >= 1024 && (best == 0 || size < best))
            best = size;
    if (best == 0)
        for (auto size : available)
            best = std::max (best, size);
    return std::max (best, current);
}

int numAudioThreads (int numCpus)
{
    numCpus = std::max (1, numCpus);
    return isOn() ? std::max (1, numCpus / 2) : numCpus;
}

int uiRate (int hz)
{
    return isOn() ? std::max (4, hz / 3) : hz;
}

static void save (int previousBuffer)
{
    juce::XmlElement xml ("ECONOMIA");
    xml.setAttribute ("on", isOn());
    xml.setAttribute ("previousBuffer", previousBuffer);
    getSettingsFile().getParentDirectory().createDirectory();
    xml.writeTo (getSettingsFile());
}

static int savedPreviousBuffer()
{
    if (auto xml = juce::XmlDocument::parse (getSettingsFile()))
        return xml->getIntAttribute ("previousBuffer", 0);
    return 0;
}

static void updateAudioThreads (te::Engine& engine)
{
    for (auto edit : engine.getActiveEdits().getEdits())
        if (edit != nullptr)
            if (auto context = edit->getCurrentPlaybackContext())
                context->updateNumCPUs();
}

void setOn (te::Engine& engine, bool shouldBeOn)
{
    auto& dm = engine.getDeviceManager().deviceManager;
    auto setup = dm.getAudioDeviceSetup();
    auto* device = dm.getCurrentAudioDevice();
    int previous = savedPreviousBuffer();

    if (shouldBeOn && ! isOn())
    {
        previous = device != nullptr ? device->getCurrentBufferSizeSamples() : 0;
        on = true;
        if (device != nullptr)
        {
            const int size = chooseBufferSize (device->getAvailableBufferSizes(), previous);
            if (size != previous)
            {
                setup.bufferSize = size;
                dm.setAudioDeviceSetup (setup, true);
            }
        }
    }
    else if (! shouldBeOn && isOn())
    {
        on = false;
        if (device != nullptr && previous > 0 && device->getAvailableBufferSizes().contains (previous)
             && device->getCurrentBufferSizeSamples() != previous)
        {
            setup.bufferSize = previous;
            dm.setAudioDeviceSetup (setup, true);
        }
        previous = 0;
    }
    updateAudioThreads (engine);
    save (previous);
}

void restore (te::Engine& engine)
{
    if (auto xml = juce::XmlDocument::parse (getSettingsFile()))
    {
        // The device keeps its own buffer size between sessions: only the flag comes back
        on = xml->getBoolAttribute ("on", false);
        updateAudioThreads (engine);
    }
}
}
}
