"""Run in a disposable PID and TAP network namespace; see README."""
import json
import os
from pathlib import Path
import pty
import subprocess
import sys
import tempfile
import tty

ROOT = Path(__file__).resolve().parents[1]
CLI = ROOT / 'elua-agent'


def main(sim):
    with tempfile.TemporaryDirectory() as tmp:
        master, slave = pty.openpty()
        name = os.ttyname(slave)
        tty.setraw(slave)
        os.close(slave)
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
            subprocess.run([str(CLI), 'stop'], capture_output=True, timeout=10, check=True)
            print('PASS: list automatically starts broker, second list reuses it, stop succeeds')
        finally:
            device.terminate()
            device.wait(timeout=5)


if __name__ == '__main__':
    main(str(Path(sys.argv[1]).resolve()))
