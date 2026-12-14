# efi4win

**efi4win** is a lightweight, native Windows command-line utility written in C for inspecting and managing UEFI firmware boot entries.

Inspired by Linux's `efibootmgr`, the project aims to bring essential UEFI boot management capabilities to Windows through native Windows APIs, without relying on external utilities or scripting environments.

### Planned Features

- Display UEFI firmware boot information and boot entries.
- Inspect the current boot order.
- Set the next boot entry using `BootNext`.
- Provide a simple and intuitive command-line interface.

### Technology

- **Language:** C17
- **Platform:** Windows 10 / 11
- **Compiler:** MSVC
- **Build System:** CMake
- **Firmware Interface:** Native Windows APIs

### Project Goal

Provide a simple, reliable and native Windows alternative to the essential functionality of Linux `efibootmgr`.

### License

MIT License.