"""The project CRT policy stays in its leaf, not in flag assembly or host setup."""

from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[2]
LEAF = ROOT / "modules/toolchain-model/src/msvc_runtime_policy.cppm"
POLICY = "omit_clang_msvc_default_libraries"
IMPORT = "import mcpp.toolchain.msvc_runtime_policy;"


class MsvcRuntimePolicyStructure(unittest.TestCase):
    def test_leaf_exports_a_declaration_before_its_private_implementation(self):
        source = LEAF.read_text(encoding="utf-8")
        interface, implementation = source.split("module :private;", 1)
        self.assertIn("export module mcpp.toolchain.msvc_runtime_policy;", interface)
        self.assertRegex(interface, rf"bool\s+{POLICY}\s*\([^)]*\)\s*;")
        self.assertNotRegex(interface, r"\breturn\b")
        self.assertRegex(implementation, rf"bool\s+{POLICY}\s*\([^)]*\)\s*\{{")
        self.assertIn('std::string("-nostdlib")', implementation)
        self.assertLessEqual(len(source.splitlines()), 50)
        # This repository folds ordinary implementation units into private fragments.
        self.assertFalse(LEAF.with_suffix(".cpp").exists())
        for path in LEAF.parent.glob("*.cpp"):
            self.assertNotRegex(path.read_text(encoding="utf-8"),
                                r"(?m)^\s*module\s+mcpp\.toolchain\.msvc_runtime_policy\s*;",
                                str(path))

    def test_flag_assembly_imports_the_leaf_only_in_its_private_fragment(self):
        source = (ROOT / "src/build/flags.cppm").read_text(encoding="utf-8")
        interface, implementation = source.split("module :private;", 1)
        self.assertNotIn(IMPORT, interface)
        self.assertEqual(implementation.count(IMPORT), 1)
        # Assembly consumes one decision over parsed words; it does not duplicate the policy.
        self.assertEqual(source.count(POLICY + "("), 1)
        self.assertEqual(source.count('" -fms-omit-default-lib"'), 1)
        self.assertRegex(implementation, re.compile(
            rf"if\s*\(mcpp::toolchain::{POLICY}\(plan\.toolchain,\s*linkWords\)\)"
            r'\s*msvc_base\s*\+=\s*" -fms-omit-default-lib";'))
        self.assertIn("mcpp::manifest::flag_words(plan.manifest.buildConfig.ldflags)", implementation)

    def test_project_policy_is_not_duplicated_in_host_or_standard_module_flags(self):
        for name in ("hostflags", "stdmod"):
            with self.subTest(module=name):
                source = (ROOT / f"src/toolchain/{name}.cppm").read_text(encoding="utf-8")
                self.assertNotIn(IMPORT, source)
                self.assertNotIn(POLICY, source)
                self.assertNotIn("-fms-omit-default-lib", source)


if __name__ == "__main__":
    unittest.main()
