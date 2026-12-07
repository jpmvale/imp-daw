#include "model/ScoreLayout.h"
#include <BinaryData.h>
#include <array>

namespace imp::Notation
{
namespace
{
    constexpr double eps = 1.0e-6;

    // SMuFL code points (Bravura)
    namespace G
    {
        constexpr juce_wchar brace = 0xE000, gClef = 0xE050, fClef = 0xE062, percClef = 0xE069,
            timeSig0 = 0xE080, headWhole = 0xE0A2, headHalf = 0xE0A3, headBlack = 0xE0A4, headX = 0xE0A9,
            dot = 0xE1E7, flag8Up = 0xE240, flag8Down = 0xE241,
            flat = 0xE260, natural = 0xE261, sharp = 0xE262, doubleSharp = 0xE263, doubleFlat = 0xE264,
            restWhole = 0xE4E3, restHalf = 0xE4E4, restQuarter = 0xE4E5, rest8 = 0xE4E6,
            metQuarter = 0xECA5;
    }

    /** Glyph outlines in staff spaces (origin at the glyph origin, y down). */
    class Glyphs
    {
    public:
        static Glyphs& get()   { static Glyphs g; return g; }

        const juce::Path& path (juce_wchar c)
        {
            const juce::ScopedLock sl (lock);
            auto it = cache.find (c);
            if (it != cache.end())
                return it->second;
            auto p = outline (c);
            p.applyTransform (juce::AffineTransform::scale (unit));
            return cache[c] = p;
        }

    private:
        juce::CriticalSection lock;
        std::map<juce_wchar, juce::Path> cache;
        float unit = 1.0f;
        static constexpr float fontHeight = 100.0f;

        Glyphs()
        {
            // SMuFL: a black note head is exactly one staff space high
            auto head = outline (G::headBlack);
            const float h = head.getBounds().getHeight();
            unit = h > 0.0f ? 1.0f / h : 0.04f;
        }

        static juce::Path outline (juce_wchar c)
        {
            juce::Path p;
            auto tf = getMusicTypeface();
            if (tf == nullptr) return p;
            juce::Font font (juce::FontOptions (tf).withHeight (fontHeight));
            juce::GlyphArrangement ga;
            ga.addLineOfText (font, juce::String::charToString (c), 0.0f, 0.0f);
            ga.createPath (p);
            return p;
        }
    };

    float glyphWidth (juce_wchar c)   { return Glyphs::get().path (c).getBounds().getRight(); }

    juce_wchar accidentalGlyph (int alter)
    {
        switch (alter)
        {
            case -2: return G::doubleFlat;
            case -1: return G::flat;
            case 1:  return G::sharp;
            case 2:  return G::doubleSharp;
            default: return G::natural;
        }
    }

    struct NoteInfo
    {
        int pitch = 60, source = -1, line = 0;
        int alter = 0;
        bool showAccidental = false, cross = false;
        float x = 0.0f;   // head left (px), after shifting seconds
        float y = 0.0f;
        float accX = 0.0f;
    };

    struct EventInfo
    {
        const Event* event = nullptr;
        int measure = 0, staff = 0, system = 0;
        std::vector<NoteInfo> notes;   // low to high
        int accColumns = 0;
        bool shiftLeft = false, shiftRight = false;
        bool up = true;
        float x = 0.0f;                // head left (px), unshifted
        float headW = 1.18f;           // sp
        juce_wchar head = G::headBlack;
        float stemX = 0.0f, stemTip = 0.0f;
        bool hasStem = false;
    };

    float spaceFor (double beats)   { return 1.4f + 2.7f * (float) std::pow (std::max (0.03125, beats), 0.62); }
}

juce::Typeface::Ptr getMusicTypeface()
{
    static juce::Typeface::Ptr tf = juce::Typeface::createSystemTypefaceFor (BinaryData::Bravura_otf, (size_t) BinaryData::Bravura_otfSize);
    return tf;
}

void drawGlyph (juce::Graphics& g, juce_wchar c, juce::Point<float> at, float space)
{
    g.fillPath (Glyphs::get().path (c), juce::AffineTransform::scale (space).translated (at.x, at.y));
}

juce::Rectangle<float> glyphBounds (juce_wchar c, float space)
{
    return Glyphs::get().path (c).getBounds().transformedBy (juce::AffineTransform::scale (space));
}

//==============================================================================
ScoreLayout::ScoreLayout (const Score& s, const LayoutOptions& o) : score (s), options (o), sp (o.space)
{
    layout();
}

int ScoreLayout::bottomDiatonic (int staff) const
{
    return score.staffClef (staff) == Clef::bass ? 18 : 30;   // G2 or E4 on the bottom line
}

float ScoreLayout::lineY (int system, int staff, int line) const
{
    return systems[(size_t) system].staffTop[staff] + 4.0f * sp - (float) line * sp * 0.5f;
}

void ScoreLayout::layout()
{
    const int numStaves = score.numStaves();
    const bool drums = score.clef == Clef::percussion;
    const auto& key = score.key;

    //==========================================================================
    // Notes: staff lines and accidentals (they reset at each bar)
    std::vector<std::array<std::vector<EventInfo>, 2>> info (score.measures.size());
    for (size_t mi = 0; mi < score.measures.size(); ++mi)
    {
        auto& m = score.measures[mi];
        for (int staff = 0; staff < numStaves; ++staff)
        {
            std::map<int, int> current;   // diatonic -> alteration in effect
            auto alterIn = [&] (int diatonic)
            {
                auto it = current.find (diatonic);
                return it != current.end() ? it->second : keyAlter (key, ((diatonic % 7) + 7) % 7);
            };
            for (auto& e : m.staves[staff])
            {
                EventInfo ei;
                ei.event = &e;
                ei.measure = (int) mi;
                ei.staff = staff;
                for (int i = 0; i < e.pitches.size(); ++i)
                {
                    NoteInfo n;
                    n.pitch = e.pitches[i];
                    n.source = e.sources[i];
                    if (drums)
                    {
                        auto place = drumPlace (n.pitch);
                        n.line = place.diatonic - 30;
                        n.cross = place.cross;
                    }
                    else
                    {
                        const auto spelt = spell (n.pitch, key);
                        const int d = spelt.diatonic();
                        n.line = d - bottomDiatonic (staff);
                        n.alter = spelt.alter;
                        n.showAccidental = ! e.tiedFromPrevious && alterIn (d) != spelt.alter;
                        current[d] = spelt.alter;
                    }
                    ei.notes.push_back (n);
                }
                std::sort (ei.notes.begin(), ei.notes.end(), [] (const NoteInfo& a, const NoteInfo& b) { return a.line < b.line; });

                // Accidentals in columns, top down, so close ones don't overlap
                std::vector<std::vector<int>> columns;
                for (auto it = ei.notes.rbegin(); it != ei.notes.rend(); ++it)
                {
                    if (! it->showAccidental) continue;
                    size_t c = 0;
                    for (; c < columns.size(); ++c)
                    {
                        bool clash = false;
                        for (int other : columns[c]) clash = clash || std::abs (other - it->line) < 6;
                        if (! clash) break;
                    }
                    if (c == columns.size()) columns.emplace_back();
                    columns[c].push_back (it->line);
                    it->accX = (float) c;   // column for now
                }
                ei.accColumns = (int) columns.size();

                if (! e.isRest())
                {
                    ei.head = e.duration.value == Value::whole ? G::headWhole : e.duration.value == Value::half ? G::headHalf : G::headBlack;
                    ei.headW = e.duration.value == Value::whole ? 1.688f : 1.18f;
                    const int lo = ei.notes.front().line, hi = ei.notes.back().line;
                    ei.up = drums || (lo + hi) < 8;
                    // Seconds: one of the two heads goes to the other side of the stem
                    for (size_t i = 1; i < ei.notes.size(); ++i)
                        if (ei.notes[i].line - ei.notes[i - 1].line == 1)
                        {
                            if (ei.up) ei.shiftRight = true; else ei.shiftLeft = true;
                        }
                }
                info[mi][(size_t) staff].push_back (std::move (ei));
            }
        }
    }

    //==========================================================================
    // Horizontal spacing of each measure (in staff spaces, before justifying)
    struct MeasureSpacing
    {
        std::vector<double> beats;
        std::vector<float> before, gaps;   // gaps[i]: from slot i to the next (or the bar line)
        float lead = 1.0f;                 // from the bar line to the first head
        float timeSig = 0.0f;
        bool wholeRest = false;
    };
    std::vector<MeasureSpacing> spacing (score.measures.size());
    for (size_t mi = 0; mi < score.measures.size(); ++mi)
    {
        auto& m = score.measures[mi];
        auto& s = spacing[mi];
        for (int staff = 0; staff < numStaves; ++staff)
            for (auto& e : m.staves[staff])
                if (std::find_if (s.beats.begin(), s.beats.end(), [&] (double b) { return std::abs (b - e.start) < eps; }) == s.beats.end())
                    s.beats.push_back (e.start);
        std::sort (s.beats.begin(), s.beats.end());
        if (s.beats.empty()) s.beats.push_back (m.start);

        bool allWholeRests = true;
        for (int staff = 0; staff < numStaves; ++staff)
            allWholeRests = allWholeRests && m.staves[staff].size() == 1 && m.staves[staff][0].isRest()
                            && m.staves[staff][0].duration.value == Value::whole;
        s.wholeRest = allWholeRests;

        std::vector<float> after (s.beats.size(), 0.0f);
        s.before.assign (s.beats.size(), 0.0f);
        for (int staff = 0; staff < numStaves; ++staff)
            for (auto& ei : info[mi][(size_t) staff])
            {
                const auto i = (size_t) (std::find_if (s.beats.begin(), s.beats.end(), [&] (double b) { return std::abs (b - ei.event->start) < eps; }) - s.beats.begin());
                float before = (float) ei.accColumns * 1.15f + (ei.accColumns > 0 ? 0.25f : 0.0f) + (ei.shiftLeft ? 1.1f : 0.0f);
                float aft = ei.event->isRest() ? 1.3f : ei.headW + (ei.shiftRight ? 1.1f : 0.0f);
                aft += (float) ei.event->duration.dots * 0.55f + (ei.event->duration.dots > 0 ? 0.2f : 0.0f);
                if (! ei.event->isRest() && ei.up && flagsOf (ei.event->duration.value) > 0 && ei.event->beam < 0)
                    aft += 1.0f;   // the flag
                s.before[i] = std::max (s.before[i], before);
                after[i] = std::max (after[i], aft);
            }

        s.timeSig = m.showTime && mi > 0 ? 2.8f : 0.0f;
        s.lead = 1.1f + s.before[0] + s.timeSig;
        for (size_t i = 0; i < s.beats.size(); ++i)
        {
            const double next = i + 1 < s.beats.size() ? s.beats[i + 1] : m.start + m.beats;
            float gap = spaceFor (next - s.beats[i]);
            const float need = after[i] + (i + 1 < s.beats.size() ? 0.45f + s.before[i + 1] : 0.9f);
            s.gaps.push_back (std::max (gap, need));
        }
        if (s.wholeRest)
        {
            s.lead = 1.0f + s.timeSig;
            s.gaps = { std::max (8.0f, spaceFor (m.beats) * 1.4f) };
        }
    }
    auto naturalWidth = [&] (size_t mi)
    {
        float w = spacing[mi].lead;
        for (auto g : spacing[mi].gaps) w += g;
        return w;
    };

    //==========================================================================
    // Lines (systems)
    const float clefW = 3.6f;
    const float keyW = (float) std::abs (key.fifths) * 1.05f + (key.fifths != 0 ? 0.7f : 0.0f);
    auto headerWidth = [&] (size_t firstMeasure)
    {
        const bool time = score.measures[firstMeasure].showTime;
        return 0.8f + clefW + keyW + (time ? 2.8f : 0.0f) + 0.6f;
    };
    const float available = (options.width - 2.0f * options.margin) / sp;

    struct Line { size_t first, last; float header; };
    std::vector<Line> lines;
    for (size_t mi = 0; mi < score.measures.size();)
    {
        // The time signature of the line's first measure goes in the header
        const float header = headerWidth (mi);
        float used = header;
        size_t last = mi;
        for (size_t k = mi; k < score.measures.size(); ++k)
        {
            float w = naturalWidth (k) - (k == mi ? spacing[k].timeSig : 0.0f);
            if (k > mi && used + w > available) break;
            used += w;
            last = k;
        }
        lines.push_back ({ mi, last, header });
        mi = last + 1;
    }

    //==========================================================================
    // Title
    float y = options.top;
    if (options.showTitle && score.title.isNotEmpty())
    {
        Item t;
        t.kind = Item::Kind::text;
        t.text = score.title;
        t.fontSize = 3.0f * sp;
        t.bold = true;
        t.just = juce::Justification::centred;
        t.box = { options.margin, y, options.width - 2.0f * options.margin, 4.0f * sp };
        titleItems.push_back (t);
        y += 4.2f * sp;
        if (score.subtitle.isNotEmpty())
        {
            Item st = t;
            st.text = score.subtitle;
            st.bold = false;
            st.fontSize = 1.8f * sp;
            st.box = { options.margin, y, options.width - 2.0f * options.margin, 2.4f * sp };
            titleItems.push_back (st);
            y += 2.6f * sp;
        }
    }
    {
        // Tempo: a quarter note = bpm
        Item q;
        q.glyph = G::metQuarter;
        q.at = { options.margin + 0.5f * sp, y + 2.4f * sp };
        q.scale = 0.75f;
        q.box = { q.at.x, q.at.y - 3.0f * sp, 2.0f * sp, 3.2f * sp };
        titleItems.push_back (q);
        Item t;
        t.kind = Item::Kind::text;
        t.text = "= " + juce::String (juce::roundToInt (score.bpm));
        t.fontSize = 1.7f * sp;
        t.bold = true;
        t.box = { q.at.x + 1.3f * sp, y + 0.75f * sp, 8.0f * sp, 2.2f * sp };
        titleItems.push_back (t);
        y += 3.0f * sp;
    }
    titleBottom = y;

    //==========================================================================
    // Place the lines
    measures.assign (score.measures.size(), {});
    std::vector<EventInfo*> staffOrder[2];

    for (size_t li = 0; li < lines.size(); ++li)
    {
        auto& ln = lines[li];
        const int sysIndex = (int) li;
        System sys;
        sys.firstMeasure = (int) ln.first;
        sys.lastMeasure = (int) ln.last;
        sys.left = options.margin;
        sys.right = options.width - options.margin;

        // Room above and below for high and low notes
        int hi[2] = { 8, 8 }, lo[2] = { 0, 0 };
        for (size_t mi = ln.first; mi <= ln.last; ++mi)
            for (int staff = 0; staff < numStaves; ++staff)
                for (auto& ei : info[mi][(size_t) staff])
                    for (auto& n : ei.notes)
                    {
                        hi[staff] = std::max (hi[staff], n.line + (ei.up ? 7 : 0));
                        lo[staff] = std::min (lo[staff], n.line - (ei.up ? 0 : 7));
                    }
        auto roomAbove = [&] (int staff) { return std::max (3.2f, (float) (hi[staff] - 8) * 0.5f + 1.2f); };
        auto roomBelow = [&] (int staff) { return std::max (3.0f, (float) -lo[staff] * 0.5f + 1.2f); };

        sys.top = y;
        sys.staffTop[0] = y + roomAbove (0) * sp;
        if (numStaves == 2)
            sys.staffTop[1] = sys.staffTop[0] + (4.0f + std::max (6.5f, roomBelow (0) + roomAbove (1))) * sp;
        sys.bottom = sys.staffTop[numStaves - 1] + (4.0f + roomBelow (numStaves - 1)) * sp;
        systems.push_back (sys);
        items.emplace_back();
        auto& out = items.back();

        // Justify
        float natural = 0.0f;
        for (size_t mi = ln.first; mi <= ln.last; ++mi)
            natural += naturalWidth (mi) - (mi == ln.first ? spacing[mi].timeSig : 0.0f);
        float gapsTotal = 0.0f;
        for (size_t mi = ln.first; mi <= ln.last; ++mi)
            for (auto g : spacing[mi].gaps) gapsTotal += g;
        const bool lastLine = li + 1 == lines.size();
        const float spare = available - ln.header - natural;
        float stretch = 1.0f;
        if (gapsTotal > 0.0f && spare > 0.0f && (! lastLine || options.justifyLast || spare < 0.3f * available))
            stretch = 1.0f + spare / gapsTotal;

        // Staff lines, clef, key, time
        const float x0 = sys.left;
        float contentRight = x0 + ln.header * sp;
        for (size_t mi = ln.first; mi <= ln.last; ++mi)
        {
            contentRight += (spacing[mi].lead - (mi == ln.first ? spacing[mi].timeSig : 0.0f)) * sp;
            for (auto g : spacing[mi].gaps) contentRight += g * stretch * sp;
        }
        systems.back().right = sys.right = std::min (sys.right, contentRight);

        auto addLine = [&] (float xa, float ya, float xb, float yb, float thickness)
        {
            Item it;
            it.kind = Item::Kind::line;
            it.line = { xa, ya, xb, yb };
            it.thickness = thickness;
            it.box = juce::Rectangle<float> (juce::Point<float> (xa, ya), juce::Point<float> (xb, yb)).expanded (thickness);
            out.push_back (it);
        };
        auto addGlyph = [&] (juce_wchar c, float gx, float gy, int source = -1, float scale = 1.0f)
        {
            Item it;
            it.glyph = c;
            it.at = { gx, gy };
            it.scale = scale;
            it.source = source;
            it.box = Glyphs::get().path (c).getBounds().transformedBy (juce::AffineTransform::scale (sp * scale).translated (gx, gy)).expanded (1.0f);
            out.push_back (it);
        };
        auto addPath = [&] (const juce::Path& p, int source = -1)
        {
            Item it;
            it.kind = Item::Kind::path;
            it.path = p;
            it.source = source;
            it.box = p.getBounds().expanded (1.0f);
            out.push_back (it);
        };

        for (int staff = 0; staff < numStaves; ++staff)
        {
            for (int l = 0; l < 5; ++l)
            {
                const float ly = sys.staffTop[staff] + (float) l * sp;
                addLine (x0, ly, sys.right, ly, 0.13f * sp);
            }
            const auto clef = score.staffClef (staff);
            const float cx = x0 + 0.8f * sp;
            if (clef == Clef::bass)            addGlyph (G::fClef, cx, lineY (sysIndex, staff, 6));
            else if (clef == Clef::percussion) addGlyph (G::percClef, cx + 0.6f * sp, lineY (sysIndex, staff, 4));
            else                               addGlyph (G::gClef, cx, lineY (sysIndex, staff, 2));

            if (clef != Clef::percussion && key.fifths != 0)
            {
                static const int sharpLines[] = { 8, 5, 9, 6, 3, 7, 4 };
                static const int flatLines[]  = { 4, 7, 3, 6, 2, 5, 1 };
                const int shift = clef == Clef::bass ? -2 : 0;
                for (int i = 0; i < std::abs (key.fifths); ++i)
                {
                    const int l = (key.fifths > 0 ? sharpLines[i] : flatLines[i]) + shift;
                    addGlyph (key.fifths > 0 ? G::sharp : G::flat, x0 + (0.8f + clefW + 0.3f + (float) i * 1.05f) * sp, lineY (sysIndex, staff, l));
                }
            }
            if (score.measures[ln.first].showTime)
            {
                const float tx = x0 + (0.8f + clefW + keyW + 0.3f) * sp;
                const auto digit = (juce_wchar) (G::timeSig0 + juce::jlimit (0, 9, score.measures[ln.first].beats));
                addGlyph (digit, tx, lineY (sysIndex, staff, 6));
                addGlyph ((juce_wchar) (G::timeSig0 + 4), tx, lineY (sysIndex, staff, 2));
            }
        }
        if (numStaves == 2)
        {
            // Brace and the line that joins the staves
            const float top = sys.staffTop[0], bottom = sys.staffTop[1] + 4.0f * sp;
            addLine (x0, top, x0, bottom, 0.16f * sp);
            juce::Path brace = Glyphs::get().path (G::brace);
            const auto b = brace.getBounds();
            if (b.getHeight() > 0.0f)
            {
                // Scaled as a whole (wider as it gets taller), to the left of the staves
                const float h = bottom - top;
                const float k = h / b.getHeight();
                brace.applyTransform (juce::AffineTransform::scale (k * 0.9f, k)
                                          .translated (x0 - 0.35f * sp - b.getRight() * k * 0.9f, bottom - b.getBottom() * k));
                addPath (brace);
            }
        }
        if (ln.first > 0)
        {
            Item num;
            num.kind = Item::Kind::text;
            num.text = juce::String (score.measures[ln.first].number);
            num.fontSize = 1.25f * sp;
            num.faint = true;
            num.box = { x0, sys.staffTop[0] - 2.2f * sp, 6.0f * sp, 1.6f * sp };
            out.push_back (num);
        }

        // Measures
        float mx = x0 + ln.header * sp;
        for (size_t mi = ln.first; mi <= ln.last; ++mi)
        {
            auto& m = score.measures[mi];
            auto& s = spacing[mi];
            auto& geo = measures[mi];
            geo.system = sysIndex;
            geo.x = mx;
            const float timeSig = mi == ln.first ? 0.0f : s.timeSig;
            if (timeSig > 0.0f)
                for (int staff = 0; staff < numStaves; ++staff)
                {
                    const float tx = mx + 0.6f * sp;
                    addGlyph ((juce_wchar) (G::timeSig0 + juce::jlimit (0, 9, m.beats)), tx, lineY (sysIndex, staff, 6));
                    addGlyph ((juce_wchar) (G::timeSig0 + 4), tx, lineY (sysIndex, staff, 2));
                }
            float x = mx + (s.lead - (mi == ln.first ? s.timeSig : 0.0f)) * sp;
            for (size_t i = 0; i < s.beats.size(); ++i)
            {
                geo.slots.push_back ({ s.beats[i], x });
                x += s.gaps[i] * stretch * sp;
            }
            geo.width = x - mx;
            mx = x;

            // Bar line
            const float top = sys.staffTop[0], bottom = sys.staffTop[numStaves - 1] + 4.0f * sp;
            if (mi + 1 == score.measures.size())
            {
                addLine (x - 0.75f * sp, top, x - 0.75f * sp, bottom, 0.16f * sp);
                juce::Path thick;
                thick.addRectangle (x - 0.5f * sp, top, 0.5f * sp, bottom - top);
                addPath (thick);
            }
            else
            {
                addLine (x, top, x, bottom, 0.16f * sp);
            }

            // Events
            for (int staff = 0; staff < numStaves; ++staff)
                for (auto& ei : info[mi][(size_t) staff])
                {
                    ei.system = sysIndex;
                    float sx = geo.slots.front().x;
                    for (auto& slot : geo.slots)
                        if (std::abs (slot.beat - ei.event->start) < eps) sx = slot.x;
                    ei.x = sx;
                    staffOrder[staff].push_back (&ei);
                }
        }

        //======================================================================
        // Draw the events of this line
        for (size_t mi = ln.first; mi <= ln.last; ++mi)
        {
            auto& geo = measures[mi];
            auto& m = score.measures[mi];
            for (int staff = 0; staff < numStaves; ++staff)
            {
                auto& evs = info[mi][(size_t) staff];

                for (auto& ei : evs)
                {
                    const auto& e = *ei.event;
                    if (e.isRest())
                    {
                        float rx = ei.x;
                        juce_wchar glyph = G::restQuarter;
                        int line = 4;
                        switch (e.duration.value)
                        {
                            case Value::whole:        glyph = G::restWhole; line = 6; break;
                            case Value::half:         glyph = G::restHalf; break;
                            case Value::quarter:      glyph = G::restQuarter; break;
                            case Value::eighth:       glyph = G::rest8; break;
                            case Value::sixteenth:    glyph = (juce_wchar) (G::rest8 + 1); break;
                            case Value::thirtySecond: glyph = (juce_wchar) (G::rest8 + 2); break;
                        }
                        if (e.duration.value == Value::whole && e.length >= m.beats - eps)
                            rx = geo.x + (geo.width - 1.13f * sp) * 0.5f + 0.4f * sp;   // whole bar: in the middle
                        addGlyph (glyph, rx, lineY (sysIndex, staff, line));
                        for (int d = 0; d < e.duration.dots; ++d)
                            addGlyph (G::dot, rx + (glyphWidth (glyph) + 0.35f + 0.5f * (float) d) * sp, lineY (sysIndex, staff, 5));
                        continue;
                    }

                    // Heads (seconds on the other side of the stem)
                    const float w = ei.headW * sp;
                    bool previousShifted = false;
                    for (size_t i = 0; i < ei.notes.size(); ++i)
                    {
                        auto& n = ei.notes[i];
                        n.x = ei.x;
                        n.y = lineY (sysIndex, staff, n.line);
                        const bool second = i > 0 && n.line - ei.notes[i - 1].line == 1;
                        if (ei.up && second && ! previousShifted) { n.x = ei.x + w - 0.12f * sp; previousShifted = true; }
                        else previousShifted = false;
                    }
                    if (! ei.up)
                    {
                        previousShifted = false;
                        for (int i = (int) ei.notes.size() - 2; i >= 0; --i)
                        {
                            auto& n = ei.notes[(size_t) i];
                            const bool second = ei.notes[(size_t) i + 1].line - n.line == 1;
                            if (second && ! previousShifted) { n.x = ei.x - w + 0.12f * sp; previousShifted = true; }
                            else previousShifted = false;
                        }
                    }

                    float minX = ei.x, maxX = ei.x + w;
                    for (auto& n : ei.notes) { minX = std::min (minX, n.x); maxX = std::max (maxX, n.x + w); }

                    // Ledger lines
                    const int lo = ei.notes.front().line, hi = ei.notes.back().line;
                    for (int l = -2; l >= lo; l -= 2)
                        addLine (minX - 0.4f * sp, lineY (sysIndex, staff, l), maxX + 0.4f * sp, lineY (sysIndex, staff, l), 0.16f * sp);
                    for (int l = 10; l <= hi; l += 2)
                        addLine (minX - 0.4f * sp, lineY (sysIndex, staff, l), maxX + 0.4f * sp, lineY (sysIndex, staff, l), 0.16f * sp);

                    for (auto& n : ei.notes)
                    {
                        const auto glyph = n.cross ? G::headX : ei.head;
                        addGlyph (glyph, n.x, n.y, n.source);
                        heads.push_back ({ n.source, n.pitch, e.start, staff, juce::Rectangle<float> (n.x, n.y - 0.5f * sp, w, sp) });
                        if (n.showAccidental)
                        {
                            const auto acc = accidentalGlyph (n.alter);
                            const float ax = minX - (0.25f + (n.accX + 1.0f) * 1.15f) * sp;
                            addGlyph (acc, ax, n.y, n.source);
                        }
                        for (int d = 0; d < e.duration.dots; ++d)
                        {
                            const float dy = (n.line % 2 == 0) ? -0.5f * sp : 0.0f;
                            addGlyph (G::dot, maxX + (0.35f + 0.55f * (float) d) * sp, n.y + dy, n.source);
                        }
                    }

                    // Stems (beamed ones later)
                    if (e.duration.value == Value::whole)
                        continue;
                    ei.hasStem = true;
                    const float stemW = 0.12f * sp;
                    ei.stemX = ei.up ? ei.x + w - stemW * 0.5f : ei.x + stemW * 0.5f;
                    if (e.beam >= 0)
                        continue;
                    const int flags = flagsOf (e.duration.value);
                    const float extra = flags >= 2 ? (float) (flags - 1) * 0.75f * sp : 0.0f;
                    const float topY = ei.notes.back().y, bottomY = ei.notes.front().y;
                    const float middle = lineY (sysIndex, staff, 4);
                    if (ei.up)
                    {
                        ei.stemTip = topY - 3.5f * sp - extra;
                        if (hi < 0) ei.stemTip = std::min (ei.stemTip, middle);
                        addLine (ei.stemX, bottomY - 0.17f * sp, ei.stemX, ei.stemTip, stemW);
                    }
                    else
                    {
                        ei.stemTip = bottomY + 3.5f * sp + extra;
                        if (lo > 8) ei.stemTip = std::max (ei.stemTip, middle);
                        addLine (ei.stemX, topY + 0.17f * sp, ei.stemX, ei.stemTip, stemW);
                    }
                    if (flags > 0)
                    {
                        const auto flag = (juce_wchar) (G::flag8Up + 2 * (flags - 1) + (ei.up ? 0 : 1));
                        addGlyph (flag, ei.stemX - stemW * 0.5f, ei.stemTip, ei.notes.back().source);
                    }
                }

                // Beams
                std::map<int, std::vector<EventInfo*>> groups;
                for (auto& ei : evs)
                    if (ei.event->beam >= 0 && ! ei.event->isRest())
                        groups[ei.event->beam].push_back (&ei);
                for (auto& [id, group] : groups)
                {
                    juce::ignoreUnused (id);
                    if (group.size() < 2) continue;
                    float lineSum = 0.0f;
                    int count = 0;
                    int maxFlags = 1;
                    for (auto* ei : group)
                    {
                        for (auto& n : ei->notes) { lineSum += (float) n.line; ++count; }
                        maxFlags = std::max (maxFlags, flagsOf (ei->event->duration.value));
                    }
                    const bool up = drums || lineSum / (float) std::max (1, count) < 4.0f;
                    const float stemW = 0.12f * sp;
                    for (auto* ei : group)
                    {
                        ei->up = up;
                        const float w = ei->headW * sp;
                        ei->stemX = up ? ei->x + w - stemW * 0.5f : ei->x + stemW * 0.5f;
                    }
                    auto tipOf = [&] (const EventInfo* ei)
                    {
                        return up ? ei->notes.back().y - 3.5f * sp : ei->notes.front().y + 3.5f * sp;
                    };
                    const float xa = group.front()->stemX, xb = group.back()->stemX;
                    float ya = tipOf (group.front());
                    const float yb0 = tipOf (group.back());
                    const float dy = juce::jlimit (-1.0f * sp, 1.0f * sp, yb0 - ya);
                    const float slope = xb > xa ? dy / (xb - xa) : 0.0f;
                    const float need = (2.6f + 0.75f * (float) (maxFlags - 1)) * sp;
                    float shift = 0.0f;
                    for (auto* ei : group)
                    {
                        const float by = ya + slope * (ei->stemX - xa);
                        if (up) shift = std::max (shift, by - (ei->notes.back().y - need));
                        else    shift = std::min (shift, by - (ei->notes.front().y + need));
                    }
                    ya -= shift;
                    auto beamY = [&] (float bx) { return ya + slope * (bx - xa); };
                    for (auto* ei : group)
                    {
                        ei->stemTip = beamY (ei->stemX);
                        const float from = up ? ei->notes.front().y - 0.17f * sp : ei->notes.back().y + 0.17f * sp;
                        addLine (ei->stemX, from, ei->stemX, ei->stemTip, stemW);
                    }
                    const float thick = 0.5f * sp;
                    auto beamSegment = [&] (float bx0, float bx1, int level)
                    {
                        const float off = (float) level * 0.75f * sp * (up ? 1.0f : -1.0f);
                        juce::Path p;
                        const float y0 = beamY (bx0) + off, y1 = beamY (bx1) + off;
                        const float t = up ? thick : -thick;
                        p.startNewSubPath (bx0, y0);
                        p.lineTo (bx1, y1);
                        p.lineTo (bx1, y1 + t);
                        p.lineTo (bx0, y0 + t);
                        p.closeSubPath();
                        addPath (p);
                    };
                    beamSegment (xa - stemW * 0.5f, xb + stemW * 0.5f, 0);
                    for (int level = 1; level < maxFlags; ++level)
                    {
                        for (size_t i = 0; i < group.size(); ++i)
                        {
                            const bool has = flagsOf (group[i]->event->duration.value) > level;
                            if (! has) continue;
                            const bool nextHas = i + 1 < group.size() && flagsOf (group[i + 1]->event->duration.value) > level;
                            const bool prevHas = i > 0 && flagsOf (group[i - 1]->event->duration.value) > level;
                            if (nextHas)
                                beamSegment (group[i]->stemX - stemW * 0.5f, group[i + 1]->stemX + stemW * 0.5f, level);
                            else if (! prevHas)
                            {
                                const float stub = 1.1f * sp;
                                if (i == 0) beamSegment (group[i]->stemX - stemW * 0.5f, group[i]->stemX + stub, level);
                                else        beamSegment (group[i]->stemX - stub, group[i]->stemX + stemW * 0.5f, level);
                            }
                        }
                    }
                }
            }
        }

        y = sys.bottom + 1.2f * sp;
    }

    //==========================================================================
    // Ties (they can cross to the next line)
    for (int staff = 0; staff < numStaves; ++staff)
    {
        auto& order = staffOrder[staff];
        for (size_t i = 0; i + 1 < order.size(); ++i)
        {
            auto* a = order[i];
            if (! a->event->tieToNext) continue;
            auto* b = order[i + 1];
            for (size_t k = 0; k < a->notes.size(); ++k)
            {
                auto& na = a->notes[k];
                auto it = std::find_if (b->notes.begin(), b->notes.end(), [&] (const NoteInfo& n) { return n.pitch == na.pitch; });
                if (it == b->notes.end()) continue;
                const bool above = a->notes.size() == 1 ? ! a->up : k >= a->notes.size() / 2;
                const float dir = above ? -1.0f : 1.0f;
                auto tie = [&] (int system, float x0, float x1, float ty)
                {
                    if (x1 - x0 < 0.5f * sp) return;
                    const float h = std::min (1.1f * sp, 0.12f * (x1 - x0) + 0.35f * sp);
                    const float yy = ty + dir * 0.55f * sp;
                    const float xm = (x0 + x1) * 0.5f;
                    juce::Path p;
                    p.startNewSubPath (x0, yy);
                    p.quadraticTo (xm, yy + dir * 2.0f * h, x1, yy);
                    p.quadraticTo (xm, yy + dir * (2.0f * h - 0.44f * sp), x0, yy);
                    p.closeSubPath();
                    Item item;
                    item.kind = Item::Kind::path;
                    item.path = p;
                    item.box = p.getBounds().expanded (1.0f);
                    items[(size_t) system].push_back (item);
                };
                const float startX = na.x + a->headW * sp + 0.1f * sp;
                if (a->system == b->system)
                    tie (a->system, startX, it->x - 0.1f * sp, na.y);
                else
                {
                    tie (a->system, startX, systems[(size_t) a->system].right - 0.3f * sp, na.y);
                    const float into = measures[(size_t) b->measure].x;
                    tie (b->system, into - 0.8f * sp, it->x - 0.1f * sp, it->y);
                }
            }
        }
    }

    height = (systems.empty() ? y : systems.back().bottom) + 2.0f * sp;
}

//==============================================================================
void ScoreLayout::drawItem (juce::Graphics& g, const Item& it, const std::function<bool (int)>& isSelected, const Colours& colours, float dy) const
{
    auto colour = it.faint ? colours.faint : colours.ink;
    if (it.source >= 0 && isSelected && isSelected (it.source))
        colour = colours.selected;
    g.setColour (colour);
    switch (it.kind)
    {
        case Item::Kind::glyph:
            g.fillPath (Glyphs::get().path (it.glyph), juce::AffineTransform::scale (sp * it.scale).translated (it.at.x, it.at.y + dy));
            break;
        case Item::Kind::line:
            // Never thinner than a pixel, or thin stems and staff lines turn grey
            g.drawLine (it.line.getStartX(), it.line.getStartY() + dy, it.line.getEndX(), it.line.getEndY() + dy, std::max (1.0f, it.thickness));
            break;
        case Item::Kind::path:
            g.fillPath (it.path, juce::AffineTransform::translation (0.0f, dy));
            break;
        case Item::Kind::text:
            g.setFont (juce::FontOptions (it.fontSize, it.bold ? juce::Font::bold : juce::Font::plain));
            g.drawText (it.text, it.box.translated (0.0f, dy), it.just, false);
            break;
    }
}

void ScoreLayout::paint (juce::Graphics& g, juce::Rectangle<float> visible, const std::function<bool (int)>& isSelected, const Colours& colours) const
{
    const bool all = visible.isEmpty();
    for (auto& it : titleItems)
        if (all || it.box.intersects (visible))
            drawItem (g, it, isSelected, colours, 0.0f);
    for (size_t s = 0; s < systems.size(); ++s)
    {
        if (! all && (systems[s].bottom < visible.getY() - sp * 4.0f || systems[s].top > visible.getBottom() + sp * 4.0f))
            continue;
        for (auto& it : items[s])
            if (all || it.box.intersects (visible))
                drawItem (g, it, isSelected, colours, 0.0f);
    }
}

void ScoreLayout::paintSystems (juce::Graphics& g, int first, int last, float yOffset, const Colours& colours) const
{
    if (first < 0 || first >= (int) systems.size()) return;
    const float dy = yOffset - systems[(size_t) first].top;
    for (int s = first; s <= std::min (last, (int) systems.size() - 1); ++s)
        for (auto& it : items[(size_t) s])
            drawItem (g, it, {}, colours, dy);
}

//==============================================================================
std::optional<ScoreLayout::NoteHit> ScoreLayout::noteAt (juce::Point<float> p) const
{
    std::optional<NoteHit> best;
    float bestDistance = 1.0e9f;
    for (auto& h : heads)
    {
        if (! h.bounds.expanded (0.35f * sp).contains (p)) continue;
        const float d = h.bounds.getCentre().getDistanceFrom (p);
        if (d < bestDistance) { bestDistance = d; best = h; }
    }
    return best;
}

std::optional<ScoreLayout::Place> ScoreLayout::placeAt (juce::Point<float> p) const
{
    for (size_t s = 0; s < systems.size(); ++s)
    {
        auto& sys = systems[s];
        if (p.y < sys.top || p.y > sys.bottom || p.x < sys.left || p.x > sys.right) continue;

        Place place;
        place.system = (int) s;
        place.staff = 0;
        if (score.numStaves() == 2)
        {
            const float split = (sys.staffTop[0] + 4.0f * sp + sys.staffTop[1]) * 0.5f;
            place.staff = p.y > split ? 1 : 0;
        }
        const float bottom = sys.staffTop[place.staff] + 4.0f * sp;
        const int line = juce::roundToInt ((bottom - p.y) / (sp * 0.5f));
        place.y = bottom - (float) line * sp * 0.5f;
        place.diatonic = bottomDiatonic (place.staff) + line;

        if (score.clef == Clef::percussion)
        {
            // The nearest drum on the staff
            static const int drums[] = { 36, 38, 42, 49, 51, 48, 45, 41, 44 };
            int bestPitch = 38, bestDist = 1000;
            for (int d : drums)
            {
                const int dist = std::abs (drumPlace (d).diatonic - place.diatonic);
                if (dist < bestDist) { bestDist = dist; bestPitch = d; }
            }
            place.pitch = bestPitch;
        }
        else
        {
            place.pitch = juce::jlimit (0, 127, pitchOfDiatonic (place.diatonic, score.key));
        }

        // Beat: between the notes around x, on the grid
        for (int mi = sys.firstMeasure; mi <= sys.lastMeasure; ++mi)
        {
            auto& geo = measures[(size_t) mi];
            if (p.x < geo.x || p.x > geo.x + geo.width) continue;
            auto& m = score.measures[(size_t) mi];
            double beat = m.start;
            const auto& slots = geo.slots;
            if (! slots.empty() && p.x < slots.front().x)
                beat = m.start;
            for (size_t i = 0; i < slots.size(); ++i)
            {
                const double b0 = slots[i].beat;
                const double b1 = i + 1 < slots.size() ? slots[i + 1].beat : m.start + m.beats;
                const float x0 = slots[i].x - 0.6f * sp;
                const float x1 = i + 1 < slots.size() ? slots[i + 1].x - 0.6f * sp : geo.x + geo.width;
                if (p.x >= x0 && p.x < x1)
                    beat = b0 + (b1 - b0) * (double) ((p.x - x0) / std::max (1.0f, x1 - x0));
            }
            const double g = score.grid;
            beat = m.start + std::floor ((beat - m.start) / g + 1.0e-6) * g;
            place.beat = juce::jlimit (m.start, m.start + m.beats - g, beat);
            return place;
        }
    }
    return {};
}

std::optional<ScoreLayout::BeatPoint> ScoreLayout::pointForBeat (double beat) const
{
    for (size_t mi = 0; mi < score.measures.size(); ++mi)
    {
        auto& m = score.measures[mi];
        if (beat < m.start - eps || beat >= m.start + m.beats - eps) continue;
        auto& geo = measures[mi];
        const auto& slots = geo.slots;
        float x = geo.x;
        double b0 = m.start;
        float x0 = slots.empty() ? geo.x : slots.front().x;
        double nextBeat = m.start + m.beats;
        float x1 = geo.x + geo.width;
        for (size_t i = 0; i < slots.size(); ++i)
            if (slots[i].beat <= beat + eps)
            {
                b0 = slots[i].beat;
                x0 = slots[i].x;
                nextBeat = i + 1 < slots.size() ? slots[i + 1].beat : m.start + m.beats;
                x1 = i + 1 < slots.size() ? slots[i + 1].x : geo.x + geo.width;
            }
        x = x0 + (float) ((beat - b0) / std::max (1.0e-6, nextBeat - b0)) * (x1 - x0);
        return BeatPoint { geo.system, x };
    }
    return {};
}

std::vector<juce::Range<int>> ScoreLayout::paginate (float pageHeight, float bottomMargin) const
{
    std::vector<juce::Range<int>> pages;
    if (systems.empty()) return pages;
    int first = 0;
    float pageTop = 0.0f;   // the first page keeps the title (and the top margin)
    float topMargin = options.top;
    for (int s = 0; s < (int) systems.size(); ++s)
    {
        const float bottom = systems[(size_t) s].bottom - pageTop;
        if (s > first && bottom > pageHeight - bottomMargin)
        {
            pages.push_back ({ first, s });
            first = s;
            pageTop = systems[(size_t) s].top - topMargin;
        }
    }
    pages.push_back ({ first, (int) systems.size() });
    return pages;
}

//==============================================================================
std::vector<juce::Image> renderPages (const Score& score, int pageWidth, int pageHeight)
{
    LayoutOptions o;
    o.width = (float) pageWidth;
    o.space = (float) pageWidth / 118.0f;
    o.margin = (float) pageWidth * 0.08f;
    o.top = (float) pageHeight * 0.05f;
    ScoreLayout layout (score, o);
    const float bottomMargin = (float) pageHeight * 0.07f;

    std::vector<juce::Image> pages;
    auto ranges = layout.paginate ((float) pageHeight, bottomMargin);
    ScoreLayout::Colours colours;
    colours.paper = juce::Colours::white;
    colours.ink = juce::Colours::black;
    for (size_t p = 0; p < ranges.size(); ++p)
    {
        juce::Image img (juce::Image::RGB, pageWidth, pageHeight, true);
        juce::Graphics g (img);
        g.fillAll (juce::Colours::white);
        if (p == 0)
        {
            // Title and the first lines where the layout put them
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (0, 0, pageWidth, juce::roundToInt (layout.getSystems()[(size_t) ranges[p].getEnd() - 1].bottom + 1.0f));
            layout.paint (g, juce::Rectangle<float> (0.0f, 0.0f, (float) pageWidth, layout.getSystems()[(size_t) ranges[p].getEnd() - 1].bottom + 1.0f), {}, colours);
        }
        else
        {
            layout.paintSystems (g, ranges[p].getStart(), ranges[p].getEnd() - 1, o.top, colours);
        }
        if (ranges.size() > 1)
        {
            g.setColour (juce::Colours::black);
            g.setFont (juce::FontOptions (o.space * 1.4f));
            g.drawText (juce::String ((int) p + 1) + " / " + juce::String ((int) ranges.size()),
                        juce::Rectangle<float> (0.0f, (float) pageHeight - bottomMargin * 0.6f, (float) pageWidth, o.space * 2.0f),
                        juce::Justification::centred, false);
        }
        pages.push_back (img);
    }
    return pages;
}

bool writePdf (const std::vector<juce::Image>& pages, const juce::File& file, float pageW, float pageH)
{
    if (pages.empty()) return false;
    juce::MemoryOutputStream out;
    std::vector<juce::int64> offsets;   // object n at offsets[n - 1]

    auto beginObject = [&] { offsets.push_back (out.getPosition()); out << (int) offsets.size() << " 0 obj\n"; };
    auto endObject = [&] { out << "endobj\n"; };

    out << "%PDF-1.4\n%\xe2\xe3\xcf\xd3\n";
    const int n = (int) pages.size();
    // 1: catalog, 2: pages, then per page: page, content, image
    beginObject();
    out << "<< /Type /Catalog /Pages 2 0 R >>\n";
    endObject();
    beginObject();
    out << "<< /Type /Pages /Count " << n << " /Kids [";
    for (int i = 0; i < n; ++i) out << (3 + i * 3) << " 0 R ";
    out << "] >>\n";
    endObject();

    for (int i = 0; i < n; ++i)
    {
        const auto& img = pages[(size_t) i];
        const int pageObj = 3 + i * 3, contentObj = pageObj + 1, imageObj = pageObj + 2;
        const juce::String size = juce::String (pageW, 2) + " " + juce::String (pageH, 2);

        beginObject();
        out << "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 " << size << "] /Resources << /XObject << /Im0 "
            << imageObj << " 0 R >> >> /Contents " << contentObj << " 0 R >>\n";
        endObject();

        const juce::String content = "q " + juce::String (pageW, 2) + " 0 0 " + juce::String (pageH, 2) + " 0 0 cm /Im0 Do Q\n";
        beginObject();
        out << "<< /Length " << (int) content.getNumBytesAsUTF8() << " >>\nstream\n" << content << "endstream\n";
        endObject();

        // Grey pixels, deflated
        juce::MemoryOutputStream compressed;
        {
            juce::GZIPCompressorOutputStream z (compressed, 9);
            const juce::Image::BitmapData bd (img, juce::Image::BitmapData::readOnly);
            juce::HeapBlock<juce::uint8> row ((size_t) img.getWidth());
            for (int y = 0; y < img.getHeight(); ++y)
            {
                for (int x = 0; x < img.getWidth(); ++x)
                {
                    const auto c = bd.getPixelColour (x, y);
                    row[x] = (juce::uint8) juce::jlimit (0, 255, juce::roundToInt (0.299f * c.getRed() + 0.587f * c.getGreen() + 0.114f * c.getBlue()));
                }
                z.write (row.get(), (size_t) img.getWidth());
            }
            z.flush();
        }
        beginObject();
        out << "<< /Type /XObject /Subtype /Image /Width " << img.getWidth() << " /Height " << img.getHeight()
            << " /ColorSpace /DeviceGray /BitsPerComponent 8 /Filter /FlateDecode /Length " << (int) compressed.getDataSize() << " >>\nstream\n";
        out.write (compressed.getData(), compressed.getDataSize());
        out << "\nendstream\n";
        endObject();
    }

    const auto xref = out.getPosition();
    out << "xref\n0 " << (int) offsets.size() + 1 << "\n0000000000 65535 f \n";
    for (auto o : offsets)
        out << juce::String (o).paddedLeft ('0', 10) << " 00000 n \n";
    out << "trailer\n<< /Size " << (int) offsets.size() + 1 << " /Root 1 0 R >>\nstartxref\n" << (juce::int64) xref << "\n%%EOF\n";

    file.deleteFile();
    return file.replaceWithData (out.getData(), out.getDataSize());
}
}
