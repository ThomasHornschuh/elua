import argparse
import json
from .client import Client, BrokerError


def main():
    p = argparse.ArgumentParser(prog='elua')
    p.add_argument('--port', type=int, default=8766, help='loopback broker API port')
    cmds = p.add_subparsers(dest='command', required=True)
    start = cmds.add_parser('start', help='start a broker and connect the Arty via its USB console')
    start.add_argument('--serial', dest='serial_device', default='/dev/ttyUSB1')
    start.add_argument('--board', default='192.168.26.127', help='board LAN address for host interface selection')
    start.add_argument('--bind', help='override the broker LAN address')
    cmds.add_parser('status')
    cmds.add_parser('list').add_argument('path')
    put = cmds.add_parser('put', help='create or overwrite a device file')
    put.add_argument('source')
    put.add_argument('path')
    get = cmds.add_parser('get', help='replace local file only after a complete download')
    get.add_argument('path')
    get.add_argument('dest')
    args = vars(p.parse_args())
    port = args.pop('port')
    command = args.pop('command')
    try:
        if command == 'start':
            import asyncio
            from .start import start
            asyncio.run(start(port, **args))
            return
        result = getattr(Client(port), command)(**args)
    except KeyboardInterrupt:
        return
    except (BrokerError, OSError, ValueError) as exc:
        p.exit(1, f'elua: {exc}\n')
    if result is not None:
        print(json.dumps(result, indent=2))


if __name__ == '__main__':
    main()
