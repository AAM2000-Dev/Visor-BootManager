# HID-over-I²C touchscreen support

## Scope

This work targets **HID-over-I²C touchscreens**. It does not claim support for arbitrary I²C peripherals or non-HID touch controllers.

Visor remains a GNU-EFI boot-manager application. The touchscreen transport and hardware access run in a separate EDK2 DXE driver, `TouchI2cDxe.efi`, which publishes `EFI_ABSOLUTE_POINTER_PROTOCOL`. Visor consumes that protocol through its existing GUI pointer path.

## Runtime architecture

1. Visor starts optional EFI input drivers from `\EFI\visor\input\` immediately before graphical pointer discovery.
2. `TouchI2cDxe.efi` identifies a supported platform profile, discovers the I²C route, and brings up the HID-over-I²C device.
3. The generic HID transport reads the HID descriptor and report descriptor, processes input reports, and translates the primary touch contact into `EFI_ABSOLUTE_POINTER_PROTOCOL` state.
4. Visor's existing GUI maps absolute coordinates and `EFI_ABSP_TouchActive` to menu interaction.

The input-driver directory is separate from `\EFI\visor\drivers\`, which remains dedicated to filesystem drivers.

## Initial hardware profile: LG Gram 16Z90S

| Property | Observed value |
|---|---|
| Product | `16Z90S-H.ADB9U1` |
| Board | `16Z90S`, revision `FAB1` |
| Touch controller | ELAN9020 (`04F3:4253`) |
| ACPI device | `\_SB.PC00.I2C1.TPL1` |
| Linux I²C adapter | Synopsys DesignWare, `i2c-1` |
| PCI controller | `00:15.1`, `8086:7E79` |
| Linux transport | `i2c_hid_acpi` / `i2c_hid` |
| Linux HID driver | `hid-multitouch` |

The driver profile is gated by the exact SMBIOS product identity and the PCI identity/location above. The Intel LPSS backend uses the controller's PCI BAR and the family-specific LPSS setup path; it does not use a fixed MMIO base.

The profile's initial ELAN address (`0x10`) and HID descriptor register (`0x0001`) are **candidate values inherited from another ELAN platform**, not yet confirmed for this LG Gram. The driver performs its bounded candidate scan only on the positively matched controller. Runtime values should ultimately be confirmed against ACPI/UEFI evidence and the diagnostic log.

## Build the DXE driver

On Arch Linux, install the build dependencies:

```bash
sudo pacman -S --needed base-devel git nasm acpica python
```

Build the pinned EDK2 toolchain and driver:

```bash
cd drivers/hid-over-i2c
./build.sh
```

The build script fetches a pinned EDK2 commit and places the result at `drivers/hid-over-i2c/output/TouchI2cDxe.efi`. It does not copy files to an ESP or alter firmware boot entries.

## Install and sign

After a successful build, install the driver on the ESP mounted at `/boot`:

```bash
sudo install -D -m 0644 \
  drivers/hid-over-i2c/output/TouchI2cDxe.efi \
  /boot/EFI/visor/input/TouchI2cDxe.efi

sudo sbctl sign -s /boot/EFI/visor/input/TouchI2cDxe.efi
sudo sbctl verify /boot/EFI/visor/input/TouchI2cDxe.efi
```

Keep Secure Boot enabled. Only place drivers that you explicitly trust in the input-driver directory. The loader accepts only PE/COFF images whose subsystem is `EFI_BOOT_SERVICE_DRIVER` (not EFI applications or runtime drivers), and caps startup discovery at eight images. Visor also checks external driver images through its existing Secure Boot/shim verification path, while firmware image loading may apply its own policy.

`mouse=0` disables optional input-driver loading. The default `mouse=1` enables it for graphical startup. Text-menu mode does not need a pointer provider.

## Diagnostics and acceptance

The upstream DXE driver writes `TouchI2c.log` to the volume from which it was loaded. Useful milestones include:

- exact DMI profile match;
- selected I²C route (firmware host/master or native Intel LPSS);
- HID descriptor accepted;
- HID report descriptor parsed;
- driver reports `READY`;
- first touch report received.

The first hardware test is successful only when the log shows a valid report and a touch-down/move/release operation controls Visor's menu. A CI build is not hardware validation.

## Security and failure behavior

- The profile must fail closed on unknown SMBIOS/PCI identities; no broad controller sweep is allowed.
- A firmware-published I²C route takes precedence. Do not access controller MMIO underneath a firmware-owned I²C host.
- Unresponsive or unsupported panels must not hang Visor or disable keyboard operation.
- The native Intel LPSS backend is used only for the explicitly matched profile when no firmware I²C host/master route is published.
- The source vendored under `drivers/hid-over-i2c/` retains its BSD-2-Clause-Patent license and upstream notices. See its `UPSTREAM.md`.

## Upstream

[jlobue10/TouchI2cDxe](https://github.com/jlobue10/TouchI2cDxe), pinned at commit `d677f1815f099f70c6dca4ca680579b8cbd997de`.