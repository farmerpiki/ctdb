"""Check that translation-unit partitioning preserves cases and incremental builds."""
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import generate


def fixture(index, status="supported"):
    return {"id": f"test_{index}", "status": status, "kind": "query",
            "table": "t", "columns": [{"name": "id", "type": "INTEGER", "primary_key": True}],
            "rows": [[index]], "capacity": 4, "text_bytes": 16,
            "sql": "SELECT * FROM t"}


class PartitionTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(dir="/tmp")
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.cases = [fixture(0), fixture(1, "blocked"), fixture(2), fixture(3), fixture(4)]
        self.mock = patch.object(generate, "load", return_value=self.cases)
        self.mock.start()
        self.addCleanup(self.mock.stop)

    def test_same_definitions_and_execution_order(self):
        generate.generate(self.root / "single.cpp", 0)
        generate.generate(self.root / "split.cpp", 2)
        single = (self.root / "single.cpp").read_text()
        driver = (self.root / "split.cpp").read_text()
        prelude = '#include <ctdb/api.hpp>\n#include "support.hpp"\n'
        definitions = ''.join((self.root / f"split_{i}.cpp").read_text().removeprefix(prelude)
                              for i in range(3))
        self.assertEqual(definitions, single.removeprefix(prelude).split("int main(")[0])
        self.assertEqual(driver.split("int main(")[1], single.split("int main(")[1])
        self.assertNotIn("case_test_1", driver)
        self.assertEqual(driver.count("void case_"), 4)

    def test_only_changed_unit_is_rewritten(self):
        output = self.root / "split.cpp"
        generate.generate(output, 2)
        before = {p: p.stat().st_mtime_ns for p in self.root.glob("*.cpp")}
        generate.generate(output, 2)
        self.assertEqual(before, {p: p.stat().st_mtime_ns for p in before})
        contents = {p: p.read_text() for p in before}
        self.cases[2]["sql"] = "SELECT id+1 FROM t"
        generate.generate(output, 2)
        self.assertEqual([p.name for p in before if p.read_text() != contents[p]], ["split_1.cpp"])
        for p in before:
            if p.name != "split_1.cpp":
                self.assertEqual(p.stat().st_mtime_ns, before[p])

    def test_empty_manifest_keeps_a_known_output(self):
        self.cases.clear()
        generate.generate(self.root / "empty.cpp", 32)
        self.assertEqual(sorted(p.name for p in self.root.glob("*.cpp")), ["empty.cpp", "empty_0.cpp"])

    def test_focused_batch_reuses_identical_case_definitions(self):
        generate.generate(self.root / "focused.cpp",0,"test_2")
        source=(self.root / "focused.cpp").read_text()
        self.assertIn("\n".join(generate.case_lines(self.cases[2])),source)
        self.assertEqual(source.count("void case_"),1)
        self.assertNotIn("case_test_0",source)
        with self.assertRaisesRegex(ValueError,"No cases match"):
            generate.generate(self.root / "missing.cpp",0,"absent_")

    def test_invalid_batch_size(self):
        with self.assertRaisesRegex(ValueError, "nonnegative"):
            generate.generate(self.root / "bad.cpp", -1)


if __name__ == "__main__":
    unittest.main()
