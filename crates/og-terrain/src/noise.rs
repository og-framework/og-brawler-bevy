// SPDX-License-Identifier: MPL-2.0
// docs/TerrainProviderContract.md

pub(crate) const FADE_SLOPE_MAX: f64 = 1.875;

const OCTAVE_STEP: u64 = 0x9e37_79b9_7f4a_7c15;
const UNIT_53: f64 = 1.0 / 9_007_199_254_740_992.0;

pub(crate) const fn mix64(value: u64) -> u64 {
    let mut z = value;
    z = (z ^ (z >> 30)).wrapping_mul(0xbf58_476d_1ce4_e5b9);
    z = (z ^ (z >> 27)).wrapping_mul(0x94d0_49bb_1331_11eb);
    z ^ (z >> 31)
}

fn node_value(seed: u64, octave: u32, ni: i64, nj: i64) -> f64 {
    let mut h = mix64(seed ^ OCTAVE_STEP.wrapping_mul(u64::from(octave) + 1));
    h = mix64(h ^ ni as u64);
    h = mix64(h ^ (nj as u64).rotate_left(32));
    (h >> 11) as f64 * UNIT_53
}

fn fade(t: f64) -> f64 {
    t * t * t * (t * (t * 6.0 - 15.0) + 10.0)
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub(crate) struct Octave {
    pub(crate) cell: i64,
    pub(crate) amplitude: f64,
    pub(crate) wrap_nodes: Option<i64>,
}

fn octave_value(seed: u64, index: u32, octave: &Octave, i: i64, j: i64) -> f64 {
    let cell = octave.cell;
    let ni = i.div_euclid(cell);
    let nj = j.div_euclid(cell);
    let tx = fade(i.rem_euclid(cell) as f64 / cell as f64);
    let tz = fade(j.rem_euclid(cell) as f64 / cell as f64);
    let wrap = |n: i64| match octave.wrap_nodes {
        Some(period) => n.rem_euclid(period),
        None => n,
    };
    let (i0, i1, j0, j1) = (wrap(ni), wrap(ni + 1), wrap(nj), wrap(nj + 1));
    let v00 = node_value(seed, index, i0, j0);
    let v10 = node_value(seed, index, i1, j0);
    let v01 = node_value(seed, index, i0, j1);
    let v11 = node_value(seed, index, i1, j1);
    let low = v00 + (v10 - v00) * tx;
    let high = v01 + (v11 - v01) * tx;
    low + (high - low) * tz
}

pub(crate) fn fbm(seed: u64, octaves: &[Octave], i: i64, j: i64) -> f64 {
    octaves
        .iter()
        .zip(0u32..)
        .fold(0.0, |height, (octave, index)| {
            height + octave.amplitude * (octave_value(seed, index, octave, i, j) - 0.5)
        })
}
