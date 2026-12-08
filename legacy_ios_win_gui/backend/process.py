"""Non-blocking external-process execution.

``ProcessRunner`` launches a command on worker threads and streams every
stdout/stderr line into a thread-safe queue. The UI drains that queue from the
Tk main loop; this module never imports tkinter, so a slow or hung child
process can never freeze the interface.
"""

from __future__ import annotations

import os
import queue
import subprocess
import threading
from dataclasses import dataclass
from typing import Callable, Optional, Sequence

# Stream labels used by LogLine and by the log console's per-stream colouring.
STDOUT = "stdout"
STDERR = "stderr"
SYSTEM = "system"


@dataclass
class LogLine:
    """One line of output. ``stream`` is :data:`STDOUT`, :data:`STDERR` or
    :data:`SYSTEM` (runner-generated bookkeeping)."""

    stream: str
    text: str


def _creationflags() -> int:
    """Suppress the console window that Popen would otherwise flash on Windows."""
    if os.name == "nt":
        return getattr(subprocess, "CREATE_NO_WINDOW", 0)
    return 0


class ProcessRunner:
    """Run one external command at a time, streaming its output to ``output``.

    Thread-safety: ``start``/``cancel`` are called from the UI thread; the child
    is read on dedicated daemon threads; ``output`` is a ``queue.Queue`` the UI
    polls. ``on_done`` (if given) is invoked on the worker thread with the exit
    code — the UI must marshal any widget work back onto the main loop itself.
    """

    def __init__(self) -> None:
        self.output: "queue.Queue[LogLine]" = queue.Queue()
        self.returncode: Optional[int] = None
        self._proc: Optional[subprocess.Popen] = None
        self._thread: Optional[threading.Thread] = None
        self._lock = threading.Lock()
        self._on_done: Optional[Callable[[int], None]] = None

    @property
    def running(self) -> bool:
        with self._lock:
            return self._proc is not None and self._proc.poll() is None

    def start(
        self,
        cmd: Sequence[str],
        cwd: Optional[str] = None,
        env: Optional[dict] = None,
        on_done: Optional[Callable[[int], None]] = None,
    ) -> None:
        if self.running:
            raise RuntimeError("a process is already running")
        if not cmd:
            raise ValueError("empty command")
        self._on_done = on_done
        self.returncode = None
        self._thread = threading.Thread(
            target=self._run, args=(list(cmd), cwd, env), daemon=True
        )
        self._thread.start()

    def _finish(self, rc: int) -> None:
        self.returncode = rc
        with self._lock:
            self._proc = None
        if self._on_done is not None:
            self._on_done(rc)

    def _run(self, cmd, cwd, env) -> None:
        self.output.put(LogLine(SYSTEM, "$ " + " ".join(cmd)))
        try:
            proc = subprocess.Popen(
                cmd,
                cwd=cwd,
                env=env,
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                stdin=subprocess.DEVNULL,
                text=True,
                bufsize=1,
                encoding="utf-8",
                errors="replace",
                creationflags=_creationflags(),
            )
        except FileNotFoundError:
            self.output.put(LogLine(STDERR, f"executable not found: {cmd[0]}"))
            self.output.put(LogLine(SYSTEM, "[process exited with code 127]"))
            self._finish(127)
            return
        except OSError as exc:
            self.output.put(LogLine(STDERR, f"failed to launch {cmd[0]}: {exc}"))
            self.output.put(LogLine(SYSTEM, "[process exited with code 126]"))
            self._finish(126)
            return

        with self._lock:
            self._proc = proc

        readers = []
        for name, pipe in ((STDOUT, proc.stdout), (STDERR, proc.stderr)):
            t = threading.Thread(target=self._pump, args=(name, pipe), daemon=True)
            t.start()
            readers.append(t)
        for t in readers:
            t.join()

        rc = proc.wait()
        self.output.put(LogLine(SYSTEM, f"[process exited with code {rc}]"))
        self._finish(rc)

    def _pump(self, name: str, pipe) -> None:
        try:
            for line in iter(pipe.readline, ""):
                self.output.put(LogLine(name, line.rstrip("\r\n")))
        finally:
            try:
                pipe.close()
            except Exception:
                pass

    def cancel(self) -> None:
        with self._lock:
            proc = self._proc
        if proc is None:
            return
        self.output.put(LogLine(SYSTEM, "[cancelling…]"))
        try:
            proc.terminate()
        except Exception as exc:  # already gone / race on exit
            self.output.put(LogLine(SYSTEM, f"[cancel failed: {exc}]"))


def run_capture(cmd: Sequence[str], timeout: float = 5.0) -> str:
    """Run a short command and return its combined stdout+stderr as text.

    For quick, bounded probes (``irecovery -q``, ``ideviceinfo``) where streaming
    is overkill. Never raises for a non-zero exit or a missing binary — returns
    whatever text was produced (possibly empty), so callers stay simple.
    """
    try:
        proc = subprocess.run(
            list(cmd),
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            stdin=subprocess.DEVNULL,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=timeout,
            creationflags=_creationflags(),
        )
        return proc.stdout or ""
    except (FileNotFoundError, OSError, subprocess.TimeoutExpired):
        return ""
