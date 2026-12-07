#include "model/MusicXml.h"
#include "model/Project.h"
#include "model/Timeline.h"
#include "model/InstrumentLibrary.h"
#include <set>

namespace imp::MusicXml
{
using namespace Notation;

namespace
{
    constexpr int divisions = 8;   // per quarter: 32nd notes are 1
    constexpr double eps = 1.0e-6;
    const char* stepNames[] = { "C", "D", "E", "F", "G", "A", "B" };

    int toDivisions (double beats)   { return juce::roundToInt (beats * divisions); }

    juce::XmlElement* add (juce::XmlElement& parent, const juce::String& name, const juce::String& text = {})
    {
        auto e = parent.createNewChildElement (name);
        if (text.isNotEmpty()) e->addTextElement (text);
        return e;
    }

    juce::String accidentalName (int alter)
    {
        switch (alter)
        {
            case -2: return "flat-flat";
            case -1: return "flat";
            case 1:  return "sharp";
            case 2:  return "double-sharp";
            default: return "natural";
        }
    }

    void writeMeasure (juce::XmlElement& part, const Part& p, size_t mi, const juce::String& partId,
                       const std::map<int, juce::String>& drumIds)
    {
        const auto& score = p.score;
        const auto& m = score.measures[mi];
        auto* measure = part.createNewChildElement ("measure");
        measure->setAttribute ("number", m.number);
        const bool drums = score.clef == Clef::percussion;

        if (mi == 0 || m.showTime)
        {
            auto* attr = add (*measure, "attributes");
            if (mi == 0)
            {
                add (*attr, "divisions", juce::String (divisions));
                auto* key = add (*attr, "key");
                add (*key, "fifths", juce::String (score.key.fifths));
                add (*key, "mode", score.key.minor ? "minor" : "major");
            }
            auto* time = add (*attr, "time");
            add (*time, "beats", juce::String (m.beats));
            add (*time, "beat-type", "4");
            if (mi == 0)
            {
                if (score.numStaves() == 2) add (*attr, "staves", "2");
                for (int staff = 0; staff < score.numStaves(); ++staff)
                {
                    auto* clef = add (*attr, "clef");
                    if (score.numStaves() == 2) clef->setAttribute ("number", staff + 1);
                    const auto c = score.staffClef (staff);
                    if (c == Clef::percussion) add (*clef, "sign", "percussion");
                    else if (c == Clef::bass) { add (*clef, "sign", "F"); add (*clef, "line", "4"); }
                    else { add (*clef, "sign", "G"); add (*clef, "line", "2"); }
                }
            }
        }
        if (mi == 0)
        {
            auto* dir = add (*measure, "direction");
            dir->setAttribute ("placement", "above");
            auto* metronome = add (*add (*dir, "direction-type"), "metronome");
            add (*metronome, "beat-unit", "quarter");
            add (*metronome, "per-minute", juce::String (juce::roundToInt (score.bpm)));
            add (*dir, "sound")->setAttribute ("tempo", juce::String (score.bpm, 2));
        }

        for (int staff = 0; staff < score.numStaves(); ++staff)
        {
            if (staff > 0)
                add (*add (*measure, "backup"), "duration", juce::String (toDivisions (m.beats)));

            const auto& events = m.staves[staff];
            std::map<int, int> current;   // accidentals in effect in this bar
            for (size_t i = 0; i < events.size(); ++i)
            {
                const auto& e = events[i];
                const juce::String voice (staff == 0 ? 1 : 5);
                if (e.isRest())
                {
                    auto* note = add (*measure, "note");
                    auto* rest = add (*note, "rest");
                    const bool wholeBar = e.duration.value == Value::whole && e.length >= m.beats - eps;
                    if (wholeBar) rest->setAttribute ("measure", "yes");
                    add (*note, "duration", juce::String (toDivisions (e.length)));
                    add (*note, "voice", voice);
                    if (! wholeBar)
                    {
                        add (*note, "type", musicXmlType (e.duration.value));
                        for (int d = 0; d < e.duration.dots; ++d) add (*note, "dot");
                    }
                    if (score.numStaves() == 2) add (*note, "staff", juce::String (staff + 1));
                    continue;
                }

                // Beams: begin / continue / end, and hooks for lone 16ths
                auto flagsAt = [&] (size_t k) { return k < events.size() && events[k].beam == e.beam && e.beam >= 0 ? flagsOf (events[k].duration.value) : 0; };
                const bool hasPrev = i > 0 && events[i - 1].beam == e.beam && e.beam >= 0;
                const bool hasNext = i + 1 < events.size() && events[i + 1].beam == e.beam && e.beam >= 0;
                const int flags = flagsOf (e.duration.value);

                for (int k = 0; k < e.pitches.size(); ++k)
                {
                    auto* note = add (*measure, "note");
                    if (k > 0) add (*note, "chord");
                    const int pitch = e.pitches[k];
                    if (drums)
                    {
                        auto place = drumPlace (pitch);
                        auto* un = add (*note, "unpitched");
                        add (*un, "display-step", stepNames[((place.diatonic % 7) + 7) % 7]);
                        add (*un, "display-octave", juce::String (place.diatonic / 7));
                    }
                    else
                    {
                        auto sp = spell (pitch, score.key);
                        auto* pi = add (*note, "pitch");
                        add (*pi, "step", stepNames[sp.step]);
                        if (sp.alter != 0) add (*pi, "alter", juce::String (sp.alter));
                        add (*pi, "octave", juce::String (sp.octave));
                    }
                    add (*note, "duration", juce::String (toDivisions (e.length)));
                    if (e.tiedFromPrevious) add (*note, "tie")->setAttribute ("type", "stop");
                    if (e.tieToNext)        add (*note, "tie")->setAttribute ("type", "start");
                    if (drums)
                        if (auto it = drumIds.find (pitch); it != drumIds.end())
                            add (*note, "instrument")->setAttribute ("id", it->second);
                    add (*note, "voice", voice);
                    add (*note, "type", musicXmlType (e.duration.value));
                    for (int d = 0; d < e.duration.dots; ++d) add (*note, "dot");
                    if (! drums)
                    {
                        auto sp = spell (pitch, score.key);
                        const int d = sp.diatonic();
                        auto it = current.find (d);
                        const int inEffect = it != current.end() ? it->second : keyAlter (score.key, sp.step);
                        if (! e.tiedFromPrevious && inEffect != sp.alter)
                            add (*note, "accidental", accidentalName (sp.alter));
                        current[d] = sp.alter;
                    }
                    if (e.duration.value != Value::whole)
                    {
                        // Same rule as the view: low notes stem up
                        int sum = 0;
                        for (auto q : e.pitches) sum += drums ? drumPlace (q).diatonic : spell (q, score.key).diatonic();
                        const double middle = drums ? 34.0 : (score.staffClef (staff) == Clef::bass ? 22.0 : 34.0);
                        add (*note, "stem", drums || (double) sum / e.pitches.size() < middle ? "up" : "down");
                    }
                    if (drums && drumPlace (pitch).cross) add (*note, "notehead", "x");
                    if (score.numStaves() == 2) add (*note, "staff", juce::String (staff + 1));
                    if (k == 0 && e.beam >= 0)
                        for (int level = 1; level <= flags; ++level)
                        {
                            const bool prev = hasPrev && flagsAt (i - 1) >= level;
                            const bool next = hasNext && flagsAt (i + 1) >= level;
                            juce::String type = prev && next ? "continue" : next ? "begin" : prev ? "end"
                                              : (i == 0 || ! hasPrev ? "forward hook" : "backward hook");
                            add (*note, "beam", type)->setAttribute ("number", level);
                        }
                    if (e.tiedFromPrevious || e.tieToNext)
                    {
                        auto* n = add (*note, "notations");
                        if (e.tiedFromPrevious) add (*n, "tied")->setAttribute ("type", "stop");
                        if (e.tieToNext)        add (*n, "tied")->setAttribute ("type", "start");
                    }
                }
            }
        }
        if (mi + 1 == score.measures.size())
        {
            auto* bar = add (*measure, "barline");
            bar->setAttribute ("location", "right");
            add (*bar, "bar-style", "light-heavy");
        }
        juce::ignoreUnused (partId);
    }

    juce::String plain (juce::String s)
    {
        s = s.toLowerCase();
        const char* from[] = { "á", "à", "â", "ã", "é", "ê", "í", "ó", "ô", "õ", "ú", "ç" };
        const char* to[]   = { "a", "a", "a", "a", "e", "e", "i", "o", "o", "o", "u", "c" };
        for (size_t i = 0; i < std::size (from); ++i)
            s = s.replace (juce::String::fromUTF8 (from[i]), to[i]);
        return s;
    }
}

//==============================================================================
std::unique_ptr<juce::XmlElement> write (const std::vector<Part>& parts, const juce::String& title)
{
    auto root = std::make_unique<juce::XmlElement> ("score-partwise");
    root->setAttribute ("version", "4.0");
    if (title.isNotEmpty())
        add (*add (*root, "work"), "work-title", title);
    auto* ident = add (*root, "identification");
    auto* enc = add (*ident, "encoding");
    add (*enc, "software", "Imp");
    add (*enc, "encoding-date", juce::Time::getCurrentTime().formatted ("%Y-%m-%d"));

    auto* list = add (*root, "part-list");
    std::vector<std::map<int, juce::String>> drumIds (parts.size());
    for (size_t i = 0; i < parts.size(); ++i)
    {
        const auto& p = parts[i];
        const juce::String id = "P" + juce::String ((int) i + 1);
        auto* sp = add (*list, "score-part");
        sp->setAttribute ("id", id);
        add (*sp, "part-name", p.name.isNotEmpty() ? p.name : id);
        if (p.score.clef == Clef::percussion)
        {
            // One instrument per drum, so other apps play the right sound
            std::set<int> used;
            for (auto& m : p.score.measures)
                for (auto& e : m.staves[0])
                    for (auto q : e.pitches) used.insert (q);
            for (auto q : used)
            {
                const auto iid = id + "-I" + juce::String (q);
                drumIds[i][q] = iid;
                auto* si = add (*sp, "score-instrument");
                si->setAttribute ("id", iid);
                add (*si, "instrument-name", drumPlace (q).name);
            }
            for (auto q : used)
            {
                auto* mi = add (*sp, "midi-instrument");
                mi->setAttribute ("id", drumIds[i][q]);
                add (*mi, "midi-channel", "10");
                add (*mi, "midi-unpitched", juce::String (q + 1));
            }
        }
        else if (p.midiProgram > 0)
        {
            auto* si = add (*sp, "score-instrument");
            si->setAttribute ("id", id + "-I1");
            add (*si, "instrument-name", p.name);
            auto* mi = add (*sp, "midi-instrument");
            mi->setAttribute ("id", id + "-I1");
            add (*mi, "midi-channel", juce::String ((int) i % 15 + 1 + ((int) i % 15 >= 9 ? 1 : 0)));
            add (*mi, "midi-program", juce::String (p.midiProgram));
        }
    }

    for (size_t i = 0; i < parts.size(); ++i)
    {
        const juce::String id = "P" + juce::String ((int) i + 1);
        auto* part = add (*root, "part");
        part->setAttribute ("id", id);
        for (size_t mi = 0; mi < parts[i].score.measures.size(); ++mi)
            writeMeasure (*part, parts[i], mi, id, drumIds[i]);
    }
    return root;
}

bool writeFile (const std::vector<Part>& parts, const juce::String& title, const juce::File& file)
{
    auto xml = write (parts, title);
    juce::XmlElement::TextFormat format;
    format.dtd = "<!DOCTYPE score-partwise PUBLIC \"-//Recordare//DTD MusicXML 4.0 Partwise//EN\" \"http://www.musicxml.org/dtds/partwise.dtd\">";
    return xml->writeTo (file, format);
}

std::vector<Part> partsOfSong (Project& project, double grid)
{
    std::vector<Part> parts;
    // All parts share the song's length so the measures line up
    double songLength = 0.0;
    struct Source { te::AudioTrack* track; std::vector<Note> notes; };
    std::vector<Source> sources;
    for (auto t : project.getTracks())
    {
        const auto kind = getTrackKind (*t);
        if (kind != TrackKind::instrument && kind != TrackKind::drums) continue;
        double length = 0.0;
        auto notes = notesOfTrack (*t, length);
        if (notes.empty()) continue;
        songLength = std::max (songLength, length);
        sources.push_back ({ t, std::move (notes) });
    }
    for (auto& s : sources)
    {
        auto o = optionsFor (project.getEdit(), s.notes, true);
        if (getTrackKind (*s.track) == TrackKind::drums) o.clef = Clef::percussion;
        o.grid = grid;
        Part p;
        p.name = s.track->getName();
        p.score = build (s.notes, songLength, o);
        parts.push_back (std::move (p));
    }
    // One key for the whole score: the song's (or the one guessed from all the notes)
    if (! parts.empty())
    {
        std::vector<Note> all;
        for (auto& s : sources)
            if (getTrackKind (*s.track) != TrackKind::drums)
                all.insert (all.end(), s.notes.begin(), s.notes.end());
        const auto key = optionsFor (project.getEdit(), all, true).key;
        for (auto& p : parts)
            if (p.score.clef != Clef::percussion) p.score.key = key;
    }
    return parts;
}

//==============================================================================
std::optional<Imported> parse (const juce::XmlElement& root)
{
    if (! root.hasTagName ("score-partwise"))
        return {};

    Imported result;
    if (auto* work = root.getChildByName ("work"))
        if (auto* t = work->getChildByName ("work-title")) result.title = t->getAllSubText().trim();
    if (result.title.isEmpty())
        if (auto* t = root.getChildByName ("movement-title")) result.title = t->getAllSubText().trim();

    // Parts: names, programs, drums
    struct PartInfo { juce::String name; int program = -1; bool drums = false; std::map<juce::String, int> unpitched; };
    std::map<juce::String, PartInfo> infos;
    if (auto* list = root.getChildByName ("part-list"))
        for (auto* sp : list->getChildWithTagNameIterator ("score-part"))
        {
            PartInfo info;
            if (auto* n = sp->getChildByName ("part-name")) info.name = n->getAllSubText().trim();
            for (auto* mi : sp->getChildWithTagNameIterator ("midi-instrument"))
            {
                if (auto* ch = mi->getChildByName ("midi-channel"); ch != nullptr && ch->getAllSubText().getIntValue() == 10) info.drums = true;
                if (auto* pr = mi->getChildByName ("midi-program")) info.program = pr->getAllSubText().getIntValue();
                if (auto* un = mi->getChildByName ("midi-unpitched"))
                {
                    info.unpitched[mi->getStringAttribute ("id")] = un->getAllSubText().getIntValue() - 1;
                    info.drums = true;
                }
            }
            infos[sp->getStringAttribute ("id")] = info;
        }

    bool firstPart = true;
    for (auto* partEl : root.getChildWithTagNameIterator ("part"))
    {
        auto& info = infos[partEl->getStringAttribute ("id")];
        ImportedPart part;
        part.name = info.name;
        part.midiProgram = info.program;
        part.drums = info.drums;

        double divs = 1.0;
        int measureBeats = 4;   // in quarters (rounded)
        double measureBeatsExact = 4.0;
        double measureStart = 0.0;
        std::map<int, size_t> openTies;   // pitch -> note index

        for (auto* measure : partEl->getChildWithTagNameIterator ("measure"))
        {
            double pos = 0.0, maxPos = 0.0, lastStart = 0.0;
            for (auto* el : measure->getChildIterator())
            {
                const auto tag = el->getTagName();
                if (tag == "attributes")
                {
                    if (auto* d = el->getChildByName ("divisions")) divs = std::max (1.0, d->getAllSubText().getDoubleValue());
                    if (auto* t = el->getChildByName ("time"))
                    {
                        const int beats = t->getChildElementAllSubText ("beats", "4").getIntValue();
                        const int type = t->getChildElementAllSubText ("beat-type", "4").getIntValue();
                        if (beats > 0 && type > 0)
                        {
                            measureBeatsExact = beats * 4.0 / type;
                            measureBeats = juce::roundToInt (measureBeatsExact);
                            if (firstPart)
                                result.timeSigs.push_back ({ measureStart, std::max (1, measureBeats) });
                        }
                    }
                    if (auto* k = el->getChildByName ("key"); k != nullptr && firstPart && ! result.key.has_value())
                    {
                        KeySig ks;
                        ks.fifths = juce::jlimit (-7, 7, k->getChildElementAllSubText ("fifths", "0").getIntValue());
                        ks.minor = k->getChildElementAllSubText ("mode", "major").trim() == "minor";
                        result.key = ks;
                    }
                    for (auto* c : el->getChildWithTagNameIterator ("clef"))
                        if (c->getChildElementAllSubText ("sign", {}).trim() == "percussion") part.drums = true;
                }
                else if (tag == "backup" || tag == "forward")
                {
                    const double d = el->getChildElementAllSubText ("duration", "0").getDoubleValue() / divs;
                    pos += tag == "backup" ? -d : d;
                    pos = std::max (0.0, pos);
                    maxPos = std::max (maxPos, pos);
                }
                else if (tag == "direction" || tag == "sound")
                {
                    auto* sound = tag == "sound" ? el : el->getChildByName ("sound");
                    if (sound != nullptr && sound->hasAttribute ("tempo") && result.bpm <= 0.0)
                        result.bpm = sound->getDoubleAttribute ("tempo");
                    if (result.bpm <= 0.0)
                        if (auto* dt = el->getChildByName ("direction-type"))
                            if (auto* met = dt->getChildByName ("metronome"))
                                if (met->getChildElementAllSubText ("beat-unit", {}).trim() == "quarter")
                                    result.bpm = met->getChildElementAllSubText ("per-minute", "0").getDoubleValue();
                }
                else if (tag == "note")
                {
                    if (el->getChildByName ("grace") != nullptr || el->getChildByName ("cue") != nullptr)
                        continue;
                    const bool chord = el->getChildByName ("chord") != nullptr;
                    const double d = el->getChildElementAllSubText ("duration", "0").getDoubleValue() / divs;
                    const double start = chord ? lastStart : pos;
                    if (! chord)
                    {
                        lastStart = pos;
                        pos += d;
                        maxPos = std::max (maxPos, pos);
                    }
                    if (el->getChildByName ("rest") != nullptr || d <= 0.0)
                        continue;

                    int pitch = -1;
                    if (auto* p = el->getChildByName ("pitch"))
                    {
                        const auto step = p->getChildElementAllSubText ("step", "C").trim().toUpperCase();
                        const int s = juce::jmax (0, juce::String ("CDEFGAB").indexOf (step));
                        Spelling spl;
                        spl.step = s;
                        spl.alter = juce::roundToInt (p->getChildElementAllSubText ("alter", "0").getDoubleValue());
                        spl.octave = p->getChildElementAllSubText ("octave", "4").getIntValue();
                        pitch = spl.pitch();
                    }
                    else if (auto* u = el->getChildByName ("unpitched"))
                    {
                        part.drums = true;
                        if (auto* inst = el->getChildByName ("instrument"))
                            if (auto it = info.unpitched.find (inst->getStringAttribute ("id")); it != info.unpitched.end())
                                pitch = it->second;
                        if (pitch < 0)
                        {
                            const auto step = u->getChildElementAllSubText ("display-step", "C").trim().toUpperCase();
                            const int diatonic = u->getChildElementAllSubText ("display-octave", "5").getIntValue() * 7
                                               + juce::jmax (0, juce::String ("CDEFGAB").indexOf (step));
                            const bool cross = el->getChildElementAllSubText ("notehead", {}).trim() == "x";
                            static const int drums[] = { 36, 38, 37, 42, 44, 49, 51, 48, 45, 41 };
                            int best = 38, bestScore = 1000;
                            for (int q : drums)
                            {
                                const auto place = drumPlace (q);
                                const int score = std::abs (place.diatonic - diatonic) * 2 + (place.cross != cross ? 1 : 0);
                                if (score < bestScore) { bestScore = score; best = q; }
                            }
                            pitch = best;
                        }
                    }
                    if (pitch < 0 || pitch > 127)
                        continue;

                    bool tieStop = false, tieStart = false;
                    for (auto* t : el->getChildWithTagNameIterator ("tie"))
                    {
                        if (t->getStringAttribute ("type") == "stop") tieStop = true;
                        if (t->getStringAttribute ("type") == "start") tieStart = true;
                    }
                    const double absStart = measureStart + start;
                    if (tieStop)
                        if (auto it = openTies.find (pitch); it != openTies.end())
                        {
                            auto& n = part.notes[it->second];
                            if (std::abs (n.start + n.length - absStart) < 0.01)
                            {
                                n.length += d;
                                if (! tieStart) openTies.erase (it);
                                continue;
                            }
                        }
                    Note n;
                    n.start = absStart;
                    n.length = d;
                    n.pitch = pitch;
                    n.velocity = 90;
                    part.notes.push_back (n);
                    if (tieStart) openTies[pitch] = part.notes.size() - 1;
                    else openTies.erase (pitch);
                }
            }
            // Pickup bars are shorter than the meter
            const bool implicit = measure->getStringAttribute ("implicit") == "yes";
            const double length = implicit && maxPos > eps ? maxPos : std::max (measureBeatsExact, maxPos);
            measureStart += length;
        }
        result.lengthBeats = std::max (result.lengthBeats, measureStart);
        result.parts.push_back (std::move (part));
        firstPart = false;
    }
    return result;
}

std::optional<Imported> read (const juce::File& file, juce::String* error)
{
    auto fail = [&] (const juce::String& message) -> std::optional<Imported>
    {
        if (error != nullptr) *error = message;
        return {};
    };

    std::unique_ptr<juce::XmlElement> xml;
    if (file.hasFileExtension ("mxl"))
    {
        // Zip: META-INF/container.xml points to the score
        juce::ZipFile zip (file);
        juce::String path;
        if (auto* entry = zip.getEntry ("META-INF/container.xml"))
            if (std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (*entry)); in != nullptr)
                if (auto container = juce::parseXML (in->readEntireStreamAsString()))
                    if (auto* files = container->getChildByName ("rootfiles"))
                        if (auto* rf = files->getChildByName ("rootfile"))
                            path = rf->getStringAttribute ("full-path");
        for (int i = 0; path.isEmpty() && i < zip.getNumEntries(); ++i)
        {
            auto name = zip.getEntry (i)->filename;
            if (! name.startsWith ("META-INF") && (name.endsWithIgnoreCase (".xml") || name.endsWithIgnoreCase (".musicxml")))
                path = name;
        }
        if (auto* entry = zip.getEntry (path))
            if (std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (*entry)); in != nullptr)
                xml = juce::parseXML (in->readEntireStreamAsString());
    }
    else
    {
        xml = juce::parseXML (file);
    }

    if (xml == nullptr)
        return fail (juce::String::fromUTF8 ("Não deu para ler o arquivo."));
    if (xml->hasTagName ("score-timewise"))
        return fail (juce::String::fromUTF8 ("Partituras \"timewise\" ainda não abrem. Exporte como MusicXML normal (partwise)."));
    auto result = parse (*xml);
    if (! result.has_value())
        return fail (juce::String::fromUTF8 ("Isso não é uma partitura MusicXML."));
    bool anyNotes = false;
    for (auto& p : result->parts) anyNotes = anyNotes || ! p.notes.empty();
    if (! anyNotes)
        return fail (juce::String::fromUTF8 ("A partitura não tem notas."));
    if (result->title.isEmpty())
        result->title = file.getFileNameWithoutExtension();
    return result;
}

juce::String instrumentFor (const juce::String& partName, int program)
{
    const auto n = plain (partName);
    auto has = [&] (std::initializer_list<const char*> words)
    {
        for (auto w : words) if (n.contains (w)) return true;
        return false;
    };
    if (has ({ "electric piano", "e. piano", "epiano", "rhodes", "wurli", "piano eletrico" })) return "piano-eletrico";
    if (has ({ "piano", "keyboard", "teclado", "celesta" })) return has ({ "celesta" }) ? "caixinha" : "piano";
    if (has ({ "organ", "orgao" })) return "orgao";
    if (has ({ "harpsichord", "cravo" })) return "cravo";
    if (has ({ "accordion", "sanfona", "acordeao", "bandoneon" })) return "sanfona";
    if (has ({ "pizz" })) return "pizzicato";
    if (has ({ "contrabass", "double bass", "contrabaixo", "upright bass" })) return "contrabaixo";
    if (has ({ "violao", "nylon", "classical guitar", "acoustic guitar" })) return "violao";
    if (has ({ "violin", "viola", "cello", "violino", "violoncelo", "string", "cordas", "violon" })) return "cordas";
    if (has ({ "harp", "harpa" })) return "harpa";
    if (has ({ "cavaquinho", "ukulele", "cavaco" })) return "cavaquinho";
    if (has ({ "distort", "overdrive", "rock guitar" })) return "guitarra-distorcida";
    if (has ({ "guitar", "guitarra" })) return "guitarra";
    if (has ({ "bass", "baixo" }) && ! has ({ "voice", "voz", "choir", "coro", "baritone", "bass clarinet" })) return "baixo";
    if (has ({ "sax" })) return "sax";
    if (has ({ "flute", "flauta", "piccolo", "flautim", "recorder", "clarinet", "clarinete", "oboe", "bassoon", "fagote", "pan flute", "pan pipe" })) return "flauta";
    if (has ({ "trumpet", "trompete", "trombone", "horn", "trompa", "tuba", "brass", "metais", "cornet", "flugel" })) return "metais";
    if (has ({ "choir", "coro", "coral", "voice", "voz", "vocal", "soprano", "alto", "tenor", "baritone", "contralto", "cantor", "aahs", "melodia" }))
        return "coral";
    if (has ({ "marimba", "xylophone", "xilofone" })) return "marimba";
    if (has ({ "vibraphone", "vibrafone" })) return "vibrafone";
    if (has ({ "glockenspiel", "bells", "lira" })) return "glockenspiel";
    if (has ({ "music box", "caixinha" })) return "caixinha";
    if (has ({ "kalimba", "mbira" })) return "kalimba";
    if (has ({ "steel" })) return "steel-drum";
    if (has ({ "tubular", "chimes", "sinos", "sino" })) return "sinos";

    // General MIDI families
    if (program >= 1 && program <= 3) return "piano";
    if (program >= 4 && program <= 6) return "piano-eletrico";
    if (program == 7) return "cravo";
    if (program == 8 || program == 9 || program == 11) return "caixinha";
    if (program == 10) return "glockenspiel";
    if (program == 12) return "vibrafone";
    if (program == 13 || program == 14) return "marimba";
    if (program == 15) return "sinos";
    if (program >= 17 && program <= 21) return "orgao";
    if (program >= 22 && program <= 24) return "sanfona";
    if (program >= 25 && program <= 26) return "violao";
    if (program >= 27 && program <= 29) return "guitarra";
    if (program >= 30 && program <= 32) return "guitarra-distorcida";
    if (program == 33) return "contrabaixo";
    if (program >= 34 && program <= 40) return "baixo";
    if (program == 46) return "pizzicato";
    if (program == 47) return "harpa";
    if (program >= 41 && program <= 52) return "cordas";
    if (program >= 53 && program <= 55) return "coral";
    if (program >= 57 && program <= 64) return "metais";
    if (program >= 65 && program <= 68) return "sax";
    if (program >= 69 && program <= 80) return "flauta";
    if (program == 109) return "kalimba";
    if (program == 115) return "steel-drum";
    return "piano";
}

juce::Array<te::AudioTrack*> importInto (Project& project, const juce::File& file, juce::String* error)
{
    juce::Array<te::AudioTrack*> tracks;
    auto score = read (file, error);
    if (! score.has_value())
        return tracks;

    auto& edit = project.getEdit();
    bool empty = true;
    for (auto t : project.getTracks())
        empty = empty && t->getClips().isEmpty();
    if (empty)
    {
        // A new song takes the score's tempo, meter and key
        if (score->bpm > 0.0)
            project.setBpm (juce::jlimit (20.0, 300.0, score->bpm));
        const auto allowed = Timeline::getAllowedNumerators();
        if (! score->timeSigs.empty() && allowed.contains (score->timeSigs.front().beats))
            Timeline::setTimeSig (edit, 0, score->timeSigs.front().beats);
        if (score->key.has_value())
        {
            // The tonic of the key: C major / A minor walk the circle of fifths
            const int pc = ((score->key->minor ? 9 : 0) + 7 * score->key->fifths % 12 + 24) % 12;
            Scales::set (edit, { pc, score->key->minor ? 2 : 1 }, &edit.getUndoManager());
        }
    }

    const double bar = std::max (1, score->timeSigs.empty() ? 4 : score->timeSigs.front().beats);
    for (auto& part : score->parts)
    {
        if (part.notes.empty()) continue;
        te::AudioTrack* track = nullptr;
        const auto name = part.name.isNotEmpty() ? part.name : score->title;
        if (part.drums)
            track = project.addDrumTrack (name);
        else
        {
            track = project.addLibraryInstrumentTrack (instrumentFor (part.name, part.midiProgram));
            if (track == nullptr) track = project.addInstrumentTrack (name);
            else if (name.isNotEmpty()) track->setName (name);
        }
        if (track == nullptr) continue;

        double end = 0.0;
        for (auto& n : part.notes) end = std::max (end, n.start + n.length);
        const double length = std::max (bar, std::ceil (std::max (end, score->lengthBeats) / bar - 1.0e-6) * bar);
        auto clip = project.addMidiClip (*track, te::BeatPosition(), te::BeatDuration::fromBeats (length));
        if (clip == nullptr) continue;
        clip->setName (score->title);
        auto& seq = clip->getSequence();
        for (auto& n : part.notes)
            seq.addNote (n.pitch, te::BeatPosition::fromBeats (n.start), te::BeatDuration::fromBeats (n.length), n.velocity, 0, nullptr);
        tracks.add (track);
    }
    if (tracks.isEmpty() && error != nullptr && error->isEmpty())
        *error = juce::String::fromUTF8 ("Não deu para criar as faixas.");
    return tracks;
}
}
