<p>
   <img src="assets/banner.png">
</p>

**A native Windows UEFI boot manager CLI, inspired by Linux
`efibootmgr`.**

`efi4win` is a lightweight command-line utility written in C17 that
allows users to inspect UEFI boot configuration and select the next boot
entry directly from Windows.

It uses native Windows firmware APIs and does not depend on external
scripting environments or third-party runtime libraries.

## Motivation

My computer runs three operating systems: **Windows, Kali Linux, and
Fedora**.

When working in Kali Linux or Fedora, I can use `efibootmgr` to inspect
the UEFI boot entries and configure `BootNext` to select an operating
system for the next boot. This is particularly useful when I am away
from my computer: while connected remotely through a VPN, I can prepare
the next boot selection without needing to be physically present.

Windows presented a gap in that workflow. When Windows was running, I
did not have an equivalent, straightforward way to configure the next
UEFI boot entry. Switching to another operating system could therefore
require me to be physically present at the computer.

**efi4win was developed to close that gap.**

The goal is simple: bring the essential UEFI boot-management operations
I rely on in Linux to Windows, using native Windows APIs. This makes it
possible to inspect the firmware boot configuration and select the next
boot entry from a Windows environment, including during a remote session
where the necessary access is available.

## Features

### Phase 1 --- Inspect UEFI boot configuration

Run `efi4win` without arguments to display:

-   `BootCurrent` --- the boot entry used for the current session.
-   `BootNext` --- the entry selected for the next boot, if configured.
-   `BootOrder` --- the firmware's configured boot order.
-   Boot entries referenced by `BootOrder`, including their identifiers
    and descriptions.

### Phase 2 --- Set the next boot entry

Use the `-n` option to configure `BootNext`:

``` powershell
efi4win -n 0002
```

The utility validates the requested boot entry, writes the one-time boot
selection, and verifies the result.

`BootNext` is a one-time selection. It does not change the persistent
`BootOrder` and does not restart the computer.

## Requirements

-   Windows 10 or Windows 11.
-   A system booted in UEFI mode.
-   x64 build.
-   Administrator privileges / the required Windows firmware environment
    privilege.
-   Access to the firmware variables supported by the system.

Firmware-variable access is controlled by Windows security privileges
and system firmware. Running the utility elevated does not guarantee
that every system will permit the requested operation.

## Usage

### Display boot configuration

``` powershell
efi4win
```

### Select an entry for the next boot

``` powershell
efi4win -n 0002
```

Replace `0002` with the four-digit hexadecimal identifier of an existing
boot entry shown by the utility.

After setting `BootNext`, restart the computer when you are ready. The
firmware will attempt to use the selected entry on the next boot.

## Build from source

### Toolchain

-   C17
-   Microsoft Visual C (MSVC)
-   CMake
-   Windows SDK

### Configure

Run from the repository root in a Visual Studio Developer PowerShell or
a terminal with the MSVC toolchain available:

``` powershell
cmake -S . -B build -A x64
```

### Build

``` powershell
cmake --build build --config Release
```

The executable is generated at:

``` text
build/Release/efi4win.exe
```

## Technical overview

`efi4win` uses native Windows APIs to access UEFI firmware variables.

The implementation is built around:

-   `GetFirmwareType()` to identify the system firmware type.
-   `GetFirmwareEnvironmentVariableExW()` to read firmware variables.
-   `SetFirmwareEnvironmentVariableExW()` to write `BootNext`.
-   Windows token privilege APIs to enable and check the required
    firmware environment privilege.

UEFI boot variables are interpreted according to their defined binary
formats. The utility uses `BootOrder` to identify the boot entries it
displays; it does not claim to enumerate every unreferenced `Boot####`
variable in firmware.

## Safety and scope

`efi4win` is intentionally limited to two operations:

1.  Inspect the available UEFI boot configuration.
2.  Set the one-time `BootNext` selection.

It does not modify `BootOrder` or rewrite existing `Boot####` entries.

Changing firmware boot configuration can affect which operating system
starts next. Verify the selected entry before restarting, and use the
tool only on systems whose firmware configuration you understand.

## License

This project is licensed under the [MIT License](LICENSE).
