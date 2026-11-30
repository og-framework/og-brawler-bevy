// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCrates-rationale.md

#![allow(non_camel_case_types, non_upper_case_globals)]

mod bindings;

pub use bindings::*;

use std::sync::OnceLock;

/// `Ok` when the linked library reports `OGB_ABI_VERSION`, else `Err` with the version it reports; read once per process.
pub fn check_abi_version() -> Result<(), u32> {
    static LINKED: OnceLock<u32> = OnceLock::new();
    let linked = *LINKED.get_or_init(|| unsafe { ogb_abi_version() });
    if linked == OGB_ABI_VERSION {
        Ok(())
    } else {
        Err(linked)
    }
}
