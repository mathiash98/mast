# authz.dll: checks of access by security descriptors, see runtime/src/authz.rt. Qt imports it.

dll authz.dll 0x191E00000

module authz authz
AuthzInitializeResourceManager bool(u32,ptr,ptr,ptr,wstr,ptr) partial
AuthzFreeResourceManager bool(ptr) implemented
AuthzInitializeContextFromToken bool(u32,handle,ptr,ptr,i64,ptr,ptr) partial
AuthzInitializeContextFromSid bool(u32,ptr,ptr,ptr,i64,ptr,ptr) partial
AuthzFreeContext bool(ptr) implemented
AuthzAccessCheck bool(u32,ptr,ptr,ptr,ptr,ptr,u32,ptr,ptr) partial
AuthzCachedAccessCheck bool(u32,ptr,ptr,ptr,ptr) partial
AuthzFreeHandle bool(ptr) implemented
