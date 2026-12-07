#include "model/Exporter.h"
#include "model/Loudness.h"
#include "model/LimiterPlugin.h"
#include "model/AudioClips.h"
#include "model/Surround.h"

namespace imp::Export
{
using namespace std::literals;
using namespace tracktion::literals;

static juce::String tr (const char* utf8)   { return juce::String::fromUTF8 (utf8); }

//==============================================================================
/** MP3 needs the LAME encoder, which can't be shipped inside an AGPL app binary as easily,
    so we use the one the user installed (Homebrew, apt...) when there is one. */
static void registerLameIfInstalled (te::Engine& engine)
{
   #if JUCE_USE_LAME_AUDIO_FORMAT
    auto& affm = engine.getAudioFileFormatManager();
    if (affm.getLameFormat() != nullptr)
        return;

    static bool searched = false;
    if (searched)
        return;
    searched = true;

    juce::StringArray candidates { "/opt/homebrew/bin/lame", "/usr/local/bin/lame", "/usr/bin/lame",
                                   "C:\\Program Files\\LAME\\lame.exe", "C:\\Program Files (x86)\\LAME\\lame.exe" };

    for (auto& path : candidates)
    {
        juce::File lame (path);
        if (lame.existsAsFile())
        {
            affm.addLameFormat (std::make_unique<juce::LAMEEncoderAudioFormat> (lame),
                                std::make_unique<juce::LAMEEncoderAudioFormat> (lame));
            return;
        }
    }
   #else
    juce::ignoreUnused (engine);
   #endif
}

static te::RenderFormat toRenderFormat (Format f)
{
    switch (f)
    {
        case Format::flac:  return te::RenderFormat::flac;
        case Format::ogg:   return te::RenderFormat::ogg;
        case Format::mp3:   return te::RenderFormat::mp3;
        case Format::midi:  return te::RenderFormat::midi;
        case Format::wav:   break;
    }
    return te::RenderFormat::wav;
}

static juce::AudioFormat* getAudioFormat (te::Engine& engine, Format f)
{
    auto& affm = engine.getAudioFileFormatManager();
    switch (f)
    {
        case Format::wav:   return affm.getWavFormat();
        case Format::flac:  return affm.getFlacFormat();
        case Format::ogg:   return affm.getOggFormat();
        case Format::mp3:   return affm.getLameFormat();
        case Format::midi:  break;
    }
    return nullptr;
}

/** The quality index for compressed formats: the first option mentioning one of the wanted
    bit rates, or the best one on offer. */
static int pickQuality (juce::AudioFormat* format, juce::StringArray wanted)
{
    if (format == nullptr)
        return 0;

    auto options = format->getQualityOptions();
    for (auto& w : wanted)
        for (int i = 0; i < options.size(); ++i)
            if (options[i].contains (w))
                return i;

    return juce::jmax (0, options.size() - 1);
}

juce::Array<Format> getAvailableFormats (te::Engine& engine)
{
    registerLameIfInstalled (engine);

    juce::Array<Format> result;
    for (auto f : { Format::wav, Format::flac, Format::ogg, Format::mp3 })
        if (getAudioFormat (engine, f) != nullptr)
            result.add (f);

    result.add (Format::midi);
    return result;
}

juce::String getFormatName (Format f)
{
    switch (f)
    {
        case Format::wav:   return tr ("WAV (24 bits, sem perdas)");
        case Format::flac:  return tr ("FLAC (24 bits, sem perdas e menor)");
        case Format::ogg:   return tr ("OGG Vorbis (comprimido)");
        case Format::mp3:   return tr ("MP3 320 kbps");
        case Format::midi:  return tr ("MIDI (só as notas)");
    }
    return {};
}

juce::String getFileExtension (Format f)
{
    switch (f)
    {
        case Format::flac:  return ".flac";
        case Format::ogg:   return ".ogg";
        case Format::mp3:   return ".mp3";
        case Format::midi:  return ".mid";
        case Format::wav:   break;
    }
    return ".wav";
}

te::TimeRange getRange (Project& project, bool loopOnly)
{
    auto& transport = project.getTransport();
    if (loopOnly && ! transport.getLoopRange().isEmpty())
        return transport.getLoopRange();

    return { te::TimePosition(), project.getSongLength() };
}

static bool hasClips (te::AudioTrack& t)
{
    return ! t.getClips().isEmpty();
}

juce::Array<te::AudioTrack*> getStemTracks (Project& project)
{
    juce::Array<te::AudioTrack*> result;

    for (auto t : project.getTracks())
    {
        if (t->isMuted (false))
            continue;

        if (getTrackKind (*t) == TrackKind::returnBus)
        {
            // Only worth a file if some track with content actually sends to it
            auto bus = project.getReturnBus (*t);
            for (auto src : project.getTracks())
                if (src != t && hasClips (*src) && ! src->isMuted (false)
                     && project.getSendDb (*src, bus) > Project::sendOffDb + 1.0f)
                {
                    result.add (t);
                    break;
                }
        }
        else if (hasClips (*t))
        {
            result.add (t);
        }
    }

    return result;
}

bool canHoldSpeakers (Format f, int numChannels)
{
    switch (f)
    {
        case Format::wav:   return true;
        case Format::flac:  return numChannels <= 8;
        case Format::ogg:
        case Format::mp3:
        case Format::midi:  break;
    }
    return numChannels <= 2;
}

juce::StringArray getSpeakersNames (te::Edit& edit)
{
    const auto f = Surround::getFormat (edit);
    return { Surround::getShortName (f) + " (" + juce::String (Surround::getNumChannels (f)) + tr (" canais, um por caixa)"),
             tr ("Estéreo (downmix)"),
             tr ("Fones de ouvido (binaural)") };
}

//==============================================================================
/** Validates, renders and checks one specification, muting what the job asks for.
    channels, when given, replaces the spec's layout (surround: one channel per speaker). */
static juce::Result renderSpec (te::Edit& edit, const te::RenderSpecification& spec, const juce::String& what,
                                const te::ChannelConfiguration& channels = {})
{
    auto valid = te::validateRenderSpecification (edit, spec);
    if (valid.failed())
        return valid;

    auto job = te::createRenderJob (edit, spec);
    if (! job)
        return juce::Result::fail (tr ("Não foi possível preparar a exportação de ") + what + ".");
    if (! channels.isEmpty())
        job->params.channelConfig = channels;

    spec.destination.deleteFile();

    {
        te::ScopedTrackMuter muter (edit, job->tracksToMute);
        te::Renderer::renderToFile (what, job->params);
    }

    if (! spec.destination.existsAsFile())
        return juce::Result::fail (tr ("A exportação de ") + what + tr (" falhou."));

    return juce::Result::ok();
}

/** Muted audio clips are taken out of a render: Tracktion's stretch reader reads ahead
    before it gets the clip's gain, so a muted clip would still leak its first ~150 ms. */
struct DisableMuted
{
    juce::Array<te::Clip::Ptr> clips;
    explicit DisableMuted (te::Edit& e)
    {
        for (auto t : te::getAudioTracks (e))
            for (auto c : t->getClips())
                if (auto a = dynamic_cast<te::AudioClipBase*> (c); a != nullptr && a->isMuted() && ! a->disabled.get())
                {
                    a->disabled.setValue (true, nullptr);
                    clips.add (a);
                }
    }
    ~DisableMuted()
    {
        for (auto c : clips)
            c->disabled.setValue (false, nullptr);
    }
};

static juce::String stemFileName (int index, te::Track& t, const juce::String& ext)
{
    auto name = juce::File::createLegalFileName (t.getName()).trim();
    if (name.isEmpty())
        name = "Faixa";
    return juce::String (index).paddedLeft ('0', 2) + " " + name + ext;
}

/** Each instrument/drum track becomes one track of a type-1 MIDI file, with drums on
    channel 10 (General MIDI) and the others on their own channels. */
static juce::Result renderMidi (Project& project, const juce::File& dest, te::TimeRange range,
                                juce::Array<juce::File>* written)
{
    auto& edit = project.getEdit();
    juce::MidiFile out;
    out.setTicksPerQuarterNote (te::Edit::ticksPerQuarterNote);

    int nextChannel = 1;
    bool tempoAdded = false;

    auto withoutTrackNames = [] (const juce::MidiMessageSequence& in)
    {
        juce::MidiMessageSequence s;
        for (auto e : in)
            if (! (e->message.isMetaEvent() && e->message.getMetaEventType() == 3))
                s.addEvent (e->message);
        return s;
    };

    for (auto t : project.getTracks())
    {
        if (! isMidiTrack (*t) || ! hasClips (*t) || t->isMuted (false))
            continue;

        juce::TemporaryFile temp (".mid");

        te::RenderSpecification spec;
        spec.format = te::RenderFormat::midi;
        spec.tracks = { t->itemID };
        spec.time = range;
        spec.usePlugins = false;          // the clips' own notes, not what the synth makes of them
        spec.useMasterPlugins = false;
        spec.includeTails = false;
        spec.destination = temp.getFile();

        auto valid = te::validateRenderSpecification (edit, spec);
        if (valid.failed())
            return valid;

        auto job = te::createRenderJob (edit, spec);
        if (! job)
            continue;

        te::Renderer::renderToFile (t->getName(), job->params);

        // An empty render writes no file at all: a track without notes in the range
        juce::FileInputStream in (temp.getFile());
        juce::MidiFile mf;
        if (! in.openedOk() || ! mf.readFrom (in) || mf.getNumTracks() < 2)
            continue;

        if (! tempoAdded)
        {
            out.addTrack (withoutTrackNames (*mf.getTrack (0)));
            tempoAdded = true;
        }

        int channel = 10;
        if (getTrackKind (*t) != TrackKind::drums)
        {
            channel = nextChannel;
            nextChannel = nextChannel % 16 + 1;
            if (nextChannel == 10)
                nextChannel = 11;
        }

        auto seq = withoutTrackNames (*mf.getTrack (1));
        for (auto e : seq)
            if (e->message.getChannel() > 0)
                e->message.setChannel (channel);

        auto name = juce::MidiMessage::textMetaEvent (3, t->getName());
        name.setTimeStamp (0);
        seq.addEvent (name);
        seq.sort();
        out.addTrack (seq);
    }

    if (! tempoAdded)
        return juce::Result::fail (tr ("Nenhuma faixa de instrumento ou bateria tem notas para exportar."));

    auto target = dest.withFileExtension (".mid");
    target.deleteFile();
    juce::FileOutputStream os (target);
    if (! os.openedOk() || ! out.writeTo (os))
        return juce::Result::fail (tr ("Não foi possível escrever ") + target.getFullPathName());

    if (written != nullptr)
        written->add (target);

    return juce::Result::ok();
}

//==============================================================================
static bool readWav (te::Engine& engine, const juce::File& f, juce::AudioBuffer<float>& dest, double& sampleRate)
{
    std::unique_ptr<juce::AudioFormatReader> r (engine.getAudioFileFormatManager().readFormatManager.createReaderFor (f));
    if (r == nullptr) return false;
    sampleRate = r->sampleRate;
    dest.setSize ((int) std::max (1u, std::min ((unsigned int) Surround::maxChannels, r->numChannels)), (int) r->lengthInSamples);
    r->read (&dest, 0, dest.getNumSamples(), 0, true, dest.getNumChannels() > 1);
    return true;
}

juce::Result render (Project& project, const juce::File& dest, const Settings& s, juce::Array<juce::File>* written, float* finalLufs)
{
    auto& edit = project.getEdit();
    edit.getTransport().stop (false, true);

    auto range = getRange (project, s.loopOnly);
    if (range.isEmpty())
        return juce::Result::fail (tr ("O projeto está vazio."));

    const bool wasChanged = edit.hasChangedSinceSaved();
    struct RestoreChanged
    {
        te::Edit& e; bool was;
        ~RestoreChanged() { if (! was) e.resetChangedStatus(); }   // stems mute tracks for a moment
    } restoreChanged { edit, wasChanged };

    DisableMuted disableMuted { edit };

    if (! AudioClips::waitUntilPlayable (edit))
        return juce::Result::fail (tr ("Algum clipe de áudio ainda está sendo preparado. Tente de novo em instantes."));

    if (s.format == Format::midi)
        return renderMidi (project, dest, range, written);

    auto format = getAudioFormat (edit.engine, s.format);
    if (format == nullptr)
        return juce::Result::fail (tr ("Este formato não está disponível neste computador."));

    te::RenderSpecification base;
    base.format = toRenderFormat (s.format);
    base.time = range;
    base.sampleRate = s.sampleRate;
    base.bitDepth = (s.format == Format::wav || s.format == Format::flac) ? 24 : 16;
    base.quality = s.format == Format::mp3 ? pickQuality (format, { "320" })
                 : s.format == Format::ogg ? pickQuality (format, { "256", "224", "192" })
                 : 0;
    base.channelLayout = "stereo";
    base.includeTails = true;
    base.normalise = s.normalise;
    base.normaliseToLevelDb = s.normaliseDb;
    base.usePlugins = true;
    base.useMasterPlugins = ! s.stems && s.masterPlugins;   // stems are taken before the master bus

    // Surround: one channel per speaker (the monitor passes them through), or the monitor
    // folds them to stereo or headphones and the file gets its two channels
    te::ChannelConfiguration channels;
    struct RestoreMonitor
    {
        SurroundMonitor* m = nullptr; Surround::Monitor mode = Surround::Monitor::headphones;
        ~RestoreMonitor() { if (m != nullptr) m->setMode (mode); }
    } restoreMonitor;
    if (const auto surround = Surround::getFormat (edit); surround != Surround::Format::stereo)
    {
        auto monitor = Surround::getMonitorPlugin (edit);
        const bool fold = s.speakers != Speakers::asProject && base.useMasterPlugins && monitor != nullptr && monitor->isEnabled();
        if (monitor != nullptr)
            restoreMonitor = { monitor, monitor->getMode() };

        if (fold)
        {
            monitor->setMode (s.speakers == Speakers::headphones ? Surround::Monitor::headphones : Surround::Monitor::stereo);
        }
        else
        {
            const int n = Surround::getNumChannels (surround);
            if (! canHoldSpeakers (s.format, n))
                return juce::Result::fail (getFormatName (s.format) + tr (" não guarda ") + juce::String (n)
                                           + tr (" canais. Exporte em WAV") + (n <= 8 ? tr (" ou FLAC") : juce::String())
                                           + tr (", ou escolha estéreo ou fones."));
            if (monitor != nullptr)
                monitor->setMode (Surround::Monitor::speakers);
            channels = te::ChannelConfiguration::fromChannelSet (Surround::getChannelSet (surround));
        }
    }

    const auto ext = getFileExtension (s.format);

    if (! s.stems)
    {
        for (auto t : te::getAllTracks (edit))
            base.tracks.add (t->itemID);

        // Aiming at a loudness: measure, move the master volume, measure again
        auto masterVolume = edit.getMasterVolumePlugin();
        struct RestoreVolume
        {
            te::VolumeAndPanPlugin::Ptr v; float db;
            ~RestoreVolume() { if (v != nullptr) v->setVolumeDb (db); }
        } restoreVolume { masterVolume, masterVolume != nullptr ? masterVolume->getVolumeDb() : 0.0f };

        struct RestoreLimiter
        {
            LimiterPlugin* l = nullptr; float db = 0.0f, ceiling = 0.0f;
            ~RestoreLimiter()
            {
                if (l == nullptr) return;
                l->gainParam->setParameter (db, juce::dontSendNotification);
                l->ceilingParam->setParameter (ceiling, juce::dontSendNotification);
            }
        } restoreLimiter;

        if (s.loudnessTarget < 0.0f && masterVolume != nullptr)
        {
            base.normalise = false;
            auto limiter = project.getMasterLimiter();
            const bool limited = s.masterPlugins && limiter != nullptr && limiter->isEnabled();
            auto temp = juce::File::createTempFile (".wav");
            auto measureSpec = base;
            measureSpec.format = te::RenderFormat::wav;
            measureSpec.bitDepth = 32;
            measureSpec.destination = temp;

            // With the limiter on, louder means pushing the limiter (it comes before the master
            // fader); quieter, or without a limiter, moves the master fader
            if (auto limiterPlugin = dynamic_cast<LimiterPlugin*> (limiter); limited && limiterPlugin != nullptr)
            {
                restoreLimiter = { limiterPlugin, limiterPlugin->gainParam->getCurrentValue(), limiterPlugin->ceilingParam->getCurrentValue() };
                limiterPlugin->ceilingParam->setParameter (std::min (restoreLimiter.ceiling, s.loudnessCeilingDb), juce::dontSendNotification);
            }
            auto applyExtra = [&] (float e)
            {
                if (restoreLimiter.l == nullptr)
                {
                    masterVolume->setVolumeDb (restoreVolume.db + e);
                    return;
                }
                // Gain before the limiter first, so the fader can sit at 0 dB and the limiter's
                // ceiling is what the file peaks at; turning down beyond that is on the fader
                const float total = restoreVolume.db + restoreLimiter.db + e;
                const float push = juce::jlimit (0.0f, 24.0f, total);
                restoreLimiter.l->gainParam->setParameter (push, juce::dontSendNotification);
                masterVolume->setVolumeDb (std::min (0.0f, total - push));
            };

            float extra = 0.0f;
            float allowed = 24.0f;   // without a limiter the peaks cap the gain (synth phases make each render peak up to ~1 dB apart, so keep a margin)
            for (int pass = 0; pass < 5; ++pass)
            {
                applyExtra (extra);
                auto r = renderSpec (edit, measureSpec, project.getName(), channels);
                juce::AudioBuffer<float> mix;
                double sr = 44100.0;
                if (r.failed() || ! readWav (edit.engine, temp, mix, sr))
                    break;
                const float lufs = Loudness::measureIntegrated (mix, sr), peak = Loudness::measurePeakDb (mix);
                if (lufs <= -99.0f)
                    break;   // silence: nothing to aim
                float next = extra + (s.loudnessTarget - lufs);
                if (! limited)
                {
                    allowed = std::min (allowed, extra + (s.loudnessCeilingDb - peak) - 1.0f);
                    next = std::min (next, allowed);
                }
                next = juce::jlimit (-40.0f, 24.0f, next);
                if (std::abs (next - extra) < 0.1f)
                    break;
                extra = next;
            }
            temp.deleteFile();
            applyExtra (extra);
        }

        base.destination = dest.withFileExtension (ext);
        auto r = renderSpec (edit, base, project.getName(), channels);
        if (r.wasOk() && written != nullptr)
            written->add (base.destination);
        if (r.wasOk() && finalLufs != nullptr)
        {
            juce::AudioBuffer<float> mix;
            double sr = 44100.0;
            *finalLufs = readWav (edit.engine, base.destination, mix, sr) ? Loudness::measureIntegrated (mix, sr) : -100.0f;
        }
        return r;
    }

    auto tracks = getStemTracks (project);
    if (tracks.isEmpty())
        return juce::Result::fail (tr ("Nenhuma faixa tem clipes para exportar."));

    if (! dest.isDirectory() && ! dest.createDirectory())
        return juce::Result::fail (tr ("Não foi possível criar a pasta ") + dest.getFullPathName());

    int index = 1;
    for (auto t : tracks)
    {
        auto spec = base;
        spec.tracks = { t->itemID };
        spec.includeSourceTracks = true;   // a return's stem needs the tracks sending to it
        spec.destination = dest.getChildFile (stemFileName (index++, *t, ext));

        auto r = renderSpec (edit, spec, t->getName(), channels);
        if (r.failed())
            return r;

        if (written != nullptr)
            written->add (spec.destination);
    }

    return juce::Result::ok();
}

juce::Result renderTrack (Project& project, te::AudioTrack& track, te::TimeRange range, double sampleRate, const juce::File& dest)
{
    auto& edit = project.getEdit();
    edit.getTransport().stop (false, true);
    DisableMuted disableMuted { edit };
    if (! AudioClips::waitUntilPlayable (edit))
        return juce::Result::fail (tr ("Algum clipe de áudio ainda está sendo preparado. Tente de novo em instantes."));

    te::RenderSpecification spec;
    spec.format = te::RenderFormat::wav;
    spec.time = range;
    spec.sampleRate = sampleRate;
    spec.bitDepth = 32;
    spec.channelLayout = "stereo";
    spec.includeTails = false;
    spec.usePlugins = true;
    spec.useMasterPlugins = false;
    spec.tracks = { track.itemID };
    spec.includeSourceTracks = true;   // a return needs the tracks sending to it
    spec.destination = dest;
    return renderSpec (edit, spec, track.getName());
}

juce::Result renderToBuffer (Project& project, bool loopOnly, bool masterPlugins, juce::AudioBuffer<float>& dest, double& sampleRate)
{
    Settings s;
    s.format = Format::wav;
    s.loopOnly = loopOnly;
    s.masterPlugins = masterPlugins;
    auto temp = juce::File::createTempFile (".wav");
    auto r = render (project, temp, s);
    if (r.wasOk() && ! readWav (project.getEdit().engine, temp, dest, sampleRate))
        r = juce::Result::fail (tr ("Não foi possível ler o áudio renderizado."));
    temp.deleteFile();
    return r;
}
}
