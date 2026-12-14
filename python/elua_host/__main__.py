import argparse
import json
from .client import Client, BrokerError


def main():
    p = argparse.ArgumentParser(prog='elua')
    p.add_argument('--port', type=int, default=8766, help='loopback broker API port')
    cmds = p.add_subparsers(dest='command', required=True)
    cmds.add_parser('status')
    cmds.add_parser('list').add_argument('path')
    put = cmds.add_parser('put', help='create or overwrite a device file')
    put.add_argument('source')
    put.add_argument('path')
    get = cmds.add_parser('get', help='replace local file only after a complete download')
    get.add_argument('path')
    get.add_argument('dest')
    args = vars(p.parse_args())
    client = Client(args.pop('port'))
    command = args.pop('command')
    try:
        result = getattr(client, command)(**args)
    except (BrokerError, OSError) as exc:
        p.exit(1, f'elua: {exc}\n')
    if result is not None:
        print(json.dumps(result, indent=2))


if __name__ == '__main__':
    main()
