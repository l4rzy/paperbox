#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail

case "$1" in
    apt)
        export DEBIAN_FRONTEND=noninteractive
        apt-get update
        apt-get install -y --no-install-recommends \
            ca-certificates curl git make gcc g++ clang llvm libclang-rt-dev cmake ninja-build pkg-config patch python3 \
            dpkg-dev libmd-dev libbrotli-dev libfreetype-dev libjpeg-dev libnss3-dev libnss3-tools libseccomp-dev \
            openssl tesseract-ocr-eng zlib1g-dev qt6-base-dev
        ;;
    fedora)
        dnf -y install ca-certificates curl git make gcc-c++ clang cmake ninja-build pkgconf-pkg-config patch python3 \
            rpm-build libmd-devel brotli-devel freetype-devel libjpeg-turbo-devel nss-devel nss-tools libseccomp-devel \
            openssl tesseract-langpack-eng zlib-ng-compat-devel qt6-qtbase-devel
        ;;
    tumbleweed)
        zypper --non-interactive refresh
        zypper --non-interactive dup --no-recommends
        # rpm-build requires GNU awk, which conflicts with the base image's BusyBox applet.
        zypper --non-interactive install --no-recommends -- gawk -busybox-gawk \
            ca-certificates curl git make gcc-c++ clang cmake ninja pkgconf-pkg-config patch python3 rpm-build \
            libmd-devel libbrotli-devel freetype2-devel libjpeg8-devel mozilla-nss-devel mozilla-nss-tools \
            libseccomp-devel openssl tesseract-ocr-traineddata-eng zlib-devel qt6-base-devel bash
        ;;
    archlinux|manjaro)
        pacman -S --noconfirm --needed base-devel ca-certificates curl git clang cmake ninja libmd python \
            brotli freetype2 libjpeg-turbo nss libseccomp openssl tesseract-data-eng zlib qt6-base
        ;;
    *) exit 2 ;;
esac
