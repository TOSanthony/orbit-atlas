#!/usr/bin/env bash
# Orbit Store TV app - stages Orbit's payload for the package, as orbit/orbit_store.elf
# with its release version in orbit/version.txt (read by src/orbit/starter.cpp).
# Also stages the persistent self-update service (geode_updated.elf), as orbit/geode_updated.elf,
# when one is given: no saved/bundled version comparison for this one (see starter.cpp comments
# on LoaderStarter) - the app always sends the copy bundled here when nothing answers its socket.
# Also stages the persistent installed-games service (geode_library.elf), as orbit/geode_library.elf,
# when one is given: same no-version-comparison handling as the self-update service, for the same reason.
# Usage: stage-payload.sh <orbit_store.elf | none> <stage directory> [geode_updated.elf | none] [geode_library.elf | none]
set -euo pipefail
payload=$1
stage=$2
updater=${3:-none}
library=${4:-none}
rm -rf -- "$stage"
mkdir -p "$stage"
if [[ $payload == none ]]; then
    printf '%s\n' '==> [payload] Not bundling Orbit (ORBIT_PAYLOAD=none)'
else
    if [[ ! -f $payload ]]; then
        printf 'Orbit payload not found: %s\n' "$payload" >&2
        printf '%s\n' 'Build it first (make payload in the repository root), or pass ORBIT_PAYLOAD=none.' >&2
        exit 1
    fi
    size=$(stat -c %s "$payload")
    if [[ $(head -c 4 "$payload" | od -An -tx1 | tr -d ' \n') != 7f454c46 ]] || ((size > 64 * 1024 * 1024)); then
        printf 'Not an Orbit payload (ELF, at most 64 MiB): %s\n' "$payload" >&2
        exit 1
    fi
    # Every Orbit build names its version in its HTTP user agent.
    version=$(grep -ao 'Orbit-Store/[0-9][0-9A-Za-z.+-]*' "$payload" | head -n 1 | cut -d/ -f2 || true)
    if [[ -z $version ]]; then
        printf 'Could not read the Orbit version from %s\n' "$payload" >&2
        exit 1
    fi
    mkdir -p "$stage/orbit"
    cp "$payload" "$stage/orbit/orbit_store.elf"
    printf '%s\n' "$version" > "$stage/orbit/version.txt"
    printf '==> [payload] Bundling Orbit %s (%s bytes)\n' "$version" "$size"
fi
if [[ $updater == none ]]; then
    printf '%s\n' '==> [payload] Not bundling the self-update service (ORBIT_UPDATER_PAYLOAD=none)'
else
    if [[ ! -f $updater ]]; then
        printf 'Self-update service payload not found: %s\n' "$updater" >&2
        printf '%s\n' 'Build it first (make payload in the repository root), or pass ORBIT_UPDATER_PAYLOAD=none.' >&2
        exit 1
    fi
    usize=$(stat -c %s "$updater")
    if [[ $(head -c 4 "$updater" | od -An -tx1 | tr -d ' \n') != 7f454c46 ]] || ((usize > 64 * 1024 * 1024)); then
        printf 'Not a payload (ELF, at most 64 MiB): %s\n' "$updater" >&2
        exit 1
    fi
    mkdir -p "$stage/orbit"
    cp "$updater" "$stage/orbit/geode_updated.elf"
    printf '==> [payload] Bundling the self-update service (%s bytes)\n' "$usize"
fi
if [[ $library == none ]]; then
    printf '%s\n' '==> [payload] Not bundling the installed-games service (ORBIT_LIBRARY_PAYLOAD=none)'
else
    if [[ ! -f $library ]]; then
        printf 'Installed-games service payload not found: %s\n' "$library" >&2
        printf '%s\n' 'Build it first (make payload in the repository root), or pass ORBIT_LIBRARY_PAYLOAD=none.' >&2
        exit 1
    fi
    lsize=$(stat -c %s "$library")
    if [[ $(head -c 4 "$library" | od -An -tx1 | tr -d ' \n') != 7f454c46 ]] || ((lsize > 64 * 1024 * 1024)); then
        printf 'Not a payload (ELF, at most 64 MiB): %s\n' "$library" >&2
        exit 1
    fi
    mkdir -p "$stage/orbit"
    cp "$library" "$stage/orbit/geode_library.elf"
    printf '==> [payload] Bundling the installed-games service (%s bytes)\n' "$lsize"
fi
