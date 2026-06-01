# Project DIVA Mega Mix+ Background Launch Crash Fix

Fixes a long-standing problem in **Hatsune Miku: Project DIVA Mega Mix+** (Steam, `DivaMegaMix.exe`):
**the game quits during startup if any other application is in the foreground while it is launching** (for example, you are watching a video or click another window). It looks like an instant crash to desktop with no error. The only previous workaround was to not touch anything during launch and let the game grab focus on its own. This is especially painful on multi-monitor / multitasking setups.

This fix is a standalone `d3d11.dll` proxy. **DivaModLoader is not required**; just drop it into the game folder, and it coexists with DivaModLoader.

## Install

1. Copy `d3d11.dll` into the game root folder:
   ```
   ...\steamapps\common\Hatsune Miku Project DIVA Mega Mix Plus\
   ```
   (The folder has no `d3d11.dll` by default, so nothing is overwritten.)
2. Launch the game normally from Steam.

## Uninstall

Delete `d3d11.dll` from the game folder.

## Behavior after the fix

- **Normal launch** (you don't touch other windows): identical to before, the game comes to the foreground and starts normally.
- **Launch while another app is focused**: the game **no longer crashes**. It finishes loading in the background **without stealing your focus**; you can keep using other apps and your mouse can move freely across monitors. Switch to the game when it's ready.

## Root cause

Traced in `DivaMegaMix.exe`'s `WinMain` (at `+0x2C33F0`): during startup the game does `ShowWindow` -> `SetForegroundWindow(window)` -> a gate function (`+0x2C3270`) that checks whether its window actually became the active/foreground window. When another app holds the foreground, Windows' foreground lock blocks the focus steal, the window never activates, the gate fails, and `WinMain` returns early -> the process exits cleanly (exit code 0, hence no error message).

Verified further: simply *skipping* that gate does not help. Downstream initialization then dereferences a NULL pointer (read at `+0x2BC980`) because activation-dependent state is only created when the window actually activates. In other words, the game genuinely requires its window to become active once at startup.

## How the fix works

It hooks the Windows API `SetForegroundWindow`:

- It first tries to foreground the window for real. If that succeeds (normal launch, nothing blocking), the game keeps its native behavior.
- If the foreground lock blocks it (another app is focused), it does **not** steal the system foreground. Instead it makes the game believe it became active: it delivers the activation messages to the game window and, during startup init, makes `GetForegroundWindow`/`GetActiveWindow` return the game's own window so the activation-dependent init runs. It also intercepts `ClipCursor`/`SetCursorPos` during this window so the mouse is not confined to the game's monitor or recentered. About 10 seconds after startup the spoofing is dropped and the game resumes normal foreground/background behavior.

## Compatibility

- **Version independent**: the fix only hooks Windows APIs. It does not modify `DivaMegaMix.exe` and relies on no in-game offsets, so it generally keeps working across game updates.
- **Coexists with DivaModLoader**: DivaModLoader proxies `dinput8.dll`; this fix proxies `d3d11.dll`. They do not conflict. Works with or without DivaModLoader.
- OS: Windows 10 / 11, 64-bit. No administrator rights required.
- **Not compatible with any other mod / tool that also replaces `d3d11.dll`.** The game folder can only hold one `d3d11.dll`, and this fix occupies that slot, so it cannot coexist with similar projects, including but not limited to: **Special K**, **ReShade**, and any graphics-enhancement / filter / upscaler / frame-generation / overlay mod that injects as `d3d11.dll`. If you already have such a `d3d11.dll`, this fix will conflict with it; in that case the same hook logic needs to be delivered as a DivaModLoader plugin (same logic, different host DLL) instead.

## License

MIT

---

[中文说明](README_CN.md)
