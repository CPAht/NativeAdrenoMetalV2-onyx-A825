/* AnnibaleGPU C ABI backed by the SM8750 Adreno 830 driver. */
#include "../adreno8/adreno8_private.h"
#include "../adreno8/adreno8_memory_private.h"
#include "../adreno8/adreno8_secure_private.h"
#include "../adreno8/adreno8_smmu_private.h"
#include "../adreno8/adreno8_bo_private.h"
#include "../adreno8/adreno8_context_private.h"
#include "../adreno8/adreno8_hwsched_private.h"
#include "../adreno8/adreno8_gpu_private.h"
#include "../adreno8/adreno8_zap_private.h"
#include <sys/annibale_input.h>
#ifdef KERNEL
#include <sys/proc.h>
#endif

extern bool AnnibaleGPUStart(void);

uint32_t gpu_va;
uint32_t gpu_log;

bool
adreno8_step_service(void)
{
	if (!annibale_platform_is_gpu() || !adreno8_gpu8_keep || adreno8_gpu8_return) {
		adreno8_say("adreno8: AnnibaleGPU requires the annibale platform, keep=1 and return=0\n");
		return false;
	}
	if (!adreno8_bo_enable()) {
		adreno8_say("adreno8: AnnibaleGPU external BO enable was refused\n");
		return false;
	}
	adreno8_hfi_irq_attach();
	gpu_va = 0; /* The shared address space has no per-client placement or BO-count query. */
	PE_parse_boot_argn("gpu_log", &gpu_log, sizeof(gpu_log));
	if (!AnnibaleGPUStart()) {
		adreno8_say("adreno8: AnnibaleGPU service registration failed\n");
		adreno8_bo_stop();
		return false;
	}
	adreno8_memory_set_recover_armed(adreno8_gpu_recover_enabled);
	if (adreno8_gpu8_ifpc) {
		adreno8_gpu_oob_release();
	}
	adreno8_say("adreno8: AnnibaleGPU registered with A830 BOs and standard HWSCHED submission\n");
	return true;
}

bool
annibale_gpu_ready(void)
{
	return annibale_platform_is_gpu() && adreno8_bo_ready();
}

/* Without the health check annibale_gpu_ready() runs: safe to ask with no lock held. */
bool
annibale_gpu_accepting(void)
{
	return annibale_platform_is_gpu() && adreno8_bo_enabled();
}

bool
annibale_gpu_parameter(uint32_t which, uint64_t *value)
{
	if (!annibale_platform_is_gpu() || !value || !adreno8_bo_ready()) {
		return false;
	}
	switch (which) {
	case 0x01: *value = 825; break;                 /* GPU_ID: Adreno 825 (SM8735, onyx) */
	case 0x02: *value = 0x260000; break;            /* GMEM_SIZE: Adreno 825 2432 KiB (hakios onyx) */
	case 0x03: *value = 0x44030000; break;          /* CHIP_ID: Adreno 825 gen8_6_0 on onyx */
	case 0x04: *value = adreno8_gx_hz[adreno8_gx_count - 1]; break; /* MAX_FREQ: the fastest speed of the table */
	case 0x06: *value = 0; break;                   /* GMEM_BASE: hakios onyx reports 0; UCHE range min is 0x04000000 */
	case 0x07: *value = 1; break;                   /* PRIORITIES: one ring priority as hakios onyx */
	case 0x08:                                      /* PP_PGTABLE */
	case 0x09:                                      /* FAULTS: unhealthy state is rejected above */
	case 0x0a:                                      /* SUSPENDS: no suspend transition */
	case 0x0e: *value = ADRENO8_GPU_BO_START; break; /* VA_START: adreno8_memory_private.h */
	case 0x0f: *value = ADRENO8_GPU_BO_END - ADRENO8_GPU_BO_START; break; /* VA_SIZE: 12 GiB */
	case 0x11: *value = 0; break;                   /* RAYTRACING: unavailable */
	case 0x10: *value = 16; break;                  /* HIGHEST_BANK_BIT: gen8_0_0 onyx */
	case 0x12: *value = 6; break;                   /* UBWC_SWIZZLE: GEN8_SP_NC_MODE_CNTL / RB_CCU */
	case 0x13: *value = 1; break;                   /* MACROTILE_MODE: hakios onyx */
	case 0x14: *value = 0x1fffffffff000ULL; break;  /* UCHE_TRAP_BASE: GPU setup */
	default: return false;
	}
	return true;
}

uint64_t
annibale_gpu_address(uint64_t size, uint32_t *refusal)
{
	if (!annibale_platform_is_gpu()) {
		*refusal = ADRENO8_BO_REFUSE_NOT_READY;
		return 0;
	}
	return adreno8_bo_reserve(size, refusal);
}

/* NativeAdrenoABI v2 (NativeMetal): reserve an exact GPU address that userland chose. */
uint64_t
annibale_gpu_address_at(uint64_t want, uint64_t size, uint32_t *refusal)
{
	if (!annibale_platform_is_gpu()) {
		*refusal = ADRENO8_BO_REFUSE_NOT_READY;
		return 0;
	}
	return adreno8_bo_reserve_at(want, size, refusal);
}

void
annibale_gpu_address_free(uint64_t address, uint64_t size)
{
	if (annibale_platform_is_gpu()) {
		(void)adreno8_bo_release(address, size);
	}
}

void
annibale_gpu_space(uint64_t *used, uint32_t *live, uint64_t *largest, unsigned *holes,
    unsigned *most, uint64_t *lost, uint32_t *refused)
{
	*used = *largest = *lost = 0;
	*live = *holes = *most = *refused = 0;
}

bool
annibale_gpu_map(uint64_t address, uint64_t phys, bool read_only)
{
	return annibale_platform_is_gpu() && adreno8_bo_map(address, phys, read_only);
}

bool
annibale_gpu_mapped(void)
{
	return annibale_platform_is_gpu() && adreno8_bo_commit();
}

bool
annibale_gpu_unmap(uint64_t address, uint64_t size)
{
	return annibale_platform_is_gpu() && adreno8_bo_unmap(address, size);
}

void
annibale_gpu_to_memory(void *start, uint64_t size)
{
	if (annibale_platform_is_gpu()) {
		adreno8_to_memory((vm_offset_t)start, size);
	}
}

static bool
annibale_gpu_caller_is_compositor(void)
{
	char who[24] = "";

	proc_selfname(who, sizeof(who));
	return strcmp(who, "backboardd") == 0;
}

static uint32_t
annibale_gpu_caller_slot(void)
{
	if (!adreno8_gpu8_preempt) {
		return ADRENO8_CONTEXT_SLOT_HIGH;
	}
	return annibale_gpu_caller_is_compositor() ?
	    ADRENO8_CONTEXT_SLOT_HIGH : ADRENO8_CONTEXT_SLOT_NORMAL;
}

int32_t
annibale_gpu_context_acquire(uint32_t prio)
{
	if (!annibale_platform_is_gpu() || !adreno8_bo_ready()) {
		return -1;
	}
	if (!adreno8_gpu8_preempt) {
		return (int32_t)ADRENO8_CONTEXT_SLOT_HIGH;
	}
	return adreno8_context_acquire(prio, annibale_gpu_caller_is_compositor(), proc_selfpid());
}

void
annibale_gpu_context_release(int32_t slot)
{
	if (slot < 0 || !annibale_platform_is_gpu()) {
		return;
	}
	adreno8_context_release((uint32_t)slot);
}

bool
annibale_gpu_context_healthy(int32_t slot)
{
	if (!annibale_platform_is_gpu() || !adreno8_bo_ready()) {
		return false;
	}
	if (slot < 0) {
		return true;
	}
	return adreno8_context_healthy((uint32_t)slot);
}

uint32_t
annibale_gpu_context_faults(int32_t slot)
{
	if (slot < 0 || !annibale_platform_is_gpu()) {
		return 0u;
	}
	return adreno8_context_faults((uint32_t)slot);
}

uint32_t
annibale_gpu_submit_slot(int32_t slot, const uint64_t *addresses, const uint32_t *words, uint32_t count)
{
	static uint32_t submit_logs;
	uint32_t fence;

	if (!annibale_platform_is_gpu() || !adreno8_bo_ready()) {
		return 0;
	}
	adreno8_speed_tick();
	if (!adreno8_gpu8_preempt) {
		fence = adreno8_context_submit(addresses, words, count);
	} else {
		uint32_t resolved = slot >= 0 ? (uint32_t)slot : annibale_gpu_caller_slot();
		fence = adreno8_context_submit_slot(resolved, addresses, words, count);
	}
	if (submit_logs++ < 8) {
		adreno8_say("[A8-SUBMIT] count=%u ib0=%#llx words0=%#x fence=%u\n",
		    count, (addresses != NULL && count != 0) ? addresses[0] : 0ULL,
		    (words != NULL && count != 0) ? words[0] : 0u, fence);
	}
	return fence;
}

uint32_t
annibale_gpu_submit(const uint64_t *addresses, const uint32_t *words, uint32_t count)
{
	return annibale_gpu_submit_slot(-1, addresses, words, count);
}

bool
annibale_gpu_done(uint32_t fence)
{
	return annibale_platform_is_gpu() && adreno8_bo_ready() && adreno8_context_done(fence);
}

uint32_t
annibale_gpu_irqs(void)
{
	return annibale_platform_is_gpu() ? adreno8_hfi_irq_count() : 0;
}

void
annibale_gpu_pause(uint32_t seen, uint32_t poll_us, uint32_t longest_us)
{
	if (annibale_platform_is_gpu()) {
		adreno8_hfi_irq_pause(seen, poll_us, longest_us);
	} else {
		delay_for_interval(poll_us, NSEC_PER_USEC);
	}
}

uint32_t
annibale_gpu_retired(void)
{
	return annibale_platform_is_gpu() ? adreno8_context_retired() : 0;
}

uint32_t
annibale_gpu_retired_for(uint32_t fence)
{
	return annibale_platform_is_gpu() ? adreno8_context_retired_for(fence) : 0;
}

bool
annibale_gpu_progress(uint64_t *sig)
{
	return annibale_platform_is_gpu() && sig != NULL && adreno8_gpu_cp_progress(sig);
}

uint32_t
annibale_gpu_last_for(int32_t slot)
{
	if (!annibale_platform_is_gpu()) {
		return 0;
	}
	if (!adreno8_gpu8_preempt) {
		return adreno8_context_last();
	}
	uint32_t resolved = slot >= 0 ? (uint32_t)slot : annibale_gpu_caller_slot();
	return adreno8_context_last_slot(resolved);
}

uint32_t
annibale_gpu_last(void)
{
	return annibale_gpu_last_for(-1);
}

uint32_t
annibale_gpu_depth_target(int32_t slot, uint32_t depth)
{
	if (!annibale_platform_is_gpu() || !depth) {
		return 0;
	}
	if (!adreno8_gpu8_preempt) {
		uint32_t last = adreno8_context_last();
		return last >= depth ? last - depth + 1u : 0u;
	}
	uint32_t resolved = slot >= 0 ? (uint32_t)slot : annibale_gpu_caller_slot();
	return adreno8_context_depth_target(resolved, depth);
}

void
annibale_gpu_speed(uint32_t *mhz, uint32_t *changes)
{
	*mhz = *changes = 0;
	if (annibale_platform_is_gpu()) {
		adreno8_speed_state(mhz, changes);
	}
}

void
annibale_gpu_busy_total(uint64_t *microseconds)
{
	uint64_t total = annibale_platform_is_annibale() ?
	    __atomic_load_n(&adreno8_retired_total, __ATOMIC_RELAXED) : 0;
	*microseconds = total * 10 / 192;
}

void
annibale_gpu_speed_idle(void)
{
	if (annibale_platform_is_gpu() && adreno8_bo_ready()) {
		adreno8_speed_idle_tick();
	}
}

void
annibale_gpu_worked(uint64_t *microseconds, uint32_t *submissions, uint32_t by[7])
{
	if (!annibale_platform_is_gpu()) {
		*microseconds = 0;
		*submissions = 0;
		for (unsigned i = 0; i < 7; i++) {
			by[i] = 0;
		}
		return;
	}
	adreno8_hfi_worked(microseconds, submissions, by);
}

void
annibale_gpu_report(const char *why)
{
	static uint32_t diag19_reports;

	if (!annibale_platform_is_gpu()) {
		return;
	}
	if (diag19_reports++ < 8) {
		adreno8_say("[diag19] GPU REPORT why=%s last=%u retired=%u smmu_fault=%u\n",
		    why, adreno8_context_last(), adreno8_context_retired(), adreno8_gpu_faulted());
		annibale_gpu_diag21("GPU_REPORT why=%s last=%u retired=%u smmu_fault=%u",
		    why, adreno8_context_last(), adreno8_context_retired(), adreno8_gpu_faulted());
	}
	adreno8_hfi_diag_snapshot("report");
	adreno8_say("adreno8: AnnibaleGPU %s; last timestamp %u, retired %u; SMMU fault %u\n",
	    why, adreno8_context_last(), adreno8_context_retired(), adreno8_gpu_faulted());
	for (unsigned i = 0; i < 30 && adreno8_hfi_poll(); i++) {
		adreno8_sleep_us(100000);
	}
	adreno8_gpu_hang_dump();
}

static const char *diag19_recover_stage = "none";

static bool
annibale_gpu_recover_abort(bool *terminal)
{
	adreno8_say("[diag19] GPU RECOVER ABORT stage=%s enabled=%d\n",
	    diag19_recover_stage, (int)adreno8_gpu_recover_enabled);
	annibale_gpu_diag21("RECOVER_ABORT stage=%s enabled=%d fault_bits=%#x",
	    diag19_recover_stage, (int)adreno8_gpu_recover_enabled, adreno8_memory_fault_bits());
	*terminal = true;
	adreno8_memory_set_recover_armed(false);
	adreno8_bo_stop();
	return false;
}

bool
annibale_gpu_recover(void)
{
	static bool recover_busy, recover_terminal;

	if (!annibale_platform_is_gpu()) {
		return false;
	}
	diag19_recover_stage = "gate";
	if (!adreno8_gpu_recover_enabled || recover_busy || recover_terminal) {
		return annibale_gpu_recover_abort(&recover_terminal);
	}
	diag19_recover_stage = "preflight";
	recover_busy = true;
	if (!adreno8_cx_ready() || adreno8_secure_lost() || !adreno8_zap_ready() ||
	    (adreno8_secure_space.is_on && adreno8_space_faulted(&adreno8_secure_space)) ||
	    (adreno8_gmu_space.is_on && adreno8_space_faulted(&adreno8_gmu_space)) ||
	    (adreno8_gpu_space.is_on &&
	    (!adreno8_space_clear_fault(&adreno8_gpu_space) || !adreno8_space_sync(&adreno8_gpu_space))) ||
	    !adreno8_memory_reset_for_recovery()) {
		recover_busy = false;
		return annibale_gpu_recover_abort(&recover_terminal);
	}
	adreno8_hfi_reset_for_recovery();
	adreno8_hwsched_reset_for_recovery();
	adreno8_gpu_reset_for_recovery();
	adreno8_context_reset_for_recovery();
	adreno8_gmu_reset_for_recovery();
	diag19_recover_stage = "step_firmware";
	if (!adreno8_step_firmware()) goto recover_fail;
	diag19_recover_stage = "step_gmu_start";
	if (!adreno8_step_gmu_start()) goto recover_fail;
	diag19_recover_stage = "step_queues";
	if (!adreno8_step_queues()) goto recover_fail;
	diag19_recover_stage = "step_tables";
	if (!adreno8_step_tables()) goto recover_fail;
	diag19_recover_stage = "hwsched_start";
	if (!adreno8_hwsched_start()) goto recover_fail;
	diag19_recover_stage = "step_gx_power";
	if (!adreno8_step_gx_power()) goto recover_fail;
	diag19_recover_stage = "gpu_memory_verify";
	if (!adreno8_gpu_memory_verify()) goto recover_fail;
	diag19_recover_stage = "gpu_cp_init";
	if (!adreno8_gpu_cp_init()) goto recover_fail;
	diag19_recover_stage = "gpu_secure_exit";
	if (!adreno8_gpu_secure_exit()) goto recover_fail;
	diag19_recover_stage = "gpu_scratch_test";
	if (!adreno8_gpu_scratch_test()) goto recover_fail;
	diag19_recover_stage = "context_rebind_for_recovery";
	if (!adreno8_context_rebind_for_recovery()) goto recover_fail;
	diag19_recover_stage = "bo_reset_for_recovery";
	if (!adreno8_bo_reset_for_recovery()) goto recover_fail;
	adreno8_hfi_irq_resume();
	recover_busy = false;
	diag19_recover_stage = "done";
	adreno8_say("adreno8: GPU recovery completed; submissions resumed\n");
	return true;

recover_fail:
	recover_busy = false;
	return annibale_gpu_recover_abort(&recover_terminal);
}

void
annibale_gpu_stop(void)
{
	if (!annibale_platform_is_gpu()) {
		return;
	}
	if (adreno8_bo_ready()) {
		(void)adreno8_context_close();
	}
	adreno8_bo_stop();
}
