# demucs.cpp (vendored)

Inference of the Demucs v4 hybrid transformer (htdemucs) in C++ with Eigen, used by Imp to
separate stems. Copied from https://github.com/sevagh/demucs.cpp (MIT, see LICENSE), commit
4edae497a114de1ccb17ac9b4a2b8fc0144714d7, folder `src/`.

Imp changes:
- `model_load.cpp`: opens the model with a UTF-8 path on Windows.

The model weights are not in the repository: the app downloads `ggml-model-htdemucs-4s-f16.bin`
from https://huggingface.co/datasets/Retrobear/demucs.cpp the first time stems are separated.
