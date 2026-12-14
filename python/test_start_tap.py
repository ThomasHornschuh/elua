"""Run the one-command launcher against a PicoTCP simulator and a virtual UART.

Use the isolated TAP namespace from README.md. Does not access the Arty.
"""
import os
from pathlib import Path
import pty
import selectors
import signal
import subprocess as sp
import sys
import tempfile
import tty

ROOT = Path(__file__).resolve().parents[1]
CLI = ROOT/'elua-agent'


def main(sim):
    with tempfile.TemporaryDirectory() as tmp:
        master, slave = pty.openpty()
        path = os.ttyname(slave)
        tty.setraw(slave)
        os.close(slave)
        with sp.Popen([sim], cwd=tmp, stdin=master, stdout=master, stderr=sp.DEVNULL) as device:
            os.close(master)
            try:
                for _ in range(2):  # restart on the same boot, no manual shell commands
                    with sp.Popen([CLI, 'start', '--serial', path, '--bind', '192.168.254.1'],
                                  stdout=sp.PIPE, stderr=sp.STDOUT) as session:
                        try:
                            with selectors.DefaultSelector() as sel:
                                sel.register(session.stdout, selectors.EVENT_READ)
                                if not sel.select(45):
                                    raise AssertionError('launcher timed out')
                                line = session.stdout.readline()
                                assert line.startswith(b'Connected.'), line
                            status = sp.check_output([CLI, 'status'], timeout=5)
                            assert b'"online": true' in status
                            listing = sp.check_output([CLI, 'list', '/rom'], timeout=5)
                            assert listing and b'"entries":' not in listing
                            session.send_signal(signal.SIGINT)
                            assert session.wait(timeout=8) == 0
                        finally:
                            if session.poll() is None:
                                session.kill()
                print('PASS: start, status, list, Ctrl-C and start again (no manual provisioning)')
            finally:
                device.terminate()


if __name__ == '__main__':
    main(str(Path(sys.argv[1]).resolve()))
