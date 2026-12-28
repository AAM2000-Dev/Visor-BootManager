# HID-over-I²C UEFI driver

This directory contains a pinned, locally extended copy of [jlobue10/TouchI2cDxe](https://github.com/jlobue10/TouchI2cDxe).

- Upstream commit: `d677f1815f099f70c6dca4ca680579b8cbd997de`
- License: BSD-2-Clause-Patent (see [LICENSE](LICENSE)).
- Build output: `output/TouchI2cDxe.efi`.
- Build entry point: `./build.sh`.

## Local changes

1. Adds an exact SMBIOS profile for **LG Gram 16Z90S-H.ADB9U1 / ELAN9020**, on Intel LPSS PCI function `00:15.1`, device ID `8086:7E79`.
2. Intel profiles first use a firmware-published I²C host/master when one is available. If no firmware route exists, profiles that do not require firmware ownership may use their native LPSS backend. A firmware-owned controller is never accessed through raw MMIO.

The generic HID-over-I²C transport, HID report parser, and `EFI_ABSOLUTE_POINTER_PROTOCOL` provider remain the upstream implementation. Original copyright and SPDX notices are retained.

**Hardware status:** the LG Gram profile is prepared from observed SMBIOS, PCI, and ACPI identities, but has not yet been confirmed on the physical laptop. The profile tries the ELAN candidate address `0x10` and descriptor-register candidate `0x0001` first, then uses the driver's bounded candidate scan on that one matched controller. These two values are candidates, not yet runtime-verified values for this laptop.

## Runtime location

Visor loads EFI input drivers from:

```text
\EFI\visor\input\TouchI2cDxe.efi
```

See [the integration guide](../../docs/hid-over-i2c.md) for signing and testing.