import unittest
from elua_host.__main__ import format_listing


class ListingTest(unittest.TestCase):
    def test_file_directory_and_space(self):
        self.assertEqual(format_listing({'entries': [
            {'name': 'demo.lua', 'type': 'file', 'size': 42},
            {'name': 'my files', 'type': 'directory', 'size': 0},
            {'name': 'empty', 'type': 'file', 'size': 0},
        ]}), '        42  demo.lua\n     <DIR>  my files/\n         0  empty')

    def test_empty(self):
        self.assertEqual(format_listing({'entries': []}), '')


if __name__ == '__main__':
    unittest.main()
