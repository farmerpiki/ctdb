"""Enforce the import-only library / textual platform-module boundary."""
import importlib.util
from pathlib import Path
import re
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("generate_module", ROOT / "tools/generate_module.py")
generator = importlib.util.module_from_spec(spec)
spec.loader.exec_module(generator)


class ModuleGenerationTests(unittest.TestCase):
    def test_every_expanded_header_is_installed_and_triggers_regeneration(self):
        cmake=(ROOT/'CMakeLists.txt').read_text()
        start=cmake.index('target_sources(ctdb INTERFACE FILE_SET HEADERS')
        end=cmake.index(')\n',start)
        headers=set(re.findall(r'include/(ctdb/[^"\n]+\.hpp)',cmake[start:end]))
        for name in generator.MODULES:
            expanded=set(re.findall(r'#line 1 "(ctdb/[^"\n]+)"',generator.generate(ROOT/'include',name)))
            with self.subTest(module=name):self.assertFalse(expanded-headers,sorted(expanded-headers))

    def test_library_modules_only_import(self):
        for name in generator.MODULES:
            if name.startswith("ctdb.platform"):
                continue
            with self.subTest(module=name):
                source = generator.generate(ROOT / "include", name)
                self.assertNotIn("#include", source)
                self.assertNotIn("\nmodule;", source)
                self.assertIn("import std;", source)
                self.assertIn("export import", source)

    def test_platform_headers_only_in_global_fragment(self):
        for name in ("ctdb.platform", "ctdb.platform.uring"):
            with self.subTest(module=name):
                source = generator.generate(ROOT / "include", name)
                fragment, interface = source.split(f"export module {name};", 1)
                self.assertIn("module;", fragment)
                self.assertIn("#include", fragment)
                self.assertNotIn("#include", interface)
                self.assertIn("namespace ctdb::platform", interface)

    def test_headers_have_one_module_owner(self):
        owners = {}
        for module in generator.MODULES:
            source = generator.generate(ROOT / "include", module)
            for header in re.findall(r'#line 1 "(ctdb/[^"\n]+)"', source):
                self.assertNotIn(header, owners, f"{header}: {owners.get(header)} and {module}")
                owners[header] = module
        self.assertEqual(owners["ctdb/sql.hpp"], "ctdb.query")
        self.assertEqual(owners["ctdb/database.hpp"], "ctdb.memory")
        self.assertEqual(owners["ctdb/transactions.hpp"], "ctdb.persistence")

    def test_query_dependencies_exclude_durability_and_concurrency(self):
        dependencies = generator.header_dependencies(ROOT / "include", "ctdb.query")
        self.assertIn("ctdb/sql.hpp", dependencies)
        self.assertTrue(dependencies.isdisjoint({"ctdb/database.hpp", "ctdb/transactions.hpp",
            "ctdb/persistence.hpp", "ctdb/group_commit.hpp", "ctdb/sql_mutation.hpp"}))
        self.assertIn("ctdb/transactions.hpp",
            generator.header_dependencies(ROOT / "include", "ctdb.persistence"))

    def test_memory_dependencies_exclude_sql_and_durability(self):
        dependencies=generator.header_dependencies(ROOT / "include", "ctdb.memory")
        self.assertIn("ctdb/database.hpp", dependencies)
        self.assertIn("ctdb/sql_schema.hpp", dependencies)
        self.assertTrue(dependencies.isdisjoint({"ctdb/sql.hpp", "ctdb/detail/sql_parser.hpp",
            "ctdb/detail/sql_plan.hpp", "ctdb/persistence.hpp", "ctdb/transactions.hpp",
            "ctdb/sql_mutation.hpp", "ctdb/group_commit.hpp"}))

    def test_persistence_dependencies_exclude_sql_compilation(self):
        dependencies=generator.header_dependencies(ROOT / "include", "ctdb.persistence")
        self.assertIn("ctdb/transactions.hpp", dependencies)
        self.assertIn("ctdb/persistence.hpp", dependencies)
        self.assertTrue(dependencies.isdisjoint({"ctdb/sql.hpp", "ctdb/detail/sql_parser.hpp",
            "ctdb/detail/sql_plan.hpp", "ctdb/sql_mutation.hpp", "ctdb/group_commit.hpp"}))

    def test_dependency_file_discovers_new_includes(self):
        with tempfile.TemporaryDirectory(dir="/tmp") as temporary:
            root = Path(temporary) / "headers with spaces"
            (root / "ctdb").mkdir(parents=True)
            platform = root / "ctdb/platform.hpp"
            platform.write_text("#include <ctdb/extra.hpp>\n")
            (root / "ctdb/extra.hpp").write_text("\n")
            dependencies = generator.dependency_file(root, "ctdb.platform", Path(temporary) / "platform.cppm")
            self.assertIn("headers\\ with\\ spaces/ctdb/extra.hpp", dependencies)
            self.assertIn("headers\\ with\\ spaces/ctdb/platform.hpp", dependencies)

    def test_reject_conditional_sources(self):
        with tempfile.TemporaryDirectory(dir="/tmp") as temporary:
            root = Path(temporary)
            (root / "ctdb").mkdir()
            (root / "ctdb/platform.hpp").write_text("#if FOO\n#endif\n")
            with self.assertRaisesRegex(ValueError, "unsupported module-source directive"):
                generator.generate(root, "ctdb.platform")

    def test_reject_system_headers_outside_boundary(self):
        with tempfile.TemporaryDirectory(dir="/tmp") as temporary:
            root = Path(temporary)
            (root / "ctdb").mkdir()
            (root / "ctdb/platform.hpp").write_text("\n")
            (root / "ctdb/ctdb.hpp").write_text("#include <unistd.h>\n")
            for name in ("exact_integer", "decimal", "array_value", "execution", "detail/numeric_moments", "sql_schema"):
                (root / f"ctdb/{name}.hpp").parent.mkdir(parents=True, exist_ok=True)
                (root / f"ctdb/{name}.hpp").write_text("\n")
            with self.assertRaisesRegex(ValueError, "system header belongs in the platform boundary"):
                generator.generate(root, "ctdb.core")


if __name__ == "__main__":
    unittest.main()
