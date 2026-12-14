#!/usr/bin/env bash
# File/layer: packaging/linux/make-core-packages.sh | release packaging, Linux x86_64 and aarch64
# Testing: run by .github/workflows/ci.yml's linux-packages job (twice,
#          under reprotest) and release.yml's linux job; tests/
#          package_check.sh installs and uses what it makes
#
# Builds core and havne-cli from the source tree and packs them
# (ADR-0035), into the out dir, for the build machine's
# architecture (<deb arch> amd64 or arm64, <arch> x86_64 or aarch64):
#   havne-core_<version>_<deb arch>.deb             /usr: havne-cli, the
#       static archive, the public headers, a CMake package, ecuio.pc
#   havne-core-dbgsym_<version>_<deb arch>.deb      havne-cli's debug info
#   havne-core-<version>-linux-<arch>.tar.gz        the same tree, relocatable
#   havne-core-<version>-linux-<arch>-debug.tar.gz  the debug info, to unpack under /
# and beside the deb and the tarball, <file>.components.json, their
# component lists for the release's SBOM (packaging/sbom.py).
# Built with -g, then havne-cli's debug info split off by its GNU build
# ID (/usr/lib/debug/.build-id/xx/rest.debug) and the binary linked to
# it; the archive keeps its own. Reproducible: the same commit and
# toolchain give the same bytes on any machine, in any folder
#   - paths: -ffile-prefix-map maps the source and build folders away
#   - time: SOURCE_DATE_EPOCH (default the commit's time) for every
#     file's time, dpkg-deb's and tar's
#   - order, owners and modes set, never the build machine's
# Checks: the USDT probes are in (ADR-0034), the build ID and debug
# link match, no internal header ships, no file holds a build path, and
# with GLIBC_MAX set no shipped binary needs a later GLIBC_ version.
#
# Usage: packaging/linux/make-core-packages.sh <version> [build dir] [out dir]
#   build dir  default build-packages, configured afresh each run
#   out dir    default dist
# Environment:
#   SOURCE_DATE_EPOCH  default: git log -1 --format=%ct
#   GLIBC_MAX          e.g. 2.35: fail when a binary needs a later glibc
# Needs cmake, ninja, gcc, binutils, dpkg-dev and systemtap-sdt-dev.
# Run from the repository root.

set -euo pipefail

die() { echo "make-core-packages: $*" >&2; exit 1; }

[ $# -ge 1 ] && [ $# -le 3 ] || die "usage: make-core-packages.sh <version> [build dir] [out dir]"
version=$1 build=${2:-build-packages} out=${3:-dist}
[[ "$version" =~ ^[0-9]+\.[0-9]+\.[0-9]+(-[0-9A-Za-z]+)?$ ]] || die "$version is not X.Y.Z or X.Y.Z-<suffix>"
[ -f core/include/ecuio/core.h ] || die "run from the repository root"
for t in cmake ninja objcopy objdump strip readelf dpkg-deb dpkg-shlibdeps tar gzip strings; do
    command -v "$t" > /dev/null || die "no $t (Ubuntu: sudo apt install cmake ninja-build binutils dpkg-dev)"
done

# dpkg's architecture, not uname's: it names what the packages hold
debarch=$(dpkg --print-architecture)
case $debarch in
    amd64) arch=x86_64 ;;
    arm64) arch=aarch64 ;;
    *) die "no packages for $debarch: amd64 and arm64 only" ;;
esac

# 0.3.4-rc1 sorts after 0.3.4 to dpkg; 0.3.4~rc1 sorts before it
debver=${version/-/\~}
if [ -z "${SOURCE_DATE_EPOCH:-}" ]; then
    SOURCE_DATE_EPOCH=$(git log -1 --format=%ct) || die "no SOURCE_DATE_EPOCH and no git history"
fi
export SOURCE_DATE_EPOCH
export LC_ALL=C TZ=UTC
umask 022

src=$(pwd -P)
rm -rf "$build"
mkdir -p "$build" "$out"
build=$(cd "$build" && pwd -P)
out=$(cd "$out" && pwd -P)

# The later map wins where both match: the build folder may sit inside
# the source tree
map="-ffile-prefix-map=$src=. -ffile-prefix-map=$build=build"
cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DHAVNE_BUILD_CORE_ONLY=ON -DBUILD_TESTING=OFF \
    -DCMAKE_C_FLAGS="-g $map" -DCMAKE_CXX_FLAGS="-g $map" > "$build/configure.log" \
    || { cat "$build/configure.log"; die "configure failed"; }
grep -q '^ECUIO_HAVE_SDT:INTERNAL=1$' "$build/CMakeCache.txt" \
    || die "no <sys/sdt.h>: the packages carry the USDT probes (sudo apt install systemtap-sdt-dev)"
cmake --build "$build" > "$build/build.log" || { cat "$build/build.log"; die "build failed"; }

stage=$build/stage
debroot=$stage/havne-core
dbgroot=$stage/havne-core-dbgsym
tarname=havne-core-$version-linux-$arch
tarroot=$stage/$tarname
cmake --install "$build" --prefix "$debroot/usr" > /dev/null
cmake --install "$build" --prefix "$tarroot" > /dev/null

# havne-cli's debug info, by build ID (ADR-0034)
cli=$build/cli/havne-cli
id=$(readelf -n "$cli" | sed -n 's/^ *Build ID: *\([0-9a-f]*\)$/\1/p')
[ "${#id}" -ge 16 ] || die "havne-cli has no GNU build ID"
dbgrel=usr/lib/debug/.build-id/${id:0:2}/${id:2}.debug
mkdir -p "$dbgroot/$(dirname "$dbgrel")"
objcopy --only-keep-debug --compress-debug-sections "$cli" "$dbgroot/$dbgrel"
stripped=$stage/havne-cli
cp "$cli" "$stripped"
strip --strip-debug --strip-unneeded "$stripped"
objcopy --add-gnu-debuglink="$dbgroot/$dbgrel" "$stripped"
for root in "$debroot/usr" "$tarroot"; do cp "$stripped" "$root/bin/havne-cli"; done
for root in "$debroot/usr" "$tarroot"; do
    [ -x "$root/bin/ecuio-j2534-surrogate" ] || die "the package holds no ecuio-j2534-surrogate beside havne-cli"
    strip --strip-debug --strip-unneeded "$root/bin/ecuio-j2534-surrogate"
done

readelf -n "$stripped" | grep -q "Build ID: $id" || die "the stripped havne-cli lost its build ID"
probes=$(readelf -n "$stripped" | grep -c 'Provider: ecuio' || true)
[ "$probes" -ge 3 ] || die "the stripped havne-cli has $probes USDT probes, not 3"
# The section list, not a dump of the debug info: grep -q leaving a long
# pipe early ends readelf with SIGPIPE, which pipefail turns into a pass
readelf -SW "$stripped" | grep -q '\.debug_info' \
    && die "the stripped havne-cli still holds debug info"
readelf -S "$stripped" | grep -q '\.gnu_debuglink' || die "havne-cli has no debug link"

for f in internal.h j2534_ptypes.h j2534_surrogate.h surrogate_protocol.h; do
    [ ! -e "$debroot/usr/include/ecuio/$f" ] || die "internal header $f is in the package"
done

# Runtime dependencies, from the libraries havne-cli links
mkdir -p "$stage/shlibs/debian"
printf 'Source: havne-core\n\nPackage: havne-core\nArchitecture: %s\n' "$debarch" > "$stage/shlibs/debian/control"
depends=$(cd "$stage/shlibs" && dpkg-shlibdeps -O -e"$stripped" 2> /dev/null | sed -n 's/^shlibs:Depends=//p')
[ -n "$depends" ] || die "dpkg-shlibdeps found no dependencies for havne-cli"

maintainer="Havne <https://github.com/erickramer42/havne/issues>"
homepage=https://github.com/erickramer42/havne
installed_size() { du -sk --apparent-size "$1" | cut -f1; }

mkdir -p "$debroot/DEBIAN" "$dbgroot/DEBIAN"
cat > "$debroot/DEBIAN/control" <<EOF
Package: havne-core
Version: $debver
Architecture: $debarch
Maintainer: $maintainer
Installed-Size: $(installed_size "$debroot/usr")
Depends: $depends
Section: devel
Priority: optional
Homepage: $homepage
Description: Havne's ECU reading core and command-line client
 havne-cli streams a session's frames and values as JSON lines, and
 puts a simulated car on a virtual CAN bus. The static library, its
 public C headers, a CMake package (find_package(ecuio), ecuio::core)
 and a pkg-config file (ecuio) let another program use the same core.
EOF
cat > "$dbgroot/DEBIAN/control" <<EOF
Package: havne-core-dbgsym
Source: havne-core
Version: $debver
Architecture: $debarch
Maintainer: $maintainer
Installed-Size: $(installed_size "$dbgroot/usr")
Depends: havne-core (= $debver)
Section: debug
Priority: optional
Auto-Built-Package: debug-symbols
Build-Ids: $id
Description: debug symbols for havne-core
EOF

if [ -n "${GLIBC_MAX:-}" ]; then
    later() { [ "$(printf '%s
%s
' "$1" "$2" | sort -V | tail -n 1)" != "$1" ]; }
    need=0 needer=
    while IFS= read -r -d '' f; do
        v=$({ objdump -T "$f" 2>/dev/null || true; } | { grep -o 'GLIBC_[0-9][0-9.]*' || true; }             | sed 's/^GLIBC_//' | sort -uV | tail -n 1)
        if [ -n "$v" ] && later "$need" "$v"; then need=$v needer=${f#"$stage"/}; fi
    done < <(find "$debroot" "$tarroot" -type f -print0)
    [ "$need" != 0 ] || die "no shipped file names a GLIBC_ version: is objdump there?"
    later "$GLIBC_MAX" "$need" && die "$needer needs GLIBC_$need, past GLIBC_MAX $GLIBC_MAX"
    echo "glibc: $need at most ($needer), GLIBC_MAX $GLIBC_MAX"
fi

# Modes, times and order are the tree's own, never the machine's
for root in "$debroot" "$dbgroot" "$tarroot"; do
    find "$root" -type d -exec chmod 0755 {} +
    find "$root" -type f -exec chmod 0644 {} +
    find "$root" -path '*/bin/*' -type f -exec chmod 0755 {} +
    find "$root" -exec touch -h -d "@$SOURCE_DATE_EPOCH" {} +
done

# No file may name the folders it was built in. The debug file's
# sections are compressed, so the unstripped binary stands in for it.
leaks=$(grep -rlF -e "$src" -e "$build" "$cli" "$debroot" "$dbgroot" "$tarroot" || true)
[ -z "$leaks" ] || die "build paths in: $leaks"

deb=$out/havne-core_${version}_$debarch.deb
dbgdeb=$out/havne-core-dbgsym_${version}_$debarch.deb
tarball=$out/$tarname.tar.gz
dbgtar=$out/$tarname-debug.tar.gz
dpkg-deb --root-owner-group -Zxz --build "$debroot" "$deb" > /dev/null
dpkg-deb --root-owner-group -Zxz --build "$dbgroot" "$dbgdeb" > /dev/null

tarc() {   # <archive> <dir> <member>...
    local archive=$1 dir=$2; shift 2
    tar --sort=name --mtime="@$SOURCE_DATE_EPOCH" --owner=0 --group=0 --numeric-owner \
        --format=gnu -C "$dir" -cf - "$@" | gzip -9n > "$archive"
}
tarc "$tarball" "$stage" "$tarname"
tarc "$dbgtar" "$dbgroot" usr

# Component lists for the release's SBOM (packaging/sbom.py): nothing is
# bundled, so each lists the libraries it needs, as Depends names them
deps_json=$(echo "$depends" | tr ',' '\n' | sed -n 's/^ *\([^ ]*\) *(\(.*\)) *$/\1\t\2/p;s/^ *\([^ (]*\) *$/\1\t/p' \
    | while IFS=$'\t' read -r name ver; do
        printf '{"name": "%s", "version": "%s", "purl": "pkg:deb/ubuntu/%s?arch=%s"}\n' "$name" "$ver" "$name" "$debarch"
      done | paste -sd, -)
[ -n "$deps_json" ] || die "no dependencies parsed from: $depends"
for pair in "$deb INSTALL" "$tarball ARCHIVE"; do
    file=${pair% *} purpose=${pair#* }
    printf '{"download": "%s", "purpose": "%s", "depends": [%s]}\n' \
        "$(basename "$file")" "$purpose" "$deps_json" > "$file.components.json"
done

echo "make-core-packages: $version, build ID $id, $probes USDT probes; Depends: $depends"
(cd "$out" && sha256sum "$(basename "$deb")" "$(basename "$dbgdeb")" \
    "$(basename "$tarball")" "$(basename "$dbgtar")")
