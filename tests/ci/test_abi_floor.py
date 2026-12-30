"""ci/abi_floor.py: symbol versions newer than the oldest television are caught."""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "ci"))
import abi_floor  # noqa: E402

READELF = """
Version symbols section '.gnu.version' contains 3 entries:
 Addr: 0x0000000000001000  Offset: 0x00001000  Link: 6 (.dynsym)
  000:   0 (*local*)       2 (GLIBC_2.99)

Version definition section '.gnu.version_d' contains 1 entry:
  000000: Rev: 1  Flags: BASE  Index: 1  Cnt: 1  Name: GLIBC_2.98

Version needs section '.gnu.version_r' contains 2 entries:
 Addr: 0x0000000000002000  Offset: 0x00002000  Link: 7 (.dynstr)
  000000: Version: 1  File: libQt6Core.so.6  Cnt: 2
  0x0010:   Name: Qt_6.8  Flags: none  Version: 5
  0x0020:   Name: Qt_6  Flags: none  Version: 3
  0x0030: Version: 1  File: libc.so.6  Cnt: 1
  0x0040:   Name: GLIBC_2.38  Flags: none  Version: 4
"""


class Floor(unittest.TestCase):
    def test_only_needed_versions_are_read(self):
        self.assertEqual(abi_floor.needed(READELF), {"Qt_6.8", "Qt_6", "GLIBC_2.38"})

    def test_the_floor_itself_passes(self):
        names = {"GLIBC_2.39", "GLIBC_2.2.5", "GLIBC_ABI_DT_RELR", "GLIBCXX_3.4.33", "CXXABI_1.3.15",
                 "CXXABI_1.3", "Qt_6", "Qt_6.8", "GCC_3.0"}
        self.assertEqual(abi_floor.above(names, "6.8.3"), [])

    def test_anything_newer_is_caught(self):
        for name in ("GLIBC_2.40", "GLIBCXX_3.4.34", "CXXABI_1.3.16", "Qt_6.9", "Qt_6.11", "Qt_7",
                     "Qt_6_PRIVATE_API", "GLIBC_PRIVATE"):
            with self.subTest(name=name):
                self.assertEqual(abi_floor.above({name, "GLIBC_2.34"}, "6.8.3"), [name])


if __name__ == "__main__":
    unittest.main()
