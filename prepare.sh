#!/usr/bin/env bash
# Prepare a fresh upstream tree, build and test. No ADB or fastboot calls.
set -euo pipefail
cd "$(dirname "$0")"
base=$(realpath -m "${1:-$HOME/kotost-build}")
if [[ "$base" =~ [[:space:]] || "$base" == /mnt/* ]]; then
    echo 'Choose a native Linux directory without spaces, e.g. ~/kotost-build' >&2
    exit 1
fi
mkdir -p "$base"
exec 9>"$base/.lock"
flock -n 9 || { echo 'Build directory busy' >&2; exit 1; }
mu=
if [[ -n ${2:-} ]]; then
    mu=$(realpath "$2")
    echo "5d268228b62433a403d27a53337f4b59879f5167d1f34bce1b6d3ab57dcb89b7  $mu" | sha256sum -c -
fi
fetch() {
    local url=$1 file=$2 sum=$3
    if [[ ! -f $file ]]; then
        curl -fL --retry 3 "$url" -o "$file.part"
        echo "$sum  $file.part" | sha256sum -c -
        mv "$file.part" "$file"
    fi
    echo "$sum  $file" | sha256sum -c -
}
bash check.sh
fetch https://cdn.kernel.org/pub/linux/kernel/v7.x/linux-7.4.tar.xz "$base/linux-7.4.tar.xz" \
    59e4a4492710120c2bbbb4308a230137d40e5c3addfda656ef443153f02c5db6
alpine=alpine-minirootfs-3.25.1-aarch64.tar.gz
fetch "https://dl-cdn.alpinelinux.org/alpine/v3.25/releases/aarch64/$alpine" "$base/$alpine" \
    ec3045bc27d4fdb0a6f4405f7f8a71058477832225c03f853f062e949d442964
run=$(mktemp -d "$base/run.XXXXXXXX")
echo "Build directory: $run"
mkdir "$run/kit"
# Keep source paths intact in the build copy. Never copy firmware or local logs.
cp --parents -- check.sh BootShim/*.S Common/Loader/*.[cS] Common/Init/*.[ch] \
    Platforms/Nothing/MetroidPkg/Drivers/Touch/*.[ch] \
    Silicon/Qualcomm/SM8735Pkg/Drivers/{Monitor,Usb}/*.[ch] \
    Resources/Configs/*.fragment Resources/DTBs/*.dts Resources/Pictures/BootLogo.bmp \
    Resources/Scripts/*.{py,sh} Resources/Tests/test-*.{c,py,sh} "$run/kit/"
cp tools/Read-MetroidUsb.ps1 "$run/kit/"
cp "$base/$alpine" "$run/kit/"
tar -xf "$base/linux-7.4.tar.xz" -C "$run"
python3 "$run/kit/Resources/Scripts/install.py" "$run/linux-7.4"
cd "$run/kit"
bash Resources/Scripts/rebuild.sh "$run" "$mu"
if [[ -z $mu ]]; then
    sha256sum Image board.dtb loader.efi > SHA256SUMS
    echo "QEMU screenshot: $run/phone/qemu.ppm"
    echo "USB test transcript: $run/kit/usb-loopback.log"
else
    sha256sum Metroid-Usb7-Linux-7.4.img > SHA256SUMS
fi
sha256sum -c SHA256SUMS
echo "Verified kit: $PWD"
