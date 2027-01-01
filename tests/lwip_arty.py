"""Run on the LAN peer after ARTY_TEST_READY, passing the Arty lease address."""
import socket
import sys
import time

address = (sys.argv[1], 18033)
with socket.create_connection(address, timeout=5) as tcp, socket.socket(type=socket.SOCK_DGRAM) as udp:
    udp.settimeout(5)
    udp.connect(address)
    for i in range(1000):
        payload = i.to_bytes(4, 'big') * 256
        tcp.sendall(payload)
        data = bytearray()
        while len(data) < len(payload):
            block = tcp.recv(len(payload) - len(data))
            if not block:
                raise EOFError(i)
            data.extend(block)
        assert data == payload, i
        udp.send(payload[:512])
        assert udp.recv(1024) == payload[:512], i
        time.sleep(0.06)
print('PASS: 1000 TCP and UDP round trips')
