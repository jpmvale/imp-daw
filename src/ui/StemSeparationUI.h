#pragma once
#include <JuceHeader.h>
#include "model/Project.h"
#include "model/StemSeparator.h"
#include "ui/AppState.h"
#include "ui/Strings.h"
#include "model/Language.h"

namespace imp::StemSeparationUI
{
    /** Separates an audio clip into stems on a background thread, behind a progress window
        that can cancel. Downloads the model first if it is missing. Deletes itself. */
    class Task : private juce::ThreadWithProgressWindow
    {
    public:
        static void start (AppState& state, te::WaveAudioClip::Ptr clip, StemSeparator::Job job)
        {
            (new Task (state, std::move (clip), std::move (job)))->launchThread();
        }

    private:
        Task (AppState& s, te::WaveAudioClip::Ptr c, StemSeparator::Job j)
            : juce::ThreadWithProgressWindow ("Separar stems (IA)"_t, true, true, 30000, "Cancelar"_t),
              state (s), clip (std::move (c)), edit (&clip->edit), job (std::move (j))
        {
            setStatusMessage ("Preparando..."_t);
        }

        void run() override
        {
            namespace SS = StemSeparator;
            auto keepGoing = [this] (float p) { setProgress (p); return ! threadShouldExit(); };

            if (! SS::isModelInstalled())
            {
                setStatusMessage ("Baixando o modelo de IA ("_t + juce::String (SS::modelMegabytes) + " MB, só desta vez)..."_t);
                if (! SS::downloadModel (keepGoing, &error))
                    return;
            }

            setProgress (-1.0);
            setStatusMessage ("Carregando o modelo de IA..."_t);
            SS::Demucs demucs;
            if (! demucs.load (SS::modelFile(), &error) || threadShouldExit())
                return;

            setProgress (0.0);
            const double seconds = job.audio.getNumSamples() / job.sampleRate;
            setStatusMessage ("Separando voz, bateria, baixo e o resto de "_t + juce::String (juce::roundToInt (seconds))
                              + " s de áudio. Pode levar alguns minutos."_t);
            ok = SS::run (job, demucs.separator(), keepGoing, &error);
        }

        void threadComplete (bool cancelled) override
        {
            if (cancelled)
            {
                job.folder.deleteRecursively();   // half-written stems are no use
            }
            else if (! ok)
            {
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Separar stems (IA)"_t,
                                                        error.isNotEmpty() ? error : "A separação não deu certo."_t);
            }
            else if (&state.edit() != edit || clip->getTrack() == nullptr || ! clip->state.getParent().isValid())
            {
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Separar stems (IA)"_t,
                                                        "O clipe não está mais no projeto. Os stems ficaram em:\n"_t
                                                            + job.folder.getFullPathName());
            }
            else
            {
                state.edit().getUndoManager().beginNewTransaction();
                auto tracks = StemSeparator::addTracks (state.project, *clip, job);
                if (! tracks.isEmpty())
                    state.selectTrack (tracks.getFirst());
            }
            delete this;
        }

        AppState& state;
        te::WaveAudioClip::Ptr clip;
        te::Edit* edit;
        StemSeparator::Job job;
        juce::String error;
        bool ok = false;
    };

    /** The clip menu's "Separar stems (IA)": asks before the first download, then runs the task. */
    inline void separate (AppState& state, te::WaveAudioClip::Ptr clip)
    {
        auto go = [&state, clip]
        {
            StemSeparator::Job job;
            juce::String why;
            if (state.edit().getTransport().isPlaying())
                state.edit().getTransport().stop (false, false);
            if (! StemSeparator::prepare (state.project, *clip, job, &why))
            {
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Separar stems (IA)"_t, why);
                return;
            }
            Task::start (state, clip, std::move (job));
        };

        if (StemSeparator::isModelInstalled())
        {
            go();
            return;
        }

        auto options = juce::MessageBoxOptions()
                           .withIconType (juce::MessageBoxIconType::QuestionIcon)
                           .withTitle ("Separar stems (IA)"_t)
                           .withMessage ("A separação usa o Demucs, uma rede neural que roda no seu computador, sem enviar "
                                         "a música para lugar nenhum. O modelo tem "_t
                                         + juce::String (StemSeparator::modelMegabytes)
                                         + " MB e é baixado uma vez, da internet (Hugging Face).\n\nBaixar agora?"_t)
                           .withButton ("Baixar e separar"_t, 1)
                           .withButton ("Cancelar"_t, 0);
        juce::AlertWindow::showAsync (options, [go] (int result) { if (result == 1) go(); });
    }
}
