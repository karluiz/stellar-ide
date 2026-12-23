#!/bin/sh
# Sets up Stellar's voice once: a Python environment of its own and the speech model, kept under
# Stellar's data folder ($XDG_DATA_HOME/stellar/live, about 3.5 GB with the GPU libraries and the speech models; the ear's model is fetched the first time it listens). Needs uv
# (https://docs.astral.sh/uv) or python3 with venv. Run again to repair or update it.
set -e
here=$(cd "$(dirname "$0")" && pwd)
home=${XDG_DATA_HOME:-$HOME/.local/share}/stellar/live
mkdir -p "$home/models"
if command -v uv >/dev/null 2>&1; then
    [ -x "$home/venv/bin/python" ] || uv venv -q --python 3.12 "$home/venv"
    install() { uv pip install -q --python "$home/venv/bin/python" "$@"; }
else
    [ -x "$home/venv/bin/python" ] || python3 -m venv "$home/venv"
    install() { "$home/venv/bin/python" -m pip install -q "$@"; }
fi
echo "Installing the voice (Kokoro) and the ear (faster-whisper)…"
install kokoro-onnx soundfile numpy faster-whisper
# With an NVIDIA GPU the voice starts a sentence in a tenth of a second; without one it speaks on the CPU.
if command -v nvidia-smi >/dev/null 2>&1 && [ "${STELLAR_LIVE_DEVICE:-gpu}" = gpu ]; then
    echo "Installing the GPU libraries…"
    install onnxruntime-gpu nvidia-cudnn-cu12 nvidia-cublas-cu12 nvidia-cuda-runtime-cu12 nvidia-cufft-cu12 nvidia-curand-cu12 nvidia-cuda-nvrtc-cu12
fi
base=https://github.com/thewh1teagle/kokoro-onnx/releases/download/model-files-v1.0
for file in kokoro-v1.0.onnx voices-v1.0.bin; do
    [ -s "$home/models/$file" ] || { echo "Fetching $file…"; curl -fL --progress-bar -o "$home/models/$file.part" "$base/$file" && mv "$home/models/$file.part" "$home/models/$file"; }
done
cp "$here/voice.py" "$home/voice.py"
# The program Stellar starts: the environment's Python with the GPU libraries where it finds them.
cat > "$home/voice" <<LAUNCH
#!/bin/sh
home=\$(cd "\$(dirname "\$0")" && pwd)
libs=\$(find "\$home/venv/lib" -type d -path "*/nvidia/*/lib" 2>/dev/null | tr '\n' ':')
LD_LIBRARY_PATH="\$libs\$LD_LIBRARY_PATH" STELLAR_LIVE_MODELS="\$home/models" exec "\$home/venv/bin/python" "\$home/voice.py" "\$@"
LAUNCH
chmod +x "$home/voice"
echo "Stellar's voice is ready in $home"
