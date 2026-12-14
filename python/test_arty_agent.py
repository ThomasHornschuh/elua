"""Local Bonfire Arty RAM-load and non-destructive agent milestone check.

Run explicitly: python3 python/test_arty_agent.py --host <broker LAN IPv4>
Requires the canonical hardware workflow and pyserial. No SD files are used.
"""
import argparse
import asyncio
import os
from pathlib import Path
import secrets
import subprocess
import tempfile
import time

import serial
from elua_host.broker import Broker
from elua_host.client import Client, BrokerError

ROOT = Path(__file__).resolve().parents[1]


def until(uart, needle, timeout=12):
    seen = bytearray()
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        seen.extend(uart.read(uart.in_waiting or 1))
        if needle in seen:
            return
        if len(seen) > 32768:
            del seen[:-1024]
    # Never include the UART transcript: shell echo may include the secrets.
    raise TimeoutError(f'no serial marker {needle!r}')


def command(uart, line):
    uart.write(line.encode()+b'\r')
    uart.flush()


async def test(host, port):
    key = secrets.token_hex(16)
    broker = Broker(key)
    async with await asyncio.start_server(broker.tunnel, host, 0, limit=4096) as device, \
               await asyncio.start_server(broker.api, '127.0.0.1', 0, limit=4096) as api:
        device_port = device.sockets[0].getsockname()[1]
        client = Client(api.sockets[0].getsockname()[1])
        with serial.Serial(port, 500000, timeout=.1, write_timeout=2, exclusive=True) as uart:
            uart.reset_input_buffer()
            with tempfile.NamedTemporaryFile(prefix='elua-arty-build-', suffix='.log', delete=False) as log:
                print(f'Build/reset/RAM-load log: {log.name}', flush=True)
                subprocess.run([ROOT/'build_reset_load_bonfire_arty_work.sh'], cwd=ROOT,
                               env={**os.environ, 'ELUA_AGENT':'true'}, stdout=log,
                               stderr=subprocess.STDOUT, timeout=180, check=True)
            await asyncio.to_thread(until, uart, b'eLua#', 20)
            print('ARTY_TEST_BEGIN: serial eLua prompt after RAM load', flush=True)

            async def shell(line, marker=b'eLua#'):
                command(uart, line)
                await asyncio.to_thread(until, uart, marker)

            async def online():
                async with asyncio.timeout(45):
                    while True:
                        try:
                            result = await asyncio.to_thread(client.status)
                        except BrokerError as exc:
                            if 'agent_offline' not in str(exc):
                                raise
                        else:
                            assert result == {'online': True}, result
                            return
                        await asyncio.sleep(.2)

            try:
                await shell('agent key '+key)
                await shell(f'agent configure {host} {device_port}')
                await shell('agent connect', b'Provision a fresh seed')
                await shell('agent seed '+secrets.token_hex(32))
                await shell('agent connect')
                await online()
                await shell('agent status', b'agent: online')
                await shell('ver', b'www.eluaproject.net')
                assert await asyncio.to_thread(client.status) == {'online': True}
                print('ARTY_STATUS_PASS: authenticated HTTP status and concurrent serial ver', flush=True)
                old = broker.agent
                old.writer.close()
                async with asyncio.timeout(5):
                    while broker.agent is old:
                        await asyncio.sleep(.05)
                await online()
                print('ARTY_RECONNECT_PASS', flush=True)
            finally:
                await shell('agent disconnect')
            async with asyncio.timeout(6):
                while broker.agent:
                    await asyncio.sleep(.1)
            await asyncio.sleep(2.2)
            await shell('agent status', b'agent: off')
            assert broker.agent is None
            print('ARTY_TEST_PASS: disconnected, serial shell responsive; no SD writes')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--host', required=True, help='LAN IPv4 address of the broker host')
    parser.add_argument('--serial', default='/dev/ttyUSB1')
    args = parser.parse_args()
    asyncio.run(test(args.host, args.serial))
