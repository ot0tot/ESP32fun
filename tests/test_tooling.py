# SPDX-License-Identifier: MIT
"""Unit and compile-check tests for tooling, runtime features, and radio headers."""
import hashlib
import io
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
from unittest import mock
import zipfile
import zlib

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))

import boot_upload
import check_examples
from esp32fun import find_compiler, find_python
import runtime_features
import setup as setup_tool
import update as update_tool


def _make_ota_reply(op, req_op, session_id=1, seq=1, rc=0, received=0, total=516,
                    phase=1, confirmed=0, candidate=0, sequence_lo=0, retries_remaining=0):
    body = struct.pack(
        "<4sBBBBIIiIIIIII",
        update_tool.OTA_MAGIC,
        update_tool.OTA_VERSION,
        op,
        req_op,
        phase,
        session_id,
        seq,
        rc,
        received,
        total,
        confirmed,
        candidate,
        sequence_lo,
        retries_remaining,
    )
    crc = zlib.crc32(body) & 0xFFFFFFFF
    return body + struct.pack("<I", crc)


def _decode_request_header(pkt):
    magic, version, op, flags, slot, session_id, seq, offset, length, reserved = (
        struct.unpack_from("<4sBBBBIIIHH", pkt, 0)
    )
    payload = pkt[24:24 + length]
    return dict(
        magic=magic, version=version, op=op, flags=flags, slot=slot,
        session_id=session_id, seq=seq, offset=offset, length=length,
        payload=payload,
    )


def _selector_line(op, rc=0, epoch=1, ready=1, active=0, received=0, total=0,
                   phase=0, confirmed=0, candidate=0, seq_lo=0, seq_hi=0, open_flag=1, query=0):
    build = "runtime-" + "a" * 20
    return (
        f"UPD {op} build={build} epoch={epoch} rc={rc} ready={ready} active={active} "
        f"received={received} total={total} phase={phase} confirmed={confirmed} "
        f"candidate={candidate} seq_lo={seq_lo} seq_hi={seq_hi} open={open_flag} query={query}\n"
    )


class _FakeSocket:
    def __init__(self, rx_bytes):
        self._buf = bytearray(rx_bytes)
        self.sent = bytearray()

    def sendall(self, data):
        self.sent.extend(data)

    def recv(self, n):
        if not self._buf:
            return b""
        out = bytes(self._buf[:n])
        del self._buf[:n]
        return out


class _FakeSerial:
    def __init__(self, response_text):
        self._rx = io.BytesIO(response_text.encode("ascii"))
        self.tx = bytearray()

    @property
    def in_waiting(self):
        pos = self._rx.tell()
        self._rx.seek(0, io.SEEK_END)
        end = self._rx.tell()
        self._rx.seek(pos)
        return max(0, end - pos)

    def write(self, data):
        self.tx.extend(data)
        return len(data)

    def flush(self):
        pass

    def read(self, n):
        return self._rx.read(n)


class UpdateProtocolTests(unittest.TestCase):
    def setUp(self):
        self.blob = bytes(range(256)) * 2 + b"ABCD"  # 516 bytes, valid (>512, %4==0)

    def test_upload_rejects_non_advancing_chunk_ack(self):
        for bad_received in (0, 10, len(self.blob) + 1):
            with self.subTest(bad_received=bad_received):
                def exchange(pkt):
                    req = _decode_request_header(pkt)
                    if req["op"] == update_tool.OTA_OP_BEGIN:
                        return _make_ota_reply(update_tool.OTA_OP_ACK, req["op"], received=0, total=len(self.blob))
                    if req["op"] == update_tool.OTA_OP_CHUNK:
                        return _make_ota_reply(update_tool.OTA_OP_ACK, req["op"], received=bad_received, total=len(self.blob))
                    raise AssertionError("unexpected op")

                client = update_tool.OtaPacketClient(exchange, max_retries=1)
                with self.assertRaises(update_tool.OtaProtocolError):
                    client.upload(self.blob, slot=0, chunk_size=128)

    def test_upload_rejects_begin_ack_past_end(self):
        def exchange(pkt):
            req = _decode_request_header(pkt)
            return _make_ota_reply(update_tool.OTA_OP_ACK, req["op"], received=len(self.blob) + 4, total=len(self.blob))

        client = update_tool.OtaPacketClient(exchange, max_retries=0)
        with self.assertRaises(update_tool.OtaProtocolError):
            client.upload(self.blob, slot=0, chunk_size=128)

    def test_upload_nack_at_len_blob_never_sends_empty_chunk(self):
        chunk_lengths = []
        nacked = False

        def exchange(pkt):
            nonlocal nacked
            req = _decode_request_header(pkt)
            if req["op"] == update_tool.OTA_OP_BEGIN:
                return _make_ota_reply(update_tool.OTA_OP_ACK, req["op"], received=0, total=len(self.blob))
            if req["op"] == update_tool.OTA_OP_CHUNK:
                chunk_lengths.append(req["length"])
                if not nacked:
                    nacked = True
                    return _make_ota_reply(update_tool.OTA_OP_NACK, req["op"], rc=-1, received=len(self.blob), total=len(self.blob))
                nxt = req["offset"] + req["length"]
                return _make_ota_reply(update_tool.OTA_OP_ACK, req["op"], received=nxt, total=len(self.blob))
            if req["op"] == update_tool.OTA_OP_FINISH:
                return _make_ota_reply(update_tool.OTA_OP_ACK, req["op"], received=len(self.blob), total=len(self.blob), phase=2)
            raise AssertionError("unexpected op")

        client = update_tool.OtaPacketClient(exchange, max_retries=2)
        report = client.upload(self.blob, slot=0, chunk_size=256)
        self.assertEqual(report["bytes"], len(self.blob))
        self.assertTrue(all(n > 0 for n in chunk_lengths), f"Empty chunk sent: {chunk_lengths}")

    def test_upload_rejects_invalid_chunk_pattern(self):
        def exchange(pkt):
            raise AssertionError("exchange should not be called for invalid chunk_pattern")

        client = update_tool.OtaPacketClient(exchange)
        for bad_pattern in ([], [0], [-1], [257], [True], ["128"], [1] * 17):
            with self.subTest(pattern=bad_pattern):
                with self.assertRaises(ValueError):
                    client.upload(self.blob, slot=0, chunk_pattern=bad_pattern)

    def test_upload_accepts_valid_chunk_pattern(self):
        chunk_lengths = []

        def exchange(pkt):
            req = _decode_request_header(pkt)
            if req["op"] == update_tool.OTA_OP_BEGIN:
                return _make_ota_reply(update_tool.OTA_OP_ACK, req["op"], received=0, total=len(self.blob))
            if req["op"] == update_tool.OTA_OP_CHUNK:
                chunk_lengths.append(req["length"])
                nxt = req["offset"] + req["length"]
                return _make_ota_reply(update_tool.OTA_OP_ACK, req["op"], received=nxt, total=len(self.blob))
            if req["op"] == update_tool.OTA_OP_FINISH:
                return _make_ota_reply(update_tool.OTA_OP_ACK, req["op"], received=len(self.blob), total=len(self.blob), phase=2)
            raise AssertionError("unexpected op")

        client = update_tool.OtaPacketClient(exchange)
        report = client.upload(self.blob, slot=0, chunk_pattern=[128, 256, 132])
        self.assertEqual(chunk_lengths, [128, 256, 132])
        self.assertEqual(report["chunks"], 3)

    def test_tcp_exchange_rejects_wrong_reply_length(self):
        for bad_len in (0, 12, 47, 49, 65535):
            with self.subTest(bad_len=bad_len):
                sock = _FakeSocket(struct.pack("<H", bad_len) + b"\x00" * 64)
                exchange = update_tool._tcp_exchange(sock)
                with self.assertRaises(update_tool.OtaProtocolError):
                    exchange(b"req")

    def test_tcp_exchange_accepts_exact_reply_length(self):
        reply = _make_ota_reply(update_tool.OTA_OP_ACK, update_tool.OTA_OP_STATUS)
        sock = _FakeSocket(struct.pack("<H", len(reply)) + reply)
        exchange = update_tool._tcp_exchange(sock)
        self.assertEqual(exchange(b"req"), reply)


class SetupToolTests(unittest.TestCase):
    def _run_install_compiler_with_zip(self, zip_entries):
        with tempfile.TemporaryDirectory() as tmp:
            tmp_path = Path(tmp)
            fake_root = tmp_path / "repo"
            (fake_root / "tools").mkdir(parents=True)
            archive_path = tmp_path / "tool.zip"
            with zipfile.ZipFile(archive_path, "w") as zf:
                for name, data in zip_entries.items():
                    zf.writestr(name, data)
            zip_bytes = archive_path.read_bytes()
            sha256 = hashlib.sha256(zip_bytes).hexdigest()
            (fake_root / "tools/toolchains.json").write_text(json.dumps({
                "riscv": {
                    "version": "test-1.0",
                    "hosts": {
                        setup_tool.host_key(): {
                            "url": "https://example.invalid/tool.zip",
                            "sha256": sha256,
                        }
                    },
                }
            }), encoding="utf-8")

            # Simulate an unresolved symlinked staging directory (e.g. /var -> /private/var on macOS).
            alias_staging = tmp_path / "alias_staging"
            alias_staging.mkdir()
            real_staging = tmp_path / "real_staging"
            real_staging.mkdir()

            orig_resolve = Path.resolve

            def fake_resolve(self, strict=False):
                s = str(self)
                prefix = str(alias_staging)
                if s == prefix or s.startswith(prefix + os.sep):
                    mapped = Path(str(real_staging) + s[len(prefix):])
                    return orig_resolve(mapped, strict=strict)
                return orig_resolve(self, strict=strict)

            class _FakeTempDir:
                def __init__(self, dir=None):
                    self.name = str(alias_staging)

                def __enter__(self):
                    return self.name

                def __exit__(self, exc_type, exc, tb):
                    return False

            def fake_urlopen(url, timeout=60):
                return io.BytesIO(zip_bytes)

            with mock.patch.object(setup_tool, "ROOT", fake_root), \
                 mock.patch.object(setup_tool.tempfile, "TemporaryDirectory", _FakeTempDir), \
                 mock.patch.object(setup_tool.urllib.request, "urlopen", fake_urlopen), \
                 mock.patch.object(setup_tool, "find_compiler", return_value=Path("fake-gcc")), \
                 mock.patch.object(Path, "resolve", fake_resolve):
                compiler = setup_tool.install_compiler(chip="esp32c3")
            dest = fake_root / ".tools/riscv-test-1.0"
            return compiler, (dest / "bin/tool.exe").read_bytes()

    def test_zip_extraction_allows_symlinked_staging_root(self):
        compiler, extracted = self._run_install_compiler_with_zip({"bin/tool.exe": b"ok"})
        self.assertEqual(compiler, Path("fake-gcc"))
        self.assertEqual(extracted, b"ok")

    def test_zip_extraction_rejects_traversal(self):
        with self.assertRaisesRegex(RuntimeError, "Unsafe archive path"):
            self._run_install_compiler_with_zip({"../escape.txt": b"bad"})

    def test_setup_requires_python_312(self):
        with mock.patch.object(sys, "argv", ["setup.py"]), \
             mock.patch.object(setup_tool.sys, "version_info", (3, 11, 9)), \
             mock.patch.object(setup_tool, "find_compiler") as find_cc, \
             mock.patch.object(setup_tool, "install_compiler") as install_cc:
            with self.assertRaisesRegex(RuntimeError, "Python 3.12"):
                setup_tool.main()
            find_cc.assert_not_called()
            install_cc.assert_not_called()


class BootUploadTests(unittest.TestCase):
    def test_meta_empty_allowed_only_for_open_and_rescan(self):
        for op in ("O", "Q"):
            with self.subTest(op=op):
                stream = _FakeSerial(_selector_line(op, rc=-70))
                client = boot_upload.SerialUpdater(stream)
                reply = client.request(op)
                self.assertEqual(reply["rc"], -70)

        for op in ("M", "X", "A", "F", "I", "W", "B"):
            with self.subTest(op=op):
                stream = _FakeSerial(_selector_line(op, rc=-70))
                client = boot_upload.SerialUpdater(stream)
                with self.assertRaises(boot_upload.UpdateRejected):
                    client.request(op)

    def test_cli_passes_slot_bytes_to_describe(self):
        with tempfile.TemporaryDirectory() as tmp:
            img = Path(tmp) / "app.ab1"
            key = Path(tmp) / "pub.bin"
            img.write_bytes(b"\x00" * 600)
            key.write_bytes(b"\x01" * 32)
            with mock.patch("boot_image.describe", return_value={"ok": True}) as desc:
                argv = [
                    "boot_upload.py",
                    "--image", str(img),
                    "--public-key", str(key),
                    "--chip", "esp32c3",
                    "--source-hz", "40000000",
                    "--slot", "0",
                    "--slot-bytes", "0x200000",
                ]
                with mock.patch.object(sys, "argv", argv):
                    boot_upload.main()
                self.assertEqual(desc.call_args.kwargs.get("slot_bytes"), 0x200000)


class CheckExamplesTests(unittest.TestCase):
    def test_validate_image_receives_memory_profile_and_ram_boot(self):
        with tempfile.TemporaryDirectory() as tmp:
            fake_root = Path(tmp)
            (fake_root / "examples").mkdir()
            (fake_root / "examples/projects.json").write_text(json.dumps({
                "examples/sample": {
                    "chips": ["esp32c3"],
                    "memory_profile": "runtime",
                    "ram_boot": True,
                }
            }), encoding="utf-8")
            ok = subprocess.CompletedProcess([], 0, "", "")
            with mock.patch.object(check_examples, "ROOT", fake_root), \
                 mock.patch.object(check_examples, "find_python", return_value="python3"), \
                 mock.patch.object(check_examples.subprocess, "run", return_value=ok) as run, \
                 mock.patch.object(check_examples, "validate_image", return_value={"bytes": 100}) as val:
                with mock.patch.object(sys, "argv", ["check_examples.py", "--chip", "esp32c3"]):
                    rc = check_examples.main()
                self.assertEqual(rc, 0)
                self.assertIn("--ram-image", run.call_args.args[0])
                self.assertEqual(val.call_args.kwargs.get("memory_profile"), "runtime")
                self.assertEqual(val.call_args.kwargs.get("ram_boot"), True)


class RuntimeFeaturesTests(unittest.TestCase):
    def test_dependency_resolution(self):
        resolved = runtime_features.resolve_features("esp32c3", requested=["settings"])
        self.assertEqual(resolved["enabled"], ["flash", "settings"])
        self.assertIn("FUN_USE_FLASH=1", resolved["defines"])
        self.assertIn("FUN_USE_SETTINGS=1", resolved["defines"])

    def test_rejects_disabled_dependency_and_conflicts(self):
        with self.assertRaises(ValueError):
            runtime_features.resolve_features("esp32c3", requested=["time"], defines=["FUN_USE_INTERRUPTS=0"])
        with self.assertRaises(ValueError):
            runtime_features.resolve_features("esp32c3", requested=["scheduler", "freertos"])

    def test_multicore_target_gating(self):
        with self.assertRaises(ValueError):
            runtime_features.resolve_features("esp32c3", requested=["multicore"])
        for chip in ("esp32", "esp32s3", "esp32p4"):
            resolved = runtime_features.resolve_features(chip, requested=["multicore"])
            self.assertIn("multicore", resolved["enabled"])

    def test_c5_uses_clic_interrupt_backend(self):
        sources = runtime_features.feature_sources("interrupts", "esp32c5")
        self.assertEqual(sources, ("fun_interrupts_clic.c", "interrupt_clic.S"))


class CrossCompileSmokeTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        try:
            cls.cc = find_compiler(chip="esp32c3")
        except RuntimeError:
            cls.cc = None
        try:
            cls.python = find_python()
        except RuntimeError:
            cls.python = None

    def test_radio_headers_syntax_check_esp32c3(self):
        if not self.cc:
            self.skipTest("RISC-V ESP compiler not available")
        for hdr in ("radio/wifi.h", "radio/ble.h", "radio/receive.h", "radio/csi.h"):
            with self.subTest(header=hdr):
                cmd = [
                    str(self.cc), "-fsyntax-only", "-x", "c",
                    "-I", str(ROOT / "esp32fun"),
                    "-include", str(ROOT / "esp32fun/targets/esp32c3.h"),
                    "-",
                ]
                res = subprocess.run(cmd, input=f'#include "{hdr}"\n', text=True, capture_output=True)
                self.assertEqual(res.returncode, 0, res.stderr)

    def test_runtime_feature_builds_esp32c3(self):
        if not self.cc or not self.python:
            self.skipTest("RISC-V ESP compiler or esptool Python not available")
        combos = (
            ("interrupts", "time"),
            ("flash", "settings"),
            ("events", "scheduler"),
            ("watchdog",),
        )
        for combo in combos:
            with self.subTest(features=combo):
                with tempfile.TemporaryDirectory() as folder:
                    project = Path(folder)
                    (project / "main.c").write_text('#include "esp32fun.h"\nint main(void) { return 0; }\n', encoding="utf-8")
                    cmd = [
                        self.python, str(ROOT / "tools/esp32fun.py"),
                        "build", "--chip", "esp32c3", "--project", str(project),
                    ]
                    for feat in combo:
                        cmd.extend(["--feature", feat])
                    res = subprocess.run(cmd, capture_output=True, text=True)
                    self.assertEqual(res.returncode, 0, res.stdout + res.stderr)


if __name__ == "__main__":
    unittest.main()
