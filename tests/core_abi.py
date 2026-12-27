"""Exercise the real Windows DLL exactly as its C++ caller does."""
from ctypes import CDLL, c_bool, c_uint32, c_uint64, c_size_t, c_char_p, create_string_buffer
from pathlib import Path
import unittest

pulse = CDLL(str(Path(__file__).resolve().parents[1] / "build" / "pulse.dll"))
pulse.bb_resolve.argtypes = [c_char_p, c_size_t, c_uint32, c_char_p, c_size_t]
pulse.bb_resolve.restype = c_uint64
pulse.bb_initial_state.argtypes = [c_uint32, c_uint32, c_bool]
pulse.bb_initial_state.restype = c_uint32
pulse.bb_background_budget.argtypes = [c_uint64, c_bool, c_uint32, c_uint32, c_uint32]
pulse.bb_background_budget.restype = c_uint32
pulse.bb_media_prompt.argtypes = [c_uint32, c_uint32]
pulse.bb_media_prompt.restype = c_bool
pulse.bb_keep_awake.argtypes = [c_char_p, c_size_t, c_char_p, c_size_t]
pulse.bb_keep_awake.restype = c_bool


class NativeCore(unittest.TestCase):
    def test_navigation_budget_tracks_device_capacity(self):
        budget = pulse.bb_background_budget
        self.assertEqual(budget(0, False, 0, 40, 16), 0)
        self.assertLess(budget(80, False, 0, 40, 16), budget(800, False, 0, 40, 16))
        self.assertEqual(budget(800, True, 23, 40, 16), 1)
        self.assertEqual(budget(800, True, 24, 40, 128), 0)
        self.assertEqual(budget(800, True, 1, 85, 16), 0)

    def test_sleep_exceptions_cross_the_abi_as_bounded_byte_slices(self):
        sites = b"clinic.test,archive.test"
        for host, exceptions, expected in (
                (b"archive.test", sites, True), (b"a.clinic.test", sites, True),
                (b"impostorclinic.test", sites, False), (b"clinic.test", b"", False),
                (b"\xff", sites, True), (b"other.test", b"\xff", True),
                (b"other.test", b"x" * 2049, True)):
            with self.subTest(host=host, exception_length=len(exceptions)):
                self.assertEqual(pulse.bb_keep_awake(host, len(host), exceptions, len(exceptions)),
                                 expected)
                self.assertEqual(pulse.blood_last_trap_code(), 0)

    def test_camera_and_microphone_flags_from_the_windows_host(self):
        for blocked, eligible in ((0, {1, 2, 3}), (16, {2}), (32, {1}), (48, set())):
            for request in range(9):
                with self.subTest(blocked=blocked, request=request):
                    self.assertEqual(pulse.bb_media_prompt(request, 15 | blocked), request in eligible)
                    self.assertFalse(pulse.bb_media_prompt(request, 7 | blocked))
                    self.assertEqual(pulse.blood_last_trap_code(), 0)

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
