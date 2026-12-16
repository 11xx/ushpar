"""Exercise both player builds using synthetic content and offscreen video."""

import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zlib


ROOT = Path(__file__).resolve().parents[2]
FIXTURE, PLAYER, CAPTURE = (Path(arg).resolve() for arg in sys.argv[1:])


def run(*args, status=0):
    env = dict(os.environ, SDL_VIDEODRIVER="offscreen", VK_DRIVER_FILES="/dev/null", VK_ICD_FILENAMES="/dev/null")
    result = subprocess.run(args, capture_output=True, env=env, timeout=30)
    assert result.returncode == status, (args, result.returncode, result.stderr)
    return result


def image(*args, size=(320, 200)):
    path = Path("image.png")
    path.unlink(missing_ok=True)
    result = run(*args, "--shot", path)
    assert not result.stdout
    data = path.read_bytes()
    assert data[:8] == b"\x89PNG\r\n\x1a\n" and struct.unpack_from(">II", data, 16) == size
    return data


def options():
    assert b"--source" not in run(FIXTURE, "--help").stdout
    assert b"--replay" in run(PLAYER, "--help").stdout
    for arg in ("--source", "--replay", "--set"):
        run(FIXTURE, arg, "input", "--shot", "unused.png", status=2)
    for args in (
        "--size 120x120x", "--size 119x120", "--size 99999999999999999999999x800", "--time nan",
        "--position .1x", "--fps 60fps", "--bench 0", "--track 1.0", "--track 7", "--film -1", "--film 0",
        "--film 1 --bench 1", "--film 1 --shot unused.png", "--scale .2", "--style bogus",
        "--set focus=0.2", "--source a.ush --set a=-1", "--source a.ush --set a=nan",
        "--source a.ush --set a=1 --set a=0", "--source a.ush --style groove", "--shot --cpu",
        "--replay a.replay", "--replay a.replay --shot unused.png --time 0",
        "--replay a.replay --source a.ush --shot unused.png --set a=0",
    ):
        run(PLAYER, *args.split(), status=2)
    assert not Path("unused.png").exists()
    bench = run(FIXTURE, "--cpu", "--bench", "2", "--size", "120x120", "--sleeve")
    assert b"driver=cpu size=120x120 frames=2" in bench.stdout and b"p99_ms=" in bench.stdout
    film = run(PLAYER, "--cpu", "--film", "2", "--fps", "24", "--size", "120x120", "--empty")
    assert len(film.stdout) == 2 * 120 * 120 * 4 and len(set(film.stdout)) > 32


def package(source, title):
    data = (b"USHPACK\n" + struct.pack("<II", 1, 1) + b"demo\0" + title + b"\0player\0"
            + struct.pack("<III", 0, 0, len(source)) + source + b"\0" + struct.pack("<I", 0))
    return data + struct.pack("<I", zlib.crc32(data))


def designs():
    options = ("--cpu", "--size", "320x200", "--track", "6", "--position", ".47", "--time", "2.5",
               "--scale", "0.75", "--paused", "--reduced")
    builtins = set()
    for style in ("glasswave", "sleeve", "groove", "aurora"):
        baked = image(FIXTURE, *options, "--style", style)
        builtins.add(baked)
        assert baked == image(PLAYER, *options, "--source", ROOT / "designs" / f"{style}.ush")
    assert len(builtins) == 4
    loupe = ROOT / "examples" / "loupe.ush"
    low = image(PLAYER, *options, "--source", loupe, "--set", "focus=0")
    assert low != image(PLAYER, *options, "--source", loupe, "--set", "focus=1")
    assert low == image(PLAYER, *options, "--set", "focus=0", "--source", loupe)
    run(PLAYER, *options, "--source", loupe, "--set", "scene=0", "--shot", "unused.png", status=1)

    orrery = ROOT / "examples" / "orrery.ush"
    opened = image(PLAYER, *options, "--source", orrery, "--set", "convergence=0")
    assert opened != image(PLAYER, *options, "--source", orrery, "--set", "convergence=1")
    source = Path("demo.ush")
    sites = (ROOT / "designs" / "sleeve.ush").read_bytes().split(b"\nsite ", 1)[1]
    data = b"ushpar 1 player demo\ntitle Demo\nversion 1\nsite " + sites
    source.write_bytes(data)
    packed = Path("demo.ushpack")
    packed.write_bytes(package(data, b"Demo"))
    assert image(PLAYER, *options, "--source", packed) == image(PLAYER, *options, "--source", source)
    packed.write_bytes(package(data, b"Mismatch"))
    result = run(PLAYER, "--source", packed, "--shot", "unused.png", status=1)
    assert b"manifest" in result.stderr
    packed.write_bytes(package(data, b"Demo")[:-1])
    run(PLAYER, "--source", packed, "--shot", "unused.png", status=1)
    Path("alias.png").hardlink_to(source)
    run(PLAYER, "--source", source, "--shot", "alias.png", status=2)
    assert source.read_bytes() == data
    for bad in (b"", data + b"\x00", data.replace(b"player demo", b"console demo"),
                data.replace(b"version 1", b"version 1\nrequire unknown"), b"x" * 1048577):
        source.write_bytes(bad)
        run(PLAYER, "--source", source, "--shot", "unused.png", status=1)
    source.write_bytes(data.replace(b"param intensity 1 0 2", b"bind intensity = 1 / (width - 320)"))
    fault = run(PLAYER, *options, "--source", source, "--shot", "unused.png", status=1)
    assert b"evaluation failed" in fault.stderr
    assert not Path("unused.png").exists()


def replay():
    run(CAPTURE, "--fixture", "mark")
    args = (PLAYER, "--replay", "mark.replay")
    missing_gpu = run(*args, "--shot", "unused.png", status=1)
    assert b"Vulkan" in missing_gpu.stderr and b"--cpu" in missing_gpu.stderr
    original = image(*args, "--cpu", size=(360, 640))
    assert original == image(*args, "--cpu", "--source", "mark.ush", size=(360, 640))
    candidate = Path("mark.ush").read_bytes().replace(b"param amber 1 0 2", b"param amber 0 0 2")
    Path("candidate.ush").write_bytes(candidate)
    assert original != image(*args, "--cpu", "--source", "candidate.ush", size=(360, 640))
    run(*args, "--cpu", "--source", ROOT / "designs/sleeve.ush", "--shot", "unused.png", status=1)
    Path("mark.replay").write_bytes(b"bad")
    run(*args, "--cpu", "--shot", "unused.png", status=1)
    assert not Path("unused.png").exists()


if __name__ == "__main__":
    cache = Path(os.environ.get("XDG_CACHE_HOME") or Path.home() / ".cache") / "ushpar"
    cache.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory(dir=cache) as work:
        os.chdir(work)
        options()
        designs()
        replay()
    print("Player CLI, baked designs, knob overrides, packages and replay passed")
