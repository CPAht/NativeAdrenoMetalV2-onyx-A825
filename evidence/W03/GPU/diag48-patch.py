from pathlib import Path
K=Path("/Users/ht/WorkBuddy/2026-12-15-15-38-58/k90-port-ref/hackios-xnu-kernel/xnu/files/bsd/dev")
def patch(path, pairs):
    p=Path(path); s=p.read_text()
    for old,new in pairs:
        c=s.count(old)
        assert c==1, f"{path}: old count {c} for {old[:60]!r}"
        s=s.replace(old,new)
    p.write_text(s)
    print("patched",path)

patch(K/"adreno8/adreno8_bo.c", [
("""static uint32_t bo_history_next;

static void
bo_note_reserve(uint64_t address, uint64_t size)
{
	/*
	 * diag46 (API gpt-6.1-sol 2026-12-29): an address coming back may hide a release that
	 * happened before the GPU retired the last submission that named it. Flag that case
	 * (last_at_release > retired_at_release) on diag21 before the record is overwritten.
	 */
	static uint32_t reuse_logs;
	for (uint32_t i = 1; i <= BO_HISTORY; i++) {
		const struct bo_record *r = &bo_history[(bo_history_next - i) % BO_HISTORY];

		if (r->reserved == 0)
			break;
		if (r->released != 0 && r->address == address && r->size == size &&
		    r->last_at_release > r->retired_at_release && reuse_logs++ < 32) {
			annibale_gpu_diag21("BO_REUSE addr=%#llx size=%lluKB pid=%d->%d last=%u retired=%u",
			    address, (unsigned long long)(size >> 10), r->pid, proc_selfpid(),
			    r->last_at_release, r->retired_at_release);
			break;
		}
	}
	bo_history[bo_history_next++ % BO_HISTORY] = (struct bo_record){
		.address = address, .size = size, .pid = proc_selfpid(),
		.reserved = mach_absolute_time(),
	};
}
""",
"""static uint32_t bo_history_next;

/*
 * diag48 (API Gemini 2026-12-29): keep the recent BO reserve/release timeline in a small
 * in-memory ring with no IOLog in the hot path. It is dumped only once, from the fault
 * snapshot in adreno8_hfi.c, so normal allocation/release timing is not perturbed by USB
 * console writes. Capacity 128 events covers the last few frames of BO traffic.
 */
#define BO_EVENT_COUNT 128
static struct bo_event {
	char op;                        /* 'R' reserve, 'L' release */
	int pid;
	uint64_t address, size;
	uint32_t last, retired;         /* context timestamps sampled at release */
} bo_events[BO_EVENT_COUNT];
static uint32_t bo_event_next;

static void
bo_note_event(char op, uint64_t address, uint64_t size, int pid, uint32_t last, uint32_t retired)
{
	struct bo_event *e = &bo_events[bo_event_next++ % BO_EVENT_COUNT];

	e->op = op;
	e->address = address;
	e->size = size;
	e->pid = pid;
	e->last = last;
	e->retired = retired;
}

void
adreno8_bo_dump_recent(unsigned max_n)
{
	static bool dumped;
	unsigned total;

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

		annibale_gpu_diag21("bo_recent %c addr=%#llx size=%lluKB pid=%d last=%u retired=%u",
		    e->op, e->address, (unsigned long long)(e->size >> 10), e->pid,
		    e->last, e->retired);
	}
}

static void
bo_note_reserve(uint64_t address, uint64_t size)
{
	bo_note_event('R', address, size, proc_selfpid(), 0, 0);
	bo_history[bo_history_next++ % BO_HISTORY] = (struct bo_record){
		.address = address, .size = size, .pid = proc_selfpid(),
		.reserved = mach_absolute_time(),
	};
}
"""),
("""		if (r->reserved != 0 && r->released == 0 && r->address == address && r->size == size) {
			r->released = mach_absolute_time();
			r->last_at_release = adreno8_context_last();
			r->retired_at_release = adreno8_context_retired();
			/* diag46: one line per release, read-only snapshot for the 497->514 reuse audit. */
			{
				static uint32_t release_logs;

				if (release_logs++ < 64)
					annibale_gpu_diag21("BO_REL addr=%#llx size=%lluKB pid=%d last=%u retired=%u",
					    address, (unsigned long long)(size >> 10), r->pid,
					    r->last_at_release, r->retired_at_release);
			}
			return;
		}
""",
"""		if (r->reserved != 0 && r->released == 0 && r->address == address && r->size == size) {
			r->released = mach_absolute_time();
			r->last_at_release = adreno8_context_last();
			r->retired_at_release = adreno8_context_retired();
			bo_note_event('L', address, size, r->pid, r->last_at_release,
			    r->retired_at_release);
			return;
		}
"""),
])
patch(K/"adreno8/adreno8_bo_private.h", [
("""/* Look up the owning BO (live or recently released) for a GPU VA such as CP IB1/IB2. */
void adreno8_bo_describe_owner(const char *what, uint64_t address);
""",
"""/* Look up the owning BO (live or recently released) for a GPU VA such as CP IB1/IB2. */
void adreno8_bo_describe_owner(const char *what, uint64_t address);
/* diag48: print the last `max_n` reserve/release events kept in memory, once per boot. */
void adreno8_bo_dump_recent(unsigned max_n);
"""),
])
patch(K/"adreno8/adreno8_hfi.c", [
("""#include "adreno8_context_private.h"
#include <sys/annibale_input.h>
""",
"""#include "adreno8_context_private.h"
#include "adreno8_bo_private.h"
#include <sys/annibale_input.h>
"""),
("""			annibale_gpu_diag21("hfi_snapq %s q=%u st=%#x cap=%u rd=%u wr=%u",
			    tag, q, adreno8_rd(h), adreno8_rd(h + 12),
			    adreno8_rd(h + 40), adreno8_rd(h + 44));
		}
	}
}
""",
"""			annibale_gpu_diag21("hfi_snapq %s q=%u st=%#x cap=%u rd=%u wr=%u",
			    tag, q, adreno8_rd(h), adreno8_rd(h + 12),
			    adreno8_rd(h + 40), adreno8_rd(h + 44));
		}
	}
	annibale_gpu_diag21("hfi_snap_sw %s seq=%u step=%u fault_bits=%#x secure=%u direct=%u",
	    tag, adreno8_hfi_seq, adreno8_step, adreno8_memory_fault_bits(),
	    adreno8_gpu8_secure_mode, (unsigned)(adreno8_direct_ring ? 1 : 0));
	adreno8_bo_dump_recent(32);
}

void
adreno8_hfi_diag_snapshot(const char *tag)
{
	adreno8_hfi_snapshot(tag);
}
"""),
("""	{
		static uint32_t tx_logs;
		if ((id == 3 || id == 10 || id == 11 || id == 14 || id == 15) && tx_logs++ < 28)
			annibale_gpu_diag21("hfi_tx id=%u what=%s seq=%u n=%u p0=%#x p1=%#x",
			    id, what, msg[0] >> 20, count + 1, count > 0 ? msg[1] : 0,
			    count > 1 ? msg[2] : 0);
	}
""",
"""	{
		static uint32_t tx_logs;
		if (adreno8_hfi_trace && (id == 3 || id == 10 || id == 11 || id == 14 ||
		    id == 15) && tx_logs++ < 28)
			annibale_gpu_diag21("hfi_tx id=%u what=%s seq=%u n=%u p0=%#x p1=%#x",
			    id, what, msg[0] >> 20, count + 1, count > 0 ? msg[1] : 0,
			    count > 1 ? msg[2] : 0);
	}
"""),
])
patch(K/"adreno8/adreno8_hwsched_private.h", [
("""/* Drain response/debug queues and stop allocations on transport or device faults. */
bool adreno8_hfi_poll(void);
""",
"""/* Drain response/debug queues and stop allocations on transport or device faults. */
bool adreno8_hfi_poll(void);
/* diag48: read-only GMU/queue/BO snapshot for fault reports; bounded and side-effect free. */
void adreno8_hfi_diag_snapshot(const char *tag);
"""),
])
patch(K/"adreno8/adreno8_private.h", [
("""extern bool adreno8_gpu8_keep;
extern bool adreno8_gpu8_ifpc;
""",
"""extern bool adreno8_gpu8_keep;
extern bool adreno8_gpu8_ifpc;
extern bool adreno8_hfi_trace;   /* diag48: opt-in HFI transmit trace, default off */
"""),
])
patch(K/"adreno8/adreno8.c", [
("""bool adreno8_gpu8_keep, adreno8_gpu8_ifpc, adreno8_gpu8_preempt, adreno8_gpu8_return;
""",
"""bool adreno8_gpu8_keep, adreno8_gpu8_ifpc, adreno8_gpu8_preempt, adreno8_gpu8_return;
bool adreno8_hfi_trace;
"""),
("""	adreno8_gpu8_preempt = PE_parse_boot_argn("adreno8_preempt", &one, sizeof(one)) && one != 0;
	one = 0;
""",
"""	adreno8_gpu8_preempt = PE_parse_boot_argn("adreno8_preempt", &one, sizeof(one)) && one != 0;
	one = 0;
	adreno8_hfi_trace = PE_parse_boot_argn("adreno8_hfi_trace", &one, sizeof(one)) && one != 0;
	one = 0;
"""),
])
patch(K/"annibale/annibale_gpu_dispatch.c", [
("""		annibale_gpu_diag21("GPU_REPORT why=%s last=%u retired=%u smmu_fault=%u",
		    why, adreno8_context_last(), adreno8_context_retired(), adreno8_gpu_faulted());
	}
""",
"""		annibale_gpu_diag21("GPU_REPORT why=%s last=%u retired=%u smmu_fault=%u",
		    why, adreno8_context_last(), adreno8_context_retired(), adreno8_gpu_faulted());
	}
	adreno8_hfi_diag_snapshot("report");
"""),
])
