#!/bin/sh
# An Ubuntu 24.04 toolbox or distrobox that matches the GitHub Actions runner
# (.github/workflows/build.yml): the same apt packages, the same OpenOrbis
# toolchain release, the same make invocations. Driven by tools/toolbox.mk:
#
#   make box-setup     create the container and install everything
#   make box-shell     open a shell in it
#   make box-test      the CI "Host tests" job
#   make box-package   the CI "PS4 package" job -> dist/
#   make box-validate  inspect the built package (make validate)
#
# The container keeps the default name of its tool; no name is ever set.
# BOX=toolbox|distrobox picks the tool (default: toolbox, else distrobox).
set -eu

RELEASE=24.04
OPENORBIS_VERSION=${OPENORBIS_VERSION:-v0.5.4}   # keep in step with build.yml
repo=$(cd "$(dirname "$0")/.." && pwd)
self=$repo/tools/box.sh
toolchain_dir=$repo/.toolchain/openorbis-$OPENORBIS_VERSION

backend=${BOX:-}
if [ -z "$backend" ]; then
    if command -v toolbox >/dev/null 2>&1; then backend=toolbox
    elif command -v distrobox >/dev/null 2>&1; then backend=distrobox
    fi
fi

# The toolchain root is the folder above lib/crt1.o, as in CI.
toolchain_root() {
    crt=$(find "$toolchain_dir" -path '*/lib/crt1.o' 2>/dev/null | head -n 1)
    [ -n "$crt" ] || { echo "OpenOrbis toolchain not found in $toolchain_dir: run make box-setup" >&2; exit 1; }
    dirname "$(dirname "$crt")"
}

# --- Inside the container ----------------------------------------------------
in_install() {
    sudo apt-get update
    sudo apt-get install -y --no-install-recommends \
        clang lld llvm libclang-rt-18-dev make nasm python3 python3-pil \
        curl ca-certificates xz-utils git flatpak-xdg-utils
    if ! find "$toolchain_dir" -path '*/lib/crt1.o' 2>/dev/null | grep -q .; then
        mkdir -p "$toolchain_dir"
        tmp=$(mktemp)
        curl -fsSL -o "$tmp" \
            "https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain/releases/download/${OPENORBIS_VERSION}/toolchain-llvm-18.tar.gz"
        tar -xzf "$tmp" -C "$toolchain_dir"
        rm -f "$tmp"
    fi
    root=$(toolchain_root)
    chmod +x "$root"/bin/linux/* || true
    grep -rq ORBIS_SYSMODULE_INTERNAL_PAD "$root/include" || {
        echo "OpenOrbis ${OPENORBIS_VERSION} lacks ORBIS_SYSMODULE_INTERNAL_PAD" >&2
        exit 1
    }
    clang --version | head -n 1
    ld.lld --version
    echo "OO_PS4_TOOLCHAIN=$root"
}

in_test() {
    root=$(toolchain_root)
    cd "$repo"
    mkdir -p build
    env -u MAKELEVEL -u MAKEFLAGS -u MFLAGS make OO_PS4_TOOLCHAIN="$root" test-debrid test-i18n test-sony-art
    env -u MAKELEVEL -u MAKEFLAGS -u MFLAGS make OO_PS4_TOOLCHAIN="$root" test
}

in_package() {
    root=$(toolchain_root)
    cd "$repo"
    export DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1
    m="env -u MAKELEVEL -u MAKEFLAGS -u MFLAGS make OO_PS4_TOOLCHAIN=$root"
    $m -j"$(nproc)" eboot build/service-installer.bin build/packaged-worker.bin
    # PkgTool needs OpenSSL 1.1: tools/ci/pkgtool.sh runs it in an Ubuntu 20.04 container.
    $m test-package PKGTOOL="$repo/tools/ci/pkgtool.sh"
    version=$(python3 tools/package.py version)
    mkdir -p dist
    cp build/NULL_store-test.pkg "dist/NULL_store-PS4-${version}.pkg"
    (cd dist && sha256sum "NULL_store-PS4-${version}.pkg" | tee SHA256SUMS.txt)
}

in_validate() {
    root=$(toolchain_root)
    cd "$repo"
    export DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1
    # The package is extracted by PkgTool in another container, which only sees
    # the repository: extract below it, not into the box's /tmp.
    mkdir -p build/tmp
    export TMPDIR=$repo/build/tmp
    env -u MAKELEVEL -u MAKEFLAGS -u MFLAGS make OO_PS4_TOOLCHAIN="$root" validate PKGTOOL="$repo/tools/ci/pkgtool.sh"
}

# --- On the host -------------------------------------------------------------
case "$backend" in
toolbox)
    name=ubuntu-toolbox-$RELEASE
    hostexec="flatpak-spawn --host"
    exists() { toolbox list -c 2>/dev/null | grep -q "$name"; }
    create() { toolbox create --distro ubuntu --release "$RELEASE" --assumeyes; }
    inbox() { toolbox run --distro ubuntu --release "$RELEASE" "$@"; }
    shell() { exec toolbox enter --distro ubuntu --release "$RELEASE"; }
    ;;
distrobox)
    name=my-distrobox
    hostexec="distrobox-host-exec"
    exists() { distrobox list 2>/dev/null | grep -q "$name"; }
    create() { distrobox create --image "docker.io/library/ubuntu:$RELEASE" --yes; }
    inbox() { distrobox enter -- "$@"; }
    shell() { exec distrobox enter; }
    ;;
'')
    case "${1:-}" in in-*) ;; *) echo "Neither toolbox nor distrobox is installed (or set BOX=)." >&2; exit 1 ;; esac
    ;;
*)
    case "${1:-}" in in-*) ;; *) echo "BOX must be toolbox or distrobox, not '$backend'." >&2; exit 1 ;; esac
    ;;
esac

ensure() {
    if exists; then return; fi
    echo "Creating the Ubuntu $RELEASE $backend container"
    create
}

cmd=${1:-}
case "$cmd" in
setup)   ensure; inbox sh "$self" in-install ;;
shell)   ensure; shell ;;
test)    ensure; inbox sh "$self" in-test ;;
package) ensure; inbox env NULLSTORE_VERSION="$(python3 "$repo/tools/package.py" version)" PKGTOOL_ENGINE="$hostexec podman" BOX_HOSTEXEC="$hostexec" sh "$self" in-package ;;
validate) ensure; inbox env PKGTOOL_ENGINE="$hostexec podman" sh "$self" in-validate ;;
in-install) in_install ;;
in-validate) in_validate ;;
in-test)    in_test ;;
in-package) in_package ;;
*) echo "usage: $0 setup|shell|test|package|validate" >&2; exit 2 ;;
esac
