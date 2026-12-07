#include "model/Surround.h"
#include "model/Project.h"

namespace imp
{
namespace Surround
{
using CT = juce::AudioChannelSet::ChannelType;
static constexpr float halfPi = juce::MathConstants<float>::halfPi;

static const juce::Identifier formatID ("impSurround"), monitorID ("impSurroundMonitor"), bypassID ("impSurroundBypass");

const std::vector<Speaker>& getSpeakers (Format f)
{
    static const std::vector<Speaker> stereo {
        { "L", "Esquerda", CT::left,   -1.0f, 1.0f, 0.0f,  30.0f, 0.0f, false },
        { "R", "Direita",  CT::right,   1.0f, 1.0f, 0.0f, -30.0f, 0.0f, false },
    };
    // WAV order: L R C LFE, then the surrounds (mask 0x60F)
    static const std::vector<Speaker> s5_1 {
        { "L",   "Esquerda",          CT::left,              -1.0f,  1.0f, 0.0f,   30.0f, 0.0f, false },
        { "R",   "Direita",           CT::right,              1.0f,  1.0f, 0.0f,  -30.0f, 0.0f, false },
        { "C",   "Centro",            CT::centre,             0.0f,  1.0f, 0.0f,    0.0f, 0.0f, false },
        { "LFE", "Subwoofer (LFE)",   CT::LFE,                0.0f,  1.0f, 0.0f,    0.0f, 0.0f, true },
        { "Ls",  "Surround esquerdo", CT::leftSurroundSide,  -1.0f, -1.0f, 0.0f,  110.0f, 0.0f, false },
        { "Rs",  "Surround direito",  CT::rightSurroundSide,  1.0f, -1.0f, 0.0f, -110.0f, 0.0f, false },
    };
    // L R C LFE, rears (WAV "back"), sides (mask 0x63F)
    static const std::vector<Speaker> s7_1 {
        { "L",   "Esquerda",          CT::left,              -1.0f,  1.0f, 0.0f,   30.0f, 0.0f, false },
        { "R",   "Direita",           CT::right,              1.0f,  1.0f, 0.0f,  -30.0f, 0.0f, false },
        { "C",   "Centro",            CT::centre,             0.0f,  1.0f, 0.0f,    0.0f, 0.0f, false },
        { "LFE", "Subwoofer (LFE)",   CT::LFE,                0.0f,  1.0f, 0.0f,    0.0f, 0.0f, true },
        { "Lrs", "Traseira esquerda", CT::leftSurround,      -1.0f, -1.0f, 0.0f,  135.0f, 0.0f, false },
        { "Rrs", "Traseira direita",  CT::rightSurround,      1.0f, -1.0f, 0.0f, -135.0f, 0.0f, false },
        { "Lss", "Lateral esquerda",  CT::leftSurroundSide,  -1.0f,  0.0f, 0.0f,   90.0f, 0.0f, false },
        { "Rss", "Lateral direita",   CT::rightSurroundSide,  1.0f,  0.0f, 0.0f,  -90.0f, 0.0f, false },
    };
    // 7.1 plus four on the ceiling (mask 0x2D63F), the room Dolby Atmos music is mixed in
    static const std::vector<Speaker> s7_1_4 = []
    {
        auto v = s7_1;
        v.push_back ({ "Ltf", "Teto frente esquerda", CT::topFrontLeft,  -1.0f,  1.0f, 1.0f,   45.0f, 45.0f, false });
        v.push_back ({ "Rtf", "Teto frente direita",  CT::topFrontRight,  1.0f,  1.0f, 1.0f,  -45.0f, 45.0f, false });
        v.push_back ({ "Ltr", "Teto trás esquerda",   CT::topRearLeft,   -1.0f, -1.0f, 1.0f,  135.0f, 45.0f, false });
        v.push_back ({ "Rtr", "Teto trás direita",    CT::topRearRight,   1.0f, -1.0f, 1.0f, -135.0f, 45.0f, false });
        return v;
    }();

    switch (f)
    {
        case Format::s5_1:      return s5_1;
        case Format::s7_1:      return s7_1;
        case Format::s7_1_4:    return s7_1_4;
        case Format::stereo:
        case Format::numFormats: break;
    }
    return stereo;
}

juce::StringArray getFormatNames()
{
    return { juce::String::fromUTF8 ("Estéreo"), "Surround 5.1", "Surround 7.1", "Imersivo 7.1.4 (Atmos)" };
}

juce::String getShortName (Format f)
{
    switch (f)
    {
        case Format::s5_1:      return "5.1";
        case Format::s7_1:      return "7.1";
        case Format::s7_1_4:    return "7.1.4";
        case Format::stereo:
        case Format::numFormats: break;
    }
    return juce::String::fromUTF8 ("estéreo");
}

int getNumChannels (Format f)        { return (int) getSpeakers (f).size(); }
bool hasHeight (Format f)            { return f == Format::s7_1_4; }

Format formatForChannels (int n)
{
    switch (n)
    {
        case 6:  return Format::s5_1;
        case 8:  return Format::s7_1;
        case 12: return Format::s7_1_4;
        default: break;
    }
    return Format::stereo;
}

juce::AudioChannelSet getChannelSet (Format f)
{
    juce::AudioChannelSet set;
    for (auto& s : getSpeakers (f))
        set.addChannel (s.type);
    return set;
}

int getLfeChannel (Format f)
{
    const auto& speakers = getSpeakers (f);
    for (size_t i = 0; i < speakers.size(); ++i)
        if (speakers[i].lfe)
            return (int) i;
    return -1;
}

void fillLoudnessWeights (int numChannels, float* w)
{
    for (int i = 0; i < numChannels; ++i)
        w[i] = 1.0f;
    const auto f = formatForChannels (numChannels);
    if (f == Format::stereo)
        return;

    const auto& speakers = getSpeakers (f);
    for (size_t i = 0; i < speakers.size(); ++i)
    {
        const auto az = std::abs (speakers[i].azimuth);
        w[i] = speakers[i].lfe ? 0.0f
             : (speakers[i].elevation < 30.0f && az >= 60.0f && az <= 120.0f) ? 1.41f
             : 1.0f;
    }
}

std::vector<float> getLoudnessWeights (int numChannels)
{
    std::vector<float> w ((size_t) std::max (0, numChannels), 1.0f);
    fillLoudnessWeights (numChannels, w.data());
    return w;
}

void getDownmixGains (Format f, int channel, float& toLeft, float& toRight)
{
    toLeft = toRight = 0.0f;
    const auto& speakers = getSpeakers (f);
    if (! juce::isPositiveAndBelow (channel, (int) speakers.size()))
        return;
    const auto& s = speakers[(size_t) channel];
    if (s.lfe)
        return;

    const bool front = s.y > 0.99f && s.z < 0.01f;
    const float g = front ? 1.0f : 0.70710678f;
    if (s.x < -0.01f)        toLeft = g;
    else if (s.x > 0.01f)    toRight = g;
    else                     toLeft = toRight = front ? 0.70710678f : 0.5f;
}

//==============================================================================
// The room as rows of speakers: a sound is panned between the two rows around it (front to back),
// and inside each row between the two speakers around it (left to right), with constant power.
namespace
{
    struct Row   { float y; int count; int channel[3]; float x[3]; };
    struct Layer { int numRows; Row rows[3]; };
    struct Layout { Layer ear, top; bool hasTop; int numChannels; };

    const Layout& getLayout (Format f)
    {
        static const Layout stereo { { 1, { { 1.0f, 2, { 0, 1 }, { -1.0f, 1.0f } } } }, {}, false, 2 };
        static const Layout s5_1 { { 2, { { 1.0f, 3, { 0, 2, 1 }, { -1.0f, 0.0f, 1.0f } },
                                          { -1.0f, 2, { 4, 5 }, { -1.0f, 1.0f } } } }, {}, false, 6 };
        static const Layout s7_1 { { 3, { { 1.0f, 3, { 0, 2, 1 }, { -1.0f, 0.0f, 1.0f } },
                                          { 0.0f, 2, { 6, 7 }, { -1.0f, 1.0f } },
                                          { -1.0f, 2, { 4, 5 }, { -1.0f, 1.0f } } } }, {}, false, 8 };
        static const Layout s7_1_4 { s7_1.ear,
                                     { 2, { { 1.0f, 2, { 8, 9 }, { -1.0f, 1.0f } },
                                            { -1.0f, 2, { 10, 11 }, { -1.0f, 1.0f } } } }, true, 12 };
        switch (f)
        {
            case Format::s5_1:      return s5_1;
            case Format::s7_1:      return s7_1;
            case Format::s7_1_4:    return s7_1_4;
            case Format::stereo:
            case Format::numFormats: break;
        }
        return stereo;
    }

    void panRow (const Row& r, float x, float weight, float* gains)
    {
        if (r.count == 1 || x <= r.x[0])          { gains[r.channel[0]] += weight; return; }
        if (x >= r.x[r.count - 1])                { gains[r.channel[r.count - 1]] += weight; return; }
        for (int k = 0; k < r.count - 1; ++k)
            if (x <= r.x[k + 1])
            {
                const float t = (x - r.x[k]) / (r.x[k + 1] - r.x[k]);
                gains[r.channel[k]] += weight * std::cos (t * halfPi);
                gains[r.channel[k + 1]] += weight * std::sin (t * halfPi);
                return;
            }
    }

    void panLayer (const Layer& l, float x, float y, float weight, float* gains)
    {
        if (l.numRows == 1 || y >= l.rows[0].y)          { panRow (l.rows[0], x, weight, gains); return; }
        if (y <= l.rows[l.numRows - 1].y)                { panRow (l.rows[l.numRows - 1], x, weight, gains); return; }
        for (int k = 0; k < l.numRows - 1; ++k)
            if (y >= l.rows[k + 1].y)
            {
                const float t = (l.rows[k].y - y) / (l.rows[k].y - l.rows[k + 1].y);
                panRow (l.rows[k], x, weight * std::cos (t * halfPi), gains);
                panRow (l.rows[k + 1], x, weight * std::sin (t * halfPi), gains);
                return;
            }
    }
}

void computeGains (Format f, float x, float y, float z, float size, float* gains)
{
    const auto& layout = getLayout (f);
    for (int c = 0; c < layout.numChannels; ++c)
        gains[c] = 0.0f;

    x = juce::jlimit (-1.0f, 1.0f, x);
    y = juce::jlimit (-1.0f, 1.0f, y);
    z = juce::jlimit (0.0f, 1.0f, z);

    if (layout.hasTop)
    {
        panLayer (layout.ear, x, y, std::cos (z * halfPi), gains);
        panLayer (layout.top, x, y, std::sin (z * halfPi), gains);
    }
    else
    {
        panLayer (layout.ear, x, y, 1.0f, gains);
    }

    // Size: blend the power towards every speaker equally
    size = juce::jlimit (0.0f, 1.0f, size);
    if (size > 0.0f)
    {
        const int lfe = getLfeChannel (f);
        const int speakers = layout.numChannels - (lfe >= 0 ? 1 : 0);
        for (int c = 0; c < layout.numChannels; ++c)
            if (c != lfe)
                gains[c] = std::sqrt ((1.0f - size) * gains[c] * gains[c] + size / (float) speakers);
    }
}

//==============================================================================
Format getFormat (const te::Edit& e)
{
    return (Format) juce::jlimit (0, (int) Format::numFormats - 1, (int) e.state.getProperty (formatID, 0));
}

juce::StringArray getMonitorNames (Format f)
{
    return { juce::String::fromUTF8 ("Fones de ouvido (binaural)"),
             juce::String::fromUTF8 ("Estéreo (downmix)"),
             juce::String::fromUTF8 ("Caixas de som (") + juce::String (getNumChannels (f)) + juce::String::fromUTF8 (" saídas)") };
}

Monitor getMonitor (const te::Edit& e)
{
    return (Monitor) juce::jlimit (0, (int) Monitor::numModes - 1, (int) e.state.getProperty (monitorID, 0));
}

SurroundPanner* getPanner (te::Track& t)
{
    return t.pluginList.findFirstPluginOfType<SurroundPanner>();
}

SurroundMonitor* getMonitorPlugin (te::Edit& e)
{
    return e.getMasterPluginList().findFirstPluginOfType<SurroundMonitor>();
}

void setMonitor (te::Edit& e, Monitor m)
{
    e.state.setProperty (monitorID, (int) m, nullptr);
    if (auto mon = getMonitorPlugin (e))
        mon->setMode (m);
}

/** Last of the plugins: right after the last PLUGIN sibling. A track also holds clips, output
    devices and LFOs, which Tracktion keeps after the plugins (it re-sorts them, undoably, so
    moving past them would mark a freshly opened project as changed). */
static void moveToEnd (te::Plugin& p, juce::UndoManager* um)
{
    auto parent = p.state.getParent();
    const int index = parent.indexOf (p.state);
    int lastPlugin = -1;
    for (int i = parent.getNumChildren(); --i >= 0;)
        if (parent.getChild (i).hasType (te::IDs::PLUGIN))
        {
            lastPlugin = i;
            break;
        }
    if (index >= 0 && lastPlugin >= 0 && index != lastPlugin)
        parent.moveChild (index, lastPlugin, um);
}

void prepare (Project& project)
{
    auto& edit = project.getEdit();
    const auto f = getFormat (edit);
    const bool on = f != Format::stereo;
    auto* um = &edit.getUndoManager();

    for (auto t : project.getTracks())
    {
        auto panner = getPanner (*t);
        if (panner == nullptr && on)
            if (auto p = edit.getPluginCache().createNewPlugin (SurroundPanner::xmlTypeName, {}))
            {
                panner = dynamic_cast<SurroundPanner*> (p.get());
                if (panner != nullptr && getTrackKind (*t) == TrackKind::returnBus)
                {
                    // Effects returns (reverbs) fill the room
                    panner->yParam->setParameter (0.0f, juce::dontSendNotification);
                    panner->sizeParam->setParameter (0.5f, juce::dontSendNotification);
                }
                t->pluginList.insertPlugin (p, -1, nullptr);
            }

        if (panner == nullptr)
            continue;
        panner->setFormat (f);
        if (panner->isEnabled() != on)
            panner->setEnabled (on);
        moveToEnd (*panner, um);   // after the fader, the meter and the sends
    }

    auto monitor = getMonitorPlugin (edit);
    if (monitor == nullptr && on)
        if (auto p = edit.getPluginCache().createNewPlugin (SurroundMonitor::xmlTypeName, {}))
        {
            edit.getMasterPluginList().insertPlugin (p, -1, nullptr);
            monitor = dynamic_cast<SurroundMonitor*> (p.get());
        }
    if (monitor != nullptr)
    {
        monitor->setMode (getMonitor (edit));
        if (monitor->isEnabled() != on)
            monitor->setEnabled (on);
        moveToEnd (*monitor, um);
    }
}

void setFormat (Project& project, Format f)
{
    auto& edit = project.getEdit();
    auto* um = &edit.getUndoManager();
    if (getFormat (edit) != f)
        edit.state.setProperty (formatID, (int) f, um);

    // Effects on the master that only work in stereo (EQ, compressor, most VST/AU) would leave
    // the other speakers untouched: bypass them while in surround, and bring them back after
    const int n = getNumChannels (f);
    for (auto p : edit.getMasterPluginList().getPlugins())
    {
        if (dynamic_cast<SurroundMonitor*> (p) != nullptr)
            continue;
        if (f != Format::stereo)
        {
            if (p->isEnabled() && p->getNumOutputChannelsGivenInputs (n) < n)
            {
                p->setEnabled (false);
                p->state.setProperty (bypassID, true, um);
            }
        }
        else if (p->state.hasProperty (bypassID))
        {
            p->state.removeProperty (bypassID, um);
            p->setEnabled (true);
        }
    }

    prepare (project);
    edit.restartPlayback();
}

bool isBypassedBySurround (te::Plugin& p)
{
    return p.state.hasProperty (bypassID);
}
}

//==============================================================================
const char* SurroundPanner::xmlTypeName = "impSurroundPanner";

static juce::String percent (float v)    { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; }
static float parseNumber (const juce::String& s)   { return s.retainCharacters ("-0123456789.,").replaceCharacter (',', '.').getFloatValue(); }

SurroundPanner::SurroundPanner (te::PluginCreationInfo info) : te::Plugin (info)
{
    auto um = getUndoManager();
    xValue.referTo (state, "x", um, 0.0f);
    yValue.referTo (state, "y", um, 1.0f);
    zValue.referTo (state, "z", um, 0.0f);
    widthValue.referTo (state, "width", um, 1.0f);
    sizeValue.referTo (state, "size", um, 0.0f);
    lfeValue.referTo (state, "lfe", um, 0.0f);

    xParam = addParam ("x", "Esquerda/direita", { -1.0f, 1.0f },
                       [] (float v) { return std::abs (v) < 0.02f ? juce::String ("Meio") : (v < 0 ? "E " : "D ") + percent (std::abs (v)); },
                       [] (const juce::String& s) { return parseNumber (s) / 100.0f * (s.startsWithIgnoreCase ("E") ? -1.0f : 1.0f); });
    yParam = addParam ("y", juce::String::fromUTF8 ("Frente/trás"), { -1.0f, 1.0f },
                       [] (float v) { return std::abs (v) < 0.02f ? juce::String ("Meio") : (v > 0 ? "Frente " : juce::String::fromUTF8 ("Trás ")) + percent (std::abs (v)); },
                       [] (const juce::String& s) { return parseNumber (s) / 100.0f * (s.startsWithIgnoreCase ("T") ? -1.0f : 1.0f); });
    zParam = addParam ("z", "Altura", { 0.0f, 1.0f }, percent, [] (const juce::String& s) { return parseNumber (s) / 100.0f; });
    widthParam = addParam ("width", "Largura", { 0.0f, 1.0f }, percent, [] (const juce::String& s) { return parseNumber (s) / 100.0f; });
    sizeParam = addParam ("size", "Tamanho", { 0.0f, 1.0f }, percent, [] (const juce::String& s) { return parseNumber (s) / 100.0f; });
    lfeParam = addParam ("lfe", "LFE", { 0.0f, 1.0f },
                         [] (float v) { return v < 0.001f ? juce::String ("Desligado") : juce::String (juce::Decibels::gainToDecibels (v), 1) + " dB"; },
                         [] (const juce::String& s) { return juce::Decibels::decibelsToGain (parseNumber (s)); });

    xParam->attachToCurrentValue (xValue);
    yParam->attachToCurrentValue (yValue);
    zParam->attachToCurrentValue (zValue);
    widthParam->attachToCurrentValue (widthValue);
    sizeParam->attachToCurrentValue (sizeValue);
    lfeParam->attachToCurrentValue (lfeValue);

    setFormat (Surround::getFormat (edit));
    Surround::getSpeakers (Surround::Format::s7_1_4);   // build the tables here, not on the audio thread
}

SurroundPanner::~SurroundPanner()
{
    notifyListenersOfDeletion();
    for (auto p : { xParam, yParam, zParam, widthParam, sizeParam, lfeParam })
        p->detachFromCurrentValue();
}

void SurroundPanner::restorePluginStateFromValueTree (const juce::ValueTree& v)
{
    te::copyPropertiesToCachedValues (v, xValue, yValue, zValue, widthValue, sizeValue, lfeValue);
    for (auto p : getAutomatableParameters())
        p->updateFromAttachedValue();
}

int SurroundPanner::getNumOutputChannelsGivenInputs (int numInputChannels)
{
    // Building the graph: follow the project (an undo may have changed the format)
    if (juce::MessageManager::existsAndIsCurrentThread())
        setFormat (Surround::getFormat (edit));
    const auto f = getFormat();
    if (bypassedForObjects.load())
        return numInputChannels;
    return f == Surround::Format::stereo ? numInputChannels : std::max (numInputChannels, Surround::getNumChannels (f));
}

void SurroundPanner::initialise (const te::PluginInitialisationInfo& info)
{
    sampleRate = info.sampleRate;
    // Butterworth low-pass at 120 Hz; twice in a row makes the Linkwitz-Riley crossover of bass management
    const double w = std::tan (juce::MathConstants<double>::pi * 120.0 / sampleRate);
    const double q = juce::MathConstants<double>::sqrt2 * 0.5, norm = 1.0 / (1.0 + w / q + w * w);
    lfeB0 = w * w * norm;
    lfeB1 = 2.0 * lfeB0;
    lfeB2 = lfeB0;
    lfeA1 = 2.0 * (w * w - 1.0) * norm;
    lfeA2 = (1.0 - w / q + w * w) * norm;
    reset();
}

void SurroundPanner::reset()
{
    hasLast = false;
    for (auto& s : lfeZ) s[0] = s[1] = 0.0;
}

void SurroundPanner::getSourcePositions (float& leftX, float& rightX) const
{
    const float x = xParam->getCurrentValue(), w = widthParam->getCurrentValue();
    leftX = juce::jlimit (-1.0f, 1.0f, x - w);
    rightX = juce::jlimit (-1.0f, 1.0f, x + w);
}

void SurroundPanner::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.destBuffer == nullptr)
        return;
    SCOPED_REALTIME_CHECK

    auto& buffer = *fc.destBuffer;
    const int n = std::min (buffer.getNumChannels(), Surround::maxChannels);
    const auto f = Surround::formatForChannels (n);
    if (f == Surround::Format::stereo || fc.bufferNumSamples <= 0 || bypassedForObjects.load())
        return;

    float leftX, rightX;
    getSourcePositions (leftX, rightX);
    const float y = yParam->getCurrentValue(), z = zParam->getCurrentValue(), size = sizeParam->getCurrentValue();
    float left[Surround::maxChannels], right[Surround::maxChannels];
    Surround::computeGains (f, leftX, y, z, size, left);
    Surround::computeGains (f, rightX, y, z, size, right);

    // Where left and right land on the same speakers they add up: keep the power of a
    // centred (correlated) stereo sound the same as when they are apart
    float overlap = 0.0f;
    for (int c = 0; c < n; ++c)
        overlap += left[c] * right[c];
    const float compensation = 1.0f / std::sqrt (1.0f + juce::jlimit (0.0f, 1.0f, overlap));
    for (int c = 0; c < n; ++c)
    {
        left[c] *= compensation;
        right[c] *= compensation;
    }
    const float lfeGain = lfeParam->getCurrentValue();

    if (! hasLast || lastNumChannels != n)
    {
        std::copy (left, left + n, lastLeft);
        std::copy (right, right + n, lastRight);
        lastLfe = lfeGain;
        hasLast = true;
        lastNumChannels = n;
    }

    float* chans[Surround::maxChannels];
    for (int c = 0; c < n; ++c)
        chans[c] = buffer.getWritePointer (c, fc.bufferStartSample);

    const int lfe = Surround::getLfeChannel (f);
    const float step = 1.0f / (float) fc.bufferNumSamples;

    for (int i = 0; i < fc.bufferNumSamples; ++i)
    {
        const float l = chans[0][i], r = chans[1][i];
        const float a = (float) (i + 1) * step;

        for (int c = 0; c < n; ++c)
        {
            if (c == lfe)
                continue;
            const float gl = lastLeft[c] + (left[c] - lastLeft[c]) * a;
            const float gr = lastRight[c] + (right[c] - lastRight[c]) * a;
            chans[c][i] = gl * l + gr * r;
        }

        if (lfe >= 0)
        {
            double v = 0.5 * (l + r);
            for (auto& s : lfeZ)
            {
                const double out = lfeB0 * v + s[0];
                s[0] = lfeB1 * v - lfeA1 * out + s[1];
                s[1] = lfeB2 * v - lfeA2 * out;
                v = out;
            }
            chans[lfe][i] = (float) v * (lastLfe + (lfeGain - lastLfe) * a);
        }
    }

    std::copy (left, left + n, lastLeft);
    std::copy (right, right + n, lastRight);
    lastLfe = lfeGain;
}

//==============================================================================
const char* SurroundMonitor::xmlTypeName = "impSurroundMonitor";

SurroundMonitor::SurroundMonitor (te::PluginCreationInfo info) : te::Plugin (info)
{
    for (auto& p : peaks) p.store (0.0f);
    setMode (Surround::getMonitor (edit));
    Surround::getSpeakers (Surround::Format::s7_1_4);
}

SurroundMonitor::~SurroundMonitor()
{
    notifyListenersOfDeletion();
}

void SurroundMonitor::initialise (const te::PluginInitialisationInfo& info)
{
    sampleRate = info.sampleRate;
    preparedFor = 0;
    reset();
}

void SurroundMonitor::reset()
{
    for (auto& line : delayLines)
        std::fill (std::begin (line), std::end (line), 0.0f);
    for (auto& pair : ears)
        for (auto& e : pair)
            e.x1 = e.y1 = e.rx1 = e.ry1 = 0.0f;
    delayPos = 0;
}

float SurroundMonitor::takePeak (int channel)
{
    return juce::isPositiveAndBelow (channel, Surround::maxChannels) ? peaks[channel].exchange (0.0f) : 0.0f;
}

void SurroundMonitor::setUpEars (Surround::Format f)
{
    // A sphere for a head (Brown and Duda's model): sound reaches the far ear later
    // (Woodworth's formula) and duller (a one-pole high shelf that depends on the angle)
    const double headRadius = 0.0875, speedOfSound = 343.0;
    const double beta = 2.0 * speedOfSound / headRadius, k = 2.0 * sampleRate;
    const double pi = juce::MathConstants<double>::pi, alphaMin = 0.1, thetaMin = pi * 150.0 / 180.0;

    auto shelf = [k] (double alpha, double b, float& b0, float& b1, float& a1)
    {
        b0 = (float) ((alpha * k + b) / (k + b));
        b1 = (float) ((b - alpha * k) / (k + b));
        a1 = (float) ((b - k) / (k + b));
    };

    const auto& speakers = Surround::getSpeakers (f);
    for (size_t c = 0; c < speakers.size() && c < (size_t) Surround::maxChannels; ++c)
    {
        const auto& s = speakers[c];
        const double az = s.azimuth * pi / 180.0, el = s.elevation * pi / 180.0;
        const double dirX = -std::sin (az) * std::cos (el);   // right is +x

        for (int ear = 0; ear < 2; ++ear)
        {
            auto& e = ears[c][(size_t) ear];
            const double cosTheta = juce::jlimit (-1.0, 1.0, ear == 0 ? -dirX : dirX);
            const double theta = std::acos (cosTheta);   // from the ear's own axis
            const double t = theta < pi / 2.0 ? -std::cos (theta) : theta - pi / 2.0;
            e.delay = (float) ((t + 1.0) * headRadius / speedOfSound * sampleRate);

            const double alpha = (1.0 + alphaMin / 2.0) + (1.0 - alphaMin / 2.0) * std::cos (theta / thetaMin * pi);
            shelf (alpha, beta, e.b0, e.b1, e.a1);

            // Behind the head the outer ear dulls the highs a little more
            const double behind = std::max (0.0, -std::cos (az));
            shelf (1.0 - 0.45 * behind, 2.0 * pi * 4000.0, e.rb0, e.rb1, e.ra1);
        }
    }
    preparedFor = (int) speakers.size();
}

void SurroundMonitor::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.destBuffer == nullptr)
        return;
    SCOPED_REALTIME_CHECK

    auto& buffer = *fc.destBuffer;
    const int n = std::min (buffer.getNumChannels(), Surround::maxChannels);
    const auto f = Surround::formatForChannels (n);
    if (f == Surround::Format::stereo || fc.bufferNumSamples <= 0)
        return;

    float* chans[Surround::maxChannels];
    for (int c = 0; c < n; ++c)
    {
        chans[c] = buffer.getWritePointer (c, fc.bufferStartSample);
        const float peak = juce::FloatVectorOperations::findMaximum (chans[c], fc.bufferNumSamples);
        const float trough = juce::FloatVectorOperations::findMinimum (chans[c], fc.bufferNumSamples);
        const float level = std::max (peak, -trough);
        if (level > peaks[c].load())
            peaks[c].store (level);
    }

    const auto m = getMode();
    if (m == Surround::Monitor::speakers)
        return;

    if (preparedFor != n)
    {
        setUpEars (f);
        reset();
    }

    const int lfe = Surround::getLfeChannel (f);

    if (m == Surround::Monitor::stereo)
    {
        float gl[Surround::maxChannels], gr[Surround::maxChannels];
        for (int c = 0; c < n; ++c)
            Surround::getDownmixGains (f, c, gl[c], gr[c]);
        for (int i = 0; i < fc.bufferNumSamples; ++i)
        {
            float lo = 0.0f, ro = 0.0f;
            for (int c = 0; c < n; ++c)
            {
                lo += gl[c] * chans[c][i];
                ro += gr[c] * chans[c][i];
            }
            chans[0][i] = lo;
            chans[1][i] = ro;
        }
    }
    else
    {
        constexpr float outGain = 0.70710678f;
        constexpr int mask = delaySize - 1;
        for (int i = 0; i < fc.bufferNumSamples; ++i)
        {
            float out[2] = {};
            for (int c = 0; c < n; ++c)
            {
                const float x = chans[c][i];
                if (c == lfe)
                {
                    out[0] += 0.5f * x;
                    out[1] += 0.5f * x;
                    continue;
                }
                delayLines[c][delayPos] = x;
                for (int ear = 0; ear < 2; ++ear)
                {
                    auto& e = ears[c][ear];
                    const float pos = (float) delayPos - e.delay;
                    const int i0 = (int) std::floor (pos);
                    const float frac = pos - (float) i0;
                    const float a = delayLines[c][i0 & mask], b = delayLines[c][(i0 + 1) & mask];
                    out[ear] += e.process (a + (b - a) * frac);
                }
            }
            delayPos = (delayPos + 1) & mask;
            chans[0][i] = out[0] * outGain;
            chans[1][i] = out[1] * outGain;
        }
    }

    for (int c = 2; c < n; ++c)
        juce::FloatVectorOperations::clear (chans[c], fc.bufferNumSamples);
}
}
