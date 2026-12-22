//! Win64 C ABI v1. Include this file as a module in a cdylib.
#![allow(dead_code)]

use std::ffi::{c_char, c_void};

pub const ABI: u32 = 1;
pub const STOP: u32 = u32::MAX;
pub const OK: i32 = 0;
pub const RAW: u32 = 1;
pub const MAX_ARGS: u32 = 64;
#[derive(Clone, Copy)]
pub struct Ref16 {
    pub lo: u64,
    pub hi: u64,
}

#[derive(Clone, Copy)]
pub struct Vec4(pub [f32; 4]);

impl Vec4 {
    fn word(self, i: usize) -> u64 {
        self.0[i*2].to_bits() as u64 | ((self.0[i*2+1].to_bits() as u64) << 32)
    }

    fn from_words(words: [u64; 16]) -> Self {
        Self(std::array::from_fn(|i| f32::from_bits((words[i / 2] >> (32 * (i % 2))) as u32)))
    }
}

impl Api {
    unsafe fn dispatch(&self, id: u64, args: &[u64]) -> Result<[u64; 16], i32> {
        let mut out = NativeResult::default();
        let code = unsafe { (self.invoke)(id, args.as_ptr(), args.len() as u32, 0, &mut out) };
        if code == OK { Ok(out.words) } else { Err(code) }
    }
}
include!("natives.rs");

#[repr(C)]
#[derive(Default)]
pub struct NativeResult {
    pub words: [u64; 16],
}

pub type Push = unsafe extern "C" fn(*mut c_void, *const u8, usize);
pub type Values = unsafe extern "C" fn(*mut c_void, Push);
pub type Switch = unsafe extern "C" fn(
    *const c_char, *const c_char, *const c_char, *const c_char,
    extern "C" fn() -> bool, extern "C" fn(bool),
);
pub type Choice = unsafe extern "C" fn(
    *const c_char, *const c_char, *const c_char, *const c_char, Values,
    extern "C" fn() -> usize, extern "C" fn(usize),
);

#[repr(C)]
pub struct Api {
    pub size: u32,
    pub abi: u32,
    pub log: unsafe extern "C" fn(*const c_char),
    pub has_native: unsafe extern "C" fn(u64) -> bool,
    pub invoke: unsafe extern "C" fn(u64, *const u64, u32, u32, *mut NativeResult) -> i32,
    pub find_service: unsafe extern "C" fn(*const c_char, u32, u32) -> *const c_void,
    pub loaded: unsafe extern "C" fn(*const c_char) -> bool,
    pub register_switch: Switch,
    pub register_choice: Choice,
    pub set_label: unsafe extern "C" fn(u32, *const u8, usize),
}

#[repr(C)]
pub struct Plugin {
    pub size: u32,
    pub abi: u32,
    pub id: *const c_char,
    pub version: u32,
    pub start: Option<unsafe extern "C" fn(*const Api) -> i32>,
    pub tick: unsafe extern "C" fn(*const Api, u32, u64) -> u32,
    pub service: *const c_void,
    pub service_abi: u32,
    pub service_size: u32,
}

// Only immutable descriptors with process-lifetime id and service tables may be published.
unsafe impl Sync for Plugin {}
const _: () = assert!(size_of::<Plugin>() == 56 && size_of::<Api>() == 72);
