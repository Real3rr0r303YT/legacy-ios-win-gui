"""A live log console: streamed append, per-stream colouring, substring filter,
copy and save.

The widget keeps every :class:`LogLine` in ``_buffer`` so the filter can
re-render without losing history. While no filter is active, new lines are
inserted incrementally (cheap); changing the filter re-renders from the buffer.
"""

from __future__ import annotations

import tkinter as tk
from tkinter import filedialog, ttk
from typing import List

from ..backend.process import LogLine, STDERR, STDOUT, SYSTEM

_STREAM_COLOURS = {
    STDOUT: "#1a1a1a",
    STDERR: "#b00020",
    SYSTEM: "#2962a8",
}


class LogConsole(ttk.Frame):
    def __init__(self, master, **kw) -> None:
        super().__init__(master, **kw)
        self._buffer: List[LogLine] = []
        self._show = {STDOUT: tk.BooleanVar(value=True),
                      STDERR: tk.BooleanVar(value=True),
                      SYSTEM: tk.BooleanVar(value=True)}
        self._filter = tk.StringVar()
        self._autoscroll = tk.BooleanVar(value=True)
        self._build()

    # ---- construction ---------------------------------------------------
    def _build(self) -> None:
        bar = ttk.Frame(self)
        bar.pack(side=tk.TOP, fill=tk.X, padx=4, pady=(4, 0))

        ttk.Label(bar, text="Filter:").pack(side=tk.LEFT)
        entry = ttk.Entry(bar, textvariable=self._filter, width=24)
        entry.pack(side=tk.LEFT, padx=(2, 8))
        self._filter.trace_add("write", lambda *_: self._render())

        for stream, label in ((STDOUT, "stdout"), (STDERR, "stderr"), (SYSTEM, "system")):
            ttk.Checkbutton(bar, text=label, variable=self._show[stream],
                            command=self._render).pack(side=tk.LEFT)

        ttk.Checkbutton(bar, text="autoscroll",
                        variable=self._autoscroll).pack(side=tk.LEFT, padx=(8, 0))

        ttk.Button(bar, text="Copy", command=self.copy_visible).pack(side=tk.RIGHT)
        ttk.Button(bar, text="Save…", command=self.save_visible).pack(side=tk.RIGHT, padx=4)
        ttk.Button(bar, text="Clear", command=self.clear).pack(side=tk.RIGHT)

        body = ttk.Frame(self)
        body.pack(side=tk.TOP, fill=tk.BOTH, expand=True, padx=4, pady=4)
        self._text = tk.Text(body, height=12, wrap=tk.NONE, state=tk.DISABLED,
                             font=("Consolas", 9), background="#f6f6f6")
        yscroll = ttk.Scrollbar(body, orient=tk.VERTICAL, command=self._text.yview)
        xscroll = ttk.Scrollbar(body, orient=tk.HORIZONTAL, command=self._text.xview)
        self._text.configure(yscrollcommand=yscroll.set, xscrollcommand=xscroll.set)
        self._text.grid(row=0, column=0, sticky="nsew")
        yscroll.grid(row=0, column=1, sticky="ns")
        xscroll.grid(row=1, column=0, sticky="ew")
        body.rowconfigure(0, weight=1)
        body.columnconfigure(0, weight=1)

        for stream, colour in _STREAM_COLOURS.items():
            self._text.tag_configure(stream, foreground=colour)

    # ---- data -----------------------------------------------------------
    def append(self, line: LogLine) -> None:
        self._buffer.append(line)
        if self._matches(line):
            self._insert(line)

    def clear(self) -> None:
        self._buffer.clear()
        self._text.configure(state=tk.NORMAL)
        self._text.delete("1.0", tk.END)
        self._text.configure(state=tk.DISABLED)

    # ---- filtering / rendering -----------------------------------------
    def _matches(self, line: LogLine) -> bool:
        if not self._show.get(line.stream, tk.BooleanVar(value=True)).get():
            return False
        needle = self._filter.get().strip().lower()
        return needle in line.text.lower() if needle else True

    def _insert(self, line: LogLine) -> None:
        self._text.configure(state=tk.NORMAL)
        self._text.insert(tk.END, line.text + "\n", (line.stream,))
        self._text.configure(state=tk.DISABLED)
        if self._autoscroll.get():
            self._text.see(tk.END)

    def _render(self) -> None:
        self._text.configure(state=tk.NORMAL)
        self._text.delete("1.0", tk.END)
        for line in self._buffer:
            if self._matches(line):
                self._text.insert(tk.END, line.text + "\n", (line.stream,))
        self._text.configure(state=tk.DISABLED)
        if self._autoscroll.get():
            self._text.see(tk.END)

    def _visible_text(self) -> str:
        return "\n".join(line.text for line in self._buffer if self._matches(line))

    # ---- actions --------------------------------------------------------
    def copy_visible(self) -> None:
        text = self._visible_text()
        self.clipboard_clear()
        self.clipboard_append(text)

    def save_visible(self) -> None:
        path = filedialog.asksaveasfilename(
            title="Save log",
            defaultextension=".log",
            filetypes=[("Log files", "*.log"), ("Text files", "*.txt"), ("All files", "*.*")],
        )
        if not path:
            return
        with open(path, "w", encoding="utf-8") as handle:
            handle.write(self._visible_text() + "\n")
