#!/usr/bin/env bash
set -euo pipefail
export LC_ALL=C

if (( $# < 3 )); then
    echo "Usage: $0 OUTPUT_DIR APT_STATUS PACKAGE_OR_LOCAL_DEB [...]" >&2
    exit 2
fi
out=$1
status=$2
shift 2
mkdir -p "$out"
out=$(realpath "$out")

plan=$(apt-get -s -o "Dir::State::status=$status" -o APT::Architecture=arm64 \
    --no-install-recommends --no-remove install "$@")
mapfile -t packages < <(awk '
    /^Inst / {
        name = $2
        sub(/:.*/, "", name)
        if (name ~ /^(industrialvision|libc6|libc-bin|libc-l10n|locales|locales-all)$/) next
        if (name ~ /^(libegl-mesa0|libglx-mesa0|libgl1-mesa-dri|mesa-libgallium|mesa-vulkan-drivers|libgbm1)$/) next
        if (name ~ /^(linux-image|raspi-firmware|libgl1-mesa-dri|mesa-vulkan-drivers)/ ||
            name ~ /-dev$/ || name ~ /^(gcc|g\+\+|clang|make|cmake)(-[0-9]+)?$/) {
            print "Unexpected runtime package: " name > "/dev/stderr"
            print "INVALID-RUNTIME-PACKAGE"
            next
        }
        version = $0
        sub(/^[^(]*\(/, "", version)
        sub(/ .*/, "", version)
        print $2 "=" version
    }' <<< "$plan" | sort -u)
if [[ " ${packages[*]} " == *" INVALID-RUNTIME-PACKAGE "* ]]; then
    exit 1
fi

bash "$(dirname -- "$0")/fetch-debs.sh" "$out" "${packages[@]}"
