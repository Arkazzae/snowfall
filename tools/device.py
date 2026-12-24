"""Build the prepared FM1 source tree with the JieLi Linux toolchain."""

import hashlib
import json
import os
import re
import subprocess
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

tc = Path(os.environ["JIELI_TOOLCHAIN"])
prefix = [os.environ["JIELI_RUN"]] if os.getenv("JIELI_RUN") else []
out = Path("build/device")
out.mkdir(parents=True, exist_ok=True)


def digest(p):
    return hashlib.sha256(Path(p).read_bytes()).hexdigest()


for name, expected in json.loads(Path("sdk/manifest.json").read_text())["files"].items():
    if digest(name) != expected:
        raise SystemExit("SDK checksum mismatch: " + name)
product = re.search(r'#define FM1_UPDATE_PRODUCT "(.*?)"', Path("app/version.h").read_text())[1]
files = sorted(p for p in Path("app").rglob("*") if p.is_file())
ident = ["Snowfall-linux", digest("sdk/manifest.json")] + [str(p) + ":" + digest(p) for p in files]
build = hashlib.sha256("\n".join(ident).encode()).digest()
identity = out / "identity.c"
identity.write_text(
    '#include "layout.h"\nconst struct fm1_firmware_layout fm1_layout={536576U,7U};\n'
    "const unsigned char fm1_build_id[32]={" + ",".join(map(str, build)) + "};\n"
    'const unsigned char fm1_update_identity[27]="' + product + '";\n'
)


def run(tool, *args):
    group = "pi32v2" if tool in ("clang", "ld") else "common"
    return subprocess.check_output(prefix + [tc / group / "bin" / tool, *args], text=True)


flags = [
    "-target",
    "pi32v2",
    "-integrated-as",
    "-mcpu=r3",
    "-mfprev1",
    "-Wuninitialized",
    "-Wno-invalid-noreturn",
    "-fno-common",
    "-fno-lto",
    "-fallow-pointer-null",
    "-fprefer-gnu-section",
    "-femulated-tls",
    "-Wno-shift-negative-value",
    "-Wframe-larger-than=2560",
    "-fms-extensions",
    "-fno-unwind-tables",
    "-ffunction-sections",
    "-fdata-sections",
    "-mllvm",
    "-pi32v2-large-program=true",
    "-D__GCC_PI32V2__",
    "-fwrapv",
    "-fno-fast-math",
    "-ffp-contract=off",
    "-Wall",
    "-Wno-unused-function",
    "-Isdk/include",
    "-Isdk/include/libc",
    "-Iapp/synth",
    "-Isdk/config",
    "-Iapp",
    "-Iapp/board",
]
sources = [p for p in files if p.suffix == ".c" and "synth" not in p.parts] + [identity]


def compile_unit(p):
    obj = out / (str(p).replace("/", "_") + ".o")
    opt = "-O2" if p.name in ("engine.c", "audio.c", "audio_output.c", "panel.c") else "-Oz"
    run("clang", *flags, opt, "-c", p, "-o", obj)
    return obj


with ThreadPoolExecutor(5) as pool:
    objs = list(pool.map(compile_unit, sources))
ld = Path("sdk/config/linker.ld.in").read_text()
linker = out / "linker.ld"
linker.write_text(
    ld.replace("@SBC_DECODER@", "sbc_decoder\n")
    .replace("@ACL_TX_EXTRA@", " + 1024")
    .replace("@ACL_RX_EXTRA@", " + 4096")
)
elf = out / "snowfall.elf"
keep = [
    "connectivity_wl82_bluetooth_start",
    "audio_app_bluetooth_open",
    "bt_get_local_name",
    "bt_get_mac_addr",
]
run(
    "ld",
    "-o",
    elf,
    *objs,
    "--sort-common",
    "--start-group",
    "--whole-archive",
    "sdk/lib/libfm1_engine.a",
    "--no-whole-archive",
    "sdk/lib/libc.a",
    "sdk/lib/libcompiler_rt.a",
    "--end-group",
    "--gc-sections",
    "-T",
    linker,
    "-Map=" + str(out / "firmware.map"),
    *["--undefined=" + k for k in keep],
)
report = run("objdump", "-h", elf)
print(report, flush=True)


def audio_stays_in_ram():
    """Flash erases stall code and data fetched from Flash. The emulator can't
    see that, so walk everything snow_render calls and reject Flash addresses."""
    size, start = re.search(r"\s\.text\s+([0-9a-f]+)\s+([0-9a-f]+)", report).groups()
    low, high = int(start, 16), int(start, 16) + int(size, 16)
    # Key functions by address: static names such as release repeat across files.
    code, names, body = {}, {}, None
    for line in run("objdump", "-d", "-j", ".ram0_data", elf).splitlines():
        header = re.fullmatch(r"([A-Za-z_][\w.]*):", line)
        if header:
            body, name = [], header[1]
        elif body is not None:
            if not body and re.match(r"\s*[0-9a-f]+:", line):
                start = int(line.split(":")[0], 16)
                code[start], names[start] = body, name
            body.append(line)
    root = [a for a, n in names.items() if n in ("snow_render", "snow_output")]
    seen, todo, bad = set(), list(root), []
    while todo:
        at = todo.pop()
        if at in seen:
            continue
        seen.add(at)
        for line in code.get(at, []):
            for target, address in re.findall(r"<([\w.]+)(?:\+0x[0-9A-Fa-f]+)? : ([0-9a-f]+) >", line):
                if low <= int(address, 16) < high:
                    bad.append(f"{names[at]} -> {target}")
                elif "call" in line and int(address, 16) in code:
                    todo.append(int(address, 16))
    if len(root) != 2 or bad:
        raise SystemExit("Audio code reaches Flash: " + ", ".join(sorted(set(bad))))
    print("Audio RAM check:", len(seen), "functions", flush=True)


audio_stays_in_ram()
linkmap = (out / "firmware.map").read_text()
heap = int(re.search(r"0x([0-9a-fA-F]+)[ \t]+_MALLOC_SIZE\s*=", linkmap)[1], 16)


def section(name):
    dst = out / (name + ".bin")
    dst.unlink(missing_ok=True)
    run("objcopy", "-O", "binary", "-j", "." + name, elf, dst)
    return dst.read_bytes() if dst.exists() else b""


image = b"".join(section(n) for n in ("text", "data", "ram0_data", "cache_ram_data"))
print("Application:", len(image), "Heap:", heap, flush=True)
# The SDK's radio start-up takes nearly all of the heap. With 101484 bytes the
# firmware runs, with 93100 it resets in a loop before the first sound.
if not 101000 <= heap < 524288:
    raise SystemExit("Runtime heap out of bounds")
(out / "image.bin").write_bytes(image)
subprocess.run(
    [
        "pwsh",
        "-NoProfile",
        "-Command",
        "$ErrorActionPreference='Stop'; Add-Type -Path ./sdk/Package.cs; "
        "[FM1.Package]::Create([IO.File]::ReadAllBytes('build/device/image.bin'),'sdk/tools/pack','build/device/Snowfall.fwsc',536576,'"
        + product
        + "') | ConvertTo-Json",
    ],
    check=True,
)
