#!/usr/bin/env bash
# Reproducible X64 build of the vendored TouchI2cDxe DXE driver.
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
BUILD_ROOT="${BUILD_ROOT:-${SCRIPT_DIR}/build}"
EDK2_DIR="${BUILD_ROOT}/edk2"
EDK2_COMMIT="0f3867fa6ef0553e26c42f7d71ff6bdb98429742"
MODULE_DIR="MdeModulePkg/VisorHidI2cDxe"
BUILD_TYPE="${BUILD_TYPE:-RELEASE}"

for tool in git make gcc python3 iasl nasm; do
    command -v "$tool" >/dev/null 2>&1 || {
        printf 'Missing build dependency: %s\n' "$tool" >&2
        exit 1
    }
done

mkdir -p "$BUILD_ROOT"
if [ ! -d "$EDK2_DIR/.git" ]; then
    mkdir -p "$EDK2_DIR"
    git -C "$EDK2_DIR" init
    git -C "$EDK2_DIR" remote add origin https://github.com/tianocore/edk2.git
fi

printf '[1/5] Fetching pinned EDK2 revision...\n'
git -C "$EDK2_DIR" fetch --depth 1 origin "$EDK2_COMMIT"
git -C "$EDK2_DIR" checkout --detach FETCH_HEAD
git -C "$EDK2_DIR" submodule update --init --depth 1

printf '[2/5] Building EDK2 BaseTools...\n'
if [ ! -f "$EDK2_DIR/BaseTools/Source/C/bin/GenFw" ]; then
    make -C "$EDK2_DIR/BaseTools" -j"$(nproc)" \
        CC="gcc -std=gnu17" BUILD_OPTFLAGS="-O2 -Wno-error"
fi

printf '[3/5] Preparing EDK2 workspace...\n'
cd "$EDK2_DIR"
export WORKSPACE="$EDK2_DIR"
export PACKAGES_PATH="$EDK2_DIR"
export PYTHON_COMMAND="$(command -v python3)"
set +u
source edksetup.sh
set -u

printf '[4/5] Registering driver sources...\n'
rm -rf "$EDK2_DIR/$MODULE_DIR"
mkdir -p "$EDK2_DIR/$MODULE_DIR"
cp -a "$SCRIPT_DIR/src" "$EDK2_DIR/$MODULE_DIR/"
if ! grep -q "$MODULE_DIR/src/TouchI2cDxe.inf" \
    "$EDK2_DIR/MdeModulePkg/MdeModulePkg.dsc"; then
    sed -i "/^\[Components\]/a \\  $MODULE_DIR/src/TouchI2cDxe.inf" \
        "$EDK2_DIR/MdeModulePkg/MdeModulePkg.dsc"
fi

printf '[5/5] Building TouchI2cDxe (%s X64)...\n' "$BUILD_TYPE"
build -a X64 -t GCC5 -b "$BUILD_TYPE" \
    -p MdeModulePkg/MdeModulePkg.dsc \
    -m "$MODULE_DIR/src/TouchI2cDxe.inf"

SOURCE_EFI="$EDK2_DIR/Build/MdeModule/${BUILD_TYPE}_GCC5/X64/TouchI2cDxe.efi"
test -s "$SOURCE_EFI" || {
    printf 'Build completed without the expected EFI image: %s\n' "$SOURCE_EFI" >&2
    exit 1
}
mkdir -p "$SCRIPT_DIR/output"
install -m 0644 "$SOURCE_EFI" "$SCRIPT_DIR/output/TouchI2cDxe.efi"
printf 'Built: %s\n' "$SCRIPT_DIR/output/TouchI2cDxe.efi"
