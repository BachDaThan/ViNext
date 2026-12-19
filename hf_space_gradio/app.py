"""Space 2: bounded, CPU-only ViNext runs behind a Gradio UI."""
import json
import os
from pathlib import Path
import subprocess
import threading

# Match the Spaces startup convention without routing AEON through ZeroGPU.
# No UI event calls this marker. CPU-only local installs need no spaces module.
try:
    import spaces
except ImportError:
    spaces = None

if spaces is not None:
    @spaces.GPU
    def zero_gpu_compatibility_marker() -> None:
        """Register at startup; deliberately not called by the UI."""


ROOT = Path(__file__).resolve().parent
LOCK = threading.Lock()


def run_curriculum(seed: int) -> dict:
    if isinstance(seed, bool) or not isinstance(seed, int) or not 0 <= seed <= 0xFFFFFF:
        raise ValueError('Seed must be an integer from 0 to 16777215.')
    # Reserve the high byte for Space 2, consistent with WORKER_ID=1.
    actual_seed = (1 << 24) | seed
    binary = ROOT / 'build' / 'evolve_engine'
    env = {**os.environ, 'LC_ALL': 'C', 'CUDA_VISIBLE_DEVICES': '-1', 'NVIDIA_VISIBLE_DEVICES': '-1'}
    with LOCK:
        subprocess.run(['make', 'build/evolve_engine'], cwd=ROOT, env=env,
                       check=True, timeout=90, capture_output=True)
        result = subprocess.run([str(binary), '--dynamic-curriculum', '--aeon', '--seed', str(actual_seed)],
                                cwd=ROOT, env=env, check=True, timeout=45, capture_output=True)
    report = json.loads(result.stdout)
    if report.get('format') != 'ViNext-Dynamic-Curriculum' or report.get('version') != 2:
        raise ValueError('Unsupported ViNext report.')
    return {'worker_id': 1, 'seed': actual_seed, 'compute': 'CPU', 'report': report}


def main() -> None:
    import gradio as gr

    def run(seed):
        try:
            return run_curriculum(seed)
        except (TypeError, ValueError) as exc:
            raise gr.Error(str(exc)) from exc
        except (OSError, subprocess.SubprocessError) as exc:
            print(f'ViNext execution failure: {type(exc).__name__}', flush=True)
            raise gr.Error('ViNext could not build or complete; check Space logs.') from exc

    ui = gr.Interface(fn=run, inputs=gr.Number(value=42, precision=0, label='Seed (24 bits)'),
                      outputs=gr.JSON(label='ViNext report'), title='ViNext — Space 2',
                      description='Run a bounded AEON curriculum on CPU. No GPU or credentials are used.')
    ui.queue(max_size=8, default_concurrency_limit=1).launch()


if __name__ == '__main__':
    main()
