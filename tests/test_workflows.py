import unittest

from legacy_ios_win_gui.backend.tools import ToolRegistry
from legacy_ios_win_gui.backend.workflows import (
    WORKFLOWS, build_command, get_workflow, resolve_args,
)


class _FakeRegistry(ToolRegistry):
    """Registry whose ``resolve`` is driven by a fixed present-set, so tests do
    not depend on what happens to be installed on the machine."""

    def __init__(self, present):
        super().__init__(bundled_dir=None)
        self._present = set(present)

    def resolve(self, key):
        return ("/fake/" + key) if key in self._present else None


class Structure(unittest.TestCase):
    def test_keys_unique_and_steps_present(self):
        keys = [w.key for w in WORKFLOWS]
        self.assertEqual(len(keys), len(set(keys)))
        for wf in WORKFLOWS:
            self.assertTrue(wf.steps, f"{wf.key} has no steps")
            step_keys = [s.key for s in wf.steps]
            self.assertEqual(len(step_keys), len(set(step_keys)))

    def test_destructive_steps_exist_and_are_flagged(self):
        erase = next(s for s in get_workflow("userdata").steps if s.key == "erase")
        self.assertTrue(erase.destructive)
        restore = get_workflow("restore").steps[0]
        self.assertTrue(restore.destructive)


class ResolveArgs(unittest.TestCase):
    def test_full_substitution(self):
        resolved, missing = resolve_args(("-d", "%PRODUCT%", "-e", "%ECID%"),
                                         {"PRODUCT": "iPhone6,1", "ECID": "0x1"})
        self.assertEqual(resolved, ["-d", "iPhone6,1", "-e", "0x1"])
        self.assertEqual(missing, [])

    def test_missing_is_reported(self):
        # The partial `resolved` is never used while `missing` is non-empty
        # (build_command gates on it); only `missing` is contractual here.
        _resolved, missing = resolve_args(("-d", "%PRODUCT%", "-e", "%ECID%"),
                                          {"PRODUCT": "iPhone6,1"})
        self.assertEqual(missing, ["ECID"])


class BuildCommand(unittest.TestCase):
    def test_manual_step_never_runs(self):
        step = next(s for s in get_workflow("checkm8").steps if s.manual)
        cmd, reason = build_command(step, _FakeRegistry(set()))
        self.assertIsNone(cmd)
        self.assertIn("manual", reason)

    def test_missing_tool_reported(self):
        step = get_workflow("inspect").steps[0]  # ideviceinfo
        cmd, reason = build_command(step, _FakeRegistry(set()))
        self.assertIsNone(cmd)
        self.assertIn("not found", reason)

    def test_present_tool_builds_argv(self):
        step = get_workflow("inspect").steps[1]  # irecovery -q
        cmd, reason = build_command(step, _FakeRegistry({"irecovery"}))
        self.assertEqual(cmd, ["/fake/irecovery", "-q"])
        self.assertEqual(reason, "")

    def test_placeholder_blocks_until_filled(self):
        step = get_workflow("recovery").steps[0]  # ideviceenterrecovery %UDID%
        cmd, reason = build_command(step, _FakeRegistry({"ideviceenterrecovery"}))
        self.assertIsNone(cmd)
        self.assertIn("UDID", reason)
        cmd, reason = build_command(
            step, _FakeRegistry({"ideviceenterrecovery"}), {"UDID": "abc123"})
        self.assertEqual(cmd, ["/fake/ideviceenterrecovery", "abc123"])


if __name__ == "__main__":
    unittest.main()
