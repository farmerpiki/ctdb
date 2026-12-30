#!/usr/bin/env python3
"""Dependency-free, lexical C++ modernization checks; not an AST/type checker."""

import argparse
from collections import Counter
from dataclasses import asdict, dataclass
import json
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
EXCEPTIONS = ROOT / "tools/cpp_pattern_exceptions.json"
SUFFIXES = {".h", ".hpp", ".hxx", ".cc", ".cpp", ".cxx", ".ipp", ".cppm", ".ixx"}
SKIP_DIRS = {".git", "build", "__pycache__"}


@dataclass(frozen=True)
class Rule:
    id: str
    pattern: str
    suggestion: str


def calls(names):
    return r"\b(?:" + "|".join(names.split()) + r")\s*\("


RULES = (
    Rule("number-parse", calls("atoi atol atoll atof strtol strtoll strtoul strtoull strtof strtod strtold sscanf fscanf scanf"),
         "Prefer std::from_chars; check ec and full consumption, range and SQL grammar. It does not skip whitespace or accept leading '+' like some C parsers."),
    Rule("number-text", calls("to_string to_wstring"),
         "Prefer std::to_chars into bounded storage and check ec; use std::format only when an owning formatted string is intended."),
    Rule("stdio-format", calls("printf fprintf vprintf vfprintf puts fputs"),
         "Prefer std::print/std::println with a checked format literal. Preserve protocol text, explicit precision and bool/character formatting; retain allocation-sensitive output if needed."),
    Rule("buffer-format", calls("sprintf snprintf vsprintf vsnprintf"),
         "Prefer std::to_chars for numbers or a capacity-checked string builder for paths (detail::disk::c_string). For general formatting, std::format_to_n still requires size/termination checks."),
    Rule("c-string", calls("strcpy strncpy strcat strncat strlen strcmp strncmp strchr strstr"),
         "Prefer std::string_view operations or a checked span-based string builder; ensure lifetime, capacity and explicit NUL termination at C boundaries."),
    Rule("raw-memory", calls("memcpy memmove memset memcmp"),
         "For typed ranges, consider std::ranges::copy/fill/equal or std::bit_cast for representations. Keep intentional byte I/O copies; preserve overlap, object lifetime and padding semantics."),
    Rule("c-allocation", calls("malloc calloc realloc free aligned_alloc posix_memalign"),
         "Prefer reserved storage, containers or RAII ownership. Keep allocation instrumentation and required ABI allocation paired with the matching deallocator."),
    Rule("owner-reset", r"\b\w+\s*\.\s*value\s*=\s*-\s*1\b",
         "For descriptor ownership transfer use owner.release() (std::exchange), rather than manually invalidating its value; verify this is an owning descriptor."),
    Rule("decimal-digit", r"(?:'0'\s*\+\s*\(?\s*\w+\s*%\s*10\b|\b\w+\s*%\s*10\s*\)?\s*\+\s*'0')",
         "Prefer constexpr std::to_chars over handwritten decimal digit formatting; retain domain-specific limb arithmetic."),
)

# Preserve offsets/newlines while masking comments and literals. Raw strings need
# a backreference to their delimiter; prefixes are included in the same token.
TOKENS = re.compile(
    r'//[^\n]*|/\*.*?\*/|(?:u8|u|U|L)?R"(?P<delimiter>[^ ()\\\t\r\n]{0,16})\(.*?\)(?P=delimiter)"'
    r'|(?:u8|u|U|L)?"(?:\\.|[^"\\])*"'
    r"|(?<![\w'])(?:u8|u|U|L)?'(?:\\.|[^'\\\n])*'",
    re.DOTALL,
)


def mask_source(source):
    # Translation phase 2: spliced lines can split identifiers and // comments.
    # Map logical offsets back to the original source for diagnostics.
    offsets = []
    logical = []
    pos = 0
    while pos < len(source):
        splice = re.match(r"\\\r?\n", source[pos:pos + 3])
        if splice:
            pos += len(splice[0])
        else:
            offsets.append(pos)
            logical.append(source[pos])
            pos += 1
    text = "".join(logical)
    def mask(match):
        token = match[0]
        if token == "'0'":
            return token  # Used only by the narrow decimal-formatting rule.
        return "".join("\n" if c == "\n" else " " for c in token)
    return TOKENS.sub(mask, text), offsets


@dataclass(frozen=True)
class Finding:
    path: str
    line: int
    column: int
    rule: str
    suggestion: str
    source: str


def scan(path, source):
    masked, offsets = mask_source(source)
    lines = source.splitlines()
    findings = []
    for rule in RULES:
        for match in re.finditer(rule.pattern, masked):
            start = offsets[match.start()]
            line = source.count("\n", 0, start) + 1
            column = start - source.rfind("\n", 0, start)
            findings.append(Finding(path, line, column, rule.id, rule.suggestion, lines[line - 1].strip()))
    return sorted(findings, key=lambda f: (f.line, f.column, f.rule))


def key(finding):
    return finding.path, finding.rule, finding.source


def load_exceptions(path):
    data = json.loads(path.read_text())
    entries = {}
    for item in data:
        k = item["path"], item["rule"], item["source"]
        if (k in entries or item["rule"] not in {r.id for r in RULES}
                or type(item["count"]) is not int or item["count"] < 1
                or not item["reason"].strip()):
            raise ValueError(f"invalid or duplicate exception: {k}")
        entries[k] = item
    return entries


def partition(findings, exceptions, scanned_paths):
    counts = Counter(key(f) for f in findings)
    # Count must match exactly: adding a second use to an excepted line fails.
    allowed = {k for k, item in exceptions.items() if counts[k] == item["count"]}
    visible = [f for f in findings if key(f) not in allowed]
    stale = [item for k, item in exceptions.items()
             if item["path"] in scanned_paths and k not in allowed]
    return visible, stale, len(findings) - len(visible)


def source_files(inputs):
    files = set()
    for path in inputs:
        if not path.exists():
            raise ValueError(f"path does not exist: {path}")
        if path.is_file():
            candidates = [path]
        else:
            candidates = (p for p in path.rglob("*") if p.is_file()
                          and not SKIP_DIRS.intersection(p.relative_to(path).parts))
        files.update(p.resolve() for p in candidates if p.suffix in SUFFIXES)
    return sorted(files)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("paths", nargs="*", type=Path, help="files/directories; default: include, examples, tests, top-level research C++")
    parser.add_argument("--json", action="store_true", help="machine-readable diagnostics")
    parser.add_argument("--no-exceptions", action="store_true", help="show even reviewed exceptions")
    parser.add_argument("--list-rules", action="store_true")
    args = parser.parse_args(argv)
    if args.list_rules:
        if args.json:
            print(json.dumps([asdict(r) for r in RULES], indent=2))
        else:
            for rule in RULES:
                print(f"{rule.id}: {rule.suggestion}")
        return 0
    try:
        inputs = args.paths or [ROOT / "include", ROOT / "examples", ROOT / "tests", *sorted((ROOT / "research").glob("*.cpp"))]
        files = source_files(inputs)
        if not files:
            raise ValueError("no C++ source files selected")
        findings, scanned = [], set()
        for path in files:
            label = path.relative_to(ROOT).as_posix() if path.is_relative_to(ROOT) else str(path)
            scanned.add(label)
            findings.extend(scan(label, path.read_text()))
        exceptions = {} if args.no_exceptions else load_exceptions(EXCEPTIONS)
        if not args.paths:
            scanned.update(item["path"] for item in exceptions.values())
        findings, stale, suppressed = partition(findings, exceptions, scanned)
    except (OSError, ValueError, KeyError, TypeError) as error:
        print(f"check_cpp_patterns: {error}", file=sys.stderr)
        return 2
    if args.json:
        print(json.dumps({"files": len(files), "findings": [asdict(f) for f in findings],
                          "stale_exceptions": stale, "suppressed": suppressed}, indent=2))
    else:
        for f in findings:
            print(f"{f.path}:{f.line}:{f.column}: {f.rule}: {f.suggestion}")
        for item in stale:
            print(f"{item['path']}: stale exception for {item['rule']}; review/remove its exact-source entry")
        print(f"Checked {len(files)} files: {len(findings)} findings, {suppressed} reviewed exceptions, {len(stale)} stale exceptions.")
    return int(bool(findings or stale))


if __name__ == "__main__":
    sys.exit(main())
