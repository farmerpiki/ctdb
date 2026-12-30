#!/usr/bin/env python3
"""Run optional semantic checks, explicitly distinguishing partial/full coverage."""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--clang-tidy", default="clang-tidy")
    parser.add_argument("--scope", choices=("transport", "full"), default="transport")
    parser.add_argument("--build-dir", type=Path, default=ROOT / "build/release")
    parser.add_argument("--strict", action="store_true", help="treat recommendations as errors")
    parser.add_argument("files", nargs="*", type=Path, help="full scope: translation units in compile_commands.json")
    args = parser.parse_args()
    executable = shutil.which(args.clang_tidy)
    if not executable:
        parser.error(f"clang-tidy not found: {args.clang_tidy}")
    common = [executable, f"--config-file={ROOT / '.clang-tidy'}"]
    if args.strict:
        common.append("--warnings-as-errors=*")
    if args.scope == "transport":
        if args.files:
            parser.error("explicit files require --scope full")
        print("Partial semantic coverage: storage_io.hpp, uring.hpp, uring_batch.hpp only. "
              "Reflection/database headers are NOT checked.", flush=True)
        # This independent TU needs neither GCC reflection nor its module flags.
        # Do not strip those flags from real reflection-dependent translation units.
        with tempfile.TemporaryDirectory(prefix="ctdb-tidy-") as directory:
            source = Path(directory) / "transport.cpp"
            source.write_text("#include <ctdb/uring_batch.hpp>\n"
                              "template class ctdb::uring_batch_io<4, 4096>;\n")
            return subprocess.run([*common, str(source), "--", "-std=c++26", f"-I{ROOT / 'include'}"], cwd=ROOT).returncode
    database = args.build_dir.resolve() / "compile_commands.json"
    if not database.is_file():
        parser.error(f"missing compilation database: {database}; configure the release preset first")
    # Reject an unsupported frontend before feeding it the database templates:
    # clang-tidy 21 can crash during recovery from GCC reflection parse errors.
    with tempfile.TemporaryDirectory(prefix="ctdb-tidy-reflection-") as directory:
        probe = Path(directory) / "reflection.cpp"
        probe.write_text("constexpr auto reflected_type = ^^int;\n")
        result = subprocess.run([*common, str(probe), "--", "-std=c++26", "-freflection"], cwd=ROOT)
        if result.returncode:
            print("Full semantic check unavailable: clang-tidy failed the reflection frontend probe.", file=sys.stderr)
            return 1
    print("Full mode uses the GCC compilation database unchanged. Unsupported reflection/module "
          "flags or syntax are failures, not a successful audit.", flush=True)
    if args.files:
        files = [p.resolve() for p in args.files]
    else:
        try:
            entries = json.loads(database.read_text())
            files = sorted({(Path(entry["directory"]) / entry["file"]).resolve() for entry in entries})
        except (OSError, ValueError, KeyError, TypeError) as error:
            parser.error(f"invalid compilation database: {error}")
    if not files:
        parser.error("no translation units selected")
    return int(subprocess.run([*common, f"-p={database.parent}", *map(str, files)], cwd=ROOT).returncode != 0)


if __name__ == "__main__":
    sys.exit(main())
