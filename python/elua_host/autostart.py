"""Start the single-device broker in the background on the first list."""
import fcntl
import os
import select
import signal
import subprocess
import sys
import tempfile
import time
from pathlib import Path

from .client import BrokerError, Client


def _online(port):
    try:
        return Client(port, timeout=2).status().get('online') is True
    except BrokerError:
        return False


def ensure_running(port, serial_device, board, bind, verbose=False):
    """Start one broker per user/port; do not put credentials in argv or env."""
    if _online(port):
        return
    print('elua: starting broker and initializing board...', file=sys.stderr, flush=True)
    runtime = Path(tempfile.gettempdir()) / f'elua-agent-{os.getuid()}'
    try:
        runtime.mkdir(mode=0o700, exist_ok=True)
        info = runtime.lstat()
        if not runtime.is_dir() or info.st_uid != os.getuid() or info.st_mode & 0o077:
            raise BrokerError(f'Unsafe runtime directory: {runtime}')
        fd = os.open(runtime / f'{port}.lock', os.O_CREAT | os.O_RDWR | os.O_NOFOLLOW, 0o600)
        with os.fdopen(fd, 'w') as lock:
            deadline = time.monotonic() + 60
            while True:
                try:
                    fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
                    break
                except BlockingIOError:
                    if time.monotonic() >= deadline:
                        raise BrokerError('Another broker start is still in progress; try again.')
                    time.sleep(.1)
            if _online(port):
                return
            command = [sys.executable, '-m', 'elua_host.autostart', str(port), serial_device, board, bind or '', '1' if verbose else '0']
            env = os.environ.copy()
            package_root = str(Path(__file__).resolve().parent.parent)
            env['PYTHONPATH'] = package_root + os.pathsep + env.get('PYTHONPATH', '')
            child = subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                     stderr=subprocess.DEVNULL, start_new_session=True, close_fds=True, env=env)
            try:
                deadline = time.monotonic() + 55
                buffer = b''
                while True:
                    remaining = deadline - time.monotonic()
                    if remaining <= 0 or not select.select([child.stdout], [], [], remaining)[0]:
                        raise BrokerError('Broker startup timed out; check serial console and network.')
                    data = os.read(child.stdout.fileno(), 4096)
                    if not data:
                        raise BrokerError('Broker startup failed unexpectedly.')
                    buffer += data
                    while b'\n' in buffer:
                        line, buffer = buffer.split(b'\n', 1)
                        message = line.decode('utf-8', 'replace')
                        if message == 'READY':
                            break
                        if message.startswith('INFO '):
                            print('elua: ' + message[5:], file=sys.stderr, flush=True)
                        elif message.startswith('ERROR '):
                            raise BrokerError(message[6:])
                    else:
                        continue
                    break
            except BaseException:
                child.terminate()
                try:
                    child.wait(timeout=6)
                except subprocess.TimeoutExpired:
                    child.kill()
                    child.wait()
                raise
            else:
                pidpath = runtime / f'{port}.pid'
                fd = os.open(pidpath, os.O_CREAT | os.O_WRONLY | os.O_TRUNC | os.O_NOFOLLOW, 0o600)
                with os.fdopen(fd, 'w') as f:
                    f.write(str(child.pid))
            finally:
                child.stdout.close()
    except OSError as exc:
        raise BrokerError(f'Cannot start broker: {exc}') from exc


def stop(port):
    runtime = Path(tempfile.gettempdir()) / f'elua-agent-{os.getuid()}'
    try:
        info = runtime.lstat()
        if not runtime.is_dir() or info.st_uid != os.getuid() or info.st_mode & 0o077:
            raise BrokerError('Unsafe runtime directory')
        fd = os.open(runtime / f'{port}.lock', os.O_RDWR | os.O_NOFOLLOW)
        with os.fdopen(fd, 'r') as lock:
            fcntl.flock(lock, fcntl.LOCK_EX)
            pidpath = runtime / f'{port}.pid'
            fd = os.open(pidpath, os.O_RDONLY | os.O_NOFOLLOW)
            with os.fdopen(fd) as f:
                pid = int(f.read(32))
            proc = Path('/proc') / str(pid)
            args = (proc / 'cmdline').read_bytes().split(b'\0')
            if (proc.stat().st_uid != os.getuid() or len(args) < 4 or
                args[1:4] != [b'-m', b'elua_host.autostart', str(port).encode()]):
                raise BrokerError('Refusing to stop an unrelated process.')
            os.kill(pid, signal.SIGINT)
            pidpath.unlink()
    except (OSError, ValueError) as exc:
        raise BrokerError('No matching auto-started broker is running.') from exc


def _run_child():
    import asyncio
    from .start import start

    class StartupOutput:
        def write(self, text):
            if text.startswith('Connected.'):
                sys.__stdout__.write('READY\n')
                sys.__stdout__.flush()
            return len(text)

        def flush(self):
            pass

    port, serial_device, board, bind, verbose = sys.argv[1:]
    sys.stdout = StartupOutput()

    def progress(message, debug=False):
        if not debug or verbose == '1':
            sys.__stdout__.write('INFO ' + message + '\n')
            sys.__stdout__.flush()

    try:
        asyncio.run(start(int(port), serial_device, board, bind or None, progress=progress))
    except Exception as exc:
        # start() diagnostics never include the key or serial transcript.
        sys.__stdout__.write(f'ERROR {exc}\n')
        sys.__stdout__.flush()
        raise SystemExit(1)


if __name__ == '__main__':
    _run_child()
