"""Device status panel: a coloured mode badge plus the identifiers read from the
attached device, updated from :class:`DeviceState` snapshots."""

from __future__ import annotations

import tkinter as tk
from tkinter import ttk

from ..backend.device import (
    DISCONNECTED, DFU, NORMAL, PWNDFU, RECOVERY, DeviceState,
)

_MODE_COLOURS = {
    DISCONNECTED: "#9e9e9e",
    NORMAL: "#2e7d32",
    RECOVERY: "#ef6c00",
    DFU: "#1565c0",
    PWNDFU: "#6a1b9a",
}

_FIELDS = (
    ("model", "Model"),
    ("ios_version", "iOS"),
    ("ecid", "ECID"),
    ("cpid", "CPID"),
    ("serial", "Serial"),
)


class DevicePanel(ttk.LabelFrame):
    def __init__(self, master, on_refresh=None, on_toggle_auto=None, **kw) -> None:
        super().__init__(master, text="Device", **kw)
        self._on_refresh = on_refresh
        self._auto = tk.BooleanVar(value=True)
        self._on_toggle_auto = on_toggle_auto
        self._field_vars = {}
        self._build()

    def _build(self) -> None:
        top = ttk.Frame(self)
        top.pack(side=tk.TOP, fill=tk.X, padx=6, pady=6)

        self._badge = tk.Label(top, text="Disconnected", width=14,
                               font=("Segoe UI", 11, "bold"),
                               foreground="white", background=_MODE_COLOURS[DISCONNECTED])
        self._badge.pack(side=tk.LEFT)

        grid = ttk.Frame(top)
        grid.pack(side=tk.LEFT, padx=12)
        for i, (attr, label) in enumerate(_FIELDS):
            row, col = divmod(i, 3)
            cell = ttk.Frame(grid)
            cell.grid(row=row, column=col, sticky="w", padx=8, pady=1)
            ttk.Label(cell, text=label + ":", width=7).pack(side=tk.LEFT)
            var = tk.StringVar(value="—")
            self._field_vars[attr] = var
            ttk.Label(cell, textvariable=var, font=("Consolas", 9)).pack(side=tk.LEFT)

        controls = ttk.Frame(top)
        controls.pack(side=tk.RIGHT)
        ttk.Checkbutton(controls, text="Auto", variable=self._auto,
                        command=self._toggle_auto).pack(side=tk.RIGHT)
        ttk.Button(controls, text="Refresh",
                   command=lambda: self._on_refresh and self._on_refresh()).pack(side=tk.RIGHT, padx=4)

        self._detail = tk.StringVar(value="")
        ttk.Label(self, textvariable=self._detail, foreground="#555").pack(
            side=tk.TOP, fill=tk.X, padx=6, pady=(0, 6))

    def _toggle_auto(self) -> None:
        if self._on_toggle_auto:
            self._on_toggle_auto(self._auto.get())

    def update_state(self, state: DeviceState) -> None:
        self._badge.configure(
            text=state.mode,
            background=_MODE_COLOURS.get(state.mode, _MODE_COLOURS[DISCONNECTED]),
        )
        for attr, _ in _FIELDS:
            value = getattr(state, attr, "") or "—"
            self._field_vars[attr].set(value)
        if state.error:
            self._detail.set("error: " + state.error)
        elif state.detail:
            self._detail.set(state.detail)
        elif state.pids:
            self._detail.set("USB PIDs: " + ", ".join(state.pids))
        else:
            self._detail.set("No Apple device detected over USB.")
