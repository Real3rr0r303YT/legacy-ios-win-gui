"""Tools & Environment tab: an honest table of which external tools are present
on this Windows machine, where they resolved, and whether a native Windows build
is feasible or a bridge (MSYS2/MinGW/WSL2) is needed."""

from __future__ import annotations

import tkinter as tk
from tkinter import ttk

from ..backend.tools import ToolRegistry


class ToolsTab(ttk.Frame):
    _COLS = ("present", "native", "path", "description")

    def __init__(self, master, tools: ToolRegistry, **kw) -> None:
        super().__init__(master, **kw)
        self._tools = tools
        self._build()
        self.rescan()

    def _build(self) -> None:
        top = ttk.Frame(self)
        top.pack(fill=tk.X, padx=6, pady=6)
        ttk.Label(top, text="External tools Legacy-iOS-Kit orchestrates. "
                            "No Windows binaries ship upstream; bundle builds in a "
                            "tools/ folder or put them on PATH.",
                  wraplength=640, foreground="#444").pack(side=tk.LEFT)
        ttk.Button(top, text="Rescan", command=self.rescan).pack(side=tk.RIGHT)

        tree = ttk.Treeview(self, columns=self._COLS, show="tree headings", height=14)
        tree.heading("#0", text="Tool")
        tree.column("#0", width=140, anchor="w")
        tree.heading("present", text="Present")
        tree.column("present", width=70, anchor="center")
        tree.heading("native", text="Native Win")
        tree.column("native", width=80, anchor="center")
        tree.heading("path", text="Resolved path")
        tree.column("path", width=260, anchor="w")
        tree.heading("description", text="Role")
        tree.column("description", width=320, anchor="w")
        tree.tag_configure("missing", foreground="#b00020")
        tree.tag_configure("found", foreground="#2e7d32")
        tree.pack(fill=tk.BOTH, expand=True, padx=6, pady=(0, 6))
        self._tree = tree

    def rescan(self) -> None:
        self._tree.delete(*self._tree.get_children())
        for spec in self._tools.all():
            path = self._tools.resolve(spec.key)
            present = path is not None
            self._tree.insert(
                "", tk.END, text=spec.exe,
                values=(
                    "yes" if present else "no",
                    "yes" if spec.native_windows else "bridge",
                    path or "—",
                    spec.description,
                ),
                tags=("found" if present else "missing",),
            )
