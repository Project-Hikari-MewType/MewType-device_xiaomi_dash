#!/usr/bin/env bash
# Build the raw (unsigned) dtbo.img for dash straight from the kernel source
# with Kleaf, and drop it into <workspace>/out/ (next to this module).
#
# Usage:
#   ./build-dtbo.sh [flavor]        # flavor: user (default), userdebug, eng
#   FLAVOR=userdebug ./build-dtbo.sh
#   OUT_DIR=/tmp/dtbo ./build-dtbo.sh
#
# The result is the exact image the kernel emits (156063 B, dtbo header +
# dash.dtbo entry, no AVB footer) - the bootloader only accepts this variant.

set -euo pipefail

MODULE_DIR="$(cd -- "$(dirname -- "$(readlink -f -- "${BASH_SOURCE[0]}")")" && pwd)"
KERNEL_DIR="$(cd -- "$MODULE_DIR/.." && pwd)"
BUILD_TOP="$(cd -- "$KERNEL_DIR/../../.." && pwd)"
MODULE="${MODULE:-$(basename "$MODULE_DIR")}"
FLAVOR="${1:-${FLAVOR:-user}}"
case "$FLAVOR" in
    user|userdebug|eng) ;;
    *) echo "unknown flavor '$FLAVOR' (use user|userdebug|eng)" >&2; exit 1 ;;
esac
KERNEL_VERSION="${KERNEL_VERSION:-6.6}"
OUT_DIR="${OUT_DIR:-$KERNEL_DIR/out}"
ROM_BAZEL_OUT="$BUILD_TOP/out/target/product/dash/obj/KERNEL_BAZEL_OUT"
BAZEL_OUT="${BAZEL_OUT:-$([ -d "$ROM_BAZEL_OUT" ] && echo "$ROM_BAZEL_OUT" || echo "$KERNEL_DIR/out/bazel/output_user_root")}"
JOBS="${JOBS:-$(nproc)}"

TARGET="//$MODULE:mgk_64_k66_kernel_images.${FLAVOR}_dtbo"

mkdir -p "$OUT_DIR"

# Kleaf needs the repo list so its WORKSPACE can see every kernel project.
MANIFEST="$OUT_DIR/manifest.xml"
(cd "$BUILD_TOP" && python3 vendor/rr/build/tools/kernel_kleaf_manifest.py "$KERNEL_VERSION") > "$MANIFEST"

cd "$KERNEL_DIR"
./tools/bazel \
    --output_user_root="$BAZEL_OUT" \
    --output_root="$BAZEL_OUT" \
    build \
    --experimental_convenience_symlinks=ignore \
    --cpu=arm64 \
    --repo_manifest "$KERNEL_DIR:$MANIFEST" \
    --config=stamp \
    --jobs="$JOBS" \
    "$TARGET"

DTBO_SRC="$KERNEL_DIR/bazel-bin/$MODULE/mgk_64_k66_kernel_images.${FLAVOR}_dtbo/dtbo.img"
if [ ! -f "$DTBO_SRC" ]; then
    echo "error: $DTBO_SRC not produced" >&2
    exit 1
fi

cp -f "$DTBO_SRC" "$OUT_DIR/dtbo.img"
echo "raw dtbo: $OUT_DIR/dtbo.img ($(stat -c%s "$OUT_DIR/dtbo.img") bytes)"
