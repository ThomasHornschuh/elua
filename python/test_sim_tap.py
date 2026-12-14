"""End-to-end test. Run in an isolated network namespace (see README)."""
import contextlib
import json
import os
from pathlib import Path
import secrets
import socket
import subprocess as sp
import sys
import tempfile
import time

HOST = Path(__file__).resolve().parent
ENV = {**os.environ, 'PYTHONPATH': str(HOST)}


def cli(*args, check=True):
    # This fixture asserts the structured API; human-readable output is
    # covered separately by the launcher tests.
    if args and args[0] == 'list':
        args = (*args, '--json')
    p = sp.run([sys.executable, '-m', 'elua_host', *args], env=ENV,
               text=True, capture_output=True, timeout=30)
    if check and p.returncode:
        raise AssertionError(f'CLI {args[0]}: {p.stderr}')
    return p


@contextlib.contextmanager
def running(args, **kw):
    p = sp.Popen(args, **kw)
    try:
        yield p
    finally:
        p.terminate()
        try:
            p.wait(timeout=3)
        except sp.TimeoutExpired:
            p.kill()
            p.wait()


def main(sim):
    secret = secrets.token_hex(16)
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        image = root / 'sdcard.img'
        with image.open('wb') as f:
            f.truncate(16 * 1024 * 1024)
        sp.run(['mformat', '-i', image, '::'], check=True)
        # Exceed both the device frame (2048) and the old HTTP reader (4096).
        expected = {}
        for i in range(120):
            name = f'F{i:04}.BIN'
            (root/name).write_bytes(bytes(i))
            expected[name] = i
        sp.run(['mcopy', '-i', image, *(root/n for n in expected), '::/'], check=True)
        sp.run(['mmd', '-i', image, '::/EMPTY'], check=True)
        with running([sys.executable, '-m', 'elua_host.broker', '--agent-bind', '192.168.254.1'],
                     env={**ENV, 'ELUA_AGENT_KEY': secret}), (root / 'sim.log').open('wb') as log, \
             running([sim], cwd=tmp, stdin=sp.PIPE, stdout=log, stderr=log) as device:
            def shell(line):
                device.stdin.write((line+'\n').encode())
                device.stdin.flush()

            def wait_state(online):
                end = time.monotonic() + 16
                while time.monotonic() < end:
                    p = cli('status', check=False)
                    if (online and not p.returncode and json.loads(p.stdout)['online']) or (not online and 'agent_offline' in p.stderr):
                        return
                    time.sleep(.15)
                log.flush()
                raise AssertionError('agent state timeout: '+(root/'sim.log').read_text(errors='replace').replace(secret,'[redacted]')[-2400:])

            wait_state(False)
            shell('agent key '+secret)
            shell('agent configure 192.168.254.1 8765')
            shell('agent connect')
            wait_state(True)
            print('PASS: CLI -> loopback broker -> authenticated simulator over TAP', flush=True)
            entries = json.loads(cli('list', '/mmc').stdout)['entries']
            assert len(entries) == len(expected)+1
            assert {e['name'].upper(): e['size'] for e in entries if e['type']=='file'} == expected
            assert json.loads(cli('list', '/mmc/EMPTY').stdout)['entries'] == []
            print('PASS: complete 121-entry FAT directory and empty directory over TAP', flush=True)
            source, dest = root/'source', root/'dest'
            for blob in (b'', bytes(range(256))*9+b'\x00\xff'):
                source.write_bytes(blob)
                cli('put', str(source), '/mmc/TEST.BIN')
                entries = json.loads(cli('list', '/mmc').stdout)['entries']
                assert any(e['name'].upper() == 'TEST.BIN' and e['size'] == len(blob) for e in entries), entries
                cli('get', '/mmc/TEST.BIN', str(dest))
                assert dest.read_bytes() == blob
            assert 'not_found' in cli('get', '/mmc/MISSING.BIN', str(dest), check=False).stderr
            assert dest.read_bytes() == blob
            assert 'read_only' in cli('put', str(source), '/rom/test', check=False).stderr
            # An interrupted HTTP upload must abort the active file operation
            # and the tunnel. A distinct API request must not jump the queue.
            with socket.create_connection(('127.0.0.1', 8766), timeout=5) as partial:
                partial.sendall(b'PUT /v1/fs/file?path=/mmc/PART.BIN HTTP/1.1\r\n'
                                b'Host: 127.0.0.1:8766\r\nContent-Length: 1024\r\n\r\n' + b'x'*512)
                assert 'busy' in cli('status', check=False).stderr
                partial.shutdown(socket.SHUT_WR)
                assert b'502' in partial.recv(512)
            wait_state(True)  # No shell connect: the agent retries automatically.
            cli('get', '/mmc/TEST.BIN', str(dest))
            assert dest.read_bytes() == blob
            shell('agent disconnect')
            wait_state(False)
            shell('agent connect')
            wait_state(True)
            print('PASS: empty + multi-chunk binary put/list/get, missing file, read-only ROM, interrupted upload, busy, reconnect')


if __name__ == '__main__':
    main(str(Path(sys.argv[1]).resolve()))
