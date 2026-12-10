#!/usr/bin/env bash
#
# Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
#
# SPDX-License-Identifier: BSD-3-Clause-Clear
#
# build_linux_boot.sh <out-dir>
# Build what the Linux boot benchmarks need:
#   <out-dir>/vmlinux.bin  kernel with an initramfs of init and the programs
#   <out-dir>/base.dtb     its device tree, without the devices that only
#                          QEMU models; bench.py embeds it, with each case's
#                          command line, into a copy of vmlinux.bin
#   <out-dir>/loadlinux    h2 plus its Linux loader, patched for benchmarking
# The same three run on hexagon-sim and qemu-system-hexagon.
#
# Environment: LINUX_SRC, a clean Linux tree with Hexagon qcs6490-cdsp support;
# HEXAGON_LINUX_TOOLCHAIN (bin directory); SDK, TOOLS, H2_MACHINE.  Needs
# dtc and fdtput on the host.

set -euo pipefail

here="$(cd "$(dirname "$0")/.." && pwd)"
root="$(dirname "$here")"
out=${1:?usage: build_linux_boot.sh <out-dir>}
mkdir -p "$out"
out="$(cd "$out" && pwd)"

SDK=${SDK:-/opt/Hexagon_SDK/6.7.0.0}
TOOLS=${TOOLS:-$SDK/tools/HEXAGON_Tools/21.0.04/Tools}
LINUX_SRC=${LINUX_SRC:-$HOME/src/linux}
TC=${HEXAGON_LINUX_TOOLCHAIN:-/opt/clang+llvm-20.1.4-cross-hexagon-unknown-linux-musl/x86_64-linux-gnu/bin}
H2_MACHINE=${H2_MACHINE:-qcs6490-cdsp}
. "$root/h2_builds/configs/$H2_MACHINE.mk"
DEFCONFIG=qcs6490_cdsp_defconfig
DTB=qcs6490-cdsp.dtb

# The guest's report page: just above its 240MB of RAM (see the DTB).
CONSOLE_ADDR=0xb0000000
CONSOLE_SIZE=0x10000
# Where in the kernel image head.S leaves room for a device tree.
DTB_OFFSET=0x1200

[ -f "$LINUX_SRC/arch/hexagon/configs/$DEFCONFIG" ] || {
    echo "LINUX_SRC=$LINUX_SRC has no arch/hexagon/configs/$DEFCONFIG" >&2
    exit 1
}

# --- user space --------------------------------------------------------------

user=$out/initramfs
mkdir -p "$user"
cflags=(--target=hexagon-unknown-linux-musl "-mv$ARCHV" -O2 -static
        -mhvx -mhvx-length=128B -I "$here/common" -I "$here/os")
"$TC/clang" "${cflags[@]}" -DBENCH_CONSOLE_ADDR=$CONSOLE_ADDR \
    -DBENCH_CONSOLE_SIZE=$CONSOLE_SIZE "$here/linux/init.c" -o "$user/init"
list=$out/initramfs.list
{
    echo "dir /dev 0755 0 0"
    echo "dir /proc 0755 0 0"
    echo "dir /bin 0755 0 0"
    echo "file /init $user/init 0755 0 0"
    for src in "$here"/os/os_*.c "$here"/hvx/bench_relu_i8.c; do
        name=$(basename "$src" .c)
        extra=()
        case $name in
        bench_*) extra=("$here/common/scalar_ref.c" -I "$here/hvx"
                        -I "$SDK/libs/qhl_hvx/inc/internal") ;;
        esac
        "$TC/clang" "${cflags[@]}" "$src" "${extra[@]}" -lm -lpthread \
            -o "$user/$name"
        echo "file /bin/$name $user/$name 0755 0 0"
    done
} > "$list"

# --- kernel and device tree --------------------------------------------------

obj=$out/kernel
kmake=(make -C "$LINUX_SRC" "O=$obj" ARCH=hexagon "LLVM=$TC/"
       CROSS_COMPILE=hexagon-unknown-linux-musl- HOSTCC=gcc HOSTCXX=g++)
echo "building the kernel (log: $out/kernel.log)"
{
    "${kmake[@]}" "$DEFCONFIG"
    "$LINUX_SRC/scripts/config" --file "$obj/.config" \
        --set-str INITRAMFS_SOURCE "$list"
    "${kmake[@]}" olddefconfig
    "${kmake[@]}" -j"$(nproc)" vmlinux dtbs
} > "$out/kernel.log" 2>&1 || { tail -30 "$out/kernel.log" >&2; exit 1; }
"$TC/llvm-objcopy" -O binary "$obj/vmlinux" "$out/vmlinux.bin"

cp "$obj/arch/hexagon/boot/dts/$DTB" "$out/base.dtb"
# hexagon-sim models none of these, so remove them for both simulators.
for node in clock-controller@a340000 glink-edge@d7c00000 vtcm@9c00000; do
    fdtput -r "$out/base.dtb" "/soc/$node"
done

# --- h2 and loadlinux --------------------------------------------------------

h2=$root/h2_builds/build/$H2_MACHINE
ll=$out/h2-src
rm -rf "$ll"
cp -a "$h2/h2-src" "$ll"
patch -d "$ll" -p1 -s < "$here/linux/loadlinux-bench.patch"
rm -f "$ll"/linux/*.o "$ll"/linux/loadlinux
echo "building loadlinux (log: $out/loadlinux.log)"
PATH=$TOOLS/bin:$PATH make -C "$ll/linux" USE_PKW=0 ARCHV="$ARCHV" \
    NULL_ANGEL_TRAP=1 SHUTDOWN_AFTER_GUEST_EXIT=1 \
    H2K_LOAD_ADDR="$H2K_LOAD_ADDR" H2K_GUEST_START="$H2K_GUEST_START" \
    LINUX_LINK_ADDR="$LINUX_LINK_ADDR" \
    INSTALLPATH="$ll/artifacts/v$ARCHV/opt/install" \
    KERNELPATH="$ll/artifacts/v$ARCHV/opt/build/kernel" \
    EXTRA_CFLAGS="-DBENCH_DTB_OFFSET=$DTB_OFFSET -DBENCH_CONSOLE_ADDR=$CONSOLE_ADDR -DBENCH_CONSOLE_SIZE=$CONSOLE_SIZE" \
    loadlinux > "$out/loadlinux.log" 2>&1 \
    || { tail -30 "$out/loadlinux.log" >&2; exit 1; }
cp "$ll/linux/loadlinux" "$out/loadlinux"

echo "Linux boot benchmarks built into $out"
