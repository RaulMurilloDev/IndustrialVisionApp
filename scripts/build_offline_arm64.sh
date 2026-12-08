#!/usr/bin/env bash
set -euo pipefail
export LC_ALL=C

source_dir=$(CDPATH='' cd -- "$(dirname -- "$0")/.." && pwd)
build_dir=$(realpath -m -- "${IV_BUILD_DIR:-$source_dir/build-offline}")
output=$(realpath -m -- "${1:-$source_dir/dist/IndustrialVision-ARM64-Offline}")
packaging="$source_dir/packaging"
fail() { printf 'IndustrialVision build: %s\n' "$*" >&2; exit 1; }

[[ $# -le 1 ]] || fail "Usage: $0 [output-directory]"
# shellcheck source=/dev/null
. /etc/os-release
[[ $(uname -m) == aarch64 && $(dpkg --print-architecture) == arm64 &&
   ${VERSION_CODENAME:-} == trixie && -s /etc/rpi-issue ]] ||
    fail "Build on Raspberry Pi OS Trixie ARM64 with Debian and Raspberry Pi APT indexes."
for command in cmake ninja cpack ctest curl apt-get dpkg-deb dpkg-scanpackages \
               dpkg-shlibdeps readelf objdump ldd pkg-config python3 timeout; do
    command -v "$command" >/dev/null || fail "Missing build tool: $command"
done
appimage_tools="$source_dir/build-offline/appimage-tools"
appimagetool_default=appimagetool
if [[ -x $appimage_tools/appimagetool ]]; then
    appimagetool_default="$appimage_tools/appimagetool"
fi
appimagetool=$(command -v "${APPIMAGETOOL:-$appimagetool_default}") ||
    fail "Install ARM64 appimagetool or set APPIMAGETOOL to its executable path."
appimagetool=$(realpath -- "$appimagetool")
appimage_runtime=${APPIMAGE_RUNTIME:-}
if [[ -z $appimage_runtime && -f $appimage_tools/runtime-aarch64 ]]; then
    appimage_runtime="$appimage_tools/runtime-aarch64"
fi
[[ ! -e $output ]] || fail "Output already exists. Choose another output directory."
mkdir -p -- "$build_dir" "$(dirname -- "$output")"
work=$(mktemp -d -- "$build_dir/work.XXXXXXXX")
bundle=$(mktemp -d -- "$(dirname -- "$output")/.industrialvision.XXXXXXXX")
trap 'rm -rf -- "$work" "$bundle"' EXIT
if [[ -z ${SOURCE_DATE_EPOCH:-} ]]; then
    SOURCE_DATE_EPOCH=$(git -C "$source_dir" log -1 --format=%ct 2>/dev/null) ||
        SOURCE_DATE_EPOCH=$(stat -c %Y "$source_dir/CMakeLists.txt")
fi
export SOURCE_DATE_EPOCH

camera_version=$(pkg-config --modversion libcamera)
[[ $camera_version =~ ^([0-9]+\.[0-9]+)\. ]] || fail "Cannot derive the libcamera SONAME from $camera_version."
camera_package="libcamera${BASH_REMATCH[1]}"
installed_version() { dpkg-query -W -f='${Version}' "$1"; }
camera_release=$(installed_version "$camera_package")
[[ $camera_release == *+rpt* && $(installed_version libcamera-ipa) == "$camera_release" &&
   $(installed_version libcamera-dev) == "$camera_release" ]] ||
    fail "The installed Raspberry Pi libcamera, IPA and headers must have the same version."
pisp_release=$(installed_version libpisp1)
[[ $(installed_version libpisp-common) == "$pisp_release" ]] ||
    fail "The installed Raspberry Pi PiSP libraries and data must have the same version."

bash "$packaging/fetch-debs.sh" "$work/camera-debs" "$camera_package=$camera_release" \
    "libcamera-ipa=$camera_release" "libpisp1=$pisp_release" "libpisp-common=$pisp_release"
mkdir "$work/camera"
for deb in "$work/camera-debs/"*.deb; do
    dpkg-deb -x "$deb" "$work/camera"
done

env -u CXXFLAGS -u LDFLAGS cmake -S "$source_dir" -B "$build_dir" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS=-march=armv8-a \
    '-DCMAKE_CXX_FLAGS_RELEASE=-O3 -DNDEBUG' -DBUILD_SHARED_LIBS=OFF -DBUILD_TESTING=ON \
    -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DCMAKE_INSTALL_RPATH= \
    "-DINDUSTRIALVISION_CAMERA_STAGE=$work/camera" \
    "-DINDUSTRIALVISION_CAMERA_PACKAGE=$camera_package"
cmake --build "$build_dir" --parallel "${IV_JOBS:-3}"
mkdir -m 700 "$work/test-data" "$work/test-config" "$work/test-cache" "$work/test-runtime"
env XDG_DATA_HOME="$work/test-data" \
    XDG_CONFIG_HOME="$work/test-config" XDG_CACHE_HOME="$work/test-cache" \
    XDG_RUNTIME_DIR="$work/test-runtime" ctest --test-dir "$build_dir" --output-on-failure |
    tee "$bundle/TESTS.txt"
python3 - "$build_dir/compile_commands.json" <<'PY'
import json
import shlex
import sys

with open(sys.argv[1], encoding="utf-8") as stream:
    commands = json.load(stream)
for command in commands:
    args = shlex.split(command["command"])
    cpu = [arg for arg in args if arg.startswith(("-march", "-mcpu", "-mtune", "-mattr"))]
    if cpu != ["-march=armv8-a"] or "-DNDEBUG" not in args:
        raise SystemExit(f"Unexpected Release compiler flags for {command['file']}: {cpu}")
PY

cpack --config "$build_dir/CPackConfig.cmake" -G DEB -C Release -B "$work/package"
shopt -s nullglob
apps=("$work/package"/industrialvision_*_arm64.deb)
(( ${#apps[@]} == 1 )) || fail "Expected one arm64 application package."
app="$bundle/${apps[0]##*/}"
cp -- "${apps[0]}" "$app"
depends=$(dpkg-deb -f "$app" Depends)
[[ ! $depends =~ (^|[[:space:],])(libcamera[^[:space:],]*|libpisp1)([[:space:],]|$) ]] ||
    fail "The application package still depends on a globally installed camera runtime."
dpkg-deb -c "$app" > "$bundle/APPLICATION-CONTENTS.txt"
dpkg-deb -x "$app" "$work/staged"
prefix="$work/staged/opt/industrialvision"
executable="$prefix/bin/industrialvision_app"
readelf -h "$executable" > "$bundle/ELF.txt"
objdump -p "$executable" >> "$bundle/ELF.txt"
grep -q 'Machine:.*AArch64' "$bundle/ELF.txt" || fail "Unexpected application ELF architecture."
export LD_LIBRARY_PATH="$prefix/lib"
for binary in "$executable" "$prefix/lib/"*.so.* "$prefix/lib/ipa/"*.so "$prefix/libexec/"*; do
    readelf -h "$binary" | grep 'Machine:.*AArch64' >/dev/null || fail "Unexpected architecture: $binary"
    dynamic=$(readelf -d "$binary")
    [[ $dynamic != *RPATH* && $dynamic != *RUNPATH* ]] || fail "Unexpected embedded runtime search path: $binary"
    libraries=$(ldd "$binary")
    [[ $libraries != *'not found'* ]] || fail "$binary has an unresolved dependency: $libraries"
    printf '%s\n%s\n' "${binary#"$work/staged"}" "${libraries//"$work/staged"/}" >> "$bundle/RUNTIME-LINKS.txt"
done
unset LD_LIBRARY_PATH
for pipeline in vc4 pisp; do
    cmp "$prefix/lib/ipa/ipa_rpi_$pipeline.so" \
        "$work/camera/usr/lib/aarch64-linux-gnu/libcamera/ipa/ipa_rpi_$pipeline.so"
    cmp "$prefix/lib/ipa/ipa_rpi_$pipeline.so.sign" \
        "$work/camera/usr/lib/aarch64-linux-gnu/libcamera/ipa/ipa_rpi_$pipeline.so.sign"
done

# Resolve against an empty package database so developer packages cannot
# silently satisfy build-time dependency collection.
touch "$work/empty.status"
bash "$packaging/collect-runtime.sh" "$bundle/dependencies" "$work/empty.status" "$app"
(cd "$bundle/dependencies" && dpkg-scanpackages --arch arm64 . /dev/null > Packages)
cp -- "$work/camera-debs/UPSTREAM-ARCHIVES.txt" "$bundle/PRIVATE-CAMERA-ARCHIVES.txt"
cp -- "$packaging/install-offline.sh" "$packaging/verify-installation.sh" "$bundle/"
cp -- "$packaging/Offline-README.txt" "$bundle/README.txt"
cp -- "$source_dir/README.md" "$bundle/"
mkdir "$bundle/source"
cp -a -- "$source_dir"/{CMakeLists.txt,README.md,PROJECT_STATUS.md,include,src,tests,packaging,scripts} \
    "$bundle/source/"
{
    printf 'Package\tVersion\tArchitecture\tSource\tSource-Version\n'
    for deb in "$app" "$bundle/dependencies/"*.deb "$work/camera-debs/"*.deb; do
        package=$(dpkg-deb -f "$deb" Package)
        version=$(dpkg-deb -f "$deb" Version)
        arch=$(dpkg-deb -f "$deb" Architecture)
        src=$(dpkg-deb -f "$deb" Source)
        [[ $arch == arm64 || $arch == all ]] || fail "Unsupported dependency architecture: $deb"
        src_name=${src%% *}
        src_version=${src#* (}
        [[ $src_version != "$src" ]] && src_version=${src_version%)} || src_version=$version
        printf '%s\t%s\t%s\t%s\t%s\n' "$package" "$version" "$arch" "${src_name:-$package}" "$src_version"
    done
} > "$bundle/PACKAGES.tsv"
version=$(dpkg-deb -f "$app" Version)
cmake "-DAPPIMAGETOOL=$appimagetool" "-DAPPIMAGE_RUNTIME=$appimage_runtime" \
    "-DAPP_DIR=$work/IndustrialVision.AppDir" "-DDEB_PACKAGE=$app" \
    "-DOUTPUT_DIR=$bundle" "-DVERSION=$version" -DPROCESSOR=aarch64 \
    -P "$packaging/BuildAppImage.cmake"
(cd "$bundle" && find . -type f -print0 | sort -z | xargs -0 sha256sum) > "$work/SHA256SUMS"
mv -- "$work/SHA256SUMS" "$bundle/"
IV_INSTALL_TMPDIR="${IV_INSTALL_TMPDIR:-$work}" bash "$bundle/install-offline.sh" --check
chmod 755 "$bundle"
mv -T -- "$bundle" "$output"
printf '\nArtifacts\n'
du -h -- "$output"/industrialvision_*_arm64.deb
du -h -- "$output"/IndustrialVision-*-aarch64.AppImage
du -sh -- "$output"
