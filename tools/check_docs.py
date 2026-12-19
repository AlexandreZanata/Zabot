#!/usr/bin/env python3
"""Check the repository documentation and machine-readable catalogs.

Usage:

    pip install -r tools/requirements-docs.txt
    python3 tools/check_docs.py [--root DIR]

Checks (each problem is printed as `path:line: message`; exit code 1 if there is any):

1. Links. Every relative link in a Markdown file (and in `llms.txt`) points to a file or directory that
   exists inside the repository. A `#fragment` that points into a Markdown file must match one of its
   headings (GitHub slug rules) or an explicit `<a id>`/`<a name>` anchor. External links are not fetched.
2. Frontmatter. Pages under `docs/{adr,ai,architecture,baseline,plan,protocol}/` must start with a YAML
   frontmatter block; any other page that has one is checked too. Required keys and allowed `status`
   values follow `docs/README.md` (pages) and `docs/adr/README.md` (ADRs). Ids are unique, dates are
   YYYY-MM-DD, `related` entries that name a page id, an ADR or a path must resolve, and `schema` must
   point to an existing file. The ADR template is only checked for its keys.
3. JSON Schemas. Every `docs/protocol/schemas/*.json` is valid for the draft named in its `$schema`, and
   every local `$ref` resolves.
4. Examples. Every `docs/examples/**/goal.json` validates against `goal-spec.schema.json`.
5. Catalogs. Every `docs/ai/*.yaml` parses, with no duplicate keys.

Files are listed with `git ls-files` (tracked plus untracked, not ignored), so build trees and nested
worktrees are never scanned. Under GitHub Actions, problems are also emitted as error annotations.
"""

import argparse
import datetime
import json
import os
import re
import subprocess
import sys
import urllib.parse

try:
    import yaml
except ImportError:  # pragma: no cover - reported in main()
    yaml = None
try:
    import jsonschema
except ImportError:  # pragma: no cover - reported in main()
    jsonschema = None

FRONTMATTER_REQUIRED_DIRS = ("docs/adr/", "docs/ai/", "docs/architecture/", "docs/baseline/", "docs/plan/",
                             "docs/protocol/")
FRONTMATTER_EXEMPT = {"docs/adr/README.md"}
# Templates hold placeholders (`ADR-nnnn`, `YYYY-MM-DD`): only their keys are checked.
TEMPLATES = {"docs/adr/0000-template.md"}
PAGE_KEYS = ("id", "title", "status", "updated")
PAGE_STATUS = {"current", "proposed", "superseded"}
ADR_KEYS = ("id", "title", "status", "date")
ADR_STATUS = {"proposed", "accepted", "superseded", "rejected"}
ADR_FILE = re.compile(r"^docs/adr/(\d{4})-[a-z0-9-]+\.md$")
ADR_ID = re.compile(r"^ADR-\d{4}$")
PAGE_ID = re.compile(r"^[a-z][a-z0-9-]*$")
# Stable ids defined in the text of the docs (AGENTS.md §8); only their shape is checked here.
STABLE_ID = re.compile(r"^(INV-\d{2}|P-\d{2}|SLO-\d{2}|R-\d{2}|EXT-\d+|AC-F\d-\d{2}|F[0-3])$")
DATE = re.compile(r"^\d{4}-\d{2}-\d{2}$")

FENCE = re.compile(r"^\s{0,3}(```+|~~~+)")
CODE_SPAN = re.compile(r"(`+)(.+?)\1")
INLINE_LINK = re.compile(r"\]\(\s*(<[^>]*>|[^)\s]+)(?:\s+(?:\"[^\"]*\"|'[^']*'))?\s*\)")
REF_DEF = re.compile(r"^\s{0,3}\[[^\]]+\]:\s*(<[^>]*>|\S+)")
HEADING = re.compile(r"^\s{0,3}(#{1,6})\s+(.*?)\s*#*\s*$")
HTML_ANCHOR = re.compile(r"<a\s+[^>]*(?:id|name)\s*=\s*[\"']([^\"']+)[\"']", re.I)
SCHEME = re.compile(r"^[a-zA-Z][a-zA-Z0-9+.-]*:")


class Report:
    def __init__(self):
        self.problems = []

    def add(self, path, line, message):
        self.problems.append((path, line, message))

    def emit(self):
        annotate = os.environ.get("GITHUB_ACTIONS") == "true"
        for path, line, message in sorted(self.problems, key=lambda p: (p[0], p[1] or 0)):
            where = f"{path}:{line}" if line else path
            print(f"{where}: {message}")
            if annotate:
                loc = f"file={path},line={line}" if line else f"file={path}"
                text = message.replace("%", "%25").replace("\r", "%0D").replace("\n", "%0A")
                print(f"::error {loc}::{text}")


def list_files(root):
    try:
        out = subprocess.run(["git", "ls-files", "-z", "--cached", "--others", "--exclude-standard"], cwd=root,
                             check=True, capture_output=True).stdout
    except (OSError, subprocess.CalledProcessError) as e:
        sys.exit(f"check_docs: could not list files with git in {root}: {e}")
    files = sorted({f for f in out.decode("utf-8").split("\0") if f and not f.endswith("/")})
    return [f for f in files if os.path.isfile(os.path.join(root, f))]


def read_text(root, rel):
    with open(os.path.join(root, rel), encoding="utf-8") as f:
        return f.read()


# --------------------------------------------------------------------------------------------- links


def prose_lines(text):
    """Yield (line number, line) outside fenced code blocks, with code spans blanked out."""
    fence = None
    for n, line in enumerate(text.splitlines(), 1):
        m = FENCE.match(line)
        if m:
            marker = m.group(1)
            if fence is None:
                fence = marker[0] * len(marker)
                continue
            if marker.startswith(fence):
                fence = None
                continue
        if fence is not None:
            continue
        yield n, CODE_SPAN.sub(lambda s: " " * len(s.group(0)), line)


def github_slug(heading):
    text = re.sub(r"!?\[([^\]]*)\]\([^)]*\)", r"\1", heading)  # links and images keep their text
    text = re.sub(r"<[^>]+>", "", text)  # inline HTML
    text = text.replace("`", "").replace("*", "")
    text = text.strip().lower()
    text = re.sub(r"[^\w\- ]", "", text)
    return text.replace(" ", "-")


def anchors_of(text):
    anchors, seen = set(), {}
    fence = None
    for line in text.splitlines():
        m = FENCE.match(line)
        if m:
            marker = m.group(1)
            if fence is None:
                fence = marker[0] * len(marker)
            elif marker.startswith(fence):
                fence = None
            continue
        if fence is not None:
            continue
        h = HEADING.match(line)
        if h:
            slug = github_slug(h.group(2))
            count = seen.get(slug, 0)
            seen[slug] = count + 1
            anchors.add(slug if count == 0 else f"{slug}-{count}")
        for a in HTML_ANCHOR.findall(line):
            anchors.add(a)
    return anchors


def check_links(root, files, report):
    sources = [f for f in files if f.endswith(".md") or f == "llms.txt"]
    anchor_cache = {}

    def anchors(rel):
        if rel not in anchor_cache:
            anchor_cache[rel] = anchors_of(read_text(root, rel))
        return anchor_cache[rel]

    real_root = os.path.realpath(root)
    for src in sources:
        text = read_text(root, src)
        for n, line in prose_lines(text):
            targets = [m.group(1) for m in INLINE_LINK.finditer(line)]
            ref = REF_DEF.match(line)
            if ref:
                targets.append(ref.group(1))
            for raw in targets:
                target = raw[1:-1] if raw.startswith("<") and raw.endswith(">") else raw
                if not target or SCHEME.match(target):
                    continue
                path, _, fragment = target.partition("#")
                path = urllib.parse.unquote(path)
                fragment = urllib.parse.unquote(fragment)
                if path:
                    if path.startswith("/"):
                        full = os.path.normpath(os.path.join(root, path.lstrip("/")))
                    else:
                        full = os.path.normpath(os.path.join(root, os.path.dirname(src), path))
                    if not os.path.realpath(full).startswith(real_root + os.sep) and os.path.realpath(full) != real_root:
                        report.add(src, n, f"link leaves the repository: {target}")
                        continue
                    if not os.path.exists(full):
                        report.add(src, n, f"broken link: {target}")
                        continue
                    dest = os.path.relpath(full, root).replace(os.sep, "/")
                else:
                    dest = src
                if fragment and dest.endswith(".md") and os.path.isfile(os.path.join(root, dest)):
                    if fragment not in anchors(dest):
                        report.add(src, n, f"no heading or anchor '#{fragment}' in {dest}")


# --------------------------------------------------------------------------------------------- frontmatter


def split_frontmatter(text):
    """Return (yaml text, first line of the YAML) or (None, None) when the page has no frontmatter."""
    lines = text.splitlines()
    if not lines or lines[0].strip() != "---":
        return None, None
    for i in range(1, len(lines)):
        if lines[i].strip() == "---":
            return "\n".join(lines[1:i]), 2
    return "", 2


def is_date(value):
    if isinstance(value, datetime.date):
        return True
    if isinstance(value, str) and DATE.match(value):
        try:
            datetime.date.fromisoformat(value)
            return True
        except ValueError:
            return False
    return False


def check_frontmatter(root, files, report):
    pages = {}
    for rel in files:
        if not (rel.startswith("docs/") and rel.endswith(".md")):
            continue
        fm_text, line = split_frontmatter(read_text(root, rel))
        required = rel.startswith(FRONTMATTER_REQUIRED_DIRS) and rel not in FRONTMATTER_EXEMPT
        if fm_text is None:
            if required:
                report.add(rel, 1, "missing frontmatter (--- … ---) with id, title, status and a date")
            continue
        try:
            fm = yaml.load(fm_text, Loader=UniqueKeyLoader) if fm_text.strip() else None
        except (yaml.YAMLError, ValueError) as e:
            mark = getattr(e, "problem_mark", None)
            report.add(rel, line + mark.line if mark else line, f"invalid frontmatter YAML: {e}")
            continue
        if not isinstance(fm, dict):
            report.add(rel, line, "frontmatter must be a YAML mapping")
            continue
        pages[rel] = fm

    ids = {}
    for rel, fm in pages.items():
        pid = fm.get("id")
        if isinstance(pid, str):
            if pid in ids:
                report.add(rel, 2, f"duplicate id '{pid}' (also in {ids[pid]})")
            ids[pid] = rel
    adr_ids = {pid for pid in ids if ADR_ID.match(pid)}

    for rel, fm in pages.items():
        adr = ADR_FILE.match(rel)
        keys, statuses = (ADR_KEYS, ADR_STATUS) if adr else (PAGE_KEYS, PAGE_STATUS)
        for k in keys:
            if k not in fm or fm[k] in (None, ""):
                report.add(rel, 2, f"frontmatter is missing '{k}'")
        if rel in TEMPLATES:
            continue
        status = fm.get("status")
        if status is not None and status not in statuses:
            report.add(rel, 2, f"status '{status}' is not one of {sorted(statuses)}")
        for k in ("date", "updated"):
            if k in fm and not is_date(fm[k]):
                report.add(rel, 2, f"'{k}' must be a YYYY-MM-DD date, got {fm[k]!r}")
        pid = fm.get("id")
        if adr:
            expected = f"ADR-{adr.group(1)}"
            if pid != expected:
                report.add(rel, 2, f"id '{pid}' does not match the file name (expected {expected})")
            sup = fm.get("supersedes")
            if sup is not None and sup not in adr_ids:
                report.add(rel, 2, f"supersedes '{sup}', which is not an existing ADR")
        elif isinstance(pid, str) and not PAGE_ID.match(pid):
            report.add(rel, 2, f"id '{pid}' must be lowercase kebab-case")

        related = fm.get("related", [])
        if not isinstance(related, list):
            report.add(rel, 2, "'related' must be a list")
            related = []
        for r in related:
            r = str(r)
            if ADR_ID.match(r):
                if r not in adr_ids:
                    report.add(rel, 2, f"related '{r}' is not an existing ADR")
            elif "/" in r or r.endswith(".md"):
                if not os.path.exists(os.path.join(root, r)):
                    report.add(rel, 2, f"related path '{r}' does not exist")
            elif STABLE_ID.match(r):
                pass
            elif PAGE_ID.match(r):
                if r not in ids:
                    report.add(rel, 2, f"related '{r}' is not the id of any docs page")
            else:
                report.add(rel, 2, f"related '{r}' is not a page id, an ADR, a stable id or a path")
        schema = fm.get("schema")
        if schema is not None and not os.path.isfile(os.path.join(root, str(schema))):
            report.add(rel, 2, f"schema '{schema}' does not exist")


# --------------------------------------------------------------------------------------------- schemas


def resolve_pointer(doc, pointer):
    node = doc
    for part in pointer.split("/")[1:] if pointer else []:
        part = urllib.parse.unquote(part).replace("~1", "/").replace("~0", "~")
        if isinstance(node, dict) and part in node:
            node = node[part]
        elif isinstance(node, list) and part.isdigit() and int(part) < len(node):
            node = node[int(part)]
        else:
            return False
    return True


def walk_refs(node, path=""):
    if isinstance(node, dict):
        for k, v in node.items():
            if k == "$ref" and isinstance(v, str):
                yield path, v
            else:
                yield from walk_refs(v, f"{path}/{k}")
    elif isinstance(node, list):
        for i, v in enumerate(node):
            yield from walk_refs(v, f"{path}/{i}")


def load_json(root, rel, report):
    try:
        with open(os.path.join(root, rel), encoding="utf-8") as f:
            return json.load(f)
    except (OSError, ValueError) as e:
        report.add(rel, getattr(e, "lineno", None), f"invalid JSON: {e}")
        return None


def validator_class(schema):
    return jsonschema.validators.validator_for(schema, default=jsonschema.Draft202012Validator)


def check_schemas(root, files, report):
    schemas = [f for f in files if f.startswith("docs/protocol/schemas/") and f.endswith(".json")]
    if not schemas:
        report.add("docs/protocol/schemas", None, "no JSON Schemas found")
    for rel in schemas:
        schema = load_json(root, rel, report)
        if schema is None:
            continue
        if "$schema" not in schema:
            report.add(rel, None, "schema does not declare '$schema'")
        try:
            validator_class(schema).check_schema(schema)
        except jsonschema.exceptions.SchemaError as e:
            where = "/".join(str(p) for p in e.absolute_path)
            report.add(rel, None, f"invalid JSON Schema at '/{where}': {e.message}")
        for where, ref in walk_refs(schema):
            target, _, pointer = ref.partition("#")
            if target and not SCHEME.match(target):
                if not os.path.isfile(os.path.join(root, os.path.dirname(rel), target)):
                    report.add(rel, None, f"$ref at '{where}' points to a missing file: {ref}")
                continue
            if not target and not resolve_pointer(schema, pointer):
                report.add(rel, None, f"$ref at '{where}' does not resolve: {ref}")


def check_examples(root, files, report):
    schema_rel = "docs/protocol/schemas/goal-spec.schema.json"
    examples = [f for f in files if f.startswith("docs/examples/") and os.path.basename(f) == "goal.json"]
    if not examples:
        report.add("docs/examples", None, "no goal.json examples found")
        return
    schema = load_json(root, schema_rel, report)
    if schema is None:
        return
    cls = validator_class(schema)
    try:
        cls.check_schema(schema)
    except jsonschema.exceptions.SchemaError:
        report.add(schema_rel, None, "examples not validated: the schema itself is invalid")
        return
    validator = cls(schema, format_checker=cls.FORMAT_CHECKER)
    for rel in examples:
        spec = load_json(root, rel, report)
        if spec is None:
            continue
        try:
            errors = sorted(validator.iter_errors(spec), key=lambda e: [str(p) for p in e.absolute_path])
        except Exception as e:  # e.g. a $ref that does not resolve while validating
            report.add(rel, None, f"could not validate against {schema_rel}: {type(e).__name__}: {e}")
            continue
        for e in errors:
            where = "/".join(str(p) for p in e.absolute_path)
            report.add(rel, None, f"does not match {schema_rel} at '/{where}': {e.message}")


# --------------------------------------------------------------------------------------------- catalogs


if yaml is not None:
    class UniqueKeyLoader(yaml.SafeLoader):
        """SafeLoader that rejects duplicate mapping keys (PyYAML keeps the last one silently)."""

    def _construct_mapping(loader, node, deep=False):
        seen = set()
        for key_node, _ in node.value:
            key = loader.construct_object(key_node, deep=deep)
            if key in seen:
                raise yaml.constructor.ConstructorError(None, None, f"duplicate key {key!r}", key_node.start_mark)
            seen.add(key)
        return yaml.SafeLoader.construct_mapping(loader, node, deep)

    UniqueKeyLoader.add_constructor(yaml.resolver.BaseResolver.DEFAULT_MAPPING_TAG, _construct_mapping)


def check_catalogs(root, files, report):
    catalogs = [f for f in files if re.match(r"^docs/ai/[^/]+\.ya?ml$", f)]
    if not catalogs:
        report.add("docs/ai", None, "no YAML catalogs found")
    for rel in catalogs:
        try:
            data = yaml.load(read_text(root, rel), Loader=UniqueKeyLoader)
        except (yaml.YAMLError, ValueError) as e:
            mark = getattr(e, "problem_mark", None)
            report.add(rel, mark.line + 1 if mark else None, f"invalid YAML: {e}")
            continue
        if not isinstance(data, (dict, list)) or not data:
            report.add(rel, None, "catalog is empty or not a mapping/list")


# ---------------------------------------------------------------------------------------------


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--root", default=os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                    help="repository root (default: the parent of tools/)")
    args = ap.parse_args()
    missing = [name for name, mod in (("PyYAML", yaml), ("jsonschema", jsonschema)) if mod is None]
    if missing:
        sys.exit(f"check_docs: missing Python packages: {', '.join(missing)} "
                 f"(pip install -r tools/requirements-docs.txt)")
    root = os.path.abspath(args.root)
    files = list_files(root)
    report = Report()
    check_links(root, files, report)
    check_frontmatter(root, files, report)
    check_schemas(root, files, report)
    check_examples(root, files, report)
    check_catalogs(root, files, report)
    report.emit()
    if report.problems:
        print(f"check_docs: {len(report.problems)} problem(s)", file=sys.stderr)
        return 1
    print("check_docs: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
