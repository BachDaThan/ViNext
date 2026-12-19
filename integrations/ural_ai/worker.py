"""Optional ViNext sidecar entry point; never imports the Ural-AI application."""
import os
from pathlib import Path
import signal
import threading

from app import Worker  # This directory contains the ViNext bundle, not Ural app.py.


def main():
    os.nice(10)
    for destination, source in {'GH_TOKEN': 'VINEXT_WORKER_GH_TOKEN',
                                'HF_TOKEN': 'VINEXT_WORKER_HF_TOKEN',
                                'PROOFGRID_SEED': 'VINEXT_WORKER_SEED'}.items():
        os.environ[destination] = os.environ.pop(source, '')
    for name, value in {'WORKER_ID': '1', 'WORKER_ROLE': 'fast',
                        'STATE_DIR': '/tmp/vinext-ural-worker', 'CYCLE_REST_MS': '300000'}.items():
        os.environ.setdefault(name, value)
    # Ural deployment uses its own model adapter, not GGUF/llama.cpp.
    for name in ('OMNI_BITNET_CLI', 'OMNI_BITNET_GGUF', 'VINEXT_MODEL_BUCKET_MOUNT', 'OMNI_PROPOSAL_BRIDGE'):
        os.environ.pop(name, None)
    if os.environ.get('VINEXT_URAL_GEMINI_KEY', '').strip() or os.environ.get('VINEXT_URAL_SHARED_AI') == '1':
        os.environ['OMNI_PROPOSAL_BRIDGE'] = str(Path(__file__).resolve().with_name('propose.py'))
    worker = Worker(port=17860)
    thread = threading.Thread(target=worker.run, daemon=True)
    exit_event = threading.Event()
    for sig in (signal.SIGTERM, signal.SIGINT):
        signal.signal(sig, lambda *_: exit_event.set())
    thread.start()
    while thread.is_alive() and not exit_event.wait(0.5):
        pass
    worker.stop()
    return int(not exit_event.is_set() and worker.state in {'startup_failed', 'worker_failed'})


if __name__ == '__main__':
    raise SystemExit(main())
