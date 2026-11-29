/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Minimal linux/efi.h for the mini-OS wireless port.
 *
 * The vendored header set does not ship the real EFI subsystem header, so this
 * provides only what the vendored iwlwifi UEFI table reader (fw/uefi.c) uses:
 * the EFI types, the firmware GUID helper and the runtime services the port
 * implements on top of the UEFI GetVariable/SetVariable calls.
 */
#ifndef _LINUX_EFI_H
#define _LINUX_EFI_H

#include <linux/types.h>

typedef u16 efi_char16_t;
typedef void *efi_handle_t;

typedef struct {
	u32 a;
	u16 b;
	u16 c;
	u8 d[8];
} efi_guid_t;

typedef unsigned long efi_status_t;

#define EFI_GUID(a, b, c, d0, d1, d2, d3, d4, d5, d6, d7)		\
	((efi_guid_t){ (a), (b), (c),					\
		{ (d0), (d1), (d2), (d3), (d4), (d5), (d6), (d7) } })

#define EFI_SUCCESS		0
#define EFI_LOAD_ERROR		1
#define EFI_INVALID_PARAMETER	2
#define EFI_UNSUPPORTED		3
#define EFI_BUFFER_TOO_SMALL	5
#define EFI_WRITE_PROTECTED	8
#define EFI_NOT_FOUND		14
#define EFI_ACCESS_DENIED	15
#define EFI_SECURITY_VIOLATION	26

/* Runtime services supported bits (linux/efi.h) */
#define EFI_RT_SUPPORTED_GET_VARIABLE		0x0001
#define EFI_RT_SUPPORTED_GET_NEXT_VARIABLE_NAME	0x0002
#define EFI_RT_SUPPORTED_SET_VARIABLE		0x0004

typedef efi_status_t (*efi_get_variable_t)(efi_char16_t *name,
					   efi_guid_t *vendor, u32 *attr,
					   unsigned long *size, void *data);
typedef efi_status_t (*efi_set_variable_t)(efi_char16_t *name,
					   efi_guid_t *vendor, u32 attr,
					   unsigned long size, void *data);

struct efi {
	unsigned long flags;
	efi_get_variable_t get_variable;
	efi_set_variable_t set_variable;
};

extern struct efi efi;

static inline bool efi_rt_services_supported(unsigned int mask)
{
	return (efi.flags & mask) == mask;
}

#endif /* _LINUX_EFI_H */
