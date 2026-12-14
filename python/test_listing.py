import unittest
from elua_host.__main__ import format_listing, human_size


class ListingTest(unittest.TestCase):
    def test_file_directory_and_space(self):
        self.assertEqual(format_listing({'entries': [
            {'name': 'demo.lua', 'type': 'file', 'size': 42},
            {'name': 'my files', 'type': 'directory', 'size': 0},
            {'name': 'empty', 'type': 'file', 'size': 0},
        ]}), '-rw-r--r-- 1 - -    42 - demo.lua\ndrwxr-xr-x 1 - -     0 - my files/\n-rw-r--r-- 1 - -     0 - empty')

    def test_sizes(self):
        self.assertEqual([human_size(n) for n in (0, 1023, 1024, 1025, 10240, 1048576)],
                         ['0', '1023', '1K', '1.1K', '10K', '1M'])

    def test_empty(self):
        self.assertEqual(format_listing({'entries': []}), '')


if __name__ == '__main__':
    unittest.main()
