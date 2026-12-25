#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""ESP32fun update tool: package, inspect, verify, and upload signed images.

Subcommands:
  package  Sign a built boot-app project into an .ab1 update image (no hardware).
  inspect  Parse and authenticate a signed .ab1 image (never touches hardware).
  verify   Verify an .ab1 image against a public key, chip and policy (no hardware).
  upload   Verify first, then transfer over serial, tcp, or framed pipe/datagram.
"""
import argparse
import hashlib
import json
from pathlib import Path
import socket
import struct
import sys
import time
import zlib

TOOLS_DIR = Path(__file__).resolve().parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

from boot_image import create_file, describe, prepare_project
from targets import TARGETS

OTA_MAGIC = b'OTA1'
OTA_VERSION = 1
OTA_OP_STATUS = 1
OTA_OP_BEGIN = 2
OTA_OP_CHUNK = 3
OTA_OP_FINISH = 4
OTA_OP_ABORT = 5
OTA_OP_ACK = 0x80
OTA_OP_NACK = 0x81

OTA_FLAG_FACTORY = 1 << 0
OTA_FLAG_FORCE_RESTART = 1 << 1

OTA_MAX_PAYLOAD = 256
OTA_ESPNOW_MAX_PAYLOAD = 200
OTA_REPLY_BYTES = 48


class OtaProtocolError(ValueError):
    def __init__(self, message, reply=None):
        self.reply = reply
        super().__init__(message)


def encode_request(op, session_id, seq, offset=0, payload=b'', slot=0, flags=0):
    if len(payload) > OTA_MAX_PAYLOAD:
        raise ValueError('Payload exceeds OTA_MAX_PAYLOAD (256 bytes)')
    header = struct.pack('<4sBBBBIIIHH', OTA_MAGIC, OTA_VERSION, op, flags, slot,
                         session_id, seq, offset, len(payload), 0)
    payload_crc = zlib.crc32(payload) & 0xffffffff if payload else 0
    body = header + payload + struct.pack('<I', payload_crc)
    packet_crc = zlib.crc32(body) & 0xffffffff
    return body + struct.pack('<I', packet_crc)


def decode_reply(data):
    if len(data) != OTA_REPLY_BYTES:
        raise OtaProtocolError(f'Invalid reply length {len(data)} (expected {OTA_REPLY_BYTES})')
    magic, version, op, req_op, phase = struct.unpack_from('<4sBBBB', data, 0)
    if magic != OTA_MAGIC or version != OTA_VERSION:
        raise OtaProtocolError('Bad OTA reply magic/version')
    if op not in (OTA_OP_ACK, OTA_OP_NACK):
        raise OtaProtocolError(f'Unknown reply op {op:#x}')
    expected_crc = struct.unpack_from('<I', data, 44)[0]
    actual_crc = zlib.crc32(data[:44]) & 0xffffffff
    if expected_crc != actual_crc:
        raise OtaProtocolError('Reply CRC mismatch')
    (session_id, seq, rc, received, total, confirmed, candidate,
     sequence_lo, retries_remaining) = struct.unpack_from('<IIiIIIIII', data, 8)
    return dict(
        ack=(op == OTA_OP_ACK),
        op=op,
        req_op=req_op,
        phase=phase,
        session_id=session_id,
        seq=seq,
        rc=rc,
        received=received,
        total=total,
        confirmed=confirmed,
        candidate=candidate,
        sequence_lo=sequence_lo,
        retries_remaining=retries_remaining,
    )


def frame_stream(packet):
    return struct.pack('<H', len(packet)) + packet


def read_stream_reply(read_exact):
    raw_len = read_exact(2)
    if len(raw_len) != 2:
        raise OSError('EOF reading stream reply length')
    length = struct.unpack('<H', raw_len)[0]
    if length != OTA_REPLY_BYTES:
        raise OtaProtocolError(f'Unexpected framed reply length {length}')
    body = read_exact(length)
    if len(body) != length:
        raise OSError('EOF reading stream reply body')
    return decode_reply(body)


def split_ble_fragments(packet, att_payload_max):
    if att_payload_max < 6 or att_payload_max > 244:
        raise ValueError('att_payload_max must be in 6..244')
    max_part = att_payload_max - 2
    parts = (len(packet) + max_part - 1) // max_part
    out = []
    for idx in range(parts):
        chunk = packet[idx * max_part:(idx + 1) * max_part]
        out.append(bytes((idx, parts)) + chunk)
    return out


class OtaPacketClient:
    """Transport-neutral framed OTA uploader supporting resume, retries, and chunk sizing.

    exchange_fn(packet_bytes) -> reply_bytes (or None on simulated/real timeout).
    """

    def __init__(self, exchange_fn, max_retries=8):
        self.exchange_fn = exchange_fn
        self.max_retries = max_retries
        self.seq = 0

    def _send(self, packet, retries=None):
        limit = self.max_retries if retries is None else retries
        last_error = None
        for attempt in range(limit + 1):
            raw = self.exchange_fn(packet)
            if raw is None:
                last_error = TimeoutError('No reply from OTA target')
                continue
            try:
                return decode_reply(raw), attempt
            except OtaProtocolError as exc:
                last_error = exc
        raise last_error or TimeoutError('OTA exchange failed')

    def status(self, session_id=0):
        self.seq += 1
        pkt = encode_request(OTA_OP_STATUS, session_id, self.seq)
        reply, _ = self._send(pkt)
        return reply

    def abort(self, session_id=0):
        self.seq += 1
        pkt = encode_request(OTA_OP_ABORT, session_id, self.seq)
        reply, _ = self._send(pkt)
        return reply

    def upload(self, blob, slot, session_id=1, factory=False, force_restart=False,
               chunk_size=128, chunk_pattern=None):
        if slot not in (0, 1):
            raise ValueError('slot must be 0 or 1')
        if not 1 <= chunk_size <= OTA_MAX_PAYLOAD:
            raise ValueError('chunk_size must be 1..256')
        if chunk_pattern is not None:
            if not 1 <= len(chunk_pattern) <= 16 or any(
                not isinstance(n, int) or isinstance(n, bool) or not 1 <= n <= OTA_MAX_PAYLOAD
                for n in chunk_pattern
            ):
                raise ValueError('chunk_pattern must have 1..16 integer entries in 1..256')
        if len(blob) <= 512 or (len(blob) & 3):
            raise ValueError('Invalid signed image size')
        started = time.perf_counter_ns()
        flags = (OTA_FLAG_FACTORY if factory else 0) | (OTA_FLAG_FORCE_RESTART if force_restart else 0)
        self.seq += 1
        begin_pkt = encode_request(OTA_OP_BEGIN, session_id, self.seq,
                                   offset=len(blob), slot=slot, flags=flags)
        reply, begin_retries = self._send(begin_pkt)
        if not reply['ack']:
            raise OtaProtocolError(f"BEGIN rejected (rc={reply['rc']})", reply)
        if reply['received'] > len(blob):
            raise OtaProtocolError(f"BEGIN returned invalid received offset {reply['received']}", reply)
        offset = reply['received']
        total_retries = begin_retries
        chunks_sent = 0
        idx = 0
        while offset < len(blob):
            size = chunk_pattern[idx % len(chunk_pattern)] if chunk_pattern else chunk_size
            idx += 1
            sent_ok = False
            for attempt in range(self.max_retries + 1):
                data = blob[offset:offset + size]
                self.seq += 1
                pkt = encode_request(OTA_OP_CHUNK, session_id, self.seq,
                                     offset=offset, payload=data, slot=slot)
                try:
                    reply, transport_retries = self._send(pkt, retries=0)
                except (TimeoutError, OtaProtocolError):
                    total_retries += 1
                    if attempt == self.max_retries:
                        raise
                    continue
                total_retries += transport_retries
                if reply['ack']:
                    if reply['received'] <= offset or reply['received'] > len(blob):
                        raise OtaProtocolError(
                            f"CHUNK ACK did not make valid forward progress ({offset} -> {reply['received']})",
                            reply,
                        )
                    offset = reply['received']
                    chunks_sent += 1
                    sent_ok = True
                    break
                total_retries += 1
                # Rewind to target's exact verified offset on out-of-order / CRC NACK.
                if reply['received'] < len(blob):
                    offset = reply['received']
                if attempt == self.max_retries:
                    raise OtaProtocolError(f"CHUNK rejected at {offset} (rc={reply['rc']})", reply)
            if not sent_ok:
                raise OtaProtocolError(f'Failed to deliver chunk at offset {offset}')

        self.seq += 1
        finish_pkt = encode_request(OTA_OP_FINISH, session_id, self.seq, slot=slot)
        final, fin_retries = self._send(finish_pkt)
        total_retries += fin_retries
        if not final['ack']:
            raise OtaProtocolError(f"FINISH rejected (rc={final['rc']})", final)
        elapsed = (time.perf_counter_ns() - started) / 1e9
        return dict(
            bytes=len(blob),
            chunks=chunks_sent,
            retries=total_retries,
            elapsed_seconds=elapsed,
            delivered_bytes_per_second=len(blob) / elapsed if elapsed > 0 else None,
            image_sha256=hashlib.sha256(blob).hexdigest(),
            status=final,
        )


def _tcp_exchange(sock):
    def read_exact(n):
        buf = bytearray()
        while len(buf) < n:
            part = sock.recv(n - len(buf))
            if not part:
                break
            buf.extend(part)
        return bytes(buf)

    def exchange(packet):
        sock.sendall(frame_stream(packet))
        raw_len = read_exact(2)
        if len(raw_len) != 2:
            return None
        length = struct.unpack('<H', raw_len)[0]
        if length != OTA_REPLY_BYTES:
            raise OtaProtocolError(f'Unexpected framed reply length {length}')
        body = read_exact(length)
        return body if len(body) == length else None

    return exchange


def _serial_exchange(stream, timeout=15):
    """Length-prefixed OTA packets; tolerate startup text and short reads.

    The transport timeout belongs to one exchange, rather than one read. A
    pyserial timeout returning b'' therefore does not truncate a reply.
    """
    def exchange(packet):
        wire = frame_stream(packet)
        if stream.write(wire) != len(wire):
            raise OSError('Partial serial OTA write')
        stream.flush()
        deadline = time.monotonic() + timeout
        prefix = bytearray()
        marker = struct.pack('<H', OTA_REPLY_BYTES) + OTA_MAGIC
        while time.monotonic() < deadline:
            data = stream.read(1)
            if not data:
                continue
            prefix.extend(data)
            if prefix[-len(marker):] == marker:
                break
            if len(prefix) > 4096:
                raise OtaProtocolError('Unbounded serial startup/reply prefix')
        else:
            return None
        body = bytearray(OTA_MAGIC)
        while len(body) < OTA_REPLY_BYTES and time.monotonic() < deadline:
            body.extend(stream.read(OTA_REPLY_BYTES - len(body)))
        return bytes(body) if len(body) == OTA_REPLY_BYTES else None
    return exchange


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__)
    sub = p.add_subparsers(dest='command', required=True)

    pkg = sub.add_parser('package', help='Sign a built boot-app project into an .ab1 image')
    pkg.add_argument('--project', type=Path, required=True)
    pkg.add_argument('--seed-file', type=Path, required=True)
    pkg.add_argument('--output', type=Path, required=True)
    pkg.add_argument('--version', type=int, required=True)
    pkg.add_argument('--selector-project', type=Path)

    insp = sub.add_parser('inspect', help='Inspect and authenticate an .ab1 image without touching hardware')
    ver = sub.add_parser('verify', help='Verify an .ab1 image against key, target and watchdog policy')
    up = sub.add_parser('upload', help='Verify an .ab1 image and upload over serial or tcp')

    for q in (insp, ver, up):
        q.add_argument('--image', type=Path, required=True)
        q.add_argument('--public-key', type=Path, required=True)
    for q in (pkg, insp, ver, up):
        q.add_argument('--chip', choices=list(TARGETS), required=True)
        q.add_argument('--source-hz', type=int, required=True)
        q.add_argument('--timeout-us', type=int, default=2000000)
        q.add_argument('--slot-bytes', type=lambda v: int(v, 0), default=0x180000)

    up.add_argument('--transport', choices=('serial', 'tcp'), required=True)
    up.add_argument('--serial-protocol', choices=('framed','selector'), default='framed',
                    help='Framed OTA_NETWORK packets (default), or the legacy boot selector monitor')
    up.add_argument('--slot', type=int, choices=(0, 1), required=True)
    up.add_argument('--factory', action='store_true')
    up.add_argument('--chunk', type=int, default=128)
    up.add_argument('--session-id', type=int, default=1)
    up.add_argument('--force-restart', action='store_true')
    up.add_argument('--port', help='Serial port for --transport serial')
    up.add_argument('--host', help='Target IP/host for --transport tcp')
    up.add_argument('--tcp-port', type=int, default=4242)
    up.add_argument('--run', action='store_true', help='Actually open the transport (dry-run inspect otherwise)')
    up.add_argument('--boot', action='store_true', help='Send J after serial upload')

    a = p.parse_args(argv)
    if a.command == 'package':
        blob, public = prepare_project(
            a.project, a.chip, a.seed_file.read_bytes(), a.version,
            a.source_hz, a.timeout_us, a.slot_bytes, a.selector_project)
        create_file(a.output, blob)
        info = describe(blob, a.chip, public, a.source_hz, a.timeout_us, slot_bytes=a.slot_bytes)
        print(json.dumps(dict(command='package', image=info, hardware_accessed=False), indent=2))
        return 0

    blob = a.image.read_bytes()
    info = describe(blob, a.chip, a.public_key.read_bytes(), a.source_hz, a.timeout_us, slot_bytes=a.slot_bytes)
    if a.command in ('inspect', 'verify'):
        print(json.dumps(dict(command=a.command, verified=True, image=info, hardware_accessed=False), indent=2))
        return 0

    if not a.run:
        print(json.dumps(dict(command='upload', dry_run=True, image=info, hardware_accessed=False), indent=2))
        return 0

    if a.boot and (a.transport!='serial' or a.serial_protocol!='selector'):
        p.error('--boot requires --transport serial --serial-protocol selector')

    if a.transport == 'serial':
        if not a.port:
            p.error('--port required for --transport serial --run')
        import serial
        from boot_upload import SerialUpdater
        stream = serial.Serial(port=None, baudrate=115200, timeout=0.05, write_timeout=3)
        stream.dtr = stream.rts = False
        stream.port = a.port
        try:
            stream.open()
            if a.serial_protocol=='selector':
                client = SerialUpdater(stream)
                client.prepare()
                report = client.upload(blob, a.slot, a.factory, a.chunk)
                if a.boot:
                    client.send('J')
                    report['boot_requested'] = True
            else:
                client=OtaPacketClient(_serial_exchange(stream))
                report=client.upload(blob,a.slot,session_id=a.session_id,
                    factory=a.factory,force_restart=a.force_restart,chunk_size=a.chunk)
            print(json.dumps(report, indent=2))
        finally:
            stream.close()
        return 0

    if not a.host:
        p.error('--host required for --transport tcp --run')
    with socket.create_connection((a.host, a.tcp_port), timeout=15) as sock:
        sock.settimeout(15)
        client = OtaPacketClient(_tcp_exchange(sock))
        report = client.upload(blob, a.slot, session_id=a.session_id,
                               factory=a.factory, force_restart=a.force_restart,
                               chunk_size=a.chunk)
        print(json.dumps(report, indent=2))
    return 0


if __name__ == '__main__':
    try:
        sys.exit(main())
    except (ValueError, OSError) as error:
        print('update: ' + str(error), file=sys.stderr)
        sys.exit(1)
