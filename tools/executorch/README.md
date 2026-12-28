# tools/executorch: build the optional ExecuTorch backend

How it fits in the app, and the measurements on the device: [docs/executorch.md](../../docs/executorch.md).

| File | What it does |
|---|---|
| `convert_seq.py` | Turns a `.seq` model (`core/models/`) into an ExecuTorch program (`.pte`) with one method per length bucket (64, 128, 256, 512 points). It stops unless PyTorch, the exported program and the ExecuTorch runtime all reproduce the model's golden output. |
| `build-runtime.sh` | Builds the ExecuTorch runtime and its XNNPACK backend as static libraries with the app's toolchain (Zig, musl, ARMv7), keeping only the operators the given `.pte` uses. |
| `zig-cc-wrapper.sh` | Used by `build-runtime.sh`: translates XNNPACK's `-march=` flags into `-mcpu=` names that `zig cc` accepts. |
| `executorch-musl-assert.patch` | Applied by `build-runtime.sh` when needed: ExecuTorch declares `__assert_fail` with glibc's signature, which musl's `<assert.h>` rejects. |
