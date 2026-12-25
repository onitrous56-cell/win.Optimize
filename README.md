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

## Linux Support (`ramopt`)

A companion lightweight, **zero-dependency C CLI utility** (`linux/ramopt.c`) built strictly with standard libc + POSIX/Linux APIs (no Qt, GTK, or desktop-framework dependencies). It runs identically on minimal and full desktop environments alike.

### Supported Linux Distributions & Desktops

| Distribution / Desktop | Architecture | Notes |
| --- | --- | --- |
| **Ubuntu (GNOME)** | `amd64` (64-bit) | Full support (detects `tracker-miner-fs-3.service` as user-session unit) |
| **Linux Mint (Cinnamon / MATE)** | `amd64` (64-bit) | Full support |
| **Kubuntu / KDE Plasma** | `amd64` (64-bit) | Full support (detects `kde-baloo.service` as user-session unit) |
| **Q4OS (Trinity / XFCE)** | `amd64` & `i386` (32-bit) | Full support; `i386` package built on Debian Bookworm for broad compatibility |
| **Debian 12+ / LMDE** | `amd64` & `i386` (32-bit) | Full support (works with or without systemd for sysctl tuning) |

### CLI Usage

Running `ramopt` with no arguments defaults to `--status`.

| Flag | Root Required | Description |
| --- | --- | --- |
| `--status` | No | Reads `/proc/meminfo` and `/proc/swaps`, detects zram/swap, shows RAM usage, architecture (`x86_64` vs `i386`/`i686`), RAM tier, current VM sysctl values, and optional services |
| `--dry-run` | No | Previews every recommended sysctl tweak and optional background service change without modifying anything |
| `--apply` | Yes (`sudo` / `pkexec`) | Saves original sysctl values and systemd states to `/var/lib/ramopt/backup.conf` (first-write-wins), writes `/etc/sysctl.d/99-ramopt.conf`, applies live values, and safely disables recommended optional system services |
| `--restore` | Yes (`sudo` / `pkexec`) | Restores original sysctl values and service states from `/var/lib/ramopt/backup.conf` and removes `/etc/sysctl.d/99-ramopt.conf` |
| `--drop-cache` | Yes (`sudo` / `pkexec`) | Runs `sync()` and writes `3` to `/proc/sys/vm/drop_caches` on manual request only (never runs in a background loop) |

### Adaptive Linux RAM Tiers

| Tier | Detected RAM | `vm.swappiness` (disk swap / zram) | `vm.vfs_cache_pressure` | `vm.dirty_background_ratio` / `dirty_ratio` | Optional System Services Disabled |
| --- | --- | --- | --- | --- | --- |
| **Ultra-Low (≤ 2 GB)** | ≤ 2.25 GiB | `20` / `100` (`page-cluster=0` w/ zram) | `150` | `5` / `10` | `cups-browsed`, `ModemManager`, `bluetooth` (if present) |
| **Low (≤ 4 GB)** | ≤ 4.50 GiB | `15` / `80` (`page-cluster=0` w/ zram) | `120` | `5` / `15` | `cups-browsed`, `ModemManager` (if present) |
| **Standard (8 GB+)** | > 4.50 GiB | `10` / `60` (`page-cluster=0` w/ zram) | `100` | `5` / `15` | None (conservative default) |

> **Safe optional service handling:** `ramopt` checks whether `cups-browsed`, `ModemManager`, `bluetooth`, `tracker-miner-fs-3`, and `baloo` (`kde-baloo.service`) actually exist before acting. User-session indexers (`tracker-miner-fs-3`, `kde-baloo`) are detected and reported with optional manual user commands rather than modified blindly as root. Non-systemd setups receive sysctl tweaks only.

### Install Commands

Download the artifacts from the **Build Linux (ramopt)** workflow in the **Actions** tab:

**64-bit (`amd64`) Debian / Ubuntu / Mint / Kubuntu / Q4OS:**
```bash
sudo apt install ./ram-optimizer_1.0.0_amd64.deb
ramopt --status
ramopt --dry-run
sudo ramopt --apply
```

**32-bit (`i386`) Debian / Q4OS / LMDE:**
```bash
sudo apt install ./ram-optimizer_1.0.0_i386.deb
ramopt --status
ramopt --dry-run
sudo ramopt --apply
```

**Portable AppImage (`x86_64`):**
```bash
chmod +x ram-optimizer-x86_64.AppImage
./ram-optimizer-x86_64.AppImage --status
sudo ./ram-optimizer-x86_64.AppImage --apply
```

**Desktop launcher:** After installing the `.deb`, **RAM Optimizer (ramopt)** appears in the application menu (using `pkexec` for privileged actions: Apply, Restore, Drop Cache).

**Restore / Uninstall:**
```bash
sudo ramopt --restore
sudo apt remove ram-optimizer
```
Removing the `.deb` automatically invokes `/usr/local/bin/ramopt --restore` via `prerm` if `/var/lib/ramopt/backup.conf` still exists (skipped on upgrades).

### Build Locally (Linux)

```bash
gcc -O2 -Wall -Wextra -o ramopt linux/ramopt.c
./packaging/build-debs.sh amd64
# For i386 (requires gcc-multilib / libc6-dev-i386, or run inside i386/debian:bookworm):
./packaging/build-debs.sh i386
```

### 32-bit (`i386`/`i686`) Distro Caveats

- **Distro availability:** Ubuntu dropped native 32-bit desktop ISO images after 18.04 (and 32-bit userland support is limited). For older 32-bit PCs, use **Debian 12/13 `i386`**, **Q4OS (Trinity/XFCE) `i386`**, or **LMDE `i386`**.
- **Older CPUs:** Very old pre-SSE2 / non-PAE CPUs (e.g. Pentium III / Pentium M) may require a distro kernel built specifically for `i686` non-PAE. The `ramopt` binary is plain C compiled on `i386/debian:bookworm` with zero extra library dependencies.
- **zram strongly recommended on ≤ 2 GB RAM:** Enabling `zram-tools` or `systemd-zram-generator` dramatically improves responsiveness on 32-bit netbooks and HDD systems. `ramopt` automatically detects `/dev/zram*` in `/proc/swaps` and adjusts `vm.swappiness` and `vm.page-cluster` accordingly.
- **Bluetooth peripherals:** On Ultra-Low (≤ 2 GB) systems, `--dry-run` flags `bluetooth.service` for disabling—skip or restore it (`sudo ramopt --restore`) if you use a Bluetooth keyboard, mouse, or audio device.

---

## Project Structure

```text
.
├── .github/
│   └── workflows/
│       ├── build.yml        # GitHub Actions CI workflow (Windows 32-bit MinGW-w64 static build)
│       └── build-linux.yml  # GitHub Actions CI workflow (Linux amd64 .deb/AppImage + i386 .deb)
├── .gitignore               # Ignores binaries, .o, .exe, .ini backups/logs, IDE temp files
├── app.manifest             # Windows requireAdministrator + Common Controls v6 + DPI
├── linux/
│   ├── ramopt.c             # Zero-dependency cross-distro Linux RAM/sysctl CLI optimizer
│   └── ramopt.desktop       # Standard FreeDesktop menu launcher (uses pkexec for root actions)
├── main.cpp                 # Complete native Win32 GUI, scanner, RAM trimmer, service/reg engine, tray
├── packaging/
│   └── build-debs.sh        # Builds amd64 and i386 Debian (.deb) packages with safe prerm restore
├── resource.rc              # Embeds app.manifest and version metadata into the .exe
└── README.md                # Documentation
```

---

## License

Provided as-is with no warranty. Review changes carefully before applying on production systems.
