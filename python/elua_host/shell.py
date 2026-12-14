"""Interactive filesystem shell. Remote paths never alter the host cwd."""
import cmd
import os
import posixpath
import shlex
import subprocess

from .client import BrokerError


def remote_path(cwd, path):
    if not path:
        return cwd
    return posixpath.normpath(posixpath.join(cwd, path))


class FileShell(cmd.Cmd):
    intro = 'eLua file shell. Type help for commands; exit returns to your terminal.'

    def __init__(self, client, formatter, stdin=None, stdout=None):
        super().__init__(stdin=stdin, stdout=stdout)
        self.client = client
        self.formatter = formatter
        self.cwd = '/mmc'
        self.use_rawinput = stdin is None
        self.update_prompt()

    def update_prompt(self):
        self.prompt = f'elua:{self.cwd}> '

    def emptyline(self):
        pass

    def default(self, line):
        print('Unknown command. Type help.', file=self.stdout)

    def parse(self, arg, minimum, maximum, usage):
        try:
            parts = shlex.split(arg)
        except ValueError as exc:
            print(f'Error: {exc}', file=self.stdout)
            return None
        if not minimum <= len(parts) <= maximum:
            print(f'Usage: {usage}', file=self.stdout)
            return None
        return parts

    def do_list(self, arg):
        """list [remote-directory] -- list remote entries (default: current directory)."""
        parts = self.parse(arg, 0, 1, 'list [remote-directory]')
        if parts is None:
            return
        try:
            result = self.formatter(self.client.list(remote_path(self.cwd, parts[0] if parts else '')))
            if result:
                print(result, file=self.stdout)
        except (BrokerError, OSError, ValueError) as exc:
            print(f'Error: {exc}', file=self.stdout)

    do_ls = do_list

    def do_cd(self, arg):
        """cd remote-directory -- change the virtual remote directory."""
        parts = self.parse(arg, 1, 1, 'cd remote-directory')
        if parts is None:
            return
        target = remote_path(self.cwd, parts[0])
        try:
            self.client.list(target)  # No stat RPC exists yet; verify before changing cwd.
        except (BrokerError, OSError, ValueError) as exc:
            print(f'Error: {exc}', file=self.stdout)
            return
        self.cwd = target
        self.update_prompt()

    def do_lcd(self, arg):
        """lcd [local-directory] -- change or show the local working directory."""
        parts = self.parse(arg, 0, 1, 'lcd [local-directory]')
        if parts is None:
            return
        try:
            if parts:
                os.chdir(os.path.expanduser(parts[0]))
            print(os.getcwd(), file=self.stdout)
        except OSError as exc:
            print(f'Error: {exc}', file=self.stdout)

    def do_llist(self, arg):
        """llist [ls-options] [local-path ...] -- run local ls with arguments."""
        try:
            parts = shlex.split(arg)
            result = subprocess.run(['ls', *[os.path.expanduser(p) for p in parts]],
                                    text=True, errors='replace', capture_output=True)
            if result.stdout:
                print(result.stdout, end='', file=self.stdout)
            if result.stderr:
                print(result.stderr, end='', file=self.stdout)
        except (OSError, ValueError) as exc:
            print(f'Error: {exc}', file=self.stdout)

    def do_pwd(self, arg):
        """pwd -- print the current remote directory."""
        if self.parse(arg, 0, 0, 'pwd') is not None:
            print(self.cwd, file=self.stdout)

    def do_get(self, arg):
        """get remote-file [local-file] -- download, replacing the local file on success."""
        parts = self.parse(arg, 1, 2, 'get remote-file [local-file]')
        if parts is None:
            return
        remote = remote_path(self.cwd, parts[0])
        local = parts[1] if len(parts) == 2 else posixpath.basename(remote)
        if not local:
            print('Error: local filename required', file=self.stdout)
            return
        try:
            self.client.get(remote, local)
            print(f'Downloaded {remote} -> {local}', file=self.stdout)
        except (BrokerError, OSError, ValueError) as exc:
            print(f'Error: {exc}', file=self.stdout)

    def do_put(self, arg):
        """put local-file [remote-file] -- upload, overwriting any existing remote file."""
        parts = self.parse(arg, 1, 2, 'put local-file [remote-file]')
        if parts is None:
            return
        remote = remote_path(self.cwd, parts[1] if len(parts) == 2 else os.path.basename(parts[0]))
        try:
            self.client.put(parts[0], remote)
            print(f'Uploaded {parts[0]} -> {remote}', file=self.stdout)
        except (BrokerError, OSError, ValueError) as exc:
            print(f'Error: {exc}', file=self.stdout)

    def do_exit(self, arg):
        """exit -- leave the shell (the broker keeps running)."""
        return self.parse(arg, 0, 0, 'exit') is not None

    do_quit = do_exit

    def do_EOF(self, arg):
        print(file=self.stdout)
        return True
