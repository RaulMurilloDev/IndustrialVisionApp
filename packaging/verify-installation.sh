#!/usr/bin/env bash
set -euo pipefail
export LC_ALL=C

root=${1:-}
private="$root/opt/industrialvision"
plugins="$root/usr/lib/aarch64-linux-gnu/qt6/plugins"
fail() { printf 'IndustrialVision verification: %s\n' "$*" >&2; exit 1; }

required=(
    "$private/bin/industrialvision_app"
    "$private/bin/qt.conf"
    "$private/libexec/raspberrypi_ipa_proxy"
    "$private/share/libpisp/backend_default_config.json"
    "$plugins/platforms/libqxcb.so"
    "$plugins/platforms/libqwayland-generic.so"
    "$plugins/platforms/libqoffscreen.so"
    "$plugins/imageformats/libqjpeg.so"
)
for pipeline in vc4 pisp; do
    required+=(
        "$private/lib/ipa/ipa_rpi_$pipeline.so"
        "$private/lib/ipa/ipa_rpi_$pipeline.so.sign"
        "$private/share/libcamera/ipa/rpi/$pipeline/imx477.json"
    )
done
for file in "${required[@]}"; do
    [[ -s $file ]] || fail "Missing $file"
done
export LD_LIBRARY_PATH="$private/lib"
shopt -s nullglob
for binary in "$private/bin/industrialvision_app" "$private/lib/"*.so.* \
              "$private/lib/ipa/"*.so "$private/libexec/"*_ipa_proxy \
              "$plugins/platforms/"*.so "$plugins/imageformats/"*.so "$plugins/tls/"*.so; do
    libraries=$(ldd "$binary" 2>&1) || fail "$binary: $libraries"
    [[ $libraries != *'not found'* ]] || fail "$binary: $libraries"
    foreign_camera=$(awk -v private="$private/lib/" '
        $1 ~ /^lib(camera|pisp)/ && $2 == "=>" && index($3, private) != 1 {print $0}
    ' <<< "$libraries")
    [[ -z $foreign_camera ]] || fail "Camera library resolved outside the app: $foreign_camera"
done
printf 'Verified Qt plugins, runtime linking and matching VC4 and PiSP IMX477 runtime files.\n'
if [[ -z $root && ! -e /dev/media0 ]]; then
    printf 'No /dev/media0 node is visible. CSI capture requires a supported Raspberry Pi kernel and a detected camera.\n'
fi
