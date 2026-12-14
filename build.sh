#!/usr/bin/env bash
set -euo pipefail

export DEVKITPRO="${DEVKITPRO:-/opt/devkitpro}"
export DEVKITPPC="${DEVKITPPC:-/opt/devkitpro/devkitPPC}"
export PATH="${DEVKITPPC}/bin:/opt/devkitpro/tools/bin:${PATH}"

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "${SCRIPT_DIR}"

if [ ! -f "deps/wups/lib/libwups.a" ]; then
    if [ ! -d "deps/WiiUPluginSystem" ]; then
        mkdir -p deps
        git clone --depth 1 https://github.com/wiiu-env/WiiUPluginSystem.git deps/WiiUPluginSystem
    fi
    make -C deps/WiiUPluginSystem -j4
    mkdir -p deps/wups
    cp -r deps/WiiUPluginSystem/include deps/WiiUPluginSystem/lib deps/WiiUPluginSystem/share deps/wups/
fi

make -j4
