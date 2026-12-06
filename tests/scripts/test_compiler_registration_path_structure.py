"""Registration's real start methods keep their implementation private."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]


class CompilerRegistrationPathStructure(unittest.TestCase):
    def test_start_implementations_are_private(self):
        source = (ROOT / "src/build/schedule/compiler_transaction.cppm").read_text(encoding="utf-8")
        interface, implementation = source.split("module :private;", 1)
        start = interface.split("class Witnesses {", 1)[1].split("~Witnesses()", 1)[0]
        self.assertNotIn("listen(", start)
        self.assertNotIn("return ", start)
        self.assertEqual(implementation.count("Witnesses::start("), 2)

    def test_default_route_reaches_real_listener_and_publication(self):
        source = (ROOT / "src/build/schedule/compiler_transaction.cppm").read_text(encoding="utf-8")
        implementation = source.split("module :private;", 1)[1]
        self.assertIn("return start(generation,*runtime);", implementation)
        self.assertIn("os::ipc::listener::listen(result->directory_,result->name_)", implementation)
        self.assertIn('publish(generation/"transport","mcpp-unit-transport-v1",{spelling(result->directory_),result->name_})', implementation)
        self.assertIn('connect(directory_,name_)', source)


if __name__ == "__main__":
    unittest.main()
