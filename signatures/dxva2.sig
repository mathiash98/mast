# dxva2.dll: the device manager of Direct3D 9. There are no services for video.
dll dxva2.dll 0x18AE00000

module mfdevice dxva2api
DXVA2CreateDirect3DDeviceManager9 i32(ptr,ptr) implemented
DXVA2CreateVideoService i32(ptr,ptr,ptr) partial

# What a display itself can be told, which none can here, see runtime/src/physical.rt.
module physical physicalmonitorenumerationapi
GetNumberOfPhysicalMonitorsFromHMONITOR bool(handle,ptr) implemented
GetPhysicalMonitorsFromHMONITOR bool(handle,u32,ptr) implemented
DestroyPhysicalMonitor bool(handle) implemented
DestroyPhysicalMonitors bool(u32,ptr) implemented
module physical lowlevelmonitorconfigurationapi
GetTimingReport bool(handle,ptr) partial
GetCapabilitiesStringLength bool(handle,ptr) partial
GetVCPFeatureAndVCPFeatureReply bool(handle,u32,ptr,ptr,ptr) partial
SetVCPFeature bool(handle,u32,u32) partial
module physical highlevelmonitorconfigurationapi
GetMonitorCapabilities bool(handle,ptr,ptr) partial
GetMonitorBrightness bool(handle,ptr,ptr,ptr) partial
SetMonitorBrightness bool(handle,u32) partial

module mfdevice dxva2api
# The methods of Mast's own object.
MastDxva_ResetDevice i32(ptr,ptr,u32) implemented -
MastDxva_OpenDeviceHandle i32(ptr,ptr) implemented -
MastDxva_CloseDeviceHandle i32(ptr,ptr) implemented -
MastDxva_TestDevice i32(ptr,ptr) implemented -
MastDxva_LockDevice i32(ptr,ptr,ptr,bool) implemented -
MastDxva_UnlockDevice i32(ptr,ptr,bool) implemented -
MastDxva_GetVideoService i32(ptr,ptr,ptr,ptr) partial -
same ole32.dll MastObject_QueryInterface MastObject_AddRef MastObject_Release
data MastDxvaTables 512
