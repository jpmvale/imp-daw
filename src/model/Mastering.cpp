#include "model/Mastering.h"
#include "model/Project.h"
#include "model/Exporter.h"
#include "model/LimiterPlugin.h"
#include "model/Surround.h"
#include "model/Language.h"

namespace imp::Mastering
{
static const juce::Identifier masteringID ("impMastering"), masteredLimiterID ("impMasteredLimiter");

bool isMasteringPlugin (te::Plugin& p)
{
    return p.state.hasProperty (masteringID);
}

bool isMastered (Project& project)
{
    for (auto p : project.getEdit().getMasterPluginList().getPlugins())
        if (isMasteringPlugin (*p) || p->state.hasProperty (masteredLimiterID)) return true;
    return false;
}

void remove (Project& project)
{
    for (auto p : project.getEdit().getMasterPluginList().getPlugins())
        if (isMasteringPlugin (*p))
            p->deleteFromParent();
    if (auto limiter = dynamic_cast<LimiterPlugin*> (project.getMasterLimiter()))
    {
        limiter->gainParam->setParameter (0.0f, juce::sendNotification);
        limiter->state.removeProperty (masteredLimiterID, nullptr);
    }
}

void measureBalance (const juce::AudioBuffer<float>& b, double sr, float& lowDb, float& highDb)
{
    juce::IIRFilter low1, low2, midHp1, midHp2, midLp1, midLp2, high1, high2;
    low1.setCoefficients (juce::IIRCoefficients::makeLowPass (sr, 150.0));
    low2.setCoefficients (juce::IIRCoefficients::makeLowPass (sr, 150.0));
    midHp1.setCoefficients (juce::IIRCoefficients::makeHighPass (sr, 150.0));
    midHp2.setCoefficients (juce::IIRCoefficients::makeHighPass (sr, 150.0));
    midLp1.setCoefficients (juce::IIRCoefficients::makeLowPass (sr, 4000.0));
    midLp2.setCoefficients (juce::IIRCoefficients::makeLowPass (sr, 4000.0));
    high1.setCoefficients (juce::IIRCoefficients::makeHighPass (sr, 6000.0));
    high2.setCoefficients (juce::IIRCoefficients::makeHighPass (sr, 6000.0));

    double eLow = 0.0, eMid = 0.0, eHigh = 0.0;
    const int chans = b.getNumChannels();
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        float x = 0.0f;
        for (int c = 0; c < chans; ++c) x += b.getSample (c, i);
        x /= (float) std::max (1, chans);
        const float l = low2.processSingleSampleRaw (low1.processSingleSampleRaw (x));
        const float m = midLp2.processSingleSampleRaw (midLp1.processSingleSampleRaw (midHp2.processSingleSampleRaw (midHp1.processSingleSampleRaw (x))));
        const float h = high2.processSingleSampleRaw (high1.processSingleSampleRaw (x));
        eLow += (double) l * l; eMid += (double) m * m; eHigh += (double) h * h;
    }
    auto ratio = [eMid] (double e) { return eMid > 1.0e-12 && e > 1.0e-12 ? (float) (10.0 * std::log10 (e / eMid)) : 0.0f; };
    lowDb = ratio (eLow);
    highDb = ratio (eHigh);
}

juce::Result master (Project& project, const Loudness::Target& target, Report* report)
{
    auto& edit = project.getEdit();
    Report info;

    remove (project);
    project.setMasterLimiterEnabled (true);
    auto limiter = dynamic_cast<LimiterPlugin*> (project.getMasterLimiter());
    if (limiter == nullptr)
        return juce::Result::fail ("Limiter do master indisponível."_t);
    limiter->ceilingParam->setParameter (target.ceilingDb, juce::sendNotification);
    limiter->gainParam->setParameter (0.0f, juce::sendNotification);
    // The fader comes after the limiter: at 0 dB the ceiling is what the file peaks at
    if (auto fader = edit.getMasterVolumePlugin())
        fader->setVolumeDb (0.0f);

    // 1. Listen to the mix as it is
    juce::AudioBuffer<float> mix;
    double sr = 44100.0;
    if (auto r = Export::renderToBuffer (project, false, true, mix, sr); r.failed())
        return r;
    info.mixLufs = Loudness::measureIntegrated (mix, sr);
    if (info.mixLufs <= -70.0f)
        return juce::Result::fail ("A música está em silêncio: não há o que masterizar."_t);

    // 2. Tonal balance: nudge the lows and highs towards a typical finished mix (gently, at most 3 dB).
    // In surround only the limiter (linked over every speaker) goes on: the EQ and the
    // compressor work in stereo only
    const bool surround = Surround::isOn (edit);
    float lowDb = 0.0f, highDb = 0.0f;
    measureBalance (mix, sr, lowDb, highDb);
    info.lowShelfDb = surround ? 0.0f : juce::jlimit (-3.0f, 3.0f, (-1.0f - lowDb) * 0.4f);
    info.highShelfDb = surround ? 0.0f : juce::jlimit (-3.0f, 3.0f, (-12.0f - highDb) * 0.4f);

    auto& list = edit.getMasterPluginList();
    auto insertBeforeLimiter = [&] (const juce::String& type) -> te::Plugin*
    {
        auto p = edit.getPluginCache().createNewPlugin (type, {});
        if (p == nullptr) return nullptr;
        p->state.setProperty (masteringID, true, nullptr);
        list.insertPlugin (p, list.indexOf (limiter), nullptr);
        return p.get();
    };
    if (auto eq = surround ? nullptr : dynamic_cast<te::EqualiserPlugin*> (insertBeforeLimiter (te::EqualiserPlugin::xmlTypeName)))
    {
        eq->setLowFreq (90.0f);     eq->setLowGain (info.lowShelfDb);
        eq->setMidFreq1 (400.0f);   eq->setMidGain1 (0.0f);
        eq->setMidFreq2 (2500.0f);  eq->setMidGain2 (0.0f);
        eq->setHighFreq (11000.0f); eq->setHighGain (info.highShelfDb);
    }
    auto comp = surround ? nullptr : dynamic_cast<te::CompressorPlugin*> (insertBeforeLimiter (te::CompressorPlugin::xmlTypeName));
    if (comp != nullptr)
    {
        // Glue: only the loudest moments, 2:1, slow enough to keep the punch
        comp->thresholdGain.setParameter (juce::Decibels::decibelsToGain (juce::jlimit (-40.0f, 0.0f, info.mixLufs + 6.0f)), juce::sendNotification);
        comp->ratio.setParameter (0.5f, juce::sendNotification);
        comp->attackMs.setParameter (25.0f, juce::sendNotification);
        comp->releaseMs.setParameter (150.0f, juce::sendNotification);
        comp->outputDb.setParameter (0.0f, juce::sendNotification);
    }

    // 3. Push the limiter (or turn down, if the mix is already louder) until it reaches the target
    float push = target.lufs - info.mixLufs;
    auto setPush = [&] (float db)
    {
        limiter->gainParam->setParameter (juce::jlimit (0.0f, 24.0f, db), juce::sendNotification);
        if (comp != nullptr)
            comp->outputDb.setParameter (juce::jlimit (-10.0f, 0.0f, db), juce::sendNotification);
    };
    for (int pass = 0; pass < 5; ++pass)
    {
        setPush (push);
        if (auto r = Export::renderToBuffer (project, false, true, mix, sr); r.failed())
            return r;
        info.finalLufs = Loudness::measureIntegrated (mix, sr);
        info.finalPeakDb = Loudness::measurePeakDb (mix);
        const float miss = target.lufs - info.finalLufs;
        if (std::abs (miss) < 0.3f)
            break;
        const float next = juce::jlimit (-10.0f, 24.0f, push + miss);
        if (std::abs (next - push) < 0.05f)
            break;   // at the end of the range
        push = next;
    }
    info.limiterGainDb = limiter->gainParam->getCurrentValue();
    if (surround)
        limiter->state.setProperty (masteredLimiterID, true, nullptr);   // nothing else marks it as mastered

    if (report != nullptr)
        *report = info;
    return juce::Result::ok();
}

void applySettings (Project& project, bool mastered, float lowShelfDb, float highShelfDb, float compThresholdDb,
                    float pushDb, float ceilingDb)
{
    auto& edit = project.getEdit();
    remove (project);
    auto limiter = dynamic_cast<LimiterPlugin*> (project.getMasterLimiter());
    if (limiter == nullptr)
        return;
    limiter->ceilingParam->setParameter (ceilingDb, juce::sendNotification);
    limiter->gainParam->setParameter (juce::jlimit (0.0f, 24.0f, pushDb), juce::sendNotification);
    if (! mastered)
        return;

    auto& list = edit.getMasterPluginList();
    auto insertBeforeLimiter = [&] (const juce::String& type) -> te::Plugin*
    {
        auto p = edit.getPluginCache().createNewPlugin (type, {});
        if (p == nullptr) return nullptr;
        p->state.setProperty (masteringID, true, nullptr);
        list.insertPlugin (p, list.indexOf (limiter), nullptr);
        return p.get();
    };
    if (auto eq = dynamic_cast<te::EqualiserPlugin*> (insertBeforeLimiter (te::EqualiserPlugin::xmlTypeName)))
    {
        eq->setLowFreq (90.0f);     eq->setLowGain (lowShelfDb);
        eq->setMidFreq1 (400.0f);   eq->setMidGain1 (0.0f);
        eq->setMidFreq2 (2500.0f);  eq->setMidGain2 (0.0f);
        eq->setHighFreq (11000.0f); eq->setHighGain (highShelfDb);
    }
    if (auto comp = dynamic_cast<te::CompressorPlugin*> (insertBeforeLimiter (te::CompressorPlugin::xmlTypeName)))
    {
        comp->thresholdGain.setParameter (juce::Decibels::decibelsToGain (juce::jlimit (-40.0f, 0.0f, compThresholdDb)), juce::sendNotification);
        comp->ratio.setParameter (0.5f, juce::sendNotification);
        comp->attackMs.setParameter (25.0f, juce::sendNotification);
        comp->releaseMs.setParameter (150.0f, juce::sendNotification);
        comp->outputDb.setParameter (juce::jlimit (-10.0f, 0.0f, pushDb), juce::sendNotification);
    }
}
}
