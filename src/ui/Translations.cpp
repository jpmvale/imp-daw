#include "ui/Translations.h"

namespace imp
{
void installTranslations()
{
    static const char* pairs[][2] =
    {
        // Plugins
        { "4-Band Equaliser", "Equalizador" },
        { "Compressor/Limiter", "Compressor" },
        { "Reverb", "Reverb simples" },
        { "Pitch Shifter", "Pitch shift" },
        { "Low/High-Pass Filter", "Filtro" },
        // Equaliser
        { "Low-shelf freq", "Graves freq" },
        { "Low-shelf gain", "Graves ganho" },
        { "Low-shelf Q", "Graves Q" },
        { "Mid freq 1", "Médio 1 freq" },
        { "Mid gain 1", "Médio 1 ganho" },
        { "Mid Q 1", "Médio 1 Q" },
        { "Mid freq 2", "Médio 2 freq" },
        { "Mid gain 2", "Médio 2 ganho" },
        { "Mid Q 2", "Médio 2 Q" },
        { "High-shelf freq", "Agudos freq" },
        { "High-shelf gain", "Agudos ganho" },
        { "High-shelf Q", "Agudos Q" },
        // Compressor, delay, reverb, filters, pitch
        { "Threshold", "Limiar" },
        { "Ratio", "Razão" },
        { "Attack", "Ataque" },
        { "Release", "Soltura" },
        { "Output gain", "Ganho de saída" },
        { "Sidechain gain", "Ganho sidechain" },
        { "Sidechain Trigger", "Disparo sidechain" },
        { "Feedback", "Realimentação" },
        { "Mix proportion", "Mistura" },
        { "Mix", "Mistura" },
        { "Room Size", "Tamanho" },
        { "Damping", "Abafar" },
        { "Wet Level", "Molhado" },
        { "Dry Level", "Seco" },
        { "Width", "Largura" },
        { "Freeze", "Congelar" },
        { "Frequency", "Frequência" },
        { "Semitones", "Semitons" },
        { "Depth", "Profundidade" },
        { "Rate", "Velocidade" },
        { "Phase", "Fase" },
        { "Speed", "Velocidade" },
        { "Spread", "Abertura" },
        { "Level", "Nível" },
        { "Gain", "Ganho" },
        { "Pan", "Pan" },
        { "Low Cut", "Corte graves" },
        { "High Cut", "Corte agudos" },
        // 4OSC
        { "Amp Attack", "Amp ataque" },
        { "Amp Decay", "Amp decaimento" },
        { "Amp Sustain", "Amp sustentação" },
        { "Amp Release", "Amp soltura" },
        { "Amp Velocity", "Amp velocity" },
        { "Filter Attack", "Filtro ataque" },
        { "Filter Decay", "Filtro decaimento" },
        { "Filter Sustain", "Filtro sustentação" },
        { "Filter Release", "Filtro soltura" },
        { "Filter Freq", "Filtro freq" },
        { "Filter Resonance", "Ressonância" },
        { "Filter Amount", "Filtro quantidade" },
        { "Filter Key", "Filtro teclado" },
        { "Filter Velocity", "Filtro velocity" },
        { "Mod Attack", "Mod ataque" },
        { "Mod Decay", "Mod decaimento" },
        { "Mod Sustain", "Mod sustentação" },
        { "Mod Release", "Mod soltura" },
        { "Distortion", "Distorção" },
        { "Tune", "Afinação" },
        { "Fine Tune", "Afinação fina" },
        { "Detune", "Desafinar" },
        { "Pulse Width", "Largura de pulso" },
        { "Size", "Tamanho" },
    };

    juce::String text ("language: Portuguese\n");
    for (auto& p : pairs)
        text << "\"" << p[0] << "\" = \"" << juce::String::fromUTF8 (p[1]) << "\"\n";
    juce::LocalisedStrings::setCurrentMappings (new juce::LocalisedStrings (text, false));
}
}
