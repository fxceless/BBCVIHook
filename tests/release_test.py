"""Check the real production DLL exports and refusal path, without a loaded title."""
import ctypes
from pathlib import Path
import sys

dll = ctypes.WinDLL(str(Path(sys.argv[1]).resolve()))
for name in ('scriptRegister', 'scriptUnregister', 'scriptWait', 'bbcviGetApi',
             'nativeInit', 'nativeInitRaw', 'nativePush64', 'nativeCall', 'nativeLastError'):
    getattr(dll, name)
dll.bbc_mod_init.argtypes = [ctypes.c_size_t, ctypes.c_uint32]
dll.bbc_mod_init.restype = None
dll.bbc_mod_init(0, 0)
dll.nativeCall.restype = ctypes.c_void_p
dll.bbcviGetApi.restype = ctypes.c_void_p
if dll.nativeCall() or dll.bbcviGetApi() or dll.nativeLastError() != -1:
    sys.exit('A native or script was available without the BBC host')
print('Checked runtime exports and missing-host behavior')
