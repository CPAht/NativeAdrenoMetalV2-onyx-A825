/* External BO ownership stays in the caller; CB0 PTEs record IOVA ownership. */
#include "adreno8_bo_private.h"
#include "adreno8_smmu_private.h"
#include "adreno8_hwsched_private.h"
#include "adreno8_context_private.h"
#include <sys/proc.h>

#define printf adreno8_say

static enum { BO_COLD, BO_ENABLED, BO_FAILED } bo_state;

/*
 * A zeroed read-only page mapped after every BO, as KGSL maps its guard page: the GPU reads a
 * little past the end of a buffer (render48: the first byte after SpringBoard's newest BO, which
 * was the last one in the space), and with nothing mapped there the read is an SMMU fault, which
 * closes submissions until a cold reset. The guard is part of the reservation and goes with it.
 */
static vm_offset_t bo_guard;
static uint64_t bo_guard_pte;

uint64_t
adreno8_bo_guard_pte(void)
{
	return bo_guard_pte;
}

void
adreno8_bo_stop(void)
{
	if (bo_state != BO_FAILED) {
		annibale_gpu_diag21("bo_stop from state=%d", (int)bo_state);
	}
	bo_state = BO_FAILED;
	adreno8_reset_required = true;
	adreno8_hwsched_memory_failed();
}

static bool
bo_fail(const char *what)
{
	static uint32_t diag19_bo_fail_logs;

	if (diag19_bo_fail_logs++ < 8) {
		uint32_t bits = adreno8_memory_fault_bits();

		adreno8_say("[diag19] BO_FAIL what=%s\n", what);
		annibale_gpu_diag21("BO_FAIL what=%s state=%d fault_bits=%#x", what, (int)bo_state, bits);
		if (bits != 0) {
			adreno8_smmu_fault_snapshot("BO_FAIL");
		}
	}
	adreno8_bo_stop();
	printf("adreno8: external BO %s failed; submissions closed and pages retained until cold reset\n", what);
	return false;
}

/*
 * The full health check reads some twenty GPU, GMU and SMMU registers and drains the HFI queues;
 * the dispatch layer asks several times per submission and on every poll of a wait. Within
 * BO_CHECK_NS of a check that passed, the state alone answers, so a fault is noticed by the
 * next check at most that much later. Completion polling drains the HFI queues on its own.
 */
#define BO_CHECK_NS 1000000ull              /* 1 ms */
static uint64_t bo_checked;

bool
adreno8_bo_ready(void)
{
	uint64_t now = mach_absolute_time(), since;

	if (bo_state != BO_ENABLED) return false;
	absolutetime_to_nanoseconds(now - bo_checked, &since);
	if (bo_checked != 0 && since < BO_CHECK_NS) return true;
	/* diag20: keep the original short-circuit order, report the exact failing predicate only on failure. */
	if (!adreno8_gpu_commands_ready()) return bo_fail("health check: commands");
	if (!adreno8_gpu_memory_ready()) return bo_fail("health check: memory");
	if (!adreno8_hwsched_ready()) return bo_fail("health check: hwsched");
	if (!adreno8_hfi_poll()) return bo_fail("health check: hfi_poll");
	if (adreno8_gpu_faulted()) return bo_fail("health check: gpu_faulted");
	bo_checked = now;
	return true;
}

/*
 * The state alone, for a caller that cannot take part in the health check: once BO_ENABLED is
 * left it is never entered again in this run (adreno8_bo_stop, bo_fail), so a stale answer only
 * ever says "enabled" a moment too long, and whoever was let through meets the real check under
 * the GPU lock. A single aligned word, so the unlocked read cannot tear.
 */
bool
adreno8_bo_enabled(void)
{
	return bo_state == BO_ENABLED;
}

bool
adreno8_bo_enable(void)
{
	if (bo_state == BO_FAILED) return false;
	if (bo_state == BO_ENABLED) return adreno8_bo_ready();
	if (!adreno8_context_wait_idle("external BO enable")) return false;
	if (!adreno8_gpu_memory_verify() || !adreno8_hfi_poll()) return false;
	if (bo_guard == 0) {
		if (kmem_alloc(kernel_map, &bo_guard, PAGE_SIZE, KMA_KOBJECT | KMA_ZERO | KMA_DATA,
		    VM_KERN_MEMORY_IOKIT) != KERN_SUCCESS)
			return bo_fail("guard page");
		adreno8_to_memory(bo_guard, PAGE_SIZE);
		bo_guard_pte = kvtophys(bo_guard) | adreno8_space_attributes(ADRENO8_MEM_READ) | ADRENO8_PTE_EXTERNAL;
	}
	bo_state = BO_ENABLED;
	return adreno8_bo_ready();
}

bool
adreno8_bo_reset_for_recovery(void)
{
	if (bo_guard == 0)
		return false;
	bo_checked = 0;
	bo_state = BO_ENABLED;
	return adreno8_bo_ready();
}

static bool
bo_range(uint64_t address, uint64_t size)
{
	return size != 0 && ((address | size) & SMMU_GRANULE_MASK) == 0 &&
	    address >= ADRENO8_GPU_BO_START && address < ADRENO8_GPU_BO_END &&
	    size <= ADRENO8_GPU_BO_END - address;
}

/* The space has a slot for every table below ADRENO8_GPU_BO_END: no BO is refused for want of one. */
_Static_assert(sizeof(adreno8_gpu_space.leaf_slot) / sizeof(adreno8_gpu_space.leaf_slot[0]) >=
    (ADRENO8_GPU_BO_END >> 21) && sizeof(adreno8_gpu_space.tables) / sizeof(adreno8_gpu_space.tables[0]) >=
    1 + (ADRENO8_GPU_BO_END >> 30) + (ADRENO8_GPU_BO_END >> 21), "table slots below ADRENO8_GPU_BO_END");

/*
 * Where the search for room starts: just past the last reservation, wrapping to the start of the
 * range when the rest has no room. The search used to start at the lowest free page, and every
 * small buffer given back moved that down, so a larger reservation then stepped page by page
 * through every page in use above it: adreno8_space_find_range was about a fifth of SpringBoard's
 * processor time while it swiped pages (kernel-12377-cmd26-wait1). With a few hundred MB in use,
 * the room past the last buffer is free nearly every time.
 *
 * The cursor goes back to the start once it passes BO_WINDOW, so the addresses in use, and the
 * level-2 tables they need, stay near what is live: a table is 4 KB for each 2 MB ever touched and
 * stays until cold reset. A live set larger than BO_WINDOW still finds room past it: the search
 * runs to the end of the range, and the space has a table slot for every 2 MB of it.
 */
#define BO_WINDOW       (512u << 20)
static uint64_t bo_free_from = ADRENO8_GPU_BO_START;

/* What the live reservations hold, guard pages included. */
static uint64_t bo_held_bytes;
static uint32_t bo_held_count;

/*
 * A refusal says how much of the range is free and how long its longest free run is: little free
 * means the space is used up, much free with every run too short means it is broken up. The walk
 * visits all populated leaves. Throttle reservations and final reclaim failures separately so an
 * initial refusal cannot suppress the post-reclaim measurement.
 */
static void
bo_say_no_range(uint64_t size, bool final, uint32_t pending_fence)
{
	static uint64_t said_at[2];
	static uint32_t unsaid[2];
	uint64_t now = mach_absolute_time(), since, free_bytes = 0, run = 0, longest = 0;
	uint32_t runs = 0;

	absolutetime_to_nanoseconds(now - said_at[final], &since);
	if (said_at[final] != 0 && since < NSEC_PER_SEC) {
		unsaid[final]++;
		return;
	}
	for (uint64_t leaf = ADRENO8_GPU_BO_START; leaf < ADRENO8_GPU_BO_END; leaf += 1ULL << 21) {
		const uint64_t *pte = adreno8_space_entry(&adreno8_gpu_space, leaf);

		if (pte == NULL) {
			runs += run == 0;
			run += 512u * SMMU_GRANULE;
			free_bytes += 512u * SMMU_GRANULE;
			longest = run > longest ? run : longest;
			continue;
		}
		for (unsigned i = 0; i < 512; i++) {
			if (pte[i] != 0) {
				run = 0;
				continue;
			}
			runs += run == 0;
			run += SMMU_GRANULE;
			free_bytes += SMMU_GRANULE;
			longest = run > longest ? run : longest;
		}
	}
	printf("adreno8: no GPU addresses for a buffer of %llu KB: %u buffers hold %llu MB, %llu MB free in %u runs, "
	    "the longest %llu KB; %u more refused since the last line; %s NO_RANGE span %llu KB reclaim fence %u\n",
	    size >> 10, bo_held_count, bo_held_bytes >> 20, free_bytes >> 20, runs, longest >> 10, unsaid[final],
	    final ? "after reclaim" : "reserve", (size + SMMU_GRANULE) >> 10, pending_fence);
	annibale_gpu_diag21("NO_RANGE %s size=%lluKB hold=%lluMB free=%lluMB runs=%u longest=%lluKB span=%lluKB fence=%u more=%u",
	    final ? "after-reclaim" : "reserve", (unsigned long long)(size >> 10),
	    (unsigned long long)(bo_held_bytes >> 20), (unsigned long long)(free_bytes >> 20), runs,
	    (unsigned long long)(longest >> 10), (unsigned long long)((size + SMMU_GRANULE) >> 10),
	    pending_fence, unsaid[final]);
	said_at[final] = now;
	unsaid[final] = 0;
}

/* Called with the client lock still held after the last allocation attempt. */
void
adreno8_bo_report_final_no_range(uint64_t size, uint32_t pending_fence)
{
	bo_say_no_range(size, true, pending_fence);
}

/*
 * The last BO_HISTORY reservations, with the process that asked and when each was given back, for
 * an SMMU fault report. Buffers are packed one after another, so a read that runs past the end of
 * one lands in the next and does not fault; a fault lands in a hole, which is either a buffer
 * that has been released or the room after the last one. The report names which.
 */
#define BO_HISTORY 4096
static struct bo_record {
	uint64_t address, size;
	int pid;
	uint64_t reserved, released;    /* mach_absolute_time; released is 0 while the BO is live */
	uint64_t mapped;                /* first page's map time (diag49) */
	uint32_t last_at_release;       /* context last submitted timestamp when released (diag46) */
	uint32_t retired_at_release;    /* EOP timestamp the GPU had written when released (diag46) */
	uint32_t tag;                   /* diag49: bit0 guard slot reused, bit1 guard installed */
	bool read_only;                 /* the pages are mapped without ADRENO8_MEM_WRITE */
} bo_history[BO_HISTORY];
static uint32_t bo_history_next;

/*
 * diag48/49 (API Gemini 2026-12-29): keep the recent BO reserve/map/commit/release timeline
 * in an in-memory ring with no IOLog in the hot path. Dumped only from the fault snapshot.
 * Capacity 512 events covers the last few frames of BO traffic even with M/C/T events.
 */
#define BO_EVENT_COUNT 512
static struct bo_event {
	char op;                        /* 'R' reserve, 'C' commit start, 'T' TLB done, 'L' release */
	int pid;
	uint64_t address, size;
	uint64_t when;                  /* mach_absolute_time() */
	uint32_t last, retired;         /* context timestamps sampled at release */
	uint32_t tag;                   /* R: bit0 guard reused, bit1 guard installed; T: bit0 synced */
} bo_events[BO_EVENT_COUNT];
static uint32_t bo_event_next;

static long long
bo_age_ms(uint64_t when, uint64_t now)
{
	uint64_t ns = 0;

	if (!when)
		return -1;
	if (now >= when) {
		absolutetime_to_nanoseconds(now - when, &ns);
		return (long long)(ns / NSEC_PER_MSEC);
	}
	absolutetime_to_nanoseconds(when - now, &ns);
	return -(long long)(ns / NSEC_PER_MSEC);
}

static void
bo_note_event(char op, uint64_t address, uint64_t size, int pid, uint32_t last, uint32_t retired,
    uint32_t tag)
{
	struct bo_event *e = &bo_events[bo_event_next++ % BO_EVENT_COUNT];

	e->op = op;
	e->address = address;
	e->size = size;
	e->pid = pid;
	e->when = mach_absolute_time();
	e->last = last;
	e->retired = retired;
	e->tag = tag;
}

void
adreno8_bo_dump_recent(unsigned max_n)
{
	static bool dumped;
	unsigned total;
	uint64_t now = adreno8_fault_time ? adreno8_fault_time : mach_absolute_time();

	if (dumped)
		return;
	dumped = true;
	total = bo_event_next < BO_EVENT_COUNT ? bo_event_next : BO_EVENT_COUNT;
	if (max_n > total)
		max_n = total;
	annibale_gpu_diag21("bo_recent total=%u shown=%u ring=%u", bo_event_next, max_n,
	    BO_EVENT_COUNT);
	for (unsigned i = max_n; i > 0; i--) {
		const struct bo_event *e = &bo_events[(bo_event_next - i) % BO_EVENT_COUNT];

		annibale_gpu_diag21("bo_recent %c age_ms=%lld addr=%#llx size=%lluKB pid=%d last=%u retired=%u tag=%#x",
		    e->op, bo_age_ms(e->when, now), e->address,
		    (unsigned long long)(e->size >> 10), e->pid, e->last, e->retired, e->tag);
	}
}

static void
bo_note_reserve(uint64_t address, uint64_t size, uint32_t tag)
{
	bo_note_event('R', address, size, proc_selfpid(), 0, 0, tag);
	bo_history[bo_history_next++ % BO_HISTORY] = (struct bo_record){
		.address = address, .size = size, .pid = proc_selfpid(),
		.reserved = mach_absolute_time(), .tag = tag,
	};
}

/* diag49: first successful page map timestamp, attributed to the newest reservation. */
static void
bo_note_mapped(uint64_t address)
{
	struct bo_record *r = &bo_history[(bo_history_next - 1) % BO_HISTORY];

	if (r->reserved != 0 && !r->mapped && address >= r->address && address - r->address < r->size)
		r->mapped = mach_absolute_time();
}

/*
 * Whether a holder's pages were mapped read-only, for the fault report: G43 is a write permission
 * fault on a page the tables map read-write when the report is printed. The pages of a buffer are
 * mapped right after its reservation and under the same lock, so the newest record is the one
 * being mapped.
 */
static void
bo_note_read_only(uint64_t address)
{
	struct bo_record *r = &bo_history[(bo_history_next - 1) % BO_HISTORY];

	if (r->reserved != 0 && address >= r->address && address - r->address < r->size)
		r->read_only = true;
}

static void
bo_note_release(uint64_t address, uint64_t size)
{
	for (uint32_t i = 1; i <= BO_HISTORY; i++) {
		struct bo_record *r = &bo_history[(bo_history_next - i) % BO_HISTORY];

		if (r->reserved != 0 && r->released == 0 && r->address == address && r->size == size) {
			r->released = mach_absolute_time();
			r->last_at_release = adreno8_context_last();
			r->retired_at_release = adreno8_context_retired();
			bo_note_event('L', address, size, r->pid, r->last_at_release,
			    r->retired_at_release, 0);
			return;
		}
	}
}

static void
bo_say_record(uint64_t fault, const char *what, const struct bo_record *r, uint64_t now)
{
	uint64_t reserved, released = 0;
	long long mapped_ms = r->mapped ? bo_age_ms(r->mapped, now) : -1ll;

	absolutetime_to_nanoseconds(now - r->reserved, &reserved);
	if (r->released != 0)
		absolutetime_to_nanoseconds(now - r->released, &released);
	printf("adreno8: fault %#llx: %s %s BO %#llx+%#llx (fault at offset %lld), pid %d, reserved %llu ms ago, "
	    "released %lld ms ago (-1: live), last %u retired %u\n", fault, what, r->read_only ? "read-only" : "read-write",
	    r->address, r->size,
	    (long long)fault - (long long)r->address, r->pid, reserved / NSEC_PER_MSEC,
	    r->released != 0 ? (long long)(released / NSEC_PER_MSEC) : -1ll,
	    r->last_at_release, r->retired_at_release);
	annibale_gpu_diag21("fault %#llx: %s %s BO %#llx+%#llx off=%lld pid=%d reserved_ms=%llu released_ms=%lld last=%u retired=%u mapped_ms=%lld tag=%#x",
	    fault, what, r->read_only ? "ro" : "rw", r->address, r->size,
	    (long long)fault - (long long)r->address, r->pid, reserved / NSEC_PER_MSEC,
	    r->released != 0 ? (long long)(released / NSEC_PER_MSEC) : -1ll,
	    r->last_at_release, r->retired_at_release, mapped_ms, r->tag);
}

void
adreno8_bo_describe_fault(uint64_t fault)
{
	static bool described;
	const struct bo_record *below = NULL, *above = NULL;
	uint64_t now = adreno8_fault_time ? adreno8_fault_time : mach_absolute_time();
	unsigned holders = 0;

	if (described)
		return;
	described = true;
	for (uint32_t i = 1; i <= BO_HISTORY; i++) {
		const struct bo_record *r = &bo_history[(bo_history_next - i) % BO_HISTORY];

		if (r->reserved == 0)
			continue;
		if (fault >= r->address && fault - r->address < r->size && holders < 12) {
			bo_say_record(fault, "held by", r, now);
			holders++;
		}
		if (r->released != 0)
			continue;
		if (r->address + r->size <= fault && (!below || r->address > below->address))
			below = r;
		if (r->address > fault && (!above || r->address < above->address))
			above = r;
	}
	if (holders == 0) {
		printf("adreno8: fault %#llx: no BO in the last %u reservations held this address\n", fault,
		    BO_HISTORY);
		annibale_gpu_diag21("fault %#llx: no BO in the last %u reservations held this address",
		    fault, BO_HISTORY);
	}
	if (below)
		bo_say_record(fault, "nearest live below:", below, now);
	if (above)
		bo_say_record(fault, "nearest live above:", above, now);
	{
		uint64_t *entry = adreno8_space_entry(&adreno8_gpu_space, fault & ~(uint64_t)SMMU_GRANULE_MASK);
		if (entry != NULL) {
			annibale_gpu_diag21("fault %#llx: page pte now %#llx guard_pte=%#llx is_guard=%u is_external=%u",
			    fault, *entry, bo_guard_pte, *entry == bo_guard_pte ? 1u : 0u,
			    *entry == ADRENO8_PTE_EXTERNAL ? 1u : 0u);
		}
	}
	{
		/* diag49: every M/C/T/R/L event in the ring that touched the faulting page, oldest first;
		 * age_ms is signed relative to the first fault detection time (negative = before it). */
		unsigned total = bo_event_next < BO_EVENT_COUNT ? bo_event_next : BO_EVENT_COUNT;
		unsigned shown = 0;

		for (unsigned k = 0; k < total && shown < 24; k++) {
			const struct bo_event *e = &bo_events[(bo_event_next - total + k) % BO_EVENT_COUNT];

			if (!e->size || fault < e->address || fault - e->address >= e->size)
				continue;
			annibale_gpu_diag21("bo_fault_ev %c age_ms=%lld addr=%#llx size=%lluKB pid=%d last=%u retired=%u tag=%#x",
			    e->op, bo_age_ms(e->when, now), e->address,
			    (unsigned long long)(e->size >> 10), e->pid, e->last, e->retired, e->tag);
			shown++;
		}
	}
	adreno8_gpu_hang_dump();
	adreno8_context_describe_inflight();
}

void
adreno8_bo_describe_owner(const char *what, uint64_t address)
{
	uint64_t now = mach_absolute_time();
	unsigned matches = 0;

	for (uint32_t i = 1; i <= BO_HISTORY; i++) {
		const struct bo_record *r = &bo_history[(bo_history_next - i) % BO_HISTORY];

		if (r->reserved == 0)
			continue;
		if (address >= r->address && address - r->address < r->size) {
			bo_say_record(address, what, r, now);
			if (++matches >= 2)
				return;
		}
	}
	if (matches == 0)
		printf("adreno8: %s %#llx: no matching BO in last %u reservations\n", what, address, BO_HISTORY);
}

/* The pages entered since the last commit, which cleans just their entries out of the cache. */
static uint64_t bo_mapped_low = UINT64_MAX, bo_mapped_high;

uint64_t
adreno8_bo_reserve(uint64_t size, uint32_t *refusal)
{
	uint64_t address, from = bo_free_from;
	uint64_t span = size + SMMU_GRANULE;   /* the BO and its guard page */
	if (!adreno8_bo_ready()) {
		*refusal = ADRENO8_BO_REFUSE_NOT_READY;
		return 0;
	}
	/* size 0 has to be refused here: its span is the guard page alone, which bo_range accepts */
	if (!size || !bo_range(ADRENO8_GPU_BO_START, span) ||
	    (!adreno8_space_find_range(&adreno8_gpu_space, from, ADRENO8_GPU_BO_END, span, SMMU_GRANULE, &address) &&
	    (from == ADRENO8_GPU_BO_START || !adreno8_space_find_range(&adreno8_gpu_space, ADRENO8_GPU_BO_START,
	    ADRENO8_GPU_BO_END, span, SMMU_GRANULE, &address)))) {
		bo_say_no_range(size, false, 0);
		*refusal = ADRENO8_BO_REFUSE_NO_RANGE;
		return 0;
	}
	/* Populate tables before marking any leaf. A partial table allocation is retained on failure
	 * and no physical BO page has been exposed yet, so only this buffer is refused: closing all
	 * submissions here turned one missing table into a dead compositor (kernel-12377-cmd31-warm5).
	 * One preparation per 2 MB leaf the span touches: every 4 KB page repeated the linear lookup of
	 * the leaf's 1 GB parent, 512 times a leaf. */
	for (uint64_t at = 0; at < span; at = ((address + at) | ((1ULL << 21) - 1)) + 1 - address) {
		if (!adreno8_space_prepare_page(&adreno8_gpu_space, address + at)) {
			printf("adreno8: no page table for GPU address %#llx: a buffer of %llu KB is refused\n",
			    address + at, size >> 10);
			*refusal = ADRENO8_BO_REFUSE_NO_TABLE;
			return 0;
		}
	}
	for (uint64_t at = 0; at < size; at += SMMU_GRANULE)
		*adreno8_space_entry(&adreno8_gpu_space, address + at) = ADRENO8_PTE_EXTERNAL;
	/* published with the BO's own pages at the next commit */
	*adreno8_space_entry(&adreno8_gpu_space, address + size) = bo_guard_pte;
	if (address + size < bo_mapped_low) bo_mapped_low = address + size;
	if (address + span > bo_mapped_high) bo_mapped_high = address + span;
	bo_note_reserve(address, size, 2u);   /* diag49: guard installed */
	bo_held_bytes += span;
	bo_held_count++;
	bo_free_from = address + span < ADRENO8_GPU_BO_START + BO_WINDOW ? address + span : ADRENO8_GPU_BO_START;
	return address;
}

/*
 * Reserve the caller's own GPU address (NativeAdrenoABI v2 client-chosen IOVA): the same
 * bookkeeping as adreno8_bo_reserve() but at an address picked by userland instead of the
 * bump cursor. Used by NativeMetal's 0x4147 user client on onyx.
 */
uint64_t
adreno8_bo_reserve_at(uint64_t want, uint64_t size, uint32_t *refusal)
{
	uint64_t span = size + SMMU_GRANULE;
	bool guard_reuse = false;

	if (!adreno8_bo_ready()) {
		*refusal = ADRENO8_BO_REFUSE_NOT_READY;
		return 0;
	}
	if (!size || !bo_range(want, size)) {
		static uint32_t bad_range_logs;
		if (bad_range_logs++ < 8) {
			annibale_gpu_diag21("reserve-at NO_RANGE why=range want=%#llx size=%llu",
			    (unsigned long long)want, (unsigned long long)size);
		}
		bo_say_no_range(size, false, 0);
		*refusal = ADRENO8_BO_REFUSE_NO_RANGE;
		return 0;
	}
	/* Client-picked IOVAs are packed back-to-back by NativeMetal's allocator, so the guard
	 * page at want + size may belong to the next BO; only install it when that page is free.
	 * A leaf table may not exist for a client-chosen IOVA: prepare it before checking its
	 * PTEs (adreno8_space_entry returns NULL when the leaf table is absent). */
	for (uint64_t at = 0; at < size;) {
		uint64_t va = want + at;
		uint64_t *entry = adreno8_space_entry(&adreno8_gpu_space, va);
		if (entry == NULL) {
			static uint32_t missing_logs;
			if (missing_logs++ < 8) {
				printf("[A8-BO] reserve-at missing want=%#llx size=%llu va=%#llx\n", want, size, va);
			}
			if (!adreno8_space_prepare_page(&adreno8_gpu_space, va)) {
				printf("adreno8: no page table for GPU address %#llx: a buffer of %llu KB is refused\n",
				    va, size >> 10);
				*refusal = ADRENO8_BO_REFUSE_NO_TABLE;
				return 0;
			}
			entry = adreno8_space_entry(&adreno8_gpu_space, va);
			if (entry == NULL) {
				*refusal = ADRENO8_BO_REFUSE_NO_TABLE;
				return 0;
			}
		}
		uint64_t leaf_end = (va | ((1ULL << 21) - 1)) + 1;
		uint64_t stop = leaf_end < want + size ? leaf_end : want + size;
		for (uint64_t a = va; a < stop; a += SMMU_GRANULE) {
			uint64_t *e = adreno8_space_entry(&adreno8_gpu_space, a);
			/* A previous BO's guard page can sit exactly at this packed BO's first page:
			 * it is a free placeholder, not a live mapping, and will become PTE_EXTERNAL below. */
			if (!e || (*e != 0 && *e != bo_guard_pte)) {
				static uint32_t conflict_logs;
				if (conflict_logs++ < 8) {
					printf("[A8-BO] reserve-at conflict want=%#llx size=%llu va=%#llx pte=%#llx\n",
					    want, size, a, e != NULL ? *e : 0ULL);
					annibale_gpu_diag21("reserve-at NO_RANGE why=conflict want=%#llx size=%llu va=%#llx pte=%#llx",
					    (unsigned long long)want, (unsigned long long)size, (unsigned long long)a,
					    e != NULL ? (unsigned long long)*e : 0ULL);
				}
				bo_say_no_range(size, false, 0);
				*refusal = ADRENO8_BO_REFUSE_NO_RANGE;
				return 0;
			}
			if (e != NULL && *e == bo_guard_pte)
				guard_reuse = true;   /* diag49: this BO takes a previous BO's guard page slot */
		}
		at = stop - want;
	}
	for (uint64_t at = 0; at < size; at += SMMU_GRANULE)
		*adreno8_space_entry(&adreno8_gpu_space, want + at) = ADRENO8_PTE_EXTERNAL;
	uint32_t tag = guard_reuse ? 1u : 0u;
	if (want + size < ADRENO8_GPU_BO_END && adreno8_space_prepare_page(&adreno8_gpu_space, want + size)) {
		uint64_t *guard = adreno8_space_entry(&adreno8_gpu_space, want + size);
		if (guard != NULL && *guard == 0) {
			*guard = bo_guard_pte;
			tag |= 2u;
			if (want + span > bo_mapped_high) bo_mapped_high = want + span;
		}
	}
	if (want + size < bo_mapped_low) bo_mapped_low = want + size;
	bo_note_reserve(want, size, tag);
	bo_held_bytes += span;
	bo_held_count++;
	{
		static uint32_t reserve_logs;
		if (reserve_logs++ < 8) {
			printf("[A8-BO] reserve va=%#llx bytes=%llu end=%#llx guard=%u\n",
			    want, size, want + size, (want + size < ADRENO8_GPU_BO_END) ? 1u : 0u);
		}
	}
	return want;
}

/* One page of a buffer: the GPU's health is checked at its reservation and at its commit. */
bool
adreno8_bo_map(uint64_t address, uint64_t phys, bool read_only)
{
	if (bo_state != BO_ENABLED) return false;
	uint64_t *entry = bo_range(address, SMMU_GRANULE) ? adreno8_space_entry(&adreno8_gpu_space, address) : NULL;
	if (!entry || *entry != ADRENO8_PTE_EXTERNAL || !phys ||
	    (phys & SMMU_GRANULE_MASK) || phys >= SMMU_PHYS_LIMIT)
		return bo_fail("physical page");
	uint32_t prot = ADRENO8_MEM_READ | ADRENO8_MEM_EXEC | (read_only ? 0 : ADRENO8_MEM_WRITE);
	*entry = phys | adreno8_bo_attributes(prot) | ADRENO8_PTE_EXTERNAL;
	bo_note_mapped(address);
	if (read_only)
		bo_note_read_only(address);
	if (address < bo_mapped_low) bo_mapped_low = address;
	if (address + SMMU_GRANULE > bo_mapped_high) bo_mapped_high = address + SMMU_GRANULE;
	return true;
}

bool
adreno8_bo_mapped(uint64_t address, uint64_t size)
{
	/* Neither the IB start nor its length need be 4 KiB aligned; check every page the range
	 * touches. bo_range() demands page alignment for reservations and must not be used here:
	 * a pooled IB that starts inside a BO used to be refused as "IB unmapped" even though
	 * its pages were mapped. */
	uint64_t first, last;

	if (size == 0 || size > ADRENO8_GPU_BO_END - ADRENO8_GPU_BO_START) return false;
	first = address & ~(uint64_t)SMMU_GRANULE_MASK;
	if (size > UINT64_MAX - address - (SMMU_GRANULE - 1)) return false;
	last = (address + size + SMMU_GRANULE - 1) & ~(uint64_t)SMMU_GRANULE_MASK;
	if (bo_state != BO_ENABLED || first < ADRENO8_GPU_BO_START || last > ADRENO8_GPU_BO_END) return false;
	if (first != address) {
		static uint32_t unaligned_logs;
		if (unaligned_logs++ < 8) {
			annibale_gpu_diag21("IB unaligned start ib=%#llx words=%u ok",
			    address, (uint32_t)(size / 4));
		}
	}
	for (uint64_t at = first; at < last; at += SMMU_GRANULE) {
		uint64_t *entry = adreno8_space_entry(&adreno8_gpu_space, at);

		if (entry == NULL || *entry == 0 || *entry == ADRENO8_PTE_EXTERNAL ||
		    *entry == bo_guard_pte || (*entry & 1) == 0) return false;
	}
	return true;
}

bool
adreno8_bo_commit(void)
{
	uint64_t low = bo_mapped_low, high = bo_mapped_high;
	bool published;

	if (!adreno8_bo_ready()) return false;
	bo_mapped_low = UINT64_MAX;
	bo_mapped_high = 0;
	if (low < high)
		bo_note_event('C', low, high - low, proc_selfpid(), 0, 0, 0);
	published = adreno8_space_publish_range(&adreno8_gpu_space, low < high ? low : 0, low < high ? high - low : 0);
	if (low < high)
		bo_note_event('T', low, high - low, proc_selfpid(), 0, 0, published ? 1u : 0u);
	return published || bo_fail("map TLB synchronization");
}

static bool
bo_owned(uint64_t pte)
{
	if (pte == ADRENO8_PTE_EXTERNAL) return true;
	uint64_t phys = pte & PTE_ADDRESS;
	uint64_t attributes = pte & ~(PTE_ADDRESS | ADRENO8_PTE_EXTERNAL);
	uint32_t prot = ADRENO8_MEM_READ | ADRENO8_MEM_EXEC;
	return (pte & ADRENO8_PTE_EXTERNAL) && phys && phys < SMMU_PHYS_LIMIT &&
	    (attributes == adreno8_bo_attributes(prot) ||
	    attributes == adreno8_bo_attributes(prot | ADRENO8_MEM_WRITE));
}

/* How many unmaps, and the time in them (TLB synchronization), every 5 s while they go on. */
static struct {
	uint32_t count;
	uint64_t since, spent;
} unmap_cost;

static void
unmap_note(uint64_t began, uint64_t ended)
{
	uint64_t span, spent;

	unmap_cost.count++;
	unmap_cost.spent += ended - began;
	if (unmap_cost.since == 0) unmap_cost.since = began;
	absolutetime_to_nanoseconds(ended - unmap_cost.since, &span);
	if (span < 5 * NSEC_PER_SEC) return;
	absolutetime_to_nanoseconds(unmap_cost.spent, &spent);
	printf("adreno8: %u external buffers unmapped in %llu ms, %llu us in the unmaps\n",
	    unmap_cost.count, span / NSEC_PER_MSEC, spent / 1000);
	memset(&unmap_cost, 0, sizeof(unmap_cost));
}

bool
adreno8_bo_unmap(uint64_t address, uint64_t size)
{
	static uint32_t zero_unmap_logs;

	if (!adreno8_bo_ready()) return false;
	/* A refused bo map leaves address=0; there is nothing mapped to release.
	 * Treating zero as a no-op prevents a bookkeeping miss from escalating into
	 * bo_fail("unmap range") and permanently stopping all BO submissions. */
	if (address == 0) {
		if (zero_unmap_logs++ < 8) {
			annibale_gpu_diag21("unmap skipped addr=0 size=%llu", (unsigned long long)size);
		}
		return true;
	}
	if (!bo_range(address, size)) return bo_fail("unmap range");
	for (uint64_t at = 0; at < size; at += SMMU_GRANULE) {
		uint64_t *entry = adreno8_space_entry(&adreno8_gpu_space, address + at);
		if (!entry || !bo_owned(*entry)) return bo_fail("unmap ownership");
	}
	/* No wait for the GPU: the caller unmaps only once every submission that could still read the
	 * buffer has retired (AnnibaleGPUMemory.inc, freeBuffer()). */
	uint64_t began = mach_absolute_time();
	for (uint64_t at = 0; at < size; at += SMMU_GRANULE)
		*adreno8_space_entry(&adreno8_gpu_space, address + at) = ADRENO8_PTE_EXTERNAL;
	bool published = adreno8_space_publish_range(&adreno8_gpu_space, address, size);
	unmap_note(began, mach_absolute_time());
	return published || bo_fail("unmap TLB synchronization");
}

extern unsigned int ml_phys_read_word(vm_offset_t paddr);

/* The dword at GPU address `at`, read through the CB0 page table; false for an unmapped page. */
static bool
bo_word(uint64_t at, uint32_t *word)
{
	uint64_t *entry = adreno8_space_entry(&adreno8_gpu_space, at & ~(uint64_t)SMMU_GRANULE_MASK);

	if (!entry || !(*entry & 1))
		return false;
	*word = ml_phys_read_word((vm_offset_t)((*entry & PTE_ADDRESS) | (at & SMMU_GRANULE_MASK)));
	return true;
}

void
adreno8_bo_dump_words(const char *what, uint64_t address, uint32_t count)
{
	address &= ~3ull;
	for (uint32_t i = 0; i < count; i += 8) {
		char line[160];
		int used = snprintf(line, sizeof(line), "adreno8: %s %#llx:", what, address + 4ull * i);

		for (uint32_t j = i; j < count && j < i + 8 && used < (int)sizeof(line) - 10; j++) {
			uint32_t word;

			used += bo_word(address + 4ull * j, &word) ?
			    snprintf(line + used, sizeof(line) - used, " %08x", word) :
			    snprintf(line + used, sizeof(line) - used, " unmapped");
		}
		printf("%s\n", line);
	}
}

/* diag49: the same word dump over diag21 (IOLog), because printf is not on the USB log. */
void
adreno8_bo_dump_words_log(const char *what, uint64_t address, uint32_t count)
{
	address &= ~3ull;
	for (uint32_t i = 0; i < count; i += 8) {
		char line[160];
		int used = snprintf(line, sizeof(line), "%#llx:", (unsigned long long)(address + 4ull * i));

		for (uint32_t j = i; j < count && j < i + 8 && used < (int)sizeof(line) - 10; j++) {
			uint32_t word;

			used += bo_word(address + 4ull * j, &word) ?
			    snprintf(line + used, sizeof(line) - used, " %08x", word) :
			    snprintf(line + used, sizeof(line) - used, " xxxxxxxx");
		}
		annibale_gpu_diag21("words %s %s", what, line);
	}
}

/* diag49: search `count` dwords at GPU address `address` for the faulting VA or its page low word. */
void
adreno8_bo_scan_words(const char *what, uint64_t address, uint32_t count, uint64_t target)
{
	uint32_t lo = (uint32_t)target, page = (uint32_t)(target & ~(uint64_t)SMMU_GRANULE_MASK);
	uint32_t scanned = 0, hits = 0;

	for (uint32_t i = 0; i < count; i++) {
		uint32_t word;

		if (!bo_word(address + 4ull * i, &word))
			continue;
		scanned++;
		if (word != lo && word != page)
			continue;
		hits++;
		if (hits <= 16) {
			char near[128];
			int used = 0;

			for (int d = -2; d <= 2; d++) {
				uint32_t nw = 0;

				if ((int)i + d < 0 || (uint32_t)((int)i + d) >= count ||
				    !bo_word(address + 4ull * (uint32_t)((int)i + d), &nw))
					used += snprintf(near + used, sizeof(near) - used, " xxxxxxxx");
				else
					used += snprintf(near + used, sizeof(near) - used, " %08x", nw);
			}
			annibale_gpu_diag21("ib_hit %s dword=%u at=%#llx word=%#x near:%s",
			    what, i, (unsigned long long)(address + 4ull * i), word, near);
		}
	}
	annibale_gpu_diag21("ib_scan %s addr=%#llx dwords=%u scanned=%u hits=%u target=%#llx",
	    what, (unsigned long long)address, count, scanned, hits, (unsigned long long)target);
}

/* Packet opcodes and registers the walk follows (Mesa adreno_pm4.xml and a6xx.xml, A8XX). */
#define PM4_LOAD_STATE6 0x30
#define PM4_LOAD_STATE6_GEOM 0x32
#define PM4_LOAD_STATE6_FRAG 0x34
#define PM4_INDIRECT_BUFFER 0x3f
#define PM4_INDIRECT_BUFFER_CHAIN 0x57
#define PM4_SET_DRAW_STATE 0x43
#define PM4_CONTEXT_REG_BUNCH 0x5c
#define PM4_STATE_SRC_INDIRECT 2
#define PM4_STATE_TYPE_CONSTANTS 1
#define DRAW_STATE_DISABLE (1u << 17)
#define BINDLESS_SETS 8
#define BINDLESS_SLOTS 64
#define BINDLESS_BASE_CS 0xa9e8
#define BINDLESS_BASE_GFX 0xab0a
#define BINDLESS_SEEN_MAX 32
#define INDIRECT_SEEN_MAX 256
#define CODE_SEEN_MAX 96
#define CODE_WORDS 128        /* the preamble and the start of the body: where a shader loads from its UBOs */
#define SP_VS_BASE_LO 0xa81c
#define SP_PS_BASE_LO 0xa983
#define INDIRECT_MAX_DWORDS 1024
/* Mesa's fb-read descriptors: IR3_BINDLESS_DESC_COUNT - 1 - A6XX_MAX_RENDER_TARGETS, 16 dwords each. */
#define FB_READ_FIRST_SLOT 55
#define FB_READ_SLOTS 4
#define TREE_BUFFERS 2048
#define TREE_WORDS 49152
#define TREE_DEPTH 3

struct bo_bindless_rec {
	uint64_t base;
	uint8_t set;
	bool cs;
};

struct bo_indirect_rec {
	uint64_t base;
	uint32_t words;
	uint8_t state_type;
};

struct bo_tree {
	uint64_t seen[TREE_BUFFERS];
	unsigned buffers;
	uint32_t words;
	uint64_t gfx_bindless_cur[BINDLESS_SETS];
	uint64_t cs_bindless_cur[BINDLESS_SETS];
	struct bo_bindless_rec bindless_seen[BINDLESS_SEEN_MAX];
	unsigned bindless_count;
	struct bo_indirect_rec indirect_seen[INDIRECT_SEEN_MAX];
	unsigned indirect_count;
	uint64_t code_cur[2];                   /* SP_VS_BASE and SP_PS_BASE as written so far */
	uint64_t code_seen[CODE_SEEN_MAX];
	unsigned code_count;
};

static void
bo_tree_record_bindless(struct bo_tree *tree, uint64_t base, uint8_t set, bool cs)
{
	if (!base)
		return;
	for (unsigned i = 0; i < tree->bindless_count; i++) {
		if (tree->bindless_seen[i].base == base &&
		    tree->bindless_seen[i].set == set &&
		    tree->bindless_seen[i].cs == cs)
			return;
	}
	if (tree->bindless_count < BINDLESS_SEEN_MAX) {
		tree->bindless_seen[tree->bindless_count++] = (struct bo_bindless_rec){
			.base = base, .set = set, .cs = cs,
		};
	}
}

static void
bo_tree_record_indirect(struct bo_tree *tree, uint64_t base, uint32_t words, uint8_t state_type)
{
	if (!base || !words)
		return;
	for (unsigned i = 0; i < tree->indirect_count; i++) {
		if (tree->indirect_seen[i].base == base &&
		    tree->indirect_seen[i].words == words)
			return;
	}
	if (tree->indirect_count < INDIRECT_SEEN_MAX) {
		tree->indirect_seen[tree->indirect_count++] = (struct bo_indirect_rec){
			.base = base, .words = words, .state_type = state_type,
		};
	}
}

static void
bo_tree_reg(struct bo_tree *tree, uint32_t reg, uint32_t value)
{
	uint64_t *cur;
	uint8_t set;
	bool is_hi, is_cs;

	if (reg >= BINDLESS_BASE_GFX && reg < BINDLESS_BASE_GFX + BINDLESS_SETS * 2) {
		uint32_t off = reg - BINDLESS_BASE_GFX;
		set = (uint8_t)(off / 2);
		is_hi = (off & 1u) != 0;
		is_cs = false;
		cur = &tree->gfx_bindless_cur[set];
	} else if (reg >= BINDLESS_BASE_CS && reg < BINDLESS_BASE_CS + BINDLESS_SETS * 2) {
		uint32_t off = reg - BINDLESS_BASE_CS;
		set = (uint8_t)(off / 2);
		is_hi = (off & 1u) != 0;
		is_cs = true;
		cur = &tree->cs_bindless_cur[set];
	} else if (reg - SP_VS_BASE_LO < 2 || reg - SP_PS_BASE_LO < 2) {
		/* a base is whole once its high word is written, which follows the low one */
		uint64_t *base = &tree->code_cur[reg - SP_VS_BASE_LO < 2 ? 0 : 1];

		if (reg == SP_VS_BASE_LO || reg == SP_PS_BASE_LO) {
			*base = (*base & ~0xffffffffull) | value;
			return;
		}
		*base = (*base & 0xffffffffull) | (uint64_t)value << 32;
		for (unsigned i = 0; i < tree->code_count; i++)
			if (tree->code_seen[i] == *base)
				return;
		if (*base != 0 && tree->code_count < CODE_SEEN_MAX)
			tree->code_seen[tree->code_count++] = *base;
		return;
	} else {
		return;
	}
	if (is_hi) {
		*cur = (*cur & 0xffffffffull) | ((uint64_t)value << 32);
		bo_tree_record_bindless(tree, *cur, set, is_cs);
	} else {
		*cur = (*cur & ~0xffffffffull) | (value & ~3u);
	}
}

static void
bo_tree_walk(struct bo_tree *tree, uint64_t base, uint32_t count, unsigned depth)
{
	for (unsigned i = 0; i < tree->buffers; i++)
		if (tree->seen[i] == base)
			return;
	if (tree->buffers == TREE_BUFFERS) {
		printf("adreno8: tree %#llx (%u words) skipped: over %u buffers\n", base, count, TREE_BUFFERS);
		return;
	}
	tree->seen[tree->buffers++] = base;
	if (tree->words + count <= TREE_WORDS) {
		char what[32];
		tree->words += count;
		snprintf(what, sizeof(what), "tree %u of %u", depth, count);
		adreno8_bo_dump_words(what, base, count);
	} else {
		printf("adreno8: tree %#llx (%u words) not printed: over the dump's size\n", base, count);
	}

	for (uint32_t at = 0; at < count;) {
		uint32_t header, size, a, b, c;

		if (!bo_word(base + 4ull * at, &header))
			return;
		if (header >> 28 == 7)
			size = header & 0x7fff;
		else if (header >> 28 == 4)
			size = header & 0x7f;
		else
			return;

		uint32_t opcode = (header >> 16) & 0x7f;
		uint64_t body = base + 4ull * (at + 1);
		if (header >> 28 == 4) {
			for (uint32_t i = 0; i < size && bo_word(body + 4ull * i, &a); i++)
				bo_tree_reg(tree, ((header >> 8) & 0x3ffff) + i, a);
		} else if (opcode == PM4_CONTEXT_REG_BUNCH) {
			for (uint32_t i = 0; i + 1 < size && bo_word(body + 4ull * i, &a) &&
			     bo_word(body + 4ull * (i + 1), &b); i += 2)
				bo_tree_reg(tree, a, b);
		} else if ((opcode == PM4_INDIRECT_BUFFER || opcode == PM4_INDIRECT_BUFFER_CHAIN) &&
		    size >= 3 && depth < TREE_DEPTH && bo_word(body, &a) && bo_word(body + 4, &b) &&
		    bo_word(body + 8, &c)) {
			bo_tree_walk(tree, a | (uint64_t)b << 32, c & 0xfffff, depth + 1);
		} else if (opcode == PM4_SET_DRAW_STATE && depth < TREE_DEPTH) {
			for (uint32_t i = 0; i + 3 <= size && bo_word(body + 4ull * i, &a) &&
			     bo_word(body + 4ull * (i + 1), &b) && bo_word(body + 4ull * (i + 2), &c); i += 3)
				if ((a & 0xffff) && !(a & DRAW_STATE_DISABLE))
					bo_tree_walk(tree, b | (uint64_t)c << 32, a & 0xffff, depth + 1);
		} else if ((opcode == PM4_LOAD_STATE6 || opcode == PM4_LOAD_STATE6_GEOM ||
		    opcode == PM4_LOAD_STATE6_FRAG) && size >= 3 && bo_word(body, &a) &&
		    bo_word(body + 4, &b) && bo_word(body + 8, &c)) {
			uint32_t state_src = (a >> 16) & 3u;
			uint32_t state_type = (a >> 14) & 3u;
			uint32_t num_unit = (a >> 22) & 0x3ffu;
			if (state_src == PM4_STATE_SRC_INDIRECT && num_unit > 0) {
				uint32_t dwords = num_unit * (state_type == PM4_STATE_TYPE_CONSTANTS ? 16u : 4u);
				if (dwords > INDIRECT_MAX_DWORDS)
					dwords = INDIRECT_MAX_DWORDS;
				bo_tree_record_indirect(tree, b | ((uint64_t)c << 32), dwords,
				    (uint8_t)state_type);
			}
		}
		at += size + 1;
	}
}

void
adreno8_bo_dump_tree(uint64_t base, uint32_t count)
{
	static struct bo_tree tree;

	memset(&tree, 0, sizeof(tree));
	bo_tree_walk(&tree, base, count, 0);
	for (uint8_t s = 0; s < BINDLESS_SETS; s++) {
		bo_tree_record_bindless(&tree, tree.gfx_bindless_cur[s], s, false);
		bo_tree_record_bindless(&tree, tree.cs_bindless_cur[s], s, true);
	}
	for (unsigned i = 0; i < tree.indirect_count; i++) {
		const char *kind = tree.indirect_seen[i].state_type == PM4_STATE_TYPE_CONSTANTS ?
		    "indirect tex" : "indirect samp";
		adreno8_bo_dump_words(kind, tree.indirect_seen[i].base, tree.indirect_seen[i].words);
	}
	for (unsigned i = 0; i < tree.bindless_count; i++) {
		const struct bo_bindless_rec *rec = &tree.bindless_seen[i];
		for (unsigned slot = 0; slot < BINDLESS_SLOTS; slot++) {
			uint64_t addr = rec->base + 64ull * slot;
			bool any = false, all_ok = true;
			for (uint32_t w = 0; w < 16; w++) {
				uint32_t word = 0;
				if (!bo_word(addr + 4ull * w, &word)) {
					all_ok = false;
					break;
				}
				if (word != 0)
					any = true;
			}
			if (any || (!all_ok && slot == 0)) {
				char what[48];
				snprintf(what, sizeof(what), "%s bindless %u slot %u",
				    rec->cs ? "cs" : "gfx", rec->set, slot);
				adreno8_bo_dump_words(what, addr, 16);
			}
		}
	}
	for (unsigned i = 0; i < tree.code_count; i++)
		adreno8_bo_dump_words("code", tree.code_seen[i], CODE_WORDS);
	uint64_t bindless_fs = tree.gfx_bindless_cur[4];
	if (!bindless_fs) {
		printf("adreno8: tree: no write to SP_GFX_BINDLESS_BASE[4]\n");
		return;
	}
	for (unsigned slot = FB_READ_FIRST_SLOT; slot < FB_READ_FIRST_SLOT + FB_READ_SLOTS; slot++) {
		char what[48];

		snprintf(what, sizeof(what), "fs bindless slot %u", slot);
		adreno8_bo_dump_words(what, bindless_fs + 64ull * slot, 16);
	}
}

bool
adreno8_bo_release(uint64_t address, uint64_t size)
{
	if (!adreno8_bo_ready()) return false;
	if (!bo_range(address, size)) return bo_fail("release range");
	for (uint64_t at = 0; at < size; at += SMMU_GRANULE) {
		uint64_t *entry = adreno8_space_entry(&adreno8_gpu_space, address + at);
		if (!entry || *entry != ADRENO8_PTE_EXTERNAL) return bo_fail("release ownership");
	}
	uint64_t *guard = adreno8_space_entry(&adreno8_gpu_space, address + size);
	/* A guard that a neighbouring client-chosen BO claimed is left alone; one that is the
	 * zero page is cleared and invalidated here, before the VA can be reused by a writable
	 * BO (K90 v0.3.9): a stale read-only guard translation would fault with FSR=0x8. */
	if (guard != NULL && *guard == bo_guard_pte) {
		*guard = 0;
		if (!adreno8_space_publish_range(&adreno8_gpu_space, address + size, SMMU_GRANULE))
			return bo_fail("release TLB synchronization");
	}
	for (uint64_t at = 0; at < size; at += SMMU_GRANULE)
		*adreno8_space_entry(&adreno8_gpu_space, address + at) = 0;
	bo_note_release(address, size);
	bo_held_bytes -= size + SMMU_GRANULE;
	bo_held_count--;
	return true;
}
