// The manual window and the guided tutorials of the Ajuda menu
#include "ui/MainComponent.h"
#include "model/Language.h"

namespace imp
{
namespace
{
    int countTracks (Project& p, TrackKind kind)
    {
        int n = 0;
        for (auto* t : p.getTracks())
            n += getTrackKind (*t) == kind ? 1 : 0;
        return n;
    }

    /** Steps switched on in the drum tracks' clips. */
    int countSteps (Project& p)
    {
        int n = 0;
        for (auto* t : p.getTracks())
            for (auto* c : t->getClips())
                if (auto s = dynamic_cast<te::StepClip*> (c))
                {
                    auto pattern = s->getPattern (0);
                    for (int ch = 0; ch < s->getChannels().size(); ++ch)
                        for (int st = 0; st < pattern.getNumNotes(); ++st)
                            n += pattern.getNote (ch, st) ? 1 : 0;
                }
        return n;
    }

    int countMidiClips (Project& p)
    {
        int n = 0;
        for (auto* t : p.getTracks())
            if (getTrackKind (*t) == TrackKind::instrument)
                for (auto* c : t->getClips())
                    n += dynamic_cast<te::MidiClip*> (c) != nullptr ? 1 : 0;
        return n;
    }

    int countNotes (Project& p)
    {
        int n = 0;
        for (auto* t : p.getTracks())
            if (getTrackKind (*t) == TrackKind::instrument)
                for (auto* c : t->getClips())
                    if (auto m = dynamic_cast<te::MidiClip*> (c))
                        n += m->getSequence().getNotes().size();
        return n;
    }

    int countAudioClips (Project& p)
    {
        int n = 0;
        for (auto* t : p.getTracks())
            for (auto* c : t->getClips())
                n += dynamic_cast<te::WaveAudioClip*> (c) != nullptr ? 1 : 0;
        return n;
    }
}

std::vector<Tutorial> MainComponent::getTutorials()
{
    // Each step waits for something new: the count when the step begins (its condition's
    // first call) must grow
    auto grows = [] (std::function<int()> count, int by)
    {
        auto baseline = std::make_shared<int> (-1);
        return [count, by, baseline]
        {
            const int n = count();
            if (*baseline < 0)
                *baseline = n;
            return n >= *baseline + by;
        };
    };
    auto byId = [this] (const char* id) { return [this, id]() -> juce::Component* { return findComponentById (*this, id); }; };
    auto tab = [this] (int index) { return [this, index]() -> juce::Component* { return tabs != nullptr ? tabs->getTabbedButtonBar().getTabButton (index) : nullptr; }; };
    auto onTab = [this] (int index) { return [this, index] { return tabs != nullptr && tabs->getCurrentTabIndex() == index; }; };
    auto playing = [this] { return project.getTransport().isPlaying(); };
    auto& p = project;

    std::vector<Tutorial> list;
    list.push_back ({ "beat", "Sua primeira batida"_t, "Uma faixa de bateria, passos no step sequencer e o Play"_t, {
        { "Clique em **+ Faixa** e escolha **Bateria (step sequencer)**."_t, byId ("addTrack"),
          grows ([&p] { return countTracks (p, TrackKind::drums); }, 1) },
        { "Abra o **Step sequencer**: clique na aba ou aperte **2**."_t, tab (stepSeqTab), onTab (stepSeqTab) },
        { "Clique nos quadrados para ligar os passos. Experimente o bumbo nos passos 1, 5, 9 e 13 e a caixa no 5 e no 13."_t,
          byId ("stepSequencer"), grows ([&p] { return countSteps (p); }, 4) },
        { "Aperte **Play** (ou a barra de espaço) para ouvir."_t, byId ("play"), playing },
        { "Mude o **BPM**: arraste o número para cima ou para baixo."_t, byId ("bpm"),
          [&p, baseline = std::make_shared<double> (-1.0)]
          {
              const double bpm = p.getEdit().tempoSequence.getBpmAt (te::TimePosition());
              if (*baseline < 0.0)
                  *baseline = bpm;
              return std::abs (bpm - *baseline) >= 1.0;
          } },
        { "Pronto! Em **Batidas** há ritmos prontos e em **Groove**, swing. O manual (F1) explica o resto."_t, byId ("drumPatterns"), nullptr },
    } });

    list.push_back ({ "melody", "Uma melodia no piano roll"_t, "Uma faixa de instrumento, um clipe, notas e um preset"_t, {
        { "Clique em **+ Faixa** e escolha **Instrumento (sintetizador)**."_t, byId ("addTrack"),
          grows ([&p] { return countTracks (p, TrackKind::instrument); }, 1) },
        { "Na linha do tempo, dê um **clique duplo** na faixa nova para criar um clipe."_t, byId ("lanes"),
          grows ([&p] { return countMidiClips (p); }, 1) },
        { "Abra o **Piano roll**: clique na aba ou aperte **1**."_t, tab (pianoRollTab), onTab (pianoRollTab) },
        { "Clique na grade para criar notas; arraste a borda direita para alongar. Faça pelo menos 4 notas."_t, byId ("noteGrid"),
          grows ([&p] { return countNotes (p); }, 4) },
        { "Aperte **Play** (ou a barra de espaço) para ouvir."_t, byId ("play"), playing },
        { "Troque o som: abra a aba **Instrumento e efeitos** e escolha um preset."_t, tab (devicesTab), onTab (devicesTab) },
        { "Pronto! No piano roll, **Acordes** traz progressões prontas e **Ferramentas** gera ideias de melodia."_t, nullptr, nullptr },
    } });

    list.push_back ({ "library", "Um loop da biblioteca"_t, "Buscar, ouvir e arrastar um loop que segue o andamento"_t, {
        { "Abra o **Navegador** (tecla **B**) e a aba **Biblioteca**."_t, byId ("libraryTab"),
          [this] { return browser != nullptr && browserVisible && browser->isShowingLibrary(); } },
        { "Escreva **loop** na busca."_t, byId ("librarySearch"),
          [this] { return browser != nullptr && browser->libraryView->searchBox.getText().containsIgnoreCase ("loop"); } },
        { "Clique num loop da lista para ouvir."_t, byId ("libraryList"), [this] { return browser != nullptr && browser->isPreviewPlaying(); } },
        { "Arraste o loop para a linha do tempo, abaixo das faixas."_t, byId ("lanes"), grows ([&p] { return countAudioClips (p); }, 1) },
        { "Aperte **Play**: o loop segue o BPM da música, sem mudar o tom."_t, byId ("play"), playing },
        { "Pronto! Em **+ Pasta**, os seus sons também entram na biblioteca."_t, nullptr, nullptr },
    } });

    list.push_back ({ "mix", "Mixar e exportar"_t, "Mixer, Masterizar e Exportar"_t, {
        { "Abra o **Mixer**: clique na aba ou aperte **4**."_t, tab (mixerTab), onTab (mixerTab) },
        { "Com a música tocando, ajuste o **volume** e o **pan** de cada faixa. Os medidores não devem chegar ao vermelho."_t, byId ("mixer"), nullptr },
        { "Abra a aba **Master** (tecla **7**)."_t, tab (masterTab), onTab (masterTab) },
        { "Clique em **Masterizar** e escolha a meta (Spotify, Apple Music, clube...)."_t, byId ("masterize"), nullptr },
        { "Pronto! Exporte em **Arquivo > Exportar** (Cmd/Ctrl + E): WAV, MP3, stems ou MIDI."_t, nullptr, nullptr },
    } });
    return list;
}

void MainComponent::startTutorial (const juce::String& id)
{
    hideWelcome();
    tutorial = nullptr;
    for (auto& t : getTutorials())
        if (t.id == id)
        {
            tutorial = std::make_unique<TutorialOverlay> (std::move (t));
            break;
        }
    if (tutorial == nullptr)
        return;
    if (manualWindow != nullptr)
        manualWindow->setVisible (false);
    addAndMakeVisible (*tutorial);
    tutorial->setBounds (getLocalBounds());
    tutorial->toFront (false);
    tutorial->onClose = [safe = juce::Component::SafePointer<MainComponent> (this)]
    {
        juce::MessageManager::callAsync ([safe]
        {
            if (safe != nullptr)
                safe->tutorial = nullptr;
        });
    };
}

void MainComponent::showManual()
{
    if (manualWindow == nullptr)
    {
        std::vector<TutorialInfo> infos;
        for (auto& t : getTutorials())
            infos.push_back ({ t.id, t.title, t.description });
        manualWindow = std::make_unique<ManualWindow> (std::move (infos));
        manualWindow->getView().onStartTutorial = [this] (const juce::String& id) { startTutorial (id); };
    }
    manualWindow->setVisible (true);
    manualWindow->toFront (true);
}

void MainComponent::showAssistant()
{
    if (assistant == nullptr)
        assistant = std::make_unique<Assistant> (project, [this] { return browser != nullptr ? browser->getLibrary() : nullptr; });
    if (assistantWindow == nullptr)
    {
        assistantWindow = std::make_unique<AssistantWindow> (*assistant);
        // Beside the song, on the right of the Imp's window
        auto area = getScreenBounds();
        const int w = 440, h = std::min (680, std::max (420, area.getHeight() - 40));
        assistantWindow->setBounds (std::max (0, area.getRight() - w - 16), area.getY() + 20, w, h);
    }
    assistantWindow->setVisible (true);
    assistantWindow->toFront (true);
    assistantWindow->getView().input.grabKeyboardFocus();
}
}
