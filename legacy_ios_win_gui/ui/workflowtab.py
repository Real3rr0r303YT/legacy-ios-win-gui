"""Workflow selection and execution tab.

Picks a workflow, lists its steps, and runs a step through the shared
``ProcessRunner`` (one at a time). Destructive steps open a typed-confirmation
dialog that demands the exact phrase before the command runs; manual steps show
their on-device instructions and run nothing. Button enable/disable is driven
from the app's pump (``sync_running``) so no Tk call ever crosses a thread.
"""

from __future__ import annotations

import tkinter as tk
from tkinter import filedialog, messagebox, ttk

from ..backend.device import DeviceState
from ..backend.process import SYSTEM, LogLine, ProcessRunner
from ..backend.tools import ToolRegistry
from ..backend.workflows import CONFIRM_PHRASE, WORKFLOWS, Step, build_command


class WorkflowTab(ttk.Frame):
    def __init__(self, master, runner: ProcessRunner, tools: ToolRegistry, log, **kw) -> None:
        super().__init__(master, **kw)
        self._runner = runner
        self._tools = tools
        self._log = log
        self._state: DeviceState | None = None
        self._run_buttons: list[ttk.Button] = []
        self._build()
        self._show_workflow(0)

    # ---- construction ---------------------------------------------------
    def _build(self) -> None:
        paned = ttk.Panedwindow(self, orient=tk.HORIZONTAL)
        paned.pack(fill=tk.BOTH, expand=True, padx=6, pady=6)

        left = ttk.Frame(paned)
        self._list = tk.Listbox(left, exportselection=False, height=12)
        for wf in WORKFLOWS:
            self._list.insert(tk.END, wf.name)
        self._list.pack(fill=tk.BOTH, expand=True)
        self._list.bind("<<ListboxSelect>>", self._on_select)
        paned.add(left, weight=1)

        right = ttk.Frame(paned)
        self._title = ttk.Label(right, font=("Segoe UI", 12, "bold"))
        self._title.pack(anchor="w")
        self._summary = ttk.Label(right, wraplength=520, foreground="#444")
        self._summary.pack(anchor="w", pady=(2, 0))
        self._scope = ttk.Label(right, foreground="#666")
        self._scope.pack(anchor="w", pady=(0, 8))

        self._steps_host = ttk.Frame(right)
        self._steps_host.pack(fill=tk.BOTH, expand=True)

        footer = ttk.Frame(right)
        footer.pack(fill=tk.X, pady=(8, 0))
        self._cancel = ttk.Button(footer, text="Cancel running step",
                                  command=self._runner.cancel, state=tk.DISABLED)
        self._cancel.pack(side=tk.LEFT)
        self._running_lbl = ttk.Label(footer, text="", foreground="#1565c0")
        self._running_lbl.pack(side=tk.LEFT, padx=8)
        paned.add(right, weight=3)

    # ---- external hooks -------------------------------------------------
    def set_device_state(self, state: DeviceState) -> None:
        self._state = state

    def sync_running(self) -> None:
        """Called from the app pump: reflect runner state in the buttons."""
        running = self._runner.running
        for btn in self._run_buttons:
            btn.configure(state=(tk.DISABLED if running else tk.NORMAL))
        self._cancel.configure(state=(tk.NORMAL if running else tk.DISABLED))
        self._running_lbl.configure(text="running…" if running else "")

    # ---- selection ------------------------------------------------------
    def _on_select(self, _event=None) -> None:
        sel = self._list.curselection()
        if sel:
            self._show_workflow(sel[0])

    def _show_workflow(self, index: int) -> None:
        wf = WORKFLOWS[index]
        self._title.configure(text=wf.name)
        self._summary.configure(text=wf.summary)
        self._scope.configure(text="Applies to: " + wf.device_scope)
        for child in self._steps_host.winfo_children():
            child.destroy()
        self._run_buttons = []
        for step in wf.steps:
            self._build_step_row(step)
        self.sync_running()

    def _build_step_row(self, step: Step) -> None:
        row = ttk.Frame(self._steps_host, relief=tk.GROOVE, borderwidth=1)
        row.pack(fill=tk.X, pady=3, padx=1)

        header = ttk.Frame(row)
        header.pack(fill=tk.X, padx=6, pady=(4, 0))
        ttk.Label(header, text=step.title, font=("Segoe UI", 10, "bold")).pack(side=tk.LEFT)
        if step.destructive:
            tk.Label(header, text="DESTRUCTIVE", foreground="white",
                     background="#b00020", padx=4).pack(side=tk.LEFT, padx=6)
        elif step.manual:
            tk.Label(header, text="MANUAL", foreground="white",
                     background="#ef6c00", padx=4).pack(side=tk.LEFT, padx=6)

        btn = ttk.Button(header, text="Run",
                         command=lambda s=step: self._run_step(s))
        btn.pack(side=tk.RIGHT)
        self._run_buttons.append(btn)

        ttk.Label(row, text=step.description, wraplength=480,
                  foreground="#555").pack(anchor="w", padx=6, pady=(0, 6))

    # ---- running --------------------------------------------------------
    def _params_for(self, step: Step) -> dict:
        params: dict = {}
        state = self._state
        if state is not None:
            if getattr(state, "udid", ""):
                params["UDID"] = state.udid
            if state.ecid:
                params["ECID"] = state.ecid
            if state.model:
                params["PRODUCT"] = state.model
        if "%IPSW%" in step.args:
            path = filedialog.askopenfilename(
                title="Select IPSW",
                filetypes=[("IPSW files", "*.ipsw"), ("All files", "*.*")],
            )
            if path:
                params["IPSW"] = path
        return params

    def _run_step(self, step: Step) -> None:
        if self._runner.running:
            messagebox.showinfo("Busy", "A step is already running.")
            return
        if step.manual:
            messagebox.showinfo(step.title, step.description)
            self._log.append(LogLine(SYSTEM, f"[manual] {step.title}: {step.description}"))
            return

        cmd, reason = build_command(step, self._tools, self._params_for(step))
        if cmd is None:
            self._log.append(LogLine(SYSTEM, f"[cannot run] {step.title}: {reason}"))
            messagebox.showwarning("Cannot run step", reason)
            return
        if step.destructive and not self._confirm_destructive(step, cmd):
            return
        self._runner.start(cmd)
        self.sync_running()

    def _confirm_destructive(self, step: Step, cmd: list) -> bool:
        dialog = tk.Toplevel(self)
        dialog.title("Confirm destructive action")
        dialog.transient(self.winfo_toplevel())
        dialog.resizable(False, False)
        dialog.grab_set()

        wrap = ttk.Frame(dialog, padding=14)
        wrap.pack(fill=tk.BOTH, expand=True)
        tk.Label(wrap, text="⚠ This will destroy data and cannot be undone.",
                 foreground="#b00020", font=("Segoe UI", 10, "bold")).pack(anchor="w")
        ttk.Label(wrap, text=step.title, font=("Segoe UI", 10, "bold")).pack(anchor="w", pady=(6, 0))
        ttk.Label(wrap, text=step.description, wraplength=420,
                  foreground="#444").pack(anchor="w")
        cmd_box = tk.Text(wrap, height=2, width=56, wrap=tk.WORD)
        cmd_box.insert("1.0", " ".join(cmd))
        cmd_box.configure(state=tk.DISABLED, background="#f0f0f0")
        cmd_box.pack(fill=tk.X, pady=8)
        ttk.Label(wrap, text=f'Type exactly  "{CONFIRM_PHRASE}"  to proceed:').pack(anchor="w")

        entry_var = tk.StringVar()
        entry = ttk.Entry(wrap, textvariable=entry_var, width=40)
        entry.pack(fill=tk.X, pady=(2, 10))
        entry.focus_set()

        result = {"ok": False}
        btns = ttk.Frame(wrap)
        btns.pack(fill=tk.X)
        proceed = ttk.Button(btns, text="Proceed", state=tk.DISABLED)
        proceed.pack(side=tk.RIGHT)
        ttk.Button(btns, text="Cancel", command=dialog.destroy).pack(side=tk.RIGHT, padx=6)

        def _check(*_):
            proceed.configure(
                state=(tk.NORMAL if entry_var.get() == CONFIRM_PHRASE else tk.DISABLED)
            )

        def _ok():
            result["ok"] = True
            dialog.destroy()

        entry_var.trace_add("write", _check)
        proceed.configure(command=_ok)
        dialog.wait_window()
        return result["ok"]
