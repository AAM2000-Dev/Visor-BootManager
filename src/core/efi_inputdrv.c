/* efi_inputdrv.c - optional UEFI input-driver loading */
#include "efi_helpers_internal.h"

static int g_input_drivers_started;

#define MAX_INPUT_DRIVER_IMAGES 8
#define EFI_IMAGE_SUBSYSTEM_BOOT_SERVICE_DRIVER 11

static UINT16 read_le16(const UINT8 *p) {
    return (UINT16)((UINT16)p[0] | ((UINT16)p[1] << 8));
}

static UINT32 read_le32(const UINT8 *p) {
    return (UINT32)p[0] |
           ((UINT32)p[1] << 8) |
           ((UINT32)p[2] << 16) |
           ((UINT32)p[3] << 24);
}

/*
 * The input directory is an executable-code boundary. Accept only PE/COFF
 * EFI Boot Service Drivers; do not run EFI applications or runtime drivers
 * through the input-provider loader.
 */
static int is_efi_boot_service_driver(const void *image, UINTN size) {
    const UINT8 *p = (const UINT8 *)image;
    UINT32 pe_offset;
    UINTN optional_offset;
    UINT16 optional_size;
    UINT16 magic;

    if (!p || size < 0x40) return 0;
    if (p[0] != 'M' || p[1] != 'Z') return 0;

    pe_offset = read_le32(p + 0x3c);
    if ((UINTN)pe_offset > size || (size - (UINTN)pe_offset) < 24)
        return 0;
    if (p[pe_offset] != 'P' || p[pe_offset + 1] != 'E' ||
        p[pe_offset + 2] != 0 || p[pe_offset + 3] != 0)
        return 0;

    optional_size = read_le16(p + pe_offset + 20);
    optional_offset = (UINTN)pe_offset + 24;
    if (optional_size < 70 || optional_offset > size ||
        (UINTN)optional_size > size - optional_offset)
        return 0;

    magic = read_le16(p + optional_offset);
    if (magic != 0x10b && magic != 0x20b) return 0;

    return read_le16(p + optional_offset + 68) ==
           EFI_IMAGE_SUBSYSTEM_BOOT_SERVICE_DRIVER;
}

/*
 * Input providers must be started before gui_init() because the GUI locates
 * EFI_SIMPLE_POINTER_PROTOCOL / EFI_ABSOLUTE_POINTER_PROTOCOL during setup.
 *
 * Keep this separate from efi_load_fs_drivers(): filesystem drivers are loaded
 * lazily for volume discovery, while input drivers are needed at the exact
 * point the graphical menu is about to become visible. In particular, a
 * boot.conf with explicit entries skips automatic discovery and must not
 * accidentally skip input-driver startup.
 */
void efi_load_input_drivers(void) {
    if (g_input_drivers_started) return;
    g_input_drivers_started = 1;

    EFI_FILE_PROTOCOL *root = efi_boot_volume_root();
    if (!root) {
        efi_log(L"WARN: input: could not open the boot volume");
        return;
    }

    EFI_FILE_PROTOCOL *dir = efi_open_dir(root, L"\\EFI\\visor\\input");
    if (!dir) {
        root->Close(root);
        efi_log(L"input: no optional drivers in \\EFI\\visor\\input");
        return;
    }

    const int secure_boot = efi_secure_boot_enabled();
    UINTN started = 0;
    UINTN rejected = 0;
    UINTN failed = 0;
    UINTN examined = 0;
    CHAR16 name[128];
    int is_dir = 0;

    efi_log(L"input: scanning \\EFI\\visor\\input");

    while (efi_read_dirent(dir, name, sizeof(name) / sizeof(name[0]), &is_dir)) {
        if (is_dir || !has_efi_suffix(name)) continue;
        if (examined >= MAX_INPUT_DRIVER_IMAGES) {
            efi_log(L"input: maximum driver image count reached; remaining files ignored");
            break;
        }
        examined++;

        CHAR16 path[256];
        SPrint(path, sizeof(path), L"\\EFI\\visor\\input\\%s", name);

        efi_file_buffer_t *buf = efi_load_file_from_root(root, path, NULL);
        if (!buf) {
            CHAR16 msg[192];
            SPrint(msg, sizeof(msg), L"input: could not read %s", name);
            efi_log(msg);
            failed++;
            continue;
        }

        if (!buf->data || buf->size == 0) {
            efi_log(L"input: skipping empty EFI image");
            if (buf->data) efi_free_pool(buf->data);
            efi_free_pool(buf);
            failed++;
            continue;
        }

        if (!is_efi_boot_service_driver(buf->data, buf->size)) {
            CHAR16 msg[192];
            SPrint(msg, sizeof(msg), L"input: rejected non-driver EFI image: %s", name);
            efi_log(msg);
            rejected++;
        } else if (secure_boot && efi_shim_verify(buf->data, buf->size) == 0) {
            CHAR16 msg[192];
            SPrint(msg, sizeof(msg), L"input: rejected by Secure Boot verification: %s", name);
            efi_log(msg);
            rejected++;
        } else {
            EFI_HANDLE driver = NULL;
            EFI_STATUS status = BS->LoadImage(FALSE, IH, NULL,
                                               buf->data, buf->size, &driver);
            if (EFI_ERROR(status) || !driver) {
                CHAR16 msg[192];
                SPrint(msg, sizeof(msg), L"input: LoadImage failed for %s (%r)", name, status);
                efi_log(msg);
                failed++;
            } else {
                status = efi_start_driver_image(driver);
                if (EFI_ERROR(status)) {
                    BS->UnloadImage(driver);
                    CHAR16 msg[192];
                    SPrint(msg, sizeof(msg), L"input: driver start failed for %s (%r)", name, status);
                    efi_log(msg);
                    failed++;
                } else {
                    CHAR16 msg[192];
                    SPrint(msg, sizeof(msg), L"input: started %s", name);
                    efi_log(msg);
                    started++;
                }
            }
        }

        efi_free_pool(buf->data);
        efi_free_pool(buf);
    }

    dir->Close(dir);
    root->Close(root);

    {
        CHAR16 msg[128];
        SPrint(msg, sizeof(msg),
               L"input: startup complete (%d started, %d rejected, %d failed)",
               (int)started, (int)rejected, (int)failed);
        efi_log(msg);
    }
}