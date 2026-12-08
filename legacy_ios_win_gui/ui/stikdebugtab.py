"""StikDebug (JIT) tab: Windows-side preparation only.

Checks prerequisites, lists and inspects lockdown pairing records (without ever
revealing private keys), and exports a record as a ``.mobiledevicepairing``
file. It never fakes a one-click JIT trigger — the guidance panel explains the
on-device StikDebug + LocalDevVPN steps for iOS 17.4+.
"""

from __future__ import annotations

import os
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

from ..backend import stikdebug
from ..backend.process import SYSTEM, LogLine
from ..backend.tools import ToolRegistry


class StikDebugTab(ttk.Frame):
    def __init__(self, master, tools: ToolRegistry, log, **kw) -> None:
        super().__init__(master, **kw)
        self._tools = tools
        self._log = log
        self._dir = stikdebug.default_lockdown_dir()
        self._build()
        self.refresh_records()

    def _build(self) -> None:
        # Prerequisites ----------------------------------------------------
        prereq = ttk.LabelFrame(self, text="Prerequisites")
        prereq.pack(fill=tk.X, padx=6, pady=(6, 3))
        ttk.Button(prereq, text="Check prerequisites",
                   command=self.check_prereqs).pack(anchor="w", padx=6, pady=4)
        self._prereq_host = ttk.Frame(prereq)
        self._prereq_host.pack(fill=tk.X, padx=6, pady=(0, 6))

        # Pairing records --------------------------------------------------
        pairing = ttk.LabelFrame(self, text="Pairing records")
        pairing.pack(fill=tk.BOTH, expand=True, padx=6, pady=3)

        bar = ttk.Frame(pairing)
        bar.pack(fill=tk.X, padx=6, pady=4)
        self._dir_var = tk.StringVar(value=self._dir)
        ttk.Entry(bar, textvariable=self._dir_var).pack(
            side=tk.LEFT, fill=tk.X, expand=True)
        ttk.Button(bar, text="Browse…", command=self._browse_dir).pack(side=tk.LEFT, padx=4)
        ttk.Button(bar, text="Rescan", command=self.refresh_records).pack(side=tk.LEFT)

        body = ttk.Frame(pairing)
        body.pack(fill=tk.BOTH, expand=True, padx=6, pady=(0, 6))
        self._records = tk.Listbox(body, height=5, exportselection=False)
        self._records.pack(side=tk.LEFT, fill=tk.BOTH, expand=True)
        actions = ttk.Frame(body)
        actions.pack(side=tk.LEFT, fill=tk.Y, padx=(6, 0))
        ttk.Button(actions, text="Inspect", command=self.inspect_selected).pack(fill=tk.X)
        ttk.Button(actions, text="Export…", command=self.export_selected).pack(fill=tk.X, pady=4)

        # Guidance ---------------------------------------------------------
        guide = ttk.LabelFrame(self, text="On-device workflow (iOS 17.4+)")
        guide.pack(fill=tk.BOTH, expand=True, padx=6, pady=(3, 6))
        text = tk.Text(guide, height=12, wrap=tk.WORD, font=("Segoe UI", 9))
        text.insert("1.0", stikdebug.GUIDANCE)
        text.configure(state=tk.DISABLED, background="#f6f6f6")
        text.pack(fill=tk.BOTH, expand=True, padx=6, pady=6)

    # ---- prerequisites --------------------------------------------------
    def check_prereqs(self) -> None:
        for child in self._prereq_host.winfo_children():
            child.destroy()
        for item in stikdebug.check_prerequisites(self._tools):
            row = ttk.Frame(self._prereq_host)
            row.pack(fill=tk.X, anchor="w")
            mark = "✓" if item.ok else "✗"
            colour = "#2e7d32" if item.ok else "#b00020"
            tk.Label(row, text=mark, foreground=colour, width=2).pack(side=tk.LEFT)
            ttk.Label(row, text=item.name, width=22).pack(side=tk.LEFT)
            ttk.Label(row, text=item.detail, foreground="#555").pack(side=tk.LEFT)

    # ---- records --------------------------------------------------------
    def _browse_dir(self) -> None:
        chosen = filedialog.askdirectory(title="Pairing-record folder")
        if chosen:
            self._dir_var.set(chosen)
            self.refresh_records()

    def refresh_records(self) -> None:
        self._dir = self._dir_var.get()
        self._records.delete(0, tk.END)
        for path in stikdebug.list_pairing_records(self._dir):
            self._records.insert(tk.END, os.path.basename(path))

    def _selected_path(self):
        sel = self._records.curselection()
        if not sel:
            return None
        return os.path.join(self._dir, self._records.get(sel[0]))

    def inspect_selected(self) -> None:
        path = self._selected_path()
        if not path:
            messagebox.showinfo("Inspect", "Select a pairing record first.")
            return
        info = stikdebug.inspect_pairing_record(path)
        self._log.append(LogLine(SYSTEM, f"[pairing] {path}"))
        if info.error:
            self._log.append(LogLine(SYSTEM, f"[pairing] error: {info.error}"))
            return
        self._log.append(LogLine(SYSTEM, f"[pairing] UDID={info.udid or '—'} "
                                         f"HostID={info.host_id or '—'} "
                                         f"SystemBUID={info.system_buid or '—'}"))
        self._log.append(LogLine(SYSTEM, f"[pairing] certificates={info.has_certificates} "
                                         f"private_keys={info.has_private_keys} "
                                         f"(keys never shown)"))
        self._log.append(LogLine(SYSTEM, "[pairing] non-secret keys: "
                                         + ", ".join(info.safe_keys)))

    def export_selected(self) -> None:
        path = self._selected_path()
        if not path:
            messagebox.showinfo("Export", "Select a pairing record first.")
            return
        if not messagebox.askyesno(
            "Export pairing file",
            "The exported file contains your host's private key. Treat it like a "
            "credential: do not share it and delete it when done.\n\nExport now?",
        ):
            return
        dst = filedialog.asksaveasfilename(
            title="Export pairing file",
            defaultextension=".mobiledevicepairing",
            initialfile=os.path.splitext(os.path.basename(path))[0] + ".mobiledevicepairing",
            filetypes=[("Pairing file", "*.mobiledevicepairing"), ("All files", "*.*")],
        )
        if not dst:
            return
        try:
            stikdebug.export_pairing_record(path, dst)
        except OSError as exc:
            messagebox.showerror("Export failed", str(exc))
            return
        self._log.append(LogLine(SYSTEM, f"[pairing] exported → {dst}"))
        messagebox.showinfo("Exported", f"Wrote {dst}")
