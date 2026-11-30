// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCrates-rationale.md

use core::ffi::{CStr, c_char};

/// The C ABI version of the linked `og_brawler_capi`.
pub fn abi_version() -> u32 {
    unsafe { og_brawler_sys::ogb_abi_version() }
}

/// The physics backend token, `jolt:<fingerprint>`, as Unreal's build identity prints it.
pub fn backend_token() -> String {
    let mut buffer = [0 as c_char; 64];
    unsafe { og_brawler_sys::ogb_backend_token(buffer.as_mut_ptr(), buffer.len() as u32) };
    unsafe { CStr::from_ptr(buffer.as_ptr()) }
        .to_string_lossy()
        .into_owned()
}
