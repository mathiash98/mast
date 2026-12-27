// Copyright 2026 MetalSharp
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

// Apple's waiting on a value, of iOS 17.4 and later.
#include <os/clock.h>
#include <stddef.h>
#include <stdint.h>
enum { OS_SYNC_WAIT_ON_ADDRESS_NONE, OS_SYNC_WAIT_ON_ADDRESS_SHARED };
enum { OS_SYNC_WAKE_BY_ADDRESS_NONE, OS_SYNC_WAKE_BY_ADDRESS_SHARED };
int os_sync_wait_on_address(void *at, uint64_t value, size_t size, uint32_t flags);
int os_sync_wait_on_address_with_timeout(void *at, uint64_t value, size_t size, uint32_t flags, uint32_t clock, uint64_t nanoseconds);
int os_sync_wake_by_address_any(void *at, size_t size, uint32_t flags);
int os_sync_wake_by_address_all(void *at, size_t size, uint32_t flags);
