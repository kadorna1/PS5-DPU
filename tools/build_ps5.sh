#!/usr/bin/env bash
set -euo pipefail

project_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
sdk_dir="${PS5_PAYLOAD_SDK:-/opt/ps5-payload-sdk}"
if [[ ! -x "${sdk_dir}/bin/prospero-clang" && -x /opt/ps5-payload-sdk/bin/prospero-clang ]]; then
    sdk_dir=/opt/ps5-payload-sdk
fi
sdl_revision="ee4c47dc0d617b3bc8f35108f9956baf228a1322"
sdl_source="${PS5_SDL_SOURCE:-${project_root}/build/sdl-source}"
sdl_build="${PS5_SDL_BUILD:-${project_root}/build/sdl-build}"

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

if [[ ! -f "${sdl_build}/libSDL2.a" ]]; then
    if [[ ! -d "${sdl_source}/.git" ]]; then
        mkdir -p "${sdl_source}"
        git -C "${sdl_source}" init -q
        git -C "${sdl_source}" remote add origin https://github.com/ps5-payload-dev/SDL.git
        git -C "${sdl_source}" fetch --depth 1 origin "${sdl_revision}"
        git -C "${sdl_source}" checkout -q FETCH_HEAD
    fi
    cmake -S "${sdl_source}" -B "${sdl_build}" \
        -DCMAKE_TOOLCHAIN_FILE="${sdk_dir}/toolchain/prospero.cmake" \
        -DCMAKE_BUILD_TYPE=Release -DSDL_TEST=OFF -DSDL_SHARED=OFF -DSDL_STATIC=ON
    cmake --build "${sdl_build}" -j "${BUILD_JOBS:-4}"
fi

cd "${project_root}"
"${sdk_dir}/bin/prospero-clang" -O2 -Wall -Wextra -std=c11 -D_DEFAULT_SOURCE \
    -I"${sdl_build}/include" -I"${sdl_build}/include/SDL2" \
    -I"${sdl_build}/include-config-release/SDL2" \
    src/main.c src/dpu.c src/firmware.c src/sha256.c \
    "${sdl_build}/libSDL2.a" \
    -lSceSystemService -lSceUserService -lScePad -lSceAudioOut \
    -lSceVideoOut -lSceKeyboard -lSceImeDialog -o PS5-DPU.elf
printf 'Built %s\n' "${project_root}/PS5-DPU.elf"
