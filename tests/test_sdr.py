"""Build the SDR register models and check enabled paths without devices."""
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from esp32fun import find_compiler, find_python, output_directory
from check_images import validate_image
from targets import TARGETS, memory_target

CHIPS = ('esp32', 'esp32c3', 'esp32s3', 'esp32c5', 'esp32c6')


class SdrTests(unittest.TestCase):
    def test_register_models(self):
        with tempfile.TemporaryDirectory() as dest:
            cc = os.environ.get("CC") or shutil.which("gcc") or "clang"
            for chip, model in ([(c, 'sdr_model') for c in CHIPS] +
                                [(c, 'sdr_tx_model') for c in CHIPS if c != 'esp32c5']):
                with self.subTest(chip=chip, model=model):
                    exe = Path(dest) / (chip + (".exe" if os.name == "nt" else ""))
                    subprocess.run([cc, "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
                                    "-Iesp32fun", "-DESP32FUN_" + chip.upper(),
                                    f"tests/{model}.c", "-o", exe], cwd=ROOT, check=True)
                    subprocess.run([exe], check=True, timeout=15)

    def test_apertures(self):
        for chip, start, end in (("esp32", 0x3ffe8000, 0x3fff8000),
                                 ("esp32s3", 0x3fcd0000, 0x3fce0000),
                                 ("esp32c3", 0x3fca0000, 0x3fcc0000),
                                 ("esp32s3", 0x3fcb0000, 0x3fcc0000),
                                 ("esp32c6", 0x40820000, 0x40860000),
                                 ("esp32c5", 0x40820000, 0x40860000)):
            for ram_boot in (False, True):
                t = memory_target(chip, ram_boot=ram_boot, sdr=True)
                for area in ("iram", "dram", "stack"):
                    low = t[area] - (t["alias"] if area == "iram" else 0)
                    high = low + t[area + "_length"]
                    self.assertTrue(high <= start or low >= end, (chip, ram_boot, area))

    def test_sdr_rejects_non_direct_profiles(self):
        for chip in CHIPS:
            for profile in ("runtime", "rtos", "boot-selector", "boot-app"):
                with self.subTest(chip=chip, profile=profile):
                    with self.assertRaisesRegex(ValueError, "direct memory profile"):
                        memory_target(chip, memory_profile=profile, sdr=True)

    def test_enabled_images(self):
        for chip in CHIPS:
            for name in ("sdr_rx", "sdr_tx"):
                with self.subTest(project=name, chip=chip), tempfile.TemporaryDirectory() as dest:
                    project = Path(dest)
                    shutil.copyfile(ROOT / "examples" / name / "main.c", project / "main.c")
                    enable = "FUN_SDR_TX_ENABLE" if name == "sdr_tx" else "FUN_SDR_C5_PADS_FREE"
                    subprocess.run([find_python(), "tools/esp32fun.py", "build", "--chip", chip,
                                    "--project", project, "--sdr", "-D", enable + "=1"],
                                   cwd=ROOT, stdout=subprocess.DEVNULL, check=True)
                    folder = output_directory(project, chip)
                    validate_image(folder / "firmware.bin", chip, sdr=True)
                    manifest = json.loads((folder / "manifest.json").read_text(encoding="utf-8"))
                    self.assertTrue(manifest["sdr"])
                    self.assertFalse(manifest["radio_archives_linked"])
                    self.assertIn("FUN_SDR_RESERVED=1", manifest["defines"])
                    if chip in ("esp32", "esp32s3"):
                        with self.assertRaisesRegex(ValueError, "outside reserved SRAM"):
                            validate_image(folder / "firmware.bin", chip)
                    text = (folder / "firmware.map").read_text(errors="replace")
                    symbol = "samples" if name == "sdr_tx" else "ring" if chip == "esp32c5" else "words"
                    self.assertIn(".bss." + symbol, text)
                    archives = set(re.findall(r"[\w.-]+\.a\(", text))
                    self.assertFalse(archives - {"libgcc.a("}, archives)

    def test_ram_boot_sdr_images(self):
        for chip in ("esp32", "esp32s3"):
            with self.subTest(chip=chip), tempfile.TemporaryDirectory() as dest:
                project = Path(dest)
                shutil.copyfile(ROOT / "examples" / "sdr_rx" / "main.c", project / "main.c")
                subprocess.run([find_python(), "tools/esp32fun.py", "build", "--chip", chip,
                                "--project", project, "--ram-image", "--sdr"],
                               cwd=ROOT, stdout=subprocess.DEVNULL, check=True)
                folder = output_directory(project, chip)
                validate_image(folder / "firmware.bin", chip, ram_boot=True, sdr=True)
                manifest = json.loads((folder / "manifest.json").read_text(encoding="utf-8"))
                self.assertEqual(manifest["boot"], "rom-ram")
                self.assertTrue(manifest["sdr"])

    def test_cpp_headers(self):
        for chip in ("esp32c3", "esp32s3"):
            with self.subTest(chip=chip), tempfile.TemporaryDirectory() as dest:
                src = Path(dest) / "check.cpp"
                obj = Path(dest) / "check.o"
                src.write_text('#include "radio/sdr/iq.h"\n'
                               'int main() { uint32_t w = 0; int i = 0, q = 0; '
                               'int8_t i4 = 0, q4 = 0; int16_t out[2] = {0, 0}; '
                               'fun_sdr_filter f; '
                               'return fun_sdr_pack(1, -1, &w) | fun_sdr_unpack(w, &i, &q) '
                               '| fun_sdr_unpack_iq4(0x87u, &i4, &q4) | fun_sdr_tone(&w, 1, 0, 10) '
                               '| fun_sdr_filter_init(&f, 4) '
                               '| fun_sdr_filter_push(&f, 1, -1, out); }\n',
                               encoding="utf-8")
                cxx = find_compiler(chip=chip, cxx=True)
                target = TARGETS[chip]
                arch = (["-mlongcalls", "-mtext-section-literals"]
                        if target["architecture"] == "xtensa"
                        else ["-march=rv32imc_zicsr_zifencei", "-mabi=ilp32", "-msmall-data-limit=0"])
                subprocess.run([str(cxx), *arch, "-std=c++11", "-fno-exceptions", "-fno-rtti",
                                "-Os", "-ffreestanding", "-Wall", "-Wextra", "-Werror",
                                "-DFUN_SDR_RESERVED=1",
                                "-include", str(ROOT / "esp32fun" / "targets" / f"{chip}.h"),
                                "-I", str(ROOT / "esp32fun"), "-c", str(src), "-o", str(obj)],
                               check=True)
