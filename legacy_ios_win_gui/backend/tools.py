"""Discovery and classification of the external command-line tools that
Legacy-iOS-Kit orchestrates.

Legacy-iOS-Kit ships prebuilt Linux and macOS binaries under ``bin/`` and ships
*no* Windows binaries. This registry therefore resolves each tool from a
bundled ``tools/`` directory first, then from ``PATH``, and reports honestly
when a tool is absent. ``native_windows`` records whether a real native Windows
build of the tool commonly exists (true for most of libimobiledevice /
libirecovery) or whether the tool is effectively Linux/macOS-only and needs a
bridge such as MSYS2/MinGW or WSL2 (false — e.g. idevicerestore, futurerestore,
gaster, ipwndfu).
"""

from __future__ import annotations

import os
import shutil
from dataclasses import dataclass
from typing import List, Optional


@dataclass(frozen=True)
class ToolSpec:
    key: str
    exe: str
    description: str
    native_windows: bool


# The command-line tools restore.sh calls, with a Windows-feasibility verdict.
KNOWN_TOOLS: List[ToolSpec] = [
    ToolSpec("irecovery", "irecovery",
             "Talk to devices in Recovery/DFU; send iBSS/iBEC (libirecovery)", True),
    ToolSpec("ideviceinfo", "ideviceinfo",
             "Read device info over USB in Normal mode (libimobiledevice)", True),
    ToolSpec("ideviceenterrecovery", "ideviceenterrecovery",
             "Send a Normal-mode device into Recovery", True),
    ToolSpec("idevicebackup2", "idevicebackup2",
             "Backup / restore / erase user data", True),
    ToolSpec("idevicepair", "idevicepair",
             "Create / validate a lockdown pairing record", True),
    ToolSpec("iproxy", "iproxy",
             "TCP-over-USB tunnel via usbmuxd", True),
    ToolSpec("tsschecker", "tsschecker",
             "Query signing status / save SHSH blobs", True),
    ToolSpec("idevicerestore", "idevicerestore",
             "Restore / update / erase firmware (needs a bridge on Windows)", False),
    ToolSpec("futurerestore", "futurerestore",
             "SHSH-based tethered/untethered restore (bridge on Windows)", False),
    ToolSpec("gaster", "gaster",
             "checkm8 exploit, A7–A11 (bridge on Windows)", False),
    ToolSpec("ipwndfu", "ipwndfu",
             "checkm8 / limera1n exploit, Python (bridge on Windows)", False),
    ToolSpec("img4tool", "img4tool",
             "Inspect / build IMG4 images (bridge on Windows)", False),
    ToolSpec("pzb", "pzb",
             "Partial-zip download of IPSW components (bridge on Windows)", False),
]


class ToolRegistry:
    """Resolve tool executables from a bundled directory, then from ``PATH``."""

    def __init__(self, bundled_dir: Optional[str] = None) -> None:
        self.bundled_dir = bundled_dir
        self._specs = {t.key: t for t in KNOWN_TOOLS}

    def all(self) -> List[ToolSpec]:
        return list(KNOWN_TOOLS)

    def spec(self, key: str) -> ToolSpec:
        return self._specs[key]

    def _candidate_names(self, spec: ToolSpec) -> List[str]:
        if os.name == "nt":
            return [spec.exe + ".exe", spec.exe]
        return [spec.exe]

    def resolve(self, key: str) -> Optional[str]:
        """Return the absolute path of the tool, or ``None`` if not found."""
        spec = self._specs.get(key)
        if spec is None:
            return None
        names = self._candidate_names(spec)
        if self.bundled_dir and os.path.isdir(self.bundled_dir):
            for name in names:
                path = os.path.join(self.bundled_dir, name)
                if os.path.isfile(path):
                    return path
        for name in names:
            found = shutil.which(name)
            if found:
                return found
        return None

    def present(self, key: str) -> bool:
        return self.resolve(key) is not None
