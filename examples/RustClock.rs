//! Optional FrameClock consumer. Works by itself as well.
#[path = "../sdk/bbcvi.rs"]
mod bbcvi;

use bbcvi::*;
use std::ptr;

#[repr(C)]
struct ClockV1 {
    read_ms: unsafe extern "C" fn(*mut u32) -> bool,
}

unsafe extern "C" fn tick(api: *const Api, _: u32, _: u64) -> u32 {
    // SAFETY: v1 supplies an immutable API and only returns matching service tables.
    unsafe {
        let api = &*api;
        let ptr = (api.find_service)(c"example.frameclock".as_ptr(), 1, size_of::<ClockV1>() as u32);
        let mut ms = 0;
        if !ptr.is_null() && ((*ptr.cast::<ClockV1>()).read_ms)(&mut ms) {
            (api.log)(c"RustClock read FrameClock ABI 1".as_ptr());
        } else {
            let Ok(time) = api.get_game_timer() else { return 1000 };
            ms = time;
            (api.log)(c"RustClock using the game timer directly".as_ptr());
        }
        if let Ok(line) = std::ffi::CString::new(format!("RustClock got {ms} ms")) {
            (api.log)(line.as_ptr());
        }
    }
    STOP
}

#[unsafe(no_mangle)]
pub extern "C" fn bbcvi_plugin_v1() -> *const Plugin {
    static DESCRIPTOR: Plugin = Plugin {
        size: size_of::<Plugin>() as u32,
        abi: ABI,
        id: c"example.rustclock".as_ptr(),
        version: 1,
        start: None,
        tick,
        service: ptr::null(),
        service_abi: 0,
        service_size: 0,
    };
    &DESCRIPTOR
}
