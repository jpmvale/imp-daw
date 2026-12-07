#include "imp_demucs.h"
#include "model.hpp"
#include <cstdio>
#include <filesystem>

namespace impdemucs
{
struct Model { demucscpp::demucs_model m; };

void ModelDeleter::operator() (Model* m) const { delete m; }

static FILE* openUtf8 (const std::string& path)
{
#ifdef _WIN32
    return _wfopen (std::filesystem::u8path (path).wstring().c_str(), L"rb");
#else
    return std::fopen (path.c_str(), "rb");
#endif
}

bool looksLikeModel (const std::string& path)
{
    FILE* f = openUtf8 (path);
    if (f == nullptr) return false;
    uint32_t magic = 0;
    const bool ok = std::fread (&magic, sizeof (magic), 1, f) == 1 && (magic == 0x646d6334 || magic == 0x646d6336);
    std::fclose (f);
    return ok;
}

ModelPtr load (const std::string& path, std::string& error)
{
    if (! looksLikeModel (path)) { error = "not a Demucs model"; return nullptr; }
    ModelPtr model (new Model());
    if (! demucscpp::load_demucs_model (path, &model->m)) { error = "could not load the model"; return nullptr; }
    return model;
}

int numSources (const Model& model) { return model.m.is_4sources ? 4 : 6; }

void separate (const Model& model, const float* left, const float* right, int numSamples,
               std::vector<std::vector<float>>& out, const std::function<void (float)>& progress)
{
    Eigen::MatrixXf audio (2, numSamples);
    for (int i = 0; i < numSamples; ++i) { audio (0, i) = left[i]; audio (1, i) = right[i]; }
    demucscpp::ProgressCallback cb = [&progress] (float p, const std::string&) { if (progress) progress (p); };
    Eigen::Tensor3dXf result = demucscpp::demucs_inference (model.m, audio, cb);
    const int sources = numSources (model);
    out.assign ((size_t) sources * 2, std::vector<float> ((size_t) numSamples, 0.0f));
    for (int s = 0; s < sources; ++s)
        for (int c = 0; c < 2; ++c)
        {
            auto& dest = out[(size_t) (s * 2 + c)];
            for (int i = 0; i < numSamples; ++i) dest[(size_t) i] = result (s, c, i);
        }
}
}
