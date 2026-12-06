"""The linker policy is one toolchain-model leaf, shared only by link callers."""
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[2]
LEAF = "clang_linker_override"
FUNCTION = "clang_linker_override_tokens"
MODULE = "mcpp.toolchain." + LEAF


class LinkerPolicyStructure(unittest.TestCase):
    def test_leaf_interface_precedes_private_implementation(self):
        path = ROOT / "modules/toolchain-model/src" / (LEAF + ".cppm")
        source = path.read_text(encoding="utf-8")
        self.assertEqual(source.count("module :private;"), 1)
        interface, implementation = source.split("module :private;", 1)
        self.assertIn("export module " + MODULE + ";", interface)
        self.assertRegex(interface, re.escape(FUNCTION) + r"\([^;]+\);")
        self.assertNotIn("return ", interface)
        self.assertIn(FUNCTION + "(", implementation)
        self.assertFalse(path.with_suffix(".cpp").exists())
        self.assertLess(len(source.splitlines()), 65)

    def test_project_and_host_reuse_the_leaf_only_in_private_implementation(self):
        for relative in ("src/build/flags.cppm", "src/toolchain/hostflags.cppm"):
            source = (ROOT / relative).read_text(encoding="utf-8")
            interface, implementation = source.split("module :private;", 1)
            statement = "import " + MODULE + ";"
            self.assertNotIn(statement, interface)
            self.assertEqual(implementation.count(statement), 1)
            self.assertEqual(implementation.count(FUNCTION + "("), 1)
            self.assertNotRegex(implementation, r"(?:path|vector<[^>]+>)\s+" + re.escape(FUNCTION))

    def test_regressions_live_with_their_owning_packages(self):
        self.assertTrue((ROOT / "modules/toolchain-model/tests" / ("test_" + LEAF + ".cpp")).is_file())
        self.assertTrue((ROOT / "tests/unit" / ("test_" + LEAF + "_flags.cpp")).is_file())


if __name__ == "__main__":
    unittest.main()
