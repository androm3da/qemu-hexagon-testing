#!/bin/bash
# Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
# SPDX-License-Identifier: BSD-3-Clause-Clear
#
# package.sh [machine...]
# Collect the built programs into build/dist/, one flat set of files:
#   booter_<machine>        every machine
#   loadlinux_<machine>     the real machines (configs that set LINUX_LINK_ADDR)
#   placements.txt          where each machine's kernel and guest are placed
#   tests/<machine>/        h2_tests guests linked for booter_<machine>
#   tests/qemu-booter/<machine>/   the same, linked for the booter that QEMU
#                           installs as pc-bios/hexagon_booter_<machine>
# and the same files in build/h2-builds.tar.gz.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
machines=("$@")
[ ${#machines[@]} -gt 0 ] || mapfile -t machines < <(cd "$here/configs" && ls *.mk | sed 's/\.mk$//')

SDK=${SDK:-/opt/Hexagon_SDK/6.7.0.0}
export PATH=${TOOLS:-$SDK/tools/HEXAGON_Tools/21.0.04/Tools}/bin:$PATH
tests=$(cd "$here/../h2_tests" && pwd)

# QEMU's own booters (roms/Makefile in QEMU) place the guest here.
qemu_guest_start=0xa2000000
# The machines for which QEMU installs a booter in pc-bios.
qemu_booter_machines=(qcs6490-cdsp sm8975_nsp)

dist=$here/build/dist
rm -rf "$dist" "$here/build/h2-builds.tar.gz"
mkdir -p "$dist"
printf '%-16s %-6s %-12s %-12s %s\n' machine archv kernel guest loadlinux > "$dist/placements.txt"
for m in "${machines[@]}"; do
    ( . "$here/configs/$m.mk"
      install -m 0755 "$here/build/$m/booter" "$dist/booter_$m"
      if [ -n "${LINUX_LINK_ADDR:-}" ]; then
          install -m 0755 "$here/build/$m/loadlinux" "$dist/loadlinux_$m"
      fi
      printf '%-16s %-6s %-12s %-12s %s\n' "$m" "$ARCHV" "$H2K_LOAD_ADDR" \
          "$H2K_GUEST_START" "${LINUX_LINK_ADDR:--}" >> "$dist/placements.txt" )
done

# Guest tests: one set per machine, linked at that machine's guest address.
# They need the machine's h2 install tree, which `make` has just built.
for m in "${machines[@]}"; do
    make -s -C "$tests" MACHINE="$m" all
    mkdir -p "$dist/tests/$m"
    cp "$tests"/build/"$m"/h2_functional* "$dist/tests/$m/"
    rm -f "$dist/tests/$m"/*.o "$dist/tests/$m"/*.link.log
done
for m in "${qemu_booter_machines[@]}"; do
    make -s -C "$tests" MACHINE="$m" GUEST_START=$qemu_guest_start \
        BUILD="$tests/build/$m-qemu-booter" all
    mkdir -p "$dist/tests/qemu-booter/$m"
    cp "$tests"/build/"$m-qemu-booter"/h2_functional* "$dist/tests/qemu-booter/$m/"
    rm -f "$dist/tests/qemu-booter/$m"/*.o "$dist/tests/qemu-booter/$m"/*.link.log
done

tar -C "$here/build" --transform 's,^dist,h2-builds,' -czf "$here/build/h2-builds.tar.gz" dist
echo "dist: $(ls "$dist" | wc -l) files in $dist, tarball $here/build/h2-builds.tar.gz"
