import unittest

from legacy_ios_win_gui.backend.device import (
    DFU, DISCONNECTED, NORMAL, RECOVERY,
    classify_usb_pids, parse_irecovery_mode, parse_pids_from_instance_ids,
)


class ParseIrecoveryMode(unittest.TestCase):
    def test_keys_upper_and_stripped(self):
        out = "CPID: 8960\nECID: 0x1234\nPWND: [checkm8]\nnot-a-field\n"
        info = parse_irecovery_mode(out)
        self.assertEqual(info["CPID"], "8960")
        self.assertEqual(info["ECID"], "0x1234")
        self.assertIn("PWND", info)
        self.assertNotIn("not-a-field", info)


class ParsePids(unittest.TestCase):
    def test_extracts_only_apple_vid(self):
        lines = [
            r"USB\VID_05AC&PID_1281\00001",   # Apple recovery
            r"USB\VID_8087&PID_0029\hub",      # Intel hub — ignored
            r"USB\VID_05AC&PID_1227\dfu",      # Apple DFU
        ]
        self.assertEqual(parse_pids_from_instance_ids(lines), {"1281", "1227"})

    def test_empty_when_no_apple(self):
        self.assertEqual(parse_pids_from_instance_ids([r"USB\VID_1234&PID_5678"]), set())


class ClassifyPids(unittest.TestCase):
    def test_modes(self):
        self.assertEqual(classify_usb_pids({"1281"}), RECOVERY)
        self.assertEqual(classify_usb_pids({"1227"}), DFU)
        self.assertEqual(classify_usb_pids({"1222"}), DFU)
        self.assertEqual(classify_usb_pids({"12a8"}), NORMAL)  # some other Apple PID
        self.assertEqual(classify_usb_pids(set()), DISCONNECTED)

    def test_recovery_wins_over_normal(self):
        self.assertEqual(classify_usb_pids({"1281", "12a8"}), RECOVERY)


if __name__ == "__main__":
    unittest.main()
