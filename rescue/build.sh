#!/bin/bash
# Builds the DiskAnvil Live ISO. Needs podman or docker and about 10 GB free.
# Everything happens in a Debian container; nothing gets installed on this PC.
#
#   rescue/build.sh            build DiskAnvil's .deb, then the ISO, into rescue/out/
#   rescue/build.sh --no-app   reuse the .deb from the last build (faster when only the
#                              rescue files changed)
#
# Downloaded packages are kept in ~/.cache/diskanvil-live, so the next build is quicker.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$here")
version=$(sed -n 's/^ *VERSION \([0-9][0-9.]*\)$/\1/p' "$root/CMakeLists.txt" | head -1)
cache=${XDG_CACHE_HOME:-$HOME/.cache}/diskanvil-live
out=$here/out
mkdir -p "$cache" "$out"

if [ "${1:-}" != --no-app ] || ! ls "$root"/packaging/deb/out/diskanvil_"$version"_amd64.deb >/dev/null 2>&1; then
    echo "==> Building DiskAnvil $version for Debian"
    "$root/packaging/deb/build.sh"
fi

# Use podman if it's here, otherwise docker. They take the same arguments, with one difference:
# podman's rootless ":Z" SELinux relabel isn't wanted under docker (and errors without SELinux).
if command -v podman >/dev/null 2>&1; then
    rt=podman
    z=":Z"
else
    rt=docker
    z=""
fi
echo "==> Getting the builder ready ($rt)"
"$rt" build -q -t diskanvil-live-builder -f "$here/Containerfile" "$here" >/dev/null

echo "==> Building the rescue image (the first time downloads about 1.5 GB)"
# --privileged: mmdebstrap needs to mount /proc and /sys inside the new system. Under rootless
# podman "root" in there is just this user; under docker it's the daemon's root, so the ISO lands
# owned by root (still readable; delete it with sudo if needed).
"$rt" run --rm --privileged \
    -v "$root:/src:ro" -v "$out:/out$z" -v "$cache:/cache$z" \
    diskanvil-live-builder bash /src/rescue/make-image.sh "$version"
