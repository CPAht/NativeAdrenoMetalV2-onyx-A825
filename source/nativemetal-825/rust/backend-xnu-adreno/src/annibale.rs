// SPDX-License-Identifier: BSD-2-Clause-Patent
//! M6: AnnibaleGPU (K90 v0.3.9 IOKit) transport mapping for Adreno 825 / iOS 26.6.2.
//!
//! Method numbers are taken verbatim from
//! `xnu/files/iokit/Kernel/AnnibaleGPU.cpp:119-131`; hardware parameter IDs from
//! `xnu/files/bsd/dev/annibale/annibale_gpu_dispatch.c:64-88`.
//! All 825 values are live-silicon verified (evidence/W1/GPU/P-GAP-825-寄存器真值报告.md).

use native_metal_schema::{ADRENO825_CHIP_ID, ADRENO825_GMEM_BASE, ADRENO825_GMEM_BYTES};

/// AnnibaleGPU user client selectors (`AnnibaleGPU.cpp:119-131`).
pub mod method {
    pub const DRM_GEM_CLOSE: u32 = 0x09;
    pub const MSM_GET_PARAM: u32 = 0x40;
    pub const MSM_SET_PARAM: u32 = 0x41;
    pub const MSM_GEM_NEW: u32 = 0x42;
    pub const MSM_GEM_INFO: u32 = 0x43;
    pub const MSM_GEM_CPU_PREP: u32 = 0x44;
    pub const MSM_GEM_CPU_FINI: u32 = 0x45;
    pub const MSM_GEM_SUBMIT: u32 = 0x46;
    pub const MSM_WAIT_FENCE: u32 = 0x47;
    pub const MSM_GEM_MADVISE: u32 = 0x48;
    pub const MSM_SUBMIT_QUEUE_NEW: u32 = 0x4a;
    pub const MSM_SUBMIT_QUEUE_CLOSE: u32 = 0x4b;
    pub const MSM_SUBMIT_QUEUE_QUERY: u32 = 0x4c;
    pub const ANNABILE_MEMORY: u32 = 0x7c;
    pub const ANNABILE_GPU_WORKED: u32 = 0x7d;
    pub const ANNABILE_SURFACE: u32 = 0x7e;
    pub const ANNABILE_SHOW: u32 = 0x7f;
}

/// `annibale_gpu_parameter()` parameter IDs.
pub mod param {
    pub const GPU_ID: u32 = 0x01;
    pub const GMEM_SIZE: u32 = 0x02;
    pub const CHIP_ID: u32 = 0x03;
    pub const MAX_FREQ: u32 = 0x04;
    pub const GMEM_BASE: u32 = 0x06;
    pub const PRIORITIES: u32 = 0x07;
    pub const PP_PGTABLE: u32 = 0x08;
    pub const FAULTS: u32 = 0x09;
    pub const SUSPENDS: u32 = 0x0a;
    pub const VA_START: u32 = 0x0e;
    pub const VA_SIZE: u32 = 0x0f;
    pub const HIGHEST_BANK_BIT: u32 = 0x10;
    pub const RAYTRACING: u32 = 0x11;
    pub const UBWC_SWIZZLE: u32 = 0x12;
    pub const MACROTILE_MODE: u32 = 0x13;
    pub const UCHE_TRAP_BASE: u32 = 0x14;
    pub const UBWC_VERSION: u32 = 0x15;
    pub const MIN_ACCESS_LENGTH: u32 = 0x1a;
}

/// `struct msm_param` (`AnnibaleGPU.cpp:141-145`, 24 bytes with no implicit padding).
#[repr(C)]
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct MsmParam {
    pub pipe: u32,
    pub param: u32,
    pub value: u64,
    pub len: u32,
    pub pad: u32,
}

impl MsmParam {
    pub const fn query(param: u32) -> Self {
        Self { pipe: 0, param, value: 0, len: 0, pad: 0 }
    }
}

/// Map one NativeMetal ABI method (1..=21) to its AnnibaleGPU selector.
/// `None` means the ABI method has no AnnibaleGPU equivalent and must be handled
/// locally in the Rust/C++ frontend (e.g. cache maintenance, metadata).
pub const fn abi_to_annibale_method(abi_method: u32) -> Option<u32> {
    match abi_method {
        1 => Some(method::MSM_GET_PARAM),        // QUERY
        2 | 3 | 4 => Some(method::MSM_GEM_NEW),  // BO_ALLOC / BO_MAP / BO_FREE
        5 | 19 | 21 => Some(method::MSM_GEM_SUBMIT), // SUBMIT / MANIFEST / FLEX
        6 => Some(method::MSM_WAIT_FENCE),
        7 | 8 => Some(method::ANNABILE_GPU_WORKED),
        9 | 10 => None,                          // SET/GET_METADATA: local state
        11 | 12 => Some(method::MSM_SUBMIT_QUEUE_NEW),
        13 | 14 => Some(method::MSM_GEM_CPU_PREP),
        15 => Some(method::MSM_GET_PARAM),       // GET_DEVICE_INFO
        16 => Some(method::ANNABILE_SURFACE),
        17 => None,                              // SET_PRIORITY: no kernel ABI
        18 => None,                              // NOTE: local ring buffer
        20 => None,                              // GET_SURFACE_GEN: local generation
        _ => None,
    }
}

/// Live-silicon Adreno 825 parameter table (absolute values, not guesses).
pub const ADRENO825_LIVE_PARAMS: &[(u32, u64)] = &[
    (param::GPU_ID, 825),
    (param::CHIP_ID, ADRENO825_CHIP_ID as u64),
    (param::GMEM_SIZE, ADRENO825_GMEM_BYTES as u64),
    (param::GMEM_BASE, ADRENO825_GMEM_BASE),
    (param::HIGHEST_BANK_BIT, 16),
    (param::UCHE_TRAP_BASE, 0x0001_FFFF_FFFF_F000),
    (param::UBWC_VERSION, 5),
    (param::MIN_ACCESS_LENGTH, 32),
    (param::MAX_FREQ, 1_150_000_000),
    (param::RAYTRACING, 1),
];

/// Parameters that MUST come from XNU MMIO runtime probing in M1; never hardcode.
pub const ADRENO825_M1_PROBE_PARAMS: &[u32] = &[
    param::VA_START,
    param::VA_SIZE,
    param::UBWC_SWIZZLE,
    param::MACROTILE_MODE,
];

pub const fn live_param(param_id: u32) -> Option<u64> {
    let mut i = 0;
    while i < ADRENO825_LIVE_PARAMS.len() {
        if ADRENO825_LIVE_PARAMS[i].0 == param_id {
            return Some(ADRENO825_LIVE_PARAMS[i].1);
        }
        i += 1;
    }
    None
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn annibale_method_layout_is_24_bytes() {
        assert_eq!(core::mem::size_of::<MsmParam>(), 24);
        assert_eq!(core::mem::align_of::<MsmParam>(), 8);
    }

    #[test]
    fn live_825_params_match_kgsl_and_mesa() {
        assert_eq!(live_param(param::CHIP_ID), Some(0x4403_0000));
        assert_eq!(live_param(param::GMEM_SIZE), Some(0x0026_0000));
        assert_eq!(live_param(param::GMEM_BASE), Some(0x0400_0000));
        assert_eq!(live_param(param::UCHE_TRAP_BASE), Some(0x0001_FFFF_FFFF_F000));
        assert_eq!(live_param(param::UBWC_VERSION), Some(5));
        assert_eq!(live_param(param::HIGHEST_BANK_BIT), Some(16));
        assert_eq!(live_param(param::MIN_ACCESS_LENGTH), Some(32));
        assert_eq!(live_param(param::VA_START), None); // must be probed, never guessed
    }

    #[test]
    fn abi_methods_map_to_annibale_selectors() {
        assert_eq!(abi_to_annibale_method(1), Some(0x40));
        assert_eq!(abi_to_annibale_method(5), Some(0x46));
        assert_eq!(abi_to_annibale_method(6), Some(0x47));
        assert_eq!(abi_to_annibale_method(21), Some(0x46));
        assert_eq!(abi_to_annibale_method(15), Some(0x40));
        assert_eq!(abi_to_annibale_method(99), None);
    }
}
