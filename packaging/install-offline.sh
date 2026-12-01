#!/usr/bin/env bash
set -euo pipefail
export LC_ALL=C

fail() { printf 'IndustrialVision: %s\n' "$*" >&2; exit 1; }
simulate=false
case ${1:-} in
    --check) simulate=true ;;
    '') ;;
    *) fail "Usage: $0 [--check]" ;;
esac

cd -- "$(dirname -- "$(readlink -f "$0")")"
bundle=$PWD
[[ $(dpkg --print-architecture) == arm64 && $(uname -m) == aarch64 ]] ||
    fail "A 64-bit ARM kernel and arm64 Raspberry Pi OS userland are required."
# shellcheck source=/dev/null
. /etc/os-release
[[ ${VERSION_CODENAME:-} == trixie && -s /etc/rpi-issue ]] ||
    fail "This bundle requires Raspberry Pi OS Trixie ARM64. Detected ${PRETTY_NAME:-unknown OS}."
"$simulate" || (( EUID == 0 )) || fail "Run sudo bash install-offline.sh."
sha256sum --check --strict --quiet SHA256SUMS || fail "Bundle integrity check failed."

audit=$(dpkg --audit)
[[ -z $audit ]] || fail "Resolve the existing dpkg problem before installing: $audit"

# Use an isolated APT index. Only the checked USB files are available to APT.
workspace=$(realpath -e -- "${IV_INSTALL_TMPDIR:-/var/tmp}") ||
    fail "The installation workspace must already exist."
[[ -d $workspace && -w $workspace && $workspace != *[[:space:]]* ]] ||
    fail "Choose a writable workspace directory without whitespace using IV_INSTALL_TMPDIR."
case $(stat -f -c %T -- "$workspace") in
    tmpfs|ramfs) fail "Choose a disk-backed workspace using IV_INSTALL_TMPDIR." ;;
esac
work=$(mktemp -d -- "$workspace/industrialvision.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
export TMPDIR="$work"
mkdir -p "$work/lists/partial" "$work/cache/partial" "$work/empty"
ln -s -- "$bundle/dependencies" "$work/repo"
printf 'deb [trusted=yes] file:%s/repo ./\n' "$work" > "$work/sources.list"
cp -- dependencies/Packages "$work/lists/${work//\//_}_repo_._Packages"
options=(
    -o "Dir::Etc::sourcelist=$work/sources.list"
    -o "Dir::Etc::sourceparts=$work/empty"
    -o Dir::Etc::preferences=/dev/null
    -o "Dir::Etc::preferencesparts=$work/empty"
    -o "Dir::State::lists=$work/lists"
    -o "Dir::Cache::archives=$work/cache"
    -o Dir::Cache::pkgcache=
    -o Dir::Cache::srcpkgcache=
    -o APT::Sandbox::User=root
    -o DPkg::Use-Pty=0
    --no-install-recommends --no-remove
)
shopt -s nullglob
apps=("$bundle"/industrialvision_*_arm64.deb)
(( ${#apps[@]} == 1 )) || fail "Expected one IndustrialVision package in the bundle."
plan=$(apt-get "${options[@]}" --simulate install "${apps[0]}") ||
    fail "The local packages cannot satisfy this image. See the dependency details above."
printf '%s\n' "$plan"
if "$simulate"; then
    exit 0
fi

# Installed-Size is in KiB. Budget all bundled files plus package-manager overhead.
required=$(awk '/^Installed-Size:/ {total += $2} END {print total + 65536}' dependencies/Packages)
app_size=$(dpkg-deb -f "${apps[0]}" Installed-Size)
required=$((required + app_size))
for path in /usr /opt /var "$work"; do
    [[ -d $path ]] || path=/
    available=$(df -Pk -- "$path" | awk 'END {print $4}')
    (( available >= required )) || fail "Insufficient space on $path. Allow at least ${required} KiB free."
done

apt-get "${options[@]}" --assume-yes install "${apps[0]}" ||
    fail "Local installation failed. See APT output above."
apt-get "${options[@]}" check || fail "Unresolved dependencies after installation."
audit=$(dpkg --audit)
[[ -z $audit ]] || fail "dpkg reports an incomplete installation: $audit"
bash "$bundle/verify-installation.sh"
printf 'Installation complete. Start industrialvision from the desktop or a terminal as your normal user.\n'
