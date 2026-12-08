"""StikDebug / JIT preparation helpers (Windows side).

StikDebug enables JIT for sideloaded apps on iOS 17.4+ by pairing with the
device and running a small on-device tunnel (StikDebug + LocalDevVPN). None of
that JIT trigger happens on the PC, and this module deliberately does not fake a
one-click trigger. What the PC *can* do is the preparation:

* check the Windows prerequisites (Apple USB stack, pairing/tunnel tooling),
* locate the lockdown pairing records Windows stores under
  ``%ProgramData%\\Apple\\Lockdown``,
* inspect a pairing record safely (never exposing its private keys), and
* export a copy as a ``.mobiledevicepairing`` file to hand to StikDebug.

A pairing record embeds the host's private key: it is sensitive, not
destructive. The UI warns before exporting and this module never returns key
material.
"""

from __future__ import annotations

import os
import plistlib
import shutil
from dataclasses import dataclass
from typing import List, Optional

from .tools import ToolRegistry

# Keys that carry secret material. inspect_pairing_record never returns these.
_SECRET_HINTS = ("PRIVATEKEY", "PRIVATE KEY")


def default_lockdown_dir() -> str:
    program_data = os.environ.get("ProgramData", r"C:\ProgramData")
    return os.path.join(program_data, "Apple", "Lockdown")


def list_pairing_records(directory: Optional[str] = None) -> List[str]:
    directory = directory or default_lockdown_dir()
    if not os.path.isdir(directory):
        return []
    return sorted(
        os.path.join(directory, name)
        for name in os.listdir(directory)
        if name.lower().endswith(".plist")
    )


def _is_secret(key: str) -> bool:
    upper = key.upper()
    return any(hint in upper for hint in _SECRET_HINTS)


@dataclass
class PairingInfo:
    path: str
    udid: str = ""
    host_id: str = ""
    system_buid: str = ""
    has_certificates: bool = False
    has_private_keys: bool = False
    safe_keys: tuple = ()
    error: str = ""


def inspect_pairing_record(path: str) -> PairingInfo:
    """Parse a lockdown pairing plist and return only non-secret fields.

    Private-key values are never read into the result — only the fact that they
    are present (``has_private_keys``), so the operator can confirm the file is a
    real pairing record without the tool ever surfacing key material.
    """
    try:
        with open(path, "rb") as handle:
            data = plistlib.load(handle)
    except Exception as exc:
        return PairingInfo(path=path, error=str(exc))

    if not isinstance(data, dict):
        return PairingInfo(path=path, error="not a plist dictionary")

    info = PairingInfo(path=path)
    info.udid = str(data.get("UDID", "") or "")
    info.host_id = str(data.get("HostID", "") or "")
    info.system_buid = str(data.get("SystemBUID", "") or "")
    info.has_certificates = any(
        k in data for k in ("HostCertificate", "DeviceCertificate", "RootCertificate")
    )
    info.has_private_keys = any(_is_secret(k) for k in data)
    info.safe_keys = tuple(k for k in sorted(data) if not _is_secret(k))
    return info


def export_pairing_record(src: str, dst: str) -> str:
    """Copy a pairing record to ``dst`` (intended extension
    ``.mobiledevicepairing``). Returns the destination path."""
    if not os.path.isfile(src):
        raise FileNotFoundError(src)
    shutil.copyfile(src, dst)
    return dst


@dataclass
class Prereq:
    name: str
    ok: bool
    detail: str


def check_prerequisites(tools: ToolRegistry) -> List[Prereq]:
    """Report the Windows-side prerequisites for StikDebug pairing."""
    results: List[Prereq] = []

    lockdown = default_lockdown_dir()
    records = list_pairing_records(lockdown)
    results.append(
        Prereq(
            "Apple Lockdown folder",
            os.path.isdir(lockdown),
            f"{lockdown} — {len(records)} pairing record(s)"
            if os.path.isdir(lockdown)
            else f"{lockdown} not found; install Apple Devices / iTunes drivers",
        )
    )

    pair_tool = tools.resolve("idevicepair")
    results.append(
        Prereq(
            "idevicepair",
            pair_tool is not None,
            pair_tool or "not found — needed to create a pairing record",
        )
    )

    iproxy_tool = tools.resolve("iproxy")
    results.append(
        Prereq(
            "iproxy (usbmux tunnel)",
            iproxy_tool is not None,
            iproxy_tool or "not found — needed for USB tunnelling",
        )
    )

    results.append(
        Prereq(
            "iOS target",
            True,
            "StikDebug + LocalDevVPN require iOS/iPadOS 17.4 or newer on the device",
        )
    )
    return results


GUIDANCE = """\
StikDebug (JIT) — preparation steps

The PC prepares a pairing file; JIT itself is enabled on the device by StikDebug
together with the LocalDevVPN tunnel. This tool does not and cannot trigger JIT
over USB with one click.

1. Install the Apple USB stack on Windows (Apple Devices from the Microsoft
   Store, or iTunes) so Windows creates a lockdown pairing record.
2. Connect the device, unlock it, and tap "Trust this computer".
3. Create/validate the pairing record:  idevicepair pair
4. Find the record under %ProgramData%\\Apple\\Lockdown (one .plist per UDID)
   using the list below, and Inspect it to confirm the UDID matches your device.
5. Export it as a .mobiledevicepairing file and transfer it to the device
   (AirDrop, Files, or the StikDebug import flow).
6. On the device (iOS 17.4+): install StikDebug and LocalDevVPN, import the
   pairing file, enable the VPN, then use StikDebug to enable JIT for your app.

The pairing file contains your host's private key. Treat it like a credential:
do not share it and delete exported copies when you are done.
"""
