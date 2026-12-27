// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
// What Mast calls of the kernel's functions for memory. iOS's system library has them, and Apple's header for iOS doesn't.
#include <mach/mach.h>

kern_return_t mach_vm_deallocate(vm_map_t task, mach_vm_address_t at, mach_vm_size_t size);
kern_return_t mach_vm_region(vm_map_t task, mach_vm_address_t *at, mach_vm_size_t *size, vm_region_flavor_t kind, vm_region_info_t to,
                             mach_msg_type_number_t *count, mach_port_t *object);
// Of the Mac's alone: ios/stubs.c has it.
kern_return_t thread_set_x86_64_compat(uint32_t on);
