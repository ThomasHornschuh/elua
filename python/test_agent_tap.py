"""Exercise the device side of the handshake and close lifecycle over TAP.

Run in the same private TAP namespace as test_sim_tap.py. The peer never
accesses device files and does not use or require an existing SD image.
"""
import asyncio
import json
from pathlib import Path
import secrets
import sys
import tempfile

from elua_host import wire


async def test(sim):
    peers = asyncio.Queue()
    key = secrets.token_hex(16)
    nonces = set()

    async def handshake():
        reader, writer = await asyncio.wait_for(peers.get(), 12)
        req, fields = await wire.headers(reader)
        response = wire.upgrade(req, fields, key)
        nonce = fields['sec-websocket-key']
        assert nonce not in nonces, 'reused handshake nonce'
        nonces.add(nonce)
        return reader, writer, response

    async def frame(reader):
        return await asyncio.wait_for(wire.receive(reader), 5)

    with tempfile.TemporaryDirectory() as tmp:
        async with await asyncio.start_server(lambda r, w: peers.put_nowait((r, w)),
                                              '192.168.254.1', 0, limit=4096) as server:
            port = server.sockets[0].getsockname()[1]
            proc = await asyncio.create_subprocess_exec(sim, cwd=tmp, stdin=asyncio.subprocess.PIPE,
                                                        stdout=asyncio.subprocess.PIPE,
                                                        stderr=asyncio.subprocess.STDOUT)
            try:
                proc.stdin.write(f'agent key {key}\nagent configure 192.168.254.1 {port}\nagent connect\n'.encode())
                # Wrong digest and unrequested extension both require a fresh connection.
                for mutate in (lambda msg: msg.replace(b'Accept: ', b'Accept: incorrect'),
                               lambda msg: msg[:-2]+b'Sec-WebSocket-Extensions: custom\r\n\r\n'):
                    r, w, response = await handshake()
                    try:
                        w.write(mutate(response))
                        assert await asyncio.wait_for(r.read(1), 5) == b''
                    finally:
                        w.close()
                        await w.wait_closed()

                r, w, response = await handshake()
                try:
                    # Server headers and Ping in one TCP write: no frame bytes may be lost.
                    w.write(response.replace(b'Connection: Upgrade', b'Connection: keep-alive, UpGrAdE')
                            + b'\x89\x05hello')
                    assert await frame(r) == (10, b'hello')
                    proc.stdin.write(b'ver\n')
                    # Do not log the console buffer: it includes the initial echoed token.
                    await asyncio.wait_for(proc.stdout.readuntil(b'www.eluaproject.net'), 5)
                    await wire.send(w, 1, wire.text({'v': 1, 'id': 42, 'op': 'agent.status'}))
                    op, data = await frame(r)
                    assert op == 1 and json.loads(data) == {'v': 1, 'id': 42, 'type': 'result',
                                                            'result': {'online': True}}
                    await wire.send(w, 8, b'\x03\xe8done')
                    assert await frame(r) == (8, b'\x03\xe8done')
                finally:
                    w.close()
                    await w.wait_closed()

                r, w, response = await handshake()  # No shell command: automatic reconnect.
                try:
                    w.write(response + b'\x89\x00')
                    assert await frame(r) == (10, b'')
                    proc.stdin.write(b'agent disconnect\n')
                    assert await frame(r) == (8, b'\x03\xe8')
                    await wire.send(w, 8, b'\x03\xe8')
                    assert await asyncio.wait_for(r.read(1), 5) == b''
                finally:
                    w.close()
                    await w.wait_closed()
                try:
                    await asyncio.wait_for(peers.get(), 3)
                except TimeoutError:
                    pass
                else:
                    raise AssertionError('agent reconnected after manual disconnect')
                print('PASS: simulator rejects invalid upgrades, handles Ping and both Close paths, '
                      'serves status alongside shell ver, retries only when enabled')
            finally:
                if proc.returncode is None:
                    proc.kill()
                await proc.wait()


if __name__ == '__main__':
    asyncio.run(test(str(Path(sys.argv[1]).resolve())))
