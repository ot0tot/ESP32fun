"""Compiler selection for fresh setup and upgrades, without downloading tools."""
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import esp32fun


class ToolchainTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.idf = self.root / "idf"
        (self.root / "tools").mkdir()
        lock = (ROOT / "tools/toolchains.json").read_bytes()
        (self.root / "tools/toolchains.json").write_bytes(lock)
        self.version = json.loads(lock)["riscv"]["version"]
        for context in (patch.object(esp32fun, "ROOT", self.root),
                        patch.dict(os.environ, PATH="", IDF_TOOLS_PATH=str(self.idf),
                                   ESP32FUN_CC="")):
            context.start()
            self.addCleanup(context.stop)

    def driver(self, directory, name="riscv32-esp-elf-gcc"):
        path = directory / (name + (".exe" if os.name == "nt" else ""))
        path.parent.mkdir(parents=True, exist_ok=True)
        path.touch()
        path.chmod(0o755)
        return path

    def test_upgrade_ignores_other_installed_versions(self):
        package = "riscv32-esp-elf"
        local = self.root / ".tools"
        idf = self.idf / "tools" / package
        self.driver(local / "riscv-esp-13.2.0_20240530" / package / "bin")
        self.driver(idf / "esp-99.0.0_20990101" / package / "bin")
        with self.assertRaisesRegex(RuntimeError, "setup.py"):
            esp32fun.find_compiler()
        existing = self.driver(idf / self.version / package / "bin")
        self.assertEqual(esp32fun.find_compiler(), existing)
        installed = self.driver(local / ("riscv-" + self.version) / package / "bin")
        self.assertEqual(esp32fun.find_compiler(), installed)

    def test_xtensa_selects_chip_specific_driver(self):
        directory = self.root / ".tools" / ("xtensa-" + self.version) / "xtensa-esp-elf/bin"
        for chip in ("esp32", "esp32s2", "esp32s3"):
            expected = self.driver(directory, f"xtensa-{chip}-elf-gcc")
            self.assertEqual(esp32fun.find_compiler(chip=chip), expected)

    @patch("esp32fun.subprocess.run")
    def test_path_requires_exact_release(self, run):
        compiler = self.driver(self.root / "bin")
        os.environ["PATH"] = str(compiler.parent)
        run.return_value.returncode = 0
        run.return_value.stdout = b"gcc (crosstool-NG esp-16.2.0_20000101) 16.2.0"
        with self.assertRaisesRegex(RuntimeError, "setup.py"):
            esp32fun.find_compiler()
        run.return_value.stdout = f"gcc (crosstool-NG {self.version}) 16.2.0".encode()
        found = esp32fun.find_compiler()
        self.assertEqual(found, compiler)
        self.assertEqual(found.name, compiler.name)
        run.side_effect = OSError("unusable compiler")
        with self.assertRaisesRegex(RuntimeError, "setup.py"):
            esp32fun.find_compiler()

    def test_explicit_compiler_takes_precedence(self):
        preferred = self.driver(self.root / "a")
        override = self.driver(self.root / "b")
        os.environ["ESP32FUN_CC"] = str(preferred)
        self.assertEqual(esp32fun.find_compiler(), preferred)
        self.assertEqual(esp32fun.find_compiler(str(override)), override)
        with self.assertRaisesRegex(RuntimeError, "Compiler not found"):
            esp32fun.find_compiler("missing-gcc")
