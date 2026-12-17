#include "model/Grooves.h"
#include "model/Language.h"

namespace imp::Grooves
{
namespace
{
    const juce::Identifier poolId ("IMPGROOVES"), grooveId ("GROOVE"), clipGrooveId ("impGroove"), amountId ("impGrooveAmount");

    juce::String floatsToString (const std::vector<float>& v)
    {
        juce::StringArray s;
        for (auto f : v) s.add (juce::String (f, 4));
        return s.joinIntoString (" ");
    }

    std::vector<float> stringToFloats (const juce::String& s)
    {
        std::vector<float> v;
        for (auto& t : juce::StringArray::fromTokens (s, " ", {}))
            v.push_back (t.getFloatValue());
        return v;
    }

    Groove make (const char* id, const juce::String& name, int stepsPerBeat, std::vector<float> timing, std::vector<float> accent)
    {
        return { id, name, stepsPerBeat, std::move (timing), std::move (accent) };
    }

    void registerGroove (te::Engine& engine, const Groove& g)
    {
        auto& gtm = engine.getGrooveTemplateManager();
        gtm.useParameterizedGrooves (true);

        te::GrooveTemplate gt;
        gt.setName (templateName (g.id));
        gt.setParameterized (true);
        gt.setNotesPerBeat (g.stepsPerBeat);
        const int n = std::max (1, (int) g.timing.size());
        gt.setNumberOfNotes (n);
        for (int i = 0; i < n; ++i)
            // Tracktion moves a note by half its lateness (in steps); ours is in steps
            gt.setLatenessProportion (i, juce::jlimit (-1.0f, 1.0f, 2.0f * g.timingAt (i)), 1.0f);

        const auto name = templateName (g.id);
        const int index = gtm.getTemplateNames().indexOf (name);
        if (index >= 0)
        {
            if (auto existing = gtm.getTemplate (index); existing != nullptr && *existing == gt)
                return;
            gtm.updateTemplate (index, gt);
        }
        else
        {
            gtm.updateTemplate (gtm.getNumTemplates(), gt);
        }
    }

    juce::ValueTree toTree (const Groove& g)
    {
        juce::ValueTree v (grooveId);
        v.setProperty ("id", g.id, nullptr);
        v.setProperty ("name", g.name, nullptr);
        v.setProperty ("stepsPerBeat", g.stepsPerBeat, nullptr);
        v.setProperty ("timing", floatsToString (g.timing), nullptr);
        v.setProperty ("accent", floatsToString (g.accent), nullptr);
        return v;
    }

    Groove fromTree (const juce::ValueTree& v)
    {
        return { v["id"].toString(), v["name"].toString(), juce::jlimit (1, 8, (int) v.getProperty ("stepsPerBeat", 4)),
                 stringToFloats (v["timing"].toString()), stringToFloats (v["accent"].toString()) };
    }

    template <typename Fn>
    void forEachClip (te::Edit& edit, Fn&& fn)
    {
        for (auto t : te::getAudioTracks (edit))
        {
            for (auto c : t->getClips())
                fn (*c);
            for (auto slot : t->getClipSlotList().getClipSlots())
                if (auto c = slot->getClip())
                    fn (*c);
        }
    }
}

juce::String templateName (const juce::String& id)  { return "imp:" + id; }

Groove swing (int percent, int stepsPerBeat)
{
    percent = juce::jlimit (50, 75, percent);
    const float late = (float) (percent / 100.0 * 2.0 - 1.0);   // the off step, in steps
    const juce::String unit = stepsPerBeat == 2 ? "8" : "16";
    return { "sw" + unit + "-" + juce::String (percent), "Swing " + juce::String (percent) + "% (1/" + unit + ")",
             stepsPerBeat, { 0.0f, late }, { 1.0f, 0.85f } };
}

const std::vector<Groove>& getBuiltIn()
{
    static const std::vector<Groove> grooves = []
    {
        std::vector<Groove> g;
        for (int pct : { 54, 58, 62, 66, 71 }) g.push_back (swing (pct, 4));
        for (int pct : { 58, 66 })              g.push_back (swing (pct, 2));

        // Sixteenths unless said otherwise; timing in steps (+ = late), accents per step
        g.push_back (make ("boombap", "Boom bap (atrasado)"_t, 4,
                           { 0.0f, 0.14f, 0.06f, 0.18f, 0.04f, 0.16f, 0.08f, 0.2f },
                           { 1.0f, 0.62f, 0.85f, 0.6f, 0.95f, 0.6f, 0.82f, 0.62f }));
        g.push_back (make ("lofi", "Lo-fi (bêbado)"_t, 4,
                           { 0.0f, 0.22f, 0.1f, 0.28f, 0.06f, 0.24f, 0.14f, 0.3f, 0.02f, 0.2f, 0.12f, 0.26f, 0.08f, 0.25f, 0.1f, 0.32f },
                           { 1.0f, 0.55f, 0.8f, 0.6f, 0.9f, 0.55f, 0.75f, 0.6f, 0.95f, 0.5f, 0.8f, 0.6f, 0.9f, 0.55f, 0.75f, 0.65f }));
        g.push_back (make ("funk", juce::String::fromUTF8 ("Funk carioca (tamborzão)"), 4,
                           { 0.0f, 0.02f, -0.03f, 0.06f, 0.0f, 0.04f, -0.02f, 0.05f },
                           { 1.0f, 0.6f, 0.7f, 0.95f, 0.65f, 0.7f, 0.95f, 0.6f }));
        g.push_back (make ("house", "House (shuffle)", 4,
                           { 0.0f, 0.1f, 0.0f, 0.12f },
                           { 1.0f, 0.65f, 0.9f, 0.7f }));
        g.push_back (make ("dembow", "Reggaeton (dembow)", 4,
                           { 0.0f, 0.0f, 0.0f, 0.05f, 0.0f, 0.0f, 0.04f, 0.0f },
                           { 1.0f, 0.55f, 0.6f, 0.95f, 0.7f, 0.55f, 0.95f, 0.6f }));
        g.push_back (make ("trap", "Trap (chimbal empurrado)"_t, 4,
                           { 0.0f, -0.04f, 0.02f, -0.05f },
                           { 1.0f, 0.7f, 0.85f, 0.72f }));
        return g;
    }();
    return grooves;
}

std::vector<Groove> getAll (const te::Edit& edit)
{
    auto all = getBuiltIn();
    for (auto v : edit.state.getChildWithName (poolId))
        all.push_back (fromTree (v));
    return all;
}

std::optional<Groove> find (const te::Edit& edit, const juce::String& id)
{
    for (auto& g : getAll (edit))
        if (g.id == id)
            return g;
    return std::nullopt;
}

Groove extract (const te::MidiClip& clip, const juce::String& name)
{
    constexpr int steps = 16;
    constexpr double step = 0.25;
    std::array<double, steps> lateSum {}, velSum {};
    std::array<int, steps> count {};
    double velTotal = 0.0;
    int notes = 0;

    for (auto n : clip.getSequence().getNotes())
    {
        const double b = n->getStartBeat().inBeats();
        const double g = std::round (b / step);
        const int i = ((int) g % steps + steps) % steps;
        lateSum[(size_t) i] += (b - g * step) / step;
        velSum[(size_t) i] += n->getVelocity();
        ++count[(size_t) i];
        velTotal += n->getVelocity();
        ++notes;
    }

    Groove g;
    g.id = "c" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt()).substring (0, 6);
    g.name = name;
    g.stepsPerBeat = 4;
    const double meanVel = notes > 0 ? velTotal / notes : 100.0;

    // Steps without notes borrow from the same place in other beats
    for (int i = 0; i < steps; ++i)
    {
        double late = 0.0, vel = meanVel;
        if (count[(size_t) i] > 0)
        {
            late = lateSum[(size_t) i] / count[(size_t) i];
            vel = velSum[(size_t) i] / count[(size_t) i];
        }
        else
        {
            double ls = 0.0, vs = 0.0;
            int c = 0;
            for (int j = i % 4; j < steps; j += 4)
                if (count[(size_t) j] > 0) { ls += lateSum[(size_t) j]; vs += velSum[(size_t) j]; c += count[(size_t) j]; }
            if (c > 0) { late = ls / c; vel = vs / c; }
        }
        g.timing.push_back ((float) juce::jlimit (-0.5, 0.5, late));
        g.accent.push_back ((float) juce::jlimit (0.3, 1.5, vel / std::max (1.0, meanVel)));
    }
    return g;
}

juce::String addToSong (te::Edit& edit, Groove g)
{
    auto pool = edit.state.getOrCreateChildWithName (poolId, nullptr);
    if (g.id.isEmpty())
        g.id = "c" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt()).substring (0, 6);
    pool.appendChild (toTree (g), &edit.getUndoManager());
    registerGroove (edit.engine, g);
    return g.id;
}

juce::String getClipGroove (te::Clip& c)
{
    return c.state[clipGrooveId].toString();
}

void setClipGroove (te::Clip& c, const juce::String& id)
{
    auto um = &c.edit.getUndoManager();
    const auto g = id.isNotEmpty() ? find (c.edit, id) : std::nullopt;
    if (g) registerGroove (c.edit.engine, *g);
    const auto name = g ? templateName (g->id) : juce::String();
    const float amount = getAmount (c.edit);

    if (g) c.state.setProperty (clipGrooveId, g->id, um);
    else   c.state.removeProperty (clipGrooveId, um);

    if (auto m = dynamic_cast<te::MidiClip*> (&c))
    {
        m->setGrooveTemplate (name);
        m->setGrooveStrength (amount);
    }
    else if (auto s = dynamic_cast<te::StepClip*> (&c))
    {
        for (auto ch : s->getChannels())
        {
            ch->grooveTemplate = name;
            ch->grooveStrength = amount;
        }
    }
}

float getAmount (const te::Edit& edit)
{
    return juce::jlimit (0.0f, 1.0f, (float) edit.state.getProperty (amountId, 1.0f));
}

void setAmount (te::Edit& edit, float amount)
{
    amount = juce::jlimit (0.0f, 1.0f, amount);
    edit.state.setProperty (amountId, amount, &edit.getUndoManager());
    forEachClip (edit, [amount] (te::Clip& c)
    {
        if (getClipGroove (c).isEmpty()) return;
        if (auto m = dynamic_cast<te::MidiClip*> (&c))
            m->setGrooveStrength (amount);
        else if (auto s = dynamic_cast<te::StepClip*> (&c))
            for (auto ch : s->getChannels())
                ch->grooveStrength = amount;
    });
}

std::map<juce::String, int> countUses (te::Edit& edit)
{
    std::map<juce::String, int> uses;
    forEachClip (edit, [&] (te::Clip& c)
    {
        if (auto id = getClipGroove (c); id.isNotEmpty())
            ++uses[id];
    });
    return uses;
}

void registerAll (te::Edit& edit)
{
    edit.engine.getGrooveTemplateManager().useParameterizedGrooves (true);
    for (auto& [id, count] : countUses (edit))
        if (auto g = find (edit, id))
            registerGroove (edit.engine, *g);

    // Step clips' new rows (added after the groove) follow the clip's groove; clips from the
    // Imp LITE only name their groove (impGroove): they get Tracktion's template here
    const float amount = getAmount (edit);
    forEachClip (edit, [amount] (te::Clip& c)
    {
        const auto id = getClipGroove (c);
        if (id.isEmpty())
            return;
        if (auto s = dynamic_cast<te::StepClip*> (&c))
        {
            for (auto ch : s->getChannels())
                if (ch->grooveTemplate.get() != templateName (id) || std::abs (ch->grooveStrength.get() - amount) > 1.0e-4f)
                {
                    setClipGroove (c, id);
                    break;
                }
        }
        else if (auto m = dynamic_cast<te::MidiClip*> (&c))
        {
            if (m->getGrooveTemplate() != templateName (id) || std::abs (m->getGrooveStrength() - amount) > 1.0e-4f)
                setClipGroove (c, id);
        }
    });
}

double apply (const Groove& g, double beat, float amount)
{
    const double stepLen = 1.0 / g.stepsPerBeat;
    const double pos = beat / stepLen;
    const double index = std::floor (pos + 1.0e-9);
    const double frac = pos - index;
    const int i = (int) index;
    const double late = g.timingAt (i) * amount;
    const double nextLate = g.timingAt (i + 1) * amount;
    // Inside a step, stretch between this step's and the next step's shift (as Tracktion does)
    return (index + late + frac * (1.0 + nextLate - late)) * stepLen;
}

void commit (te::MidiClip& clip, juce::UndoManager* um)
{
    const auto g = find (clip.edit, getClipGroove (clip));
    if (! g) return;
    const float amount = getAmount (clip.edit);
    const double stepLen = 1.0 / g->stepsPerBeat;

    juce::Array<te::MidiNote*> notes;
    for (auto n : clip.getSequence().getNotes()) notes.add (n);
    for (auto n : notes)
    {
        const double s = n->getStartBeat().inBeats(), e = n->getEndBeat().inBeats();
        const double ns = apply (*g, s, amount), ne = std::max (ns + 1.0 / 64.0, apply (*g, e, amount));
        const int step = (int) std::round (s / stepLen);
        const double accent = 1.0 + (g->accentAt (step) - 1.0) * amount;
        n->setStartAndLength (te::BeatPosition::fromBeats (std::max (0.0, ns)), te::BeatDuration::fromBeats (ne - ns), um);
        n->setVelocity (juce::jlimit (1, 127, juce::roundToInt (n->getVelocity() * accent)), um);
    }
    setClipGroove (clip, {});
}

void commit (te::StepClip& clip, juce::UndoManager*)
{
    // Steps can't move in time: the accents go into the step velocities
    const auto g = find (clip.edit, getClipGroove (clip));
    if (! g) return;
    const float amount = getAmount (clip.edit);
    auto pattern = clip.getPattern (0);
    const double stepBeats = pattern.getNoteLength().inBeats();
    for (int c = 0; c < clip.getChannels().size(); ++c)
        for (int s = 0; s < pattern.getNumNotes(); ++s)
            if (pattern.getNote (c, s))
            {
                const int gs = (int) std::round (s * stepBeats * g->stepsPerBeat);
                const double accent = 1.0 + (g->accentAt (gs) - 1.0) * amount;
                pattern.setVelocity (c, s, juce::jlimit (1, 127, juce::roundToInt (pattern.getVelocity (c, s) * accent)));
            }
}
}
