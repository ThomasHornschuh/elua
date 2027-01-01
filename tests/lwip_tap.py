"""Run with tests/with_tap_netns.sh python3 tests/lwip_tap.py."""
import socket
import struct
import subprocess
import threading
import time

host = '192.168.254.1'
start = time.monotonic()
output_lock = threading.Lock()


def log(source, message):
    with output_lock:
        print(f'[{time.monotonic() - start:8.3f}s] [{source:4}] {message}', flush=True)


def endpoint(addr):
    return f'{addr[0]}:{addr[1]}'


def serve(tcp, udp, dns):
    for name in ('peer.test', 'missing.test'):
        log('DNS', f'Waiting for A query for {name}')
        query, addr = dns.recvfrom(512)
        txid = query[:2].hex()
        log('DNS', f'RX {endpoint(addr)} id={txid} bytes={len(query)} hex={query.hex()}')
        question = b''.join(bytes([len(part)]) + part.encode() for part in name.split('.'))
        if query[12:] != question + b'\x00\x00\x01\x00\x01':
            raise ValueError(f'Expected DNS question for {name} A IN, got {query[12:]!r}')
        ok = name == 'peer.test'
        reply = query[:2] + struct.pack('!5H', 0x8180 if ok else 0x8183, 1, int(ok), 0, 0)
        reply += query[12:]
        if ok:
            reply += struct.pack('!HHHIH', 0xc00c, 1, 1, 60, 4) + socket.inet_aton(host)
        dns.sendto(reply, addr)
        result = f'A {host} TTL=60' if ok else 'NXDOMAIN (expected)'
        log('DNS', f'TX {endpoint(addr)} id={txid} {name} -> {result} bytes={len(reply)}')

    log('TCP', 'Waiting for connection')
    conn, addr = tcp.accept()
    with conn:
        log('TCP', f'Accepted {endpoint(addr)}')
        data = conn.recv(5, socket.MSG_WAITALL)
        log('TCP', f'RX {len(data)} bytes {data!r}')
        if data != b'hello':
            raise ValueError(f'Expected TCP hello, got {data!r}')
        conn.sendall(b'world')
        log('TCP', "TX 5 bytes b'world'")
        conn.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack('ii', 1, 0))
        log('TCP', 'Closing with SO_LINGER=0 to trigger an intentional reset (RST)')

    log('UDP', 'Waiting for datagram')
    data, addr = udp.recvfrom(16)
    log('UDP', f'RX {endpoint(addr)} {len(data)} bytes {data!r}')
    if data != b'ping':
        raise ValueError(f'Expected UDP ping, got {data!r}')
    udp.sendto(b'pong', addr)
    log('UDP', f"TX {endpoint(addr)} 4 bytes b'pong'")


def monitor(proc, passed, shell_checks):
    for line in proc.stdout:
        # Keep the simulator's clear-screen and cursor-home commands out of the log.
        line = line.removeprefix('\x1b[2J\x1b[1;1H')
        log('SIM', line.rstrip())
        shell_checks.difference_update([line.strip()])
        if line.strip() == 'LWIP_TAP_PASS':
            passed.set()


def run():
    log('HOST', f'Private TAP test on elua0, peer={host}/30, simulator=192.168.254.2/30')
    with socket.socket() as tcp, socket.socket(type=socket.SOCK_DGRAM) as udp, \
            socket.socket(type=socket.SOCK_DGRAM) as dns:
        for sock, port, protocol in ((tcp, 8080, 'TCP'), (udp, 8080, 'UDP'), (dns, 53, 'DNS')):
            log(protocol, f'Binding {host}:{port}')
            sock.bind((host, port))
        tcp.listen()
        image = './elua_lua_sim_lwip.elf'
        log('HOST', f'Starting {image}, running lua /rom/tap.lua (15 s timeout)')
        shell_checks = {'IPv4     192.168.254.2', 'DNS servers: 192.168.254.1',
                        'PING peer.test (192.168.254.1) 56 data bytes',
                        '1 packet transmitted, 1 received, 0% packet loss'}
        passed = threading.Event()
        peer_done = threading.Event()

        def peer():
            try:
                serve(tcp, udp, dns)
                peer_done.set()
            except OSError as exc:
                log('HOST', f'Peer socket error: {exc}')
            except ValueError as exc:
                log('HOST', f'Protocol error: {exc}')

        worker = threading.Thread(target=peer, daemon=True)
        worker.start()
        with subprocess.Popen([image], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                              stderr=subprocess.STDOUT, text=True, errors='replace') as proc:
            reader = threading.Thread(target=monitor, args=(proc, passed, shell_checks))
            reader.start()
            try:
                # Use the DNS entry cached by tap.lua.
                proc.stdin.write('net status\nlua /rom/tap.lua\nping -c 1 peer.test\nexit\n')
                proc.stdin.close()
                proc.wait(timeout=15)
            finally:
                if proc.poll() is None:
                    proc.kill()
                    proc.wait()
                reader.join()
            worker.join(timeout=0.5)
            log('HOST', f'Exit={proc.returncode}, Lua PASS={passed.is_set()}, peer complete={peer_done.is_set()}')
            if shell_checks:
                raise SystemExit(f'FAIL: missing shell output: {sorted(shell_checks)}')
            if proc.returncode or not passed.is_set() or not peer_done.is_set():
                raise SystemExit('FAIL: TAP exchange incomplete. Check the last RX/TX messages above.')
    log('HOST', 'PASS: DNS lookup, NXDOMAIN, TCP request/reply, RST, UDP echo, net status and ping verified')


if __name__ == '__main__':
    try:
        run()
    except (OSError, subprocess.TimeoutExpired) as exc:
        raise SystemExit(f'FAIL: {exc}') from exc
