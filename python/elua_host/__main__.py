import argparse
import json
from .client import Client, BrokerError


def format_listing(result):
    """Display one entry per line; directories are marked with a trailing /."""
    lines = []
    for entry in result['entries']:
        name = entry['name']
        if entry['type'] == 'directory':
            lines.append(f"{'<DIR>':>10}  {name}/")
        else:
            lines.append(f"{entry['size']:>10}  {name}")
    return '\n'.join(lines)


def main():
    p = argparse.ArgumentParser(prog='elua')
    p.add_argument('--port', type=int, default=8766, help='loopback broker API port')
    cmds = p.add_subparsers(dest='command', required=True)
    start = cmds.add_parser('start', help='start a broker and connect the Arty via its USB console')
    start.add_argument('--serial', dest='serial_device', default='/dev/ttyUSB1')
    start.add_argument('--board', default='192.168.26.127', help='board LAN address for host interface selection')
    start.add_argument('--bind', help='override the broker LAN address')
    cmds.add_parser('stop', help='stop the automatically started broker')
    cmds.add_parser('status')
    listing = cmds.add_parser('list', help='list a device directory; start broker if necessary')
    listing.add_argument('path')
    listing.add_argument('--serial', dest='serial_device', default='/dev/ttyUSB1')
    listing.add_argument('--board', default='192.168.26.127')
    listing.add_argument('--bind', help='override the broker LAN address')
    listing.add_argument('-v', '--verbose', action='store_true', help='show serial and connection setup steps (secrets hidden)')
    listing.add_argument('--json', action='store_true', help='output structured JSON instead of a human-readable listing')
    put = cmds.add_parser('put', help='create or overwrite a device file')
    put.add_argument('source')
    put.add_argument('path')
    get = cmds.add_parser('get', help='replace local file only after a complete download')
    get.add_argument('path')
    get.add_argument('dest')
    args = vars(p.parse_args())
    port = args.pop('port')
    command = args.pop('command')
    json_output = args.pop('json', False)
    try:
        if command == 'start':
            import asyncio
            from .start import start
            asyncio.run(start(port, **args))
            return
        if command == 'stop':
            from .autostart import stop
            stop(port)
            return
        if command == 'list':
            from .autostart import ensure_running
            ensure_running(port, args.pop('serial_device'), args.pop('board'), args.pop('bind'), args.pop('verbose'))
        result = getattr(Client(port), command)(**args)
    except KeyboardInterrupt:
        return
    except (BrokerError, OSError, ValueError) as exc:
        p.exit(1, f'elua: {exc}\n')
    if result is not None:
        if command == 'list' and not json_output:
            formatted = format_listing(result)
            if formatted:
                print(formatted)
        else:
            print(json.dumps(result, indent=2))


if __name__ == '__main__':
    main()
