"""Run in a disposable PID and TAP network namespace; see README."""
import json
import os
from pathlib import Path
import pty
import subprocess
import sys
import tempfile
import time
import tty

ROOT = Path(__file__).resolve().parents[1]
CLI = ROOT / 'elua-agent'


def main(sim):
    with tempfile.TemporaryDirectory() as tmp:
        master, slave = pty.openpty()
        name = os.ttyname(slave)
        tty.setraw(slave)
        os.close(slave)
        image = Path(tmp) / 'sdcard.img'
        with image.open('wb') as f:
            f.truncate(16 * 1024 * 1024)
        subprocess.run(['mformat', '-i', image, '::'], check=True)
        subprocess.run(['mmd', '-i', image, '::/SUB'], check=True)
        device = subprocess.Popen([sim], cwd=tmp, stdin=master, stdout=master, stderr=subprocess.DEVNULL)
        os.close(master)
        try:
            command = [str(CLI), 'list', '/rom', '--serial', name, '--bind', '192.168.254.1']
            for i in range(2):
                result = subprocess.run(command + ['--verbose'] + (['--json'] if i else []), capture_output=True, text=True, timeout=60, check=True)
                if i:
                    assert isinstance(json.loads(result.stdout)['entries'], list)
                else:
                    assert result.stdout and '"entries"' not in result.stdout
                if i == 0:
                    assert 'Broker listening:' in result.stderr
                    assert 'Serial: querying agent status' in result.stderr
                    assert 'Board connected' in result.stderr
                    assert 'agent key ' not in result.stderr and 'agent seed ' not in result.stderr
                else:
                    assert 'starting broker' not in result.stderr
            source = Path(tmp) / 'input.bin'
            dest = Path(tmp) / 'output.bin'
            data = bytes(range(256)) * 9
            source.write_bytes(data)
            subprocess.run([str(CLI), 'put', str(source), '/mmc/TEST.BIN'], capture_output=True, timeout=30, check=True)
            subprocess.run([str(CLI), 'get', '/mmc/TEST.BIN', str(dest)], capture_output=True, timeout=30, check=True)
            assert dest.read_bytes() == data
            commands = f'pwd\ncd SUB\npwd\nput {source} SECOND.BIN\nlist\nget SECOND.BIN {dest}\ncd ..\npwd\nexit\n'
            result = subprocess.run([str(CLI), 'shell'], input=commands, capture_output=True, text=True, timeout=60, check=True)
            assert 'SECOND.BIN' in result.stdout and '/mmc/SUB' in result.stdout, result.stdout
            assert 'Error:' not in result.stdout, result.stdout
            assert dest.read_bytes() == data
            # Simulate a board-side disconnect while the managed broker still
            # owns the virtual serial device. The next CLI command must recover
            # its own broker rather than report an unrelated port conflict.
            fd = os.open(name, os.O_WRONLY | os.O_NOCTTY)
            try:
                os.write(fd, b'agent disconnect\r')
            finally:
                os.close(fd)
            deadline = time.monotonic() + 10
            while time.monotonic() < deadline:
                status = subprocess.run([str(CLI), 'status'], capture_output=True, text=True, timeout=5)
                if 'agent_offline' in status.stderr:
                    break
                time.sleep(.1)
            else:
                raise AssertionError('managed broker did not become offline')
            recovered = subprocess.run(command, capture_output=True, text=True, timeout=60, check=True)
            assert 'reconnecting board via the existing managed session' in recovered.stderr
            assert '"entries"' not in recovered.stdout and recovered.stdout
            subprocess.run([str(CLI), 'stop'], capture_output=True, timeout=15, check=True)
            print('PASS: autostart, file shell, managed offline broker recovery, stop')
        finally:
            device.terminate()
            device.wait(timeout=5)


if __name__ == '__main__':
    main(str(Path(sys.argv[1]).resolve()))
