# tm

A Windows task manager in x64 assembly. The exe is **12.5 KB**.
It has no runtime and no installer, and it depends on nothing that doesn't already ship with Windows.

## What it does
- Lists every process with name, PID, CPU %, memory, private bytes, threads and handles.
- Updates live, once a second by default.
- Shows system CPU, RAM, and the process and thread counts in the title bar.
- Click a column header to sort by it. Click it again to reverse the order.
- Type a name to jump to it.
- Colors rows. **Mint green** means the process started in the last few seconds. **Orange** means it's using CPU, and the busier it is, the darker the orange.
- **Del** ends the selected process. **Shift+Del** ends it and everything it started.
- Right-click for more: end process, end process tree, open file location, set priority, always on top, restart as administrator.

## Keys
| Key | What |
|---|---|
| type letters | jump to a process by name |
| Del | end process |
| Shift+Del | end process tree |
| Space | pause / resume updates |
| + / - | faster / slower updates (250 ms – 5 s) |
| F5 | refresh now |

## Admin
It starts without asking for admin, so there's no UAC prompt at launch.
You can end your own processes without admin.
If Windows refuses because a process needs admin, tm offers to restart itself elevated.
When it's elevated it turns on SeDebugPrivilege, which lets it end services and SYSTEM processes, and the title says `admin`.
Protected processes (Defender, csrss and the like) can't be ended even by an administrator, and tm tells you so.
PID 0 and 4 are the kernel, so it won't even try.

## Build
1. Download FASM for Windows from https://flatassembler.net and unzip it into `tools\fasm\`.
2. Run `build.cmd`.

The build doesn't use a linker, CMake or Visual Studio.

## Files
| File | What's in it |
|---|---|
| `tm.asm` | entry point, window, message loop. Build this one; it includes the rest |
| `snapshot.inc` | process snapshot, CPU math, title bar |
| `list.inc` | sorting, cell text, row colors, type-to-find, keys |
| `actions.inc` | end process and process tree, admin, right-click menu, priority |
| `data.inc` | strings, buffers, imports, manifest |

## How it stays small
- **One system call for everything.** `NtQuerySystemInformation` returns every process in one call, so tm never opens processes one at a time.
- **CPU % by subtraction.** It's the difference in CPU time between two snapshots.
- **A list that stores nothing.** The list is owner-data: it asks for a cell's text only when that cell is on screen.
- **No C runtime.** Numbers are formatted with `wsprintfW`, which is already in user32.
- **No status bar.** The title bar does that job.

## Measured
On Windows 11 with about 280 processes running:

| | |
|---|---|
| tm.exe on disk | 12,800 bytes |
| Private memory | about 3 MB, mostly the snapshot buffer |
| CPU | about 14 ms per refresh while visible. 0 while minimized |
| Working set | about 13 MB, mostly shared Windows DLLs that every app with a window loads |
