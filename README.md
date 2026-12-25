# WinRamOptimizer

A complete, native, **zero-dependency 32-bit (x86)** Windows desktop optimizer written in pure C++ and the Win32 API. Statically linked into a single standalone `WinRamOptimizer.exe` with no .NET, VC++ Redistributable, or external DLL dependencies.

Designed to run reliably on everything from **Windows 7 Starter (32-bit)** netbooks (including 1024×600 displays) through **Windows 11 26H2 (64-bit)**.

---

## Features

- **Exact OS & Hardware Detection**
  - Uses `RtlGetVersion` (from `ntdll.dll`) to avoid Windows compatibility version spoofing.
  - Reads `DisplayVersion` / `ReleaseId` using `KEY_WOW64_64KEY` to display feature updates accurately (e.g., `24H2`, `25H2`, `26H2`).
  - Uses `IsWow64Process` (plus `IsWow64Process2` when available) to detect 32-bit `x86` vs. 64-bit `x64`/`ARM64` Windows.
  - Uses `GlobalMemoryStatusEx` for live total, used, free, and percentage RAM metrics.

- **Adaptive RAM-Tier Profiles**
  | Tier | Detected RAM | Pre-Selected Focus | Default Auto-Trim Threshold |
  | --- | --- | --- | --- |
  | **Ultra-Low (≤ 2 GB)** | ≤ 2.25 GB | Safe non-essential services to Manual, lightweight animations, OS bloat/telemetry tweaks (Win10/11) | 25% free RAM |
  | **Low (≤ 4 GB)** | ≤ 4.5 GB | `SysMain`, telemetry/background tweaks, Win10/11 bloat policies | 20% free RAM |
  | **Standard (8 GB+)** | > 4.5 GB | Conservative tweaks only (preserves `SysMain` and `WSearch` by default) | 15% free RAM |

- **Native Tabbed Win32 UI**
  - **Dashboard**: Live OS/arch/tier readout, color-coded RAM usage bar, **Trim RAM Now**, **Dry Run Scan**, **Create Restore Point**, **1-Click Restore All**, and activity log.
  - **Services & Tweaks (No PowerShell Required)**: Uses native `Advapi32` APIs (`OpenSCManagerW`, `ChangeServiceConfigW`, `RegSetValueExW`) with `KEY_WOW64_64KEY` so the 32-bit build targets the native 64-bit registry on 64-bit Windows. Switches safe non-essential services (`SysMain`, `WSearch`, `DiagTrack`, `dmwappushservice`, `MapsBroker`, `Fax`, `WerSvc`, `RemoteRegistry`, `WMPNetworkSvc`, `RetailDemo`, `lfsvc`) to **Manual** (`SERVICE_DEMAND_START`) instead of forcibly deleting or disabling them.
  - **OS-Specific Bloat Removal**: Automatically **hidden/disabled on Windows 7, 8, and 8.1**. On Windows 10/11, offers reversible native registry toggles for **Copilot**, **Widgets / News & Interests**, **Consumer Features**, **Start Menu Web Search**, and **Recall / AI Data Analysis** (24H2+), plus optional opt-in removal of safe preinstalled UWP/Appx bloat apps via Windows' built-in `Remove-AppxPackage` cmdlet.
  - **System Tray RAM Monitor**: Minimizes to a live color-coded RAM bar icon in the system tray, polls free RAM every 2 seconds, and optionally runs `EmptyWorkingSet` when free RAM drops below your threshold (with a 30-second cooldown to prevent thrashing).

- **Safety First**
  - **Dry Run / Preview Mode** is **enabled by default** before applying any service, registry, or Appx changes.
  - **First-Write-Wins Backup (`backup.ini`)**: Saves original service start types, running states, and registry existence/types/values to `backup.ini` next to the `.exe` before modifying anything, without overwriting the original baseline on subsequent applies.
  - **1-Click Restore All**: Restores every saved service and registry value from `backup.ini` (and removes values that did not originally exist).
  - **Windows System Restore Point**: Calls `SRSetRestorePointW` (loaded dynamically from `srclient.dll`) on a background thread.
  - **Protected Process Exclusion List**: `EmptyWorkingSet` skips `System`, `csrss.exe`, `smss.exe`, `wininit.exe`, `services.exe`, `lsass.exe`, `winlogon.exe`, `dwm.exe`, `audiodg.exe`, `fontdrvhost.exe`, `sihost.exe`, `MemCompression`, `MsMpEng.exe`, and other critical processes.

---

## Supported Windows Versions

| OS | Architecture | Support |
| --- | --- | --- |
| Windows 7 Starter / Home / Pro / Ultimate (SP1) | 32-bit (x86) & 64-bit (x64) | Full (Win10/11 bloat tab automatically disabled) |
| Windows 8 / 8.1 | 32-bit (x86) & 64-bit (x64) | Full (Win10/11 bloat tab automatically disabled) |
| Windows 10 (all builds) | 32-bit (x86) & 64-bit (x64) | Full |
| Windows 11 (21H2 – 26H2) | 64-bit (x64 / ARM64 WOW64) | Full (Recall toggle shown on build 26100+) |

> **Note:** Administrator elevation is required (`app.manifest` embeds `requireAdministrator` and Common Controls v6).

---

## Safety Warnings

- **Always run Dry Run / Preview first** to review every change before applying.
- **Create a System Restore Point** before applying system-wide changes (if System Protection is enabled on your OS drive).
- **Backup file:** Keep `backup.ini` (created alongside `WinRamOptimizer.exe`) if you want to revert with **1-Click Restore All**.
- **Antivirus false positives:** Small statically linked MinGW binaries that call `EmptyWorkingSet` and modify services/registry are occasionally flagged heuristically by AV tools. Build from source or verify via GitHub Actions if desired.
- **Windows 10/11 UWP/Appx removal:** Removing optional Appx packages is *not* undone by `backup.ini` (only service and registry changes are tracked in `backup.ini`). Removed Store apps can be reinstalled later from the Microsoft Store.

---

## Download (GitHub Actions)

1. Open the **Actions** tab in this repository.
2. Select the latest successful **Build WinRamOptimizer (x86)** workflow run.
3. Under **Artifacts**, download **`WinRamOptimizer.exe`**. Because the workflow uses `actions/upload-artifact@v7` with `archive: false`, it downloads directly as an **unzipped standalone `.exe`**.

---

## Build Locally (32-bit MinGW-w64)

With `i686-w64-mingw32` (`mingw-w64`) installed:

```bash
i686-w64-mingw32-windres resource.rc -o resource.o
i686-w64-mingw32-g++ -O2 -static -mwindows main.cpp resource.o -o WinRamOptimizer.exe -lpsapi -ladvapi32 -lcomctl32 -lshell32
```

---

## Project Structure

```text
.
├── .github/
│   └── workflows/
│       └── build.yml    # GitHub Actions CI workflow (32-bit MinGW-w64 static build)
├── .gitignore           # Ignores binaries, .o, .exe, .ini backups/logs, IDE temp files
├── app.manifest         # requireAdministrator + Common Controls v6 + OS compatibility + DPI
├── main.cpp             # Complete native Win32 GUI, scanner, RAM trimmer, service/reg engine, tray
├── resource.rc          # Embeds app.manifest and version metadata into the .exe
└── README.md            # Documentation
```

---

## License

Provided as-is with no warranty. Review changes carefully before applying on production systems.
