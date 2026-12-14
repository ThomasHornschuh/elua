"""Foreground launcher for an agent-enabled board at its eLua shell."""
import asyncio
import ipaddress
import re
import secrets
import shutil
import socket
import subprocess
from contextlib import AsyncExitStack, suppress

from .broker import Broker
from .client import Client, BrokerError


def local_address(board):
    # UDP connect selects a source address without transmitting a packet.
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as route:
        route.connect((str(ipaddress.IPv4Address(board)), 9))
        return route.getsockname()[0]


async def command(uart, line):
    uart.write(line.encode('ascii') + b'\r')
    buf = bytearray()
    # linenoise redraws the prompt while typing. Wait for a *new line*
    # containing just the prompt. Never log the console echo (key/seed).
    try:
        async with asyncio.timeout(4):
            while True:
                buf.extend(uart.read(4096))
                if re.search(rb'\n\r?eLua# *$', buf):
                    return bytes(buf)
                if len(buf) > 16384:
                    del buf[:-4096]
                await asyncio.sleep(.02)
    except TimeoutError:
        raise BrokerError('No eLua shell prompt. Start agent-enabled firmware and leave the board at eLua#.') from None


async def start(port, serial_device, board, bind):
    try:
        import serial
    except ImportError:
        raise BrokerError('Arty startup needs pyserial (Python module serial).') from None
    host = local_address(board) if bind is None else str(ipaddress.IPv4Address(bind))
    if ipaddress.IPv4Address(host).is_unspecified:
        raise BrokerError('Use the LAN address of the host, not 0.0.0.0.')
    if shutil.which('fuser') and subprocess.run(['fuser', serial_device], stdout=subprocess.DEVNULL,
                                                stderr=subprocess.DEVNULL).returncode == 0:
        raise BrokerError(f'{serial_device} is in use. Close miniterm or the other serial terminal first.')
    key = secrets.token_hex(24)
    broker = Broker(key)
    client = Client(port)
    async with AsyncExitStack() as stack:
        try:
            await stack.enter_async_context(await asyncio.start_server(broker.api, '127.0.0.1', port, limit=4096))
        except OSError as exc:
            raise BrokerError(f'Cannot start local API on port {port}; stop the old broker or choose --port. {exc}') from None
        server = await stack.enter_async_context(await asyncio.start_server(broker.tunnel, host, 0, limit=4096))
        device_port = server.sockets[0].getsockname()[1]
        uart = stack.enter_context(serial.Serial(serial_device, 500000, timeout=0, write_timeout=2, exclusive=True))
        uart.reset_input_buffer()
        await command(uart, '')
        state = await command(uart, 'agent status')
        if b'agent: online' in state:
            raise BrokerError('Board already connected. Stop its current session first.')
        if not re.search(rb'agent: (off|waiting|connecting|handshake|closing)\b', state):
            raise BrokerError('No management agent in this firmware. Load it once with ELUA_AGENT=true ./build_reset_load_bonfire_arty_work.sh')
        # Recover an orphaned retry after a previous broker exited. Do not
        # provision secrets until the board has positively identified itself.
        try:
            if b'agent: off' not in state:
                await command(uart, 'agent disconnect')
                async with asyncio.timeout(6):
                    while b'agent: off' not in await command(uart, 'agent status'):
                        await asyncio.sleep(.1)
            await command(uart, 'agent key ' + key)
            await command(uart, f'agent configure {host} {device_port}')
            if b'Provision a fresh seed' in await command(uart, 'agent connect'):
                await command(uart, 'agent seed ' + secrets.token_hex(32))
                await command(uart, 'agent connect')
            async with asyncio.timeout(35):
                while broker.agent is None:
                    await asyncio.sleep(.1)
                if await asyncio.to_thread(client.status) != {'online': True}:
                    raise BrokerError('Board did not confirm status.')
            prefix = './elua-agent' + (f' --port {port}' if port != 8766 else '')
            print(f'Connected. In another terminal: {prefix} list /mmc\nCtrl-C stops the session.', flush=True)
            await asyncio.Future()
        except TimeoutError:
            raise BrokerError(f'Board did not connect to {host}:{device_port}. Check Ethernet/DHCP and the host firewall.') from None
        finally:
            with suppress(BrokerError, OSError):
                await command(uart, 'agent disconnect')
            if broker.agent is not None:
                broker.agent.writer.close()
