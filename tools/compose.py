#!/usr/bin/env python3
"""Link reusable components into native Ushpar documents and import Studio edits."""

import argparse
from dataclasses import dataclass, field
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile


LIMIT = 1 << 20
NAME = r"[a-z][a-z0-9_]{0,39}"
PATH = rf"{NAME}(?:\.{NAME})+"
# Only rewrite complete qualified identifiers. Decimal exponents, colors, bare
# signal names, builtins and operators stay in the native expression language.
REFERENCE = re.compile(r"(?<![a-zA-Z0-9_.])([a-zA-Z_][a-zA-Z0-9_]*(?:\.[a-zA-Z_][a-zA-Z0-9_]*)+)")
VALUE = re.compile(r"[+-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[Ee][+-]?[0-9]+)?")


class Invalid(ValueError):
    pass


def read(path, limit=LIMIT):
    if not path.is_file():
        raise Invalid(f"Expected a regular file: {path}")
    with path.open("rb") as stream:
        data = stream.read(limit + 1)
    if len(data) > limit:
        raise Invalid(f"{path.name} exceeds {limit} bytes")
    return data


def digest(data):
    return sha256(data).hexdigest()


@dataclass(frozen=True)
class Token:
    unit: int
    line: int
    offset: int
    length: int
    value: str

    def span(self):
        return dict(unit=self.unit, line=self.line, offset=self.offset, length=self.length)


@dataclass
class Scope:
    children: dict = field(default_factory=dict)
    overrides: dict = field(default_factory=dict)
    capabilities: dict = field(default_factory=dict)


@dataclass
class Site:
    name: Token
    kind: str
    properties: dict = field(default_factory=dict)


@dataclass
class Property:
    expression: bool
    token: Token
    bounds: str


class Assembly:
    def __init__(self, sources):
        self.units = sources
        self.definitions = {}
        self.root = Scope()
        self.header = []
        self.sites = {}
        self.names = {}
        self.exports = {}
        self.fields = {}
        self.capabilities = {}
        self.count = 0
        if sum(len(data) for _, data in sources) > LIMIT:
            raise Invalid("At most 1 MiB of combined input")
        for unit, (_, data) in enumerate(sources):
            self.parse(unit, data)
        if len(self.header) != 3:
            raise Invalid("Expected ushpar, title and version in the entry document")
        self.expand(self.root, (), (), [])
        for path, alias in self.exports.items():
            if path not in self.names:
                self.fail(alias, f"unknown exposed site {'.'.join(path)}")

    def fail(self, token, why):
        raise Invalid(f"{self.units[token.unit][0]}:{token.line}: {why}")

    def parse(self, unit, data):
        scope = self.root if unit == 0 else None
        site = None
        offset = 0
        for line, raw in enumerate(data.split(b"\n"), 1):
            start = offset
            offset += len(raw) + 1
            if offset <= len(data):
                raw = raw.removesuffix(b"\r")
            loc = Token(unit, line, start, len(raw), "")
            if len(raw) > 8192 or re.search(rb"[\x00-\x08\x0a-\x1f\x7f]", raw):
                self.fail(loc, "invalid control character or line longer than 8192 bytes")
            text = raw.decode("utf-8")
            if re.search(r"[\x80-\x9f]", text):
                self.fail(loc, "invalid control character")
            text = text.split("//", 1)[0].rstrip(" \t")
            if not text:
                continue

            def token(m, index=1):
                return Token(unit, line, start + len(text[:m.start(index)].encode()),
                             len(m[index].encode()), m[index])

            def match(pattern):
                return re.fullmatch(r"[ \t]*" + pattern, text)

            if not unit and len(self.header) < 3:
                keyword = ("ushpar", "title", "version")[len(self.header)]
                if not match(keyword + r"[ \t]+.+"):
                    self.fail(loc, f"expected {keyword}")
                self.header.append(text.lstrip(" \t"))
                continue
            if m := match(rf"component[ \t]+({NAME})"):
                if scope is not None and scope is not self.root:
                    self.fail(loc, "finish the current component before defining another")
                if m[1] in self.definitions:
                    self.fail(loc, f"duplicate component {m[1]}")
                self.definitions[m[1]] = scope = Scope()
                site = None
            elif match("end"):
                if scope is None or scope is self.root or not scope.children:
                    self.fail(loc, "unmatched end or empty component")
                scope = self.root if unit == 0 else None
                site = None
            elif scope is None:
                self.fail(loc, "libraries contain component definitions only")
            elif scope is self.root and (m := match(rf"expose[ \t]+({PATH})[ \t]+as[ \t]+({NAME})")):
                path = tuple(m[1].split("."))
                if path in self.exports:
                    self.fail(loc, "site already exposed")
                self.exports[path] = token(m, 2)
                site = None
            elif m := match(rf"(site|use)[ \t]+({NAME})[ \t]+({NAME})"):
                if m[2] in scope.children:
                    self.fail(loc, f"duplicate local name {m[2]}")
                site = Site(token(m, 2), m[3]) if m[1] == "site" else None
                scope.children[m[2]] = site or token(m, 3)
            elif m := match(rf"(require|prefer)[ \t]+({NAME})"):
                if m[2] in scope.capabilities:
                    self.fail(loc, "duplicate capability in this scope")
                scope.capabilities[m[2]] = m[1]
                site = None
            elif m := match(rf"override[ \t]+({PATH})[ \t]*=[ \t]*(.+)"):
                if m[1] in scope.overrides:
                    self.fail(loc, f"duplicate override {m[1]}")
                scope.overrides[m[1]] = token(m, 2)
                site = None
            elif site and ((m := match(rf"param[ \t]+({NAME})[ \t]+(\S+)[ \t]+(\S+[ \t]+\S+)"))
                           or (m := match(rf"bind[ \t]+({NAME})[ \t]*=[ \t]*(.+)"))):
                if m[1] in site.properties:
                    self.fail(loc, f"duplicate property {m[1]}")
                binding = m.lastindex == 2
                site.properties[m[1]] = Property(binding, token(m, 2), "" if binding else m[3])
            else:
                self.fail(loc, "expected component, end, capability, site, use, property or override")
        if scope is not None and scope is not self.root:
            self.fail(loc, "unterminated component")

    def expand(self, scope, prefix, stack, uses):
        for name, strength in scope.capabilities.items():
            if name not in self.capabilities or strength == "require":
                self.capabilities[name] = strength
        for key, child in scope.children.items():
            path = prefix + (key,)
            if isinstance(child, Token):
                self.count += 1
                if child.value not in self.definitions:
                    self.fail(child, f"unknown component {child.value}")
                if child.value in stack:
                    self.fail(child, "cycle " + " -> ".join((*stack, child.value)))
                if len(stack) >= 8 or self.count > 128:
                    self.fail(child, "component expansion exceeds 8 levels or 128 instances")
                use = dict(component=child.value, at=child.span())
                self.expand(self.definitions[child.value], path, stack + (child.value,), uses + [use])
                continue
            name = self.exports[path].value if path in self.exports else "_".join(path)
            if name in self.sites or len(name) > 40 or len(self.sites) >= 48:
                self.fail(child.name, f"duplicate, too long or excess expanded site {name}")
            self.sites[name] = dict(path=".".join(path), kind=child.kind, definition=child.name.span(), instances=uses)
            self.names[path] = name
            for prop, spec in child.properties.items():
                if len(self.fields) >= 336:
                    self.fail(spec.token, "too many expanded properties")
                self.fields[path + (prop,)] = (spec, [(prefix, spec.token)])
        # Inner declarations precede outer overrides. A binding resolves names
        # in the scope that writes it, even when it targets a grandchild.
        for key, value in scope.overrides.items():
            path = prefix + tuple(key.split("."))
            if path not in self.fields:
                self.fail(value, f"unknown override {key}")
            self.fields[path][1].append((prefix, value))

    def resolve(self, prefix, value):
        def replace(m):
            *names, prop = m[1].split(".")
            name = self.names.get(prefix + tuple(names))
            if not name:
                self.fail(value, f"unknown scoped reference {m[1]}")
            return name + "." + prop

        return REFERENCE.sub(replace, value.value)

    def emit(self):
        lines = self.header + [f"{kind} {name}" for name, kind in self.capabilities.items()]
        info = {}
        origins = {}
        for path, name in self.names.items():
            scope = self.root
            for part in path[:-1]:
                scope = self.definitions[scope.children[part].value]
            site = scope.children[path[-1]]
            lines.extend(["", f"site {name} {site.kind}"])
            origins[len(lines)] = site.name
            for prop in site.properties:
                key = path + (prop,)
                spec, chain = self.fields[key]
                prefix, token = chain[-1]
                if spec.expression:
                    line = f"  bind {prop} = {self.resolve(prefix, token)}"
                else:
                    if not VALUE.fullmatch(token.value):
                        self.fail(token, f"{name}.{prop} needs a numeric literal")
                    line = f"  param {prop} {token.value} {spec.bounds}"
                lines.append(line)
                origins[len(lines)] = token
                info[name + "." + prop] = dict(path=".".join(key), sources=[t.span() for _, t in chain])
        encoded = ("\n".join(lines) + "\n").encode()
        if len(encoded) > LIMIT:
            raise Invalid("Expanded document exceeds 1 MiB")
        return encoded, info, origins


def native(cli, *args):
    result = subprocess.run([cli, *args], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if result.returncode:
        raise Invalid(result.stderr.decode("utf-8", "replace").strip() or "native command failed")
    return result.stdout


def properties(doc):
    for site in doc["sites"]:
        for entry in site["params"] + site["bindings"]:
            yield entry["target"], entry["span"]


def inspect(cli, work, data, project=None, origins=None):
    source = work / "source.ush"
    source.write_bytes(data)
    try:
        return json.loads(native(cli, "inspect", source))
    except Invalid as error:
        diagnostic = str(error).replace(str(source), "expanded")
        m = re.search(r"expanded:([0-9]+):[0-9]+:", diagnostic)
        if m and origins and (token := origins.get(int(m[1]))):
            project.fail(token, diagnostic)
        raise Invalid(diagnostic) from None


def link(cli, work, project):
    data, fields, origins = project.emit()
    doc = inspect(cli, work, data, project, origins)
    for name, span in properties(doc):
        fields[name]["expanded"] = span
    manifest = dict(format="ushpar-origins/1", id=doc["id"], revision=doc["hash"],
                    sha256=digest(data), inputs=[digest(raw) for _, raw in project.units],
                    sites=project.sites, fields=fields)
    return data, manifest


def encode(manifest):
    return (json.dumps(manifest, ensure_ascii=False, indent=2) + "\n").encode()


def replace(data, changes):
    out = bytearray()
    previous = 0
    for start, length, value in sorted(changes):
        if start < previous:
            raise Invalid("Overlapping source spans")
        out += data[previous:start]
        out += value
        previous = start + length
    return bytes(out + data[previous:])


def import_edits(cli, work, project, data, manifest, edited):
    """Recover a candidate with local overrides only. Recompilation proves exact replay."""
    doc = inspect(cli, work, edited)
    spans = dict(properties(doc))
    if spans.keys() != manifest["fields"].keys():
        raise Invalid("Studio edits must keep every original property")
    new_flat = []
    root_edits = []
    added = []
    root = project.units[0][1]

    def qualify(m):
        site, _, prop = m[1].partition(".")
        if site not in project.sites:
            raise Invalid(f"Unknown edited reference {m[1]}")
        return project.sites[site]["path"] + "." + prop

    for key, item in manifest["fields"].items():
        old, new = item["expanded"], spans[key]
        start = old["offset"]
        value = edited[new["offset"]:new["offset"] + new["length"]]
        if value == data[start:start + old["length"]]:
            continue
        new_flat.append((start, old["length"], value))
        path = item["path"]
        lexical = REFERENCE.sub(qualify, value.decode())
        scope, origin = project.fields[tuple(path.split("."))][1][-1]
        if not scope:
            root_edits.append((origin.offset, origin.length, lexical.encode()))
        else:
            added.append(f"override {path} = {lexical}".encode())
    if replace(data, new_flat) != edited:
        raise Invalid("Unmapped changes outside property spans. Edit the authoring source directly.")
    candidate = replace(root, root_edits)
    if added:
        nl = b"\r\n" if b"\r\n" in root else b"\n"
        if not candidate.endswith(b"\n"):
            candidate += nl
        candidate += nl.join(added) + nl
    rebuilt = Assembly([(project.units[0][0], candidate), *project.units[1:]])
    if link(cli, work, rebuilt)[0] != edited:
        raise Invalid("Rebuilding the candidate changed an unrelated byte")
    return candidate


def trace(project, data, manifest, pin):
    """Resolve a recorded site against this build and report shared definition fan-out."""
    if (not isinstance(pin, dict) or pin.get("format") != "ushpar-replay/1"
            or pin.get("source_hash") != manifest["revision"] or pin.get("package") != manifest["id"]):
        raise Invalid("Pin and generated source revisions differ")
    site = pin.get("site")
    info = manifest["sites"].get(site) if isinstance(site, str) else None
    if not info or pin.get("kind") != info["kind"] or not isinstance(pin.get("properties"), list):
        raise Invalid("Unknown or mismatched pin target")
    sources = {}
    for row in pin["properties"]:
        if not isinstance(row, dict) or ("param" in row) == ("bind" in row):
            raise Invalid("Invalid pin property")
        prop = row.get("param", row.get("bind"))
        name = f"{site}.{prop}"
        item = manifest["fields"].get(name)
        if not item or name in sources:
            raise Invalid(f"Unknown or repeated pin property {name}")
        spec, _ = project.fields[tuple(item["path"].split("."))]
        if spec.expression != ("bind" in row):
            raise Invalid(f"Wrong pin property type for {name}")
        span = item["expanded"]
        start, size = span["offset"], span["length"]
        if (any(row.get(k) != v for k, v in span.items())
                or row.get("source") != data[start:start + size].decode()):
            raise Invalid(f"Source mismatch for {name}")
        chain = item["sources"]
        shared = [other["path"] for other in manifest["fields"].values()
                  if other["sources"][-1] == chain[-1]]
        locations = [dict(file=project.units[t["unit"]][0], **t) for t in chain]
        sources[name] = dict(path=item["path"], source=row["source"], value=row.get("value"), origins=locations,
                             affected_by_edit=shared)
    if len(sources) != sum(k.startswith(site + ".") for k in manifest["fields"]):
        raise Invalid("Missing pin properties")
    return dict(package=manifest["id"], site=site, path=info["path"], fields=sources)


def create(path, data):
    with path.open("xb") as output:
        try:
            output.write(data)
            output.flush()
        except OSError:
            path.unlink(missing_ok=True)
            raise


def publish(directory, files):
    """Reserve a fresh directory and publish the installable package last."""
    directory.mkdir(mode=0o700)
    created = []
    try:
        for name, data in files.items():
            path = directory / name
            create(path, data)
            created.append(path)
    except OSError:
        for path in created:
            path.unlink(missing_ok=True)
        directory.rmdir()
        raise


def execute(args, work):
    paths = [args.entry, *args.library]
    if len(paths) > 33:
        raise Invalid("At most 32 libraries")
    sources = []
    remaining = LIMIT
    for path in paths:
        content = read(path, remaining)
        remaining -= len(content)
        sources.append((path.name, content))
    project = Assembly(sources)
    cli = Path(__file__).resolve().with_name("ushpar")
    data, manifest = link(cli, work, project)
    name = manifest["id"]
    if args.action in ("adopt", "trace"):
        if (read(args.base / "origins.json", 4 * LIMIT) != encode(manifest) or
                read(args.base / (name + ".ush")) != data):
            raise Invalid("Stale build. The entry, libraries or origin map changed.")
        if args.action == "trace":
            pin = json.loads(read(args.pin))
            print(encode(trace(project, data, manifest, pin)).decode(), end="")
            return
        candidate = import_edits(cli, work, project, data, manifest, read(args.edited))
        create(args.output, candidate)
    else:
        package = work / "output.ushpack"
        native(cli, "pack", work / "source.ush", package)
        if native(cli, "unpack", package) != data:
            raise Invalid("Package source changed")
        publish(args.output, {name + ".ush": data, "origins.json": encode(manifest),
                              name + ".ushpack": package.read_bytes()})
    print(args.output)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    actions = parser.add_subparsers(dest="action", required=True)
    for action, title in (("build", "Create a document, origin map and package in a new directory"),
                          ("trace", "Trace a saved pin to the original source and related instances"),
                          ("adopt", "Turn Studio edits into a new entry file, keeping the libraries unchanged")):
        p = actions.add_parser(action, help=title)
        p.add_argument("entry", type=Path, help="Entry document (.ushx)")
        p.add_argument("-L", "--library", action="append", default=[], type=Path,
                       help="Explicit component library (.ushc). Repeat in build order.")
        if action in ("trace", "adopt"):
            p.add_argument("--base", type=Path, required=True, help="Original build directory")
        if action == "trace":
            p.add_argument("--pin", type=Path, required=True, help="F9 .replay.json metadata")
            continue
        if action == "adopt":
            p.add_argument("--edited", type=Path, required=True, help="Edited flat .ush source")
        p.add_argument("-o", "--output", type=Path, required=True,
                       help="New directory for build, new entry file for adopt")
    args = parser.parse_args()
    try:
        cache = Path(os.environ.get("XDG_CACHE_HOME") or Path.home() / ".cache") / "ushpar"
        cache.mkdir(exist_ok=True, parents=True)
        with tempfile.TemporaryDirectory(dir=cache) as scratch:
            execute(args, Path(scratch))
    except (ValueError, OSError, RecursionError) as error:
        parser.exit(1, f"ushpar-compose: {error}\n")


if __name__ == "__main__":
    main()
