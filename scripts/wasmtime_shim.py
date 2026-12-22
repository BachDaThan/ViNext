#!/usr/bin/env python3
"""Minimal `wasmtime run <file.wasm> [args...]` CLI backed by wasmtime-py.

Installed at /tmp/tools/wasmtime by scripts/provision_tools.sh so the
v10 gates can execute WASM for real in sandboxes without the native
wasmtime CLI. Exit codes mirror wasmtime: 0 ok, 1 trap/runtime error,
66 usage.
"""
import sys


def main(argv):
    if len(argv) < 3 or argv[1] != "run":
        print("usage: wasmtime run <file.wasm> [args...]", file=sys.stderr)
        return 66
    path = argv[2]
    wasi_args = argv[3:]
    try:
        from wasmtime import Engine, Store, Module, Linker, WasiConfig
        engine = Engine()
        store = Store(engine)
        wasi = WasiConfig()
        wasi.argv = wasi_args
        wasi.stdout_file = None          # inherit
        wasi.stderr_file = None
        store.set_wasi(wasi)
        linker = Linker(engine)
        linker.define_wasi()
        module = Module.from_file(engine, path)
        instance = linker.instantiate(store, module)
        start = instance.exports(store).get("_start")
        if start is not None:
            start(store)
        else:
            run = (instance.exports(store).get("main")
                   or instance.exports(store).get("run"))
            if run is None:
                print("module has no _start/main/run export",
                      file=sys.stderr)
                return 1
            run(store)
        return 0
    except Exception as exc:              # trap / link error
        print(f"wasmtime: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
