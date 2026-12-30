/*
 * NativeAdrenoABI v2 (0x4147) bridge for NativeMetal's NativeAdrenoMetalV2 bundle on onyx
 * (Adreno 825 / SM8735).  Userland speaks fixed-size struct methods tunneled behind
 * { uint32 magic 'NTNL', uint32 abi_method, payload } through IOConnectCallStructMethod.
 *
 * BOs live in the same AnnibaleGPUUserClient::fBuffers table as the MSM DRM path, so
 * clientMemoryForType(handle) / freeBuffer() / submit()'s fence bookkeeping are shared.
 * The only backend addition is adreno8_bo_reserve_at(): NativeMetal picks its own GPU VA
 * (NativeAdrenoDeviceClientIova), which the existing bump allocator cannot honour.
 */

#define NAP_TUNNEL_MAGIC          0x4e544e4cu   /* 'NTNL' */
#define NAP_PROBE_METHOD          0xffffffffu
#define NAP_ABI_VERSION           2u

enum {
	napQuery = 1,
	napBoAlloc = 2,
	napBoMap = 3,
	napBoFree = 4,
	napSubmit = 5,
	napWaitFence = 6,
	napGetTimestamp = 7,
	napGetStatus = 8,
	napSetMetadata = 9,
	napGetMetadata = 10,
	napCreateQueue = 11,
	napCloseQueue = 12,
	napBoCpuMap = 13,
	napBoCpuUnmap = 14,
	napGetDeviceInfo = 15,
	napBoImport = 16,
	napSetPriority = 17,
	napNote = 18,
	napSubmitManifest = 19,
	napGetSurfaceGen = 20,
	napSubmitManifestFlex = 21,
};

#define NAP_MAX_BUFFERS           128u
#define NAP_MAX_SCOPED_BUFFERS    160u
#define NAP_METADATA_BYTES        64u
#define NAP_NOTE_WORDS            30u
#ifndef NAP_META_SLOTS
#define NAP_META_SLOTS            1024u
#endif

struct nap_params {
	uint32_t abi_version;
	uint32_t input_bits;
	uint32_t output_bits;
	uint32_t flags;
	uint64_t max_bo_bytes;
};

struct nap_device_info {
	uint32_t chip_id;
	uint32_t gmem_bytes;
	uint64_t gmem_base;
	uint64_t uche_trap_base;
	uint64_t va_start;
	uint64_t va_size;
	uint32_t highest_bank_bit;
	uint32_t ubwc_swizzle;
	uint32_t macrotile_mode;
	uint32_t ubwc_version;
	uint32_t flags;
	uint32_t reserved;
};

struct nap_bo_alloc {
	uint64_t bytes;
	uint32_t align_log2;
	uint32_t contiguous;
};
struct nap_bo_alloc_reply { uint64_t handle; };
struct nap_bo_import { uint64_t address; uint64_t bytes; };

struct nap_bo_map {
	uint64_t handle;
	uint64_t iova;
	uint32_t permissions;
	uint32_t writeback;
	uint32_t shareability;
	uint32_t reserved;
};
struct nap_bo_map_reply { uint64_t iova; };

struct nap_bo_free { uint64_t handle; };
struct nap_bo_cpu_map { uint64_t handle; };
struct nap_bo_cpu_map_reply {
	uint32_t token;
	uint32_t reserved;
	uint64_t bytes;
};
struct nap_bo_cpu_unmap {
	uint64_t handle;
	uint32_t token;
	uint32_t reserved;
};

struct nap_submit_buffer {
	uint64_t handle;
	uint64_t iova;
	uint64_t bytes;
};
struct nap_submit {
	uint32_t buffer_count;
	uint32_t reserved;
	uint64_t queue;
	uint64_t wait_fence;
	uint64_t wait_timeout_ns;
	struct nap_submit_buffer buffers[NAP_MAX_BUFFERS];
};
struct nap_submit_scoped {
	uint32_t buffer_count;
	uint32_t reserved;
	uint64_t queue;
	uint64_t wait_fence;
	uint64_t wait_timeout_ns;
	struct nap_submit_buffer buffers[NAP_MAX_SCOPED_BUFFERS];
};
struct nap_submit_reply { uint64_t fence; };
struct nap_wait_fence {
	uint64_t fence;
	uint64_t timeout_ns;
};
struct nap_timestamp { uint64_t ticks; };
struct nap_status {
	uint64_t faults;
	uint64_t suspends;
};
struct nap_metadata {
	uint64_t handle;
	uint32_t bytes;
	uint32_t reserved;
	uint8_t text[NAP_METADATA_BYTES];
};
struct nap_queue { uint64_t queue; };
struct nap_queue_reply { uint64_t queue; };
struct nap_priority {
	uint32_t foreground;
	uint32_t background;
};
struct nap_note {
	uint32_t kind;
	uint32_t count;
	uint32_t words[NAP_NOTE_WORDS];
};
struct nap_surface_gen_reply { uint64_t gen; };

/* A NativeMetal BO handle is the shared fBuffers slot index + 1, same as MSM DRM handles. */
#define NAP_HANDLE(h) (((h) > 0 && (h) <= GPU_BUFFERS) ? &fBuffers[(h) - 1] : NULL)

bool
AnnibaleGPUUserClient::nativeReserveVaSlot(void)
{
	if (gGPULock == NULL) return false;
	IOLockLock(gGPULock);
	if (fNativeVaSlot < NAP_VA_SLOTS) {
		IOLockUnlock(gGPULock);
		return true;
	}
	uint32_t free_mask = ((1u << NAP_VA_SLOTS) - 1u) & ~gNativeVaSlots;
	if (free_mask != 0) {
		uint32_t slot = (uint32_t) __builtin_ctz(free_mask);
		gNativeVaSlots |= 1u << slot;
		fNativeVaSlot = slot;
	}
	IOLockUnlock(gGPULock);
	return fNativeVaSlot < NAP_VA_SLOTS;
}

void
AnnibaleGPUUserClient::nativeReleaseVaSlot(void)
{
	if (fNativeVaSlot >= NAP_VA_SLOTS || gGPULock == NULL) return;
	IOLockLock(gGPULock);
	if (fNativeVaSlot < NAP_VA_SLOTS) {
		gNativeVaSlots &= ~(1u << fNativeVaSlot);
		fNativeVaSlot = NAP_VA_SLOT_NONE;
	}
	IOLockUnlock(gGPULock);
}

IOReturn
AnnibaleGPUUserClient::nativeAdrenoMethod(IOExternalMethodArguments * args)
{
	const uint8_t * in;
	size_t inSize;
	uint32_t magic, method;
	IOReturn ret = kIOReturnBadArgument;

	if (args == NULL || args->structureInput == NULL || args->structureInputSize < 8 || fBuffers == NULL) {
		return kIOReturnBadArgument;
	}
	memcpy(&magic, args->structureInput, 4);
	memcpy(&method, (const uint8_t *) args->structureInput + 4, 4);
	if (magic != NAP_TUNNEL_MAGIC) {
		return kIOReturnUnsupported;
	}
	if (method == NAP_PROBE_METHOD) {
		return kIOReturnSuccess;        /* transport selector probe */
	}
	in = (const uint8_t *) args->structureInput + 8;
	inSize = (size_t) args->structureInputSize - 8;

#define NAP_IN(type) \
	const struct type * req = (const struct type *) in; \
	if (inSize < sizeof(struct type)) return kIOReturnBadArgument
#define NAP_OUT(type, field) do { \
	if (args->structureOutput == NULL || args->structureOutputSize < sizeof(type)) return kIOReturnBadArgument; \
	memcpy(args->structureOutput, &(field), sizeof(type)); \
	args->structureOutputSize = sizeof(type); \
} while (0)
#define NAP_OUT_ZERO(type, var) \
	struct type var; bzero(&var, sizeof(var)); NAP_OUT(type, var)
#define NAP_OUT_STRUCT(type, var) do { \
	if (args->structureOutput == NULL || args->structureOutputSize < sizeof(var)) return kIOReturnBadArgument; \
	memcpy(args->structureOutput, &(var), sizeof(var)); \
	args->structureOutputSize = sizeof(var); \
} while (0)

	switch (method) {
	case napQuery: {
		NAP_OUT_ZERO(nap_params, p);

		p.abi_version = NAP_ABI_VERSION;
		p.input_bits = 36;
		p.output_bits = 40;
		p.flags = 1;                    /* HOST_IMPORT (bit 0): NativeMetal IOSurface import via BO_IMPORT+BO_MAP */
		p.max_bo_bytes = GPU_BUFFER_MAX;
		NAP_OUT_STRUCT(nap_params, p);
		return kIOReturnSuccess;
	}
	case napGetDeviceInfo: {
		NAP_OUT_ZERO(nap_device_info, d);

		d.chip_id = 0x44030000u;        /* Adreno 825 (a8xx) */
		d.gmem_bytes = 0x260000u;
		d.gmem_base = 0;
		d.uche_trap_base = 0x1fffffffff000ull;
		if (!nativeReserveVaSlot()) {
			IOLog("AnnibaleGPU[native]: no free GPU IOVA slot for pid %d\n", fPid);
			return kIOReturnNoResources;
		}
		d.va_start = NAP_VA_BASE + (uint64_t) fNativeVaSlot * NAP_VA_SLOT_SIZE;
		d.va_size = NAP_VA_SLOT_SIZE;
		d.highest_bank_bit = 16;
		d.ubwc_swizzle = 6;
		d.macrotile_mode = 1;
		d.ubwc_version = 4;
		d.flags = 1;                    /* NativeAdrenoDeviceClientIova */
		NAP_OUT_STRUCT(nap_device_info, d);
		return kIOReturnSuccess;
	}
	case napCreateQueue: {
		struct msm_submitqueue q = {};
		nap_queue_reply rep = {};

		if (inSize < sizeof(nap_queue)) return kIOReturnBadArgument;
		NAP_IN(nap_queue);
		(void) req;
		ret = submitQueueNew(&q);
		if (ret != kIOReturnSuccess) return ret;
		rep.queue = q.id;
		NAP_OUT_STRUCT(nap_queue_reply, rep);
		return kIOReturnSuccess;
	}
	case napCloseQueue: {
		if (inSize < sizeof(nap_queue)) return kIOReturnBadArgument;
		NAP_IN(nap_queue);
		if (req->queue == 0) return kIOReturnBadArgument;
		return submitQueueClose((uint32_t) req->queue);
	}
	case napBoAlloc: {
		IOReturn error = kIOReturnSuccess;
		IOBufferMemoryDescriptor * memory;
		struct gpu_garbage garbage = {};
		struct gpu_buffer * b = NULL;
		nap_bo_alloc_reply rep = {};
		uint64_t size;

		if (inSize < sizeof(nap_bo_alloc)) return kIOReturnBadArgument;
		NAP_IN(nap_bo_alloc);
		size = round_page_64(req->bytes);
		if (size == 0 || size > GPU_BUFFER_MAX || req->align_log2 > 24 || req->align_log2 < 12) {
			return kIOReturnBadArgument;
		}
		if (req->contiguous != 0) {
			/* onyx BOs are physically scattered IOBufferMemoryDescriptor pages; GPU only needs page mapping */
		}
		memory = IOBufferMemoryDescriptor::inTaskWithOptions(TASK_NULL, kIODirectionInOut | kIOMemoryPageable |
		    (gGPUCached ? 0 : kIOMapWriteCombineCache), (vm_size_t) size, PAGE_SIZE);
		if (memory == NULL) return kIOReturnNoMemory;
		error = memory->setOwnership(fTask, kIOMemoryLedgerTagGraphics, VM_LEDGER_FLAG_FROM_KERNEL);
		error = memory->prepare();
		if (error != kIOReturnSuccess) {
			memory->release();
			return kIOReturnNoMemory;
		}
		if (!gGPUCoherent) {
			gpuPagesToMemory(memory, size, true);
		}
		gpuLockIoctl(napBoAlloc);
		if (gGPUReported || !annibale_gpu_ready()) {
			static uint32_t diag18_notready_logs;
			if (diag18_notready_logs++ < 16) {
				IOLog("AnnibaleGPU[diag18]: BO_ALLOC not-ready pid=%d slot=%u "
				    "gGPUReported=%d ready=%d accepting=%d size=%llu align_log2=%u\n",
				    fPid, fNativeVaSlot, (int)gGPUReported,
				    (int)annibale_gpu_ready(), (int)annibale_gpu_accepting(),
				    (unsigned long long)size, req->align_log2);
			}
			IOLockUnlock(gGPULock);
			memory->release();
			return kIOReturnNotReady;
		}
		for (uint32_t n = 0; n < GPU_BUFFERS; n++) {
			uint32_t i = (fNextBuffer + n) % GPU_BUFFERS;

			if (fBuffers[i].memory == NULL) {
				b = &fBuffers[i];
				bzero(b, sizeof(*b));
				b->memory = memory;
				b->size = size;
				b->flags = 0;
				b->pooled = false;
				b->address = 0;
				fNextBuffer = i + 1;
				fNativeAllocs++;
				rep.handle = (uint64_t) i + 1;
				fBufferCount++;
				fBufferBytes += size;
				break;
			}
		}
		IOLockUnlock(gGPULock);
		gpuGarbageFlush(&garbage);
		if (b == NULL) {
			memory->release();
			return kIOReturnNoResources;
		}
		if (fNativeAllocs <= 8) {
			IOLog("AnnibaleGPU[native]: bo alloc %llu bytes -> handle %llu\n", size, rep.handle);
		}
		NAP_OUT_STRUCT(nap_bo_alloc_reply, rep);
		return kIOReturnSuccess;
	}
	case napBoMap: {
		struct gpu_buffer * b;
		nap_bo_map_reply rep = {};
		uint32_t refusal = 0;
		uint64_t address = 0;

		if (inSize < sizeof(nap_bo_map)) return kIOReturnBadArgument;
		NAP_IN(nap_bo_map);
		gpuLockIoctl(napBoMap);
		b = NAP_HANDLE(req->handle);
		if (b == NULL || b->memory == NULL || b->surface != NULL) {
			IOLockUnlock(gGPULock);
			return kIOReturnBadArgument;
		}
		if ((req->iova & PAGE_MASK) != 0 || (req->permissions & 1u) == 0) {
			IOLockUnlock(gGPULock);
			return kIOReturnBadArgument;
		}
		if ((b->flags & MSM_BO_GPU_READONLY) != 0 && (req->permissions & 2u) != 0) {
			IOLockUnlock(gGPULock);
			IOLog("AnnibaleGPU[native]: bo map handle %llu requests write on read-only backing\n", req->handle);
			return kIOReturnNotWritable;
		}
		if (b->address != 0) {
			if (b->address != req->iova) {
				IOLockUnlock(gGPULock);
				return kIOReturnBusy;
			}
			rep.iova = b->address;
			IOLockUnlock(gGPULock);
			NAP_OUT_STRUCT(nap_bo_map_reply, rep);
			return kIOReturnSuccess;
		}
		if (gGPUReported || !annibale_gpu_ready()) {
			IOLockUnlock(gGPULock);
			return kIOReturnNotReady;
		}
		if (req->iova != 0) {
			address = annibale_gpu_address_at(req->iova, b->size, &refusal);
		} else {
			address = annibale_gpu_address(b->size, &refusal);
		}
		if (address == 0) {
			IOLockUnlock(gGPULock);
			IOLog("AnnibaleGPU[native]: bo map handle %llu iova %#llx refused (%u)\n", req->handle, req->iova, refusal);
			return refusal == GPU_REFUSE_NO_RANGE ? kIOReturnNoSpace :
			    refusal == GPU_REFUSE_NO_TABLE ? kIOReturnVMError : kIOReturnNotReady;
		}
		bool mapped = true;
		bool readOnly = (req->permissions & 2u) == 0 || (b->flags & MSM_BO_GPU_READONLY) != 0;
		addr64_t phys = 0;
		IOByteCount length = 0;

		for (uint64_t offset = 0; offset < b->size && mapped; offset += 4096, phys += 4096, length -= 4096) {
			if (length < 4096) {
				phys = b->memory->getPhysicalSegment(offset, &length, kIOMemoryMapperNone);
				mapped = phys != 0 && (phys & 4095) == 0 && length >= 4096;
			}
			mapped = mapped && annibale_gpu_map(address + offset, phys, readOnly);
		}
		mapped = annibale_gpu_mapped() && mapped;
		if (!mapped) {
			(void) gpuReleaseMapping(address, b->size);
			IOLockUnlock(gGPULock);
			IOLog("AnnibaleGPU[native]: bo map handle %llu (%llu bytes) could not enter SMMU\n", req->handle, b->size);
			return kIOReturnNotReady;
		}
		b->address = address;
		b->flags = readOnly ? MSM_BO_GPU_READONLY : 0;
		b->seen = true;
		rep.iova = address;
		uint64_t mappedSize = b->size;
		static uint32_t readonlyMapLogs;
		IOLockUnlock(gGPULock);
		if (fNativeAllocs <= 8 || mappedSize >= (4u << 20) ||
		    (readOnly && readonlyMapLogs++ < 8)) {
			IOLog("AnnibaleGPU[native]: bo map handle %llu %llu bytes at %#llx ro=%u\n",
			    req->handle, mappedSize, address, readOnly ? 1u : 0u);
		}
		NAP_OUT_STRUCT(nap_bo_map_reply, rep);
		return kIOReturnSuccess;
	}
	case napBoFree: {
		uint64_t handle;

		if (inSize < sizeof(nap_bo_free)) return kIOReturnBadArgument;
		NAP_IN(nap_bo_free);
		handle = req->handle;
		if (handle == 0 || handle > GPU_BUFFERS) return kIOReturnBadArgument;
		if (fNativeMeta != NULL) {
			for (uint32_t i = 0; i < NAP_META_SLOTS; i++) {
				if (fNativeMeta[i].handle == handle) {
					fNativeMeta[i].handle = 0;
				}
			}
		}
		/* Without the manifest path the kernel does not know which data BOs a submission
		 * referenced; keep a freed BO until the latest native submission has retired. */
		gpuLockIoctl(napBoFree);
		struct gpu_buffer * fb = NAP_HANDLE(handle);
		if (fb != NULL && fNativeLastFence != 0) {
			fb->fence = fNativeLastFence;
		}
		IOLockUnlock(gGPULock);
		return gemClose((uint32_t) handle);
	}
	case napBoCpuMap: {
		struct gpu_buffer * b;
		nap_bo_cpu_map_reply rep = {};

		if (inSize < sizeof(nap_bo_cpu_map)) return kIOReturnBadArgument;
		NAP_IN(nap_bo_cpu_map);
		gpuLockIoctl(napBoCpuMap);
		b = NAP_HANDLE(req->handle);
		if (b == NULL || b->memory == NULL) {
			IOLockUnlock(gGPULock);
			return kIOReturnBadArgument;
		}
		rep.token = (uint32_t) req->handle;      /* clientMemoryForType(handle) returns b->memory */
		rep.bytes = b->size;
		IOLockUnlock(gGPULock);
		NAP_OUT_STRUCT(nap_bo_cpu_map_reply, rep);
		return kIOReturnSuccess;
	}
	case napBoCpuUnmap: {
		if (inSize < sizeof(nap_bo_cpu_unmap)) return kIOReturnBadArgument;
		return kIOReturnSuccess;
	}
	case napSubmit:
	case napSubmitManifest:
	case napSubmitManifestFlex: {
		/* Fill these after validation below; only the plain Submit is accepted for now. */
		uint32_t bufferCount = 0, reserved = 0;
		uint64_t queue = 0, waitFence = 0, waitTimeoutNs = 0;
		const struct nap_submit_buffer * bufs = NULL;
		uint64_t addresses[GPU_SUBMIT_CMDS];
		uint32_t words[GPU_SUBMIT_CMDS], count = 0;
		struct gpu_garbage garbage = {};
		nap_submit_reply rep = {};
		int32_t slot;
		uint32_t fence;

		if (method == napSubmit) {
			if (inSize < sizeof(nap_submit)) return kIOReturnBadArgument;
			const struct nap_submit * s = (const struct nap_submit *) in;
			bufferCount = s->buffer_count;
			reserved = s->reserved;
			queue = s->queue;
			waitFence = s->wait_fence;
			waitTimeoutNs = s->wait_timeout_ns;
			bufs = s->buffers;
		} else if (method == napSubmitManifest) {
			/* manifest base is the 3104-byte Submit prefix (or 3144-byte scoped prefix) */
			if (inSize < sizeof(nap_submit)) return kIOReturnBadArgument;
			const struct nap_submit * s = (const struct nap_submit *) in;
			bufferCount = s->buffer_count;
			reserved = s->reserved;
			queue = s->queue;
			waitFence = s->wait_fence;
			waitTimeoutNs = s->wait_timeout_ns;
			bufs = s->buffers;
		} else {
			return kIOReturnUnsupported;
		}
		if (bufferCount == 0 || bufferCount > GPU_SUBMIT_CMDS || (reserved & ~0u) != 0) {
			return kIOReturnBadArgument;
		}
		gpuLockIoctl(method);
		if (gGPUReported || !annibale_gpu_ready()) {
			IOLockUnlock(gGPULock);
			return kIOReturnNotReady;
		}
		if (waitFence != 0) {
			bool ok;

			if (waitTimeoutNs == 0) {
				ok = annibale_gpu_done((uint32_t) waitFence);
			} else {
				uint64_t ms = (waitTimeoutNs + NSEC_PER_MSEC - 1) / NSEC_PER_MSEC;
				if (ms > GPU_PATIENCE_MS) ms = GPU_PATIENCE_MS;
				if (ms == 0) ms = 1;
				ok = gpuWait((uint32_t) waitFence, ms);
			}
			if (!ok) {
				IOLockUnlock(gGPULock);
				return kIOReturnTimeout;
			}
		}
		slot = submitQueueSlot((uint32_t) queue);
		if (slot < 0) {
			IOLockUnlock(gGPULock);
			IOLog("AnnibaleGPU[native]: submit on unknown queue %llu\n", queue);
			return kIOReturnBadArgument;
		}
		for (uint32_t i = 0; i < bufferCount; i++) {
			struct gpu_buffer * b = NAP_HANDLE(bufs[i].handle);
			uint64_t address, offset, bytes;

			if (b == NULL || b->memory == NULL || b->address == 0) {
				IOLockUnlock(gGPULock);
				IOLog("AnnibaleGPU[native]: submit buffer %u handle %llu is not mapped\n", i, bufs[i].handle);
				return kIOReturnBadArgument;
			}
			address = bufs[i].iova != 0 ? bufs[i].iova : b->address;
			bytes = bufs[i].bytes;
			if (address < b->address || bytes == 0 || (bytes & 3) != 0) {
				IOLockUnlock(gGPULock);
				return kIOReturnBadArgument;
			}
			offset = address - b->address;
			if (offset > b->size || bytes > b->size - offset) {
				IOLockUnlock(gGPULock);
				return kIOReturnBadArgument;
			}
			if (!gGPUCoherent && b->seen && gGPUCached) {
				gpuPagesToMemory(b->memory, b->size, false);
			}
			addresses[count] = address;
			words[count++] = (uint32_t) (bytes / 4);
		}
		annibale_gpu_to_memory(NULL, 0);
		fence = annibale_gpu_submit_slot(slot, addresses, words, count);
		if (fence == 0) {
			static uint32_t diag19_submit0_logs;
			if (diag19_submit0_logs++ < 8) {
				IOLog("[diag19] SUBMIT FENCE0 pid=%d slot=%u ibs=%u reported=%d ready=%d\n",
				    fPid, fNativeVaSlot, count, (int)gGPUReported, (int)annibale_gpu_ready());
			}
		}
		if (fence == 0 && !gGPUReported) {
			annibale_gpu_report("the ring is full");
			gGPUReported = !annibale_gpu_recover();
			if (!gGPUReported) {
				fence = annibale_gpu_submit_slot(slot, addresses, words, count);
			}
		}
		if (fence == 0) {
			gGPUReported = true;
			IOLockUnlock(gGPULock);
			return kIOReturnNotReady;
		}
		fNativeLastFence = fence;
		for (uint32_t i = 0; i < bufferCount; i++) {
			struct gpu_buffer * b = NAP_HANDLE(bufs[i].handle);

			if (b != NULL) {
				b->fence = fence;
			}
		}
		reap(&garbage, GPU_REAP_SUBMIT_BUDGET);
		IOLockUnlock(gGPULock);
		gpuGarbageFlush(&garbage);
		if (fNativeSubmits++ < 4) {
			IOLog("AnnibaleGPU[native]: submit fence %u queue %llu: %u IBs, first %#llx, %u words\n",
			    fence, queue, count, addresses[0], words[0]);
		}
		rep.fence = fence;
		NAP_OUT_STRUCT(nap_submit_reply, rep);
		return kIOReturnSuccess;
	}
	case napWaitFence: {
		nap_wait_fence * w = (nap_wait_fence *) in;
		bool ok;

		if (inSize < sizeof(nap_wait_fence)) return kIOReturnBadArgument;
		if (w->fence == 0) return kIOReturnBadArgument;
		gpuLockIoctl(napWaitFence);
		if (gGPUReported || !annibale_gpu_ready()) {
			IOLockUnlock(gGPULock);
			return kIOReturnNotReady;
		}
		if (w->timeout_ns == 0) {
			ok = annibale_gpu_done((uint32_t) w->fence);
		} else {
			uint64_t ms = (w->timeout_ns + NSEC_PER_MSEC - 1) / NSEC_PER_MSEC;
			if (ms > GPU_PATIENCE_MS) ms = GPU_PATIENCE_MS;
			if (ms == 0) ms = 1;
			ok = gpuWait((uint32_t) w->fence, ms);
		}
		IOLockUnlock(gGPULock);
		return ok ? kIOReturnSuccess : kIOReturnTimeout;
	}
	case napGetTimestamp: {
		nap_timestamp t = {};

		t.ticks = mach_absolute_time();
		NAP_OUT_STRUCT(nap_timestamp, t);
		return kIOReturnSuccess;
	}
	case napGetStatus: {
		nap_status st = {};
		int32_t slot = 0;

		for (uint32_t i = 0; i < GPU_CLIENT_QUEUES; i++) {
			if (fQueues[i].id != 0) {
				slot = fQueues[i].slot;
				break;
			}
		}
		gpuLockIoctl(napGetStatus);
		if (annibale_gpu_ready()) {
			st.faults = annibale_gpu_context_faults(slot);
		}
		st.suspends = gGPUReported ? 1 : 0;
		IOLockUnlock(gGPULock);
		NAP_OUT_STRUCT(nap_status, st);
		return kIOReturnSuccess;
	}
	case napSetMetadata: {
		nap_metadata * m = (nap_metadata *) in;
		uint32_t slot = NAP_META_SLOTS;

		if (inSize < sizeof(nap_metadata)) return kIOReturnBadArgument;
		if (m->bytes > NAP_METADATA_BYTES) return kIOReturnBadArgument;
		gpuLockIoctl(napSetMetadata);
		if (NAP_HANDLE(m->handle) == NULL) {
			IOLockUnlock(gGPULock);
			return kIOReturnBadArgument;
		}
		if (fNativeMeta != NULL) {
			for (uint32_t i = 0; i < NAP_META_SLOTS; i++) {
				if (fNativeMeta[i].handle == m->handle) {
					slot = i;
					break;
				}
				if (fNativeMeta[i].handle == 0 && slot == NAP_META_SLOTS) {
					slot = i;
				}
			}
			if (slot == NAP_META_SLOTS) {
				slot = fNativeNextMeta++ % NAP_META_SLOTS;
			}
			fNativeMeta[slot].handle = m->handle;
			fNativeMeta[slot].bytes = m->bytes;
			memcpy(fNativeMeta[slot].text, m->text, m->bytes);
		}
		IOLockUnlock(gGPULock);
		return kIOReturnSuccess;
	}
	case napGetMetadata: {
		nap_metadata rep = {};

		if (inSize < sizeof(nap_metadata)) return kIOReturnBadArgument;
		const struct nap_metadata * m = (const struct nap_metadata *) in;
		if (m->bytes > NAP_METADATA_BYTES) return kIOReturnBadArgument;
		rep.handle = m->handle;
		rep.bytes = 0;
		gpuLockIoctl(napGetMetadata);
		if (fNativeMeta != NULL) {
			for (uint32_t i = 0; i < NAP_META_SLOTS; i++) {
				if (fNativeMeta[i].handle == m->handle) {
					uint32_t n = fNativeMeta[i].bytes;
					if (n > m->bytes) n = m->bytes;
					rep.bytes = n;
					memcpy(rep.text, fNativeMeta[i].text, n);
					break;
				}
			}
		}
		IOLockUnlock(gGPULock);
		return kIOReturnSuccess;
	}
	case napGetSurfaceGen: {
		nap_surface_gen_reply rep = {};

		rep.gen = 0;
		NAP_OUT_STRUCT(nap_surface_gen_reply, rep);
		return kIOReturnSuccess;
	}
	case napBoImport: {
		IOReturn error = kIOReturnSuccess;
		IOMemoryDescriptor * memory;
		struct gpu_garbage garbage = {};
		struct gpu_buffer * b = NULL;
		nap_bo_alloc_reply rep = {};
		uint64_t size;
		bool readOnly = false;

		if (inSize < sizeof(nap_bo_import)) return kIOReturnBadArgument;
		NAP_IN(nap_bo_import);
		size = req->bytes;
		if (size == 0 || size > GPU_BUFFER_MAX || (req->address & 4095) != 0 || (size & 4095) != 0 ||
		    req->address > UINT64_MAX - size) {
			return kIOReturnBadArgument;
		}
		memory = IOMemoryDescriptor::withAddressRange((mach_vm_address_t) req->address, (vm_size_t) size,
		    kIODirectionInOut, fTask);
		if (memory == NULL) return kIOReturnNoMemory;
		error = memory->prepare();
		if (error == KERN_PROTECTION_FAILURE) {
			memory->release();
			memory = IOMemoryDescriptor::withAddressRange((mach_vm_address_t) req->address, (vm_size_t) size,
			    kIODirectionOut, fTask);
			if (memory == NULL) return kIOReturnNoMemory;
			error = memory->prepare();
			readOnly = true;
		}
		if (error != kIOReturnSuccess) {
			IOLog("AnnibaleGPU[native]: bo import %llu bytes at %#llx cannot be wired: %#x\n",
			    size, req->address, error);
			memory->release();
			return error;
		}
		gpuLockIoctl(napBoImport);
		if (gGPUReported || !annibale_gpu_ready()) {
			IOLockUnlock(gGPULock);
			memory->release();
			return kIOReturnNotReady;
		}
		for (uint32_t n = 0; n < GPU_BUFFERS; n++) {
			uint32_t i = (fNextBuffer + n) % GPU_BUFFERS;

			if (fBuffers[i].memory == NULL) {
				b = &fBuffers[i];
				bzero(b, sizeof(*b));
				b->memory = memory;
				b->size = size;
				b->flags = readOnly ? MSM_BO_GPU_READONLY : 0;
				b->pooled = false;
				b->address = 0;
				fNextBuffer = i + 1;
				rep.handle = (uint64_t) i + 1;
				fBufferCount++;
				fBufferBytes += size;
				break;
			}
		}
		IOLockUnlock(gGPULock);
		gpuGarbageFlush(&garbage);
		if (b == NULL) {
			memory->release();
			return kIOReturnNoResources;
		}
		static uint32_t importLogs;
		if (importLogs++ < 16 || size >= (4u << 20)) {
			IOLog("AnnibaleGPU[native]: bo import %llu bytes at %#llx -> handle %llu%s\n",
			    size, req->address, rep.handle, readOnly ? " (ro)" : "");
		}
		NAP_OUT_STRUCT(nap_bo_alloc_reply, rep);
		return kIOReturnSuccess;
	}
	case napSetPriority: {
		if (inSize < sizeof(nap_priority)) return kIOReturnBadArgument;
		const struct nap_priority * p = (const struct nap_priority *) in;
		if (p->foreground > 5 || p->background > 5 || p->foreground == 3) return kIOReturnBadArgument;
		fNativePriorityFg = p->foreground;
		fNativePriorityBg = p->background;
		return kIOReturnSuccess;
	}
	case napNote: {
		if (inSize < sizeof(nap_note)) return kIOReturnBadArgument;
		return kIOReturnSuccess;
	}
	default:
		return kIOReturnUnsupported;
	}
#undef NAP_IN
#undef NAP_OUT
#undef NAP_OUT_ZERO
#undef NAP_OUT_STRUCT
}