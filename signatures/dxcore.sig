# dxcore.dll: DXGI's adapters for programs that compute without DXGI. The media bridge's, see bridges/media/dxcore.cpp.
dll dxcore.dll 0x18F400000

module small dxcore
DXCoreCreateAdapterFactory = mastdxc.DXCoreCreateAdapterFactory
