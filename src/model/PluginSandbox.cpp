#include "PluginSandbox.h"
#include "SandboxOS.h"
#include "PluginGuard.h"
#include <map>
#include <mutex>
#include <new>
#include <thread>

namespace imp
{
namespace
{
    const char* const commandLineID = "impsandbox";
    constexpr int maxBlock = 4096, maxChannels = 2, maxParamChanges = 512, midiBytes = 32768;

    /** What the two processes share: one audio block going in and coming back. The Imp
        fills it, bumps request and posts the semaphore; the plugin's process answers by
        setting done to the same number. */
    struct Shared
    {
        std::atomic<uint32_t> request, done;
        std::atomic<int32_t> quit, crashed;
        int32_t numSamples, numParamChanges, midiInBytes, midiOutBytes;
        int32_t flags, sigNum, sigDen, reserved;
        double sampleRate, bpm, timeSeconds, ppq, ppqBar, loopStartPpq, loopEndPpq;
        int64_t timeSamples;
        struct ParamChange { int32_t index; float value; } params[maxParamChanges];
        uint8_t midiIn[midiBytes], midiOut[midiBytes];
        float audio[maxChannels][maxBlock];
    };
    enum Flags { isPlayingFlag = 1, isLoopingFlag = 2, isRecordingFlag = 4, isRenderingFlag = 8 };
    static_assert (std::atomic<uint32_t>::is_always_lock_free && std::atomic<int32_t>::is_always_lock_free,
                   "shared memory needs lock-free atomics");

    // MIDI in shared memory: [int32 sample][uint16 size][bytes] ...
    bool writeMidi (uint8_t* area, int32_t& used, int32_t sample, const uint8_t* data, int size)
    {
        if (size <= 0 || size > 0xffff || used + 6 + size > midiBytes)
            return false;
        const auto s = (uint16_t) size;
        std::memcpy (area + used, &sample, 4);
        std::memcpy (area + used + 4, &s, 2);
        std::memcpy (area + used + 6, data, (size_t) size);
        used += 6 + size;
        return true;
    }

    template <typename Fn>
    void readMidi (const uint8_t* area, int32_t used, Fn&& fn)
    {
        used = juce::jlimit (0, midiBytes, used);
        for (int pos = 0; pos + 6 <= used;)
        {
            int32_t sample = 0;
            uint16_t size = 0;
            std::memcpy (&sample, area + pos, 4);
            std::memcpy (&size, area + pos + 4, 2);
            if (pos + 6 + size > used)
                break;
            fn (sample, area + pos + 6, (int) size);
            pos += 6 + size;
        }
    }

    juce::MemoryBlock toBlock (const juce::ValueTree& v)
    {
        juce::MemoryOutputStream out;
        v.writeToStream (out);
        return out.getMemoryBlock();
    }

    juce::ValueTree fromBlock (const juce::MemoryBlock& mb)
    {
        return juce::ValueTree::readFromData (mb.getData(), mb.getSize());
    }

    juce::MemoryBlock binary (const juce::var& v)
    {
        if (auto* mb = v.getBinaryData())
            return *mb;
        return {};
    }

    juce::File sharedFolder()
    {
       #if JUCE_LINUX
        juce::File shm ("/dev/shm");
        if (shm.isDirectory() && shm.hasWriteAccess())
            return shm;
       #endif
        return juce::File::getSpecialLocation (juce::File::tempDirectory);
    }

    /** Files left by an Imp that crashed. */
    void removeStaleFiles()
    {
        static bool done = false;
        if (std::exchange (done, true))
            return;
        const auto dayAgo = juce::Time::getCurrentTime() - juce::RelativeTime::days (1);
        for (auto& f : sharedFolder().findChildFiles (juce::File::findFiles, false, "imp-sandbox-*.mem"))
            if (f.getLastModificationTime() < dayAgo)
                f.deleteFile();
    }

    juce::File& settingsFileOverride()   { static juce::File f; return f; }
    juce::File& executableOverride()     { static juce::File f; return f; }

    juce::File settingsFile()
    {
        if (settingsFileOverride() != juce::File())
            return settingsFileOverride();
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("Imp").getChildFile ("plugins-isolados.xml");
    }
}

//==============================================================================
/** The Imp's side of one plugin process. Lives as long as its plugin; a crashed or hung
    process is replaced by a new one (a new "generation") using the same shared memory. */
struct SandboxedPlugin::Process : public juce::ReferenceCountedObject
{
    using Ptr = juce::ReferenceCountedObjectPtr<Process>;

    /** Lets messages from other threads find the plugin, while it exists. */
    struct Link
    {
        SandboxedPlugin* owner = nullptr;   // message thread only
    };

    struct Coordinator : public juce::ChildProcessCoordinator
    {
        Coordinator (Process& p, int g) : process (p), generation (g) {}
        ~Coordinator() override        { killWorkerProcess(); }

        void handleMessageFromWorker (const juce::MemoryBlock& mb) override    { process.messageFromChild (generation, mb); }
        void handleConnectionLost() override                                   { process.connectionLost (generation); }

        Process& process;
        const int generation;
    };

    explicit Process (SandboxedPlugin& p)
    {
        link->owner = &p;
        removeStaleFiles();

        for (int attempt = 0; attempt < 5 && ! signal.isOpen(); ++attempt)
        {
            id = juce::String::toHexString (juce::Random::getSystemRandom().nextInt64()).paddedLeft ('0', 16).substring (0, 16);
            signalName = "imp" + id;
            signal.create (signalName.toRawUTF8());
        }

        memoryFile = sharedFolder().getChildFile ("imp-sandbox-" + id + ".mem");
        juce::MemoryBlock zeros (sizeof (Shared), true);
        if (memoryFile.replaceWithData (zeros.getData(), zeros.getSize()))
        {
            mapped = std::make_unique<juce::MemoryMappedFile> (memoryFile, juce::MemoryMappedFile::readWrite, false);
            if (mapped->getData() != nullptr && mapped->getSize() >= sizeof (Shared))
                shared = new (mapped->getData()) Shared {};
        }
    }

    ~Process() override
    {
        closing = true;
        stopChild (false);
        if (shared != nullptr)
        {
            shared->quit = 1;
            signal.post();
        }
        signal.close();
        sandbox::Signal::unlink (signalName.toRawUTF8());
        shared = nullptr;
        mapped.reset();
        memoryFile.deleteFile();
    }

    bool isUsable() const   { return shared != nullptr && signal.isOpen(); }

    /** Its crash handler ran, or the process is gone. */
    bool hasDied() const;

    /** Starts the program and connects (background thread). */
    bool launch (int gen)
    {
        auto c = std::make_unique<Coordinator> (*this, gen);
        if (! c->launchWorkerProcess (PluginSandbox::getExecutable(), commandLineID, 10000, 0))
            return false;

        const juce::ScopedLock sl (coordinatorLock);
        if (gen != generation.load())
            return false;   // stopped meanwhile: c closes it
        coordinator = std::move (c);
        connected = true;
        return true;
    }

    /** Closes the current process. force: kill it now (it is hung); otherwise it is asked
        to close its plugin, and killed if it is still there a few seconds later. */
    void stopChild (bool force)
    {
        ++generation;
        std::unique_ptr<Coordinator> old;
        {
            const juce::ScopedLock sl (coordinatorLock);
            old = std::move (coordinator);
        }
        connected = false;
        failAllPending();

        const int p = pid.exchange (0);
        if (force && p > 0)
            sandbox::killProcess (p);
        old.reset();   // sends the kill message

        if (! force && p > 0)
            std::thread ([p]
            {
                for (int i = 0; i < 40 && sandbox::isProcessRunning (p); ++i)
                    std::this_thread::sleep_for (std::chrono::milliseconds (100));
                if (sandbox::isProcessRunning (p))
                    sandbox::killProcess (p);
            }).detach();
    }

    bool send (const juce::ValueTree& msg)
    {
        const juce::ScopedLock sl (coordinatorLock);
        return coordinator != nullptr && connected.load() && coordinator->sendMessageToWorker (toBlock (msg));
    }

    /** Sends and waits for the answer (never on the pipe's own thread). Invalid on timeout. */
    juce::ValueTree request (juce::ValueTree msg, int timeoutMs)
    {
        auto p = std::make_shared<Pending>();
        int requestId = 0;
        {
            const juce::ScopedLock sl (pendingLock);
            requestId = nextRequest++;
            pending[requestId] = p;
        }
        msg.setProperty ("replyTo", requestId, nullptr);
        if (send (msg))
            p->done.wait (timeoutMs);

        const juce::ScopedLock sl (pendingLock);
        pending.erase (requestId);
        return p->reply;
    }

    void messageFromChild (int gen, const juce::MemoryBlock& mb)   // the pipe's thread
    {
        if (closing || gen != generation.load())
            return;
        auto v = fromBlock (mb);
        if (! v.isValid())
            return;

        if (v.hasType ("hello"))   // sent as soon as it connects: its pid, for watching it
        {
            pid = (int) v["pid"];
            return;
        }

        if (v.hasProperty ("replyTo"))
        {
            const juce::ScopedLock sl (pendingLock);
            if (auto it = pending.find ((int) v["replyTo"]); it != pending.end())
            {
                it->second->reply = v;
                it->second->done.signal();
            }
            return;
        }

        juce::MessageManager::callAsync ([l = link, gen, v]
        {
            if (auto o = l->owner; o != nullptr && o->process->generation.load() == gen)
                o->handleAsyncMessage (v);
        });
    }

    void connectionLost (int gen)   // the pipe's thread or the message thread
    {
        if (closing || gen != generation.load())
            return;
        connected = false;
        failAllPending();
        juce::MessageManager::callAsync ([l = link, gen]
        {
            if (auto o = l->owner; o != nullptr && o->process->generation.load() == gen)
                o->processDied();
        });
    }

    void failAllPending()
    {
        const juce::ScopedLock sl (pendingLock);
        for (auto& p : pending)
            p.second->done.signal();
    }

    //==============================================================================
    enum class Result { ok, busy, late, gone };

    /** Audio thread: hands over the block in shared memory and waits for the answer. */
    Result roundTrip (double timeoutMs)
    {
        if (! connected.load())
            return Result::gone;
        if (shared->done.load (std::memory_order_acquire) != lastSent)
            return Result::busy;   // still working on an older block

        const auto seq = ++lastSent;
        sentAtMs = juce::Time::getMillisecondCounterHiRes();
        shared->request.store (seq, std::memory_order_release);
        signal.post();

        for (int i = 0;; ++i)
        {
            if (shared->done.load (std::memory_order_acquire) == seq)
                return Result::ok;
            if (! connected.load() || shared->crashed.load() != 0)
                return Result::gone;
            if (i < 64)
                {}
            else if (i < 4000)
                std::this_thread::yield();
            else
                std::this_thread::sleep_for (std::chrono::microseconds (50));
            if ((i & 7) == 7 && juce::Time::getMillisecondCounterHiRes() - sentAtMs > timeoutMs)
                return Result::late;
        }
    }

    //==============================================================================
    std::shared_ptr<Link> link = std::make_shared<Link>();
    juce::String id, signalName;
    juce::File memoryFile;
    std::unique_ptr<juce::MemoryMappedFile> mapped;
    Shared* shared = nullptr;
    sandbox::Signal signal;

    juce::CriticalSection coordinatorLock;
    std::unique_ptr<Coordinator> coordinator;
    std::atomic<int> generation { 0 }, pid { 0 };
    std::atomic<bool> connected { false }, closing { false };

    struct Pending
    {
        juce::WaitableEvent done;
        juce::ValueTree reply;
    };
    juce::CriticalSection pendingLock;
    std::map<int, std::shared_ptr<Pending>> pending;
    int nextRequest = 1;

    uint32_t lastSent = 0;     // audio thread
    double sentAtMs = 0.0;     // audio thread
};

//==============================================================================
const char* SandboxedPlugin::xmlTypeName = "impSandbox";

juce::ValueTree SandboxedPlugin::create (const juce::PluginDescription& d)
{
    juce::ValueTree v (te::IDs::PLUGIN);
    v.setProperty (te::IDs::type, xmlTypeName, nullptr);
    v.setProperty (te::IDs::uniqueId, juce::String::toHexString (d.uniqueId), nullptr);
    v.setProperty (te::IDs::uid, juce::String::toHexString (d.deprecatedUid), nullptr);
    v.setProperty (te::IDs::filename, d.fileOrIdentifier, nullptr);
    v.setProperty (te::IDs::name, d.name, nullptr);
    v.setProperty (te::IDs::manufacturer, d.manufacturerName, nullptr);
    if (auto xml = d.createXml())
        v.setProperty ("impDesc", xml->toString (juce::XmlElement::TextFormat().singleLine().withoutHeader()), nullptr);
    return v;
}

SandboxedPlugin::SandboxedPlugin (te::PluginCreationInfo info)
    : te::Plugin (info)
{
    if (auto xml = juce::parseXML (state["impDesc"].toString()))
        desc.loadFromXml (*xml);

    if (desc.fileOrIdentifier.isEmpty())   // written by Tracktion's own plugin ("vst")
    {
        desc.name = state[te::IDs::name].toString();
        desc.manufacturerName = state[te::IDs::manufacturer].toString();
        desc.fileOrIdentifier = state[te::IDs::filename].toString();
        desc.uniqueId = state[te::IDs::uniqueId].toString().getHexValue32();
        desc.deprecatedUid = state[te::IDs::uid].toString().getHexValue32();
        desc.pluginFormatName = desc.fileOrIdentifier.endsWithIgnoreCase (".vst3") ? "VST3" : "AudioUnit";
    }

    // Tracktion's in-process plugin can end up with the binary inside a VST3 bundle as its
    // file, which no scan or format takes
    if (desc.pluginFormatName == "VST3" && juce::File::isAbsolutePath (desc.fileOrIdentifier))
        for (auto f = juce::File (desc.fileOrIdentifier); f.getParentDirectory() != f; f = f.getParentDirectory())
            if (f.hasFileExtension (".vst3"))
            {
                desc.fileOrIdentifier = f.getFullPathName();
                break;
            }

    // The scan may know it better (moved file, new version)
    for (auto& d : engine.getPluginManager().knownPluginList.getTypes())
        if (d.pluginFormatName == desc.pluginFormatName
             && ((desc.uniqueId != 0 && d.uniqueId == desc.uniqueId) || d.fileOrIdentifier == desc.fileOrIdentifier)
             && (d.fileOrIdentifier == desc.fileOrIdentifier || ! juce::File::isAbsolutePath (desc.fileOrIdentifier)
                  || ! juce::File (desc.fileOrIdentifier).exists()))
        {
            desc = d;
            break;
        }

    savedState.fromBase64Encoding (state[te::IDs::state].toString());

    position = std::make_unique<te::tempo::Sequence::Position> (te::createPosition (edit.tempoSequence));
    loopStart = std::make_unique<te::tempo::Sequence::Position> (te::createPosition (edit.tempoSequence));
    loopEnd = std::make_unique<te::tempo::Sequence::Position> (te::createPosition (edit.tempoSequence));

    process = new Process (*this);
    wasInEdit = state.getParent().isValid();
    startTimer (250);

    if (! process->isUsable())
        setStatus (Status::failed, juce::String::fromUTF8 ("Não consegui preparar a memória compartilhada com o plugin."));
    else if (PluginGuard::isSafeMode() || ! edit.shouldLoadPlugins())
        setStatus (Status::off, juce::String::fromUTF8 ("Modo seguro: plugins de terceiros desligados."));
    else
        start();
}

SandboxedPlugin::~SandboxedPlugin()
{
    stopTimer();
    cancelPendingUpdate();
    notifyListenersOfDeletion();
    process->link->owner = nullptr;
    process->stopChild (false);
    process = nullptr;
}

double SandboxedPlugin::getLatencySeconds()
{
    return sampleRate > 0.0 ? latencySamples.load() / sampleRate : 0.0;
}

int SandboxedPlugin::getProcessId() const
{
    return process != nullptr ? process->pid.load() : 0;
}

//==============================================================================
juce::ValueTree SandboxedPlugin::createLoadMessage()
{
    const double rate = sampleRate > 0.0 ? sampleRate : 44100.0;
    const int block = juce::jlimit (16, maxBlock, blockSizeSamples > 0 ? blockSizeSamples : 512);
    preparedRate = rate;
    preparedBlock = block;

    juce::ValueTree m ("load");
    if (auto xml = desc.createXml())
        m.setProperty ("desc", xml->toString(), nullptr);
    m.setProperty ("rate", rate, nullptr);
    m.setProperty ("block", block, nullptr);
    m.setProperty ("state", savedState, nullptr);
    m.setProperty ("memory", process->memoryFile.getFullPathName(), nullptr);
    m.setProperty ("signal", process->signalName, nullptr);
    return m;
}

void SandboxedPlugin::start()
{
    JUCE_ASSERT_MESSAGE_THREAD
    hangReported = false;
    editorShowing = false;
    setStatus (Status::starting, {});

    Process::Ptr p = process;
    p->stopChild (true);   // whatever is left of an older one
    if (p->shared != nullptr)
        p->shared->crashed = 0;   // the new one starts clean
    const int gen = p->generation.load();
    auto msg = createLoadMessage();

    juce::Thread::launch ([p, gen, msg]
    {
        juce::ValueTree reply;
        juce::String error;
        if (! p->launch (gen))
            error = juce::String::fromUTF8 ("Não consegui abrir o processo do plugin.");
        else if (reply = p->request (msg, 120000); ! reply.isValid())
            error = p->connected.load() ? juce::String::fromUTF8 ("O plugin demorou demais para abrir.")
                                        : juce::String::fromUTF8 ("O plugin travou ao abrir.");

        juce::MessageManager::callAsync ([l = p->link, gen, reply, error]
        {
            auto o = l->owner;
            if (o == nullptr || o->process->generation.load() != gen)
                return;
            if (error.isEmpty())
                o->loaded (reply);
            else if (o->status.load() == Status::starting)
            {
                o->process->stopChild (true);
                o->setStatus (Status::failed, error);
            }
        });
    });
}

void SandboxedPlugin::loaded (const juce::ValueTree& reply)
{
    if (! (bool) reply["ok"])
    {
        process->stopChild (false);
        setStatus (Status::failed, juce::String::fromUTF8 ("Não consegui abrir o plugin: ") + reply["error"].toString());
        return;
    }

    process->pid = (int) reply["pid"];
    const bool midiChanged = acceptsMidi.exchange ((bool) reply["midiIn"]) != (bool) reply["midiIn"];
    const bool latencyChanged = latencySamples.exchange ((int) reply["latency"]) != (int) reply["latency"];
    auto list = reply.getChildWithName ("params");

    if (params.empty())
    {
        std::map<juce::String, int> usedNames;
        for (auto p : list)
        {
            auto par = std::make_unique<Param>();
            par->index = p["i"];

            auto name = p["n"].toString();
            if (name.isEmpty())
                name = "Unnamed";
            if (const int count = ++usedNames[name]; count > 1)
                name << " (" << count << ")";

            te::AutomatableParameter::Ptr ap (new te::AutomatableParameter (p["id"].toString(), name, *this, { 0.0f, 1.0f }));
            ap->valueToStringFunction = [pp = par.get()] (float v)
            {
                if (pp->text.isNotEmpty() && std::abs (v - pp->textValue) < 1.0e-5f)
                    return pp->text;
                return juce::String (juce::roundToInt (v * 100.0f)) + "%";
            };
            ap->stringToValueFunction = [] (const juce::String& s) { return juce::jlimit (0.0f, 1.0f, s.getFloatValue() / 100.0f); };
            addAutomatableParameter (ap);

            const float v = p["v"];
            par->text = p["t"].toString();
            par->textValue = v;
            par->sent = v;
            ap->setParameter (v, juce::dontSendNotification);
            par->param = ap;
            paramByIndex[par->index] = par.get();
            params.push_back (std::move (par));
        }

        restoreChangedParametersFromState();
        rebuildParameterTree();
        numParamsReady = (int) params.size();
    }
    else
    {
        // A new process starts from the saved state: what it reports is what it has
        for (auto p : list)
            if (auto it = paramByIndex.find ((int) p["i"]); it != paramByIndex.end())
            {
                it->second->sent = (float) p["v"];
                it->second->text = p["t"].toString();
                it->second->textValue = p["v"];
            }
    }

    setStatus (Status::running, {});
    if (editorWanted.exchange (false))
        showEditor();

    // The engine may have changed rate or block size while the plugin was opening
    if (sampleRate > 0.0)
        prepareIfNeeded (sampleRate, blockSizeSamples);

    if (midiChanged || latencyChanged || list.getNumChildren() > 0)
        edit.restartPlayback();
}

namespace
{
    juce::Array<PluginSandbox::Report>& reports()   { static juce::Array<PluginSandbox::Report> r; return r; }
}

void SandboxedPlugin::setStatus (Status s, const juce::String& why)
{
    status = s;
    problem = why;
    if (s == Status::crashed || s == Status::hung)
    {
        auto track = getOwnerTrack();
        reports().add ({ getName(), track != nullptr ? track->getName() : juce::String(), why });
        if (reports().size() > 20)
            reports().removeRange (0, reports().size() - 20);
    }
    if (onStatusChange)
        onStatusChange();
}

void SandboxedPlugin::processDied()
{
    const auto s = status.load();
    if (s == Status::hung || s == Status::off || s == Status::failed)
        return;   // closed on purpose

    process->stopChild (true);
    editorShowing = false;
    setStatus (Status::crashed, s == Status::starting
                                  ? juce::String::fromUTF8 ("O plugin travou ao abrir e foi fechado. O Imp continua tocando.")
                                  : juce::String::fromUTF8 ("O plugin travou e foi fechado. O Imp continua tocando; use Recarregar."));
}

bool SandboxedPlugin::Process::hasDied() const
{
    if (shared != nullptr && shared->crashed.load() != 0)
        return true;
    const int p = pid.load();
    return p > 0 && connected.load() && ! sandbox::isProcessRunning (p);
}

void SandboxedPlugin::handleAsyncUpdate()
{
    if (status.load() != Status::running)
        return;
    if (process->hasDied())   // not hung but gone (the pipe may not have said so yet)
        return processDied();
    process->stopChild (true);
    editorShowing = false;
    setStatus (Status::hung, juce::String::fromUTF8 ("O plugin parou de responder e foi fechado. O Imp continua tocando; use Recarregar."));
}

void SandboxedPlugin::valueTreeParentChanged (juce::ValueTree& v)
{
    te::Plugin::valueTreeParentChanged (v);
    if (v == state && state.getParent().isValid())
        wasInEdit = true;
}

void SandboxedPlugin::timerCallback()
{
    // Taken out of the project (deleted, or swapped by setIsolated) but still kept by the
    // undo history or the audio graph: its process isn't needed any more. Undo brings
    // the same object back, which then opens it again.
    const bool inEdit = state.getParent().isValid();
    if (inEdit)
    {
        wasInEdit = true;
        ticksOutOfEdit = 0;
        if (std::exchange (closedOutOfEdit, false))
            restart();
    }
    else if (wasInEdit && ! closedOutOfEdit && ++ticksOutOfEdit >= 8)
    {
        const auto s = status.load();
        if (s == Status::running || s == Status::starting)
        {
            closedOutOfEdit = true;
            if (s == Status::running)
                if (auto mb = fetchState (2000); mb.getSize() > 0)
                    savedState = mb;
            editorWanted = false;
            editorShowing = false;
            process->stopChild (false);
            setStatus (Status::off, {});
        }
        return;
    }

    // On Windows the pipe doesn't tell when the other side dies (JUCE waits for it to
    // reconnect), so the process itself is watched
    const auto s = status.load();
    if (s != Status::running && s != Status::starting)
        return;
    if (process->hasDied())
        process->connectionLost (process->generation.load());
}

void SandboxedPlugin::restart()
{
    JUCE_ASSERT_MESSAGE_THREAD
    if (! process->isUsable())
        return;
    if (status.load() == Status::running)
        if (auto mb = fetchState (3000); mb.getSize() > 0)
            savedState = mb;
    start();
}

bool SandboxedPlugin::waitUntilStarted (int timeoutMs)
{
    const auto end = juce::Time::getMillisecondCounterHiRes() + timeoutMs;
    while (status.load() == Status::starting && juce::Time::getMillisecondCounterHiRes() < end)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
    return status.load() == Status::running;
}

void SandboxedPlugin::handleAsyncMessage (const juce::ValueTree& v)
{
    if (v.hasType ("params"))
    {
        bool byPlugin = false;
        for (auto c : v)
        {
            const float value = c["v"];
            auto it = paramByIndex.find ((int) c["i"]);
            if (it == paramByIndex.end())
                continue;
            auto& par = *it->second;
            par.text = c["t"].toString();
            par.textValue = value;
            if (! (bool) c["h"] && std::abs (par.param->getCurrentValue() - value) > 1.0e-6f)
            {
                par.sent = value;   // the process has it already
                par.param->setParameter (value, juce::sendNotification);
                byPlugin = true;
            }
        }
        if (byPlugin)
            edit.markAsChanged();
    }
    else if (v.hasType ("latency"))
    {
        latencySamples = (int) v["samples"];
        edit.restartPlayback();
    }
    else if (v.hasType ("changed"))
    {
        edit.markAsChanged();
    }
    else if (v.hasType ("editorClosed"))
    {
        editorShowing = false;
    }
}

//==============================================================================
void SandboxedPlugin::initialise (const te::PluginInitialisationInfo& info)
{
    process->sentAtMs = juce::Time::getMillisecondCounterHiRes();   // a pause isn't a hang
    if (status.load() == Status::running)
        prepareIfNeeded (info.sampleRate, info.blockSizeSamples);
}

void SandboxedPlugin::prepareIfNeeded (double rate, int blockSize)
{
    const int block = juce::jlimit (16, maxBlock, blockSize);
    if (rate == preparedRate.load() && block == preparedBlock.load())
        return;
    preparedRate = rate;
    preparedBlock = block;
    juce::ValueTree m ("prepare");
    m.setProperty ("rate", rate, nullptr);
    m.setProperty ("block", block, nullptr);
    process->send (m);
}

void SandboxedPlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.destBuffer == nullptr || fc.bufferNumSamples <= 0 || ! isEnabled())
        return;

    // Not running (opening, crashed, off): the audio passes through, as with a plugin that
    // hasn't loaded
    if (status.load() != Status::running)
    {
        if (fc.bufferForMidiMessages != nullptr)
            fc.bufferForMidiMessages->clear();
        return;
    }

    // One block at a time through the shared memory (two graphs never play it at once, but
    // if they did the second one gets silence instead of a scrambled block)
    if (processing.test_and_set (std::memory_order_acquire))
    {
        for (int c = 0; c < fc.destBuffer->getNumChannels(); ++c)
            fc.destBuffer->clear (c, fc.bufferStartSample, fc.bufferNumSamples);
        return;
    }

    bool ok = true;
    for (int offset = 0; offset < fc.bufferNumSamples && ok; offset += maxBlock)
        ok = processChunk (fc, offset, std::min (maxBlock, fc.bufferNumSamples - offset), offset == 0);

    if (fc.bufferForMidiMessages != nullptr)
    {
        fc.bufferForMidiMessages->clear();
        auto& sh = *process->shared;
        if (ok && fc.bufferNumSamples <= maxBlock)
            readMidi (sh.midiOut, sh.midiOutBytes, [&] (int32_t sample, const uint8_t* data, int size)
            {
                fc.bufferForMidiMessages->addMidiMessage (juce::MidiMessage (data, size, fc.midiBufferOffset + sample / sampleRate), midiSourceID);
            });
    }
    processing.clear (std::memory_order_release);
}

bool SandboxedPlugin::processChunk (const te::PluginRenderContext& fc, int offset, int n, bool firstChunk)
{
    auto& sh = *process->shared;
    auto& buffer = *fc.destBuffer;
    const int numCh = buffer.getNumChannels();
    const int start = fc.bufferStartSample + offset;

    for (int c = 0; c < maxChannels; ++c)
        std::memcpy (sh.audio[c], buffer.getReadPointer (std::min (c, numCh - 1), start), sizeof (float) * (size_t) n);
    sh.numSamples = n;

    // Where the song is
    const auto t = fc.editTime.getStart() + te::TimeDuration::fromSeconds (offset / sampleRate);
    position->set (t);
    const auto sig = position->getTimeSignature();
    sh.sampleRate = sampleRate;
    sh.bpm = position->getTempo();
    sh.sigNum = sig.numerator;
    sh.sigDen = sig.denominator;
    sh.ppq = position->getPPQTime();
    sh.ppqBar = position->getPPQTimeOfBarStart();
    sh.timeSeconds = t.inSeconds();
    sh.timeSamples = te::toSamples (t, sampleRate);

    auto& transport = edit.getTransport();
    int flags = 0;
    if (fc.isPlaying)           flags |= isPlayingFlag;
    if (fc.isRendering)         flags |= isRenderingFlag;
    if (transport.isRecording()) flags |= isRecordingFlag;
    if (transport.looping)
    {
        flags |= isLoopingFlag;
        const auto loop = transport.getLoopRange();
        loopStart->set (loop.getStart());
        loopEnd->set (loop.getEnd());
        sh.loopStartPpq = loopStart->getPPQTime();
        sh.loopEndPpq = loopEnd->getPPQTime();
    }
    sh.flags = flags;

    // Parameters that moved (automation, knobs, modulators)
    int numChanges = 0;
    if (firstChunk)
    {
        const int np = numParamsReady.load();
        for (int i = 0; i < np && numChanges < maxParamChanges; ++i)
        {
            auto& par = *params[(size_t) i];
            const float v = par.param->getCurrentValue();
            if (v != par.sent.load())
            {
                sh.params[numChanges++] = { par.index, v };
                par.sent = v;
            }
        }
    }
    sh.numParamChanges = numChanges;

    // MIDI for this part of the block
    int32_t used = 0;
    if (fc.bufferForMidiMessages != nullptr)
    {
        auto& midi = *fc.bufferForMidiMessages;
        if (firstChunk && midi.isAllNotesOff)
        {
            for (int ch = 0; ch < 16; ++ch)
            {
                bool any = false;
                for (int note = 0; note < 128; ++note)
                    if (std::exchange (activeNotes[(size_t) ch][(size_t) note], false))
                    {
                        const uint8_t off[] = { (uint8_t) (0x80 | ch), (uint8_t) note, 0 };
                        writeMidi (sh.midiIn, used, 0, off, 3);
                        any = true;
                    }
                if (any)
                {
                    const uint8_t pedal[] = { (uint8_t) (0xb0 | ch), 64, 0 };
                    writeMidi (sh.midiIn, used, 0, pedal, 3);
                }
            }
        }

        for (auto& m : midi)
        {
            const int s = juce::jlimit (0, fc.bufferNumSamples - 1, juce::roundToInt (m.getTimeStamp() * sampleRate));
            if (s < offset || s >= offset + n)
                continue;
            if (m.isNoteOn())
                activeNotes[(size_t) (m.getChannel() - 1)][(size_t) m.getNoteNumber()] = true;
            else if (m.isNoteOff())
                activeNotes[(size_t) (m.getChannel() - 1)][(size_t) m.getNoteNumber()] = false;
            writeMidi (sh.midiIn, used, s - offset, m.getRawData(), m.getRawDataSize());
        }
    }
    sh.midiInBytes = used;

    const double blockMs = 1000.0 * n / sampleRate;
    const double timeoutMs = fc.isRendering ? 10000.0 : std::max (10.0, 2.0 * blockMs);
    const double hangMs = fc.isRendering ? 10000.0 : 5000.0;
    const auto result = process->roundTrip (timeoutMs);

    if (result == Process::Result::ok)
    {
        for (int c = 0; c < numCh; ++c)
            std::memcpy (buffer.getWritePointer (c, start), sh.audio[std::min (c, maxChannels - 1)], sizeof (float) * (size_t) n);
        return true;
    }

    // Late or gone: the rest of this block goes out silent
    for (int c = 0; c < numCh; ++c)
        buffer.clear (c, start, fc.bufferNumSamples - offset);
    ++missedBlocks;

    // Crashed (its crash handler says so) or not answering for too long: the message
    // thread finds out which and closes it
    const bool crashed = sh.crashed.load() != 0;
    if ((crashed || ((result == Process::Result::busy || result == Process::Result::late)
                      && juce::Time::getMillisecondCounterHiRes() - process->sentAtMs > hangMs))
         && ! hangReported.exchange (true))
        triggerAsyncUpdate();
    return false;
}

//==============================================================================
void SandboxedPlugin::syncParameters()
{
    // Values the audio thread hasn't passed on yet (no playback running): through the pipe
    juce::ValueTree m ("setParams");
    const int np = numParamsReady.load();
    for (int i = 0; i < np; ++i)
    {
        auto& par = *params[(size_t) i];
        const float v = par.param->getCurrentValue();
        if (v != par.sent.load())
        {
            par.sent = v;
            juce::ValueTree c ("p");
            c.setProperty ("i", par.index, nullptr);
            c.setProperty ("v", v, nullptr);
            m.appendChild (c, nullptr);
        }
    }
    if (m.getNumChildren() > 0)
        process->send (m);
}

juce::MemoryBlock SandboxedPlugin::fetchState (int timeoutMs)
{
    if (status.load() != Status::running)
        return {};
    syncParameters();
    auto reply = process->request (juce::ValueTree ("getState"), timeoutMs);
    return binary (reply["state"]);
}

void SandboxedPlugin::flushPluginStateToValueTree()
{
    Plugin::flushPluginStateToValueTree();
    auto* um = getUndoManager();

    if (auto mb = fetchState (3000); mb.getSize() > 0)
        savedState = mb;

    if (savedState.getSize() > 0)
        state.setProperty (te::IDs::state, savedState.toBase64Encoding(), um);
    if (auto xml = desc.createXml())
        state.setProperty ("impDesc", xml->toString (juce::XmlElement::TextFormat().singleLine().withoutHeader()), um);
    saveChangedParametersToState();
}

void SandboxedPlugin::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    juce::MemoryBlock mb;
    if (mb.fromBase64Encoding (v[te::IDs::state].toString()) && mb.getSize() > 0)
    {
        savedState = mb;
        if (status.load() == Status::running)
        {
            juce::ValueTree m ("setState");
            m.setProperty ("state", mb, nullptr);
            process->send (m);
        }
    }
}

void SandboxedPlugin::showEditor()
{
    if (status.load() == Status::starting)
        editorWanted = true;   // opens when the plugin is ready
    if (status.load() != Status::running)
        return;
    syncParameters();
    juce::ValueTree m ("editor");
    m.setProperty ("show", true, nullptr);
    if (process->send (m))
        editorShowing = true;
}

void SandboxedPlugin::hideEditor()
{
    editorWanted = false;
    juce::ValueTree m ("editor");
    m.setProperty ("show", false, nullptr);
    process->send (m);
    editorShowing = false;
}

//==============================================================================
//  The plugin's process
//==============================================================================
namespace
{
    /** The song position the Imp sent with the block. */
    struct ChildPlayHead : public juce::AudioPlayHead
    {
        void update (const Shared& s)
        {
            PositionInfo p;
            p.setBpm (s.bpm);
            p.setTimeSignature (TimeSignature { s.sigNum, s.sigDen });
            p.setTimeInSamples (s.timeSamples);
            p.setTimeInSeconds (s.timeSeconds);
            p.setPpqPosition (s.ppq);
            p.setPpqPositionOfLastBarStart (s.ppqBar);
            p.setIsPlaying ((s.flags & isPlayingFlag) != 0);
            p.setIsRecording ((s.flags & isRecordingFlag) != 0);
            p.setIsLooping ((s.flags & isLoopingFlag) != 0);
            if ((s.flags & isLoopingFlag) != 0)
                p.setLoopPoints (LoopPoints { s.loopStartPpq, s.loopEndPpq });
            const juce::SpinLock::ScopedLockType sl (lock);
            info = p;
        }

        juce::Optional<PositionInfo> getPosition() const override
        {
            const juce::SpinLock::ScopedLockType sl (lock);
            return info;
        }

        mutable juce::SpinLock lock;
        PositionInfo info;
    };

    struct EditorWindow : public juce::DocumentWindow
    {
        EditorWindow (const juce::String& title, juce::AudioProcessorEditor* editor, std::function<void()> closed)
            : DocumentWindow (title, juce::Colours::black, DocumentWindow::closeButton), onClose (std::move (closed))
        {
            setUsingNativeTitleBar (true);
            setContentOwned (editor, true);
            setResizable (editor->isResizable(), false);
            centreWithSize (getWidth(), getHeight());
            setAlwaysOnTop (true);
            setVisible (true);
            toFront (true);
        }

        void closeButtonPressed() override
        {
            setVisible (false);
            juce::MessageManager::callAsync (onClose);
        }

        std::function<void()> onClose;
    };

    Shared* sharedForCrashHandler = nullptr;

    void childCrashed (void* info)
    {
        if (sharedForCrashHandler != nullptr)
            sharedForCrashHandler->crashed = 1;
       #if ! JUCE_WINDOWS
        PluginSandbox::childLog ("crash, signal " + juce::String ((int) (juce::pointer_sized_int) info) + "\n" + juce::SystemStats::getStackBacktrace());
       #else
        juce::ignoreUnused (info);
        PluginSandbox::childLog ("crash\n" + juce::SystemStats::getStackBacktrace());
       #endif
        sandbox::exitNow (3);
    }

    class SandboxChild : public juce::ChildProcessWorker,
                         private juce::AudioProcessorListener,
                         private juce::Timer
    {
    public:
        explicit SandboxChild (std::function<void()> q) : quit (std::move (q)) {}
        ~SandboxChild() override    { close(); }

        static SandboxChild*& current()   { static SandboxChild* c = nullptr; return c; }

        void handleMessageFromCoordinator (const juce::MemoryBlock& mb) override   // the pipe's thread
        {
            auto v = fromBlock (mb);
            juce::MessageManager::callAsync ([v]
            {
                if (auto c = current())
                    c->handle (v);
            });
        }

        void handleConnectionMade() override   // the pipe's thread
        {
            PluginSandbox::childLog ("connected");
            juce::ValueTree hello ("hello");
            hello.setProperty ("pid", sandbox::currentProcessId(), nullptr);
            send (hello);
        }

        void handleConnectionLost() override   // the Imp closed this process or is gone
        {
            PluginSandbox::childLog ("connection lost");
            std::thread ([] { std::this_thread::sleep_for (std::chrono::seconds (3)); sandbox::exitNow (0); }).detach();
            juce::MessageManager::callAsync ([]
            {
                if (auto c = current())
                {
                    c->close();
                    if (c->quit)
                        c->quit();
                }
            });
        }

        void close()
        {
            stopTimer();
            stopAudioThread();
            window.reset();
            if (instance != nullptr)
            {
                instance->removeListener (this);
                const juce::ScopedLock sl (instanceLock);
                if (prepared)
                    instance->releaseResources();
                prepared = false;
                instance.reset();
            }
        }

    private:
        std::function<void()> quit;
        std::unique_ptr<juce::MemoryMappedFile> mapped;
        Shared* shared = nullptr;
        sandbox::Signal signal;

        juce::CriticalSection instanceLock;
        std::unique_ptr<juce::AudioPluginInstance> instance;
        juce::AudioPluginFormatManager formats;
        bool prepared = false;
        int preparedBlock = 512;
        juce::AudioBuffer<float> buffer;
        juce::MidiBuffer midiIn, midiPart;
        ChildPlayHead playHead;
        std::unique_ptr<EditorWindow> window;

        int numParams = 0;
        std::unique_ptr<std::atomic<float>[]> hostValues;
        std::unique_ptr<std::atomic<uint8_t>[]> dirty;   // 1 = moved by the plugin, 2 = by the Imp
        std::atomic<bool> latencyChanged { false }, stateChanged { false };
        int lastLatency = 0;

        struct AudioThread : public juce::Thread
        {
            explicit AudioThread (SandboxChild& c) : juce::Thread ("Imp plugin audio"), child (c) {}
            void run() override     { child.audioLoop (*this); }
            SandboxChild& child;
        };
        std::unique_ptr<AudioThread> audioThread;
        std::atomic<bool> stopping { false };

        //==============================================================================
        void send (const juce::ValueTree& v)    { sendMessageToCoordinator (toBlock (v)); }

        void reply (const juce::ValueTree& request, juce::ValueTree answer)
        {
            answer.setProperty ("replyTo", request["replyTo"], nullptr);
            send (answer);
        }

        void handle (const juce::ValueTree& v)
        {
            if (v.hasType ("load"))
                load (v);
            else if (v.hasType ("prepare"))
                prepare (v["rate"], v["block"]);
            else if (v.hasType ("getState"))
            {
                juce::ValueTree answer ("state");
                if (instance != nullptr)
                {
                    juce::MemoryBlock mb;
                    instance->getStateInformation (mb);
                    answer.setProperty ("state", mb, nullptr);
                }
                reply (v, answer);
            }
            else if (v.hasType ("setParams"))
            {
                if (instance != nullptr)
                {
                    auto& ps = instance->getParameters();
                    for (auto c : v)
                        if (const int i = c["i"]; juce::isPositiveAndBelow (i, numParams))
                        {
                            hostValues[(size_t) i] = (float) c["v"];
                            ps[i]->setValue (c["v"]);
                            dirty[(size_t) i].fetch_or (2);
                        }
                }
            }
            else if (v.hasType ("setState"))
            {
                if (auto mb = binary (v["state"]); instance != nullptr && mb.getSize() > 0)
                    instance->setStateInformation (mb.getData(), (int) mb.getSize());
            }
            else if (v.hasType ("editor"))
                showEditor (v["show"]);
        }

        void load (const juce::ValueTree& v)
        {
            auto fail = [this, v] (const juce::String& error)
            {
                PluginSandbox::childLog ("load failed: " + error);
                juce::ValueTree answer ("loaded");
                answer.setProperty ("ok", false, nullptr);
                answer.setProperty ("error", error, nullptr);
                reply (v, answer);
            };

            mapped = std::make_unique<juce::MemoryMappedFile> (juce::File (v["memory"].toString()), juce::MemoryMappedFile::readWrite, false);
            if (mapped->getData() == nullptr || mapped->getSize() < sizeof (Shared))
                return fail (juce::String::fromUTF8 ("memória compartilhada indisponível"));
            shared = static_cast<Shared*> (mapped->getData());
            if (! signal.open (v["signal"].toString().toRawUTF8()))
                return fail (juce::String::fromUTF8 ("sinal entre processos indisponível"));

            // Whatever the last process left unanswered
            shared->done.store (shared->request.load (std::memory_order_acquire), std::memory_order_release);
            shared->crashed = 0;
            sharedForCrashHandler = shared;
            juce::SystemStats::setApplicationCrashHandler (childCrashed);

            juce::PluginDescription d;
            if (auto xml = juce::parseXML (v["desc"].toString()))
                d.loadFromXml (*xml);
            PluginSandbox::childLog ("load " + d.pluginFormatName + " " + d.fileOrIdentifier);

            if (formats.getNumFormats() == 0)
                juce::addDefaultFormatsToManager (formats);

            const double rate = v["rate"];
            const int block = v["block"];
            formats.createPluginInstanceAsync (d, rate, block, [v, fail, rate, block] (std::unique_ptr<juce::AudioPluginInstance> created, const juce::String& error)
            {
                auto c = current();
                if (c == nullptr)
                    return;
                if (created == nullptr)
                    return fail (error.isNotEmpty() ? error : juce::String ("?"));
                c->opened (std::move (created), v, rate, block);
            });
        }

        void opened (std::unique_ptr<juce::AudioPluginInstance> created, const juce::ValueTree& v, double rate, int block)
        {
            instance = std::move (created);

            // Stereo in and out where the plugin allows it
            auto layout = instance->getBusesLayout();
            if (! layout.inputBuses.isEmpty())
                layout.inputBuses.getReference (0) = juce::AudioChannelSet::stereo();
            if (! layout.outputBuses.isEmpty())
                layout.outputBuses.getReference (0) = juce::AudioChannelSet::stereo();
            if (instance->checkBusesLayoutSupported (layout))
                instance->setBusesLayout (layout);

            instance->setPlayHead (&playHead);
            prepare (rate, block);

            if (auto mb = binary (v["state"]); mb.getSize() > 0)
                instance->setStateInformation (mb.getData(), (int) mb.getSize());

            auto& ps = instance->getParameters();
            numParams = ps.size();
            hostValues = std::make_unique<std::atomic<float>[]> ((size_t) std::max (1, numParams));
            dirty = std::make_unique<std::atomic<uint8_t>[]> ((size_t) std::max (1, numParams));
            for (int i = 0; i < numParams; ++i)
            {
                hostValues[(size_t) i] = -1.0f;
                dirty[(size_t) i] = 0;
            }
            instance->addListener (this);
            lastLatency = instance->getLatencySamples();

            stopping = false;
            audioThread = std::make_unique<AudioThread> (*this);
            const auto options = juce::Thread::RealtimeOptions().withApproximateAudioProcessingTime (block, rate);
            if (! audioThread->startRealtimeThread (options))
                audioThread->startThread (juce::Thread::Priority::highest);

            juce::ValueTree answer ("loaded");
            answer.setProperty ("ok", true, nullptr);
            answer.setProperty ("pid", sandbox::currentProcessId(), nullptr);
            answer.setProperty ("latency", lastLatency, nullptr);
            answer.setProperty ("midiIn", instance->acceptsMidi(), nullptr);
            answer.setProperty ("midiOut", instance->producesMidi(), nullptr);
            juce::ValueTree list ("params");
            for (int i = 0; i < numParams; ++i)
            {
                auto* p = ps[i];
                if (! p->isAutomatable())
                    continue;
                juce::ValueTree c ("p");
                c.setProperty ("i", i, nullptr);
                if (auto withID = dynamic_cast<juce::AudioProcessorParameterWithID*> (p))
                    c.setProperty ("id", withID->paramID, nullptr);
                else
                    c.setProperty ("id", juce::String (i), nullptr);
                c.setProperty ("n", p->getName (1024), nullptr);
                c.setProperty ("v", p->getValue(), nullptr);
                c.setProperty ("t", p->getCurrentValueAsText(), nullptr);
                list.appendChild (c, nullptr);
            }
            answer.appendChild (list, nullptr);
            reply (v, answer);
            startTimerHz (30);
            PluginSandbox::childLog ("loaded, " + juce::String (numParams) + " params");
        }

        void prepare (double rate, int block)
        {
            if (instance == nullptr || rate <= 0.0 || block <= 0)
                return;
            const juce::ScopedLock sl (instanceLock);
            if (prepared)
                instance->releaseResources();
            instance->setRateAndBufferSizeDetails (rate, block);
            instance->prepareToPlay (rate, block);
            buffer.setSize (std::max ({ 2, instance->getTotalNumInputChannels(), instance->getTotalNumOutputChannels() }), block);
            midiIn.ensureSize (midiBytes);
            midiPart.ensureSize (midiBytes);
            preparedBlock = block;
            prepared = true;
        }

        //==============================================================================
        void stopAudioThread()
        {
            if (audioThread == nullptr)
                return;
            stopping = true;
            audioThread->signalThreadShouldExit();
            signal.post();
            if (! audioThread->waitForThreadToExit (1500))
                sandbox::exitNow (0);   // stuck inside the plugin: nothing to save
            audioThread.reset();
        }

        void audioLoop (juce::Thread& thread)
        {
            while (! thread.threadShouldExit())
            {
                signal.wait();
                if (stopping.load() || thread.threadShouldExit() || shared->quit.load() != 0)
                    break;
                const auto req = shared->request.load (std::memory_order_acquire);
                if (req == shared->done.load (std::memory_order_relaxed))
                    continue;   // a spare wake-up
                processBlock();
                shared->done.store (req, std::memory_order_release);
            }
        }

        void processBlock()
        {
            const int n = juce::jlimit (0, maxBlock, shared->numSamples);
            shared->midiOutBytes = 0;

            const juce::ScopedTryLock sl (instanceLock);
            if (! sl.isLocked() || instance == nullptr || ! prepared)
            {
                for (auto& ch : shared->audio)
                    std::fill (ch, ch + n, 0.0f);
                return;
            }

            auto& ps = instance->getParameters();
            for (int k = 0; k < juce::jlimit (0, maxParamChanges, shared->numParamChanges); ++k)
            {
                const auto change = shared->params[k];
                if (juce::isPositiveAndBelow (change.index, numParams))
                {
                    hostValues[(size_t) change.index] = change.value;
                    ps[change.index]->setValue (change.value);
                    dirty[(size_t) change.index].fetch_or (2);
                }
            }

            playHead.update (*shared);

            midiIn.clear();
            readMidi (shared->midiIn, shared->midiInBytes, [&] (int32_t sample, const uint8_t* data, int size)
            {
                midiIn.addEvent (data, size, juce::jlimit (0, std::max (0, n - 1), (int) sample));
            });

            const int numCh = buffer.getNumChannels();
            const int ins = instance->getTotalNumInputChannels();
            const int outs = instance->getTotalNumOutputChannels();
            int32_t outUsed = 0;

            for (int pos = 0; pos < n; pos += preparedBlock)
            {
                const int len = std::min (preparedBlock, n - pos);
                juce::AudioBuffer<float> part (buffer.getArrayOfWritePointers(), numCh, len);

                for (int c = 0; c < numCh; ++c)
                {
                    if (c < maxChannels)
                        std::memcpy (part.getWritePointer (c), shared->audio[c] + pos, sizeof (float) * (size_t) len);
                    else
                        part.clear (c, 0, len);
                }
                if (ins == 1)   // a mono plugin hears both sides
                {
                    part.addFrom (0, 0, shared->audio[1] + pos, len);
                    part.applyGain (0, 0, len, 0.5f);
                }

                auto& midi = (pos == 0 && len == n) ? midiIn : midiPart;
                if (&midi == &midiPart)
                {
                    midiPart.clear();
                    midiPart.addEvents (midiIn, pos, len, -pos);
                }

                instance->processBlock (part, midi);

                if (outs > 0)
                {
                    std::memcpy (shared->audio[0] + pos, part.getReadPointer (0), sizeof (float) * (size_t) len);
                    std::memcpy (shared->audio[1] + pos, part.getReadPointer (outs > 1 ? 1 : 0), sizeof (float) * (size_t) len);
                }
                else
                {
                    std::fill (shared->audio[0] + pos, shared->audio[0] + pos + len, 0.0f);
                    std::fill (shared->audio[1] + pos, shared->audio[1] + pos + len, 0.0f);
                }

                for (const auto meta : midi)
                    writeMidi (shared->midiOut, outUsed, meta.samplePosition + pos, meta.data, meta.numBytes);
            }
            shared->midiOutBytes = outUsed;
        }

        //==============================================================================
        void audioProcessorParameterChanged (juce::AudioProcessor*, int index, float value) override
        {
            if (! juce::isPositiveAndBelow (index, numParams))
                return;
            const bool echo = std::abs (hostValues[(size_t) index].load() - value) < 1.0e-6f;
            dirty[(size_t) index].fetch_or (echo ? 2 : 1);
        }

        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& details) override
        {
            if (details.latencyChanged)
                latencyChanged = true;
            if (details.nonParameterStateChanged || details.programChanged)
                stateChanged = true;
        }

        void timerCallback() override
        {
            if (instance == nullptr)
                return;

            auto& ps = instance->getParameters();
            juce::ValueTree changes ("params");
            for (int i = 0; i < numParams; ++i)
            {
                const auto d = dirty[(size_t) i].exchange (0);
                if (d == 0)
                    continue;
                auto* p = ps[i];
                juce::ValueTree c ("p");
                c.setProperty ("i", i, nullptr);
                c.setProperty ("v", p->getValue(), nullptr);
                c.setProperty ("t", p->getCurrentValueAsText(), nullptr);
                c.setProperty ("h", (d & 1) == 0, nullptr);
                changes.appendChild (c, nullptr);
            }
            if (changes.getNumChildren() > 0)
                send (changes);

            if (latencyChanged.exchange (false) && instance->getLatencySamples() != lastLatency)
            {
                lastLatency = instance->getLatencySamples();
                juce::ValueTree m ("latency");
                m.setProperty ("samples", lastLatency, nullptr);
                send (m);
            }

            if (stateChanged.exchange (false))
                send (juce::ValueTree ("changed"));
        }

        void showEditor (bool show)
        {
            if (! show || instance == nullptr)
            {
                window.reset();
                return;
            }
            if (window != nullptr)
            {
                window->toFront (true);
                return;
            }

            juce::AudioProcessorEditor* editor = instance->hasEditor() ? instance->createEditorIfNeeded() : nullptr;
            if (editor == nullptr)
                editor = new juce::GenericAudioProcessorEditor (*instance);

            window = std::make_unique<EditorWindow> (instance->getName() + juce::String::fromUTF8 (" (isolado)"), editor, []
            {
                if (auto c = current())
                {
                    c->window.reset();
                    c->send (juce::ValueTree ("editorClosed"));
                }
            });
           #if JUCE_MAC
            juce::Process::makeForegroundProcess();
           #endif
        }
    };

    std::unique_ptr<SandboxChild>& childInstance()   { static std::unique_ptr<SandboxChild> c; return c; }
}

//==============================================================================
namespace PluginSandbox
{
    bool isChildCommandLine (const juce::String& commandLine)
    {
        return commandLine.contains (juce::String ("--") + commandLineID + ":");
    }

    bool startChildIfRequested (const juce::String& commandLine, std::function<void()> quit)
    {
        if (! isChildCommandLine (commandLine))
            return false;

       #if JUCE_MAC
        juce::Process::setDockIconVisible (false);
       #endif

        childLog ("started: " + commandLine);
        auto c = std::make_unique<SandboxChild> (quit);
        SandboxChild::current() = c.get();
        if (c->initialiseFromCommandLine (commandLine, commandLineID, 10000))
            childInstance() = std::move (c);
        else
        {
            childLog ("could not connect");
            SandboxChild::current() = nullptr;
            juce::MessageManager::callAsync (quit);
        }
        return true;
    }

    juce::File& childLogFile()   { static juce::File f; return f; }

    void setChildLog (const juce::File& f)   { childLogFile() = f; }

    void childLog (const juce::String& text)
    {
        static std::mutex lock;
        const std::scoped_lock sl (lock);
        if (childLogFile() != juce::File())
            childLogFile().appendText (juce::Time::getCurrentTime().toString (false, true, true, true)
                                       + " [" + juce::String (sandbox::currentProcessId()) + "] " + text + "\n");
    }

    void stopChild()
    {
        childLog ("closing");
        SandboxChild::current() = nullptr;
        if (auto& c = childInstance())
        {
            c->close();
            c.reset();
        }
    }

    bool isEnabled()
    {
        if (auto xml = juce::parseXML (settingsFile()))
            return xml->getBoolAttribute ("on", true);
        return true;
    }

    void setEnabled (bool on)
    {
        juce::XmlElement xml ("PLUGINSISOLADOS");
        xml.setAttribute ("on", on);
        settingsFile().getParentDirectory().createDirectory();
        xml.writeTo (settingsFile());
    }

    void setSettingsFile (const juce::File& f)      { settingsFileOverride() = f; }
    void setExecutable (const juce::File& f)        { executableOverride() = f; }

    juce::File getExecutable()
    {
        if (executableOverride() != juce::File())
            return executableOverride();
        return juce::File::getSpecialLocation (juce::File::currentExecutableFile);
    }

    te::Plugin::Ptr createPlugin (te::Edit& edit, const juce::PluginDescription& desc)
    {
        if (isEnabled())
            return edit.getPluginCache().createNewPlugin (SandboxedPlugin::create (desc));
        return edit.getPluginCache().createNewPlugin (te::ExternalPlugin::xmlTypeName, desc);
    }

    bool isIsolated (const te::Plugin& p)      { return dynamic_cast<const SandboxedPlugin*> (&p) != nullptr; }

    bool isThirdParty (const te::Plugin& p)
    {
        return isIsolated (p) || dynamic_cast<const te::ExternalPlugin*> (&p) != nullptr;
    }

    te::Plugin::Ptr setIsolated (te::Plugin& p, bool isolated)
    {
        te::Plugin::Ptr keep (&p);
        auto list = p.getOwnerList();
        if (isIsolated (p) == isolated || ! isThirdParty (p) || list == nullptr)
            return keep;

        juce::PluginDescription desc;
        if (auto s = dynamic_cast<SandboxedPlugin*> (&p))
            desc = s->getDescription();
        else if (auto e = dynamic_cast<te::ExternalPlugin*> (&p))
            desc = e->desc;

        p.flushPluginStateToValueTree();
        auto v = p.state.createCopy();
        v.setProperty (te::IDs::type, isolated ? SandboxedPlugin::xmlTypeName : te::ExternalPlugin::xmlTypeName, nullptr);
        if (isolated)
        {
            if (auto xml = desc.createXml())
                v.setProperty ("impDesc", xml->toString (juce::XmlElement::TextFormat().singleLine().withoutHeader()), nullptr);
        }
        else
            v.removeProperty ("impDesc", nullptr);

        const int index = list->indexOf (&p);
        p.deleteFromParent();
        return list->insertPlugin (v, index);
    }

    juce::Array<Report> takeReports()
    {
        auto r = reports();
        reports().clear();
        return r;
    }

    juce::Array<SandboxedPlugin*> getStopped (te::Edit& edit)
    {
        juce::Array<SandboxedPlugin*> result;
        for (auto p : te::getAllPlugins (edit, true))
            if (auto s = dynamic_cast<SandboxedPlugin*> (p))
                if (s->getStatus() == SandboxedPlugin::Status::crashed || s->getStatus() == SandboxedPlugin::Status::hung
                     || s->getStatus() == SandboxedPlugin::Status::off)
                    result.add (s);
        return result;
    }
}
}
