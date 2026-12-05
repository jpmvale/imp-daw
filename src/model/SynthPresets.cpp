#include "model/SynthPresets.h"

namespace imp
{
namespace
{
    enum Wave { off = 0, sine, square, saw, triangle, noise };

    void set (te::AutomatableParameter::Ptr p, float v)
    {
        if (p != nullptr)
            p->setParameter (v, juce::sendNotificationSync);
    }

    void reset (te::FourOscPlugin& s)
    {
        for (int i = 0; i < s.oscParams.size(); ++i)
        {
            auto o = s.oscParams[i];
            o->waveShapeValue = i == 0 ? (int) saw : (int) off;
            o->voicesValue = 1;
            set (o->tune, 0.0f);
            set (o->fineTune, 0.0f);
            set (o->level, 0.0f);
            set (o->detune, 0.0f);
            set (o->spread, 0.0f);
            set (o->pan, 0.0f);
            set (o->pulseWidth, 0.5f);
        }
        s.voiceModeValue = 2;          // poly
        s.filterTypeValue = 0;
        s.distortionOnValue = false;
        s.reverbOnValue = false;
        s.delayOnValue = false;
        s.chorusOnValue = false;
        set (s.ampAttack, 0.005f);
        set (s.ampDecay, 0.3f);
        set (s.ampSustain, 80.0f);
        set (s.ampRelease, 0.25f);
        set (s.filterFreq, 110.0f);
        set (s.filterResonance, 20.0f);
        set (s.filterAmount, 0.0f);
        set (s.masterLevel, -6.0f);
    }
}

juce::StringArray SynthPresets::getNames()
{
    return { juce::String::fromUTF8 ("Básico"), "Pad suave", "Baixo", "Lead", "Pluck", juce::String::fromUTF8 ("Órgão"), "Supersaw" };
}

juce::StringArray SynthPresets::getWaveNames()
{
    return { "Desligado", "Seno", "Quadrada", "Serra", juce::String::fromUTF8 ("Triângulo"), juce::String::fromUTF8 ("Ruído") };
}

juce::StringArray SynthPresets::getFilterNames()
{
    return { "Sem filtro", "Passa-baixa", "Passa-alta", "Passa-banda", "Notch" };
}

void SynthPresets::apply (te::FourOscPlugin& s, int index)
{
    reset (s);
    auto osc = [&s] (int i) { return s.oscParams[i]; };

    switch (index)
    {
        case 0: // Básico
            osc (0)->waveShapeValue = (int) triangle;
            break;

        case 1: // Pad suave
            osc (0)->waveShapeValue = (int) saw;
            osc (1)->waveShapeValue = (int) saw;
            set (osc (1)->fineTune, 12.0f);
            set (osc (1)->level, -3.0f);
            osc (2)->waveShapeValue = (int) sine;
            set (osc (2)->tune, -12.0f);
            set (osc (2)->level, -8.0f);
            s.filterTypeValue = 1;
            set (s.filterFreq, 88.0f);
            set (s.filterResonance, 15.0f);
            set (s.ampAttack, 0.35f);
            set (s.ampSustain, 90.0f);
            set (s.ampRelease, 1.2f);
            s.reverbOnValue = true;
            set (s.reverbMix, 0.3f);
            set (s.reverbSize, 0.7f);
            set (s.masterLevel, -10.0f);
            break;

        case 2: // Baixo
            s.voiceModeValue = 0;
            osc (0)->waveShapeValue = (int) square;
            osc (1)->waveShapeValue = (int) saw;
            set (osc (1)->tune, -12.0f);
            set (osc (1)->level, -4.0f);
            s.filterTypeValue = 1;
            set (s.filterFreq, 70.0f);
            set (s.filterResonance, 30.0f);
            set (s.ampDecay, 0.4f);
            set (s.ampSustain, 60.0f);
            set (s.ampRelease, 0.08f);
            break;

        case 3: // Lead
            s.voiceModeValue = 1;
            set (s.legato, 40.0f);
            osc (0)->waveShapeValue = (int) saw;
            osc (1)->waveShapeValue = (int) square;
            set (osc (1)->fineTune, 8.0f);
            set (osc (1)->level, -5.0f);
            s.filterTypeValue = 1;
            set (s.filterFreq, 105.0f);
            set (s.filterResonance, 35.0f);
            s.delayOnValue = true;
            set (s.delayMix, 0.2f);
            break;

        case 4: // Pluck
            osc (0)->waveShapeValue = (int) saw;
            osc (1)->waveShapeValue = (int) triangle;
            set (osc (1)->tune, 12.0f);
            set (osc (1)->level, -8.0f);
            s.filterTypeValue = 1;
            set (s.filterFreq, 60.0f);
            set (s.filterAmount, 0.6f);
            set (s.filterAttack, 0.0f);
            set (s.filterDecay, 0.25f);
            set (s.filterSustain, 0.0f);
            set (s.ampAttack, 0.001f);
            set (s.ampDecay, 0.35f);
            set (s.ampSustain, 0.0f);
            set (s.ampRelease, 0.3f);
            s.reverbOnValue = true;
            set (s.reverbMix, 0.2f);
            break;

        case 5: // Órgão
            osc (0)->waveShapeValue = (int) sine;
            osc (1)->waveShapeValue = (int) sine;
            set (osc (1)->tune, 12.0f);
            set (osc (1)->level, -4.0f);
            osc (2)->waveShapeValue = (int) sine;
            set (osc (2)->tune, 19.0f);
            set (osc (2)->level, -8.0f);
            osc (3)->waveShapeValue = (int) sine;
            set (osc (3)->tune, 24.0f);
            set (osc (3)->level, -10.0f);
            set (s.ampAttack, 0.01f);
            set (s.ampSustain, 100.0f);
            set (s.ampRelease, 0.08f);
            s.chorusOnValue = true;
            break;

        case 6: // Supersaw
            osc (0)->waveShapeValue = (int) saw;
            osc (0)->voicesValue = 7;
            set (osc (0)->detune, 0.25f);
            set (osc (0)->spread, 80.0f);
            osc (1)->waveShapeValue = (int) saw;
            osc (1)->voicesValue = 5;
            set (osc (1)->tune, -12.0f);
            set (osc (1)->detune, 0.2f);
            set (osc (1)->level, -6.0f);
            s.filterTypeValue = 1;
            set (s.filterFreq, 115.0f);
            set (s.ampRelease, 0.4f);
            s.reverbOnValue = true;
            set (s.reverbMix, 0.25f);
            set (s.masterLevel, -12.0f);
            break;

        default: break;
    }
}
}
