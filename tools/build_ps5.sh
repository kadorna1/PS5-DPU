#!/usr/bin/env bash
set -euo pipefail

project_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
sdk_dir="${PS5_PAYLOAD_SDK:-/opt/ps5-payload-sdk}"
if [[ ! -x "${sdk_dir}/bin/prospero-clang" && -x /opt/ps5-payload-sdk/bin/prospero-clang ]]; then
    sdk_dir=/opt/ps5-payload-sdk
fi
if [[ -n "${LLVM_CONFIG:-}" ]]; then
    llvm_config_path="$(readlink -f "$(command -v "${LLVM_CONFIG}")")"
    if [[ "$(basename "${llvm_config_path}")" == launcher &&
          -x "$(dirname "${llvm_config_path}")/bin/llvm-config" ]]; then
        llvm_config_path="$(dirname "${llvm_config_path}")/bin/llvm-config"
    fi
    export LLVM_CONFIG="${llvm_config_path}"
fi
llvm_bin_dir="$("${sdk_dir}/bin/prospero-llvm-config" --bindir)"
llvm_lib_dir="$(dirname "${llvm_bin_dir}")/lib"
export LD_LIBRARY_PATH="${llvm_lib_dir}${LD_LIBRARY_PATH:+:${LD_LIBRARY_PATH}}"

cd "${project_root}"
"${sdk_dir}/bin/prospero-clang" -O2 -Wall -Wextra -std=c11 -D_DEFAULT_SOURCE \
    src/web_server.c src/title.c src/dpu.c src/firmware.c src/sha256.c \
    -lSceSystemService -lSceUserService -lSceAppInstUtil \
    -o PS5-DPU.elf
printf 'Built %s\n' "${project_root}/PS5-DPU.elf"
