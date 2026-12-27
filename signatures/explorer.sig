# explorer.exe, see runtime/src/shellapi.rt.
dll explorer.exe 0x140000000

module shellapi https://learn.microsoft.com/en-us/troubleshoot/windows-client/shell-experience/how-to-use-a-shortcut-file-to-open-a-rooted-view
ExplorerStart u32(ptr) partial
