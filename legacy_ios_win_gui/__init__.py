"""legacy-ios-win-gui — a native Windows desktop front-end for the workflows
orchestrated by LukeZGD/Legacy-iOS-Kit.

The package is split into two layers that never import each other's Tk state:

* ``legacy_ios_win_gui.backend`` — process execution, external-tool discovery,
  USB/irecovery device detection, workflow definitions and the StikDebug/JIT
  helpers. Pure logic plus worker threads; it must never touch tkinter.
* ``legacy_ios_win_gui.ui`` — tkinter widgets that render backend state and
  drain backend queues from the Tk main loop via ``after()``.

Run with ``python -m legacy_ios_win_gui`` or ``python run.py``.
"""

__version__ = "0.1.0"
__all__ = ["__version__"]
