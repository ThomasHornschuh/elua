"""Bounded v1 agent WebSocket transport (server side)."""
import asyncio
import base64
import hashlib
import hmac
import json
import struct

MAX_FRAME = 2048
CHUNK = 512
MAX_FILE = 16 * 1024 * 1024
GUID = '258EAFA5-E914-47DA-95CA-C5AB0DC85B11'


class ProtocolError(ValueError):
    pass


async def headers(reader):
    raw = await asyncio.wait_for(reader.readuntil(b'\r\n\r\n'), 10)
    lines = raw[:-4].decode('ascii').split('\r\n')
    fields = {}
    for line in lines[1:]:
        key, sep, value = line.partition(':')
        key = key.lower()
        if not sep or not key or key.strip() != key or key in fields:
            raise ProtocolError('invalid or duplicate header')
        fields[key] = value.strip()
    return lines[0], fields


def upgrade(request, fields, secret):
    if not hmac.compare_digest(fields.get('authorization', ''), 'Bearer ' + secret):
        raise PermissionError('unauthorized')
    if (request != 'GET /v1/agent/connect HTTP/1.1' or
        fields.get('upgrade', '').lower() != 'websocket' or
        'upgrade' not in [v.strip().lower() for v in fields.get('connection', '').split(',')] or
        fields.get('sec-websocket-version') != '13' or fields.get('x-elua-agent-protocol') != '1'):
        raise ProtocolError('invalid upgrade')
    key = fields.get('sec-websocket-key', '')
    if len(base64.b64decode(key, validate=True)) != 16:
        raise ProtocolError('invalid key')
    accept = base64.b64encode(hashlib.sha1((key + GUID).encode()).digest()).decode()
    return ('HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\n'
            f'Connection: Upgrade\r\nSec-WebSocket-Accept: {accept}\r\n\r\n').encode()


async def receive(reader):
    first, second = await reader.readexactly(2)
    op = first & 15
    if first != 128 + op or op not in (1, 2, 8, 9, 10) or not second & 128:
        raise ProtocolError('invalid frame')
    n = second & 127
    if n == 127 or (op >= 8 and n > 125):
        raise ProtocolError('oversized frame')
    if n == 126:
        n, = struct.unpack('!H', await reader.readexactly(2))
        if n < 126 or n > MAX_FRAME:
            raise ProtocolError('invalid frame length')
    if op == 8 and n == 1:
        raise ProtocolError('invalid close')
    mask = await reader.readexactly(4)
    data = await reader.readexactly(n)
    return op, bytes(v ^ mask[i % 4] for i, v in enumerate(data))


async def send(writer, op, data):
    n = len(data)
    if n > MAX_FRAME or (op >= 8 and n > 125):
        raise ProtocolError('oversized frame')
    length = bytes([n]) if n < 126 else b'\x7e' + struct.pack('!H', n)
    writer.write(bytes([128 + op]) + length + data)
    await asyncio.wait_for(writer.drain(), 10)


def text(message):
    return json.dumps(message, separators=(',', ':'), allow_nan=False).encode()
