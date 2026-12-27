# version.dll: the versions of files, which kernelbase has, and one of its own.
dll version.dll 0x180D00000
same kernelbase.dll GetFileVersionInfoSizeW GetFileVersionInfoSizeA GetFileVersionInfoSizeExW GetFileVersionInfoW GetFileVersionInfoA GetFileVersionInfoExW GetFileVersionInfoExA GetFileVersionInfoSizeExA VerLanguageNameW VerLanguageNameA VerFindFileW VerFindFileA VerInstallFileW VerInstallFileA VerQueryValueW VerQueryValueA

module k_reg https://learn.microsoft.com/en-us/windows/win32/menurc/getfileversioninfobyhandle
GetFileVersionInfoByHandle bool(u32,handle,ptr,ptr) partial
