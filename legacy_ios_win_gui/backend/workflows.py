"""Workflow and step definitions distilled from Legacy-iOS-Kit's ``restore.sh``,
plus a thin runner that turns a step into an argv and hands it to a
:class:`~legacy_ios_win_gui.backend.process.ProcessRunner`.

A step is either:

* ``manual`` — the operator acts on the hardware (e.g. hold buttons to enter
  DFU); the UI shows ``description`` and runs nothing; or
* a tool step — ``tool`` names a :class:`ToolSpec` key and ``args`` is the argv
  template appended after the resolved executable.

``destructive`` steps wipe data or reflash firmware and the UI must require a
typed confirmation before running them, mirroring restore.sh's
``device_erase`` guard (which demands the operator type ``Yes, do as I say``).
"""

from __future__ import annotations

from dataclasses import dataclass, field
from typing import List, Optional, Tuple

from .tools import ToolRegistry

CONFIRM_PHRASE = "Yes, do as I say"


@dataclass(frozen=True)
class Step:
    key: str
    title: str
    description: str
    tool: str = ""
    args: Tuple[str, ...] = ()
    destructive: bool = False
    manual: bool = False


@dataclass(frozen=True)
class Workflow:
    key: str
    name: str
    summary: str
    device_scope: str
    steps: Tuple[Step, ...]


WORKFLOWS: Tuple[Workflow, ...] = (
    Workflow(
        key="inspect",
        name="Inspect device",
        summary="Read identifiers and current mode without changing anything.",
        device_scope="Any connected device",
        steps=(
            Step("info", "Read device info",
                 "Query ProductType, iOS version and serial over USB.",
                 tool="ideviceinfo"),
            Step("recovery_q", "Query Recovery/DFU",
                 "Dump CPID/ECID/SRNM and PWND status from a device already in "
                 "Recovery or DFU.",
                 tool="irecovery", args=("-q",)),
        ),
    ),
    Workflow(
        key="recovery",
        name="Recovery mode",
        summary="Enter and exit Recovery mode.",
        device_scope="Normal (enter) / Recovery (exit)",
        steps=(
            Step("enter", "Enter Recovery",
                 "Send a Normal-mode device into Recovery.",
                 tool="ideviceenterrecovery", args=("%UDID%",)),
            Step("exit", "Exit Recovery",
                 "Set auto-boot and reboot out of Recovery.",
                 tool="irecovery", args=("-n",)),
        ),
    ),
    Workflow(
        key="checkm8",
        name="checkm8 PwnDFU",
        summary="Place an A7–A11 device into pwned DFU using gaster/ipwndfu.",
        device_scope="A7–A11 in DFU",
        steps=(
            Step("enter_dfu", "Enter DFU (manual)",
                 "Put the device into DFU: hold the correct button combination "
                 "for your model, then release. The device screen stays black. "
                 "Confirm the Device panel shows DFU before continuing.",
                 manual=True),
            Step("pwn", "Run checkm8 (gaster)",
                 "Exploit DFU to PwnDFU with gaster.",
                 tool="gaster", args=("pwn",)),
            Step("pwn_ipwndfu", "Run checkm8 (ipwndfu)",
                 "Alternative exploit path using ipwndfu.",
                 tool="ipwndfu", args=("-p",)),
        ),
    ),
    Workflow(
        key="shsh",
        name="Save SHSH blobs",
        summary="Query signing status and save blobs for later restores.",
        device_scope="Any; ECID required",
        steps=(
            Step("check", "Check signing status",
                 "List currently signed firmwares for the attached device.",
                 tool="tsschecker", args=("-d", "%PRODUCT%", "-e", "%ECID%", "-l")),
            Step("save", "Save SHSH blobs",
                 "Save blobs for the signed firmware to the working directory.",
                 tool="tsschecker",
                 args=("-d", "%PRODUCT%", "-e", "%ECID%", "-s")),
        ),
    ),
    Workflow(
        key="restore",
        name="Restore / downgrade",
        summary="Reflash firmware with idevicerestore. ERASES the device.",
        device_scope="Recovery / PwnDFU",
        steps=(
            Step("restore", "Restore IPSW (erase)",
                 "Erase-install the selected IPSW. All user data is destroyed. "
                 "On Windows this needs a bridged idevicerestore build.",
                 tool="idevicerestore", args=("-e", "%IPSW%"),
                 destructive=True),
        ),
    ),
    Workflow(
        key="userdata",
        name="User data",
        summary="Back up or erase user data via idevicebackup2.",
        device_scope="Normal mode",
        steps=(
            Step("backup", "Back up device",
                 "Create a full backup in the working directory.",
                 tool="idevicebackup2", args=("backup", ".")),
            Step("erase", "Erase all content and settings",
                 "Wipe the device. All user data is destroyed and cannot be "
                 "recovered without a backup.",
                 tool="idevicebackup2", args=("erase", "."),
                 destructive=True),
        ),
    ),
)

_BY_KEY = {w.key: w for w in WORKFLOWS}


def get_workflow(key: str) -> Workflow:
    return _BY_KEY[key]


def resolve_args(args: Tuple[str, ...], params: dict) -> Tuple[List[str], List[str]]:
    """Substitute ``%NAME%`` placeholders from ``params``.

    Returns ``(resolved_args, missing)`` where ``missing`` lists placeholder
    names that had no value — the caller refuses to run until it is empty.
    """
    resolved: List[str] = []
    missing: List[str] = []
    for arg in args:
        if arg.startswith("%") and arg.endswith("%"):
            name = arg[1:-1]
            value = params.get(name)
            if value:
                resolved.append(str(value))
            else:
                missing.append(name)
        else:
            resolved.append(arg)
    return resolved, missing


def build_command(
    step: Step, tools: ToolRegistry, params: Optional[dict] = None
) -> Tuple[Optional[List[str]], str]:
    """Build the argv for ``step``.

    Returns ``(cmd, reason)``. ``cmd`` is ``None`` when the step cannot run; then
    ``reason`` explains why (manual step, tool not installed, or an unfilled
    placeholder). On success ``cmd`` is the full argv and ``reason`` is empty.
    """
    params = params or {}
    if step.manual or not step.tool:
        return None, "manual step — perform it on the device, then continue"
    exe = tools.resolve(step.tool)
    if exe is None:
        spec = tools.spec(step.tool)
        hint = "" if spec.native_windows else " (Linux/macOS-only; needs a bridge)"
        return None, f"tool '{step.tool}' not found on this system{hint}"
    resolved, missing = resolve_args(step.args, params)
    if missing:
        return None, "missing value(s): " + ", ".join(missing)
    return [exe, *resolved], ""
