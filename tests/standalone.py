"""Check single-design native builds against the authoring player."""

import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[1]
DESIGNS = ROOT / "designs"
LOUPE = ROOT / "examples/loupe.ush"
SHADERS = {"glass_vert", "glass_frag", "backdrop_frag", "resolve_frag"}


def run(*args, status=0):
    r = subprocess.run(args, capture_output=True, timeout=120)
    assert r.returncode == status, (args, r.returncode, r.stderr)
    return r


def symbols(exe):
    lines = run("nm", "-S", "--defined-only", exe).stdout.decode().splitlines()
    return {fields[3]: int(fields[1], 16) for fields in map(str.split, lines) if len(fields) == 4}


def images(args, exe, source, style, width, height, scale=None):
    driver = "vulkan" if scale else "cpu"
    options = ("--scale", scale) if scale else ("--cpu",)
    options += ("--size", f"{width}x{height}", "--film", "1", "--position", ".46", "--time", "3.5")
    ref = run(args.player, "--source", source, *options)
    got = run(exe, *options)
    for result in (ref, got):
        assert f" · {driver} · ".encode() in result.stderr, result.stderr
        assert len(result.stdout) == 4 * width * height and len(set(result.stdout)) > 32

    # The single-design layout omits the chooser. Allow its hit box plus two pixels for antialiasing.
    vertical = width < 1.08 * height
    dp = min(width / 716, height / 1130) if vertical else min(width / 1260, height / 941)
    margin = 35 * dp if vertical else max(40 * dp, width * .025)
    left = max(margin, (width - 1860 * dp) / 2)
    cx = left + 128 * dp if vertical or style in ("groove", "aurora") else width / 2
    cy = (56 if vertical else 36) * dp
    diffs = []
    for i, (a, b) in enumerate(zip(ref.stdout, got.stdout)):
        if a != b:
            y, x = divmod(i // 4, width)
            if abs(x - cx) > 129 * dp + 2 or abs(y - cy) > (39 if vertical else 27) * dp + 2:
                diffs.append(abs(a - b))
    peak = max(diffs, default=0)
    print(exe.name, driver, scale or "-", width, height, "changed channels", len(diffs), "max", peak)
    assert not diffs or (scale and peak <= 1 and len(diffs) <= len(got.stdout) // 1000)
    return got.stdout


def test(args, work):
    tool = (sys.executable, "-IB", ROOT / "tools/standalone.py", "--sdk", args.sdk)
    cli = args.sdk / "ushpar"
    baseline = work / "baseline"
    run("strip", "-g", "-o", baseline, args.player.with_name("glasswave"))
    table = symbols(baseline)
    shader_bytes = sum(table[name] for name in SHADERS)
    print("All designs", baseline.stat().st_size, "shader bytes", shader_bytes)
    altered = work / "custom name.ush"
    altered.write_text(LOUPE.read_text().replace("focus", "adjust_me").replace("stylus", "detail")
                       .replace("param material 2 0 3", "bind material = portrait ? 3 : 1"))
    package = work / "custom.ushpack"
    run(cli, "pack", altered, package)
    samples = [DESIGNS / f"{name}.ush" for name in ("glasswave", "sleeve", "groove", "aurora")]
    for source in [*samples, package]:
        exe = work / source.stem
        report = json.loads(run(*tool, source, "-o", exe).stdout)
        print(source.name, report)
        table = symbols(exe)
        style = report["style"]
        assert style == ("groove" if source == package else source.stem)
        assert os.fsencode(work.parent) not in exe.read_bytes()
        assert report["spirv_bytes"] == {name: table[name] for name in SHADERS}
        assert sum(report["spirv_bytes"].values()) < shader_bytes
        assert report["executable_bytes"] == exe.stat().st_size < baseline.stat().st_size
        assert {"gw_software", "gw_gpu_draw", "usp_bake_thaw_v1", "usp_evaluation_update"} <= table.keys()
        assert {s for s in table if s.startswith("gw_load_")} == {"gw_load_single"}
        authoring = {"usp_compile", "usp_expr_compile", "usp_package_open", "gw_open_design", "gw_replay_open"}
        assert authoring.isdisjoint(table)
        assert ("gw_loupe" in table) == report["loupe"] == (style == "groove")
        for edition in ("groove", "aurora"):
            assert (f"gw_soft_{edition}" in table) == (style == edition)
        for flag in ("--style", "--source", "--replay"):
            run(exe, flag, "sleeve", "--film", "1", status=2)
        for w, h in ((360, 240), (240, 412)):
            images(args, exe, source, style, w, h)
        if args.gpu:
            full = images(args, exe, source, style, 360, 240, "1")
            assert full != images(args, exe, source, style, 360, 240, "0.75")
            if source == package:
                images(args, exe, source, style, 240, 412, "0.5")

    workshop = ROOT / "examples/workshop"
    for name, style in (("twin_suns", "aurora"), ("riptide", "glasswave")):
        run(args.sdk / "ushpar-compose", "build", workshop / f"{name}.ushx",
            "-L", workshop / "instruments.ushc", "-o", work / name)
        source = work / name / f"{name}.ushpack"
        exe = work / name / "player"
        report = json.loads(run(*tool, source, "-o", exe).stdout)
        assert report["style"] == style and report["loupe"]
        assert "gw_loupe" in symbols(exe)
        images(args, exe, source, style, 512, 288)
        if args.gpu:
            images(args, exe, source, style, 360, 640, "0.5")

    # A source and its package must produce identical code even in separate scratch directories.
    exe = work / package.stem
    packaged = exe.read_bytes()
    run(*tool, altered, "-o", exe)
    assert exe.read_bytes() == packaged
    run(*tool, altered, "-o", altered, status=2)
    package.write_bytes(package.read_bytes()[:-1])
    altered.write_text("ushpar 1 other demo\ntitle Demo\nversion 1\nsite thing box\n")
    run(cli, "check", altered)
    for invalid in (altered, package, ROOT / "player/src/main.c"):
        run(*tool, invalid, "-o", exe, status=1)
        assert exe.read_bytes() == packaged
    altered.write_text(LOUPE.read_text().replace("site cover platter", "site cover print"))
    run(*tool, altered, "-o", exe, status=1)
    assert exe.read_bytes() == packaged
    altered.unlink()
    package.unlink()
    assert run(exe, "--cpu", "--size", "120x120", "--film", "1").stdout


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sdk", type=Path, default=ROOT / "build")
    parser.add_argument("--player", type=Path, default=ROOT / "player/build/ushpar-player")
    parser.add_argument("--gpu", action="store_true")
    args = parser.parse_args()
    args.sdk, args.player = args.sdk.resolve(), args.player.resolve()
    cache = Path(os.environ.get("XDG_CACHE_HOME") or Path.home() / ".cache").resolve() / "ushpar"
    cache.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=cache) as directory:
        os.chdir(directory)
        os.environ["SDL_VIDEODRIVER"] = "offscreen"
        test(args, Path(directory))
    print("Standalone sizes, renderer parity, source/package equivalence and invalid input checks passed")
