// SPDX-License-Identifier: MIT
//! Consumer-owned sampler indices accompany public upstream pipeline handles.
use metal2vulkan::pipeline::{
    ComputePipelineDescriptor, NumberedSampler, RenderPipelineDescriptor,
};
use metal2vulkan_runtime as rt;

fn sampler_ids(
    device: &rt::Device,
    samplers: &[NumberedSampler],
    held: &mut Vec<crate::ownership::Reservation>,
    refused: &mut Option<String>,
) -> Result<Vec<u32>, rt::Error> {
    let mut ids = Vec::with_capacity(samplers.len());
    for sampler in samplers {
        match sampler {
            NumberedSampler::Read | NumberedSampler::Write => ids.push(0),
            NumberedSampler::Constexpr(_) => {
                match crate::ownership::reserve(device, rt::IndexClass::Sampler).ok() {
                    Some(index) => {
                        ids.push(index.index());
                        held.push(index);
                    }
                    None => {
                        *refused = Some("pipeline sampler index space exhausted".into());
                        break;
                    }
                }
            }
            _ => {
                *refused = Some("unknown upstream pipeline sampler kind".into());
                break;
            }
        }
    }
    if refused.is_some() {
        return Err(rt::Error::Refused(rt::Refusal::SamplerIds {
            numbered: samplers.len(),
            given: ids.len(),
        }));
    }
    Ok(ids)
}
pub fn compute(
    device: &rt::Device,
    descriptor: &ComputePipelineDescriptor,
) -> Result<ComputePipelineState, String> {
    crate::archive::Registry::for_device(device)?.prepare_compute(device, descriptor);
    let mut held = Vec::new();
    let mut refused = None;
    let raw = device
        .new_compute_pipeline_state(descriptor, |samplers| {
            sampler_ids(device, samplers, &mut held, &mut refused)
        })
        .map_err(|e| refused.unwrap_or_else(|| format!("compute pipeline: {e:?}")))?;
    raw.finish_pipeline()
        .map_err(|e| format!("compute pipeline finish: {e:?}"))?;
    Ok(ComputePipelineState {
        raw,
        ownership: crate::ownership::Ownership::new(held.iter().map(|r| r.owner()).collect()),
    })
}
/// (hakios 2026-12-18) Where a render pipeline state's creation spends its time in the bridge, for the
/// status line's FU field (`nmb_render_creation_words`): each span a count, nanoseconds and the
/// longest. Counters only.
pub mod timing {
    use std::sync::atomic::{AtomicU64, Ordering::Relaxed};
    pub struct Span {
        n: AtomicU64,
        ns: AtomicU64,
        max: AtomicU64,
    }
    impl Span {
        pub const fn new() -> Self {
            Self { n: AtomicU64::new(0), ns: AtomicU64::new(0), max: AtomicU64::new(0) }
        }
        pub fn since(&self, began: std::time::Instant) {
            let ns = u64::try_from(began.elapsed().as_nanos()).unwrap_or(u64::MAX);
            self.n.fetch_add(1, Relaxed);
            self.ns.fetch_add(ns, Relaxed);
            self.max.fetch_max(ns, Relaxed);
        }
        pub fn words(&self) -> [u64; 3] {
            [self.n.load(Relaxed), self.ns.load(Relaxed), self.max.load(Relaxed)]
        }
    }
    /// the descriptor's conversion and the binary archive check (`nmb_render_pipeline_new_with_options`)
    pub static DESCRIPTOR: Span = Span::new();
    /// `Registry::prepare_render` where it looked (past its first-lookup and source checks)
    pub static PREPARE: Span = Span::new();
    /// of those, the translator's `render_variant_key` (decodes and specializes both functions)
    pub static VARIANT_KEYS: Span = Span::new();
    /// `prepare_render` calls skipped: nothing to seed from (no system layer, every archive empty)
    pub static PREPARE_SKIPPED: AtomicU64 = AtomicU64::new(0);
    /// the runtime's `new_render_pipeline_state` (the runtime's content make is inside it)
    pub static STATE: Span = Span::new();
    /// `finish_pipeline` (the driver's creates of the main `VkPipeline`s, both forms)
    pub static FINISH: Span = Span::new();
}

pub fn render(
    device: &rt::Device,
    descriptor: &RenderPipelineDescriptor,
) -> Result<RenderPipelineState, String> {
    crate::archive::Registry::for_device(device)?.prepare_render(device, descriptor);
    let mut held = Vec::new();
    let mut refused = None;
    let began = std::time::Instant::now();
    let raw = device
        .new_render_pipeline_state(descriptor, |samplers| {
            sampler_ids(device, samplers, &mut held, &mut refused)
        });
    timing::STATE.since(began);
    let raw = raw.map_err(|e| refused.unwrap_or_else(|| format!("render pipeline: {e:?}")))?;
    let began = std::time::Instant::now();
    let finished = raw.finish_pipeline();
    timing::FINISH.since(began);
    finished.map_err(|e| format!("render pipeline finish: {e:?}"))?;
    Ok(RenderPipelineState {
        raw,
        ownership: crate::ownership::Ownership::new(held.iter().map(|r| r.owner()).collect()),
    })
}

#[derive(Clone)]
pub struct ComputePipelineState {
    raw: rt::ComputePipelineState,
    pub(crate) ownership: std::sync::Arc<crate::ownership::Ownership>,
}
impl std::ops::Deref for ComputePipelineState {
    type Target = rt::ComputePipelineState;
    fn deref(&self) -> &Self::Target {
        &self.raw
    }
}
#[derive(Clone)]
pub struct RenderPipelineState {
    raw: rt::RenderPipelineState,
    pub(crate) ownership: std::sync::Arc<crate::ownership::Ownership>,
}
impl std::ops::Deref for RenderPipelineState {
    type Target = rt::RenderPipelineState;
    fn deref(&self) -> &Self::Target {
        &self.raw
    }
}
