"""Exercise the real broker listener over disposable loopback sockets."""
import asyncio
import unittest
from elua_host.broker import Broker


class BrokerTest(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.broker = Broker('test-key')
        self.server = await asyncio.start_server(self.broker.tunnel, '127.0.0.1', 0, limit=4096)
        self.port = self.server.sockets[0].getsockname()[1]
        self.peers = []

    async def asyncTearDown(self):
        for w in self.peers:
            w.close()
            await w.wait_closed()
        self.server.close()
        await self.server.wait_closed()

    async def connect(self, key):
        r, w = await asyncio.open_connection('127.0.0.1', self.port)
        self.peers.append(w)
        w.write(('GET /v1/agent/connect HTTP/1.1\r\nHost: localhost\r\nUpgrade: websocket\r\n'
                 'Connection: Upgrade\r\nSec-WebSocket-Version: 13\r\n'
                 'Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n'
                 f'X-ELua-Agent-Protocol: 1\r\nAuthorization: Bearer {key}\r\n\r\n').encode())
        return r, w, await asyncio.wait_for(r.readuntil(b'\r\n\r\n'), 2)

    async def test_upgrade_auth_exclusion_and_control(self):
        _, _, denied = await self.connect('wrong')
        self.assertIn(b'401 Unauthorized', denied)
        r, w, reply = await self.connect('test-key')
        self.assertIn(b'Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=', reply)
        _, _, busy = await self.connect('test-key')
        self.assertIn(b'409 Conflict', busy)
        w.write(b'\x89\x81abcd'+bytes([ord('x')^ord('a')]))
        self.assertEqual(await asyncio.wait_for(r.readexactly(3), 2), b'\x8a\x01x')
        w.write(b'\x88\x80abcd')
        self.assertEqual(await asyncio.wait_for(r.read(), 2), b'\x88\x00')

    async def test_reject_invalid_frames(self):
        for invalid in (b'\x81\x00', b'\x01\x80', b'\x82\xfe\x08\x01'):
            r, w, reply = await self.connect('test-key')
            self.assertIn(b'101 Switching Protocols', reply)
            w.write(invalid)
            self.assertEqual(await asyncio.wait_for(r.read(), 2), b'\x88\x02\x03\xea')


if __name__ == '__main__':
    unittest.main()
