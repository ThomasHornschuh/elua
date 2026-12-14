"""One outbound agent and one loopback-only HTTP API. No request queue."""
import argparse
import asyncio
import contextlib
import json
import os
import re
import struct
from http import HTTPStatus
from urllib.parse import parse_qs, urlsplit
from . import wire


class Failure(Exception):
    def __init__(self, status, code):
        self.status, self.code = status, code


async def response(w, status, body, content_type='application/json'):
    w.write(f'HTTP/1.1 {status} {HTTPStatus(status).phrase}\r\nConnection: close\r\nContent-Type: {content_type}\r\nContent-Length: {len(body)}\r\n\r\n'.encode() + body)
    await w.drain()


async def directory_response(w, agent, page):
    """Forward pages as one chunked JSON object, retaining only one page."""
    offset = 0
    w.write(b'HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n'
            b'Transfer-Encoding: chunked\r\nConnection: close\r\n\r\n')
    while True:
        entries = page.get('entries')
        if not isinstance(entries, list):
            raise wire.ProtocolError('missing directory entries')
        chunk = b'{"entries":[' if offset == 0 else b',' if entries else b''
        chunk += b','.join(wire.text(entry) for entry in entries)
        offset += len(entries)
        more = 'next' in page
        if more and (not entries or type(page['next']) is not int or page['next'] != offset):
            raise wire.ProtocolError('bad directory cursor')
        if not more:
            chunk += b']}'
        w.write(f'{len(chunk):x}\r\n'.encode() + chunk + b'\r\n')
        await asyncio.wait_for(w.drain(), 10)
        if not more:
            w.write(b'0\r\n\r\n')
            await w.drain()
            return
        page = agent.result(await agent.control('fs.list.next', offset=offset))


class Agent:
    def __init__(self, writer):
        self.writer = writer
        self.pending = None
        self.busy = False
        self.serial = 0

    async def exchange(self, opcode, data):
        self.pending = asyncio.get_running_loop().create_future()
        try:
            await wire.send(self.writer, opcode, data)
            return await asyncio.wait_for(self.pending, 10)
        finally:
            self.pending = None

    async def control(self, op, **args):
        return await self.exchange(1, wire.text({'v': 1, 'id': self.serial, 'op': op, 'args': args}))

    def result(self, frame):
        opcode, payload = frame
        if opcode != 1:
            raise wire.ProtocolError('expected text')
        msg = json.loads(payload)
        if (not isinstance(msg, dict) or type(msg.get('id')) is not int or
            msg['id'] != self.serial or type(msg.get('v')) is not int or msg['v'] != 1):
            raise wire.ProtocolError('unexpected response')
        if msg.get('type') == 'error':
            code = msg.get('code')
            if not isinstance(code, str) or not re.fullmatch('[a-z_]{1,32}', code):
                raise wire.ProtocolError('invalid error code')
            raise Failure({'not_found': 404, 'read_only': 403, 'busy': 409, 'too_large': 413}.get(code, 422), code)
        if msg.get('type') != 'result' or not isinstance(msg.get('result'), dict):
            raise wire.ProtocolError('missing result')
        return msg['result']


class Broker:
    def __init__(self, secret):
        self.secret = secret
        self.agent = None

    async def tunnel(self, r, w):
        agent = None
        try:
            req, fields = await wire.headers(r)
            reply = wire.upgrade(req, fields, self.secret)
            if self.agent:
                return await response(w, 409, b'{}')
            agent = self.agent = Agent(w)
            w.write(reply)
            await w.drain()
            while True:
                op, data = await wire.receive(r)
                if op == 8:
                    await wire.send(w, 8, data)
                    break
                if op == 9:
                    await wire.send(w, 10, data)
                elif op != 10:
                    if not agent.pending or agent.pending.done():
                        raise wire.ProtocolError('unsolicited message')
                    agent.pending.set_result((op, data))
        except PermissionError:
            await response(w, 401, b'{}')
        except (ValueError, asyncio.LimitOverrunError):
            if agent:
                await wire.send(w, 8, struct.pack('!H', 1002))
            else:
                await response(w, 400, b'{}')
        except (EOFError, ConnectionError, TimeoutError):
            pass
        finally:
            if agent:
                self.agent = None
                if agent.pending and not agent.pending.done():
                    agent.pending.set_exception(ConnectionError('agent disconnected'))
            w.close()

    async def api(self, r, w):
        active = None
        started = False
        try:
            req, fields = await wire.headers(r)
            method, target, version = req.split(' ')
            port = w.get_extra_info('sockname')[1]
            if (version != 'HTTP/1.1' or fields.get('host') != f'127.0.0.1:{port}' or
                'origin' in fields or 'transfer-encoding' in fields):
                raise Failure(400, 'invalid_request')
            url = urlsplit(target)
            agent = self.agent
            if not agent:
                raise Failure(503, 'agent_offline')
            if agent.busy:
                raise Failure(409, 'busy')
            routes = {('GET', '/v1/status'): 'agent.status', ('GET', '/v1/fs/list'): 'fs.list',
                      ('GET', '/v1/fs/file'): 'fs.read.begin', ('PUT', '/v1/fs/file'): 'fs.write.begin'}
            op = routes.get((method, url.path))
            if not op:
                raise Failure(404, 'unknown_operation')
            args = {}
            if op != 'agent.status':
                paths = parse_qs(url.query).get('path', [])
                if len(paths) != 1 or not re.fullmatch(r'/[A-Za-z0-9._ /-]{1,120}', paths[0]) or '..' in paths[0].split('/'):
                    raise Failure(400, 'invalid_path')
                args['path'] = paths[0]
            if method == 'PUT':
                size = fields.get('content-length', '')
                if not size.isascii() or not size.isdigit() or len(size) > 10:
                    raise Failure(411, 'length_required')
                args['size'] = int(size)
                if args['size'] > wire.MAX_FILE:
                    raise Failure(413, 'too_large')
            active = agent
            agent.busy = True
            agent.serial = agent.serial % 2147483647 + 1
            if op == 'fs.list':
                args['size'] = 24  # maximum entries per device reply, subject to frame size
            result = agent.result(await agent.control(op, **args))
            if op == 'fs.list' and 'next' in result:
                started = True
                await directory_response(w, agent, result)
                return
            if op.startswith(('fs.write.', 'fs.read.')) and result.get('stream') != 'begin':
                raise wire.ProtocolError('missing stream.begin')
            if op == 'fs.write.begin':
                if type(result.get('size')) is not int or result['size'] != args['size']:
                    raise wire.ProtocolError('unexpected write size')
                offset = 0
                while offset < args['size']:
                    chunk = await asyncio.wait_for(r.readexactly(min(wire.CHUNK, args['size'] - offset)), 10)
                    packet = struct.pack('!IBI', agent.serial, 1, offset) + chunk
                    ack = agent.result(await agent.exchange(2, packet))
                    offset += len(chunk)
                    if ack.get('offset') != offset:
                        raise wire.ProtocolError('bad acknowledgment')
                result = agent.result(await agent.control('fs.write.end'))
                if result.get('stream') != 'end':
                    raise wire.ProtocolError('missing stream.end')
            elif op == 'fs.read.begin':
                size = result.get('size')
                if type(size) is not int or not 0 <= size <= wire.MAX_FILE:
                    raise wire.ProtocolError('invalid size')
                offset = 0
                # HTTP chunked EOF is emitted only after device stream.end.
                started = True
                w.write(b'HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n')
                while offset < size:
                    kind, packet = await agent.control('stream.ack', offset=offset)
                    if kind != 2 or not 9 < len(packet) <= 9 + min(wire.CHUNK, size-offset) or packet[:9] != struct.pack('!IBI', agent.serial, 1, offset):
                        raise wire.ProtocolError('invalid chunk')
                    chunk = packet[9:]
                    offset += len(chunk)
                    w.write(f'{len(chunk):x}\r\n'.encode() + chunk + b'\r\n')
                    await asyncio.wait_for(w.drain(), 10)
                end = agent.result(await agent.control('stream.ack', offset=offset))
                if end.get('stream') != 'end':
                    raise wire.ProtocolError('missing stream.end')
                w.write(b'0\r\n\r\n')
                await w.drain()
                return
            await response(w, 200, wire.text(result))
        except Failure as err:
            if not started:
                await response(w, err.status, wire.text({'code': err.code}))
        except (ValueError, EOFError, ConnectionError, TimeoutError, asyncio.LimitOverrunError):
            if active:
                active.writer.close()  # Abort file state, never resume an ambiguous stream.
            if not started:
                with contextlib.suppress(ConnectionError):
                    await response(w, 502 if active else 400, wire.text({'code': 'transfer_failed' if active else 'invalid_request'}))
        finally:
            if active:
                active.busy = False
            w.close()


async def serve(host, device_port, api_port, secret):
    broker = Broker(secret)
    async with await asyncio.start_server(broker.tunnel, host, device_port, limit=4096) as device, \
               await asyncio.start_server(broker.api, '127.0.0.1', api_port, limit=4096) as api:
        print(f'Agent {device.sockets[0].getsockname()}, API {api.sockets[0].getsockname()}', flush=True)
        await asyncio.gather(device.serve_forever(), api.serve_forever())


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--agent-bind', default='127.0.0.1')
    p.add_argument('--agent-port', type=int, default=8765)
    p.add_argument('--api-port', type=int, default=8766)
    args = p.parse_args()
    key = os.environ.get('ELUA_AGENT_KEY', '')
    if not re.fullmatch('[A-Za-z0-9._~-]{1,64}', key):
        p.error('set ELUA_AGENT_KEY to a nonempty ASCII token (max 64 characters)')
    asyncio.run(serve(args.agent_bind, args.agent_port, args.api_port, key))
