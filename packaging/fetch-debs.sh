#!/usr/bin/env bash
set -euo pipefail
export LC_ALL=C

out=$1
shift
mkdir -p "$out"
out=$(realpath "$out")
if (( $# )); then
    requests=$(apt-get --print-uris download "$@")
    missing=()
    while read -r uri filename _size digest; do
        [[ $digest =~ ^SHA(256|512):[0-9a-f]+$ && $filename == *.deb && $filename != */* ]] || {
            echo "Missing archive hash metadata for $filename" >&2
            exit 1
        }
        algorithm=${digest%%:*}
        checksum="${algorithm,,}sum"
        found=false
        for candidate in "$out/$filename" "${IV_PACKAGE_CACHE:-/var/cache/apt/archives}/$filename" /var/cache/apt/archives/"$filename"; do
            if [[ -f $candidate ]] && printf '%s  %s\n' "${digest#*:}" "$candidate" | "$checksum" --check --status; then
                [[ $candidate == "$out/$filename" ]] || cp -- "$candidate" "$out/$filename"
                found=true
                break
            fi
        done
        if ! "$found"; then
            missing+=("$uri $filename $digest")
        fi
    done <<< "$requests"

    if (( ${#missing[@]} )); then
        # shellcheck disable=SC2016
        printf '%s\n' "${missing[@]}" | xargs -r -P 8 -n 3 bash -ec '
            uri=$1
            filename=$2
            algorithm=${3%%:*}
            checksum="${algorithm,,}sum"
            digest=${3#*:}
            cd "$0"
            temp=$(mktemp "./.download.XXXXXXXX")
            trap '\''rm -f -- "$temp"'\'' EXIT
            curl -fsSL --retry 2 --connect-timeout 10 "${uri/#http:/https:}" -o "$temp"
            printf "%s  %s\n" "$digest" "$temp" | "$checksum" --check --status
            mv -- "$temp" "$filename"
        ' "$out"
    fi
fi

# Keep the resolved upstream artifacts and hashes available for auditing and rebuilds.
if (( $# )); then
    printf '%s\n' "$requests" > "$out/UPSTREAM-ARCHIVES.txt"
fi
