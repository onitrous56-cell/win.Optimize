#!/usr/bin/env bash
set -euo pipefail

# Build installable Debian packages (.deb) for ramopt (amd64 and i386).
# Usage:
#   ./packaging/build-debs.sh [all|amd64|i386]
# Optional environment variables:
#   VERSION=1.0.0
#   OUT_DIR=dist
#   AMD64_BIN=/path/to/prebuilt/amd64/ramopt
#   I386_BIN=/path/to/prebuilt/i386/ramopt

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"

PKG_NAME="ram-optimizer"
VERSION="${VERSION:-1.0.0}"
OUT_DIR="${OUT_DIR:-${REPO_ROOT}/dist}"
TARGET="${1:-all}"
SRC_FILE="${REPO_ROOT}/linux/ramopt.c"
DESKTOP_FILE="${REPO_ROOT}/linux/ramopt.desktop"

BUILD_ROOT="$(mktemp -d "${TMPDIR:-/tmp}/ramopt-deb.XXXXXX")"
trap 'rm -rf "${BUILD_ROOT}"' EXIT

mkdir -p "${OUT_DIR}"

dpkg_build_args=()
if dpkg-deb --help 2>&1 | grep -q -- '--root-owner-group'; then
    dpkg_build_args+=(--root-owner-group)
fi

package_arch() {
    local arch="$1"
    local bin_path="$2"
    local stage="${BUILD_ROOT}/stage-${arch}"
    local deb_out="${OUT_DIR}/${PKG_NAME}_${VERSION}_${arch}.deb"
    local installed_kb

    if [[ ! -f "${bin_path}" ]]; then
        echo "Error: binary for ${arch} not found at ${bin_path}" >&2
        exit 1
    fi

    rm -rf "${stage}"
    mkdir -p "${stage}/DEBIAN" \
             "${stage}/usr/local/bin" \
             "${stage}/usr/share/applications"

    install -m 0755 "${bin_path}" "${stage}/usr/local/bin/ramopt"
    install -m 0644 "${DESKTOP_FILE}" "${stage}/usr/share/applications/ramopt.desktop"

    installed_kb="$(du -sk "${stage}/usr" | awk '{print $1}')"

    cat > "${stage}/DEBIAN/control" <<EOF
Package: ${PKG_NAME}
Version: ${VERSION}
Section: admin
Priority: optional
Architecture: ${arch}
Installed-Size: ${installed_kb}
Depends: libc6
Recommends: pkexec | policykit-1
Maintainer: WinRamOptimizer Contributors <noreply@github.com>
Description: Lightweight cross-distro Linux RAM and sysctl optimizer
 Zero-dependency C utility (standard libc + POSIX/Linux APIs only) that
 detects RAM tier, zram/swap configuration, and optional background services
 across Ubuntu GNOME, Linux Mint Cinnamon/MATE, KDE Plasma, and Q4OS
 Trinity/XFCE. Supports --status, --dry-run, --apply, --restore, and manual
 --drop-cache with first-write-wins backup in /var/lib/ramopt/backup.conf.
EOF
    chmod 0644 "${stage}/DEBIAN/control"

    cat > "${stage}/DEBIAN/prerm" <<'EOF'
#!/bin/sh
set -e

case "$1" in
    remove|purge)
        if [ -f /var/lib/ramopt/backup.conf ] && [ -x /usr/local/bin/ramopt ]; then
            echo "ram-optimizer: restoring original settings from /var/lib/ramopt/backup.conf..."
            /usr/local/bin/ramopt --restore || true
        fi
        ;;
esac

exit 0
EOF
    chmod 0755 "${stage}/DEBIAN/prerm"
    chmod 0755 "${stage}/DEBIAN"

    dpkg-deb "${dpkg_build_args[@]}" --build "${stage}" "${deb_out}"
    echo "Built: ${deb_out}"
}

build_amd64() {
    local bin="${AMD64_BIN:-${BUILD_ROOT}/ramopt-amd64}"
    if [[ -z "${AMD64_BIN:-}" ]]; then
        echo "Compiling amd64 binary..."
        gcc -O2 -Wall -Wextra -o "${bin}" "${SRC_FILE}"
    fi
    package_arch "amd64" "${bin}"
}

build_i386() {
    local bin="${I386_BIN:-${BUILD_ROOT}/ramopt-i386}"
    if [[ -z "${I386_BIN:-}" ]]; then
        local host_arch
        host_arch="$(uname -m)"
        if [[ "${host_arch}" == "i386" || "${host_arch}" == "i486" || "${host_arch}" == "i586" || "${host_arch}" == "i686" ]]; then
            echo "Compiling native i386 binary..."
            gcc -O2 -Wall -Wextra -o "${bin}" "${SRC_FILE}"
        elif gcc -m32 -x c - -o "${BUILD_ROOT}/test32" <<<'int main(void){return 0;}' 2>/dev/null; then
            echo "Cross-compiling i386 binary with gcc -m32..."
            gcc -m32 -O2 -Wall -Wextra -o "${bin}" "${SRC_FILE}"
        else
            echo "Error: cannot build i386 binary (no native i386 host or gcc-multilib -m32 support)." >&2
            echo "Install gcc-multilib (and libc6-dev-i386), or build inside i386/debian:bookworm," >&2
            echo "or pass a prebuilt binary via I386_BIN=/path/to/ramopt." >&2
            return 1
        fi
    fi
    package_arch "i386" "${bin}"
}

case "${TARGET}" in
    amd64)
        build_amd64
        ;;
    i386)
        build_i386
        ;;
    all)
        build_amd64
        build_i386
        ;;
    *)
        echo "Usage: $0 [all|amd64|i386]" >&2
        exit 2
        ;;
esac
