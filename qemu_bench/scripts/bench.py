#!/usr/bin/env python3
# Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
# SPDX-License-Identifier: BSD-3-Clause-Clear
"""Time guest programs on hexagon-sim and qemu-system-hexagon.

Runs the programs that qemu_bench/GNUmakefile built, one at a time, and
records the host wall-clock time of each simulator process in a JSON file.
"""

import argparse
import datetime
import json
import os
import platform as host_platform
import re
import shlex
import shutil
import signal
import statistics
import subprocess
import sys
import time
from pathlib import Path

BENCH = Path(__file__).resolve().parent.parent
ROOT = BENCH.parent
BUILD = BENCH / "build"
H2_MACHINE = "qcs6490-cdsp"
# The QEMU in the SDK, which runs QuRT and Standalone OS programs.  SDK 6.7.0.0
# ships none, so an older SDK's is the fallback.
SDK_QEMU_PATH = "tools/Tools/QEMUHexagon/bin/qemu-system-hexagon"
FALLBACK_SDK_QEMU = Path("/opt/Hexagon_SDK/6.4.0.2") / SDK_QEMU_PATH

PLATFORMS = ("standalone", "hlx", "qurt", "h2", "linux")
TARGETS = ("sim", "qemu")

# QEMU machines to try, in order: different QEMU builds name them differently.
MACHINES = {
    "standalone": ("V73NA_1024", "V73NC_1"),
    "hlx": ("V85NA_1", "V85QA_1"),
    "qurt": ("V73NA_1024", "V73NC_1"),
    "h2": (H2_MACHINE,),
    "linux": (H2_MACHINE,),
}

# Iteration counts: each kernel runs its one-time work (start-up, a scalar
# reference result, verification) once, then the HVX or HMX operation N times.
# These N make the one-time work a small part (about 10% at most) of every run,
# so the time ratio is that of the kernel.  Runs take 5 s to 4 minutes.
STANDALONE_CASES = {
    "bench_avgpool_i8": 12000, "bench_avgpool_fp16": 1600,
    "bench_avgpool_fp32": 1600,
    "bench_conv_i8": 4700, "bench_conv_fp16": 7500, "bench_conv_fp32": 5800,
    "bench_matmul_i8": 870, "bench_matmul_fp16": 540,
    "bench_matmul_fp32": 170,
    "bench_matmul_hmx_i8": 60000, "bench_matmul_hmx_fp16": 11000,
    "bench_relu_i8": 54000, "bench_relu_fp16": 19000, "bench_relu_fp32": 12000,
    "bench_softmax_i8": 390, "bench_softmax_fp16": 490,
    "bench_softmax_fp32": 500,
    "bench_tanh_i8": 650, "bench_tanh_fp16": 1200, "bench_tanh_fp32": 740,
}
# HLX needs v85, which the SDK's QEMU does not have, so it uses the QEMU in
# PATH.
HLX_CASES = {
    "bench_avgpool_hlx_i16": 10000, "bench_conv_hlx_i16": 2200,
    "bench_matmul_hlx_i16": 2400, "bench_relu_hlx_i16": 12000,
    "bench_softmax_hlx_i16": 5000, "bench_tanh_hlx_i16": 11000,
}
OS_CASES = {
    "os_thread": 500, "os_pingpong": 5000, "os_mutex": 2000,
    "os_sleep": 20, "os_mem": 500, "os_hvx": 500,
}
# Linux: boot, run these inside the guest (nothing for "boot"), power off.
LINUX_CASES = {
    "boot": "",
    "boot_test": "os_thread:20,os_pingpong:200,os_mutex:100,os_sleep:5,"
                 "os_mem:20,os_hvx:20,bench_relu_i8:100",
}


class Case:
    def __init__(self, platform, name, arg=None, expect=None):
        self.platform = platform
        self.name = name
        self.arg = arg  # iteration count, or the Linux bench.run list
        self.expect = expect or rf"^{re.escape(name)}: PASS"

    @property
    def id(self):
        return f"{self.platform}/{self.name}"


def all_cases(scale):
    def scaled(n):
        return max(1, round(n * scale))

    cases = [Case("standalone", name, scaled(n))
             for name, n in STANDALONE_CASES.items()]
    cases += [Case("hlx", name, scaled(n)) for name, n in HLX_CASES.items()]
    for plat in ("qurt", "h2"):
        cases += [Case(plat, name, scaled(n)) for name, n in OS_CASES.items()]
    functional = ["qurt/qurt_functional", "h2/h2_functional",
                  "h2/h2_functional_nohmx"]
    for entry in functional:
        plat, name = entry.split("/")
        cases.append(Case(plat, name, expect=rf"^PASS {name}\b"))
    cases += [Case("linux", name, run, expect=r"^PASS bench-init")
              for name, run in LINUX_CASES.items()]
    return cases


class Setup:
    """Paths to the simulators and the per-platform command lines."""

    def __init__(self, args):
        self.sdk = Path(args.sdk)
        self.tools = self.sdk / "tools/HEXAGON_Tools/21.0.04/Tools"
        self.sim = Path(args.sim or self.tools / "bin/hexagon-sim")
        self.sim_args = shlex.split(args.sim_args)
        self.qemu_args = shlex.split(args.qemu_args)
        self.qemu = {}
        sdk_qemu = next((q for q in (self.sdk / SDK_QEMU_PATH,
                                     FALLBACK_SDK_QEMU) if q.exists()), None)
        for plat in PLATFORMS:
            chosen = (getattr(args, f"qemu_{plat}") or args.qemu or
                      os.environ.get("QEMU"))
            if not chosen and plat in ("standalone", "qurt") and sdk_qemu:
                chosen = str(sdk_qemu)
            chosen = chosen or "qemu-system-hexagon"
            self.qemu[plat] = shutil.which(chosen) or chosen
        self.machine_override = dict(m.split("=", 1) for m in args.machine)
        self._machines = {}

    def machine(self, plat):
        if plat in self.machine_override:
            return self.machine_override[plat]
        qemu = self.qemu[plat]
        if qemu not in self._machines:
            try:
                out = subprocess.run([qemu, "-M", "help"], text=True,
                                     capture_output=True, timeout=60).stdout
            except (OSError, subprocess.TimeoutExpired):
                out = ""
            self._machines[qemu] = {line.split()[0]
                                    for line in out.splitlines()[1:]
                                    if line.strip()}
        return next((m for m in MACHINES[plat] if m in self._machines[qemu]),
                    None)

    def program(self, case):
        """The files a case needs, the program (or loader) first."""
        h2 = ROOT / "h2_builds/build" / H2_MACHINE
        if case.platform == "linux":
            lx = BUILD / "linux"
            return [lx / "loadlinux", lx / "vmlinux.bin", lx / "base.dtb"]
        if case.name == "qurt_functional":
            return [ROOT / "qurt_tests/build/v73" / case.name]
        if case.name.startswith("h2_functional"):
            return [ROOT / "h2_tests/build" / H2_MACHINE / case.name,
                    h2 / "booter"]
        exe = BUILD / case.platform / case.name
        return [exe, h2 / "booter"] if case.platform == "h2" else [exe]

    def cosim(self, workdir, csr_base, irq, vic_base):
        iss = self.tools / "lib/iss"
        cfg = workdir / "q6ss.cfg"
        cfg.write_text(
            f"{iss}/qtimer.so --csr_base={csr_base} --irq_p={irq} "
            f"--freq=19200000 --cnttid=1\n{iss}/l2vic.so 32 {vic_base}\n")
        return cfg

    def command(self, case, target, workdir):
        files = [str(f) for f in self.program(case)]
        args = [str(case.arg)] if case.arg is not None else []
        plat = case.platform

        if plat == "linux":
            files = [files[0], str(linux_image(case, workdir))]
            args = []

        if target == "sim":
            sim = [str(self.sim), *self.sim_args, "--simulated_returnval"]
            if plat == "standalone":
                return sim + ["-mv73", "--", files[0], *args]
            if plat == "hlx":
                return sim + ["-mv85na_1", "--", files[0], *args]
            if plat == "qurt":
                qurt = self.sdk / "rtos/qurt/computev73"
                cfg = self.cosim(workdir, "0xFC900000", 3, "0xFC910000")
                osam = workdir / "osam.cfg"
                osam.write_text(f"{qurt}/debugger/lnx64/qurt_model.so\n")
                return sim + [
                    "-mv73na_1", "--usefs", str(Path(files[0]).parent),
                    "--cosim_file", str(cfg), "--l2tcm_base", "0xd800",
                    "--subsystem_base", "0xFC90", "--rtos", str(osam),
                    str(qurt / "sdksim_bin/runelf.pbn"),
                    "--", files[0], *args, "--"]
            # h2 and Linux: the same platform as h2's own timer_v*.cfg
            cfg = self.cosim(workdir, "0xfe280000", 2, "0xfe290000")
            sim += ["-mv68n_1024", "--nullptr", "0", "--subsystem_base",
                    "0xfe28", "--cosim_file", str(cfg), "--"]
            if plat == "linux":
                return sim + files
            return sim + [files[1], files[0], *args]

        qemu = [self.qemu[plat], "-M", self.machine(plat), "-display", "none",
                "-monitor", "none", "-serial", "stdio", *self.qemu_args]
        if plat in ("standalone", "hlx"):
            return qemu + ["-kernel", files[0], "-append", " ".join(args)]
        if plat == "qurt":
            runelf = self.sdk / ("rtos/qurt/computev73/sdksim_bin/runelf.pbn")
            return qemu + ["-kernel", str(runelf),
                           "-append", " ".join([files[0], *args])]
        if plat == "linux":
            bios, guest = files[0], ["loadlinux", files[1]]
        else:
            bios, guest = files[1], ["booter", files[0], *args]
        semi = ",".join(["enable=on,target=native"] +
                        [f"arg={a}" for a in guest])
        return qemu + ["-bios", bios, "-semihosting-config", semi]


def linux_image(case, workdir):
    """vmlinux.bin with this case's device tree where head.S leaves room."""
    lx = BUILD / "linux"
    dtb = workdir / "case.dtb"
    shutil.copy(lx / "base.dtb", dtb)
    bootargs = "mem=240M lpj=89124080 rdinit=/init"
    if case.arg:
        bootargs += f" bench.run={case.arg}"
    subprocess.run(["fdtput", "-t", "s", str(dtb), "/chosen", "bootargs",
                    bootargs], check=True)
    image = bytearray((lx / "vmlinux.bin").read_bytes())
    blob = dtb.read_bytes()
    if any(image[0x1200:0x1200 + len(blob)]):
        sys.exit("vmlinux.bin has no room for the device tree at 0x1200")
    image[0x1200:0x1200 + len(blob)] = blob
    path = workdir / "image.bin"
    path.write_bytes(image)
    return path


def run_once(cmd, workdir, log, timeout):
    """Run cmd, returning (exit code or None on timeout, wall seconds)."""
    with open(log, "wb") as out:
        start = time.monotonic()
        proc = subprocess.Popen(cmd, cwd=workdir, stdin=subprocess.DEVNULL,
                                stdout=out, stderr=subprocess.STDOUT,
                                start_new_session=True)
        try:
            rc = proc.wait(timeout)
        except subprocess.TimeoutExpired:
            rc = None
        finally:
            if proc.poll() is None:
                os.killpg(proc.pid, signal.SIGKILL)
                proc.wait()
        return rc, time.monotonic() - start


def passed(case, rc, log):
    text = log.read_text(errors="replace")
    return (rc == 0 and re.search(case.expect, text, re.M) is not None and
            not re.search(r"^FAIL|: FAIL$", text, re.M))


def run_case(setup, case, target, repeat, timeout):
    workdir = BUILD / "run" / case.platform / case.name / target
    workdir.mkdir(parents=True, exist_ok=True)
    missing = [str(f) for f in setup.program(case) if not f.exists()]
    if missing:
        return {"status": "not-built", "missing": missing, "wall_s": []}
    if target == "qemu" and not setup.machine(case.platform):
        return {"status": "unsupported",
                "reason": f"{setup.qemu[case.platform]} has none of the "
                          f"machines {', '.join(MACHINES[case.platform])}",
                "wall_s": []}

    cmd = setup.command(case, target, workdir)
    log = workdir / "output.log"
    walls = []
    for _ in range(repeat):
        try:
            rc, wall = run_once(cmd, workdir, log, timeout)
        except OSError as err:
            return {"status": "error", "reason": str(err), "wall_s": []}
        walls.append(round(wall, 4))
        if rc is None:
            status = "timeout"
        else:
            status = "pass" if passed(case, rc, log) else "fail"
        if status != "pass":
            break

    return {
        "status": status,
        "exit_code": rc,
        "wall_s": walls,
        "wall_s_min": min(walls),
        "wall_s_median": round(statistics.median(walls), 4),
        "command": shlex.join(cmd),
        "log": str(log),
    }


def version(binary):
    try:
        done = subprocess.run([str(binary), "--version"], text=True,
                              capture_output=True, timeout=60)
    except (OSError, subprocess.TimeoutExpired):
        return None
    # QEMU writes to stdout, hexagon-sim to stderr.
    text = done.stdout.strip() or done.stderr.strip()
    return text.splitlines()[0] if text else None


def compiler_cpu():
    """The host CPU as a C compiler names it for native code, and that
    compiler's version, or (None, None)."""
    x86 = host_platform.machine() in ("x86_64", "i686")
    option = "-march" if x86 else "-mcpu"
    for name in ("clang", "gcc", "cc"):
        compiler = shutil.which(name)
        if not compiler:
            continue
        try:
            run = subprocess.run(
                [compiler, f"{option}=native", "-###", "-E", "-x", "c",
                 os.devnull], text=True, capture_output=True, timeout=60)
        except (OSError, subprocess.TimeoutExpired):
            continue
        # clang prints "-target-cpu" "NAME"; gcc gives its cc1 -march=NAME
        # or -mcpu=NAME+features.
        found = re.search(r'"-target-cpu" "([^"]+)"', run.stderr) or \
            re.search(rf'\bcc1\b.*?\s"?{option}=([^\s"+]+)', run.stderr)
        # Skip answers that do not identify the host.
        if run.returncode == 0 and found and \
           not re.match(r"generic|native|hexagon|x86-64$", found[1]):
            return found[1], version(compiler)
    return None, None


def host_cpu():
    """The host CPU: model name, microarchitecture and identification."""
    try:
        out = subprocess.run(["lscpu"], text=True, capture_output=True,
                             timeout=60, env={**os.environ, "LC_ALL": "C"}
                             ).stdout
    except (OSError, subprocess.TimeoutExpired):
        out = ""
    fields = dict(re.findall(r"^\s*([^:\n]+):[ \t]*(.*)$", out, re.M))
    uarch, source = compiler_cpu()
    if not uarch:
        # The kernel's name for the core, which it has for Intel hosts (two
        # for a hybrid CPU).
        names = Path("/sys/bus/event_source/devices").glob(
            "cpu*/caps/pmu_name")
        uarch = ", ".join(sorted({n.read_text().strip() for n in names}))
        source = "kernel pmu_name" if uarch else None
    return {
        "model": fields.get("Model name"),
        "uarch": uarch or None,
        "uarch_source": source,
        "arch": host_platform.machine(),
        "vendor": fields.get("Vendor ID"),
        "family": fields.get("CPU family"),
        "model_number": fields.get("Model"),
        "stepping": fields.get("Stepping"),
    }


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--platform", action="append", choices=PLATFORMS,
                    help="platform to run; repeatable (default: all)")
    ap.add_argument("--filter", metavar="REGEX",
                    help="run cases whose platform/name matches")
    ap.add_argument("--target", action="append", choices=TARGETS,
                    help="simulator to run; repeatable (default: both)")
    ap.add_argument("--list", action="store_true", help="list cases and exit")
    ap.add_argument("--repeat", type=int, default=1,
                    help="runs per case and simulator (default: 1)")
    ap.add_argument("--scale", type=float, default=1.0,
                    help="multiply every iteration count")
    ap.add_argument("--timeout", type=float, default=900,
                    help="seconds allowed per run (default: 900)")
    ap.add_argument("-o", "--output", type=Path, help="JSON file to write "
                    "(default: results/bench-<time>.json)")
    ap.add_argument("--sdk", default="/opt/Hexagon_SDK/6.7.0.0")
    ap.add_argument("--sim", help="hexagon-sim (default: from --sdk)")
    ap.add_argument("--sim-args", default="", metavar="ARGS",
                    help="extra hexagon-sim options, e.g. --sim-args=--timing")
    ap.add_argument("--qemu", help="qemu-system-hexagon for every platform "
                    "(default: $QEMU, else the SDK's, or the 6.4.0.2 "
                    "SDK's, for standalone and qurt and the one in PATH for "
                    "hlx, h2 and linux)")
    for plat in PLATFORMS:
        ap.add_argument(f"--qemu-{plat}", metavar="QEMU",
                        help=f"qemu-system-hexagon for {plat} only")
    ap.add_argument("--qemu-args", default="", metavar="ARGS",
                    help="extra QEMU options")
    ap.add_argument("--machine", action="append", default=[],
                    metavar="PLATFORM=NAME", help="QEMU machine to use")
    args = ap.parse_args()
    if args.repeat < 1:
        ap.error("--repeat must be at least 1")

    cases = [c for c in all_cases(args.scale)
             if c.platform in (args.platform or PLATFORMS) and
             (not args.filter or re.search(args.filter, c.id))]
    if args.list:
        for case in cases:
            print(case.id, "" if case.arg is None else case.arg)
        return 0
    if not cases:
        ap.error("no case matches")

    setup = Setup(args)
    targets = args.target or list(TARGETS)
    now = datetime.datetime.now(datetime.timezone.utc)
    output = args.output or \
        BENCH / "results" / f"bench-{now:%Y%m%d-%H%M%S}.json"
    output.parent.mkdir(parents=True, exist_ok=True)

    qemus = {setup.qemu[c.platform] for c in cases} if "qemu" in targets \
        else set()
    report = {
        "schema": 1,
        "started": now.isoformat(timespec="seconds"),
        "host": {"system": host_platform.platform(), "cpus": os.cpu_count(),
                 "cpu": host_cpu(),
                 "load_average_at_start": os.getloadavg()},
        "hexagon_sim": {"path": str(setup.sim), "version": version(setup.sim),
                        "args": setup.sim_args},
        "qemu": {q: version(q) for q in sorted(qemus)},
        "qemu_args": setup.qemu_args,
        "repeat": args.repeat,
        "scale": args.scale,
        "results": [],
    }

    def cell(r):
        if not r:
            return "-"
        if r["status"] == "pass":
            return f"{r['wall_s_median']:.3f}"
        return r["status"].upper()

    print(f"{'case':34} {'sim(s)':>12} {'qemu(s)':>12} {'sim/qemu':>9}")
    bad = 0
    for case in cases:
        entry = {"platform": case.platform, "name": case.name,
                 "arg": case.arg}
        print(f"{case.id:34} ", end="", flush=True)
        for target in TARGETS:
            if target not in targets:
                continue
            result = run_case(setup, case, target, args.repeat, args.timeout)
            if target == "qemu":
                result["qemu"] = setup.qemu[case.platform]
            entry[target] = result
            bad += result["status"] != "pass"
        sim, qemu = entry.get("sim"), entry.get("qemu")
        if sim and qemu and sim["status"] == qemu["status"] == "pass":
            entry["sim_over_qemu"] = round(
                sim["wall_s_median"] / qemu["wall_s_median"], 3)
        ratio = entry.get("sim_over_qemu")
        print(f"{cell(sim):>12} {cell(qemu):>12} "
              f"{'' if ratio is None else f'{ratio:.2f}':>9}", flush=True)
        report["results"].append(entry)
        # Written after every case, so an interrupted run keeps its results.
        output.write_text(json.dumps(report, indent=2) + "\n")

    print(f"\nresults: {output}")
    if bad:
        print(f"{bad} run(s) did not pass; see each result's \"log\"")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
