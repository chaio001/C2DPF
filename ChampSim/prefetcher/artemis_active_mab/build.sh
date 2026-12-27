#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
PYTHONHASHSEED=0 python3 config.sh --no-compile-all-modules --join chain prefetcher/artemis_active_mab/configs/*.json
make -j"${1:-4}" bin/1C.ddr{0800,1600,3200,4800}.llc-artemis-active-mab
