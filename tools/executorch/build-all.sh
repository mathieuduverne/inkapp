#!/bin/sh
# Everything "make package ML=executorch" needs, from nothing: the programs
# (.pte) of the recogniser and of the reader of text, then the runtime with
# the operators they use. The release workflow runs it; docs/executorch.md
# explains the steps.
#
#   tools/executorch/build-all.sh OUT_DIR
#
# Makes OUT_DIR/pte (with the licences), OUT_DIR/executorch (sources) and OUT_DIR/et (runtime).
# Needs: cmake, ninja, git, and Python 3.12 with requirements.txt.
set -e
cd "$(dirname "$0")/../.."
HERE=$PWD
mkdir -p "$1/pte"
OUT=$(cd "$1" && pwd)
PY=${PYTHON:-python3}
EXECUTORCH=98f16d5

for m in math text; do $PY tools/executorch/convert_seq.py core/models/$m.seq "$OUT/pte/$m.pte"; done
$PY tools/executorch/convert_line.py core/models/reader.pt "$OUT/pte/reader.pte"

if [ ! -d "$OUT/executorch/.git" ]; then
	git clone --filter=blob:none --no-checkout https://github.com/pytorch/executorch.git "$OUT/executorch"
	git -C "$OUT/executorch" checkout -q "$EXECUTORCH"
	git -C "$OUT/executorch" submodule update --init --recursive --depth 1 --jobs 4
fi

# The licences of what ends up in the app and its models: they travel with it
{
	echo "Math Lab and the Playground contain ExecuTorch and the libraries below. In the"
	echo "package handwriting, reader.pte is made from PP-OCRv6 (PaddlePaddle, Apache 2.0)"
	echo "and may not be sold; see LICENSES.md."
	cd "$OUT/executorch"
	for l in LICENSE backends/xnnpack/third-party/XNNPACK/LICENSE backends/xnnpack/third-party/pthreadpool/LICENSE \
		backends/xnnpack/third-party/cpuinfo/LICENSE backends/xnnpack/third-party/FP16/LICENSE \
		backends/xnnpack/third-party/FXdiv/LICENSE third-party/flatbuffers/LICENSE third-party/flatcc/LICENSE; do
		printf '\n==== %s\n\n' "$l"
		cat "$l"
	done
} > "$OUT/pte/LICENSES-executorch.txt"
cd "$HERE"

tools/executorch/build-runtime.sh "$OUT/executorch" "$OUT/et" "$OUT/pte/math.pte" "$OUT/pte/reader.pte"
