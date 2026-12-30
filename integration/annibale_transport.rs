// SPDX-License-Identifier: BSD-2-Clause-Patent
//! `AnnibaleGPU` (onyx / Adreno 825, iOS 26.6.2) transport for `NativeAdrenoABI` v2.
//!
//! Evidence (local kernel tree `xnu-12377.121.6`):
//! - `iokit/Kernel/AnnibaleGPU.cpp`: `kAnnibaleDescribe = 0xffffffffu` transport probe;
//!   `externalMethod()` routes `fClientType == 0x4147u` directly to `nativeAdrenoMethod(args)`,
//!   so the IOKit selector is ignored for this client type.
//! - `iokit/Kernel/AnnibaleGPUNative.inc`: `nativeAdrenoMethod()` requires
//!   `structureInput[0..4] == 'NTNL'` (`0x4e544e4c`), `structureInput[4..8] == abi_method`,
//!   payload from byte 8; `method == 0xffffffffu` is the probe and needs no payload.
//! - `napBoCpuMap` returns `token = (uint32_t)handle`, which `clientMemoryForType`
//!   resolves to the same BO's `IOBufferMemoryDescriptor`; therefore
//!   `IOConnectMapMemory64(connect, token, ...)` is the CPU view.
//! - No shared status page is advertised; `napGetStatus` returns `nap_status` inline.
//!
//! This module deliberately does NOT change the A740/macOS `IoKitAdrenoTransport` path.

use crate::abi::NATIVE_ADRENO_TUNNEL_MAGIC;
use crate::transport::XnuAdrenoTransport;
use crate::XnuAdrenoError;

/// Open type `'AG'` used by the native ABI client (`AnnibaleGPU.cpp:964`).
pub const ANNABILE_NATIVE_OPEN_TYPE: u32 = 0x4147;
/// IOKit service published by the onyx GPU driver.
pub const ANNABILE_GPU_SERVICE: &str = "AnnibaleGPU";
/// Transport selector probe (`AnnibaleGPUNative.inc:13`).
pub const NAP_PROBE_METHOD: u32 = 0xffff_ffff;
/// Selector passed to `IOConnectCallStructMethod` (ignored for `0x4147` clients).
pub const NAP_DUMMY_SELECTOR: u32 = 0;

/// Build the exact 8-byte NTNL header + payload accepted by `nativeAdrenoMethod()`.
pub fn encode_native_tunnel(method: u32, input: &[u8]) -> Vec<u8> {
    let mut out = Vec::with_capacity(8 + input.len());
    out.extend_from_slice(&NATIVE_ADRENO_TUNNEL_MAGIC.to_le_bytes());
    out.extend_from_slice(&method.to_le_bytes());
    out.extend_from_slice(input);
    out
}

/// Build the transport probe packet (`magic | 0xffffffff`).
pub fn encode_probe() -> [u8; 8] {
    encode_native_tunnel(NAP_PROBE_METHOD, &[])
        .try_into()
        .expect("probe packet is exactly 8 bytes")
}

#[cfg(any(target_os = "macos", target_os = "ios"))]
pub mod iokit {
    use super::*;
    use crate::transport::iokit::{
        IoConnect, IoReturn, IoService, KernReturn, MachPort, MachVmAddress, MachVmSize,
    };

    const KERN_SUCCESS: KernReturn = 0;
    const K_IO_MAP_ANYWHERE: u32 = 1;

    #[link(name = "IOKit", kind = "framework")]
    unsafe extern "C" {
        fn mach_task_self() -> MachPort;
        fn IOServiceOpen(
            service: IoService,
            owning_task: MachPort,
            open_type: u32,
            connect: *mut IoConnect,
        ) -> KernReturn;
        fn IOServiceClose(connect: IoConnect) -> KernReturn;
        fn IOConnectCallStructMethod(
            connection: IoConnect,
            selector: u32,
            input_struct: *const u8,
            input_struct_cnt: usize,
            output_struct: *mut u8,
            output_struct_cnt: *mut usize,
        ) -> KernReturn;
        fn IOConnectMapMemory64(
            connect: IoConnect,
            memory_type: u32,
            into_task: MachPort,
            at_address: *mut MachVmAddress,
            of_size: *mut MachVmSize,
            options: u32,
        ) -> KernReturn;
        fn IOConnectUnmapMemory64(
            connect: IoConnect,
            memory_type: u32,
            from_task: MachPort,
            at_address: MachVmAddress,
        ) -> KernReturn;
    }

    /// NativeAdrenoABI v2 over the onyx `AnnibaleGPU` user client (`0x4147`).
    pub struct AnnibaleTransport {
        connect: IoConnect,
        mapped: Vec<(u32, *mut u8, usize)>,
    }

    // SAFETY: exclusively owned behind `&mut self`.
    unsafe impl Send for AnnibaleTransport {}

    impl AnnibaleTransport {
        /// Open the given `AnnibaleGPU` `io_service_t` with open type `0x4147` and
        /// verify the `NTNL` probe before any ABI call.
        pub fn open(gpu_service: IoService) -> Result<Self, XnuAdrenoError> {
            if gpu_service == 0 {
                return Err(XnuAdrenoError::InvalidArgument("null AnnibaleGPU io_service_t"));
            }
            let mut connect: IoConnect = 0;
            let kr = unsafe {
                IOServiceOpen(gpu_service, mach_task_self(), ANNABILE_NATIVE_OPEN_TYPE, &mut connect)
            };
            if kr != KERN_SUCCESS || connect == 0 {
                return Err(XnuAdrenoError::IoKitError { method: 0, status: kr });
            }
            let transport = Self { connect, mapped: Vec::new() };
            let probe = encode_probe();
            let mut out = [0u8; 8];
            let mut out_len = out.len();
            let kr = unsafe {
                IOConnectCallStructMethod(
                    transport.connect,
                    NAP_DUMMY_SELECTOR,
                    probe.as_ptr(),
                    probe.len(),
                    out.as_mut_ptr(),
                    &mut out_len,
                )
            };
            if kr != KERN_SUCCESS {
                unsafe { let _ = IOServiceClose(transport.connect); }
                return Err(XnuAdrenoError::IoKitError { method: 0, status: kr });
            }
            Ok(transport)
        }

        pub const fn raw_connect(&self) -> IoConnect {
            self.connect
        }
    }

    impl XnuAdrenoTransport for AnnibaleTransport {
        fn call_tunnel(
            &mut self,
            abi_method: u32,
            input: &[u8],
            output: &mut [u8],
        ) -> Result<usize, XnuAdrenoError> {
            let packet = encode_native_tunnel(abi_method, input);
            let mut out_len = output.len();
            let kr = unsafe {
                IOConnectCallStructMethod(
                    self.connect,
                    NAP_DUMMY_SELECTOR,
                    packet.as_ptr(),
                    packet.len(),
                    output.as_mut_ptr(),
                    &mut out_len,
                )
            };
            if kr != KERN_SUCCESS {
                return Err(XnuAdrenoError::IoKitError { method: abi_method, status: kr });
            }
            Ok(out_len)
        }

        fn map_cpu_view(&mut self, token: u32) -> Result<(*mut u8, usize), XnuAdrenoError> {
            let mut addr: MachVmAddress = 0;
            let mut size: MachVmSize = 0;
            let kr = unsafe {
                IOConnectMapMemory64(
                    self.connect,
                    token,
                    mach_task_self(),
                    &mut addr,
                    &mut size,
                    K_IO_MAP_ANYWHERE,
                )
            };
            if kr != KERN_SUCCESS || addr == 0 || size == 0 {
                return Err(XnuAdrenoError::IoKitError { method: token, status: kr });
            }
            self.mapped.push((token, addr as *mut u8, size as usize));
            Ok((addr as *mut u8, size as usize))
        }

        fn unmap_cpu_view(&mut self, token: u32, addr: *mut u8) -> Result<(), XnuAdrenoError> {
            let idx = self
                .mapped
                .iter()
                .position(|(t, a, _)| *t == token && *a == addr)
                .ok_or(XnuAdrenoError::InvalidBoHandle)?;
            let kr = unsafe {
                IOConnectUnmapMemory64(self.connect, token, mach_task_self(), addr as MachVmAddress)
            };
            if kr != KERN_SUCCESS {
                return Err(XnuAdrenoError::IoKitError { method: token, status: kr });
            }
            self.mapped.swap_remove(idx);
            Ok(())
        }
    }

    impl Drop for AnnibaleTransport {
        fn drop(&mut self) {
            for (token, addr, _) in self.mapped.drain(..) {
                unsafe {
                    let _ = IOConnectUnmapMemory64(
                        self.connect,
                        token,
                        mach_task_self(),
                        addr as MachVmAddress,
                    );
                }
            }
            unsafe { let _ = IOServiceClose(self.connect); }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn tunnel_header_matches_kernel() {
        let p = encode_native_tunnel(5, &[0xaa, 0xbb, 0xcc, 0xdd]);
        assert_eq!(&p[0..4], &NATIVE_ADRENO_TUNNEL_MAGIC.to_le_bytes());
        assert_eq!(&p[4..8], &5u32.to_le_bytes());
        assert_eq!(&p[8..], &[0xaa, 0xbb, 0xcc, 0xdd]);
    }

    #[test]
    fn probe_packet_is_eight_bytes() {
        let p = encode_probe();
        assert_eq!(&p[0..4], &NATIVE_ADRENO_TUNNEL_MAGIC.to_le_bytes());
        assert_eq!(&p[4..8], &NAP_PROBE_METHOD.to_le_bytes());
    }
}
