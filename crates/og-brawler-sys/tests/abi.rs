// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCrates-rationale.md

use core::ffi::{CStr, c_char};

const EXPECTED_ABI_VERSION: u32 = 0;

#[test]
fn abi_version_is_the_expected_one() {
    let reported = unsafe { og_brawler_sys::ogb_abi_version() };
    assert_eq!(reported, EXPECTED_ABI_VERSION);
    assert_eq!(reported, og_brawler_sys::OGB_ABI_VERSION);
}

#[test]
fn backend_token_is_unreals_jolt_token() {
    let mut buffer = [0 as c_char; 64];
    let length =
        unsafe { og_brawler_sys::ogb_backend_token(buffer.as_mut_ptr(), buffer.len() as u32) };
    let token = unsafe { CStr::from_ptr(buffer.as_ptr()) }.to_str().unwrap();
    assert_eq!(token, "jolt:da3fb8fcd6728b59");
    assert_eq!(length as usize, token.len());
}

#[test]
fn the_checked_abi_version_is_accepted() {
    assert_eq!(og_brawler_sys::check_abi_version(), Ok(()));
    assert_eq!(og_brawler_sys::check_abi_version(), Ok(()));
}
