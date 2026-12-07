// Imp's door into demucs.cpp: plain types only, so the app never sees Eigen (which is
// compiled here with its own flags).
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace impdemucs
{
    struct Model;
    struct ModelDeleter { void operator() (Model*) const; };
    using ModelPtr = std::unique_ptr<Model, ModelDeleter>;

    /** Loads a ggml htdemucs model (path in UTF-8). Returns nullptr and sets error on failure. */
    ModelPtr load (const std::string& path, std::string& error);

    /** 4 (drums, bass, other, vocals) or 6 (+ guitar, piano). */
    int numSources (const Model&);

    /** Separates stereo audio at 44.1 kHz. out gets numSources * 2 channels of numSamples
        (source 0 left, source 0 right, source 1 left...). progress (0..1) may throw to cancel. */
    void separate (const Model&, const float* left, const float* right, int numSamples,
                   std::vector<std::vector<float>>& out, const std::function<void (float)>& progress);

    /** True if the file starts like a model this code can load. */
    bool looksLikeModel (const std::string& path);
}
