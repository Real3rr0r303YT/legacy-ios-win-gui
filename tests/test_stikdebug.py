import os
import plistlib
import tempfile
import unittest

from legacy_ios_win_gui.backend.stikdebug import (
    export_pairing_record, inspect_pairing_record, list_pairing_records,
)


class InspectPairingRecord(unittest.TestCase):
    def _write_record(self, directory):
        record = {
            "UDID": "00008030-ABC",
            "HostID": "HOST-123",
            "SystemBUID": "BUID-999",
            "HostCertificate": b"cert-bytes",
            "HostPrivateKey": b"-----BEGIN PRIVATE KEY-----secret",
            "RootPrivateKey": b"-----BEGIN PRIVATE KEY-----secret2",
        }
        path = os.path.join(directory, "00008030-ABC.plist")
        with open(path, "wb") as handle:
            plistlib.dump(record, handle)
        return path

    def test_safe_fields_and_no_secret_leak(self):
        with tempfile.TemporaryDirectory() as d:
            path = self._write_record(d)
            info = inspect_pairing_record(path)
            self.assertEqual(info.udid, "00008030-ABC")
            self.assertEqual(info.host_id, "HOST-123")
            self.assertTrue(info.has_certificates)
            self.assertTrue(info.has_private_keys)
            # Private-key field names must never appear in the safe key list.
            self.assertNotIn("HostPrivateKey", info.safe_keys)
            self.assertNotIn("RootPrivateKey", info.safe_keys)
            self.assertIn("HostCertificate", info.safe_keys)
            self.assertIn("UDID", info.safe_keys)

    def test_list_and_export(self):
        with tempfile.TemporaryDirectory() as d:
            src = self._write_record(d)
            self.assertEqual(list_pairing_records(d), [src])
            dst = os.path.join(d, "out.mobiledevicepairing")
            export_pairing_record(src, dst)
            self.assertTrue(os.path.isfile(dst))

    def test_bad_file_reports_error(self):
        with tempfile.TemporaryDirectory() as d:
            bad = os.path.join(d, "bad.plist")
            with open(bad, "w", encoding="utf-8") as handle:
                handle.write("not a plist")
            info = inspect_pairing_record(bad)
            self.assertTrue(info.error)


if __name__ == "__main__":
    unittest.main()
