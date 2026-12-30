#!/usr/bin/env python3
import importlib.util
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "tools/check_cpp_patterns.py"
spec = importlib.util.spec_from_file_location("patterns", SCRIPT)
patterns = importlib.util.module_from_spec(spec)
sys.modules[spec.name] = patterns
spec.loader.exec_module(patterns)


class PatternTests(unittest.TestCase):
    def test_module_sources_are_scanned(self):
        with tempfile.TemporaryDirectory(dir="/tmp") as temporary:
            root = Path(temporary)
            for name in ("schema.cppm", "queries.ixx", "notes.txt"):
                (root / name).write_text("export module example;\nstd::to_string(42);\n")
            sources = patterns.source_files([root])
            self.assertEqual({p.name for p in sources}, {"schema.cppm", "queries.ixx"})
            for source in sources:
                self.assertEqual([f.rule for f in patterns.scan(source.name, source.read_text())],
                                 ["number-text"])

    def test_all_rules(self):
        samples = {
            "number-parse": 'std::strtoull(p, nullptr, 10);',
            "number-text": 'std::to_string(n);',
            "stdio-format": 'std::fprintf(stderr, "%d", n);',
            "buffer-format": 'std::snprintf(out, size, "%s", path);',
            "c-string": '::strncpy(out, p, n);',
            "raw-memory": 'std::memcpy(out, p, n);',
            "c-allocation": 'std::malloc(n);',
            "owner-reset": 'file.value = -1;',
            "decimal-digit": "out = '0' + (value % 10);",
        }
        self.assertEqual(set(samples), {r.id for r in patterns.RULES})
        for rule, source in samples.items():
            with self.subTest(rule=rule):
                found = patterns.scan("x.cpp", source)
                self.assertEqual([f.rule for f in found], [rule])
                self.assertTrue(found[0].suggestion)

    def test_comments_literals_and_digit_separators(self):
        source = '''// printf(x)
/* malloc(n); */
auto a = "strcpy(x); \\\" printf(x)";
auto b = u8R"sql(SELECT 'printf(x)' /* strtol(x) */)sql";
auto c = '\\'';
auto n = 1'000'000;
std::printf("real");
'''
        found = patterns.scan("x.cpp", source)
        self.assertEqual([(f.rule, f.line, f.column) for f in found], [("stdio-format", 7, 6)])

    def test_multiline_and_spliced_lines(self):
        source = '// ignored \\\n printf(x);\nstd::str\\\ntol\n(p, end, 10);\n'
        found = patterns.scan("x.cpp", source)
        self.assertEqual([(f.rule, f.line, f.column) for f in found], [("number-parse", 3, 6)])

    def test_modern_alternatives_and_posix_are_allowed(self):
        source = 'std::from_chars(a,b,n);std::to_chars(a,b,n);std::println("x");std::ranges::copy(a,b);pwrite(fd,p,n,offset);fd=owner.release();'
        self.assertEqual(patterns.scan("x.cpp", source), [])

    def test_exact_count_exceptions_and_staleness(self):
        found = patterns.scan("x.cpp", "printf(x);")
        k = patterns.key(found[0])
        exceptions = {k: dict(path="x.cpp", rule="stdio-format", source=k[2], count=1, reason="protocol")}
        self.assertEqual(patterns.partition(found, exceptions, {"x.cpp"}), ([], [], 1))
        visible, stale, _ = patterns.partition(found * 2, exceptions, {"x.cpp"})
        self.assertEqual(len(visible), 2)
        self.assertEqual(len(stale), 1)
        self.assertEqual(len(patterns.partition([], exceptions, {"x.cpp"})[1]), 1)
        self.assertEqual(patterns.partition([], exceptions, {"other.cpp"})[1], [])

    def test_cli_exit_codes_and_json(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "test.cpp"
            path.write_text('printf("x");')
            result = subprocess.run([sys.executable, str(SCRIPT), "--json", str(path)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 1)
            self.assertEqual(json.loads(result.stdout)["findings"][0]["rule"], "stdio-format")
            path.write_text('std::println("x");')
            self.assertEqual(subprocess.run([sys.executable, str(SCRIPT), str(path)], capture_output=True).returncode, 0)
            path.unlink()
            self.assertEqual(subprocess.run([sys.executable, str(SCRIPT), str(path)], capture_output=True).returncode, 2)


if __name__ == "__main__":
    unittest.main()
