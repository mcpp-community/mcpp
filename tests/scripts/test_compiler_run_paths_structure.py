"""The real owner and clean paths use the same focused path-location module."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]


class CompilerRunPathsStructure(unittest.TestCase):
    def test_interface_precedes_private_implementation(self):
        source = (ROOT / "src/build/schedule/run_paths.cppm").read_text(encoding="utf-8")
        interface, implementation = source.split("module :private;", 1)
        self.assertIn("struct RunsLocation", interface)
        self.assertNotIn("return ", interface)
        self.assertNotIn("import mcpp.home;", interface)
        self.assertIn("locate_runs(", implementation)
        self.assertLess(len(source.splitlines()), 90)

    def test_owner_and_clean_have_no_private_reimplementation(self):
        source = (ROOT / "src/build/schedule/detach_codegen.cppm").read_text(encoding="utf-8")
        self.assertIn("import mcpp.build.schedule.run_paths;", source)
        self.assertIn("using run_paths::locate_runs;", source)
        self.assertIn("using run_paths::plan_runs_root;", source)
        self.assertNotIn("struct RunsLocation", source)
        self.assertNotIn("std::string> locate_runs(", source)
        self.assertIn("retire_compiler_runs(const std::filesystem::path& outputDir)", source)
        self.assertIn("auto located = locate_runs(outputDir);", source)
        self.assertIn('state->generation / "owner.lock"', source)
        self.assertIn("mcpplibs::os::fs::lock::acquire", source)


if __name__ == "__main__":
    unittest.main()
