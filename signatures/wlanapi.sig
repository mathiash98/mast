# wlanapi.dll: wireless networks: the service for them doesn't run, and no handle is right.
dll wlanapi.dll 0x189800000

module small wlanapi
WlanOpenHandle u32(u32,ptr,ptr,ptr) implemented
WlanFreeMemory void(ptr) implemented
WlanCloseHandle u32(handle,ptr) stub 6 -
WlanEnumInterfaces u32(handle,ptr,ptr) stub 6 -
WlanGetAvailableNetworkList u32(handle,ptr,u32,ptr,ptr) stub 6 -
WlanRegisterNotification u32(handle,u32,bool,ptr,ptr,ptr,ptr) stub 6 -
WlanQueryInterface u32(handle,ptr,u32,ptr,ptr,ptr,ptr) stub 6 -
WlanSetInterface u32(handle,ptr,u32,u32,ptr,ptr) stub 6 -
WlanGetInterfaceCapability u32(handle,ptr,ptr,ptr) stub 6 -
WlanScan u32(handle,ptr,ptr,ptr,ptr) stub 6 -
WlanGetNetworkBssList u32(handle,ptr,ptr,u32,bool,ptr,ptr) stub 6 -
WlanConnect u32(handle,ptr,ptr,ptr) stub 6 -
WlanDisconnect u32(handle,ptr,ptr) stub 6 -
WlanGetProfileList u32(handle,ptr,ptr,ptr) stub 6 -
WlanGetProfile u32(handle,ptr,wstr,ptr,ptr,ptr,ptr) stub 6 -
WlanSetProfile u32(handle,ptr,u32,wstr,wstr,bool,ptr,ptr) stub 6 -
WlanDeleteProfile u32(handle,ptr,wstr,ptr) stub 6 -
