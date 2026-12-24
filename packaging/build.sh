#!/bin/bash
# Builds the package of the system it runs on, as root in a fresh container:  build.sh <folder for the package>
#   docker run --rm -v "$PWD:/src:ro" -v "$PWD/packages:/out" debian:13 bash /src/packaging/build.sh /out
set -euo pipefail
source=$(cd "$(dirname "$0")/.." && pwd)
out=$(realpath -m "${1:?a folder for the package}")
mkdir -p "$out"
. /etc/os-release

case $ID in
debian | ubuntu)
    export DEBIAN_FRONTEND=noninteractive
    apt-get update -q
    apt-get install -qy --no-install-recommends cmake ninja-build g++ g++-multilib dpkg-dev file git \
        qt6-base-dev qt6-declarative-dev qt6-declarative-private-dev qt6-svg-dev qt6-declarative-dev-tools libvulkan-dev \
        qml6-module-qtcore qml6-module-qtquick qml6-module-qtquick-dialogs qml6-module-qtquick-templates
    generator=DEB
    ;;
fedora)
    dnf install -qy cmake ninja-build gcc-c++ rpm-build git glibc-devel.i686 libgcc.i686 libstdc++-static \
        libstdc++-static.i686 libatomic libatomic.i686 qt6-qtdeclarative-devel qt6-qtsvg-devel vulkan-headers vulkan-loader-devel
    generator=RPM
    ;;
arch)
    printf '[multilib]\nInclude = /etc/pacman.d/mirrorlist\n' >> /etc/pacman.conf
    pacman -Syu --noconfirm --needed base-devel cmake ninja qt6-declarative qt6-svg vulkan-headers vulkan-icd-loader \
        polkit hicolor-icon-theme lib32-glibc lib32-gcc-libs
    # makepkg does not work as root. The driver is only needed to run the app.
    useradd -m -d /builder builder
    cp -r "$source" /builder/nvapp
    chown -R builder /builder/nvapp
    cd /builder/nvapp/packaging
    runuser -u builder -- env PKGEXT=.pkg.tar.zst PACKAGER="nvapp contributors <noreply@nvapp.invalid>" makepkg --nodeps --noconfirm
    cp ./*.pkg.tar.zst "$out"
    exit
    ;;
*)
    echo "No package for $ID" >&2
    exit 1
    ;;
esac

build=$(mktemp -d)
cmake -S "$source" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build "$build"
test -f "$build/libVkLayer_nvapp32.so" # the layer for games with 32 bits
ctest --test-dir "$build" --output-on-failure
(cd "$build" && cpack -G $generator -B "$build/package")
cp "$build"/package/*.${generator,,} "$out"
