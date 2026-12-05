#include "model/Session.h"
#include "model/Project.h"

namespace imp::Session
{
using namespace tracktion::literals;

//==============================================================================
void ensureSlots (te::Edit& edit, int minScenes)
{
    auto& scenes = edit.getSceneList();
    scenes.ensureNumberOfScenes (std::max (minScenes, scenes.getNumScenes()));

    const int n = scenes.getNumScenes();
    for (auto at : te::getAudioTracks (edit))
        at->getClipSlotList().ensureNumberOfSlots (n);
}

int getNumScenes (te::Edit& edit)
{
    return edit.getSceneList().getNumScenes();
}

te::Scene* getScene (te::Edit& edit, int index)
{
    return edit.getSceneList().getScenes()[index];
}

juce::String getSceneName (te::Edit& edit, int index)
{
    if (auto s = getScene (edit, index))
        if (s->name.get().isNotEmpty())
            return s->name.get();

    return "Cena " + juce::String (index + 1);
}

void setSceneName (te::Edit& edit, int index, const juce::String& name)
{
    if (auto s = getScene (edit, index))
        s->name = name.trim();
}

void insertScene (te::Edit& edit, int index)
{
    edit.getSceneList().insertScene (index);
    ensureSlots (edit, 0);
}

void deleteScene (te::Edit& edit, int index)
{
    if (auto s = getScene (edit, index))
        edit.getSceneList().deleteScene (*s);
}

te::ClipSlot* getSlot (te::AudioTrack& track, int sceneIndex)
{
    if (sceneIndex < 0)
        return nullptr;

    auto& list = track.getClipSlotList();
    if (sceneIndex >= list.getClipSlots().size())
        ensureSlots (track.edit, sceneIndex + 1);

    return list.getClipSlots()[sceneIndex];
}

te::Clip* getClip (te::AudioTrack& track, int sceneIndex)
{
    if (auto slot = getSlot (track, sceneIndex))
        return slot->getClip();

    return nullptr;
}

//==============================================================================
static void makeLooping (te::Clip& c)
{
    if (auto ac = dynamic_cast<te::AudioClipBase*> (&c))
        ac->setUsesProxy (false);

    if (c.isLooping() || ! c.canLoop())
        return;

    if (dynamic_cast<te::AudioClipBase*> (&c) != nullptr)
        c.setLoopRange ({ te::TimePosition() + c.getPosition().getOffset(), c.getPosition().getLength() });
    else
        c.setLoopRangeBeats ({ te::BeatPosition() + c.getOffsetInBeats(), c.getLengthInBeats() });
}

static void clearSlot (te::ClipSlot& slot)
{
    if (auto existing = slot.getClip())
        existing->removeFromParent();
}

te::Clip* createClip (Project& project, te::AudioTrack& track, int sceneIndex)
{
    auto slot = getSlot (track, sceneIndex);
    if (slot == nullptr)
        return nullptr;

    // Build the clip in the arrangement with the usual defaults, then move it into the slot
    te::Clip* temp = nullptr;
    switch (getTrackKind (track))
    {
        case TrackKind::drums:      temp = project.addStepClip (track, 100000_bp, 4_bd); break;
        case TrackKind::instrument: temp = project.addMidiClip (track, 100000_bp, 16_bd); break;
        case TrackKind::audio:
        case TrackKind::returnBus:  return nullptr;
    }

    if (temp == nullptr)
        return nullptr;

    auto result = copyClipToSlot (*temp, track, sceneIndex);
    temp->removeFromParent();
    return result;
}

te::Clip* copyClipToSlot (te::Clip& source, te::AudioTrack& track, int sceneIndex)
{
    auto slot = getSlot (track, sceneIndex);
    if (slot == nullptr)
        return nullptr;

    auto& edit = track.edit;
    auto newState = source.state.createCopy();
    te::EditItemID::remapIDs (newState, nullptr, edit);

    if (slot->getClip() == &source)
        return &source;

    clearSlot (*slot);

    auto clip = te::insertClipWithState (*slot, newState);
    if (clip == nullptr)
        return nullptr;

    clip->setStart (te::TimePosition(), false, true);
    makeLooping (*clip);
    return clip;
}

te::Clip* importFileToSlot (Project& project, te::AudioTrack& track, int sceneIndex, const juce::File& file)
{
    // Import far to the right in the arrangement, then move it into the slot
    te::Clip* temp = nullptr;
    if (file.hasFileExtension ("mid;midi"))
        temp = project.importMidi (track, file, 100000_bp);
    else
        temp = project.importAudio (track, file, track.edit.tempoSequence.toTime (100000_bp));

    if (temp == nullptr)
        return nullptr;

    auto result = copyClipToSlot (*temp, track, sceneIndex);
    temp->removeFromParent();
    return result;
}

te::Clip* moveClipToSlot (te::Clip& source, te::AudioTrack& track, int sceneIndex)
{
    if (getClip (track, sceneIndex) == &source)
        return &source;

    auto result = copyClipToSlot (source, track, sceneIndex);
    if (result != nullptr)
        source.removeFromParent();

    return result;
}

te::Clip* copyClipToFirstFreeSlot (te::Clip& source)
{
    auto track = dynamic_cast<te::AudioTrack*> (source.getTrack());
    if (track == nullptr)
        return nullptr;

    ensureSlots (track->edit);
    const int n = getNumScenes (track->edit);

    for (int i = 0; i < n; ++i)
        if (getClip (*track, i) == nullptr)
            return copyClipToSlot (source, *track, i);

    insertScene (track->edit, -1);
    return copyClipToSlot (source, *track, n);
}

static te::BeatDuration getPlayLength (te::Clip& c)
{
    if (c.isLooping())
        return c.getLoopLengthBeats() > 0_bd ? c.getLoopLengthBeats() : c.getLengthInBeats();

    return c.getLengthInBeats();
}

te::BeatDuration copySceneToArrangement (te::Edit& edit, int sceneIndex, te::BeatPosition start)
{
    auto& ts = edit.tempoSequence;
    te::BeatDuration sceneLength;

    for (auto at : te::getAudioTracks (edit))
        if (auto c = getClip (*at, sceneIndex))
            sceneLength = std::max (sceneLength, getPlayLength (*c));

    if (sceneLength <= 0_bd)
        return {};

    for (auto at : te::getAudioTracks (edit))
    {
        auto c = getClip (*at, sceneIndex);
        if (c == nullptr)
            continue;

        auto newState = c->state.createCopy();
        te::EditItemID::remapIDs (newState, nullptr, edit);

        if (auto copy = at->insertClipWithState (newState))
        {
            const auto startTime = ts.toTime (start);
            copy->setPosition ({ { startTime, ts.toTime (start + sceneLength) }, copy->getPosition().getOffset() });
        }
    }

    return sceneLength;
}

te::BeatPosition getArrangementEnd (te::Edit& edit)
{
    double endBeat = 0.0;
    for (auto at : te::getAudioTracks (edit))
        for (auto c : at->getClips())
            endBeat = std::max (endBeat, c->getEditBeatRange().getEnd().inBeats());

    return te::BeatPosition::fromBeats (std::ceil (endBeat / 4.0 - 1.0e-6) * 4.0);
}

//==============================================================================
SlotState getState (te::ClipSlot& slot)
{
    auto c = slot.getClip();
    if (c == nullptr)
        return SlotState::empty;

    auto lh = c->getLaunchHandle();
    if (lh == nullptr)
        return SlotState::stopped;

    const auto queued = lh->getQueuedStatus();
    const bool playing = lh->getPlayingStatus() == te::LaunchHandle::PlayState::playing;

    if (playing)
        return queued == te::LaunchHandle::QueueState::stopQueued ? SlotState::stopping : SlotState::playing;

    if (queued == te::LaunchHandle::QueueState::playQueued)
        return SlotState::queued;

    return SlotState::stopped;
}

double getProgress (te::Clip& c)
{
    auto lh = c.getLaunchHandle();
    if (lh == nullptr || lh->getPlayingStatus() != te::LaunchHandle::PlayState::playing)
        return 0.0;

    auto played = lh->getPlayedRange();
    const auto len = getPlayLength (c).inBeats();
    if (! played || len <= 0.0)
        return 0.0;

    return std::fmod (std::max (0.0, played->getLength().inBeats()), len) / len;
}

std::optional<double> getContentBeat (te::Clip& c)
{
    auto lh = c.getLaunchHandle();
    if (lh == nullptr || lh->getPlayingStatus() != te::LaunchHandle::PlayState::playing)
        return std::nullopt;

    const auto start = c.isLooping() ? c.getLoopStartBeats().inBeats() : c.getOffsetInBeats().inBeats();
    return start + getProgress (c) * getPlayLength (c).inBeats();
}

//==============================================================================
// Launching (after the Tracktion ClipLauncher demo)
static te::LaunchQuantisation& getLaunchQuantisation (te::Clip& c)
{
    if (! c.usesGlobalLaunchQuatisation())
        if (auto q = c.getLaunchQuantisation())
            return *q;

    return c.edit.getLaunchQuantisation();
}

static te::BeatDuration getLaunchOffset (const te::LaunchQuantisation& lq, te::BeatPosition pos,
                                         std::optional<te::BeatRange> loopRange)
{
    auto quantised = pos;
    for (int guard = 0; guard < 1000; ++guard)
    {
        quantised = lq.getNext (quantised);
        if (quantised >= 0_bp)
            break;
        quantised = quantised + 0.001_bd;
    }

    if (! loopRange || quantised < loopRange->getEnd())
        return quantised - pos;

    quantised = lq.getNext (loopRange->getStart());
    if (! loopRange->contains (quantised))
        quantised = loopRange->getStart();

    if (loopRange->contains (pos))
        return (loopRange->getEnd() - pos) + (quantised - loopRange->getStart());

    return quantised - pos;
}

static std::optional<te::MonotonicBeat> getLaunchPosition (te::Edit& edit, const te::LaunchQuantisation& lq)
{
    auto& transport = edit.getTransport();
    auto epc = transport.getCurrentPlaybackContext();
    if (epc == nullptr || ! transport.isPlaying())
        return std::nullopt;

    auto sync = epc->getSyncPoint();
    if (! sync)
        return std::nullopt;

    auto loop = transport.looping.get() ? std::optional (edit.tempoSequence.toBeats (transport.getLoopRange()))
                                        : std::nullopt;
    return te::MonotonicBeat { sync->monotonicBeat.v + getLaunchOffset (lq, sync->beat, loop) };
}

static void startTransportIfNeeded (te::Edit& edit)
{
    auto& transport = edit.getTransport();
    if (transport.isPlaying())
        return;

    transport.ensureContextAllocated();
    transport.play (false);
}

void launchClip (te::Clip& clip)
{
    auto track = dynamic_cast<te::AudioTrack*> (clip.getTrack());
    if (track == nullptr)
        return;

    auto& edit = clip.edit;
    const bool wasPlaying = edit.getTransport().isPlaying();
    const auto when = getLaunchPosition (edit, getLaunchQuantisation (clip));

    for (auto slot : track->getClipSlotList().getClipSlots())
        if (auto other = slot->getClip(); other != nullptr && other != &clip)
            if (auto lh = other->getLaunchHandle())
                lh->stop (when);

    if (auto lh = clip.getLaunchHandle())
        lh->play (when);

    if (! wasPlaying)
        startTransportIfNeeded (edit);
}

void stopTrack (te::AudioTrack& track)
{
    for (auto slot : track.getClipSlotList().getClipSlots())
        if (auto c = slot->getClip())
            if (auto lh = c->getLaunchHandle())
                lh->stop (getLaunchPosition (track.edit, getLaunchQuantisation (*c)));
}

void launchScene (te::Edit& edit, int sceneIndex)
{
    const bool wasPlaying = edit.getTransport().isPlaying();

    for (auto at : te::getAudioTracks (edit))
    {
        auto target = getClip (*at, sceneIndex);

        for (auto slot : at->getClipSlotList().getClipSlots())
        {
            auto c = slot->getClip();
            if (c == nullptr)
                continue;

            auto lh = c->getLaunchHandle();
            if (lh == nullptr)
                continue;

            const auto when = getLaunchPosition (edit, getLaunchQuantisation (*c));

            if (c == target)
                lh->play (when);
            else
                lh->stop (when);   // like Ableton: an empty slot in the scene stops the track
        }
    }

    if (! wasPlaying)
        startTransportIfNeeded (edit);
}

void stopAll (te::Edit& edit)
{
    for (auto at : te::getAudioTracks (edit))
        for (auto slot : at->getClipSlotList().getClipSlots())
            if (auto c = slot->getClip())
                if (auto lh = c->getLaunchHandle())
                    lh->stop (std::nullopt);
}

bool isTrackInSession (te::AudioTrack& track)
{
    return track.playSlotClips.get();
}

bool isAnyTrackInSession (te::Edit& edit)
{
    for (auto at : te::getAudioTracks (edit))
        if (isTrackInSession (*at))
            return true;

    return false;
}

static bool anySlotPlaying (te::AudioTrack& track)
{
    for (auto slot : track.getClipSlotList().getClipSlots())
        if (auto c = slot->getClip())
            if (auto lh = c->getLaunchHandle())
                if (lh->getPlayingStatus() == te::LaunchHandle::PlayState::playing)
                    return true;

    return false;
}

/** The stop requests are applied by the audio thread, and until then the engine keeps
    switching the track back to its slots, so keep asking until the clips have stopped. */
static void settleOnArrangement (juce::WeakReference<te::Selectable> trackRef, int attemptsLeft)
{
    auto track = dynamic_cast<te::AudioTrack*> (trackRef.get());
    if (track == nullptr)
        return;

    track->returnToArrangementRequested = true;
    track->playSlotClips = false;

    if (anySlotPlaying (*track) && attemptsLeft > 0)
        juce::Timer::callAfterDelay (50, [trackRef, attemptsLeft] { settleOnArrangement (trackRef, attemptsLeft - 1); });
}

void backToArrangement (te::Edit& edit)
{
    stopAll (edit);

    for (auto at : te::getAudioTracks (edit))
        settleOnArrangement (juce::WeakReference<te::Selectable> (at), 40);
}

//==============================================================================
const std::vector<QuantisationOption>& getQuantisationOptions()
{
    static const std::vector<QuantisationOption> options {
        { te::LaunchQType::none,       "Nenhuma" },
        { te::LaunchQType::fourBars,   "4 compassos" },
        { te::LaunchQType::twoBars,    "2 compassos" },
        { te::LaunchQType::bar,        "1 compasso" },
        { te::LaunchQType::half,       "1/2" },
        { te::LaunchQType::quarter,    "1/4" },
        { te::LaunchQType::eighth,     "1/8" },
        { te::LaunchQType::sixteenth,  "1/16" },
    };
    return options;
}

te::LaunchQType getQuantisation (te::Edit& edit)
{
    return edit.getLaunchQuantisation().type.get();
}

void setQuantisation (te::Edit& edit, te::LaunchQType type)
{
    edit.getLaunchQuantisation().type = type;
}
}
