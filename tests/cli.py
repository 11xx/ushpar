#!/usr/bin/env python3
"""End-to-end test suite for the ushpar CLI."""

from __future__ import annotations

import argparse
import json
import math
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

FALLBACK_PLAYER_USH = """\
ushpar 1 player glasswave
title Glasswave
version 1
require transport
require covers
prefer spectrum
prefer vulkan

site water pool
  param water 1 0 2
  param reflection 1 0 2
  param caustics 1 0 2

site cover print
  param edge 1 0 2
  param tint 1 0 2
  param x 0 -320 320
  param y 0 -220 220
  param scale 1 0.65 1.45
  param turn 0 -180 180

// Keep this comment untouched across edits.
site scene glasswave
  param motion 1 0 2
  param response 1 0 2
  param yaw 0 -180 180
  param elevation 38 2 88
  param intensity 1 0 2
  param saturation 1 0 2
  param roughness 1 0 2
  param depth 1 0 2
  bind key = mix(#ff7e36, warm, 0.22)
  bind fill = mix(#35c6e6, cool, 0.18)

site backdrop haze

site wave fins
  param bend 1 0 2
  param glow 1 0 2

site lens crystal
  param lens 1 0 2

site play sphere
  param amber 1 0 2
  param material 0 0 1
  param x 0 -320 320
  param y 0 -220 220
  param scale 1 0.65 1.45

site volume bead
  param x 0 -320 320
  param y 0 -220 220
  param scale 1 0.65 1.45

site title text
  param x 0 -320 320
  param y 0 -220 220
  param scale 1 0.65 1.45

site byline text
  param x 0 -320 320
  param y 0 -220 220
  param scale 1 0.65 1.45

site timeline ruler
  param x 0 -320 320
  param y 0 -220 220
  param scale 1 0.65 1.45

site transport controls
  param spread 1 0.86 1.1

site queue strip
  param edge 1 0 2
  param tint 1 0 2
"""

GENERIC_USH = """\
// Generic surface document without host signals.
ushpar 1 widget badge
title Status Badge
version 2
require layout
prefer animation

site base card
  param gain 1.25 -10 10  // inline comment stays intact
  param scale 1 0.5 2
  bind active = scale > 0.75

site glow halo
  param mix_ratio 0.4 0 1
  bind strength = base.gain * scale_factor
  param scale_factor 0.5 -5 5
  bind tint = mix(#102030, #f0e0d0, mix_ratio)
"""


def run_cli(cli: Path, args: list[str], cwd: Path | None = None) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        [str(cli), *args],
        cwd=str(cwd) if cwd else None,
        text=True,
        capture_output=True,
        check=False,
    )


def assert_ok(proc: subprocess.CompletedProcess[str], context: str) -> None:
    if proc.returncode != 0:
        raise AssertionError(
            f"{context}: expected exit 0, got {proc.returncode}\nstdout:\n{proc.stdout}\nstderr:\n{proc.stderr}"
        )


def assert_fail(proc: subprocess.CompletedProcess[str], context: str, expected_code: int | None = None) -> None:
    if expected_code is not None and proc.returncode != expected_code:
        raise AssertionError(
            f"{context}: expected exit {expected_code}, got {proc.returncode}\n"
            f"stdout:\n{proc.stdout}\nstderr:\n{proc.stderr}"
        )
    if proc.returncode == 0:
        raise AssertionError(f"{context}: expected failure, got exit 0\nstdout:\n{proc.stdout}")
    if not proc.stderr.strip():
        raise AssertionError(f"{context}: expected error message on stderr")


def slice_span(source: str, span: dict[str, int]) -> str:
    raw = source.encode("utf-8")
    return raw[span["offset"] : span["offset"] + span["length"]].decode("utf-8")


def find_site(data: dict, name: str) -> dict:
    for site in data["sites"]:
        if site["name"] == name:
            return site
    raise AssertionError(f"site {name!r} not found")


def find_entry(items: list[dict], name: str) -> dict:
    for item in items:
        if item["name"] == name:
            return item
    raise AssertionError(f"entry {name!r} not found")


def test_help_and_usage(cli: Path) -> None:
    for flag in ("--help", "-h", "help"):
        proc = run_cli(cli, [flag])
        assert_ok(proc, f"help via {flag}")
        for cmd in ("check", "inspect", "compile", "set", "bind", "pack", "unpack", "install", "list"):
            assert cmd in proc.stdout, f"{cmd} missing from help"
        assert proc.stderr == ""

    for sub in ("check", "inspect", "compile", "set", "bind", "pack", "unpack", "install", "list"):
        proc = run_cli(cli, [sub, "--help"])
        assert_ok(proc, f"{sub} --help")
        assert sub in proc.stdout

    assert_fail(run_cli(cli, []), "no args", expected_code=2)
    assert_fail(run_cli(cli, ["nonexistent"]), "unknown command", expected_code=2)
    assert_fail(run_cli(cli, ["check"]), "check missing file", expected_code=2)
    assert_fail(run_cli(cli, ["compile", "a.ush"]), "compile missing --symbol", expected_code=2)
    assert_fail(run_cli(cli, ["set", "a.ush", "s.p", "1"]), "set missing flags", expected_code=2)
    assert_fail(run_cli(cli, ["bind", "a.ush", "s.b", "1"]), "bind missing flags", expected_code=2)
    assert_fail(run_cli(cli, ["list", "--bogus", "."]), "list unknown flag", expected_code=2)


def test_check_and_inspect(cli: Path, repo_root: Path, tmp: Path) -> None:
    designs_dir = repo_root / "designs"
    design_files = sorted(designs_dir.glob("*.ush")) if designs_dir.is_dir() else []
    if design_files:
        for design in design_files:
            proc = run_cli(cli, ["check", str(design)])
            assert_ok(proc, f"check {design.name}")
            assert f"player/{design.stem}" in proc.stdout
        player_src = (designs_dir / "glasswave.ush").read_text(encoding="utf-8")
    else:
        player_src = FALLBACK_PLAYER_USH

    player_file = tmp / "player_copy.ush"
    player_file.write_text(player_src, encoding="utf-8")

    proc = run_cli(cli, ["inspect", str(player_file)])
    assert_ok(proc, "inspect player.ush")
    pdata = json.loads(proc.stdout)
    assert pdata["format"] == "ush"
    assert len(pdata["hash"]) == 16 and all(c in "0123456789abcdef" for c in pdata["hash"])
    assert pdata["schema"] == 1
    assert pdata["surface"] == "player"
    assert pdata["id"] == "glasswave"
    assert pdata["title"] == "Glasswave"
    assert pdata["version"] == 1
    assert slice_span(player_src, pdata["spans"]["id"]) == "glasswave"
    assert slice_span(player_src, pdata["spans"]["title"]) == "Glasswave"
    assert "transport" in pdata["capabilities"]["required"]
    assert len(pdata["signals"]) > 0
    assert pdata["resources"] == []

    scene = find_site(pdata, "scene")
    assert scene["kind"] == "glasswave"
    assert slice_span(player_src, scene["span"]) == "scene"
    elev = find_entry(scene["params"], "elevation")
    assert elev["target"] == "scene.elevation"
    assert elev["type"] == "scalar"
    assert elev["value"] == 38
    assert elev["min"] == 2 and elev["max"] == 88
    assert slice_span(player_src, elev["span"]) == "38"

    key_bind = find_entry(scene["bindings"], "key")
    assert key_bind["target"] == "scene.key"
    assert key_bind["type"] == "rgb"
    assert slice_span(player_src, key_bind["span"]) == key_bind["expression"]
    assert any(d["kind"] == "signal" and d["name"] == "warm" and d["type"] == "rgb" for d in key_bind["deps"])

    generic_file = tmp / "badge.ush"
    generic_file.write_text(GENERIC_USH, encoding="utf-8")
    assert_ok(run_cli(cli, ["check", str(generic_file)]), "check generic.ush")
    gproc = run_cli(cli, ["inspect", str(generic_file)])
    assert_ok(gproc, "inspect generic.ush")
    gdata = json.loads(gproc.stdout)
    assert gdata["surface"] == "widget"
    assert gdata["id"] == "badge"
    assert gdata["version"] == 2
    assert gdata["signals"] == []
    assert gdata["capabilities"] == {"required": ["layout"], "preferred": ["animation"]}

    glow = find_site(gdata, "glow")
    strength = find_entry(glow["bindings"], "strength")
    assert strength["type"] == "scalar"
    dep_names = {(d["kind"], d["name"]) for d in strength["deps"]}
    assert dep_names == {("param", "base.gain"), ("param", "glow.scale_factor")}
    tint = find_entry(glow["bindings"], "tint")
    assert tint["type"] == "rgb"
    base = find_site(gdata, "base")
    assert find_entry(base["bindings"], "active")["type"] == "bool"

    bad_syntax = tmp / "bad_syntax.ush"
    bad_syntax.write_text("ushpar 1 widget broken\ntitle Broken\nversion 0\nsite a b\n", encoding="utf-8")
    res = run_cli(cli, ["check", str(bad_syntax)])
    assert_fail(res, "version 0 rejected")
    assert ":3:" in res.stderr

    generic_uses_signal = tmp / "generic_signal.ush"
    generic_uses_signal.write_text(
        "ushpar 1 widget sigbad\ntitle SigBad\nversion 1\nsite a b\n  bind x = hover\n",
        encoding="utf-8",
    )
    assert_fail(run_cli(cli, ["check", str(generic_uses_signal)]), "generic surface cannot use player signal")

    bad_player_site = tmp / "bad_player.ush"
    bad_player_site.write_text(
        "ushpar 1 player badsite\ntitle Bad\nversion 1\nsite scene glasswave\nsite not_a_real_site_xyz foo\n",
        encoding="utf-8",
    )
    assert_fail(run_cli(cli, ["check", str(bad_player_site)]), "unknown player site rejected")

    bad_player_style = tmp / "bad_style.ush"
    bad_player_style.write_text(
        "ushpar 1 player badstyle\ntitle BadStyle\nversion 1\nsite scene nonexistent_style\n",
        encoding="utf-8",
    )
    assert_fail(run_cli(cli, ["check", str(bad_player_style)]), "unknown player style rejected")

    assert_fail(run_cli(cli, ["check", str(tmp / "missing.ush")]), "missing file")
    assert_fail(run_cli(cli, ["check", str(tmp)]), "directory rejected by check")


def test_set_and_bind_source_preserving(cli: Path, tmp: Path) -> None:
    doc = tmp / "edit_generic.ush"
    doc.write_text(GENERIC_USH, encoding="utf-8")
    orig_text = doc.read_text(encoding="utf-8")

    info = json.loads(run_cli(cli, ["inspect", str(doc)]).stdout)
    rev0 = info["hash"]

    # Negative value and negative --expect, preserving inline comment.
    p1 = run_cli(cli, ["set", str(doc), "base.gain", "-2.5", "--expect", "1.25", "--revision", rev0])
    assert_ok(p1, "set base.gain to -2.5")
    rev1 = p1.stdout.strip()
    assert len(rev1) == 16 and rev1 != rev0
    updated_text = doc.read_text(encoding="utf-8")
    assert "// Generic surface document without host signals." in updated_text
    assert "param gain -2.5 -10 10  // inline comment stays intact" in updated_text

    # Negative --expect with --revision=0xUPPERCASE
    p2 = run_cli(cli, ["set", str(doc), "base.gain", "3.5", "--expect=-2.5", f"--revision=0x{rev1.upper()}"])
    assert_ok(p2, "set base.gain from -2.5 to 3.5")
    rev2 = p2.stdout.strip()
    assert rev2 != rev1

    # Stale revision must fail and leave file unchanged.
    snap = doc.read_bytes()
    assert_fail(run_cli(cli, ["set", str(doc), "base.gain", "4", "--expect", "3.5", "--revision", rev0]), "stale rev")
    assert doc.read_bytes() == snap

    # Wrong --expect must fail and leave file unchanged.
    assert_fail(run_cli(cli, ["set", str(doc), "base.gain", "4", "--expect", "9.9", "--revision", rev2]), "bad expect")
    assert doc.read_bytes() == snap

    # Out-of-bounds value must fail and leave file unchanged.
    assert_fail(run_cli(cli, ["set", str(doc), "base.gain", "11", "--expect", "3.5", "--revision", rev2]), "out of bounds")
    assert doc.read_bytes() == snap

    # Non-finite number must fail with exit 2.
    assert_fail(
        run_cli(cli, ["set", str(doc), "base.gain", "nan", "--expect", "3.5", "--revision", rev2]),
        "nan rejected",
        expected_code=2,
    )
    assert doc.read_bytes() == snap

    # Targeting a binding with set must fail.
    assert_fail(run_cli(cli, ["set", str(doc), "base.active", "1", "--expect", "1", "--revision", rev2]), "set binding")
    assert doc.read_bytes() == snap

    # Bind expression edit including leading '-' unary expression.
    p3 = run_cli(
        cli,
        [
            "bind",
            str(doc),
            "glow.strength",
            "-base.gain + scale_factor",
            "--expect",
            "base.gain * scale_factor",
            "--revision",
            rev2,
        ],
    )
    assert_ok(p3, "bind glow.strength with leading minus")
    rev3 = p3.stdout.strip()
    assert rev3 != rev2
    assert "bind strength = -base.gain + scale_factor" in doc.read_text(encoding="utf-8")

    # Reject wrong --expect and comment injection on bind.
    snap3 = doc.read_bytes()
    assert_fail(
        run_cli(cli, ["bind", str(doc), "glow.strength", "1", "--expect", "wrong", "--revision", rev3]),
        "bind wrong expect",
    )
    assert doc.read_bytes() == snap3
    assert_fail(
        run_cli(
            cli,
            [
                "bind",
                str(doc),
                "glow.strength",
                "1 // comment",
                "--expect",
                "-base.gain + scale_factor",
                "--revision",
                rev3,
            ],
        ),
        "bind comment injection rejected",
    )
    assert doc.read_bytes() == snap3

    # Verify inspect hash matches returned revision.
    info3 = json.loads(run_cli(cli, ["inspect", str(doc)]).stdout)
    assert info3["hash"] == rev3
    assert find_entry(find_site(info3, "glow")["bindings"], "strength")["expression"] == "-base.gain + scale_factor"
    assert orig_text != doc.read_text(encoding="utf-8")


def test_pack_unpack_and_package_editing(cli: Path, repo_root: Path, tmp: Path) -> None:
    designs_dir = repo_root / "designs"
    player_src = (
        (designs_dir / "glasswave.ush").read_text(encoding="utf-8")
        if (designs_dir / "glasswave.ush").is_file()
        else FALLBACK_PLAYER_USH
    )
    src_file = tmp / "glasswave.ush"
    src_file.write_text(player_src, encoding="utf-8")
    pkg_file = tmp / "staged_glasswave.ushpack"

    assert_ok(run_cli(cli, ["pack", str(src_file), str(pkg_file)]), "pack player.ush")
    # Create-only: repacking to an existing destination must fail.
    orig_pkg_bytes = pkg_file.read_bytes()
    assert_fail(run_cli(cli, ["pack", str(src_file), str(pkg_file)]), "pack refuses overwrite")
    assert pkg_file.read_bytes() == orig_pkg_bytes

    # Non-.ushpack output name rejected.
    assert_fail(run_cli(cli, ["pack", str(src_file), str(tmp / "bad.bin")]), "pack requires .ushpack suffix")

    # Unpack reproduces exact source bytes.
    unpacked = run_cli(cli, ["unpack", str(pkg_file)])
    assert_ok(unpacked, "unpack player.ushpack")
    assert unpacked.stdout == player_src

    # Unpack rejects plain .ush.
    assert_fail(run_cli(cli, ["unpack", str(src_file)]), "unpack rejects plain .ush")

    # Inspect parity between .ush and .ushpack.
    ush_json = json.loads(run_cli(cli, ["inspect", str(src_file)]).stdout)
    pkg_json = json.loads(run_cli(cli, ["inspect", str(pkg_file)]).stdout)
    assert ush_json["format"] == "ush" and pkg_json["format"] == "ushpack"
    ush_json.pop("format")
    pkg_json.pop("format")
    assert ush_json == pkg_json

    # Atomic set and bind directly on .ushpack.
    rev0 = pkg_json["hash"]
    p_set = run_cli(cli, ["set", str(pkg_file), "scene.elevation", "45", "--expect", "38", "--revision", rev0])
    assert_ok(p_set, "set on .ushpack")
    rev1 = p_set.stdout.strip()
    assert rev1 != rev0

    p_bind = run_cli(
        cli,
        [
            "bind",
            str(pkg_file),
            "scene.key",
            "mix(#ff7e36, warm, 0.5)",
            "--expect",
            "mix(#ff7e36, warm, 0.22)",
            "--revision",
            rev1,
        ],
    )
    assert_ok(p_bind, "bind on .ushpack")
    rev2 = p_bind.stdout.strip()
    assert rev2 != rev1

    after_unpack = run_cli(cli, ["unpack", str(pkg_file)])
    assert_ok(after_unpack, "unpack edited .ushpack")
    assert "param elevation 45 2 88" in after_unpack.stdout
    assert "bind key = mix(#ff7e36, warm, 0.5)" in after_unpack.stdout
    assert "// The release compiler" in after_unpack.stdout or "// Keep this comment" in after_unpack.stdout

    # Host validator rejects type mismatch on player scene.key (scalar instead of rgb), leaving package intact.
    before_bad_bind = pkg_file.read_bytes()
    assert_fail(
        run_cli(
            cli,
            [
                "bind",
                str(pkg_file),
                "scene.key",
                "1.0",
                "--expect",
                "mix(#ff7e36, warm, 0.5)",
                "--revision",
                rev2,
            ],
        ),
        "player validator rejects scalar scene.key",
    )
    assert pkg_file.read_bytes() == before_bad_bind

    # Magic-byte detection works when a .ushpack lacks the .ushpack extension, and pack accepts .ushpack inputs.
    renamed_pkg = tmp / "renamed_pkg.dat"
    shutil.copyfile(pkg_file, renamed_pkg)
    assert_ok(run_cli(cli, ["check", str(renamed_pkg)]), "check .ushpack via magic bytes")
    repacked = tmp / "repacked.ushpack"
    assert_ok(run_cli(cli, ["pack", str(pkg_file), str(repacked)]), "repack .ushpack")
    assert run_cli(cli, ["unpack", str(repacked)]).stdout == after_unpack.stdout

    # Corrupted .ushpack fails check and unpack.
    corrupt = tmp / "corrupt.ushpack"
    mutated = bytearray(pkg_file.read_bytes())
    mutated[-1] ^= 0xFF
    corrupt.write_bytes(bytes(mutated))
    assert_fail(run_cli(cli, ["check", str(corrupt)]), "corrupt .ushpack check")
    assert_fail(run_cli(cli, ["unpack", str(corrupt)]), "corrupt .ushpack unpack")


def test_install_and_list(cli: Path, repo_root: Path, tmp: Path) -> None:
    designs_dir = repo_root / "designs"
    player_src = (
        (designs_dir / "glasswave.ush").read_text(encoding="utf-8")
        if (designs_dir / "glasswave.ush").is_file()
        else FALLBACK_PLAYER_USH
    )
    p_ush = tmp / "p.ush"
    p_ush.write_text(player_src, encoding="utf-8")
    p_pkg = tmp / "upload_name.ushpack"
    assert_ok(run_cli(cli, ["pack", str(p_ush), str(p_pkg)]), "pack player for install")

    g_ush = tmp / "g.ush"
    g_ush.write_text(GENERIC_USH, encoding="utf-8")
    g_pkg = tmp / "badge.ushpack"
    assert_ok(run_cli(cli, ["pack", str(g_ush), str(g_pkg)]), "pack generic for install rejection")

    store = tmp / "installed"
    store.mkdir()

    # Empty catalog lists cleanly.
    empty_json = json.loads(run_cli(cli, ["list", str(store), "--json"]).stdout)
    assert empty_json["entries"] == []
    assert run_cli(cli, ["list", str(store)]).stdout == ""

    # Unsupported surface rejected on install.
    res = run_cli(cli, ["install", str(g_pkg), str(store)])
    assert_fail(res, "install rejects unsupported surface")
    assert "player" in res.stderr.lower() or "surface" in res.stderr.lower()
    assert list(store.iterdir()) == []

    # Valid player package installs as <dir>/<id>.ushpack.
    inst = run_cli(cli, ["install", str(p_pkg), str(store)])
    assert_ok(inst, "install valid player package")
    installed_path = store / "glasswave.ushpack"
    assert installed_path.is_file()
    assert inst.stdout.strip() == str(installed_path)

    # Create-only: second install fails and keeps existing package intact.
    before = installed_path.read_bytes()
    assert_fail(run_cli(cli, ["install", str(p_pkg), str(store)]), "install refuses overwrite")
    assert installed_path.read_bytes() == before

    # Plain and JSON list report installed entry.
    plain_list = run_cli(cli, ["list", str(store)])
    assert_ok(plain_list, "list plain")
    assert "glasswave\tplayer\tv1\tok\tglasswave.ushpack\tGlasswave" in plain_list.stdout

    json_list = run_cli(cli, ["list", "--json", str(store)])
    assert_ok(json_list, "list --json")
    ldata = json.loads(json_list.stdout)
    assert len(ldata["entries"]) == 1
    assert ldata["entries"][0]["id"] == "glasswave"
    assert ldata["entries"][0]["status"] == "ok"

    # Misnamed and corrupt entries surfaced cleanly in list.
    shutil.copyfile(installed_path, store / "wrong_name.ushpack")
    (store / "broken.ushpack").write_bytes(b"USHPACK\nnot-valid-payload")
    ldata2 = json.loads(run_cli(cli, ["list", str(store), "--json"]).stdout)
    by_name = {e["filename"]: e for e in ldata2["entries"]}
    assert by_name["broken.ushpack"]["status"] == "corrupt"
    assert by_name["wrong_name.ushpack"]["status"] in ("misnamed", "duplicate")
    assert by_name["glasswave.ushpack"]["status"] == "duplicate"

    assert_fail(run_cli(cli, ["install", str(p_pkg), str(tmp / "no_such_dir")]), "install missing dir")
    assert_fail(run_cli(cli, ["list", str(tmp / "no_such_dir")]), "list missing dir")


def test_number_roundtrip(cli: Path, tmp: Path) -> None:
    doc = tmp / "numeric.ush"
    doc.write_text(GENERIC_USH.replace("gain 1.25", "gain 5e-324"), encoding="utf-8")
    for value, expected in [("-0", 5e-324), ("5e-324", -0.0), ("-5e-324", 5e-324), ("1", -5e-324)]:
        data = json.loads(run_cli(cli, ["inspect", str(doc)]).stdout)
        current = find_entry(find_site(data, "base")["params"], "gain")["value"]
        assert current == expected and math.copysign(1, current) == math.copysign(1, expected)
        argv = ["set", str(doc), "base.gain", value, "--expect", str(current), "--revision", data["hash"]]
        assert_ok(run_cli(cli, argv), "round-trip signed zero and subnormals")
    assert_fail(run_cli(cli, ["set", str(doc), "base.gain", "1e-1000", "--expect", "1"]), "reject underflow")


def test_compile_and_parser_free_build(cli: Path, repo_root: Path, tmp: Path) -> None:
    g_ush = tmp / "compile_badge.ush"
    g_ush.write_text(GENERIC_USH, encoding="utf-8")
    g_pkg = tmp / "compile_badge.ushpack"
    assert_ok(run_cli(cli, ["pack", str(g_ush), str(g_pkg)]), "pack for compile")

    c_ush = run_cli(cli, ["compile", str(g_ush), "--symbol", "badge_program"])
    assert_ok(c_ush, "compile .ush")
    c_pkg = run_cli(cli, ["compile", "--symbol=badge_program", str(g_pkg)])
    assert_ok(c_pkg, "compile .ushpack")
    assert c_ush.stdout == c_pkg.stdout
    assert "#include <ushpar/program.h>" in c_ush.stdout
    assert "const usp_program badge_program = {" in c_ush.stdout

    compact = run_cli(cli, ["compile", str(g_ush), "--compact", "--symbol", "load_badge"])
    assert_ok(compact, "compact .ush")
    assert compact.stdout == run_cli(cli, ["compile", "--compact", str(g_pkg), "--symbol", "load_badge"]).stdout
    assert "void load_badge(" in compact.stdout and "usp_bake_thaw_v1" in compact.stdout

    # Invalid C symbols rejected.
    for bad_sym in ("123bad", "int", "a-b", ""):
        assert_fail(run_cli(cli, ["compile", str(g_ush), "--symbol", bad_sym]), f"bad symbol {bad_sym!r}")

    cc = shutil.which("gcc") or shutil.which("clang") or shutil.which("cc")
    inc_dir = repo_root / "include"
    prog_c = repo_root / "src" / "program.c"
    expr_c = repo_root / "src" / "expr.c"
    if cc and (inc_dir / "ushpar" / "program.h").is_file() and prog_c.is_file() and expr_c.is_file():
        emitted = tmp / "badge_program.c"
        emitted.write_text(c_ush.stdout, encoding="utf-8")
        driver = tmp / "driver.c"
        driver.write_text(
            """\
#include <assert.h>
#include <math.h>
#include <string.h>
#include <ushpar/program.h>

extern const usp_program badge_program;

int main(void) {
    assert(strcmp(badge_program.manifest.id, "badge") == 0);
    assert(strcmp(badge_program.manifest.surface, "widget") == 0);
    assert(badge_program.site_count == 2);
    assert(badge_program.param_count == 4);
    assert(badge_program.binding_count == 3);
    usp_values vals = {0};
    usp_error err = {0};
    assert(usp_evaluate(&badge_program, NULL, NULL, &vals, &err));
    int glow = usp_find_site(&badge_program, "glow");
    int strength = usp_find_binding(&badge_program, glow, "strength");
    assert(glow >= 0 && strength >= 0);
    assert(vals.outputs[strength].type == USP_EXPR_SCALAR);
    assert(fabs(vals.outputs[strength].scalar - 0.625) < 1e-12);
    return 0;
}
""",
            encoding="utf-8",
        )
        exe = tmp / "driver"
        build = subprocess.run(
            [
                cc,
                "-std=c11",
                "-O2",
                "-ffp-contract=off",
                "-Wall",
                "-Wextra",
                "-Wpedantic",
                "-Werror",
                f"-I{inc_dir}",
                str(driver),
                str(emitted),
                str(prog_c),
                str(expr_c),
                "-lm",
                "-o",
                str(exe),
            ],
            text=True,
            capture_output=True,
            check=False,
        )
        assert_ok(build, "compile generated C parser-free")
        run = subprocess.run([str(exe)], text=True, capture_output=True, check=False)
        assert_ok(run, "run parser-free generated program")


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description="Test suite for the ushpar CLI.")
    parser.add_argument("cli", type=Path, help="Path to the built ushpar CLI executable")
    args = parser.parse_args(argv)

    cli = args.cli.resolve()
    if not cli.is_file() or not os.access(cli, os.X_OK):
        print(f"error: CLI binary is not executable: {cli}", file=sys.stderr)
        return 2

    repo_root = Path(__file__).resolve().parent.parent
    with tempfile.TemporaryDirectory(prefix="ushpar-cli-test-") as tmp_dir:
        tmp = Path(tmp_dir)
        tests = [
            ("help_and_usage", lambda: test_help_and_usage(cli)),
            ("check_and_inspect", lambda: test_check_and_inspect(cli, repo_root, tmp)),
            ("number_roundtrip", lambda: test_number_roundtrip(cli, tmp)),
            ("set_and_bind_source_preserving", lambda: test_set_and_bind_source_preserving(cli, tmp)),
            ("pack_unpack_and_package_editing", lambda: test_pack_unpack_and_package_editing(cli, repo_root, tmp)),
            ("install_and_list", lambda: test_install_and_list(cli, repo_root, tmp)),
            ("compile_and_parser_free_build", lambda: test_compile_and_parser_free_build(cli, repo_root, tmp)),
        ]
        for name, fn in tests:
            fn()
            print(f"PASS {name}")
    print("ALL CLI TESTS PASSED")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
