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
    return { juce::String::fromUTF8 ("Básico"), "Pad suave", "Baixo", "Lead", "Pluck", juce::String::fromUTF8 ("Órgão"), "Supersaw",
             juce::String::fromUTF8 ("Piano elétrico"), "Sino", "Cordas", "Sub grave", "Acid", "Metais", "Pad escuro",
             "Baixo reese", "Pluck house", "Chiptune", "Arpejo cristal", juce::String::fromUTF8 ("Pad etéreo"), "Lead gritante",
             "Teclado lo-fi", "Baixo funk", juce::String::fromUTF8 ("Flauta sintética"), juce::String::fromUTF8 ("Riser de ruído"),
             "Pad de vidro", "Synth anos 80" };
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
    // The name, for the web version (it plays the preset it names)
    if (juce::isPositiveAndBelow (index, getNames().size()))
        s.state.setProperty ("impPreset", getNames()[index], nullptr);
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

        case 7: // Piano elétrico
            osc (0)->waveShapeValue = (int) sine;
            osc (1)->waveShapeValue = (int) sine;
            set (osc (1)->tune, 12.0f);
            set (osc (1)->level, -12.0f);
            osc (2)->waveShapeValue = (int) triangle;
            set (osc (2)->tune, 24.0f);
            set (osc (2)->level, -20.0f);
            set (s.ampAttack, 0.002f);
            set (s.ampDecay, 1.4f);
            set (s.ampSustain, 25.0f);
            set (s.ampRelease, 0.35f);
            s.chorusOnValue = true;
            s.reverbOnValue = true;
            set (s.reverbMix, 0.15f);
            break;

        case 8: // Sino
            osc (0)->waveShapeValue = (int) sine;
            osc (1)->waveShapeValue = (int) sine;
            set (osc (1)->tune, 19.0f);       // a twelfth: bell partial
            set (osc (1)->fineTune, 7.0f);
            set (osc (1)->level, -6.0f);
            osc (2)->waveShapeValue = (int) sine;
            set (osc (2)->tune, 28.0f);
            set (osc (2)->level, -14.0f);
            set (s.ampAttack, 0.001f);
            set (s.ampDecay, 2.0f);
            set (s.ampSustain, 0.0f);
            set (s.ampRelease, 1.5f);
            s.reverbOnValue = true;
            set (s.reverbMix, 0.35f);
            set (s.reverbSize, 0.8f);
            break;

        case 9: // Cordas
            osc (0)->waveShapeValue = (int) saw;
            osc (0)->voicesValue = 4;
            set (osc (0)->detune, 0.12f);
            set (osc (0)->spread, 60.0f);
            osc (1)->waveShapeValue = (int) saw;
            osc (1)->voicesValue = 3;
            set (osc (1)->tune, 12.0f);
            set (osc (1)->detune, 0.1f);
            set (osc (1)->level, -9.0f);
            s.filterTypeValue = 1;
            set (s.filterFreq, 95.0f);
            set (s.filterResonance, 10.0f);
            set (s.ampAttack, 0.25f);
            set (s.ampSustain, 95.0f);
            set (s.ampRelease, 0.8f);
            s.chorusOnValue = true;
            s.reverbOnValue = true;
            set (s.reverbMix, 0.3f);
            set (s.masterLevel, -11.0f);
            break;

        case 10: // Sub grave
            s.voiceModeValue = 1;
            set (s.legato, 30.0f);
            osc (0)->waveShapeValue = (int) sine;
            osc (1)->waveShapeValue = (int) triangle;
            set (osc (1)->level, -14.0f);
            set (s.ampAttack, 0.003f);
            set (s.ampSustain, 100.0f);
            set (s.ampRelease, 0.1f);
            set (s.masterLevel, -4.0f);
            break;

        case 11: // Acid
            s.voiceModeValue = 1;
            set (s.legato, 60.0f);
            osc (0)->waveShapeValue = (int) saw;
            s.filterTypeValue = 1;
            set (s.filterFreq, 55.0f);
            set (s.filterResonance, 75.0f);
            set (s.filterAmount, 0.7f);
            set (s.filterAttack, 0.0f);
            set (s.filterDecay, 0.2f);
            set (s.filterSustain, 0.0f);
            set (s.ampDecay, 0.3f);
            set (s.ampSustain, 70.0f);
            set (s.ampRelease, 0.05f);
            s.distortionOnValue = true;
            s.delayOnValue = true;
            set (s.delayMix, 0.15f);
            break;

        case 12: // Metais
            osc (0)->waveShapeValue = (int) saw;
            osc (1)->waveShapeValue = (int) saw;
            set (osc (1)->fineTune, -6.0f);
            set (osc (1)->level, -3.0f);
            s.filterTypeValue = 1;
            set (s.filterFreq, 72.0f);
            set (s.filterResonance, 12.0f);
            set (s.filterAmount, 0.45f);
            set (s.filterAttack, 0.06f);
            set (s.filterDecay, 0.4f);
            set (s.filterSustain, 50.0f);
            set (s.ampAttack, 0.04f);
            set (s.ampSustain, 85.0f);
            set (s.ampRelease, 0.2f);
            s.reverbOnValue = true;
            set (s.reverbMix, 0.15f);
            break;

        case 13: // Pad escuro
            osc (0)->waveShapeValue = (int) square;
            osc (0)->voicesValue = 3;
            set (osc (0)->detune, 0.15f);
            osc (1)->waveShapeValue = (int) saw;
            set (osc (1)->tune, -12.0f);
            set (osc (1)->level, -6.0f);
            s.filterTypeValue = 1;
            set (s.filterFreq, 66.0f);
            set (s.filterResonance, 25.0f);
            set (s.ampAttack, 0.8f);
            set (s.ampSustain, 90.0f);
            set (s.ampRelease, 2.0f);
            s.reverbOnValue = true;
            set (s.reverbMix, 0.45f);
            set (s.reverbSize, 0.9f);
            s.delayOnValue = true;
            set (s.delayMix, 0.15f);
            set (s.masterLevel, -12.0f);
            break;

        case 14: // Baixo reese
            s.voiceModeValue = 1;
            set (s.legato, 30.0f);
            osc (0)->waveShapeValue = (int) saw;
            osc (0)->voicesValue = 2;
            set (osc (0)->detune, 0.3f);
            osc (1)->waveShapeValue = (int) sine;
            set (osc (1)->tune, -12.0f);
            set (osc (1)->level, -4.0f);
            s.filterTypeValue = 1;
            set (s.filterFreq, 76.0f);
            set (s.filterResonance, 20.0f);
            set (s.ampSustain, 100.0f);
            set (s.ampRelease, 0.1f);
            s.distortionOnValue = true;
            set (s.masterLevel, -8.0f);
            break;

        case 15: // Pluck house
            osc (0)->waveShapeValue = (int) saw;
            osc (0)->voicesValue = 3;
            set (osc (0)->detune, 0.15f);
            osc (1)->waveShapeValue = (int) square;
            set (osc (1)->tune, 12.0f);
            set (osc (1)->level, -10.0f);
            s.filterTypeValue = 1;
            set (s.filterFreq, 62.0f);
            set (s.filterAmount, 0.7f);
            set (s.filterAttack, 0.0f);
            set (s.filterDecay, 0.15f);
            set (s.filterSustain, 0.0f);
            set (s.ampAttack, 0.001f);
            set (s.ampDecay, 0.25f);
            set (s.ampSustain, 0.0f);
            set (s.ampRelease, 0.2f);
            s.reverbOnValue = true;
            set (s.reverbMix, 0.25f);
            s.delayOnValue = true;
            set (s.delayMix, 0.2f);
            set (s.masterLevel, -9.0f);
            break;

        case 16: // Chiptune
            s.voiceModeValue = 1;
            osc (0)->waveShapeValue = (int) square;
            set (osc (0)->pulseWidth, 0.25f);
            set (s.ampAttack, 0.001f);
            set (s.ampSustain, 100.0f);
            set (s.ampRelease, 0.02f);
            set (s.masterLevel, -12.0f);
            break;

        case 17: // Arpejo cristal
            osc (0)->waveShapeValue = (int) triangle;
            osc (1)->waveShapeValue = (int) sine;
            set (osc (1)->tune, 24.0f);
            set (osc (1)->level, -9.0f);
            set (s.ampAttack, 0.001f);
            set (s.ampDecay, 0.5f);
            set (s.ampSustain, 0.0f);
            set (s.ampRelease, 0.4f);
            s.delayOnValue = true;
            set (s.delayMix, 0.3f);
            s.reverbOnValue = true;
            set (s.reverbMix, 0.3f);
            break;

        case 18: // Pad etéreo
            osc (0)->waveShapeValue = (int) saw;
            osc (0)->voicesValue = 5;
            set (osc (0)->detune, 0.2f);
            set (osc (0)->spread, 90.0f);
            osc (1)->waveShapeValue = (int) triangle;
            set (osc (1)->tune, 12.0f);
            set (osc (1)->level, -8.0f);
            s.filterTypeValue = 1;
            set (s.filterFreq, 85.0f);
            set (s.ampAttack, 1.2f);
            set (s.ampSustain, 95.0f);
            set (s.ampRelease, 2.5f);
            s.chorusOnValue = true;
            s.reverbOnValue = true;
            set (s.reverbMix, 0.5f);
            set (s.reverbSize, 0.9f);
            set (s.masterLevel, -12.0f);
            break;

        case 19: // Lead gritante
            s.voiceModeValue = 1;
            set (s.legato, 30.0f);
            osc (0)->waveShapeValue = (int) square;
            osc (1)->waveShapeValue = (int) saw;
            set (osc (1)->tune, 7.0f);
            set (osc (1)->level, -6.0f);
            s.filterTypeValue = 1;
            set (s.filterFreq, 100.0f);
            set (s.filterResonance, 40.0f);
            s.distortionOnValue = true;
            s.delayOnValue = true;
            set (s.delayMix, 0.2f);
            set (s.masterLevel, -10.0f);
            break;

        case 20: // Teclado lo-fi
            osc (0)->waveShapeValue = (int) triangle;
            osc (1)->waveShapeValue = (int) sine;
            set (osc (1)->tune, 12.0f);
            set (osc (1)->level, -10.0f);
            s.filterTypeValue = 1;
            set (s.filterFreq, 80.0f);
            set (s.ampAttack, 0.003f);
            set (s.ampDecay, 0.8f);
            set (s.ampSustain, 30.0f);
            set (s.ampRelease, 0.3f);
            s.chorusOnValue = true;
            s.reverbOnValue = true;
            set (s.reverbMix, 0.2f);
            break;

        case 21: // Baixo funk
            s.voiceModeValue = 1;
            osc (0)->waveShapeValue = (int) saw;
            s.filterTypeValue = 1;
            set (s.filterFreq, 60.0f);
            set (s.filterResonance, 35.0f);
            set (s.filterAmount, 0.5f);
            set (s.filterAttack, 0.0f);
            set (s.filterDecay, 0.15f);
            set (s.filterSustain, 20.0f);
            set (s.ampDecay, 0.3f);
            set (s.ampSustain, 50.0f);
            set (s.ampRelease, 0.05f);
            set (s.masterLevel, -5.0f);
            break;

        case 22: // Flauta sintética
            s.voiceModeValue = 1;
            set (s.legato, 50.0f);
            osc (0)->waveShapeValue = (int) sine;
            osc (1)->waveShapeValue = (int) triangle;
            set (osc (1)->tune, 12.0f);
            set (osc (1)->level, -14.0f);
            osc (2)->waveShapeValue = (int) noise;
            set (osc (2)->level, -30.0f);
            set (s.ampAttack, 0.06f);
            set (s.ampSustain, 100.0f);
            set (s.ampRelease, 0.15f);
            s.chorusOnValue = true;
            s.reverbOnValue = true;
            set (s.reverbMix, 0.2f);
            break;

        case 23: // Riser de ruído
            osc (0)->waveShapeValue = (int) noise;
            osc (1)->waveShapeValue = (int) saw;
            set (osc (1)->tune, -12.0f);
            set (osc (1)->level, -10.0f);
            s.filterTypeValue = 3;     // band-pass, opening up
            set (s.filterFreq, 70.0f);
            set (s.filterResonance, 30.0f);
            set (s.filterAmount, 0.8f);
            set (s.filterAttack, 3.0f);
            set (s.filterSustain, 100.0f);
            set (s.ampAttack, 1.0f);
            set (s.ampSustain, 100.0f);
            set (s.ampRelease, 1.0f);
            s.reverbOnValue = true;
            set (s.reverbMix, 0.4f);
            set (s.masterLevel, -8.0f);
            break;

        case 24: // Pad de vidro
            osc (0)->waveShapeValue = (int) sine;
            osc (0)->voicesValue = 3;
            set (osc (0)->detune, 0.1f);
            osc (1)->waveShapeValue = (int) square;
            set (osc (1)->tune, 19.0f);
            set (osc (1)->level, -18.0f);
            set (s.ampAttack, 0.5f);
            set (s.ampSustain, 90.0f);
            set (s.ampRelease, 1.5f);
            s.chorusOnValue = true;
            s.delayOnValue = true;
            set (s.delayMix, 0.25f);
            s.reverbOnValue = true;
            set (s.reverbMix, 0.4f);
            break;

        case 25: // Synth anos 80
            osc (0)->waveShapeValue = (int) saw;
            osc (0)->voicesValue = 2;
            set (osc (0)->detune, 0.1f);
            osc (1)->waveShapeValue = (int) square;
            set (osc (1)->tune, -12.0f);
            set (osc (1)->level, -6.0f);
            s.filterTypeValue = 1;
            set (s.filterFreq, 92.0f);
            set (s.filterAmount, 0.3f);
            set (s.filterDecay, 0.5f);
            set (s.filterSustain, 60.0f);
            set (s.ampSustain, 85.0f);
            set (s.ampRelease, 0.3f);
            s.chorusOnValue = true;
            s.reverbOnValue = true;
            set (s.reverbMix, 0.25f);
            set (s.masterLevel, -10.0f);
            break;

        default: break;
    }
}
}
