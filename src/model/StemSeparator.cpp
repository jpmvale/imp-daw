#include "StemSeparator.h"
#include "Project.h"
#include "AudioToMidi.h"
#include "AudioClips.h"
#include <atomic>
#include <thread>

namespace imp::StemSeparator
{
namespace
{
    struct Cancelled {};

    bool writeWav (const juce::File& f, const juce::AudioBuffer<float>& b, double rate)
    {
        f.deleteFile();
        std::unique_ptr<juce::OutputStream> out (f.createOutputStream());
        if (out == nullptr) return false;
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (out.get(), rate, (unsigned int) b.getNumChannels(), 24, {}, 0));
        if (w == nullptr) return false;
        out.release();
        return w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }

    juce::AudioBuffer<float> resample (const juce::AudioBuffer<float>& in, double from, double to)
    {
        if (std::abs (from - to) < 0.5 || in.getNumSamples() == 0)
            return in;
        const double ratio = from / to;
        const int n = (int) std::ceil (in.getNumSamples() / ratio);
        juce::AudioBuffer<float> out (in.getNumChannels(), n);
        for (int c = 0; c < in.getNumChannels(); ++c)
        {
            juce::WindowedSincInterpolator interp;
            // Pad the end so the interpolator has samples to read for the last outputs
            std::vector<float> src ((size_t) in.getNumSamples() + 512, 0.0f);
            std::copy (in.getReadPointer (c), in.getReadPointer (c) + in.getNumSamples(), src.begin());
            interp.process (ratio, src.data(), out.getWritePointer (c), n);
        }
        return out;
    }

    int defaultThreads()
    {
        const int cores = (int) std::thread::hardware_concurrency();
        return juce::jlimit (1, 4, cores > 2 ? cores - 1 : 1);
    }
}

juce::String stemName (int stem)
{
    switch (stem)
    {
        case drums:  return "Bateria";
        case bass:   return "Baixo";
        case other:  return "Outros";
        case vocals: return "Voz";
        default:     return "Stem " + juce::String (stem + 1);
    }
}

juce::String modelFileName()   { return "ggml-model-htdemucs-4s-f16.bin"; }
juce::URL modelUrl()           { return juce::URL ("https://huggingface.co/datasets/Retrobear/demucs.cpp/resolve/main/" + modelFileName()); }

juce::File modelFile()
{
    auto env = juce::SystemStats::getEnvironmentVariable ("IMP_DEMUCS_MODEL", {});
    if (env.isNotEmpty())
        return juce::File::getCurrentWorkingDirectory().getChildFile (env);   // relative paths work too
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
        .getChildFile ("Imp").getChildFile ("Modelos").getChildFile (modelFileName());
}

bool isModelInstalled (const juce::File& f)
{
    return f.existsAsFile() && f.getSize() > 10 * 1024 * 1024 && impdemucs::looksLikeModel (f.getFullPathName().toStdString());
}

bool downloadModel (const Progress& progress, juce::String* error)
{
    auto fail = [error] (const juce::String& why) { if (error != nullptr) *error = why; return false; };
    auto dest = modelFile();
    if (! dest.getParentDirectory().createDirectory())
        return fail (juce::String::fromUTF8 ("Não deu para criar a pasta do modelo."));
    auto part = dest.getSiblingFile (dest.getFileName() + ".baixando");
    part.deleteFile();

    int status = 0;
    auto stream = modelUrl().createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                                    .withConnectionTimeoutMs (20000)
                                                    .withNumRedirectsToFollow (8)
                                                    .withStatusCode (&status));
    if (stream == nullptr || (status != 0 && status != 200))
        return fail (juce::String::fromUTF8 ("Não deu para baixar o modelo (sem internet?)."));

    const auto total = stream->getTotalLength();
    {
        std::unique_ptr<juce::FileOutputStream> out (part.createOutputStream());
        if (out == nullptr)
            return fail (juce::String::fromUTF8 ("Não deu para gravar o modelo."));
        juce::HeapBlock<char> buffer (1 << 16);
        juce::int64 done = 0;
        for (;;)
        {
            const int n = stream->read (buffer, 1 << 16);
            if (n < 0) return fail (juce::String::fromUTF8 ("A conexão caiu no meio do download."));
            if (n == 0) break;
            if (! out->write (buffer, (size_t) n))
                return fail (juce::String::fromUTF8 ("Não deu para gravar o modelo (disco cheio?)."));
            done += n;
            const float p = total > 0 ? (float) ((double) done / (double) total) : 0.0f;
            if (progress && ! progress (juce::jlimit (0.0f, 1.0f, p)))
            {
                out.reset();
                part.deleteFile();
                return fail ("Download cancelado.");
            }
        }
        out->flush();
        if (total > 0 && done != total)
            return fail (juce::String::fromUTF8 ("O download veio incompleto."));
    }
    if (! isModelInstalled (part))
    {
        part.deleteFile();
        return fail (juce::String::fromUTF8 ("O arquivo baixado não é o modelo esperado."));
    }
    dest.deleteFile();
    if (! part.moveFileTo (dest))
        return fail (juce::String::fromUTF8 ("Não deu para guardar o modelo."));
    return true;
}

//==============================================================================
std::vector<Piece> planPieces (int numSamples, int threads, double sampleRate)
{
    const int minPiece = (int) (10.0 * sampleRate);
    const int count = juce::jlimit (1, std::max (1, threads), numSamples / std::max (1, minPiece));
    std::vector<Piece> pieces;
    for (int i = 0; i < count; ++i)
        pieces.push_back ({ (int) ((juce::int64) numSamples * i / count), (int) ((juce::int64) numSamples * (i + 1) / count) });
    return pieces;
}

std::vector<juce::AudioBuffer<float>> separateInPieces (const juce::AudioBuffer<float>& audio, int threads,
                                                        const Separate& separate, const Progress& progress, juce::String* error)
{
    const int n = audio.getNumSamples();
    const auto pieces = planPieces (n, threads);
    const int overlap = (int) (1.0 * modelRate);
    const int count = (int) pieces.size();

    std::vector<std::vector<juce::AudioBuffer<float>>> results ((size_t) count);
    std::vector<std::atomic<float>> done ((size_t) count);
    std::atomic<bool> cancel { false };
    std::vector<juce::String> errors ((size_t) count);
    std::vector<int> from ((size_t) count), to ((size_t) count);

    std::vector<std::thread> workers;
    for (int i = 0; i < count; ++i)
    {
        done[(size_t) i] = 0.0f;
        from[(size_t) i] = i == 0 ? 0 : pieces[(size_t) i].start - overlap;
        to[(size_t) i] = i == count - 1 ? n : pieces[(size_t) i].end + overlap;
        workers.emplace_back ([&, i]
        {
            try
            {
                const int a = from[(size_t) i], len = to[(size_t) i] - a;
                juce::AudioBuffer<float> part (2, len);
                for (int c = 0; c < 2; ++c)
                    part.copyFrom (c, 0, audio, std::min (c, audio.getNumChannels() - 1), a, len);
                auto out = separate (part, [&, i] (float p)
                {
                    done[(size_t) i] = p;
                    if (cancel.load()) throw Cancelled();
                });
                if ((int) out.size() < numStems || out[0].getNumSamples() != len)
                    errors[(size_t) i] = juce::String::fromUTF8 ("O modelo devolveu um resultado inesperado.");
                results[(size_t) i] = std::move (out);
                done[(size_t) i] = 1.0f;
            }
            catch (Cancelled&) {}
            catch (std::exception& e) { errors[(size_t) i] = e.what(); cancel = true; }
            catch (...) { errors[(size_t) i] = "erro desconhecido"; cancel = true; }
        });
    }

    // Report progress from the calling thread while the pieces run
    for (;;)
    {
        bool running = false;
        float sum = 0.0f;
        for (int i = 0; i < count; ++i) { sum += done[(size_t) i]; running = running || done[(size_t) i] < 1.0f; }
        const bool anyError = std::any_of (errors.begin(), errors.end(), [] (auto& e) { return e.isNotEmpty(); });
        if (! running || anyError || cancel) break;
        if (progress && ! progress (sum / (float) count)) { cancel = true; break; }
        std::this_thread::sleep_for (std::chrono::milliseconds (100));
    }
    for (auto& w : workers) w.join();

    for (auto& e : errors)
        if (e.isNotEmpty()) { if (error != nullptr) *error = e; return {}; }
    if (cancel) { if (error != nullptr) *error = "Cancelado."; return {}; }

    // Join: each piece fades out over the 2 s it shares with the next one, which fades in
    std::vector<juce::AudioBuffer<float>> stems;
    for (int s = 0; s < numStems; ++s)
    {
        juce::AudioBuffer<float> b (2, n);
        b.clear();
        stems.push_back (std::move (b));
    }
    for (int i = 0; i < count; ++i)
    {
        const int a = from[(size_t) i], b = to[(size_t) i];
        const int fadeInEnd = i == 0 ? a : a + 2 * overlap;
        const int fadeOutStart = i == count - 1 ? b : b - 2 * overlap;
        for (int t = a; t < b; ++t)
        {
            float w = 1.0f;
            if (t < fadeInEnd) w = (float) (t - a + 0.5) / (float) (fadeInEnd - a);
            else if (t >= fadeOutStart) w = (float) (b - t - 0.5) / (float) (b - fadeOutStart);
            for (int s = 0; s < numStems; ++s)
                for (int c = 0; c < 2; ++c)
                    stems[(size_t) s].getWritePointer (c)[t] += w * results[(size_t) i][(size_t) s].getSample (c, t - a);
        }
    }
    if (progress) progress (1.0f);
    return stems;
}

//==============================================================================
bool Demucs::load (const juce::File& f, juce::String* error)
{
    std::string why;
    model = impdemucs::load (f.getFullPathName().toStdString(), why);
    if (model == nullptr && error != nullptr)
        *error = juce::String::fromUTF8 ("Não deu para abrir o modelo de separação: ") + juce::String (why);
    return model != nullptr;
}

Separate Demucs::separator() const
{
    auto* m = model.get();
    return [m] (const juce::AudioBuffer<float>& audio, const std::function<void (float)>& progress)
    {
        std::vector<juce::AudioBuffer<float>> stems;
        if (m == nullptr) return stems;
        std::vector<std::vector<float>> out;
        impdemucs::separate (*m, audio.getReadPointer (0), audio.getReadPointer (std::min (1, audio.getNumChannels() - 1)),
                             audio.getNumSamples(), out, progress);
        const int sources = impdemucs::numSources (*m);
        for (int s = 0; s < std::min (sources, (int) numStems); ++s)
        {
            juce::AudioBuffer<float> b (2, audio.getNumSamples());
            for (int c = 0; c < 2; ++c)
                b.copyFrom (c, 0, out[(size_t) (s * 2 + c)].data(), audio.getNumSamples());
            stems.push_back (std::move (b));
        }
        return stems;
    };
}

std::vector<juce::AudioBuffer<float>> Demucs::separate (const juce::AudioBuffer<float>& audio, const Progress& progress,
                                                        juce::String* error, int threads)
{
    if (! isLoaded())
    {
        if (error != nullptr) *error = juce::String::fromUTF8 ("O modelo de separação não está carregado.");
        return {};
    }
    return separateInPieces (audio, threads > 0 ? threads : defaultThreads(), separator(), progress, error);
}

//==============================================================================
bool prepare (Project& project, te::WaveAudioClip& clip, Job& job, juce::String* error)
{
    auto fail = [error] (const juce::String& why) { if (error != nullptr) *error = why; return false; };
    if (! clip.getSourceFileReference().getFile().existsAsFile())
        return fail (juce::String::fromUTF8 ("O arquivo de áudio do clipe não foi encontrado."));
    job.name = clip.getName();
    job.start = clip.getPosition().getStart();
    if (! AudioToMidi::renderClip (clip, job.audio, job.sampleRate, false) || job.audio.getMagnitude (0, job.audio.getNumSamples()) < 1.0e-4f)
        return fail (juce::String::fromUTF8 ("O clipe está em silêncio."));
    if (job.audio.getNumSamples() < (int) (0.5 * job.sampleRate))
        return fail (juce::String::fromUTF8 ("O clipe é curto demais para separar (menos de meio segundo)."));
    job.folder = project.getAudioFolder().getChildFile (juce::File::createLegalFileName (clip.getName()) + " - stems").getNonexistentSibling (false);
    return true;
}

bool run (Job& job, const Separate& separate, const Progress& progress, juce::String* error, int threads)
{
    auto fail = [error] (const juce::String& why) { if (error != nullptr) *error = why; return false; };
    auto audio = resample (job.audio, job.sampleRate, modelRate);
    if (audio.getNumChannels() == 1)
    {
        juce::AudioBuffer<float> stereo (2, audio.getNumSamples());
        stereo.copyFrom (0, 0, audio, 0, 0, audio.getNumSamples());
        stereo.copyFrom (1, 0, audio, 0, 0, audio.getNumSamples());
        audio = std::move (stereo);
    }
    auto stems = separateInPieces (audio, threads > 0 ? threads : defaultThreads(), separate, progress, error);
    if (stems.empty())
        return false;
    if (! job.folder.createDirectory())
        return fail (juce::String::fromUTF8 ("Não deu para criar a pasta dos stems."));

    job.files.clear();
    job.stems.clear();
    // Vocals first: it is what people separate for most
    for (int s : { (int) vocals, (int) drums, (int) bass, (int) other })
    {
        auto& b = stems[(size_t) s];
        if (b.getMagnitude (0, b.getNumSamples()) < 0.003f)   // about -50 dB: nothing there
            continue;
        auto f = job.folder.getChildFile (stemName (s) + ".wav");
        if (! writeWav (f, b, modelRate))
            return fail (juce::String::fromUTF8 ("Não deu para gravar os stems."));
        job.files.add (f);
        job.stems.add (s);
    }
    if (job.files.isEmpty())
        return fail (juce::String::fromUTF8 ("A separação não achou som em nenhum stem."));
    return true;
}

juce::Array<te::AudioTrack*> addTracks (Project& project, te::WaveAudioClip& clip, const Job& job)
{
    juce::Array<te::AudioTrack*> tracks;
    // The stems were rendered as the clip sounds now, so they line up sample for sample.
    // If the clip followed the tempo, the stems follow it from the tempo they were rendered at.
    const bool followed = AudioClips::isFollowingTempo (clip);
    const double renderedBpm = clip.edit.tempoSequence.getBpmAt (job.start);
    for (int i = 0; i < job.files.size(); ++i)
    {
        auto t = project.addAudioTrack (job.name + " - " + stemName (job.stems[i]));
        if (t == nullptr) continue;
        auto stem = project.importAudio (*t, job.files[i], job.start);
        if (stem == nullptr)
        {
            project.deleteTrack (*t);
            continue;
        }
        AudioClips::setFollowTempo (*stem, false);
        if (followed)
            AudioClips::setFollowTempo (*stem, true, renderedBpm);
        tracks.add (t);
    }
    if (tracks.isEmpty())
        return tracks;
    project.createGroup (tracks, job.name + " (stems)");
    clip.setMuted (true);   // the stems play it now
    return tracks;
}
}
