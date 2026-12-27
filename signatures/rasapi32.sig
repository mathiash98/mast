# rasapi32.dll: dial-up and VPN connections of Windows' own, of which there are none, see runtime/src/ras.rt. A Mac's VPN is part of its network.

dll rasapi32.dll 0x192000000

module ras ras
RasEnumConnectionsA u32(ptr,ptr,ptr) implemented
RasEnumConnectionsW u32(ptr,ptr,ptr) implemented
RasEnumEntriesA u32(str,str,ptr,ptr,ptr) implemented
RasEnumEntriesW u32(wstr,wstr,ptr,ptr,ptr) implemented
RasEnumDevicesA u32(ptr,ptr,ptr) implemented
RasEnumDevicesW u32(ptr,ptr,ptr) implemented
RasGetConnectStatusA u32(handle,ptr) implemented
RasGetConnectStatusW u32(handle,ptr) implemented
RasHangUpA u32(handle) implemented
RasHangUpW u32(handle) implemented
# ERROR_CANNOT_FIND_PHONEBOOK_ENTRY.
RasDialA u32(ptr,str,ptr,u32,ptr,ptr) stub 623 -
RasDialW u32(ptr,wstr,ptr,u32,ptr,ptr) stub 623 -
