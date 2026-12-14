"""Client for the host-local HTTP API. Never opens a device connection."""
import http.client
import json
import os
import shutil
import tempfile
from pathlib import Path
from urllib.parse import urlencode


class BrokerError(Exception):
    pass


class Client:
    def __init__(self, port=8766, timeout=30):
        self.port = port
        self.timeout = timeout

    def _request(self, method, route, path=None, source=None, dest=None):
        conn = http.client.HTTPConnection('127.0.0.1', self.port, timeout=self.timeout)
        try:
            headers = {} if source is None else {'Content-Length': str(os.fstat(source.fileno()).st_size)}
            target = route if path is None else route + '?' + urlencode({'path': path})
            conn.request(method, target, source, headers)
            reply = conn.getresponse()
            if reply.status != 200:
                code = json.loads(reply.read(4096)).get('code', 'unknown_error')
                if route == '/v1/fs/list' and code == 'too_large':
                    raise BrokerError('Directory too large for single-frame listing; update agent firmware and restart the broker.')
                raise BrokerError(f'{reply.status}: {code}')
            if dest is not None:
                shutil.copyfileobj(reply, dest, length=65536)
                return
            return json.load(reply) if route == '/v1/fs/list' else json.loads(reply.read(4096))
        except (OSError, http.client.HTTPException, ValueError) as err:
            raise BrokerError(f'broker request failed: {err}') from err
        finally:
            conn.close()

    def status(self):
        return self._request('GET', '/v1/status')

    def list(self, path):
        return self._request('GET', '/v1/fs/list', path)

    def put(self, source, path):
        with open(source, 'rb') as f:
            return self._request('PUT', '/v1/fs/file', path, source=f)

    def get(self, path, dest):
        with tempfile.NamedTemporaryFile(dir=Path(dest).parent, delete=False) as tmp:
            try:
                self._request('GET', '/v1/fs/file', path, dest=tmp)
                tmp.close()
                os.replace(tmp.name, dest)
            finally:
                Path(tmp.name).unlink(missing_ok=True)
