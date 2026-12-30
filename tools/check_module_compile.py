"""Check a fixture with CMake's actual compiler/module configuration."""
import argparse
import json
from pathlib import Path
import shlex
import subprocess

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--commands", type=Path, required=True)
parser.add_argument("--reference", required=True)
parser.add_argument("--input", required=True)
parser.add_argument("--examples", required=True)
parser.add_argument("--expected", help="Expected rejection diagnostic; omit for a valid program")
args = parser.parse_args()
entry = next(e for e in json.loads(args.commands.read_text()) if e["file"] == args.reference)
original = iter(entry.get("arguments") or shlex.split(entry["command"]))
command = []
for flag in original:
    if flag in ("-o", "-MF", "-MT", "-MQ"):
        next(original)
    elif flag not in ("-c", "-MD", "-MMD", args.reference) and not flag.startswith("-fdeps-"):
        command.append(flag)
command += ["-fsyntax-only", "-I" + args.examples, args.input]
result = subprocess.run(command, cwd=entry["directory"], capture_output=True, text=True)
if args.expected is None:
    if result.returncode != 0:
        raise SystemExit(f"Valid program failed to compile: {args.input}\n{result.stderr}")
    raise SystemExit(0)
if result.returncode == 0:
    raise SystemExit(f"Invalid program unexpectedly compiled: {args.input}")
if result.returncode != 1 or "internal compiler error" in result.stderr:
    raise SystemExit(f"Compiler failed unexpectedly: {args.input}\n{result.stderr}")
if args.expected not in result.stderr:
    raise SystemExit(f"Expected diagnostic {args.expected!r} not found:\n{result.stderr}")
