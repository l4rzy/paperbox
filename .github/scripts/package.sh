#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail

format=${1:?expected DEB, RPM, or pacman}
variant=${2:?expected package variant}
version=$(<VERSION)
architecture=$(uname -m)
output="$PWD/build/packages"
mkdir -p "$output"

scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
stage="$scratch/stage"
DESTDIR="$stage" cmake --install build/core --prefix /usr
stem="paperbox-$version-$variant-$architecture"

case "$format" in
    DEB|RPM)
        printf '%s\n' \
            'Paperbox is a C++23 library for building document readers.' \
            'It uses MuPDF to process documents in a sandboxed worker on Linux.' \
            > "$scratch/description.txt"
        cat > "$scratch/CPackConfig.cmake" <<CONFIG
set(CPACK_PACKAGE_NAME "paperbox")
set(CPACK_PACKAGE_VERSION "$version")
set(CPACK_PACKAGE_FILE_NAME "$stem")
set(CPACK_PACKAGE_CONTACT "Paperbox maintainers")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Paperbox document library and worker")
set(CPACK_PACKAGE_DESCRIPTION_FILE "$scratch/description.txt")
set(CPACK_PACKAGE_LICENSE "GPL-3.0-or-later")
set(CPACK_RPM_PACKAGE_LICENSE "GPL-3.0-or-later")
set(CPACK_DEBIAN_PACKAGE_DEPENDS "libmd0, libfreetype6, libbrotli1, libjpeg62-turbo | libjpeg-turbo8, libnss3, libseccomp2, zlib1g")
set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "tesseract-ocr-eng")
set(CPACK_INSTALLED_DIRECTORIES "$stage;/")
set(CPACK_PACKAGING_INSTALL_PREFIX "/")
CONFIG
        cpack --config "$scratch/CPackConfig.cmake" -B "$output" -G "$format"
        if [[ "$format" == DEB ]]; then
            package="$output/$stem.deb"
            test "$(dpkg-deb -f "$package" Package)" = paperbox
            test "$(dpkg-deb -f "$package" Version)" = "$version"
            dpkg-deb --fsys-tarfile "$package" | tar -tf - > "$scratch/files"
        else
            package="$output/$stem.rpm"
            test "$(rpm -qp --qf '%{NAME} %{VERSION} %{ARCH}' "$package")" = "paperbox $version $architecture"
            rpm --checksig --nosignature "$package"
            rpm -qlp "$package" > "$scratch/files"
        fi
        ;;
    pacman)
        cat > "$scratch/PKGBUILD" <<PKGBUILD
pkgname=paperbox
pkgver=$version
pkgrel=1
pkgdesc='Paperbox document library and worker'
arch=('$architecture')
license=('GPL-3.0-or-later')
depends=('libmd' 'freetype2' 'brotli' 'libjpeg-turbo' 'nss' 'libseccomp' 'zlib')
optdepends=('tesseract-data-eng: English OCR')
options=('!strip' '!debug')
package() {
    cp -a --no-preserve=ownership "$stage/." "\$pkgdir/"
}
PKGBUILD
        # makepkg runs unprivileged, including when the CI container runs as root.
        (
            cd "$scratch"
            if [[ $(id -u) == 0 ]]; then
                chown nobody "$scratch"
                runuser -u nobody -- env HOME="$scratch" makepkg --nodeps --force
            else
                makepkg --nodeps --force
            fi
        )
        mv "$scratch"/paperbox-*.pkg.tar.zst "$output/$stem.pkg.tar.zst"
        bsdtar -tf "$output/$stem.pkg.tar.zst" > "$scratch/files"
        ;;
    *) exit 2 ;;
esac

grep -E '(^|/)paperbox/paperbox-worker$' "$scratch/files"
grep -E '(^|/)cmake/Paperbox/PaperboxConfig\.cmake$' "$scratch/files"
sed 's|.*/||' "$scratch/files" > "$scratch/basenames"
for library in libpaperbox libpaperbox-nss; do
    for suffix in so so.1 "so.$version"; do
        grep -Fx "$library.$suffix" "$scratch/basenames"
    done
done
