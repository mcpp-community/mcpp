"""Every pack-owned backend drive uses the focused build-options policy."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]


class PackBuildOptionsStructure(unittest.TestCase):
    def test_policy_interface_precedes_private_implementation(self):
        source = (ROOT / "src/pack/build_options.cppm").read_text(encoding="utf-8")
        interface, implementation = source.split("module :private;", 1)
        self.assertIn("export module mcpp.pack.build_options;", interface)
        self.assertIn("build_options(bool verbose, bool keepGoing = false);", interface)
        self.assertNotIn("return ", interface)
        self.assertIn("out.verbose = verbose;", implementation)
        self.assertIn("out.keepGoing = keepGoing;", implementation)
        self.assertLess(len(source.splitlines()), 40)

    def test_all_backend_drives_use_the_shared_policy(self):
        for name, count in (("pipeline", 4), ("library_pipeline", 1)):
            source = (ROOT / f"src/pack/{name}.cppm").read_text(encoding="utf-8")
            _, implementation = source.split("module :private;", 1)
            self.assertIn("import mcpp.pack.build_options;", implementation)
            self.assertEqual(source.count("build_options(mcpp::log::is_verbose()"), count)
            self.assertNotIn("mcpp::build::BuildOptions bo;", source)
            self.assertNotIn("mcpp::build::BuildOptions dbo;", source)
        self.assertIn("build_options(mcpp::log::is_verbose(), run.several)", (ROOT / "src/pack/pipeline.cppm").read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
