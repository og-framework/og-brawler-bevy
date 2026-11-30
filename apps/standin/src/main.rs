// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCrates-rationale.md

fn main() {
    println!(
        "og-brawler-bevy standin: ABI version {}, backend {}",
        og_brawler::abi_version(),
        og_brawler::backend_token()
    );
}
