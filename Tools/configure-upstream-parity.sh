#!/usr/bin/env bash
set -euo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
tier="${NATAMBIO_PARITY_TIER:-smoke}"

cmake -S "${repo_root}" -B "${repo_root}/build/upstream-parity" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PROJECT_NatAmbioVST3_INCLUDE="${repo_root}/Tests/UpstreamOracle/ParityProjectInclude.cmake" \
  -DNATAMBIO_BUILD_TESTS=ON \
  -DNATAMBIO_BUILD_VERIFICATION_DRIVER=ON \
  -DNATAMBIO_BUILD_VST3=OFF \
  -DNATAMBIO_BUILD_UPSTREAM_ORACLE=ON \
  -DNATAMBIO_PARITY_TIER="${tier}"

cmake --build "${repo_root}/build/upstream-parity" --parallel
ctest --test-dir "${repo_root}/build/upstream-parity" \
  --output-on-failure -L upstream-parity
