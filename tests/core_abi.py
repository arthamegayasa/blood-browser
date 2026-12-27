"""Exercise the real Windows DLL exactly as its C++ caller does."""
from ctypes import CDLL, c_bool, c_uint32, c_uint64, c_size_t, c_char_p, create_string_buffer
from pathlib import Path
import unittest

pulse = CDLL(str(Path(__file__).resolve().parents[1] / "build" / "pulse.dll"))
pulse.bb_resolve.argtypes = [c_char_p, c_size_t, c_uint32, c_char_p, c_size_t]
pulse.bb_resolve.restype = c_uint64
pulse.bb_initial_state.argtypes = [c_uint32, c_uint32, c_bool]
pulse.bb_initial_state.restype = c_uint32


class NativeCore(unittest.TestCase):
    def test_restored_tab(self):
        self.assertEqual(pulse.bb_initial_state(3, 3, True), 1)
        self.assertEqual(pulse.bb_initial_state(4, 3, True), 0)

    def test_navigation_and_small_buffer(self):
        source = "!p Parkinson’s & sleep".encode()
        expected = b"https://pubmed.ncbi.nlm.nih.gov/?term=Parkinson%E2%80%99s%20%26%20sleep"
        out = create_string_buffer(256)
        for capacity, size in [(4, 0), (256, len(expected))]:
            self.assertEqual(pulse.bb_resolve(source, len(source), 0, out, capacity), size)
            self.assertEqual(pulse.blood_last_trap_code(), 0)
        self.assertEqual(out.value, expected)


if __name__ == "__main__":
    unittest.main()
