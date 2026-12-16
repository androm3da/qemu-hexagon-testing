# qemu_bench: qemu-system-hexagon against hexagon-sim

Runs the same guest programs on `hexagon-sim` (the reference) and
`qemu-system-hexagon`, checks each one's result, and records the **host
wall-clock time** of every simulator process in a JSON file.  It is not part of
CI.

```
make -C qemu_bench run                        # build everything, run everything
make -C qemu_bench run PLATFORMS="qurt h2"    # some platforms only
make -C qemu_bench run ARGS="--repeat 5"      # options for scripts/bench.py

# after building, bench.py can be run directly
qemu_bench/scripts/bench.py --list
qemu_bench/scripts/bench.py --filter matmul --qemu ~/qemu/build/qemu-system-hexagon
```

## What runs

| platform     | programs | how it boots |
|--------------|----------|--------------|
| `standalone` | the HVX and HMX compute kernels in `hvx/` and `hmx/` | Standalone OS with semihosting, v73 |
| `hlx`        | the HLX compute kernels in `hlx/` | Standalone OS with semihosting, v85 |
| `qurt`       | `os/os_*.c` and `qurt_tests/qurt_functional` | SDK `runelf.pbn`, v73 |
| `h2`         | `os/os_*.c`, `h2_functional`, `h2_functional_nohmx` | h2 `booter` for `qcs6490-cdsp`, v68 |
| `linux`      | `boot`: start Linux and power off.  `boot_test`: run a short pass of the `os_*` programs and one HVX kernel first | h2 `loadlinux` and a kernel for `qcs6490-cdsp`, v68 |

The `hlx` programs do the graph operations of the `standalone` ones (avgpool,
conv, matmul, relu, softmax, tanh) on the HLX unit that v85 added.  HLX is not
HVX with different registers, so they are not ports of the HVX kernels:

* It computes on 16-bit integers only (a vector is 1024 lanes of 2KB, with
  32-bit accumulators in register pairs) and works on VTCM, so there is one
  `i16` kernel per operation, not the `i8`, `fp16` and `fp32` of the HVX ones.
* It cannot move data between lanes.  avgpool and conv get their neighbours
  from copies of the image made once before the timed loop (an even and an odd
  column plane, three planes each shifted one column), and softmax runs over
  the rows of every column at once.
* It has no exp, divide or table lookup big enough for either, so tanh and
  softmax build `2^-y` from a polynomial and a shift, and divide by long
  division (`hlx/hlx_math.h`).  A scalar twin of each step computes the
  expected result, which must match bit for bit.
* `qhl_hlx` has only elementwise functions (abs, add, ceil, floor, round,
  sign), none of the operations above, so these are hand-written.

The `os_*` programs are the same source on QuRT, h2 and Linux (`os/bos.h` maps
them to each OS):

| program       | exercises |
|---------------|-----------|
| `os_thread`   | thread creation and exit |
| `os_pingpong` | semaphore handoff between two threads: wakeup, context switch |
| `os_mutex`    | lock contention with more threads than hardware threads |
| `os_sleep`    | timed sleeps: timer and interrupt delivery |
| `os_mem`      | map, touch and unmap 64KB: TLB |
| `os_hvx`      | more threads than HVX contexts sharing them |

## Requirements

* Hexagon SDK 6.7.0.0 (`SDK=`): compiler, `hexagon-sim`, QuRT.
* `qemu-system-hexagon`.  SDK 6.7.0.0 ships none, see below.
* For `h2` and `linux`: `h2_builds` clones h2 from GitHub on first use.
* For `linux`: the open source toolchain (`HEXAGON_LINUX_TOOLCHAIN=`, default
  clang+llvm 20.1.4), a clean Linux tree with Hexagon `qcs6490_cdsp_defconfig`
  support (`LINUX_SRC=`, default `~/src/linux`), `gcc`, `dtc` and `fdtput`.

## Which QEMU

`--qemu PATH` (or `$QEMU`) selects one QEMU for everything, and
`--qemu-<platform>` overrides it for one platform.  Without either,
`standalone` and `qurt` use the QEMU in `--sdk` if it has one.  SDK 6.7.0.0
has none, so they use the SDK 6.4.0.2 one if it is installed.  `hlx`,
`h2` and `linux` use the one in `PATH`: they need the `V85NA_1` and
`qcs6490-cdsp` machines, which the SDK QEMU does not have.  The machine is
picked from what `-M help` lists; `--machine <platform>=<name>` overrides it.  The JSON records the binary and
version used for each result.

## Results

`results/bench-<UTC time>.json`, or `-o FILE`.  It is rewritten after every
case, so an interrupted run keeps what finished.

```json
{
  "schema": 1,
  "started": "...",
  "host": {"system": "...", "cpus": 0, "load_average_at_start": [...],
           "cpu": {"model": "...", "uarch": "...", "uarch_source": "...", ...}},
  "hexagon_sim": {...}, "qemu": {...},
  "repeat": 1, "scale": 1.0,
  "results": [
    {
      "platform": "h2", "name": "os_sleep", "arg": 100,
      "sim":  {"status": "pass", "exit_code": 0, "wall_s": [...],
               "wall_s_min": 0.0, "wall_s_median": 0.0,
               "command": "...", "log": "..."},
      "qemu": {"...": "...", "qemu": "/path/to/qemu-system-hexagon"},
      "sim_over_qemu": 0.0
    }
  ]
}
```

`status` is `pass`, `fail` (non-zero exit or the program did not report
success), `timeout`, `error`, `unsupported` (no suitable QEMU machine) or
`not-built`.  `sim_over_qemu` is given only when both passed.  A failing case
does not stop the run, and `bench.py` then exits with status 1.

## Graph

`make plot` graphs the newest results file, and `scripts/plot.py FILE` any
other.  It writes a PNG and an SVG beside the JSON file, with the host time of
each case on both simulators.  It needs matplotlib.

`host.cpu.uarch` is the name the host's `clang` or `gcc` gives the CPU for
`-march=native` (`-mcpu=native` off x86), such as `skylake-avx512`.  A compiler
older than the CPU may name an earlier core.  With no host compiler it is the
Linux kernel's name, which only Intel hosts have.

## Reading the numbers

* The time is that of the whole simulator process: start-up, loading, boot and
  the program.
* A Standalone OS kernel computes a scalar reference once, runs the HVX, HMX
  or HLX operation N times and checks the result.  N is chosen so that the one-time
  work is about 10% of the run at most.  At small N the ratio describes that
  scalar code instead: it is very different for fp16 matrix multiplication.
* The `os_*` and Linux cases are shorter, and start-up or boot is a visible part
  of them.  `--scale` multiplies every iteration count.
* The whole suite takes about half an hour, most of it in `hexagon-sim`.
  `--scale 0.01` is a quick check that everything still passes.
* Runs are sequential.  Use an idle machine, and `--repeat` to see the noise.
* `--qemu-args='-accel tcg,thread=single'` separates failures and costs that
  come from running guest hardware threads in parallel.
* `os_sleep` sleeps for a fixed amount of guest time, so it compares how each
  simulator advances guest time while idle, not how fast it executes.
* `hexagon-sim` runs without `--timing`.  `--sim-args=--timing` adds it, and is
  much slower.
* A booted Linux has no console on `hexagon-sim`.  The guest's `/init` writes to
  a page of memory above its RAM, and `loadlinux` prints that page after Linux
  powers off (`linux/init.c`, `linux/loadlinux-bench.patch`).  Both simulators
  boot the same loader, kernel image and device tree.

## linux-user builds of the compute kernels

`scripts/build.sh` builds `hvx/` and `hmx/` (and, with `KERNELS=hlx`, `hlx/`
for Standalone OS on v85) for `hexagon-unknown-linux-musl`
into `output/` (CI packages these), and `scripts/run.sh` runs them under
`qemu-hexagon`.  `TARGET=standalone scripts/build.sh` builds the Standalone OS
versions used here.
