"""Space 2: supervise the shared ViNext daemon behind a read-only Gradio UI."""
import atexit
import json
import os
from pathlib import Path
import signal
import subprocess
import threading
from urllib.request import ProxyHandler, build_opener

# Startup compatibility marker only; no UI or worker call requests a GPU.
try:
    import spaces
except ImportError:
    spaces = None

if spaces is not None:
    @spaces.GPU
    def zero_gpu_compatibility_marker() -> None:
        """Register at startup; deliberately not called by the UI."""


ROOT = Path(__file__).resolve().parent
TARGETS = ('genesis_stage0', 'genesis_compiler', 'evolve_engine', 'proofgrid_node',
           'world_sim', 'soph_host', 'vinext_omega')
LOCAL_HTTP = build_opener(ProxyHandler({}))


class Worker:
    def __init__(self, root=ROOT, port=17860):
        self.root = root
        self.port = port
        self.process = None
        self.state = 'building'
        self.exit_code = None
        self.stopping = threading.Event()
        self.lock = threading.Lock()

    def run(self):
        env = os.environ.copy()
        # Fixed loopback listener; Gradio owns the public port.
        env.update(HOST='127.0.0.1', PORT=str(self.port), BIN_DIR=str(self.root / 'build'),
                   CUDA_VISIBLE_DEVICES='-1', NVIDIA_VISIBLE_DEVICES='-1')
        for name, value in {'WORKER_ID': '1', 'WORKER_ROLE': 'balanced', 'STATE_DIR': '/tmp/vinext-space2',
                            'FUZZ_CASES': '250', 'STANDALONE_CASES': '10', 'STOKE_ITERS': '12000',
                            'NOVELTY_STEPS': '6000', 'WORLD_EPISODES': '72'}.items():
            if not env.get(name, '').strip():
                env[name] = value
        # Build without service credentials; only the daemon needs those.
        build_env = {k: v for k, v in env.items() if k in {'PATH', 'HOME', 'TMPDIR', 'LANG', 'LC_ALL'}}
        try:
            subprocess.run(['make', '-j2', *(f'build/{target}' for target in TARGETS)],
                           cwd=self.root, env=build_env, check=True, timeout=300)
            if env.get('VINEXT_MODEL_BUCKET_MOUNT', '').strip() and not (
                env.get('OMNI_BITNET_CLI') and env.get('OMNI_BITNET_GGUF')
            ):
                try:
                    from cortex_setup import prepare
                    self.state = 'preparing_local_model'
                    env['OMNI_BITNET_CLI'], env['OMNI_BITNET_GGUF'] = prepare(self.root, env, build_env)
                except Exception as exc:
                    # Hub/network exceptions can contain URLs; never expose their text.
                    print(f'[space2] Cortex setup failed ({type(exc).__name__}); using C11 proposals', flush=True)
            with self.lock:
                if self.stopping.is_set():
                    return
                self.process = subprocess.Popen(['node', 'hf_space/daemon.mjs'], cwd=self.root,
                                                env=env, start_new_session=True)
                self.state = 'starting'
            self.exit_code = self.process.wait()
            self.state = 'stopped' if self.exit_code == 0 else 'worker_failed'
        except (OSError, subprocess.SubprocessError) as exc:
            self.state = 'startup_failed'
            print(f'[space2] {self.state}: {type(exc).__name__}', flush=True)

    def stop(self):
        self.stopping.set()
        with self.lock:
            process = self.process
        if process and process.poll() is None:
            try:
                os.killpg(process.pid, signal.SIGTERM)
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                os.killpg(process.pid, signal.SIGKILL)
                process.wait()
            except ProcessLookupError:
                pass

    def status(self):
        if self.state == 'starting':
            try:
                with LOCAL_HTTP.open(f'http://127.0.0.1:{self.port}/api/status', timeout=1) as response:
                    raw = response.read(131073)
                if len(raw) <= 131072:
                    return json.loads(raw)
            except (OSError, ValueError):
                pass
        return {'state': self.state, 'exit_code': self.exit_code}


def main():
    import gradio as gr

    worker = Worker()
    atexit.register(worker.stop)
    threading.Thread(target=worker.run, name='vinext-worker', daemon=True).start()
    with gr.Blocks(title='ViNext — Space 2') as ui:
        gr.Markdown('# ViNext — Space 2\nAutonomous CPU worker. This dashboard is read-only.')
        output = gr.JSON(label='Worker status')
        gr.Button('Refresh').click(worker.status, outputs=output, queue=False)
        ui.load(worker.status, outputs=output, queue=False)
        gr.Timer(10).tick(worker.status, outputs=output, queue=False)
    try:
        ui.launch()
    finally:
        worker.stop()


if __name__ == '__main__':
    main()
