"""Build the native demo around one validated Ushpar player design."""

import argparse
import json
import os
from pathlib import Path
import shlex
import shutil
import stat
import struct
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[1]
PLAYER = ROOT / "player"
STYLES = ("glasswave", "sleeve", "groove", "aurora")
UNITS = ("main view profile layout input art labels gpu software viscous edition_cpu "
         "platter carousel loupe schema gw_program builtins").split()
PACKAGES = "json-c libsystemd umber gishur harfbuzz freetype2 fontconfig libpng sdl3".split()


def run(*args, stdout=subprocess.PIPE):
    return subprocess.run(args, check=True, cwd=PLAYER, stdout=stdout).stdout


def bake(source, cli, work):
    if source.suffix not in (".ush", ".ushpack"):
        raise ValueError("expected a .ush or .ushpack file")
    # Inspect and compile exactly the same bytes, including the package manifest.
    snapshot = work / ("design" + source.suffix)
    with open(source, "rb", opener=lambda path, flags: os.open(path, flags | os.O_NOFOLLOW | os.O_NONBLOCK)) as f:
        if not stat.S_ISREG(os.fstat(f.fileno()).st_mode):
            raise ValueError("expected a regular design file")
        limit = 4 * 1024 * 1024
        data = f.read(limit + 1)
        if len(data) > limit:
            raise ValueError("design exceeds package size limit")
        snapshot.write_bytes(data)
    doc = json.loads(run(cli, "inspect", snapshot))
    if doc["surface"] != "player" or source.suffix != "." + doc["format"]:
        raise ValueError("expected a player design with matching file extension")
    sites = {s["name"]: s["kind"] for s in doc["sites"]}
    style = STYLES.index(sites["scene"])
    # Glasswave's built-in seek lens belongs to the scene itself.
    loupe = any(kind in ("knob", "crystal") and not (style == 0 and name == "lens")
                for name, kind in sites.items())
    with (work / "single.c").open("wb") as out:
        run(cli, "compile", snapshot, "--compact", "--symbol", "gw_load_single", stdout=out)
    return style, loupe


def shaders(work, defines):
    sizes = {}
    for unit in ("glass_vert", "glass_frag", "backdrop_frag", "resolve_frag"):
        resolve = unit == "resolve_frag"
        source = "glass.frag" if resolve else unit.replace("_", ".")
        flags = ["-DGW_RESOLVE=1"] if resolve else []
        raw, optimized = work / "stage.spv", work / "release.spv"
        run("glslangValidator", "-V", *defines, *flags, "shaders/" + source, "-o", raw,
            stdout=sys.stderr)
        run("spirv-opt", "--preserve-bindings", "--eliminate-dead-branches", "--eliminate-dead-functions",
            "--eliminate-dead-code-aggressive", "--eliminate-dead-const", "--strip-debug", raw, "-o", optimized)
        run("spirv-val", "--target-env", "vulkan1.0", optimized)
        data = optimized.read_bytes()
        sizes[unit] = len(data)
        with (work / (unit + ".inc")).open("w") as out:
            for i, (word,) in enumerate(struct.iter_unpack("<I", data)):
                out.write(f"0x{word:08x}," + ("\n" if i % 8 == 7 else ""))
            out.write("\n")
    return sizes


def link(work, sdk, defines):
    with (work / "profile.inc").open("wb") as out:
        run(sys.executable, "-IB", "tools/compile.py", stdout=out)

    def pkg(*args):
        return shlex.split(run("pkg-config", *args).decode())

    libdir = run("pkg-config", "--variable=libdir", "umber").decode().strip()
    exe = work / "player"
    run("cc", "-std=c11", "-O2", "-ffp-contract=off", "-Wall", "-Wextra", "-Wpedantic", "-Werror",
        "-ffunction-sections", "-fdata-sections", "-fvisibility=hidden", "-D_POSIX_C_SOURCE=200809L",
        f"-ffile-prefix-map={work}=.", "-I../include", "-Isrc", "-Ivendor", f"-I{work}",
        *defines, *pkg("--cflags", *PACKAGES), *(f"src/{unit}.c" for unit in UNITS),
        work / "single.c", sdk / "libushpar.a", "-Wl,--gc-sections,--as-needed,-S",
        f"-L{libdir}", "-lush_plat", "-lumber_cpu",
        *pkg("--libs", *PACKAGES), "-lm", "-pthread", "-ldl", "-o", exe)
    return exe


def publish(exe, output):
    # Stage on the output filesystem so a failed copy leaves any prior build intact.
    with tempfile.TemporaryDirectory(dir=output.parent) as stage:
        ready = Path(stage) / "player"
        shutil.copy(exe, ready)
        ready.replace(output)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("design", type=Path)
    parser.add_argument("-o", "--output", type=Path, required=True)
    parser.add_argument("--sdk", type=Path, default=ROOT / "build", help="trusted make sdk cli output directory")
    args = parser.parse_args()
    sdk = args.sdk.resolve()
    cli = sdk / "ushpar"
    if not cli.is_file() or not (sdk / "libushpar.a").is_file():
        parser.error("build the SDK and CLI first with 'make sdk cli'")
    output = args.output
    if output.is_symlink() or output.exists() and (
            not output.is_file() or not os.access(output, os.X_OK)
            or output.samefile(args.design) or output.samefile(cli)):
        parser.error("choose a separate executable output path")
    prefix = Path(os.environ.get("PREFIX") or Path.home() / ".local")
    os.environ["PKG_CONFIG_PATH"] = str(prefix / "lib/pkgconfig") + ":" + os.environ.get("PKG_CONFIG_PATH", "")
    cache = Path(os.environ.get("XDG_CACHE_HOME") or Path.home() / ".cache").resolve() / "ushpar"
    cache.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=cache) as directory:
        os.environ["TMPDIR"] = directory
        work = Path(directory)
        style, loupe = bake(args.design, cli, work)
        defines = [f"-DGW_SINGLE_STYLE={style}", f"-DGW_SINGLE_LOUPE={int(loupe)}"]
        sizes = shaders(work, defines)
        exe = link(work, sdk, defines)
        publish(exe, output)
        print(json.dumps(dict(style=STYLES[style], loupe=loupe, executable_bytes=exe.stat().st_size,
                              spirv_bytes=sizes)))


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        sys.exit(f"standalone: {exc}")
