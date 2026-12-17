#include "model/NoteExpression.h"
#include "model/ImpSynth.h"
#include "model/SamplerInstrument.h"
#include "model/Language.h"

namespace imp::NoteExpression
{
namespace IDs = te::IDs;

const juce::Identifier& getID (Type t)
{
    switch (t)
    {
        case Type::pressure: return IDs::PRESSURE;
        case Type::timbre:   return IDs::TIMBRE;
        case Type::pitch:    break;
    }
    return IDs::PITCHBEND;
}

juce::String getName (Type t)
{
    switch (t)
    {
        case Type::pressure: return "Pressão da nota (MPE)"_t;
        case Type::timbre:   return "Timbre da nota (MPE, slide)"_t;
        case Type::pitch:    break;
    }
    return "Pitch da nota (MPE)"_t;
}

float getDefault (Type t)
{
    switch (t)
    {
        case Type::pressure: return (float) te::MidiList::defaultInitialPressureValue;
        case Type::timbre:   return (float) te::MidiList::defaultInitialTimbreValue;
        case Type::pitch:    break;
    }
    return (float) te::MidiList::defaultInitialPitchBendValue;
}

juce::Range<float> getRange (Type t)
{
    return t == Type::pitch ? juce::Range<float> (-48.0f, 48.0f) : juce::Range<float> (0.0f, 1.0f);
}

static const juce::Identifier& initialID (Type t)
{
    switch (t)
    {
        case Type::pressure: return IDs::pres;
        case Type::timbre:   return IDs::timb;
        case Type::pitch:    break;
    }
    return IDs::bend;
}

std::vector<Point> getPoints (const te::MidiNote& n, Type t)
{
    std::vector<Point> pts;
    const auto& id = getID (t);
    for (auto c : n.state)
        if (c.hasType (id))
            pts.push_back ({ (double) c[IDs::b], (float) c[IDs::v] });
    std::stable_sort (pts.begin(), pts.end(), [] (const Point& a, const Point& b) { return a.beat < b.beat; });
    return pts;
}

float getValueAt (const te::MidiNote& n, Type t, double beat)
{
    float v = n.state.getProperty (initialID (t), getDefault (t));
    for (auto& p : getPoints (n, t))
    {
        if (p.beat > beat + 1.0e-9) break;
        v = p.value;
    }
    return v;
}

bool hasExpression (const te::MidiNote& n)
{
    for (auto c : n.state)
        if (te::MidiExpression::isExpression (c.getType()))
            return true;
    return false;
}

bool hasExpression (const te::MidiNote& n, Type t)
{
    const float def = getDefault (t);
    if (std::abs ((float) n.state.getProperty (initialID (t), def) - def) > 1.0e-4f)
        return true;
    for (auto& p : getPoints (n, t))
        if (std::abs (p.value - def) > 1.0e-4f)
            return true;
    return false;
}

static void removeRange (te::MidiNote& n, Type t, double from, double to, juce::UndoManager* um)
{
    const auto& id = getID (t);
    for (int i = n.state.getNumChildren(); --i >= 0;)
    {
        auto c = n.state.getChild (i);
        const double b = c[IDs::b];
        if (c.hasType (id) && b >= from - 1.0e-9 && b <= to + 1.0e-9)
            n.state.removeChild (i, um);
    }
}

static void addPoint (te::MidiNote& n, Type t, double beat, float value, juce::UndoManager* um)
{
    juce::ValueTree e (getID (t));
    e.setProperty (IDs::b, beat, nullptr);
    e.setProperty (IDs::v, getRange (t).clipValue (value), nullptr);
    // Keep the children in time order
    int index = 0;
    while (index < n.state.getNumChildren() && (double) n.state.getChild (index)[IDs::b] <= beat)
        ++index;
    n.state.addChild (e, index, um);
}

void drawLine (te::MidiClip& clip, te::MidiNote& n, Type t, double b1, float v1, double b2, float v2,
               double stepBeats, juce::UndoManager* um)
{
    const double len = n.getLengthBeats().inBeats();
    if (b2 < b1) { std::swap (b1, b2); std::swap (v1, v2); }
    b1 = juce::jlimit (0.0, len, b1);
    b2 = juce::jlimit (0.0, len, b2);
    removeRange (n, t, b1, b2, um);

    const int steps = std::max (1, (int) std::ceil ((b2 - b1) / std::max (1.0e-3, stepBeats)));
    for (int i = 0; i <= steps; ++i)
    {
        const double a = (double) i / steps;
        addPoint (n, t, b1 + (b2 - b1) * a, (float) (v1 + (v2 - v1) * a), um);
        if (b2 - b1 < 1.0e-9) break;
    }
    // The note starts from the first point's value when the line starts at 0
    if (b1 < 1.0e-9)
        n.state.setProperty (initialID (t), getRange (t).clipValue (v1), um);
    clip.edit.restartPlayback();
}

void erase (te::MidiClip& clip, te::MidiNote& n, Type t, double from, double to, juce::UndoManager* um)
{
    removeRange (n, t, std::min (from, to), std::max (from, to), um);
    if (std::min (from, to) <= 1.0e-9)
        n.state.removeProperty (initialID (t), um);
    clip.edit.restartPlayback();
}

void clear (te::MidiClip& clip, te::MidiNote& n, Type t, juce::UndoManager* um)
{
    erase (clip, n, t, -1.0, 1.0e9, um);
}

bool glideToNext (te::MidiClip& clip, te::MidiNote& n, double glideBeats, juce::UndoManager* um)
{
    const double end = n.getEndBeat().inBeats();
    te::MidiNote* next = nullptr;
    for (auto o : clip.getSequence().getNotes())
    {
        if (o == &n) continue;
        const double s = o->getStartBeat().inBeats();
        if (s < end - 0.02 || s > end + 1.0) continue;
        if (next == nullptr || s < next->getStartBeat().inBeats() - 1.0e-6
             || (std::abs (s - next->getStartBeat().inBeats()) < 1.0e-6
                  && std::abs (o->getNoteNumber() - n.getNoteNumber()) < std::abs (next->getNoteNumber() - n.getNoteNumber())))
            next = o;
    }
    if (next == nullptr || next->getNoteNumber() == n.getNoteNumber())
        return false;

    const double len = n.getLengthBeats().inBeats();
    const double g = juce::jlimit (1.0 / 64.0, len, glideBeats);
    const float target = (float) (next->getNoteNumber() - n.getNoteNumber());
    clear (clip, n, Type::pitch, um);
    if (len - g > 1.0e-6)
        addPoint (n, Type::pitch, len - g, 0.0f, um);
    drawLine (clip, n, Type::pitch, len - g, 0.0f, len, target, 1.0 / 64.0, um);
    return true;
}

void addVibrato (te::MidiClip& clip, te::MidiNote& n, float depth, double cyclesPerBeat, double delayBeats, juce::UndoManager* um)
{
    const double len = n.getLengthBeats().inBeats();
    clear (clip, n, Type::pitch, um);
    const double step = 1.0 / (cyclesPerBeat * 12.0);
    const double fade = 0.5;
    for (double b = 0.0; b <= len + 1.0e-9; b += step)
    {
        float v = 0.0f;
        if (b > delayBeats)
        {
            const double t = b - delayBeats;
            const float amount = (float) std::min (1.0, t / fade);
            v = depth * amount * (float) std::sin (juce::MathConstants<double>::twoPi * cyclesPerBeat * t);
        }
        addPoint (n, Type::pitch, b, v, um);
    }
    clip.edit.restartPlayback();
}

//==============================================================================
static bool trackHasMPEClip (te::AudioTrack& track)
{
    for (auto c : track.getClips())
        if (auto mc = dynamic_cast<te::MidiClip*> (c); mc != nullptr && mc->getMPEMode())
            return true;
    for (auto slot : track.getClipSlotList().getClipSlots())
        if (auto mc = dynamic_cast<te::MidiClip*> (slot->getClip()); mc != nullptr && mc->getMPEMode())
            return true;
    return false;
}

void syncTrack (te::AudioTrack& track)
{
    const bool mpe = trackHasMPEClip (track);
    for (auto p : track.pluginList)
    {
        if (dynamic_cast<te::FourOscPlugin*> (p) != nullptr || dynamic_cast<ImpSynth*> (p) != nullptr
             || dynamic_cast<SamplerInstrument*> (p) != nullptr)
            if ((bool) p->state.getProperty (IDs::mpe) != mpe)
                p->state.setProperty (IDs::mpe, mpe, nullptr);
    }
}

void setClipMPE (te::MidiClip& clip, bool on, juce::UndoManager* um)
{
    juce::ignoreUnused (um);
    clip.setMPEMode (on);
    if (auto t = dynamic_cast<te::AudioTrack*> (clip.getTrack()))
        syncTrack (*t);
    else if (auto slot = clip.getClipSlot())
        if (auto st = dynamic_cast<te::AudioTrack*> (&slot->track))
            syncTrack (*st);
}

//==============================================================================
bool looksLikeMPEController (const juce::String& name)
{
    for (auto s : { "Seaboard", "LinnStrument", "Osmose", "Sensel", "Morph", "Joue", "Erae",
                    "Continuum", "EaganMatrix", "K-Board", "Lightpad", "BLOCK", "MPE" })
        if (name.containsIgnoreCase (s))
            return true;
    return false;
}

static juce::File settingsFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
             .getChildFile ("Imp").getChildFile ("mpe.txt");
}

bool isRecordingAllInputsAsMPE()
{
    return settingsFile().loadFileAsString().trim() == "todas";
}

void setRecordAllInputsAsMPE (bool all)
{
    auto f = settingsFile();
    f.getParentDirectory().createDirectory();
    f.replaceWithText (all ? "todas" : "auto");
}

void applyRecordingMode (te::Engine& engine)
{
    const bool all = isRecordingAllInputsAsMPE();
    for (auto& in : engine.getDeviceManager().getMidiInDevices())
        in->recordToNoteAutomation = all || looksLikeMPEController (in->getName());
}

/** Stricter than Tracktion's check, which takes any file with notes and controllers on two
    channels (a General MIDI song) for MPE, and would then read a 2-semitone bend as 48.
    MPE: an MPE configuration message, or notes on several channels with one note at a time
    per channel, bends on more than one channel, no drums channel and no program changes. */
static bool looksLikeMPE (const juce::File& f)
{
    juce::MidiFile mf;
    {
        juce::FileInputStream in (f);
        if (! in.openedOk() || ! mf.readFrom (in))
            return false;
    }
    juce::MidiMessageSequence all;
    for (int t = 0; t < mf.getNumTracks(); ++t)
        all.addSequence (*mf.getTrack (t), 0.0);
    all.updateMatchedPairs();

    juce::BigInteger noteChannels, bendChannels;
    int sounding[17] {}, notes = 0, overlapping = 0;
    bool rpnMsb = false;
    for (auto e : all)
    {
        const auto& m = e->message;
        const int ch = m.getChannel();
        if (m.isController() && m.getControllerNumber() == 101 && m.getControllerValue() == 0) rpnMsb = true;
        if (m.isController() && m.getControllerNumber() == 100 && m.getControllerValue() == 6 && rpnMsb
             && (ch == 1 || ch == 16))
            return true;   // MPE configuration message
        if (m.isProgramChange()) return false;
        if (m.isNoteOn())
        {
            if (ch == 10) return false;
            noteChannels.setBit (ch);
            ++notes;
            if (sounding[ch] > 0) ++overlapping;
            ++sounding[ch];
        }
        else if (m.isNoteOff() && ch >= 1 && ch <= 16 && sounding[ch] > 0)
            --sounding[ch];
        else if (m.isPitchWheel())
            bendChannels.setBit (ch);
    }
    return notes > 0 && noteChannels.countNumberOfSetBits() > 1 && bendChannels.countNumberOfSetBits() > 1
             && overlapping * 10 <= notes;
}

std::unique_ptr<te::MidiList> readMPEFile (const juce::File& f)
{
    if (! looksLikeMPE (f))
        return {};
    auto lists = te::readFileToMidiList (f, true);
    if (lists.isEmpty())
        return {};
    // Merge the tracks
    auto merged = std::make_unique<te::MidiList>();
    for (auto l : lists)
        for (auto n : l->getNotes())
            merged->state.addChild (n->state.createCopy(), -1, nullptr);
    if (merged->getNotes().isEmpty())
        return {};
    return merged;
}
}
