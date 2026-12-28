# HID-over-I²C Touchscreen Support

**Status:** Architecture proposal; implementation has not started.

## 1. Goal

Add support for **HID-over-I²C touchscreens** to Visor so that a compatible panel can be used in the UEFI pre-boot environment.

The first hardware target is the LG Gram 16Z90S-H.ADB9U1 with its ELAN9020 touchscreen. That machine is a validation target, not the architecture: device addresses, controller MMIO bases, HID descriptor registers, GPIO numbers, and timing values must come from firmware-provided data or a verified platform backend. They must not become assumptions in the generic HID layer.

The public integration boundary is UEFI's \`EFI_ABSOLUTE_POINTER_PROTOCOL\`. Visor's GUI should consume the standard protocol and should not need to know whether the pointer came from firmware, USB, or an I²C HID touchscreen.

## 2. Scope

### In scope

- HID-over-I²C touchscreen devices.
- Firmware-provided I²C services when available.
- A replaceable I²C host-controller backend when firmware does not expose a usable I²C protocol stack.
- ACPI-based discovery and platform-resource handling.
- Generic HID descriptor and input-report parsing for touchscreen usages.
- Translation of a primary touch contact into UEFI absolute-pointer state.
- Safe integration with Visor's existing pointer handling and Secure Boot model.

### Explicitly out of scope for the first implementation

- Every possible I²C peripheral or non-HID I²C protocol.
- A general-purpose replacement for the operating system's input stack.
- Multi-finger gestures in the Visor GUI.
- A promise to support every I²C controller or every ACPI firmware implementation.
- Device-specific constants in the generic HID transport or report parser.

The initial compatibility target is **HID-over-I²C touchscreens**, not "all I²C devices".

## 3. Audit of the current Visor codebase

The current repository already has a usable consumer-side pointer path:

- The project is a GNU-EFI application. Its source selection is managed through \`features/features.mk\`.
- The \`pointer\` feature compiles \`src/gui/gui_pointer.c\`.
- \`src/gui/gui.c\` locates \`EFI_SIMPLE_POINTER_PROTOCOL\` and \`EFI_ABSOLUTE_POINTER_PROTOCOL\` during \`gui_init()\`, resets the protocols, and retains the returned interfaces.
- \`src/gui/gui_pointer.c\` polls \`GetState()\`, maps absolute coordinates to the screen, and uses \`EFI_ABSP_TouchActive\` to detect touch activation.
- \`src/core/main.c\` calls \`efi_load_fs_drivers()\` before GUI initialization. That loader is specifically for filesystem drivers under \`\\EFI\\visor\\drivers\`; it also performs block-device probing and deferred filesystem-driver startup.

Consequences:

1. A touchscreen driver that publishes \`EFI_ABSOLUTE_POINTER_PROTOCOL\` can integrate without changing the GUI's input model.
2. The driver must be started before \`gui_init()\`, or pointer discovery must later be changed to support refresh/re-enumeration.
3. The filesystem-driver loader must not silently become an input-driver loader. Input-driver loading needs an explicit lifecycle, policy, and Secure Boot handling.
4. There is currently no HID-over-I²C transport or I²C host-controller subsystem in the Visor source tree.

Relevant existing code:

- \`src/gui/gui.c\`
- \`src/gui/gui_pointer.c\`
- \`src/core/main.c\`
- \`src/core/efi_fsdrv.c\`
- \`features/features.mk\`

## 4. Target architecture

The implementation should be layered so that controller-specific code does not leak into HID parsing or GUI code.

\`\`\`text
Visor GUI
   |
   | EFI_ABSOLUTE_POINTER_PROTOCOL
   v
UEFI Touchscreen Pointer Provider
   |
   +-- primary-contact policy and coordinate mapping
   |
   v
Generic HID Report Parser
   |
   v
HID-over-I²C Transport
   |
   v
I²C Device I/O Abstraction
   |
   +-- firmware-provided EFI_I2C_IO_PROTOCOL
   |
   +-- I²C host/controller backend
          |
          +-- Intel LPSS / DesignWare (first platform backend, if required)
          +-- future controller backends
   |
   v
Platform Discovery and Resources
   |
   +-- ACPI device identity and _CRS resources
   +-- power/reset/interrupt handling
   +-- firmware-provided I²C enumeration/configuration
\`\`\`

### 4.1 I²C bus abstraction

Prefer the UEFI PI I²C protocol stack when the firmware provides it:

- \`EFI_I2C_IO_PROTOCOL\`: device-oriented I²C operations.
- \`EFI_I2C_MASTER_PROTOCOL\`: controller-specific bus transactions.
- \`EFI_I2C_HOST_PROTOCOL\`: host-side request handling.
- \`EFI_I2C_ENUMERATE_PROTOCOL\`: enumeration of devices/configurations.
- \`EFI_I2C_BUS_CONFIGURATION_MANAGEMENT_PROTOCOL\`: bus mux/configuration and frequency management.

The PI specification defines the I²C I/O protocol as platform-, host-controller-, and I²C-chip-independent. The I²C master protocol is controller-specific but designed to be platform-independent.

These protocols are not assumed to exist on every consumer UEFI implementation. Runtime discovery is mandatory.

The bus layer must expose a small device-oriented interface to the HID transport. The HID transport must not access controller MMIO registers directly.

### 4.2 Controller backends

There are two supported implementation paths:

**Firmware backend**

Use an existing \`EFI_I2C_IO_PROTOCOL\` handle when firmware already provides the I²C bus and device abstraction. This is the preferred path because it avoids reinitializing a controller that firmware may already own.

**Native UEFI backend**

When no suitable device I/O protocol exists, provide a controller driver that publishes the required PI protocols (or a private internal interface with the same separation). A backend is responsible for controller initialization, transfer sequencing, clock setup, timeouts, and controller error reporting.

The first candidate backend is Intel LPSS / DesignWare, because the initial LG Gram test machine exposes its touchscreen under an Intel LPSS DesignWare I²C adapter in Linux. This does not imply that every DesignWare instance has identical MMIO, clock, reset, or interrupt configuration.

A new controller backend must be independently testable and must not add controller-specific branches to the HID transport.

### 4.3 ACPI discovery and platform resources

HID-over-I²C devices are commonly described through ACPI. Discovery/resource handling may need:

- \`_HID\` / \`_CID\` device identity.
- \`_STA\` device status.
- \`_CRS\` I²C connection and interrupt resources.
- \`_DSM\` device-specific data, where defined by the platform/device.
- Power sequencing such as \`_PS0\` / \`_PS3\`, when required.
- GPIO interrupt and reset resources.

Reading DSDT/SSDT bytes is not equivalent to evaluating AML methods. The design must not assume that a simple table parser can correctly evaluate dynamic \`_CRS\`, \`_DSM\`, or power methods.

Discovery should use, in order:

1. Firmware-published I²C device handles and their device metadata, when available.
2. A defined ACPI/AML evaluation path, if required and supportable.
3. A narrow, explicit platform quirk only when firmware data is demonstrably incomplete. Quirks must be isolated from generic HID code and documented with evidence.

No I²C address, HID descriptor register, GPIO number, or controller base may be guessed or copied from another laptop.

### 4.4 HID-over-I²C transport

The transport layer owns the HID-over-I²C protocol and should be independent of the I²C controller vendor and touchscreen vendor.

Its responsibilities include:

- Reading and validating the HID descriptor from the descriptor register supplied by platform discovery.
- Reading the HID report descriptor with strict length bounds.
- Handling the command register and the protocol's reset/power operations.
- Retrieving input reports using the transport rules defined by HID-over-I²C.
- Handling device-reported maximum transfer sizes and short/failed transfers.
- Using bounded waits and timeouts; a missing or unresponsive touchscreen must never hang the boot manager.
- Supporting interrupt-driven notification when the platform exposes a usable interrupt path, with a bounded polling fallback where appropriate.

The transport must not contain ELAN-, Goodix-, or laptop-model-specific report offsets.

### 4.5 Generic HID report parsing

The HID parser consumes the report descriptor and produces a normalized touchscreen description. It must not depend on I²C or controller details.

At minimum, the first implementation needs to correctly identify and validate:

- Report IDs and input-report boundaries.
- Digitizer Tip Switch state.
- Contact identity where present.
- Absolute X and Y usages and their logical ranges.
- Relevant contact collections and report layouts.
- Bounds for report size/count and every bit extraction.

The parser must reject malformed or unsupported layouts safely. It must not assume fixed byte offsets, a fixed report ID, a fixed coordinate width, or a single vendor-specific report layout.

### 4.6 Touchscreen-to-pointer translation

UEFI's \`EFI_ABSOLUTE_POINTER_PROTOCOL\` represents a single absolute pointer state. A multitouch HID report therefore needs a defined policy before it reaches Visor.

For the first version:

- Expose one primary active contact as the pointer.
- Keep the selected contact stable while it remains active; do not jump between fingers on every report.
- Map the device's logical X/Y ranges to the protocol's absolute ranges.
- Assert \`EFI_ABSP_TouchActive\` while the primary contact is down and clear it on release.
- Expose pressure only when the descriptor provides meaningful pressure data and the UEFI mode advertises it.
- Do not claim to expose all contacts or implement multi-finger gestures.

The provider must implement \`Reset()\`, \`GetState()\`, \`WaitForInput\`, and a valid \`EFI_ABSOLUTE_POINTER_MODE\`. \`GetState()\` must be bounded and must not wait indefinitely for hardware.

## 5. Visor integration and driver lifecycle

The generic touchscreen provider must publish \`EFI_ABSOLUTE_POINTER_PROTOCOL\` on a UEFI handle. Visor should consume that protocol exactly like a firmware-provided touchscreen.

Before integration:

- Define a distinct input-driver loading path or a reusable driver manager with explicit driver classes.
- Do not load an input driver through filesystem-specific code paths just because both are EFI images.
- Ensure the driver remains resident while the protocol is in use.
- Start input providers before the first \`gui_init()\`, or update GUI discovery to enumerate/refresh pointer handles.
- Consider more than one pointer handle; \`LocateProtocol()\` only returns one matching interface.
- Preserve the existing Simple Pointer and firmware Absolute Pointer behavior when no new driver is present.

Secure Boot must remain enabled in the target setup. External EFI driver images must follow the firmware's image-verification policy. Driver loading must fail closed and must not add an unsigned-driver bypass.

## 6. Initial hardware validation target

The first hardware profile is the user's LG Gram:

| Property | Observed value |
|---|---|
| System | LG Gram 16Z90S-H.ADB9U1 |
| Touch controller | ELAN9020 |
| Linux I²C adapter | Synopsys DesignWare, \`i2c-1\` |
| PCI controller | \`00:15.1\` |
| PCI ID | \`8086:7E79\` |
| ACPI path | \`\\_SB.PC00.I2C1.TPL1\` |
| Linux HID driver | \`hid-multitouch\` |
| Linux transport | \`i2c_hid_acpi\` / \`i2c_hid\` |

These values are a test fixture only. In particular, the active I²C slave address, HID descriptor register, transfer frequency, and interrupt resource still need runtime verification before a hardware backend is configured.

## 7. Development sequence

1. **Firmware capability probe:** enumerate I²C-related protocols and handles in UEFI; determine whether the firmware already exposes a usable I²C device interface.
2. **Hardware liveness probe:** verify that the selected controller is accessible and that the touchscreen acknowledges a read-only HID descriptor request. Do not start with speculative writes, reset toggles, or power changes.
3. **I²C abstraction:** implement/use the firmware backend first; add a native controller backend only if the probe proves it is needed.
4. **HID-over-I²C transport:** implement descriptor reads, validation, report-descriptor retrieval, and bounded input-report reads.
5. **HID parser:** add host-side tests for descriptor parsing and report decoding before touching the GUI.
6. **UEFI pointer provider:** publish and test \`EFI_ABSOLUTE_POINTER_PROTOCOL\` in a small standalone EFI test application.
7. **Visor integration:** start the provider before GUI pointer discovery and validate click/release behavior.
8. **Compatibility expansion:** test other HID-over-I²C panels and controller backends without adding device constants to generic layers.

## 8. Acceptance criteria

The first supported release is acceptable only when:

- The LG Gram touchscreen is discovered from runtime firmware/platform data, not guessed constants.
- The HID descriptor and report descriptor are read and validated successfully.
- Touch-down, movement, and release are represented correctly through \`EFI_ABSOLUTE_POINTER_PROTOCOL\`.
- Visor's existing GUI can select a boot entry using one finger.
- A missing, unsupported, or unresponsive panel produces a diagnostic and does not hang or prevent keyboard/mouse operation.
- Existing firmware-provided pointer devices continue to work.
- Secure Boot remains enabled; there is no unsigned-driver bypass.
- Generic HID transport and report parsing contain no controller- or device-vendor-specific offsets.

## 9. References

- [UEFI Specification — Absolute Pointer Protocol](https://uefi.org/specs/UEFI/2.10/12_Protocols_Console_Support.html#absolute-pointer-protocol)
- [UEFI PI Specification — I²C Protocol Stack](https://uefi.org/specs/PI/1.9/V5_I2C_Protocol_Stack.html)
- [Microsoft Learn — Introduction to HID over I²C](https://learn.microsoft.com/en-us/windows-hardware/drivers/hid/hid-over-i2c-guide)
- [Linux kernel — I²C HID subsystem](https://github.com/torvalds/linux/tree/master/drivers/hid/i2c-hid)
- [Linux kernel — HID multitouch driver](https://github.com/torvalds/linux/blob/master/drivers/hid/hid-multitouch.c)

This document is a design baseline, not a claim that HID-over-I²C support is already implemented.
