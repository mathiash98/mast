# cabinet.dll: what is in cabinets, by a program's own functions, see runtime/src/cabinet.rt.

dll cabinet.dll 0x18C800000

module cabinet fdi
FDICreate ptr(ptr,ptr,ptr,ptr,ptr,ptr,ptr,i32,ptr) @20 implemented
FDIIsCabinet bool(ptr,i64,ptr) @21 implemented
FDICopy bool(ptr,str,str,i32,ptr,ptr,ptr) @22 partial
FDIDestroy bool(ptr) @23 implemented

# Those that make cabinets, see runtime/src/fci.rt.
module fci fci
FCICreate ptr(ptr,ptr,ptr,ptr,ptr,ptr,ptr,ptr,ptr,ptr,ptr,ptr,ptr) @10 implemented
FCIAddFile bool(ptr,str,str,bool,ptr,ptr,ptr,u16) @11 partial
FCIFlushFolder bool(ptr,ptr,ptr) @12 implemented
FCIFlushCabinet bool(ptr,bool,ptr,ptr) @13 implemented
FCIDestroy bool(ptr) @14 implemented
