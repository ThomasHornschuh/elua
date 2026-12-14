import argparse
import json
from .client import Client, BrokerError


def human_size(size):
    """Binary human-readable size, rounded up like GNU ls -h."""
    for unit in ('', 'K', 'M', 'G', 'T', 'P', 'E'):
        if size < 1024 or unit == 'E':
            if unit and size < 10 and size != int(size):
                import math
                return f'{math.ceil(size * 10) / 10:.1f}{unit}'
            import math
            return f'{math.ceil(size)}{unit}'
        size /= 1024


def format_listing(result):
    """ls -lh-like output; permissions, ownership and date are placeholders."""
    lines = []
    for entry in result['entries']:
        directory = entry['type'] == 'directory'
        mode = 'drwxr-xr-x' if directory else '-rw-r--r--'
        name = entry['name'] + ('/' if directory else '')
        lines.append(f"{mode} 1 - - {human_size(entry['size']):>5} - {name}")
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
    put.add_argument('--serial', dest='serial_device', default='/dev/ttyUSB1')
    put.add_argument('--board', default='192.168.26.127')
    put.add_argument('--bind')
    put.add_argument('-v', '--verbose', action='store_true')
    put.add_argument('source')
    put.add_argument('path')
    get = cmds.add_parser('get', help='replace local file only after a complete download')
    get.add_argument('--serial', dest='serial_device', default='/dev/ttyUSB1')
    get.add_argument('--board', default='192.168.26.127')
    get.add_argument('--bind')
    get.add_argument('-v', '--verbose', action='store_true')
    get.add_argument('path')
    get.add_argument('dest')
    shell = cmds.add_parser('shell', help='interactive remote filesystem shell')
    shell.add_argument('--serial', dest='serial_device', default='/dev/ttyUSB1')
    shell.add_argument('--board', default='192.168.26.127')
    shell.add_argument('--bind')
    shell.add_argument('-v', '--verbose', action='store_true')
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
        if command in ('list', 'get', 'put', 'shell'):
            from .autostart import ensure_running
            ensure_running(port, args.pop('serial_device'), args.pop('board'), args.pop('bind'), args.pop('verbose'))
        if command == 'shell':
            from .shell import FileShell
            FileShell(Client(port), format_listing).cmdloop()
            return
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
