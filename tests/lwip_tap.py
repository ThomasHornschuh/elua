"""Run with tests/with_tap_netns.sh python3 tests/lwip_tap.py."""
import socket
import struct
import subprocess
import threading

host = '192.168.254.1'
tcp = socket.socket()
tcp.bind((host, 8080))
tcp.listen()
udp = socket.socket(type=socket.SOCK_DGRAM)
udp.bind((host, 8080))
dns = socket.socket(type=socket.SOCK_DGRAM)
dns.bind((host, 53))


def serve():
    for _ in range(2):
        query, addr = dns.recvfrom(512)
        ok = query[12:].startswith(b'\x04peer')
        reply = query[:2] + struct.pack('!5H', 0x8180 if ok else 0x8183, 1, int(ok), 0, 0)
        reply += query[12:]
        if ok:
            reply += struct.pack('!HHHIH', 0xc00c, 1, 1, 60, 4) + socket.inet_aton(host)
        dns.sendto(reply, addr)
    with tcp.accept()[0] as conn:
        assert conn.recv(5, socket.MSG_WAITALL) == b'hello'
        conn.sendall(b'world')
        conn.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack('ii', 1, 0))
    data, addr = udp.recvfrom(16)
    assert data == b'ping'
    udp.sendto(b'pong', addr)


threading.Thread(target=serve, daemon=True).start()
result = subprocess.run(['./elua_lua_sim_lwip.elf'], input=b'lua /rom/tap.lua\nexit\n',
                        stdout=subprocess.PIPE, timeout=15, check=True)
print(result.stdout.decode())
if b'LWIP_TAP_PASS' not in result.stdout:
    raise SystemExit(1)
