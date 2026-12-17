#include "model/Project.h"
#include "model/Modulation.h"
#include "model/WavetableSynth.h"
#include "model/GranularSynth.h"
#include "model/PadController.h"
#include "model/NoteExpression.h"
#include "model/Session.h"
#include "model/AudioClips.h"
#include "model/Exporter.h"
#include "model/LimiterPlugin.h"
#include "model/Surround.h"
#include "model/MidiEffects.h"
#include "model/VocalTuner.h"
#include "model/ImpEffects.h"
#include "model/VocalEffects.h"
#include "model/Loudness.h"
#include "model/Spectrum.h"
#include "model/MixEffects.h"
#include "model/ModEffects.h"
#include "model/ConvolutionReverb.h"
#include "model/Vocoder.h"
#include "model/UndoHistory.h"
#include "model/ClipEdit.h"
#include "model/Takes.h"
#include "model/Timeline.h"
#include "model/InstrumentLibrary.h"
#include "model/SynthPresets.h"
#include "model/SamplerInstrument.h"
#include "model/DrumKit.h"
#include "model/DrumPads.h"
#include "model/Grooves.h"
#include "model/Mastering.h"
#include "model/Racks.h"
#include "model/Language.h"

namespace imp
{
using namespace std::literals;
using namespace tracktion::literals;

static const juce::Identifier kindProperty ("impKind");

TrackKind getTrackKind (const te::AudioTrack& t)
{
    auto k = t.state.getProperty (kindProperty).toString();
    if (k == "drums")  return TrackKind::drums;
    if (k == "audio")  return TrackKind::audio;
    if (k == "return") return TrackKind::returnBus;
    return TrackKind::instrument;
}

juce::String getTrackKindName (TrackKind k)
{
    switch (k)
    {
        case TrackKind::drums:      return "drums";
        case TrackKind::audio:      return "audio";
        case TrackKind::returnBus:  return "return";
        case TrackKind::instrument: break;
    }
    return "instrument";
}

bool isMidiTrack (const te::AudioTrack& t)
{
    auto k = getTrackKind (t);
    return k == TrackKind::instrument || k == TrackKind::drums;
}

const std::vector<EffectType>& getBuiltInEffects()
{
    static const std::vector<EffectType> effects {
        { "Equalizador"_t,              te::EqualiserPlugin::xmlTypeName,  "EQ e filtros"_t },
        { "Filtro"_t,                   te::LowPassPlugin::xmlTypeName,    "EQ e filtros"_t },
        { "Auto-filtro"_t,              AutoFilterPlugin::xmlTypeName,     "EQ e filtros"_t },
        { "Compressor",               te::CompressorPlugin::xmlTypeName, "Dinâmica"_t },
        { "Multibanda (OTT)"_t,         MultibandPlugin::xmlTypeName,      "Dinâmica"_t },
        { "Transientes"_t,              TransientPlugin::xmlTypeName,      "Dinâmica"_t },
        { "Limiter",                  LimiterPlugin::xmlTypeName,        "Dinâmica"_t },
        { "Noise gate",               GatePlugin::xmlTypeName,           "Dinâmica"_t },
        { "De-esser (voz)"_t,           DeEsserPlugin::xmlTypeName,        "Dinâmica"_t },
        { "Reverb",                   ImpReverbPlugin::xmlTypeName,      "Espaço"_t },
        { "Reverb de convolução"_t, ConvolutionReverbPlugin::xmlTypeName, "Espaço"_t },
        { "Delay",                    te::DelayPlugin::xmlTypeName,      "Espaço"_t },
        { "Reverb simples"_t,           te::ReverbPlugin::xmlTypeName,     "Espaço"_t },
        { "Chorus",                   te::ChorusPlugin::xmlTypeName,     "Modulação"_t },
        { "Phaser",                   te::PhaserPlugin::xmlTypeName,     "Modulação"_t },
        { "Auto-pan e tremolo"_t,       AutoPanPlugin::xmlTypeName,        "Modulação"_t },
        { "Saturação"_t,            SaturatorPlugin::xmlTypeName,      "Cor e lo-fi"_t },
        { "Lo-fi",                    LoFiPlugin::xmlTypeName,           "Cor e lo-fi"_t },
        { "Afinador (voz)"_t,           VocalTunerPlugin::xmlTypeName,     "Voz"_t },
        { "Vocoder",                  VocoderPlugin::xmlTypeName,        "Voz"_t },
        { "Pitch shift",              te::PitchShiftPlugin::xmlTypeName, "Voz"_t },
        { "Utilidade"_t,                UtilityPlugin::xmlTypeName,        "Ferramentas"_t },
        { "Analisador de espectro"_t,   SpectrumPlugin::xmlTypeName,       "Ferramentas"_t },
    };
    return effects;
}

//==============================================================================
/** Picks the newest take of clips recorded over a loop. */
struct Project::RecordingListener : public te::TransportControl::Listener
{
    void recordingFinished (te::InputDeviceInstance&, te::EditItemID,
                            const juce::ReferenceCountedArray<te::Clip>& clips) override
    {
        Takes::selectLastTakes (clips);
        // MPE recordings: the track's synths follow each note's bend, pressure and slide
        for (auto c : clips)
            if (auto mc = dynamic_cast<te::MidiClip*> (c); mc != nullptr && mc->getMPEMode())
                if (auto t = dynamic_cast<te::AudioTrack*> (mc->getTrack()))
                    NoteExpression::syncTrack (*t);
    }
};

/** Editing a clip on a frozen track unfreezes the track, so what you hear follows the edit. */
struct Project::FreezeGuard : private juce::ValueTree::Listener,
                              private juce::AsyncUpdater
{
    FreezeGuard (Project& p, juce::ValueTree s) : project (p), state (s)   { state.addListener (this); }
    ~FreezeGuard() override                                                 { state.removeListener (this); cancelPendingUpdate(); }

private:
    Project& project;
    juce::ValueTree state;
    juce::Array<te::EditItemID> pending;

    void check (const juce::ValueTree& v, bool isClipChange)
    {
        juce::ValueTree track;
        for (auto t = v; t.isValid(); t = t.getParent())
        {
            if (te::Clip::isClipState (t)) isClipChange = true;
            if (te::TrackList::isTrack (t)) { track = t; break; }
        }
        if (isClipChange && track.isValid() && (bool) track[te::IDs::frozenIndividually])
        {
            pending.addIfNotAlreadyThere (te::EditItemID::fromVar (track[te::IDs::id]));
            triggerAsyncUpdate();
        }
    }

    void valueTreePropertyChanged (juce::ValueTree& v, const juce::Identifier&) override   { check (v, false); }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree& child) override             { check (child, false); }
    void valueTreeChildRemoved (juce::ValueTree& parent, juce::ValueTree& child, int) override
    {
        check (parent, te::Clip::isClipState (child));
    }

    void handleAsyncUpdate() override
    {
        auto ids = std::move (pending);
        pending.clear();
        if (project.edit == nullptr) return;
        for (auto id : ids)
            if (auto t = te::findAudioTrackForID (*project.edit, id); t != nullptr && project.isFrozen (*t))
            {
                [[maybe_unused]] auto r = t->setFrozen (false, te::Track::individualFreeze);
                if (project.onTrackUnfrozenByEdit) project.onTrackUnfrozenByEdit (*t);
            }
    }
};

Project::Project (te::Engine& e) : engine (e)
{
    midiLearn = std::make_unique<MidiLearn> (*this);
    recordingListener = std::make_unique<RecordingListener>();
}

Project::~Project()
{
    freezeGuard.reset();
    undoHistory.reset();
    if (edit != nullptr)
    {
        edit->getTransport().removeListener (recordingListener.get());
        edit->getTransport().stop (false, true);
    }
    clearRecoveryCopy();   // closed normally: nothing to recover
}

void Project::releaseEdit()
{
    if (edit == nullptr)
        return;

    edit->getTransport().removeListener (recordingListener.get());
    freezeGuard.reset();
    undoHistory.reset();
    edit->getTransport().stop (false, true);
    if (onEditAboutToChange)
        onEditAboutToChange();
    edit.reset();
}

void Project::setEdit (std::unique_ptr<te::Edit> newEdit)
{
    if (midiLearn != nullptr && midiLearn->getLearningParameter() != nullptr)
        midiLearn->cancelLearning();

    releaseEdit();

    midiTargetID = {};
    clearRecoveryCopy();
    recoveryID = juce::Uuid().toString();
    edit = std::move (newEdit);
    prepareEdit();
    edit->getUndoManager().clearUndoHistory();   // what preparing did (grooves, the web's pads) is not the user's to undo
    edit->getTransport().addListener (recordingListener.get());
    freezeGuard = std::make_unique<FreezeGuard> (*this, edit->state);
    undoHistory = std::make_unique<UndoHistory> (*edit);
    // At least 200 steps to go back (Tracktion keeps 30)
    edit->getUndoManager().setMaxNumberOfStoredUnits (1000 * 200, 200);
    edit->resetChangedStatus();   // preparing a freshly opened Edit is not a change of the user's

    if (onEditChanged)
        onEditChanged();
}

void Project::prepareEdit()
{
    edit->playInStopEnabled = true;
    edit->clickTrackEmphasiseBars = true;

    auto f = file;
    edit->editFileRetriever = [f] { return f; };

    trackCounter = getTracks().size();

    for (auto& midiIn : engine.getDeviceManager().getMidiInDevices())
    {
        // Launchpads and Pushes launch clips (ControllerHub): their pads don't play the tracks
        if (PadController::detect (midiIn->getName()).has_value())
            continue;
        midiIn->setMonitorMode (te::InputDevice::MonitorMode::on);
        midiIn->setEnabled (true);
    }
    NoteExpression::applyRecordingMode (engine);

    // The master fader is unity at 0 dB: Tracktion's default pan law would take 3 dB off after
    // the limiter, so the file would never match the loudness meter or the limiter's ceiling
    if (auto masterVolume = edit->getMasterVolumePlugin(); masterVolume != nullptr && masterVolume->getPanLaw() != te::PanLawLinear)
        masterVolume->setPanLaw (te::PanLawLinear);

    if (getMasterMeter() == nullptr)
        if (auto meter = edit->getPluginCache().createNewPlugin (te::LevelMeterPlugin::xmlTypeName, {}))
            edit->getMasterPluginList().insertPlugin (meter, -1, nullptr);
    if (getLoudnessMeter() == nullptr)   // last: measures exactly what comes out
        if (auto lufs = edit->getPluginCache().createNewPlugin (LoudnessMeterPlugin::xmlTypeName, {}))
            edit->getMasterPluginList().insertPlugin (lufs, -1, nullptr);

    completeTracks();
    Grooves::registerAll (*edit);   // the song's grooves play with their feel
    Modulation::restoreBaseValues (*edit);
    applyLoopRecordMode();
    Session::ensureSlots (*edit);
    ensureSends();
    Surround::prepare (*this);
    edit->getTransport().ensureContextAllocated();
    restoreTrackInputs();

    // Play the first instrument/drum track from the keyboard by default
    for (auto t : getTracks())
        if (isMidiTrack (*t))
            { routeMidiInputsTo (t); break; }
}

void Project::createNew (bool withDemoContent)
{
    // Views and listeners let go of the old Edit before it is replaced
    if (midiLearn != nullptr && midiLearn->getLearningParameter() != nullptr)
        midiLearn->cancelLearning();
    releaseEdit();

    file = juce::File();
    recovered = false;
    auto newEdit = te::Edit::createSingleTrackEdit (engine);

    // createSingleTrackEdit gives us one plain track: start from nothing
    for (auto t : te::getAudioTracks (*newEdit))
        newEdit->deleteTrack (t);

    edit = std::move (newEdit);
    trackCounter = 0;

    // Master fader at 0 dB: the limiter's ceiling is then what the file peaks at
    if (auto masterVolume = edit->getMasterVolumePlugin())
        masterVolume->setVolumeDb (0.0f);

    if (withDemoContent)
        addDemoContent();

    setMasterLimiterEnabled (true);

    edit->getUndoManager().clearUndoHistory();
    edit->resetChangedStatus();

    auto e = std::move (edit);
    setEdit (std::move (e));
}

void Project::addDemoContent()
{
    setBpm (120.0);

    if (auto drums = addDrumTrack ("Bateria"_t))
    {
        if (auto clip = dynamic_cast<te::StepClip*> (drums->getClips().getFirst()))
        {
            auto pattern = clip->getPattern (0);
            for (int i = 0; i < 16; ++i)
            {
                pattern.setNote (0, i, i % 4 == 0);           // kick on every beat
                pattern.setNote (1, i, i == 4 || i == 12);    // snare on 2 and 4
                pattern.setNote (3, i, i % 2 == 0);           // closed hat on 8ths
            }
        }
    }

    if (auto synth = addInstrumentTrack ("Sintetizador"_t))
    {
        if (auto clip = addMidiClip (*synth, 0_bp, 16_bd))
        {
            // i - vi - IV - V in C major, one chord per bar
            const int chords[4][3] = { { 60, 64, 67 }, { 57, 60, 64 }, { 53, 57, 60 }, { 55, 59, 62 } };
            auto& seq = clip->getSequence();

            for (int bar = 0; bar < 4; ++bar)
                for (int n : chords[bar])
                    seq.addNote (n, te::BeatPosition::fromBeats (bar * 4.0), 3.5_bd, 90, 0, nullptr);
        }
    }

    // A reverb return, with a little of the synth sent to it
    if (addReturnTrack (ImpReverbPlugin::xmlTypeName, "Reverb") != nullptr)
        for (auto t : getTracks())
            if (t->getName() == "Sintetizador"_t)
                setSendDb (*t, 0, -12.0f);

    // Session View: scene 1 plays the same as the arrangement, scene 2 is a busier variation
    Session::ensureSlots (*edit);
    Session::setSceneName (*edit, 0, "Verso"_t);
    Session::setSceneName (*edit, 1, "Refr\xc3\xa3o"_t);

    for (auto t : getTracks())
        if (auto c = t->getClips().getFirst())
        {
            Session::copyClipToSlot (*c, *t, 0);
            auto variation = Session::copyClipToSlot (*c, *t, 1);

            if (auto sc = dynamic_cast<te::StepClip*> (variation))
            {
                auto pattern = sc->getPattern (0);
                for (int i = 0; i < 16; ++i)
                {
                    pattern.setNote (2, i, i == 4 || i == 12);       // claps with the snare
                    pattern.setNote (3, i, true);                    // 16th hats
                    pattern.setNote (4, i, i % 4 == 2);              // open hat on the off-beats
                }
            }
        }

    setLoopRangeBars (0, 4);
    setLooping (true);
}

/** Reads an .impdaw file and opens it as an Edit.
    Tracktion creates a missing MODIFIERASSIGNMENTS child of MACROPARAMETERS while it
    iterates over the macros, which reads freed memory (crashed the macOS tests on files
    written by the web LITE): the child is added before the Edit is built. */
/** Saturação and Auto-filtro used to keep their "Tipo" in the plugin's own "type" property, so a
    song saved after changing it had a plugin of type "1.0" that wouldn't open: give those back
    their type, with the choice in its own property. */
static void repairEffectTypes (juce::ValueTree v)
{
    if (v.hasType (te::IDs::PLUGIN))
    {
        const auto type = v[te::IDs::type].toString();
        if (type.isNotEmpty() && type.containsOnly ("0123456789.-"))
        {
            // Only the knobs that were moved are in the file: the saturator has 4 types, the filter 3;
            // with nothing else to tell them apart it becomes the auto-filter
            bool saturator = type.getFloatValue() > 2.5f;
            for (auto id : { "drive", "tone", "output" })
                saturator = saturator || v.hasProperty (id);
            for (auto id : { "cutoff", "resonance", "depth", "rate", "hz", "shape", "phase", "envelope" })
                saturator = saturator && ! v.hasProperty (id);
            v.setProperty (saturator ? "satType" : "filterType", type.getFloatValue(), nullptr);
            v.setProperty (te::IDs::type, saturator ? SaturatorPlugin::xmlTypeName : AutoFilterPlugin::xmlTypeName, nullptr);
        }
    }
    for (auto c : v)
        repairEffectTypes (c);
}

static std::unique_ptr<te::Edit> openEditFile (te::Engine& engine, const juce::File& f)
{
    auto state = te::loadEditFromFile (engine, f, te::ProjectItemID{});
    if (! state.isValid())
        return {};

    std::function<void (juce::ValueTree)> addAssignments = [&] (juce::ValueTree v)
    {
        if (v.hasType (te::IDs::MACROPARAMETERS) && ! v.getChildWithName (te::IDs::MODIFIERASSIGNMENTS).isValid())
            v.addChild (juce::ValueTree (te::IDs::MODIFIERASSIGNMENTS), 0, nullptr);
        for (auto c : v)
            addAssignments (c);
    };
    addAssignments (state);
    repairEffectTypes (state);

    auto id = te::ProjectItemID::fromProperty (state, te::IDs::projectID);
    if (! id.isValid())
        id = te::ProjectItemID::createNewID (te::ProjectID{});

    return te::Edit::createEdit (te::Edit::Options { engine, state, id, te::Edit::forEditing, nullptr,
                                                     te::Edit::getDefaultNumUndoLevels(),
                                                     [f] { return f; }, {} });
}

juce::Result Project::load (const juce::File& f)
{
    recovered = false;
    if (! f.existsAsFile())
        return juce::Result::fail ("Arquivo não encontrado: "_t + f.getFullPathName());

    auto loaded = openEditFile (engine, f);
    if (loaded == nullptr)
        return juce::Result::fail ("Não foi possível abrir o projeto."_t);

    file = f;
    setEdit (std::move (loaded));
    return juce::Result::ok();
}

juce::Result Project::save()
{
    if (! hasFile())
        return juce::Result::fail ("O projeto ainda não tem arquivo."_t);

    return saveAs (file);
}

juce::Result Project::saveAs (const juce::File& f)
{
    auto target = f.hasFileExtension (fileExtension) ? f : f.withFileExtension (fileExtension);
    Modulation::storeBaseValues (*edit);
    edit->flushState();

    if (! te::EditFileOperations (*edit).writeToFile (target, false))
        return juce::Result::fail ("Não foi possível salvar em "_t + target.getFullPathName());

    file = target;
    edit->editFileRetriever = [target] { return target; };
    edit->resetChangedStatus();
    clearRecoveryCopy();
    return juce::Result::ok();
}

//==============================================================================
static juce::File& recoveryDirectoryOverride()
{
    static juce::File f;
    return f;
}

juce::File Project::getRecoveryDirectory()
{
    if (recoveryDirectoryOverride() != juce::File())
        return recoveryDirectoryOverride();
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
             .getChildFile ("Imp").getChildFile ("Recuperacao");
}

void Project::setRecoveryDirectory (const juce::File& f)   { recoveryDirectoryOverride() = f; }

juce::File Project::getRecoveryFile() const
{
    return getRecoveryDirectory().getChildFile (recoveryID + fileExtension);
}

static const juce::Identifier recoveryOriginalID ("impRecoveryOriginal"), recoveryNameID ("impRecoveryName");

bool Project::writeRecoveryCopy()
{
    if (edit == nullptr)
        return false;
    edit->getUndoManager().dispatchPendingMessages();   // the changed flag follows undoable edits asynchronously
    if (! edit->hasChangedSinceSaved())
        return false;

    Modulation::storeBaseValues (*edit);
    edit->flushState();
    auto copy = edit->state.createCopy();

    // Audio files are stored relative to the project file: the copy lives elsewhere, so make them absolute
    std::function<void (juce::ValueTree)> absolutise = [&] (juce::ValueTree v)
    {
        auto src = v[te::IDs::source].toString();
        if (src.isNotEmpty() && ! juce::File::isAbsolutePath (src) && ! te::ProjectItemID (src).isValid())
        {
            auto f = te::SourceFileReference::findFileFromString (*edit, src);
            if (f.existsAsFile())
                v.setProperty (te::IDs::source, f.getFullPathName(), nullptr);
        }
        for (auto child : v)
            absolutise (child);
    };
    absolutise (copy);

    copy.setProperty (recoveryOriginalID, file.getFullPathName(), nullptr);
    copy.setProperty (recoveryNameID, getName(), nullptr);

    auto xml = copy.createXml();
    if (xml == nullptr)
        return false;

    const auto text = xml->toString();
    // lastSignificantChange is a timestamp that moves on every undo message: leave it out of the comparison
    xml->removeAttribute ("lastSignificantChange");
    const auto hash = xml->toString().hashCode64();
    if (hash == lastRecoveryHash && getRecoveryFile().existsAsFile())
        return false;

    auto target = getRecoveryFile();
    target.getParentDirectory().createDirectory();
    // Write next to it first, so a crash while writing never leaves a broken copy
    auto temp = target.getSiblingFile (target.getFileName() + ".tmp");
    if (! temp.replaceWithText (text) || ! temp.moveFileTo (target))
        return false;

    lastRecoveryHash = hash;
    return true;
}

void Project::clearRecoveryCopy()
{
    getRecoveryFile().deleteFile();
    lastRecoveryHash = 0;
}

juce::Array<Project::RecoveryCopy> Project::findRecoveryCopies()
{
    juce::Array<RecoveryCopy> result;
    for (auto& f : getRecoveryDirectory().findChildFiles (juce::File::findFiles, false, juce::String ("*") + fileExtension))
    {
        RecoveryCopy rc;
        rc.copy = f;
        rc.time = f.getLastModificationTime();
        if (auto xml = juce::XmlDocument::parse (f))
        {
            auto original = xml->getStringAttribute (recoveryOriginalID.toString());
            rc.original = original.isNotEmpty() ? juce::File (original) : juce::File();
            rc.name = xml->getStringAttribute (recoveryNameID.toString(), f.getFileNameWithoutExtension());
            result.add (rc);
        }
        else
        {
            f.deleteFile();   // unreadable: nothing to offer
        }
    }
    std::sort (result.begin(), result.end(), [] (const RecoveryCopy& a, const RecoveryCopy& b) { return a.time > b.time; });
    return result;
}

juce::Result Project::recover (const RecoveryCopy& rc)
{
    auto loaded = openEditFile (engine, rc.copy);
    if (loaded == nullptr)
        return juce::Result::fail ("Não foi possível abrir a cópia de recuperação."_t);

    loaded->state.removeProperty (recoveryOriginalID, nullptr);
    loaded->state.removeProperty (recoveryNameID, nullptr);

    file = rc.original;
    setEdit (std::move (loaded));
    recovered = true;
    edit->markAsChanged();
    // A loaded Edit clears its changed flag 200 ms after opening: mark it again after that
    juce::Timer::callAfterDelay (500, [weak = juce::WeakReference<Project> (this), e = edit.get()]
    {
        if (weak != nullptr && weak->edit.get() == e)
            e->markAsChanged();
    });
    rc.copy.deleteFile();
    writeRecoveryCopy();   // still protected until it is saved
    return juce::Result::ok();
}

juce::String Project::getName() const
{
    return hasFile() ? file.getFileNameWithoutExtension() : "Sem título"_t;
}

te::TimeDuration Project::getSongLength() const
{
    edit->invalidateStoredLength();
    auto len = edit->getLength();
    auto& ts = edit->tempoSequence;
    auto bars = std::ceil (ts.toBeats (te::TimePosition() + len).inBeats() / 4.0);
    return ts.toTime (te::BeatPosition::fromBeats (std::max (1.0, bars) * 4.0)) - te::TimePosition();
}

juce::Result Project::exportWav (const juce::File& f, bool loopOnly)
{
    Export::Settings settings;
    settings.loopOnly = loopOnly;
    return Export::render (*this, f, settings);
}

//==============================================================================
juce::String Project::nextTrackName (const juce::String& base)
{
    return base + " " + juce::String (++trackCounter);
}

te::AudioTrack* Project::insertTrack (const juce::String& name, TrackKind kind)
{
    auto track = edit->insertNewAudioTrack (te::TrackInsertPoint::getEndOfTracks (*edit), nullptr, true);
    if (track == nullptr)
        return nullptr;

    track->setName (name);
    track->state.setProperty (kindProperty, getTrackKindName (kind), nullptr);

    static const juce::Colour palette[] = {
        juce::Colour (0xffff7a59), juce::Colour (0xff4fc3f7), juce::Colour (0xff9ccc65),
        juce::Colour (0xffffca28), juce::Colour (0xffba68c8), juce::Colour (0xff4db6ac),
        juce::Colour (0xfff06292), juce::Colour (0xff7986cb)
    };
    track->setColour (palette[(getTracks().size() - 1) % juce::numElementsInArray (palette)]);
    Session::ensureSlots (*edit, 0);
    ensureSends();
    Surround::prepare (*this);   // a surround project: the new track gets its panner
    return track.get();
}

te::AudioTrack* Project::addInstrumentTrack (const juce::String& name)
{
    auto track = insertTrack (name.isNotEmpty() ? name : nextTrackName ("Instrumento"_t), TrackKind::instrument);
    if (track == nullptr)
        return nullptr;

    if (auto synth = edit->getPluginCache().createNewPlugin (te::FourOscPlugin::xmlTypeName, {}))
    {
        track->pluginList.insertPlugin (synth, 0, nullptr);
        if (auto fourOsc = dynamic_cast<te::FourOscPlugin*> (synth.get()))
            SynthPresets::apply (*fourOsc, SynthPresets::defaultPreset);
    }

    return track;
}

te::AudioTrack* Project::addSamplerTrack (const juce::File& sound, int rootNote, const juce::String& name)
{
    auto trackName = name.isNotEmpty() ? name
                   : sound.existsAsFile() ? sound.getFileNameWithoutExtension()
                   : nextTrackName ("Sampler");
    auto track = insertTrack (trackName, TrackKind::instrument);
    if (track == nullptr)
        return nullptr;

    if (auto p = edit->getPluginCache().createNewPlugin (SamplerInstrument::xmlTypeName, {}))
    {
        track->pluginList.insertPlugin (p, 0, nullptr);
        if (auto sampler = dynamic_cast<SamplerInstrument*> (p.get()); sampler != nullptr && sound.existsAsFile())
            sampler->loadSound (sound, rootNote);
    }

    return track;
}

te::AudioTrack* Project::add808Track (const juce::String& name)
{
    auto track = addSamplerTrack (DrumKit::getOrCreate808 (DrumKit::getDefaultDirectory()), DrumKit::bass808RootNote,
                                  name.isNotEmpty() ? name : "Baixo 808"_t);
    if (track != nullptr)
        if (auto s = getSampler (*track))
        {
            s->voiceMode = (int) SamplerInstrument::VoiceMode::mono;
            s->glideParam->setParameter (60.0f, juce::sendNotification);
            s->releaseParam->setParameter (80.0f, juce::sendNotification);
        }
    return track;
}

te::AudioTrack* Project::addWavetableTrack (int preset, const juce::String& name)
{
    auto track = insertTrack (name.isNotEmpty() ? name : nextTrackName ("Wavetable"), TrackKind::instrument);
    if (track == nullptr)
        return nullptr;
    if (auto p = edit->getPluginCache().createNewPlugin (WavetableSynth::xmlTypeName, {}))
    {
        track->pluginList.insertPlugin (p, 0, nullptr);
        if (auto w = dynamic_cast<WavetableSynth*> (p.get()))
            w->applyPreset (preset);
    }
    return track;
}

te::AudioTrack* Project::addGranularTrack (int preset, const juce::String& name)
{
    auto track = insertTrack (name.isNotEmpty() ? name : nextTrackName ("Granular"), TrackKind::instrument);
    if (track == nullptr)
        return nullptr;
    if (auto p = edit->getPluginCache().createNewPlugin (GranularSynth::xmlTypeName, {}))
    {
        track->pluginList.insertPlugin (p, 0, nullptr);
        if (auto g = dynamic_cast<GranularSynth*> (p.get()))
            g->applyPreset (preset);
    }
    return track;
}

juce::String Project::getDrumKit (te::AudioTrack& t) const
{
    const auto k = t.state.getProperty ("impKit").toString();
    return k.isNotEmpty() ? k : juce::String ("eletronico");
}

bool Project::setDrumKit (te::AudioTrack& t, const juce::String& kitId)
{
    auto sampler = t.pluginList.findFirstPluginOfType<te::SamplerPlugin>();
    if (sampler == nullptr || ! DrumKit::getKitIds().contains (kitId))
        return false;

    // A kit added just now has its sounds only in the state until the sampler's async update:
    // without this, the media below reads empty and the kit never changes (the templates did that)
    sampler->flushPendingUpdates();

    const auto sounds = DrumKit::getOrCreate (DrumKit::getDefaultDirectory(), kitId);
    for (int i = 0; i < sampler->getNumSounds(); ++i)
    {
        // Only the kit's own sounds change: a row the user loaded a sample into keeps it
        const juce::File current (sampler->getSoundMedia (i));
        const bool isKitSound = current.getParentDirectory() == DrumKit::getDefaultDirectory()
                             || current.getParentDirectory().getParentDirectory() == DrumKit::getDefaultDirectory();
        if (! isKitSound)
            continue;
        for (auto& s : sounds)
            if (s.file.getFileName() == current.getFileName())
                sampler->setSoundMedia (i, s.file.getFullPathName());
    }
    sampler->flushPendingUpdates();   // the sampler reloads its sounds asynchronously otherwise
    t.state.setProperty ("impKit", kitId, &edit->getUndoManager());
    return true;
}

te::AudioTrack* Project::addLibraryInstrumentTrack (const juce::String& id)
{
    juce::String name;
    for (auto& i : InstrumentLibrary::getInstruments())
        if (i.id == id) name = i.name;
    if (name.isEmpty())
        return nullptr;

    auto track = addSamplerTrack ({}, 60, name);
    if (track != nullptr)
        if (auto s = getSampler (*track))
            s->loadInstrument (id);
    return track;
}

SamplerInstrument* Project::getSampler (te::AudioTrack& t)
{
    return t.pluginList.findFirstPluginOfType<SamplerInstrument>();
}

te::AudioTrack* Project::addDrumTrack (const juce::String& name)
{
    auto track = insertTrack (name.isNotEmpty() ? name : nextTrackName ("Bateria"_t), TrackKind::drums);
    if (track == nullptr)
        return nullptr;

    auto clip = addStepClip (*track, 0_bp, 16_bd);
    addDrumKit (*track, clip);
    return track;
}

void Project::addDrumKit (te::AudioTrack& track, te::StepClip* clip)
{
    if (auto plugin = edit->getPluginCache().createNewPlugin (te::SamplerPlugin::xmlTypeName, {}))
    {
        track.pluginList.insertPlugin (plugin, 0, nullptr);

        if (auto sampler = dynamic_cast<te::SamplerPlugin*> (plugin.get()))
        {
            auto sounds = DrumKit::getOrCreate (DrumKit::getDefaultDirectory());

            for (int i = 0; i < sounds.size(); ++i)
            {
                const auto& s = sounds.getReference (i);
                sampler->addSound (s.file.getFullPathName(), s.name, 0.0, 0.0, 0.0f);
                sampler->setSoundParams (sampler->getNumSounds() - 1, s.noteNumber, s.noteNumber, s.noteNumber);

                if (clip != nullptr && i < clip->getChannels().size())
                {
                    auto ch = clip->getChannels()[i];
                    ch->name = s.name;
                    ch->noteNumber = s.noteNumber;
                }
            }
        }
        DrumPads::applyDefaults (track);
    }
}

void Project::completeTracks()
{
    // A library instrument named on the web (the 808 is the app's mono bass with glide)
    auto loadLibrary = [] (SamplerInstrument& sampler, const juce::String& id)
    {
        if (id == "808")
        {
            sampler.loadSound (DrumKit::getOrCreate808 (DrumKit::getDefaultDirectory()), DrumKit::bass808RootNote);
            sampler.voiceMode = (int) SamplerInstrument::VoiceMode::mono;
            sampler.glideParam->setParameter (60.0f, juce::sendNotification);
            sampler.releaseParam->setParameter (80.0f, juce::sendNotification);
        }
        else
        {
            sampler.loadInstrument (id);
        }
    };

    // Racks (layers) made on the web name a synth preset or a library instrument per chain:
    // set them up, then connect the chains as the app's racks are
    for (auto type : edit->getRackList().getTypes())
    {
        if (! type->state.hasProperty ("impLite"))
            continue;
        type->state.removeProperty ("impLite", nullptr);
        for (auto p : type->getPlugins())
        {
            if (auto fourOsc = dynamic_cast<te::FourOscPlugin*> (p))
            {
                const int preset = SynthPresets::getNames().indexOf (p->state.getProperty ("impPreset").toString());
                SynthPresets::apply (*fourOsc, preset >= 0 ? preset : SynthPresets::defaultPreset);
            }
            else if (auto sampler = dynamic_cast<SamplerInstrument*> (p))
            {
                if (sampler->soundPath.get().isEmpty() && sampler->instrumentId.get().isNotEmpty())
                    loadLibrary (*sampler, sampler->instrumentId.get());
            }
        }
        Racks::rewire (*type);
    }

    // Projects written by Imp LITE (the web version) only say what each track is:
    // give them the instrument, the drum kit, the fader and the meter the app expects
    for (auto t : getTracks())
    {
        const auto kind = getTrackKind (*t);
        if (kind == TrackKind::returnBus)
            continue;

        if (kind == TrackKind::instrument)
        {
            bool hasInstrument = false;
            for (auto p : t->pluginList)
                hasInstrument = hasInstrument || p->isSynth();

            // The instrument goes after the MIDI effects (arpeggiator, chords) the web kept for the app
            int instrumentIndex = 0;
            for (auto p : t->pluginList.getPlugins())
                if (isMidiEffect (*p)) ++instrumentIndex;
                else break;

            // A library instrument (or the 808) chosen on the web
            const auto libraryId = t->state.getProperty ("impInstrument").toString();
            t->state.removeProperty ("impInstrument", nullptr);
            if (! hasInstrument && libraryId.isNotEmpty())
                if (auto p = edit->getPluginCache().createNewPlugin (SamplerInstrument::xmlTypeName, {}))
                    if (auto sampler = dynamic_cast<SamplerInstrument*> (p.get()))
                    {
                        t->pluginList.insertPlugin (p, instrumentIndex, nullptr);
                        loadLibrary (*sampler, libraryId);
                        hasInstrument = true;
                    }

            if (! hasInstrument)
                if (auto synth = edit->getPluginCache().createNewPlugin (te::FourOscPlugin::xmlTypeName, {}))
                {
                    t->pluginList.insertPlugin (synth, instrumentIndex, nullptr);
                    const int preset = SynthPresets::getNames().indexOf (t->state.getProperty ("impPreset").toString());
                    if (auto fourOsc = dynamic_cast<te::FourOscPlugin*> (synth.get()))
                        SynthPresets::apply (*fourOsc, preset >= 0 ? preset : SynthPresets::defaultPreset);
                }
            // MPE clips from the web: the instrument plays each note's bend, pressure and slide
            NoteExpression::syncTrack (*t);
        }
        else if (kind == TrackKind::drums && t->pluginList.findFirstPluginOfType<te::SamplerPlugin>() == nullptr)
        {
            addDrumKit (*t, nullptr);
            if (const auto kit = t->state.getProperty ("impKit").toString(); kit.isNotEmpty() && kit != "eletronico")
                setDrumKit (*t, kit);
        }

        // Kits from before pads had modes: one-shot sounds, hi-hats in a choke group
        if (kind == TrackKind::drums)
            DrumPads::applyDefaults (*t);

        // Pads set on the web (sounds, volume, pan, tuning, choke groups, gated)
        if (auto lite = t->state.getChildWithName ("IMPPADS"); lite.isValid())
        {
            if (kind == TrackKind::drums)
                DrumPads::applyLitePads (*t, lite, file);
            t->state.removeChild (lite, nullptr);
        }

        if (t->pluginList.findFirstPluginOfType<te::VolumeAndPanPlugin>() == nullptr)
            if (auto v = edit->getPluginCache().createNewPlugin (te::VolumeAndPanPlugin::xmlTypeName, {}))
                t->pluginList.insertPlugin (v, -1, nullptr);
        if (t->pluginList.findFirstPluginOfType<te::LevelMeterPlugin>() == nullptr)
            if (auto m = edit->getPluginCache().createNewPlugin (te::LevelMeterPlugin::xmlTypeName, {}))
                t->pluginList.insertPlugin (m, -1, nullptr);

        // Impulse responses the web saved next to the song (a path relative to it)
        for (auto p : t->pluginList.getPlugins())
            if (auto conv = dynamic_cast<ConvolutionReverbPlugin*> (p))
                if (const auto ir = conv->state.getProperty ("irFile").toString(); ir.isNotEmpty() && ! juce::File::isAbsolutePath (ir) && file != juce::File())
                    conv->setIrFile (file.getParentDirectory().getChildFile (ir));

        // A voice track from the web's song templates: ready to sing into
        if (kind == TrackKind::audio && t->state.hasProperty ("impVocalChain"))
        {
            t->state.removeProperty ("impVocalChain", nullptr);
            VocalChains::apply (*this, *t, VocalChains::Style::pop);
        }
    }

    // The web's reverb sends: one reverb return, like the templates make
    juce::Array<std::pair<te::AudioTrack*, float>> webSends;
    for (auto t : getTracks())
        if (t->state.hasProperty ("impReverbSend"))
        {
            webSends.add ({ t, (float) t->state.getProperty ("impReverbSend") });
            t->state.removeProperty ("impReverbSend", nullptr);
        }
    if (! webSends.isEmpty())
    {
        auto ret = getReturnTracks().isEmpty() ? addReturnTrack (ImpReverbPlugin::xmlTypeName, "Reverb") : getReturnTracks().getFirst();
        if (const int bus = ret != nullptr ? getReturnBus (*ret) : -1; bus >= 0)
            for (auto& [t, db] : webSends)
                setSendDb (*t, bus, db);
    }

    // The web's master: the limiter's push and ceiling, and what "Masterizar" chose there
    if (auto lite = edit->state.getProperty ("impLiteMaster").toString(); lite.isNotEmpty())
    {
        edit->state.removeProperty ("impLiteMaster", nullptr);
        auto v = juce::StringArray::fromTokens (lite, ";", {});
        auto at = [&v] (int i, float fallback) { return i < v.size() ? v[i].getFloatValue() : fallback; };
        if (getMasterLimiter() == nullptr)
            setMasterLimiterEnabled (true);
        Mastering::applySettings (*this, at (0, 0.0f) > 0.5f, at (1, 0.0f), at (2, 0.0f), at (3, 0.0f), at (4, 0.0f), at (5, -0.3f));
    }
}

te::AudioTrack* Project::addAudioTrack (const juce::String& name)
{
    return insertTrack (name.isNotEmpty() ? name : nextTrackName ("Áudio"_t), TrackKind::audio);
}

void Project::deleteTrack (te::AudioTrack& t)
{
    if (midiTargetID == t.itemID)
        midiTargetID = {};

    edit->deleteTrack (&t);
    ensureSends();   // drops sends to a deleted return
}

juce::Array<te::AudioTrack*> Project::getTracks() const
{
    return edit != nullptr ? te::getAudioTracks (*edit) : juce::Array<te::AudioTrack*>();
}

//==============================================================================
te::FolderTrack* Project::createGroup (const juce::Array<te::AudioTrack*>& toGroup, const juce::String& name)
{
    // Keep the tracks in song order, whatever order they were picked in
    juce::Array<te::AudioTrack*> tracks;
    for (auto t : getTracks())
        if (toGroup.contains (t))
            tracks.add (t);

    if (tracks.isEmpty())
        return nullptr;

    auto first = tracks.getFirst();
    // Grouping tracks that are already in a group: the new group goes where the first track was
    auto folder = edit->insertNewFolderTrack (te::TrackInsertPoint (*first, true), nullptr, true);
    if (folder == nullptr)
        return nullptr;

    int n = getGroups().size();
    folder->setName (name.isNotEmpty() ? name : "Grupo "_t + juce::String (n));
    static const juce::Colour groupColours[] = { juce::Colour (0xff90a4ae), juce::Colour (0xffb39ddb), juce::Colour (0xffa5d6a7),
                                                 juce::Colour (0xffffcc80), juce::Colour (0xff80deea) };
    folder->setColour (groupColours[(n - 1) % juce::numElementsInArray (groupColours)]);

    te::Track* preceding = nullptr;
    for (auto t : tracks)
    {
        edit->moveTrack (t, te::TrackInsertPoint (folder.get(), preceding));
        preceding = t;
    }
    return folder.get();
}

void Project::ungroup (te::FolderTrack& group)
{
    te::FolderTrack::Ptr keep (&group);
    auto parent = group.getParentTrack();
    te::Track* preceding = &group;
    for (auto t : group.getAllSubTracks (false))
    {
        edit->moveTrack (t, te::TrackInsertPoint (parent, preceding));
        preceding = t;
    }
    edit->deleteTrack (&group);
}

void Project::moveToGroup (te::AudioTrack& track, te::FolderTrack* group)
{
    if (getGroup (track) == group)
        return;

    if (group != nullptr)
    {
        auto children = group->getAllSubTracks (false);
        edit->moveTrack (&track, te::TrackInsertPoint (group, children.isEmpty() ? nullptr : children.getLast()));
        return;
    }

    // Out of the group: right after it
    auto current = getGroup (track);
    edit->moveTrack (&track, te::TrackInsertPoint (current->getParentTrack(), current));
}

juce::Array<te::FolderTrack*> Project::getGroups() const
{
    juce::Array<te::FolderTrack*> result;
    if (edit != nullptr)
        for (auto t : te::getAllTracks (*edit))
            if (auto f = dynamic_cast<te::FolderTrack*> (t))
                if (f->isSubmixFolder())
                    result.add (f);
    return result;
}

te::FolderTrack* Project::getGroup (const te::AudioTrack& track)
{
    auto f = track.getParentFolderTrack();
    return f != nullptr && f->isSubmixFolder() ? f : nullptr;
}

juce::Array<te::AudioTrack*> Project::getGroupTracks (te::FolderTrack& group)
{
    return group.getAllAudioSubTracks (true);
}

juce::Array<te::Track*> Project::getMixerTracks() const
{
    juce::Array<te::Track*> result;
    if (edit != nullptr)
        for (auto t : te::getAllTracks (*edit))
        {
            if (auto f = dynamic_cast<te::FolderTrack*> (t))
            {
                if (f->isSubmixFolder())
                    result.add (f);
            }
            else if (dynamic_cast<te::AudioTrack*> (t) != nullptr)
            {
                result.add (t);
            }
        }
    return result;
}

te::VolumeAndPanPlugin* Project::getVolumePlugin (te::Track& t)
{
    if (auto at = dynamic_cast<te::AudioTrack*> (&t))  return at->getVolumePlugin();
    if (auto ft = dynamic_cast<te::FolderTrack*> (&t)) return ft->getVolumePlugin();
    return nullptr;
}

te::LevelMeterPlugin* Project::getLevelMeter (te::Track& t)
{
    return t.pluginList.findFirstPluginOfType<te::LevelMeterPlugin>();
}

//==============================================================================
te::MidiClip* Project::addMidiClip (te::AudioTrack& track, te::BeatPosition start, te::BeatDuration length)
{
    auto& ts = edit->tempoSequence;
    te::TimeRange range (ts.toTime (start), ts.toTime (start + length));
    auto clip = track.insertMIDIClip ("MIDI", range, nullptr);
    return clip.get();
}

te::StepClip* Project::addStepClip (te::AudioTrack& track, te::BeatPosition start, te::BeatDuration length)
{
    auto& ts = edit->tempoSequence;
    te::TimeRange range (ts.toTime (start), ts.toTime (start + length));

    auto clip = dynamic_cast<te::StepClip*> (track.insertNewClip (te::TrackItem::Type::step, "Padrão"_t, range, nullptr));
    if (clip == nullptr)
        return nullptr;

    // One 16-step bar, looped across the clip
    auto pattern = clip->getPattern (0);
    pattern.setNumNotes (16);
    pattern.setNoteLength (0.25_bd);
    clip->setLoopRangeBeats (te::BeatRange (0_bp, 4_bd));

    // A drum track already has its kit: name the rows after it
    if (track.pluginList.findFirstPluginOfType<te::SamplerPlugin>() != nullptr)
    {
        auto sounds = DrumKit::getOrCreate (DrumKit::getDefaultDirectory());
        for (int i = 0; i < std::min (sounds.size(), clip->getChannels().size()); ++i)
        {
            clip->getChannels()[i]->name = sounds[i].name;
            clip->getChannels()[i]->noteNumber = sounds[i].noteNumber;
        }
    }

    return clip;
}

te::WaveAudioClip* Project::importAudio (te::AudioTrack& track, const juce::File& f, te::TimePosition start)
{
    te::AudioFile audioFile (engine, f);
    if (! audioFile.isValid())
        return nullptr;

    auto clip = track.insertWaveClip (f.getFileNameWithoutExtension(), f,
                                      { { start, te::TimeDuration::fromSeconds (audioFile.getLength()) }, {} }, false);
    if (clip != nullptr)
    {
        AudioClips::prepareImported (*clip);   // loops follow the project tempo
        ClipEdit::enableAutoCrossfade (*clip);
    }
    return clip.get();
}

juce::File Project::getAudioFolder() const
{
    if (hasFile())
        return file.getSiblingFile (file.getFileNameWithoutExtension() + juce::String::fromUTF8 (" - áudio"));
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Imp").getChildFile ("Audio");
}

te::MidiClip* Project::importMidi (te::AudioTrack& track, const juce::File& f, te::BeatPosition start)
{
    // MPE files keep each note's bend, pressure and slide
    if (auto mpe = NoteExpression::readMPEFile (f))
    {
        double last = 0.0;
        for (auto n : mpe->getNotes())
            last = std::max (last, n->getEndBeat().inBeats());
        auto clip = addMidiClip (track, start, te::BeatDuration::fromBeats (std::max (4.0, std::ceil (last / 4.0 - 1.0e-6) * 4.0)));
        if (clip == nullptr)
            return nullptr;
        clip->setName (f.getFileNameWithoutExtension());
        for (auto n : mpe->getNotes())
            clip->getSequence().state.addChild (n->state.createCopy(), -1, nullptr);
        NoteExpression::setClipMPE (*clip, true, nullptr);
        return clip;
    }

    juce::FileInputStream in (f);
    juce::MidiFile mf;
    if (! in.openedOk() || ! mf.readFrom (in) || mf.getTimeFormat() <= 0)
        return nullptr;

    const double ticksPerBeat = mf.getTimeFormat();
    juce::MidiMessageSequence all;
    for (int i = 0; i < mf.getNumTracks(); ++i)
        all.addSequence (*mf.getTrack (i), 0.0);
    all.updateMatchedPairs();

    struct Note { int pitch, velocity; double start, length; };
    std::vector<Note> notes;
    double lastBeat = 0.0;

    for (auto* e : all)
    {
        if (! e->message.isNoteOn() || e->noteOffObject == nullptr)
            continue;

        const double s0 = e->message.getTimeStamp() / ticksPerBeat;
        const double s1 = e->noteOffObject->message.getTimeStamp() / ticksPerBeat;
        notes.push_back ({ e->message.getNoteNumber(), e->message.getVelocity(), s0, std::max (1.0 / 32.0, s1 - s0) });
        lastBeat = std::max (lastBeat, s0 + std::max (1.0 / 32.0, s1 - s0));
    }

    if (notes.empty())
        return nullptr;

    const double length = std::max (4.0, std::ceil (lastBeat / 4.0 - 1.0e-6) * 4.0);
    auto clip = addMidiClip (track, start, te::BeatDuration::fromBeats (length));
    if (clip == nullptr)
        return nullptr;

    clip->setName (f.getFileNameWithoutExtension());
    auto& seq = clip->getSequence();
    for (auto& n : notes)
        seq.addNote (n.pitch, te::BeatPosition::fromBeats (n.start), te::BeatDuration::fromBeats (n.length), n.velocity, 0, nullptr);

    return clip;
}

te::Clip* Project::addDefaultClip (te::AudioTrack& track, te::BeatPosition start)
{
    switch (getTrackKind (track))
    {
        case TrackKind::drums:      return addStepClip (track, start, 16_bd);
        case TrackKind::instrument: return addMidiClip (track, start, 16_bd);
        case TrackKind::audio:
        case TrackKind::returnBus:  break;
    }
    return nullptr;
}

te::Clip* Project::duplicateClip (te::Clip& clip)
{
    auto track = dynamic_cast<te::ClipTrack*> (clip.getTrack());
    if (track == nullptr)
        return nullptr;

    auto newState = clip.state.createCopy();
    te::EditItemID::remapIDs (newState, nullptr, *edit);

    auto pos = clip.getPosition();
    auto newPos = pos;
    newPos.time = pos.time + pos.getLength();

    if (auto newClip = track->insertClipWithState (newState))
    {
        newClip->setPosition (newPos);
        return newClip;
    }

    return nullptr;
}

void Project::deleteClip (te::Clip& clip)
{
    clip.removeFromParent();
}

//==============================================================================
// Return tracks and sends
te::AudioTrack* Project::addReturnTrack (const juce::String& effectXmlType, const juce::String& name)
{
    // First free bus
    juce::Array<int> used;
    for (auto r : getReturnTracks())
        used.add (getReturnBus (*r));
    int bus = 0;
    while (used.contains (bus)) ++bus;

    const auto letter = juce::String::charToString ((juce::juce_wchar) ('A' + bus));
    auto track = insertTrack (name.isNotEmpty() ? name : "Retorno "_t + letter, TrackKind::returnBus);
    if (track == nullptr)
        return nullptr;

    track->setColour (juce::Colour (0xff9aa3b5));
    edit->setAuxBusName (bus, name.isNotEmpty() ? name : letter);

    if (auto ret = dynamic_cast<te::AuxReturnPlugin*> (edit->getPluginCache().createNewPlugin (te::AuxReturnPlugin::xmlTypeName, {}).get()))
    {
        ret->busNumber = bus;
        track->pluginList.insertPlugin (*ret, 0, nullptr);
    }

    if (effectXmlType.isNotEmpty())
        if (auto fx = addEffect (*track, effectXmlType))
        {
            // Fully wet on a return
            if (auto reverb = dynamic_cast<te::ReverbPlugin*> (fx))
            {
                reverb->setWet (1.0f);
                reverb->setDry (0.0f);
            }
            else if (auto impReverb = dynamic_cast<ImpReverbPlugin*> (fx))
            {
                impReverb->mixParam->setParameter (1.0f, juce::dontSendNotification);
            }
        }

    ensureSends();
    return track;
}

juce::Array<te::AudioTrack*> Project::getReturnTracks() const
{
    juce::Array<te::AudioTrack*> result;
    for (auto t : getTracks())
        if (getTrackKind (*t) == TrackKind::returnBus)
            result.add (t);
    return result;
}

int Project::getReturnBus (te::AudioTrack& track) const
{
    if (auto ret = track.pluginList.findFirstPluginOfType<te::AuxReturnPlugin>())
        return ret->busNumber.get();
    return -1;
}

te::AuxSendPlugin* Project::getSend (te::AudioTrack& track, int bus) const
{
    for (auto p : track.pluginList.getPluginsOfType<te::AuxSendPlugin>())
        if (p->getBusNumber() == bus)
            return p;
    return nullptr;
}

float Project::getSendDb (te::AudioTrack& track, int bus) const
{
    if (auto s = getSend (track, bus))
        return std::max (sendOffDb, s->getGainDb());
    return sendOffDb;
}

void Project::setSendDb (te::AudioTrack& track, int bus, float db)
{
    if (auto s = getSend (track, bus))
        s->setGainDb (juce::jlimit (sendOffDb, 6.0f, db));
}

void Project::ensureSends()
{
    juce::Array<int> busses;
    for (auto r : getReturnTracks())
        if (auto b = getReturnBus (*r); b >= 0)
            busses.add (b);

    for (auto t : getTracks())
    {
        if (getTrackKind (*t) == TrackKind::returnBus)
            continue;

        // Remove sends whose return is gone
        for (auto p : t->pluginList.getPluginsOfType<te::AuxSendPlugin>())
            if (! busses.contains (p->getBusNumber()))
                p->deleteFromParent();

        for (auto b : busses)
            if (getSend (*t, b) == nullptr)
                if (auto send = dynamic_cast<te::AuxSendPlugin*> (edit->getPluginCache().createNewPlugin (te::AuxSendPlugin::xmlTypeName, {}).get()))
                {
                    send->busNumber = b;
                    // After the fader (post-fader send), before the surround panner (sends stay stereo)
                    int index = -1;
                    if (auto panner = Surround::getPanner (*t))
                        index = t->pluginList.indexOf (panner);
                    t->pluginList.insertPlugin (*send, index, nullptr);
                    send->setGainDb (sendOffDb);
                }
    }
}

//==============================================================================
void Project::setSidechainSource (te::Plugin& plugin, te::AudioTrack* source)
{
    auto comp = dynamic_cast<te::CompressorPlugin*> (&plugin);
    auto vocoder = dynamic_cast<VocoderPlugin*> (&plugin);

    if (source == nullptr || source == plugin.getOwnerTrack())
    {
        plugin.setSidechainSourceID ({});
        if (comp != nullptr) comp->useSidechainTrigger = false;
        if (vocoder != nullptr && juce::roundToInt (vocoder->carrierParam->getCurrentValue()) == (int) VocoderPlugin::Carrier::sidechain)
            vocoder->carrierParam->setParameter ((float) VocoderPlugin::Carrier::saw, juce::sendNotification);
        return;
    }

    plugin.setSidechainSourceID (source->itemID);
    if (plugin.getNumWires() == 0)
        plugin.guessSidechainRouting();   // main L/R through, source L+R into the trigger (or carrier) input
    if (comp != nullptr) comp->useSidechainTrigger = true;
    if (vocoder != nullptr)   // the other track becomes the sound that talks
        vocoder->carrierParam->setParameter ((float) VocoderPlugin::Carrier::sidechain, juce::sendNotification);
}

te::AudioTrack* Project::getSidechainSource (te::Plugin& plugin) const
{
    if (auto comp = dynamic_cast<te::CompressorPlugin*> (&plugin); comp != nullptr && ! comp->useSidechainTrigger.get())
        return nullptr;

    auto id = plugin.getSidechainSourceID();
    if (! id.isValid())
        return nullptr;

    for (auto t : te::getAudioTracks (*edit))
        if (t->itemID == id)
            return t;
    return nullptr;
}

te::Plugin* Project::addSidechainCompressor (te::Track& target, te::AudioTrack& source)
{
    auto plugin = addEffect (target, te::CompressorPlugin::xmlTypeName);
    if (auto comp = dynamic_cast<te::CompressorPlugin*> (plugin))
    {
        comp->thresholdGain.setParameter (juce::Decibels::decibelsToGain (-30.0f), juce::sendNotification);
        comp->ratio.setParameter (0.1f, juce::sendNotification);          // stored as 1/ratio: 10:1
        comp->attackMs.setParameter (1.0f, juce::sendNotification);
        comp->releaseMs.setParameter (150.0f, juce::sendNotification);
        setSidechainSource (*comp, &source);
    }
    return plugin;
}

LoudnessMeterPlugin* Project::getLoudnessMeter() const
{
    return edit != nullptr ? edit->getMasterPluginList().findFirstPluginOfType<LoudnessMeterPlugin>() : nullptr;
}

te::Plugin* Project::getMasterLimiter() const
{
    return edit != nullptr ? edit->getMasterPluginList().findFirstPluginOfType<LimiterPlugin>() : nullptr;
}

void Project::setMasterLimiterEnabled (bool shouldBeOn)
{
    auto limiter = getMasterLimiter();

    if (limiter == nullptr && shouldBeOn)
    {
        auto p = edit->getPluginCache().createNewPlugin (LimiterPlugin::xmlTypeName, {});
        if (p == nullptr)
            return;

        // Before the master meter, so the meter shows what comes out
        auto& list = edit->getMasterPluginList();
        int index = list.size();
        if (auto meter = getMasterMeter())
            index = list.indexOf (meter);
        list.insertPlugin (p, index, nullptr);
        limiter = p.get();
    }

    if (limiter != nullptr)
        limiter->setEnabled (shouldBeOn);
}

//==============================================================================
te::Plugin* Project::addEffect (te::Track& track, const juce::String& xmlTypeName)
{
    auto plugin = edit->getPluginCache().createNewPlugin (xmlTypeName, {});
    if (plugin == nullptr)
        return nullptr;

    // Effects go after the instrument and before the volume/meter plugins;
    // MIDI effects (arpeggiator, chords) go first, so the instrument plays what they make
    int index = track.pluginList.size();
    if (auto vol = getVolumePlugin (track))
        index = track.pluginList.indexOf (vol);
    if (isMidiEffect (*plugin))
    {
        index = 0;
        for (auto p : track.pluginList.getPlugins())
            if (isMidiEffect (*p)) ++index;   // after the MIDI effects already there
            else break;
    }

    // A new equaliser starts flat, with its four points spread out (lows, low mids, presence, air)
    if (auto eq = dynamic_cast<te::EqualiserPlugin*> (plugin.get()))
    {
        eq->setLowFreq (80.0f);
        eq->setMidFreq1 (400.0f);
        eq->setMidFreq2 (2500.0f);
        eq->setHighFreq (10000.0f);
        for (auto q : { eq->midQ1, eq->midQ2 })
            q->setParameter (1.0f, juce::sendNotification);
    }

    track.pluginList.insertPlugin (plugin, index, nullptr);
    return plugin.get();
}

bool Project::isMidiEffect (te::Plugin& p)
{
    return dynamic_cast<ArpeggiatorPlugin*> (&p) != nullptr || dynamic_cast<ChordPlugin*> (&p) != nullptr
        || dynamic_cast<NoteRangePlugin*> (&p) != nullptr;
}

juce::Array<te::Plugin*> Project::getUserPlugins (te::Track& track) const
{
    juce::Array<te::Plugin*> result;
    for (auto p : track.pluginList.getPlugins())
        if (dynamic_cast<te::VolumeAndPanPlugin*> (p) == nullptr && dynamic_cast<te::LevelMeterPlugin*> (p) == nullptr
            && dynamic_cast<te::VCAPlugin*> (p) == nullptr
            && dynamic_cast<te::AuxSendPlugin*> (p) == nullptr && dynamic_cast<te::AuxReturnPlugin*> (p) == nullptr
            && dynamic_cast<LoudnessMeterPlugin*> (p) == nullptr && dynamic_cast<SurroundPanner*> (p) == nullptr)
            result.add (p);
    return result;
}

//==============================================================================
double Project::getBpm() const
{
    return edit->tempoSequence.getTempos()[0]->getBpm();
}

void Project::setBpm (double bpm)
{
    edit->tempoSequence.getTempos()[0]->setBpm (juce::jlimit (20.0, 300.0, bpm));
}

bool Project::isMetronomeOn() const          { return edit->clickTrackEnabled.get(); }
void Project::setMetronome (bool on)         { edit->clickTrackEnabled = on; }
bool Project::isLooping() const              { return edit->getTransport().looping.get(); }
/** Loop and punch need a region: when none is marked yet, use 4 bars from the playhead's bar. */
static void ensureLoopRange (te::Edit& edit)
{
    auto& transport = edit.getTransport();
    if (transport.getLoopRange().getLength() >= te::TimeDuration::fromSeconds (0.5))
        return;
    auto& ts = edit.tempoSequence;
    const int bar = Timeline::getBarAt (edit, ts.toBeats (transport.getPosition()).inBeats());
    transport.setLoopRange ({ ts.toTime (te::BeatPosition::fromBeats (Timeline::getBarStartBeat (edit, bar))),
                              ts.toTime (te::BeatPosition::fromBeats (Timeline::getBarStartBeat (edit, bar + 4))) });
}

void Project::setLooping (bool on)
{
    if (on)
    {
        edit->recordingPunchInOut = false;
        ensureLoopRange (*edit);
    }
    edit->getTransport().looping = on;
}

bool Project::isFrozen (const te::AudioTrack& t) const
{
    return t.isFrozen (te::Track::individualFreeze);
}

juce::Result Project::setFrozen (te::AudioTrack& t, bool shouldFreeze)
{
    if (shouldFreeze == isFrozen (t))
        return juce::Result::ok();

    if (shouldFreeze)
    {
        if (getTrackKind (t) == TrackKind::returnBus)
            return juce::Result::fail ("Faixas de retorno não podem ser congeladas."_t);
        if (t.getClips().isEmpty())
            return juce::Result::fail (t.getName() + " não tem clipes para congelar."_t);
    }

    auto r = t.setFrozen (shouldFreeze, te::Track::individualFreeze);
    if (r.failed())
        return juce::Result::fail ("Não deu para congelar "_t + t.getName() + (r.getErrorMessage().isNotEmpty() ? ": " + r.getErrorMessage() : juce::String()));
    return juce::Result::ok();
}

bool Project::isPunchInOut() const           { return edit->recordingPunchInOut.get(); }
void Project::setPunchInOut (bool on)
{
    if (on)
    {
        edit->getTransport().looping = false;
        ensureLoopRange (*edit);
    }
    edit->recordingPunchInOut = on;
}

static const juce::Identifier loopRecordModeID ("impLoopRecord");

Project::LoopRecordMode Project::getLoopRecordMode() const
{
    return edit->state.getProperty (loopRecordModeID).toString() == "overdub" ? LoopRecordMode::overdub
                                                                               : LoopRecordMode::takes;
}

void Project::setLoopRecordMode (LoopRecordMode m)
{
    edit->state.setProperty (loopRecordModeID, m == LoopRecordMode::overdub ? "overdub" : "takes", nullptr);
    applyLoopRecordMode();
}

void Project::applyLoopRecordMode()
{
    const bool takes = getLoopRecordMode() == LoopRecordMode::takes;
    for (auto& midiIn : engine.getDeviceManager().getMidiInDevices())
    {
        midiIn->mergeRecordings = ! takes;
        midiIn->replaceExistingClips = false;
    }
}

void Project::setLoopRangeBars (int startBar, int numBars)
{
    auto& ts = edit->tempoSequence;
    edit->getTransport().setLoopRange ({ ts.toTime (te::BeatPosition::fromBeats (Timeline::getBarStartBeat (*edit, startBar))),
                                         ts.toTime (te::BeatPosition::fromBeats (Timeline::getBarStartBeat (*edit, startBar + numBars))) });
}

te::BeatPosition Project::snapBeat (te::BeatPosition b, double gridBeats) const
{
    if (gridBeats <= 0.0)
        return b;
    return te::BeatPosition::fromBeats (std::round (b.inBeats() / gridBeats) * gridBeats);
}

//==============================================================================
void Project::routeMidiInputsTo (te::AudioTrack* track)
{
    if (edit == nullptr)
        return;

    for (auto instance : edit->getAllInputDevices())
    {
        if (instance->getInputDevice().getDeviceType() != te::InputDevice::physicalMidiDevice
            && instance->getInputDevice().getDeviceType() != te::InputDevice::virtualMidiDevice)
            continue;

        if (track != nullptr)
        {
            [[maybe_unused]] auto res = instance->setTarget (track->itemID, true, nullptr, 0);
        }
        else
        {
            for (auto t : instance->getTargets())
                [[maybe_unused]] auto res = instance->removeTarget (t, nullptr);
        }
    }

    midiTargetID = track != nullptr ? track->itemID : te::EditItemID();
    edit->restartPlayback();
}

static const juce::Identifier inputID ("impInput"), monitorID ("impMonitor");

static te::WaveInputDevice* findWaveInput (te::Engine& engine, const juce::String& name)
{
    if (name.isEmpty()) return nullptr;
    for (auto d : engine.getDeviceManager().getWaveInputDevices())
        if (d->getName() == name && d->isEnabled())
            return d;
    return nullptr;
}

void Project::setTrackArmed (te::AudioTrack& track, bool arm)
{
    if (arm && getTrackKind (track) == TrackKind::audio)
    {
        // An audio track records from its own input: the stored one, or a free one
        auto wanted = track.state[inputID].toString();
        if (findWaveInput (engine, wanted) == nullptr)
            wanted = suggestInputFor (track);
        setTrackInput (track, wanted);
    }

    for (auto instance : edit->getAllInputDevices())
        if (te::isOnTargetTrack (*instance, track, 0))
            instance->setRecordingEnabled (track.itemID, arm);
}

bool Project::isTrackArmed (te::AudioTrack& track) const
{
    for (auto instance : edit->getAllInputDevices())
        if (te::isOnTargetTrack (*instance, track, 0) && instance->isRecordingEnabled (track.itemID))
            return true;
    return false;
}

juce::Array<te::AudioTrack*> Project::getArmedTracks() const
{
    juce::Array<te::AudioTrack*> out;
    for (auto t : getTracks())
        if (isTrackArmed (*t))
            out.add (t);
    return out;
}

juce::StringArray Project::getAudioInputNames() const
{
    juce::StringArray names;
    for (auto d : engine.getDeviceManager().getWaveInputDevices())
        if (d->isEnabled())
            names.addIfNotAlreadyThere (d->getName());
    return names;
}

juce::String Project::getTrackInput (const te::AudioTrack& track) const
{
    for (auto instance : edit->getAllInputDevices())
        if (instance->getInputDevice().getDeviceType() == te::InputDevice::waveDevice
            && te::isOnTargetTrack (*instance, track, 0))
            return instance->getInputDevice().getName();
    return {};
}

juce::String Project::suggestInputFor (const te::AudioTrack& track) const
{
    auto names = getAudioInputNames();
    if (names.isEmpty())
        return {};

    juce::StringArray used;
    for (auto t : getTracks())
        if (t != &track && getTrackKind (*t) == TrackKind::audio)
            if (auto in = getTrackInput (*t); in.isNotEmpty())
                used.add (in);

    // Mono inputs first (a microphone), skipping the ones in use
    for (auto& n : names)
        if (! used.contains (n) && ! n.contains ("+"))
            return n;
    for (auto& n : names)
        if (! used.contains (n))
            return n;
    return names[0];
}

void Project::setTrackInput (te::AudioTrack& track, const juce::String& name)
{
    const bool wasArmed = isTrackArmed (track);
    for (auto instance : edit->getAllInputDevices())
        if (instance->getInputDevice().getDeviceType() == te::InputDevice::waveDevice
            && te::isOnTargetTrack (*instance, track, 0))
            [[maybe_unused]] auto res = instance->removeTarget (track.itemID, nullptr);

    track.state.setProperty (inputID, name, nullptr);

    if (auto device = findWaveInput (engine, name))
    {
        for (auto instance : edit->getAllInputDevices())
            if (&instance->getInputDevice() == device)
            {
                [[maybe_unused]] auto res = instance->setTarget (track.itemID, false, nullptr, 0);
                if (wasArmed) instance->setRecordingEnabled (track.itemID, true);
            }
        setTrackMonitor (track, getTrackMonitor (track));   // the input's monitoring follows the track
    }
    edit->restartPlayback();
}

void Project::routeAudioInputTo (te::AudioTrack* track)
{
    if (track == nullptr) return;
    auto wanted = track->state[inputID].toString();
    setTrackInput (*track, findWaveInput (engine, wanted) != nullptr ? wanted : suggestInputFor (*track));
}

Project::Monitor Project::getTrackMonitor (const te::AudioTrack& track) const
{
    const auto v = track.state[monitorID].toString();
    return v == "on" ? Monitor::on : v == "off" ? Monitor::off : Monitor::automatic;
}

void Project::setTrackMonitor (te::AudioTrack& track, Monitor m)
{
    track.state.setProperty (monitorID, m == Monitor::on ? "on" : m == Monitor::off ? "off" : "auto", nullptr);
    if (auto device = findWaveInput (engine, getTrackInput (track)))
        device->setMonitorMode (m == Monitor::on ? te::InputDevice::MonitorMode::on
                              : m == Monitor::off ? te::InputDevice::MonitorMode::off
                                                  : te::InputDevice::MonitorMode::automatic);
}

int Project::getCountInBars() const
{
    switch (edit->getCountInMode())
    {
        case te::Edit::CountIn::oneBar: return 1;
        case te::Edit::CountIn::twoBar: return 2;
        default: return 0;
    }
}

void Project::setCountInBars (int bars)
{
    edit->setCountInMode (bars >= 2 ? te::Edit::CountIn::twoBar : bars == 1 ? te::Edit::CountIn::oneBar : te::Edit::CountIn::none);
}

/** After opening a project: each audio track gets its input back (when the interface has it). */
void Project::restoreTrackInputs()
{
    for (auto t : getTracks())
        if (getTrackKind (*t) == TrackKind::audio)
            if (auto name = t->state[inputID].toString(); name.isNotEmpty() && findWaveInput (engine, name) != nullptr
                                                          && getTrackInput (*t) != name)
                setTrackInput (*t, name);
}

te::MidiInputDevice* Project::getOnScreenKeyboardDevice() const
{
    for (auto& d : engine.getDeviceManager().getMidiInDevices())
        if (d->getName() == onScreenKeyboardName)
            return d.get();
    return nullptr;
}
}

namespace imp
{
te::AudioTrack* Project::getMidiTargetTrack() const
{
    return edit != nullptr && midiTargetID.isValid() ? te::findAudioTrackForID (*edit, midiTargetID) : nullptr;
}
}

namespace imp
{
te::LevelMeterPlugin* Project::getMasterMeter() const
{
    return edit != nullptr ? edit->getMasterPluginList().findFirstPluginOfType<te::LevelMeterPlugin>() : nullptr;
}
}

namespace imp
{
void Project::refreshMidiInputs()
{
    if (edit == nullptr) return;
    for (auto& midiIn : engine.getDeviceManager().getMidiInDevices())
    {
        // Launchpads and Pushes launch clips (ControllerHub): their pads don't play the tracks
        if (PadController::detect (midiIn->getName()).has_value())
            continue;
        midiIn->setMonitorMode (te::InputDevice::MonitorMode::on);
        midiIn->setEnabled (true);
    }
    NoteExpression::applyRecordingMode (engine);
    applyLoopRecordMode();
    edit->getTransport().ensureContextAllocated();
    routeMidiInputsTo (getMidiTargetTrack());
}
}
