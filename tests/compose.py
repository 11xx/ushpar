"""Exercise the installed authoring interface and native v1 consumer independently."""

import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


TOOL = Path(sys.argv[1]).resolve()
CLI = TOOL.with_name("ushpar")
EXAMPLES = Path(__file__).resolve().parents[1] / "examples/workshop"
HEADER = "ushpar 1 desk example\ntitle Nébula\nversion 3\n"
METER = """component meter
  require tracing
  site drive knob
    param level .22 0 1
    bind strength = level * 1.5e-2
  site lamp glass
    bind light = drive.level * 2
end
"""
RACK = """component pair
  use low meter
  use high meter
  override high.lamp.light = low.drive.level
end
"""
ENTRY = HEADER + """prefer tracing
use a pair
use b pair
expose a.low.drive as gain
override b.high.drive.level = .7 // individual edit
override b.low.lamp.light = a.low.drive.level + b.high.drive.level
"""


def run(*args, reject=False):
    result = subprocess.run(args, capture_output=True, timeout=20)
    assert result.returncode == (1 if reject else 0), (args, result.stderr)
    assert b"Traceback" not in result.stderr
    return result.stderr if reject else result.stdout


def source(name, text):
    p = Path(name)
    p.write_bytes(text.encode())
    return p


def revision(path):
    return json.loads(run(CLI, "inspect", path))["hash"]


def authoring():
    entry = source("entry.ushx", ENTRY.replace("\n", "\r\n").rstrip())
    lib = source("rack.ushc", METER + RACK)
    args = [entry, "-L", lib]
    run(TOOL, "build", *args, "-o", "base")
    flat = Path("base/example.ush")
    data = flat.read_bytes()
    assert b"require tracing" in data and data.count(b" tracing") == 1
    assert b"bind light = gain.level * 2" in data
    assert b"bind light = gain.level + b_high_drive.level" in data
    assert b"bind light = b_low_drive.level\n" in data
    assert data.count(b"bind strength = level * 1.5e-2") == 4
    run(TOOL, "build", *args, "-o", "base", reject=True)
    assert flat.read_bytes() == data
    assert b"expected" in run(CLI, "check", entry, reject=True)
    renamed = source("renamed.ushx", ENTRY.replace("desk example", "desk renamed"))
    run(TOOL, "build", renamed, "-L", lib, "-o", "rename")
    assert Path("rename/renamed.ush").read_bytes() == data.replace(b"desk example", b"desk renamed")

    edited = Path("edited.ush")
    edited.write_bytes(data)
    run(CLI, "set", edited, "gain.level", ".56", "--expect", ".22", "--revision", revision(edited))
    run(CLI, "set", edited, "b_high_drive.level", ".75", "--expect", ".7", "--revision", revision(edited))
    run(CLI, "bind", edited, "a_high_lamp.light", "gain.level + b_low_drive.level",
        "--expect", "gain.level", "--revision", revision(edited))
    adopt = [TOOL, "adopt", *args, "--base", "base", "--edited", edited, "-o"]
    candidate = Path("proposal.ushx")
    run(*adopt, candidate)
    saved = candidate.read_bytes()
    assert b".75 // individual edit\r\n" in saved
    assert b"override a.low.drive.level" in saved
    assert b"override a.high.lamp.light = a.low.drive.level + b.low.drive.level\r\n" in saved
    assert b"\n" not in saved.replace(b"\r\n", b"")
    assert lib.read_text() == METER + RACK
    run(TOOL, "build", candidate, "-L", lib, "-o", "rebuilt")
    assert Path("rebuilt/example.ush").read_bytes() == edited.read_bytes()
    run(*adopt, candidate, reject=True)
    assert candidate.read_bytes() == saved

    edited.write_bytes(data.replace(b"N\xc3\xa9bula", b"New name"))
    assert b"outside property spans" in run(*adopt, "fail", reject=True)
    edited.write_bytes(data)
    run(*adopt, "identical", reject=False)
    assert Path("identical").read_bytes() == entry.read_bytes()
    lib.write_text("// source-only change\n" + METER + RACK)
    assert b"Stale" in run(*adopt, "fail", reject=True)
    lib.write_text(METER.replace(".22", ".37") + RACK)
    run(TOOL, "build", candidate, "-L", lib, "-o", "revised")
    changed = Path("revised/example.ush").read_bytes()
    assert changed == edited_after_change("rebuilt/example.ush")
    lib.write_text(METER + RACK)
    Path("base/origins.json").write_bytes(b"{}")
    assert b"Stale" in run(*adopt, "fail", reject=True)
    assert not Path("fail").exists()


def edited_after_change(path):
    data = Path(path).read_bytes()
    assert data.count(b"level .22") == 2
    return data.replace(b"level .22", b"level .37")


def invalid():
    for body, message in [
        ("use x missing", "unknown component"),
        ("component x\n use a x\nend\nuse z x", "cycle"),
        (METER * 2, "duplicate component"),
        (METER + "site x button\nuse x meter", "duplicate local"),
        (METER + "use a meter\nsite a_drive knob", "duplicate"),
        (METER + "use a meter\nexpose a.none as light", "unknown exposed"),
        (METER + "use a meter\noverride a.drive.level = 5", "range"),
        (METER + "use a meter\noverride a.drive.level = level", "numeric"),
        (METER + "use a meter\noverride a.drive.level = .2\noverride a.drive.level = .5", "duplicate"),
        (METER + "use a meter\noverride a.lamp.none = .7", "unknown override"),
        (METER + "use a meter\noverride a.lamp.light = false ? unknown.power : .4", "unknown scoped"),
        (METER.replace("drive.level", "a_drive.level") + "use a meter", "unknown scoped"),
        (METER + "use a meter\noverride a.lamp.light = a.drive.none", "expanded"),
        (METER + "use a meter\n// \u0081", "control"),
        (METER + "use a meter\n//" + "x" * 8191, "8192"),
        (METER + "".join(f"use x{i} meter\n" for i in range(25)), "excess"),
        (METER + "".join(f"component c{i}\nuse v c{i+1}\nend\n" for i in range(9)) + "use x c0", "8 levels"),
    ]:
        invalid = source("bad.ushx", HEADER + body)
        reason = run(TOOL, "build", invalid, "-o", "reject", reject=True)
        assert message.encode() in reason, (message, reason)
        assert not Path("reject").exists()


def player():
    library = EXAMPLES / "instruments.ushc"
    for name in ("twin_suns", "riptide"):
        entry = EXAMPLES / (name + ".ushx")
        run(TOOL, "build", entry, "-L", library, "-o", name)
        package = Path(name) / (name + ".ushpack")
        data = run(CLI, "unpack", package)
        assert (Path(name) / (name + ".ush")).read_bytes() == data
        assert b"component " not in data and b"use " not in data
        assert run(CLI, "compile", package, "--compact", "--symbol", "example")
        doc = json.loads(run(CLI, "inspect", package))
        assert len([s for s in doc["sites"] if s["kind"] == "knob"]) == 2
        assert doc["id"] == name
        assert bytes(EXAMPLES) not in (Path(name) / "origins.json").read_bytes()

    glass = [s for s in doc["sites"] if "contract" in s]
    assert len(glass) == 4 and all(s["kind"] == "crystal" and s["name"] != "lens" for s in glass)
    props = glass[0]["contract"]["fields"]
    assert props["cx"]["signal_mask"] == 31 and props["cx"]["default"] == "host"
    assert props["lens"]["default"] == 1 and props["lens"]["signal_mask"] & (1 << 9)
    start = data.index(b"bind cx =", data.index(b"site slow_main_glass"))
    wide = Path("wide.ush")
    wide.write_bytes(data[:start] + b"bind cx = 9300" + data[data.index(b"\n", start):])
    run(CLI, "check", wide)
    assert props["cx"]["host_clamps_expression"]
    for old, new in ((b"bind lens =", b"bind bright ="), (b"bind cx =", b"bind cx = bass +")):
        start = data.index(old, data.index(b"site slow_main_glass"))
        line = data[:start].count(b"\n") + 1
        bad = Path("invalid-glass.ush")
        bad.write_bytes(data[:start] + data[start:].replace(old, new, 1))
        assert f":{line}:".encode() in run(CLI, "check", bad, reject=True)
    site = next(s for s in doc["sites"] if s["name"] == "drift_speed")
    rows = []
    for key, group in [("param", "params"), ("bind", "bindings")]:
        for prop in site[group]:
            span = prop["span"]
            pos = span["offset"]
            rows.append({key: prop["name"], **span, "source": data[pos:pos + span["length"]].decode()})
    pin = dict(format="ushpar-replay/1", package=name, kind=site["kind"], site=site["name"],
               source_hash=doc["hash"], properties=rows)
    trace = [TOOL, "trace", entry, "-L", library, "--base", name, "--pin", "pin.json"]
    source("pin.json", json.dumps(pin))
    fields = json.loads(run(*trace))["fields"]
    assert fields["drift_speed.brush"]["affected_by_edit"] == ["slow.dial.brush", "live.dial.brush"]
    assert fields["drift_speed.angle"]["affected_by_edit"] == ["slow.dial.angle"]
    assert len(fields["drift_speed.angle"]["origins"]) == 2
    for change in [dict(source_hash="stale"), dict(kind="text"), dict(properties=rows[1:]),
                   dict(properties=rows * 2), dict(properties=[dict(rows[0], offset=0), *rows[1:]]),
                   dict(properties=[dict(rows[0], bind="angle"), *rows[1:]])]:
        source("pin.json", json.dumps({**pin, **change}))
        run(*trace, reject=True)


if __name__ == "__main__":
    if not __debug__:
        sys.exit("Enable Python assertions")
    cache = Path(os.environ.get("XDG_CACHE_HOME") or Path.home() / ".cache") / "ushpar"
    cache.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=cache) as work:
        os.chdir(work)
        for test in (authoring, invalid, player):
            test()
            print("composition", test.__name__, "passed")
