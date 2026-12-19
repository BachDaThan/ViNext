"""Optional CPU Cortex provisioning. Only GGUF data is persisted in the bucket."""
import os
from pathlib import Path
import subprocess
import tempfile

TAG = 'b6500'
COMMIT = 'a7a98e0fffed794396b3fbad4dcdbbc184963645'
MODEL_REPO = 'Qwen/Qwen2.5-Coder-0.5B-Instruct-GGUF'
MODEL_REVISION = 'ebb2015119c907b064c512bf053e945850b5875f'
MODEL_FILE = 'qwen2.5-coder-0.5b-instruct-q4_k_m.gguf'


def is_gguf(path):
    try:
        with path.open('rb') as model:
            return model.read(4) == b'GGUF' and path.stat().st_size > 1024 * 1024
    except OSError:
        return False


def build_cli(root, build_env):
    output = root / 'build' / f'llama-cpu-{TAG}'
    binary = output / 'bin' / 'llama-cli'
    if binary.is_file() and os.access(binary, os.X_OK):
        return binary
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='llama-cpu-', dir=output.parent) as temporary:
        source = Path(temporary) / 'src'
        build = Path(temporary) / 'build'
        subprocess.run(['git', 'clone', '--quiet', '--depth', '1', '--branch', TAG,
                        'https://github.com/ggml-org/llama.cpp.git', str(source)],
                       env=build_env, check=True, timeout=90)
        revision = subprocess.check_output(['git', '-C', str(source), 'rev-parse', 'HEAD'],
                                           env=build_env, timeout=10, text=True).strip()
        if revision != COMMIT:
            raise ValueError('Unexpected llama.cpp revision')
        subprocess.run(['cmake', '-S', str(source), '-B', str(build), '-DCMAKE_BUILD_TYPE=Release',
                        '-DBUILD_SHARED_LIBS=OFF', '-DGGML_CUDA=OFF', '-DGGML_NATIVE=OFF',
                        '-DLLAMA_CURL=OFF', '-DLLAMA_BUILD_TESTS=OFF', '-DLLAMA_BUILD_SERVER=OFF'],
                       env=build_env, check=True, timeout=60)
        subprocess.run(['cmake', '--build', str(build), '--target', 'llama-cli', '--parallel', '2'],
                       env=build_env, check=True, timeout=600)
        output.mkdir(exist_ok=True)
        os.replace(build / 'bin', output / 'bin')
    return binary


def prepare(root, env, build_env):
    mount = Path(env.get('VINEXT_MODEL_BUCKET_MOUNT', '').strip())
    if not mount.is_absolute() or not mount.is_dir() or not os.path.ismount(mount):
        raise ValueError('VINEXT_MODEL_BUCKET_MOUNT must point to an attached bucket mount')
    # Revision-specific directory avoids treating a different checkpoint as a cache hit.
    destination = mount / 'models' / 'vinext-cortex' / MODEL_REVISION
    model = destination / MODEL_FILE
    if not is_gguf(model):
        from huggingface_hub import hf_hub_download
        hf_hub_download(repo_id=MODEL_REPO, filename=MODEL_FILE, revision=MODEL_REVISION,
                        local_dir=destination, token=env.get('HF_TOKEN') or False)
        if not is_gguf(model):
            raise ValueError('Downloaded file is not a readable GGUF')
    binary = build_cli(root, build_env)
    return str(binary), str(model)
