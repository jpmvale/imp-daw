#include "model/ClipOps.h"
#include "model/Exporter.h"
#include "model/ClipEdit.h"

namespace imp::ClipOps
{
namespace
{
    double startBeat (te::Clip& c)  { return c.edit.tempoSequence.toBeats (c.getPosition().getStart()).inBeats(); }
    double endBeat (te::Clip& c)    { return c.edit.tempoSequence.toBeats (c.getPosition().getEnd()).inBeats(); }

    te::TimePosition toTime (te::Edit& edit, double beat)
    {
        return edit.tempoSequence.toTime (te::BeatPosition::fromBeats (beat));
    }

    int trackIndexOf (te::Clip& c, const juce::Array<te::AudioTrack*>& tracks)
    {
        return tracks.indexOf (dynamic_cast<te::AudioTrack*> (c.getTrack()));
    }

    /** The track a clip of this kind can go on: the wanted one or the next suitable one below. */
    te::AudioTrack* suitableTrack (const juce::Array<te::AudioTrack*>& tracks, int wanted, TrackKind kind)
    {
        for (int i = std::max (0, wanted); i < tracks.size(); ++i)
            if (getTrackKind (*tracks[i]) == kind)
                return tracks[i];
        return nullptr;
    }

    /** Puts a clip at a beat: MIDI keeps its length in beats, audio its length in seconds. */
    void place (te::Clip& clip, double beat, double lengthBeats)
    {
        auto& edit = clip.edit;
        const bool isAudio = dynamic_cast<te::WaveAudioClip*> (&clip) != nullptr;
        clip.setStart (toTime (edit, beat), false, true);
        if (! isAudio && lengthBeats > 0.0)
            clip.setEnd (toTime (edit, beat + lengthBeats), true);
    }
}

juce::Range<double> getSpan (const juce::Array<te::Clip*>& clips)
{
    if (clips.isEmpty())
        return {};
    double s = std::numeric_limits<double>::max(), e = -s;
    for (auto c : clips)
    {
        s = std::min (s, startBeat (*c));
        e = std::max (e, endBeat (*c));
    }
    return { s, e };
}

juce::Array<te::Clip*> arrangementOnly (const juce::Array<te::Clip*>& clips)
{
    juce::Array<te::Clip*> out;
    for (auto c : clips)
        if (c != nullptr && c->getClipSlot() == nullptr && dynamic_cast<te::AudioTrack*> (c->getTrack()) != nullptr)
            out.addIfNotAlreadyThere (c);
    return out;
}

Clipboard copy (const juce::Array<te::Clip*>& selection, const juce::Array<te::AudioTrack*>& tracks)
{
    Clipboard cb;
    auto clips = arrangementOnly (selection);
    if (clips.isEmpty())
        return cb;

    const auto span = getSpan (clips);
    int firstTrack = std::numeric_limits<int>::max();
    for (auto c : clips)
        firstTrack = std::min (firstTrack, std::max (0, trackIndexOf (*c, tracks)));

    for (auto c : clips)
    {
        Clipboard::Item item;
        item.state = c->state.createCopy();
        if (auto wave = dynamic_cast<te::WaveAudioClip*> (c))
        {
            // Absolute, so it can be pasted into another project
            auto f = wave->getSourceFileReference().getFile();
            if (f.existsAsFile())
                item.state.setProperty (te::IDs::source, f.getFullPathName(), nullptr);
        }
        item.trackOffset = std::max (0, trackIndexOf (*c, tracks)) - firstTrack;
        item.beatOffset = startBeat (*c) - span.getStart();
        item.lengthBeats = endBeat (*c) - startBeat (*c);
        if (auto t = dynamic_cast<te::AudioTrack*> (c->getTrack()))
            item.kind = getTrackKind (*t);
        cb.items.push_back (item);
    }
    cb.lengthBeats = span.getLength();
    cb.sourceFirstTrack = firstTrack;
    return cb;
}

int choosePasteTrack (const Clipboard& cb, const juce::Array<te::AudioTrack*>& tracks, int preferred)
{
    auto fitsAt = [&] (int first)
    {
        if (first < 0) return false;
        for (auto& item : cb.items)
        {
            const int i = first + item.trackOffset;
            if (! juce::isPositiveAndBelow (i, tracks.size()) || getTrackKind (*tracks[i]) != item.kind)
                return false;
        }
        return true;
    };
    if (fitsAt (preferred)) return preferred;
    if (fitsAt (cb.sourceFirstTrack)) return cb.sourceFirstTrack;
    return std::max (0, preferred);
}

juce::Array<te::Clip*> paste (const Clipboard& cb, te::Edit& edit, const juce::Array<te::AudioTrack*>& tracks,
                              int firstTrack, double beat)
{
    juce::Array<te::Clip*> added;
    beat = std::max (0.0, beat);

    for (auto& item : cb.items)
    {
        auto track = suitableTrack (tracks, firstTrack + item.trackOffset, item.kind);
        if (track == nullptr)
            continue;

        auto state = item.state.createCopy();
        if (auto src = state[te::IDs::source].toString(); src.isNotEmpty() && juce::File::isAbsolutePath (src))
            if (juce::File f (src); f.existsAsFile())
                state.setProperty (te::IDs::source, te::SourceFileReference::findPathFromFile (edit, f, true), nullptr);

        te::EditItemID::remapIDs (state, nullptr, edit);
        if (auto clip = track->insertClipWithState (state))
        {
            place (*clip, beat + item.beatOffset, item.lengthBeats);
            added.add (clip);
        }
    }
    return added;
}

juce::Array<te::Clip*> duplicate (const juce::Array<te::Clip*>& selection, te::Edit& edit, const juce::Array<te::AudioTrack*>& tracks)
{
    auto clips = arrangementOnly (selection);
    if (clips.isEmpty())
        return {};

    const auto cb = copy (clips, tracks);
    int firstTrack = std::numeric_limits<int>::max();
    for (auto c : clips)
        firstTrack = std::min (firstTrack, std::max (0, trackIndexOf (*c, tracks)));
    return paste (cb, edit, tracks, firstTrack, getSpan (clips).getEnd());
}

void remove (const juce::Array<te::Clip*>& clips)
{
    juce::ReferenceCountedArray<te::Clip> keep;
    for (auto c : clips)
        if (c != nullptr) keep.add (c);
    for (auto c : keep)
        c->removeFromParent();
}

std::vector<Origin> snapshot (const juce::Array<te::Clip*>& clips, const juce::Array<te::AudioTrack*>& tracks)
{
    std::vector<Origin> out;
    for (auto c : arrangementOnly (clips))
        out.push_back ({ c, startBeat (*c), trackIndexOf (*c, tracks) });
    return out;
}

void move (const std::vector<Origin>& origins, const juce::Array<te::AudioTrack*>& tracks, double deltaBeats, int deltaTracks)
{
    if (origins.empty())
        return;

    double earliest = std::numeric_limits<double>::max();
    for (auto& o : origins)
        earliest = std::min (earliest, o.startBeat);
    deltaBeats = std::max (deltaBeats, -earliest);

    // Tracks change only if every clip lands on a track of its kind
    bool tracksOk = deltaTracks != 0;
    for (auto& o : origins)
    {
        if (! tracksOk) break;
        const int target = o.track + deltaTracks;
        auto current = dynamic_cast<te::AudioTrack*> (o.clip->getTrack());
        tracksOk = current != nullptr && juce::isPositiveAndBelow (target, tracks.size())
                    && getTrackKind (*tracks[target]) == getTrackKind (*current);
    }

    for (auto& o : origins)
    {
        if (o.clip->getTrack() == nullptr)
            continue;
        o.clip->setStart (toTime (o.clip->edit, o.startBeat + deltaBeats), false, true);

        const int target = tracksOk ? o.track + deltaTracks : o.track;
        if (juce::isPositiveAndBelow (target, tracks.size()) && o.clip->getTrack() != tracks[target])
            o.clip->moveTo (*tracks[target]);
    }
}

juce::Array<te::Clip*> clipsInArea (const juce::Array<te::AudioTrack*>& tracks, int firstTrack, int lastTrack,
                                    double fromBeat, double toBeat)
{
    juce::Array<te::Clip*> out;
    if (firstTrack > lastTrack) std::swap (firstTrack, lastTrack);
    if (fromBeat > toBeat) std::swap (fromBeat, toBeat);

    for (int i = std::max (0, firstTrack); i <= lastTrack && i < tracks.size(); ++i)
        for (auto c : tracks[i]->getClips())
            if (startBeat (*c) < toBeat && endBeat (*c) > fromBeat)
                out.add (c);
    return out;
}

juce::Array<te::Clip*> allClips (const juce::Array<te::AudioTrack*>& tracks)
{
    juce::Array<te::Clip*> out;
    for (auto t : tracks)
        for (auto c : t->getClips())
            out.add (c);
    return out;
}

te::WaveAudioClip* renderToAudio (Project& project, const juce::Array<te::Clip*>& selection, juce::String* why)
{
    auto fail = [why] (const juce::String& s) -> te::WaveAudioClip* { if (why != nullptr) *why = s; return nullptr; };
    auto clips = arrangementOnly (selection);
    if (clips.isEmpty())
        return fail (juce::String::fromUTF8 ("Escolha um ou mais clipes do arranjo."));

    auto track = dynamic_cast<te::AudioTrack*> (clips.getFirst()->getTrack());
    for (auto c : clips)
        if (c->getTrack() != track)
            return fail (juce::String::fromUTF8 ("Os clipes precisam estar na mesma faixa."));
    if (track == nullptr)
        return fail (juce::String::fromUTF8 ("Faixa não encontrada."));

    auto& edit = project.getEdit();
    te::TimePosition start = clips.getFirst()->getPosition().getStart(), end = start;
    for (auto c : clips)
    {
        start = std::min (start, c->getPosition().getStart());
        end = std::max (end, c->getPosition().getEnd());
    }
    const auto tail = te::TimeDuration::fromSeconds (3.0);   // reverb and release tails

    auto folder = project.getAudioFolder();
    folder.createDirectory();
    auto name = juce::File::createLegalFileName (track->getName() + juce::String::fromUTF8 (" (áudio)")).trim();
    auto dest = folder.getNonexistentChildFile (name, ".wav", false);

    {
        // Only the chosen clips sound
        juce::Array<te::Clip::Ptr> silenced;
        for (auto c : track->getClips())
            if (! clips.contains (c) && ! c->disabled.get())
            {
                c->disabled.setValue (true, nullptr);
                silenced.add (c);
            }
        auto r = Export::renderTrack (project, *track, { start, end + tail }, edit.engine.getDeviceManager().getSampleRate() > 0
                                                                               ? edit.engine.getDeviceManager().getSampleRate() : 44100.0, dest);
        for (auto c : silenced)
            c->disabled.setValue (false, nullptr);
        if (r.failed())
            return fail (r.getErrorMessage());
    }

    // Trim the silent end of the tail
    double length = (end + tail - start).inSeconds();
    if (auto reader = std::unique_ptr<juce::AudioFormatReader> (edit.engine.getAudioFileFormatManager().readFormatManager.createReaderFor (dest)))
    {
        juce::AudioBuffer<float> buf ((int) reader->numChannels, (int) reader->lengthInSamples);
        reader->read (&buf, 0, (int) reader->lengthInSamples, 0, true, true);
        const auto minEnd = (juce::int64) ((end - start).inSeconds() * reader->sampleRate);
        juce::int64 last = minEnd;
        for (int ch = 0; ch < buf.getNumChannels(); ++ch)
            for (int i = buf.getNumSamples(); --i > last;)
                if (std::abs (buf.getSample (ch, i)) > 0.001f) { last = i; break; }
        length = std::min (length, (double) (last + 1) / reader->sampleRate + 0.01);
    }

    auto newTrack = project.addAudioTrack (name);
    if (newTrack == nullptr)
        return fail (juce::String::fromUTF8 ("Não foi possível criar a faixa."));
    edit.moveTrack (newTrack, te::TrackInsertPoint (*track, false));

    auto clip = newTrack->insertWaveClip (name, dest, { { start, te::TimeDuration::fromSeconds (length) }, {} }, false);
    if (clip == nullptr)
        return fail (juce::String::fromUTF8 ("Não foi possível pôr o áudio na faixa."));
    ClipEdit::enableAutoCrossfade (*clip);

    for (auto c : clips)
        c->setMuted (true);
    return clip.get();
}
}
