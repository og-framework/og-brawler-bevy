// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCrates-rationale.md

use core::ffi::c_char;

pub const OGB_ABI_VERSION: u32 = 0;

unsafe extern "C" {
    pub fn ogb_abi_version() -> u32;

    pub fn ogb_backend_token(out: *mut c_char, capacity: u32) -> u32;
}
