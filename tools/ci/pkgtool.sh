#!/bin/sh
# PkgTool.Core for CI runners whose OpenSSL is too new for it.
#
# The OpenOrbis PkgTool is a .NET Core 3.1 program and loads OpenSSL 1.1,
# which recent Ubuntu releases no longer ship. This wrapper runs it in an
# Ubuntu 20.04 container (OpenSSL 1.1 from its signed archive) with the
# repository and the toolchain mounted at their own paths, as the user
# running the build. Use it in place of the tool:
#
#   make test-package PKGTOOL="$PWD/tools/ci/pkgtool.sh"
#
# Locally, tools/box.sh (make box-package) sets this up inside a toolbox.
set -eu

: "${OO_PS4_TOOLCHAIN:?OO_PS4_TOOLCHAIN must point to the OpenOrbis toolchain}"
image=nullstore-pkgtool:20.04
# PKGTOOL_ENGINE selects the container engine; a toolbox without docker sets it
# to e.g. "flatpak-spawn --host podman" (rootless host podman).
engine=${PKGTOOL_ENGINE:-docker}
# Podman: keep the caller's uid on the mounts, and skip SELinux labelling (Fedora
# would otherwise deny running PkgTool from the unlabelled bind mount).
opts=
case "$engine" in *podman*) opts="--userns=keep-id --security-opt label=disable" ;; esac

if ! $engine image inspect "$image" >/dev/null 2>&1; then
    $engine build -q -t "$image" - >/dev/null <<'EOF'
FROM ubuntu:20.04
RUN apt-get update \
 && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends libssl1.1 libicu66 zlib1g \
 && rm -rf /var/lib/apt/lists/*
EOF
fi

repo=$(git rev-parse --show-toplevel)
exec $engine run --rm $opts \
    --user "$(id -u):$(id -g)" \
    -e HOME=/tmp \
    -e DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1 \
    -v "$OO_PS4_TOOLCHAIN:$OO_PS4_TOOLCHAIN:ro" \
    -v "$repo:$repo" \
    -w "$PWD" \
    "$image" "$OO_PS4_TOOLCHAIN/bin/linux/PkgTool.Core" "$@"
