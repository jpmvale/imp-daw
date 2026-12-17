#pragma once
#include <JuceHeader.h>
#include "model/PluginGuard.h"
#include "model/CpuUsage.h"
#include "model/Language.h"

namespace imp
{
    namespace te = tracktion;

    /** Runs Tracktion's background jobs (rendering, etc.) on a worker thread while
        keeping the message loop alive, so it works both in the app and headless. */
    struct EngineBehaviour : public te::UIBehaviour
    {
        void runTaskWithProgressBar (te::ThreadPoolJobWithProgress& task) override
        {
            struct Runner : public juce::Thread
            {
                explicit Runner (te::ThreadPoolJobWithProgress& t) : juce::Thread (t.getJobName()), job (t) { startThread(); }
                ~Runner() override { job.signalJobShouldExit(); waitForThreadToExit (10000); }
                void run() override
                {
                    while (! threadShouldExit())
                        if (job.runJob() == juce::ThreadPoolJob::jobHasFinished)
                            break;
                }
                te::ThreadPoolJobWithProgress& job;
            };

            Runner runner (task);

            while (runner.isThreadRunning())
                if (! juce::MessageManager::getInstance()->runDispatchLoopUntil (10))
                    break;
        }

        void showWarningMessage (const juce::String& message) override
        {
            // Creating a group adds its volume plugin to a folder: that is how a group is made, not news
            if (message == TRANS ("Converted to submix track"))
                return;

            if (headless)
                std::cerr << "Aviso: "_t << message << std::endl;
            else
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Imp", message);
        }

        bool headless = false;
    };

    /** Engine-wide limits: the master bus holds the limiter, meters and the mastering
        chain, more than Tracktion's default of 4 plugins. */
    struct ImpEngineSettings : public te::EngineBehaviour
    {
        te::EditLimits getEditLimits() override
        {
            te::EditLimits l;
            l.maxNumMasterPlugins = 16;
            l.maxPluginsOnTrack = 24;
            return l;
        }

        /** Power saving plays on half the cores. */
        int getNumberOfCPUsToUseForAudio() override
        {
            return PowerSaving::numAudioThreads (juce::SystemStats::getNumCpus());
        }

        /** A plugin that crashed Imp while loading stays off; safe mode loads none. */
        bool shouldLoadPlugin (te::ExternalPlugin& p) override
        {
            if (! p.edit.shouldLoadPlugins())
                return false;
            return PluginGuard::shouldLoad (p.getIdentifierString(), p.getName());
        }

        /** Recordings of a project that was never saved go to Imp's audio folder (Tracktion
            would otherwise write them into the current working directory). Saved projects
            record next to their file. */
        juce::File getDefaultFolderForAudioRecordings (te::Edit&) override
        {
            auto dir = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                           .getChildFile ("Imp").getChildFile ("Audio");
            dir.createDirectory();
            return dir;
        }

        /** Scanning runs in a separate process, so a plugin that crashes while being scanned
            doesn't close Imp (Main.cpp starts that process). */
        bool canScanPluginsOutOfProcess() override   { return true; }

        /** Every input channel on its own (a microphone on input 1 records in mono, centred)
            and also in stereo pairs (a keyboard or mixer on 1 + 2). Outputs in stereo pairs. */
        bool isDescriptionOfWaveDevicesSupported() override   { return true; }

        void describeWaveDevices (std::vector<te::WaveDeviceDescription>& out, juce::AudioIODevice& device, bool isInput) override
        {
            const int numChannels = (isInput ? device.getInputChannelNames() : device.getOutputChannelNames()).size();
            if (isInput)
                for (int i = 0; i < numChannels; ++i)
                    out.push_back (te::WaveDeviceDescription::withNumChannels ({}, (uint32_t) i, 1, true));

            for (int i = 0; i < numChannels; i += 2)
                if (! isInput || i + 1 < numChannels)
                    out.push_back (te::WaveDeviceDescription::withNumChannels ({}, (uint32_t) i, i + 1 < numChannels ? 2u : 1u, true));
        }
    };
}
