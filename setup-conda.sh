#!/usr/bin/env bash
set -euo pipefail

ENV_NAME="${CONDA_ENV_NAME:-mychampsim}"

if ! command -v conda >/dev/null 2>&1; then
  echo "Conda was not found. Install Miniforge or Miniconda first." >&2
  exit 1
fi

conda create -y -n "$ENV_NAME" \
  -c conda-forge \
  python=3.10.22 \
  gcc_linux-64=11.4.0 \
  gxx_linux-64=11.4.0 \
  make=4.3 \
  cmake=3.31.8 \
  ninja=1.13.2

echo "Environment '$ENV_NAME' is ready. Activate it with: conda activate $ENV_NAME"
