#!/usr/bin/env bash
set -euo pipefail
project_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
fixture="$(mktemp -d)"
trap 'rm -rf -- "${fixture}"' EXIT
mkdir -p "${fixture}/settings" "${fixture}/data"
cc -Wall -Wextra -Werror -std=c11 -D_DEFAULT_SOURCE \
    -DDPU_SYSTEM_SETTINGS="\"${fixture}/settings\"" \
    -DDPU_DATA_DIR="\"${fixture}/data\"" \
    -DDPU_SFLASH_DEVICE="\"${fixture}/sflash0\"" \
    -I"${project_root}/src" \
    "${project_root}/tests/core_test.c" \
    "${project_root}/src/dpu.c" "${project_root}/src/sha256.c" \
    -o "${fixture}/core_test"
"${fixture}/core_test"
