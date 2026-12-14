import io
import os
import tempfile
import unittest
from pathlib import Path
from elua_host.client import BrokerError
from elua_host.shell import FileShell, remote_path
from elua_host.__main__ import format_listing


class FakeClient:
    def __init__(self):
        self.calls = []

    def list(self, path):
        self.calls.append(('list', path))
        if path == '/mmc/missing':
            raise BrokerError('not_found')
        return {'entries': [{'type': 'file', 'name': 'demo', 'size': 5}]}

    def get(self, *args):
        self.calls.append(('get', *args))

    def put(self, *args):
        self.calls.append(('put', *args))


class ShellTest(unittest.TestCase):
    def test_commands_and_virtual_paths(self):
        out = io.StringIO()
        client = FakeClient()
        shell = FileShell(client, format_listing, stdout=out)
        shell.onecmd('cd /rom')
        shell.onecmd('cd missing')
        shell.onecmd('cd /mmc')
        shell.onecmd('cd missing')
        self.assertEqual(shell.cwd, '/mmc')
        shell.onecmd('pwd')
        shell.onecmd('list')
        shell.onecmd('get "file name"')
        shell.onecmd('put "local file" sub/dest')
        shell.onecmd('get file local')
        self.assertIn(('get', '/mmc/file name', 'file name'), client.calls)
        self.assertIn(('put', 'local file', '/mmc/sub/dest'), client.calls)
        self.assertIn(('get', '/mmc/file', 'local'), client.calls)
        self.assertIn('Error: not_found', out.getvalue())
        self.assertIn('demo', out.getvalue())
        self.assertTrue(shell.onecmd('exit'))
        self.assertEqual(remote_path('/mmc/sub', '../file'), '/mmc/file')

    def test_local_commands_do_not_change_remote_directory(self):
        previous = os.getcwd()
        out = io.StringIO()
        shell = FileShell(FakeClient(), format_listing, stdout=out)
        try:
            with tempfile.TemporaryDirectory() as tmp:
                Path(tmp, 'my dir').mkdir()
                Path(tmp, 'example.txt').write_text('hello')
                shell.onecmd(f'lcd "{tmp}"')
                shell.onecmd('lcd')
                shell.onecmd('llist -la')
                self.assertEqual(shell.cwd, '/mmc')
                self.assertIn('example.txt', out.getvalue())
                self.assertIn('my dir', out.getvalue())
                self.assertIn('total', out.getvalue())
                self.assertEqual(out.getvalue().count(tmp), 2)
                shell.onecmd('lcd "my dir"')
                self.assertEqual(os.getcwd(), str(Path(tmp, 'my dir')))
                shell.onecmd('lcd /nonexistent-elua-local-dir')
                self.assertEqual(os.getcwd(), str(Path(tmp, 'my dir')))
                self.assertIn('Error:', out.getvalue())
                os.chdir(previous)
        finally:
            os.chdir(previous)

    def test_bad_arguments(self):
        out = io.StringIO()
        shell = FileShell(FakeClient(), format_listing, stdout=out)
        shell.onecmd('cd')
        shell.onecmd('get "unterminated')
        self.assertIn('Usage:', out.getvalue())
        self.assertIn('Error:', out.getvalue())


if __name__ == '__main__':
    unittest.main()
