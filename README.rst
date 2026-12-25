cecmd
=====

The ReactOS command prompt (``cmd.exe``) for Windows CE.

Windows CE has no console, and on most devices no command prompt.
cecmd is ReactOS's cmd with a terminal window that implements the Win32
console API, so it runs unchanged for the most part: internal commands,
batch files, redirection, ``FOR``, ``SETLOCAL``, history, completion,
aliases.

Building
--------

With a CeGCC toolchain (https://github.com/MaxSignal/cegcc-build) in
``PATH``::

  make                          # obj-arm-mingw32ce/cmd.exe
  make TARGET=i386-mingw32ce    # x86 Windows CE

Copy ``cmd.exe`` anywhere onto the device.

Windows CE specifics
--------------------

- There are no drive letters; paths start with ``\``.  The current
  directory is emulated (by the mingw32ce runtime), starting in the
  folder of ``cmd.exe``.  A command whose path contains spaces may be
  typed without quotes (``\Storage Card\bin\gcc.exe -v``), as
  ``CreateProcess`` allows on desktop Windows.
- Programs are waited for, and their standard output and error appear
  in the window, unless they create windows (GUI programs) and are not
  run from a batch file.  Ctrl+C ends the program waited for.  The
  output goes through temporary files: Windows CE has no pipes.
  A pipeline runs its commands one after another.
- Programs built with the CeGCC host runtime (the toolchain that runs on
  Windows CE, ``build.sh --host=arm-mingw32ce``) also get cecmd's current
  directory and environment.
- ``NUL`` and ``CON`` work as file names.
- Dragging the stylus selects text and copies it; Ctrl+V pastes.
- Not available: ``MKLINK``, ``CTTY``, ``VOL``, ``/X`` and ``/R`` of
  ``DIR``.

Settings, in ``HKEY_CURRENT_USER\Software\cecmd`` (all optional):
``FontSize`` (DWORD, pixels), ``FontName`` (string), ``Columns``
(DWORD).  cmd's own settings are read from
``HKEY_CURRENT_USER\Software\Microsoft\Command Processor`` as usual.

Sources
-------

``src/cmd`` and ``src/conutils`` are ReactOS's ``base/shell/cmd`` and
``sdk/lib/conutils`` (commit 1a3f374a7afc72d3ccccf9e5ee242532a747b69e),
with changes for Windows CE marked ``UNDER_CE``.  ``src/wince`` is the
Windows CE part: the console (``console.c``), the terminal window
(``window.c``), program execution (``exec.c``), relative paths
(``path.c``) and missing Win32 functions (``missing.c``).

License: GNU GPL version 2 or later (see ``COPYING``).
