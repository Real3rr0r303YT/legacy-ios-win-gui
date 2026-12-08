"""Application shell: assembles the device panel, tabbed workflows, and the
shared live log console, and runs the single ``after()`` pump that marshals
backend queue data onto the Tk main loop.
"""

from __future__ import annotations

import os
import queue
import tkinter as tk
from tkinter import ttk

from . import __version__
from .backend.device import DevicePoller
from .backend.process import ProcessRunner
from .backend.tools import ToolRegistry
from .ui.devicepanel import DevicePanel
from .ui.logconsole import LogConsole
from .ui.stikdebugtab import StikDebugTab
from .ui.toolstab import ToolsTab
from .ui.workflowtab import WorkflowTab

PUMP_MS = 120


def _bundled_tools_dir() -> str:
    # <repo>/tools, sitting next to the package directory.
    return os.path.join(os.path.dirname(os.path.dirname(__file__)), "tools")


class App(ttk.Frame):
    def __init__(self, master: tk.Tk) -> None:
        super().__init__(master)
        self.pack(fill=tk.BOTH, expand=True)

        self.tools = ToolRegistry(bundled_dir=_bundled_tools_dir())
        self.runner = ProcessRunner()
        self.poller = DevicePoller(self.tools, interval=2.0)

        self.device_panel = DevicePanel(
            self, on_refresh=self.poller.refresh_now,
            on_toggle_auto=self._toggle_auto,
        )
        self.device_panel.pack(side=tk.TOP, fill=tk.X, padx=6, pady=6)

        paned = ttk.Panedwindow(self, orient=tk.VERTICAL)
        paned.pack(fill=tk.BOTH, expand=True, padx=6, pady=(0, 6))

        notebook = ttk.Notebook(paned)
        self.log = LogConsole(paned)

        self.workflow_tab = WorkflowTab(notebook, self.runner, self.tools, self.log)
        self.stik_tab = StikDebugTab(notebook, self.tools, self.log)
        self.tools_tab = ToolsTab(notebook, self.tools)
        notebook.add(self.workflow_tab, text="Workflows")
        notebook.add(self.stik_tab, text="StikDebug (JIT)")
        notebook.add(self.tools_tab, text="Tools & Environment")

        paned.add(notebook, weight=3)
        paned.add(self.log, weight=2)

        self.poller.start()
        self.after(PUMP_MS, self._pump)
        master.protocol("WM_DELETE_WINDOW", self._on_close)

    def _toggle_auto(self, enabled: bool) -> None:
        if enabled:
            self.poller.start()
        else:
            self.poller.stop()

    def _pump(self) -> None:
        # Drain process output.
        try:
            while True:
                self.log.append(self.runner.output.get_nowait())
        except queue.Empty:
            pass

        # Collapse any backlog of device snapshots to the most recent one.
        latest = None
        try:
            while True:
                latest = self.poller.updates.get_nowait()
        except queue.Empty:
            pass
        if latest is not None:
            self.device_panel.update_state(latest)
            self.workflow_tab.set_device_state(latest)

        self.workflow_tab.sync_running()
        self.after(PUMP_MS, self._pump)

    def _on_close(self) -> None:
        self.poller.stop()
        if self.runner.running:
            self.runner.cancel()
        self.winfo_toplevel().destroy()


def main() -> None:
    root = tk.Tk()
    root.title(f"Legacy iOS Kit — Windows GUI  v{__version__}")
    root.geometry("860x680")
    root.minsize(720, 560)
    try:
        ttk.Style().theme_use("vista")
    except tk.TclError:
        pass
    App(root)
    root.mainloop()


if __name__ == "__main__":
    main()
