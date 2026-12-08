"""iOS device detection: USB enumeration plus ``irecovery``/``ideviceinfo``
enrichment, surfaced as a background :class:`DevicePoller`.

Mode detection mirrors Legacy-iOS-Kit's ``device_find_mode``:

* USB product IDs under Apple's vendor id ``05AC`` distinguish Recovery
  (``1281``) from DFU (``1227``/``1222``).
* ``irecovery -q`` returns a ``PWND:`` line when the DFU exploit has landed,
  which promotes DFU to PwnDFU.

The parsing helpers are pure and unit-tested; the poller does the I/O.
"""

from __future__ import annotations

import os
import queue
import re
import threading
from dataclasses import dataclass, field
from typing import Iterable, List, Optional, Set

from .process import run_capture
from .tools import ToolRegistry

APPLE_VID = "05AC"
RECOVERY_PIDS = {"1281"}
DFU_PIDS = {"1227", "1222"}

# Device modes, in rough escalation order.
DISCONNECTED = "Disconnected"
NORMAL = "Normal"
RECOVERY = "Recovery"
DFU = "DFU"
PWNDFU = "PwnDFU"

_PID_RE = re.compile(r"PID_([0-9A-Fa-f]{4})")


@dataclass
class DeviceState:
    mode: str = DISCONNECTED
    pwned: bool = False
    pids: tuple = ()
    udid: str = ""
    serial: str = ""
    cpid: str = ""
    ecid: str = ""
    model: str = ""
    ios_version: str = ""
    detail: str = ""
    error: str = ""


def parse_irecovery_mode(text: str) -> dict:
    """Parse ``irecovery -q`` output (``KEY: value`` lines) into an upper-cased
    dict. Lines without a colon are ignored."""
    info: dict = {}
    for line in text.splitlines():
        if ":" in line:
            key, _, value = line.partition(":")
            info[key.strip().upper()] = value.strip()
    return info


def parse_pids_from_instance_ids(lines: Iterable[str]) -> Set[str]:
    """Extract upper-cased 4-hex-digit PIDs from Windows PnP instance ids such as
    ``USB\\VID_05AC&PID_1281\\...`` (only entries that also carry the Apple VID)."""
    pids: Set[str] = set()
    for line in lines:
        upper = line.upper()
        if "VID_" + APPLE_VID not in upper:
            continue
        for match in _PID_RE.finditer(upper):
            pids.add(match.group(1).upper())
    return pids


def classify_usb_pids(pids: Set[str]) -> str:
    """Map a set of Apple USB PIDs to a device mode. Recovery/DFU are decided by
    PID; any other Apple PID means an attached Normal-mode device; empty means
    disconnected. PwnDFU is only resolvable with ``irecovery`` enrichment."""
    pids = {p.upper() for p in pids}
    if pids & RECOVERY_PIDS:
        return RECOVERY
    if pids & DFU_PIDS:
        return DFU
    if pids:
        return NORMAL
    return DISCONNECTED


def enumerate_apple_pids() -> Set[str]:
    """Best-effort enumeration of attached Apple USB PIDs.

    Uses PowerShell/PnP on Windows and ``lsusb`` elsewhere (so the poller also
    works on a Linux dev box). Returns an empty set on any failure.
    """
    if os.name == "nt":
        out = run_capture(
            [
                "powershell", "-NoProfile", "-NonInteractive", "-Command",
                "Get-PnpDevice -PresentOnly | "
                "Where-Object { $_.InstanceId -like '*VID_05AC*' } | "
                "Select-Object -ExpandProperty InstanceId",
            ],
            timeout=6,
        )
        return parse_pids_from_instance_ids(out.splitlines())
    # POSIX fallback: `lsusb` lines look like "... ID 05ac:1281 Apple ..."
    out = run_capture(["lsusb"], timeout=4)
    pids: Set[str] = set()
    for line in out.splitlines():
        m = re.search(r"05ac:([0-9a-fA-F]{4})", line)
        if m:
            pids.add(m.group(1).upper())
    return pids


class DevicePoller:
    """Poll device state on a background thread, pushing :class:`DeviceState`
    snapshots onto ``updates`` for the UI to drain."""

    def __init__(self, tools: ToolRegistry, interval: float = 2.0) -> None:
        self.tools = tools
        self.interval = interval
        self.updates: "queue.Queue[DeviceState]" = queue.Queue()
        self._stop = threading.Event()
        self._thread: Optional[threading.Thread] = None

    def start(self) -> None:
        if self._thread is not None and self._thread.is_alive():
            return
        self._stop.clear()
        self._thread = threading.Thread(target=self._loop, daemon=True)
        self._thread.start()

    def stop(self) -> None:
        self._stop.set()

    def refresh_now(self) -> None:
        """Push a fresh snapshot immediately (for a manual Refresh button)."""
        self.updates.put(self.poll_once())

    def poll_once(self) -> DeviceState:
        pids = enumerate_apple_pids()
        state = DeviceState(mode=classify_usb_pids(pids), pids=tuple(sorted(pids)))

        if state.mode in (RECOVERY, DFU):
            irec = self.tools.resolve("irecovery")
            if irec:
                info = parse_irecovery_mode(run_capture([irec, "-q"], timeout=5))
                state.cpid = info.get("CPID", "")
                state.ecid = info.get("ECID", "")
                state.serial = info.get("SRNM", info.get("SERIAL", ""))
                model = info.get("PRODUCT") or info.get("MODEL")
                if model:
                    state.model = model
                if "PWND" in info:
                    state.pwned = True
                    if state.mode == DFU:
                        state.mode = PWNDFU
            else:
                state.detail = "irecovery not found — install libirecovery for details"
        elif state.mode == NORMAL:
            info_tool = self.tools.resolve("ideviceinfo")
            if info_tool:
                raw = run_capture([info_tool], timeout=6)
                fields = parse_irecovery_mode(raw)  # same KEY: value shape
                state.model = fields.get("PRODUCTTYPE", state.model)
                state.ios_version = fields.get("PRODUCTVERSION", "")
                state.serial = fields.get("SERIALNUMBER", state.serial)
                state.udid = fields.get("UNIQUEDEVICEID", "")
            else:
                state.detail = (
                    "ideviceinfo not found — install libimobiledevice for details"
                )
        return state

    def _loop(self) -> None:
        while not self._stop.is_set():
            try:
                snapshot = self.poll_once()
            except Exception as exc:  # keep the poller alive on any probe failure
                snapshot = DeviceState(error=str(exc))
            self.updates.put(snapshot)
            if self._stop.wait(self.interval):
                break
