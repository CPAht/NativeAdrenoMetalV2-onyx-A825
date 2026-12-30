/* SM8750 GMU HFI queues, resource tables and GX diagnostics. */
#include "adreno8_private.h"
#include "adreno8_hwsched_private.h"
#include "adreno8_memory_private.h"
#include "adreno8_clock_private.h"
#include "adreno8_context_private.h"
#include "adreno8_bo_private.h"
#include <sys/annibale_input.h>
#include <kern/sched_prim.h>

#define printf adreno8_say

static unsigned adreno8_hfi_seq;
static bool adreno8_ordinary_attempted, adreno8_ordinary_started;
bool adreno8_hfi_tables_sent;

/*
 * diag46 (API gpt-6.1-sol 2026-12-29, docs/external-api/2026-12-29-api-p3-diag45b-hfi-failure.md):
 * the HFI failure reasons only went to printf (screen); mirror a compact copy to diag21 so the
 * exact branch survives a serial/log capture. Read-only instrumentation, bounded to 32 lines each.
 */
static void
adreno8_hfi_why(const char *why, uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
	static uint32_t why_logs;

	if (why_logs++ < 32)
		annibale_gpu_diag21("hfi_why %s a=%#x b=%#x c=%#x d=%#x", why, a, b, c, d);
}

static void
adreno8_hfi_why_send(const char *why, uint32_t id, const char *what, uint32_t seq, uint32_t x)
{
	static uint32_t send_logs;

	if (send_logs++ < 32)
		annibale_gpu_diag21("hfi_send %s id=%u what=%s seq=%u x=%#x", why, id, what, seq, x);
}

static vm_offset_t
adreno8_queue_header(unsigned queue)
{
	return adreno8_hfi_view_table + ADRENO8_HFI_HEADER(queue) * 4;
}

/*
 * diag47: read-only snapshot at an HFI failure. Reads GMU status words and the three queue
 * headers; writes no GMU or queue memory, does not advance any read pointer.
 */
static void
adreno8_hfi_snapshot(const char *tag)
{
	static uint32_t snapshot_logs;
	vm_offset_t b = adreno8_gmu.base;
	vm_offset_t t = adreno8_hfi_view_table;

	if (snapshot_logs++ >= 4)
		return;
	if (b != 0) {
		annibale_gpu_diag21("hfi_snap %s info=%#x init=%#x ctrl=%#x mask=%#x pwr=%#x rpmh=%#x busy=%#x ao=%#x fence=%#x",
		    tag, adreno8_rd(b + GMU_GMU2HOST_INFO), adreno8_rd(b + GMU_FW_INIT_RESULT),
		    adreno8_rd(b + GMU_HFI_CTRL_STATUS), adreno8_rd(b + GMU_GMU2HOST_MASK),
		    adreno8_rd(b + GMU_PWR_CLK_STATUS), adreno8_rd(b + GMU_RPMH_POWER_STATE),
		    adreno8_rd(b + GMU_CX_BUSY_STATUS), adreno8_rd(b + GMU_AO_INTERRUPT_STATUS),
		    adreno8_rd(b + GMU_AHB_FENCE_STATUS));
	}
	if (t != 0) {
		for (unsigned q = 0; q < ADRENO8_HFI_QUEUE_COUNT; q++) {
			vm_offset_t h = adreno8_queue_header(q);
			annibale_gpu_diag21("hfi_snapq %s q=%u st=%#x cap=%u rd=%u wr=%u",
			    tag, q, adreno8_rd(h), adreno8_rd(h + 12),
			    adreno8_rd(h + 40), adreno8_rd(h + 44));
		}
	}
	annibale_gpu_diag21("hfi_snap_sw %s seq=%u step=%u fault_bits=%#x secure=%u direct=%u",
	    tag, adreno8_hfi_seq, adreno8_step, adreno8_memory_fault_bits(),
	    adreno8_gpu8_secure_mode, (unsigned)(adreno8_direct_ring ? 1 : 0));
	adreno8_bo_dump_recent(64);
}

void
adreno8_hfi_diag_snapshot(const char *tag)
{
	adreno8_hfi_snapshot(tag);
}

static bool
adreno8_queue_indices(vm_offset_t header, uint32_t *read, uint32_t *write)
{
	*read = adreno8_rd(header + 40);
	*write = adreno8_rd(header + 44);
	return adreno8_rd(header) == 1 &&
	       adreno8_rd(header + 12) == ADRENO8_HFI_QUEUE_DWORDS &&
	       *read < ADRENO8_HFI_QUEUE_DWORDS && *write < ADRENO8_HFI_QUEUE_DWORDS &&
	       ((*read | *write) & 3) == 0;
}

static bool
adreno8_queue_write(const uint32_t *msg, uint32_t dwords)
{
	vm_offset_t header = adreno8_queue_header(0);
	uint32_t read, write, space, aligned = (dwords + 3) & ~3u;

	if (dwords == 0 || dwords > ADRENO8_HFI_MAX_DWORDS ||
	    !adreno8_queue_indices(header, &read, &write)) {
		return false;
	}
	space = (read + ADRENO8_HFI_QUEUE_DWORDS - write - 1) % ADRENO8_HFI_QUEUE_DWORDS;
	if (space < aligned) {
		printf("adreno8: %u: command queue has %u free words; needs %u\n", adreno8_step, space, aligned);
		return false;
	}
	/* The unused slot distinguishes full from empty; padding is part of the allocation. */
	for (uint32_t i = 0; i < aligned; i++) {
		adreno8_wr(adreno8_hfi_view_cmd + 4 * write, i < dwords ? msg[i] : 0xfafafafa);
		write = (write + 1) % ADRENO8_HFI_QUEUE_DWORDS;
	}
	adreno8_settle();
	bool raw = (msg[0] & 0x000f00ffu) == 131;
	if (raw) adreno8_announce("RAW131 payload ready: %u dwords; producer publication follows", dwords);
	/* Firmware can observe the published producer before notification. Keep
	 * diagnostics outside the vendor's producer/barrier/doorbell sequence. */
	adreno8_wr(header + 44, write);
	adreno8_settle();
	adreno8_wr(adreno8_gmu.base + GMU_HOST2GMU_SET, 1);
	if (raw) printf("adreno8: RAW131 producer %u and doorbell writes returned\n", write);
	return true;
}

/* Return the actual message length, zero for an empty queue, or -1 for a corrupt queue. */
static int
adreno8_queue_read(unsigned queue, uint32_t *msg)
{
	vm_offset_t header = adreno8_queue_header(queue);
	vm_offset_t data = queue == 1 ? adreno8_hfi_view_resp : adreno8_hfi_view_debug;
	uint32_t read, write, dwords, aligned, used;

	if (!adreno8_queue_indices(header, &read, &write)) {
		adreno8_hfi_why("q_idx", queue, adreno8_rd(header),
		    (adreno8_rd(header + 40) & 0xffffu) | (adreno8_rd(header + 44) << 16),
		    adreno8_rd(header + 12));
		return -1;
	}
	if (read == write) {
		return 0;
	}
	/* Read the producer index before reading its message data through the uncached alias. */
	adreno8_settle();
	msg[0] = adreno8_rd(data + 4 * read);
	dwords = (msg[0] >> 8) & 0xff;
	aligned = (dwords + 3) & ~3u;
	used = (write + ADRENO8_HFI_QUEUE_DWORDS - read) % ADRENO8_HFI_QUEUE_DWORDS;
	if (dwords == 0 || aligned > used) {
		adreno8_hfi_why("q_len", queue, msg[0], dwords, used);
		return -1;
	}
	for (uint32_t i = 1; i < dwords; i++) {
		msg[i] = adreno8_rd(data + 4 * ((read + i) % ADRENO8_HFI_QUEUE_DWORDS));
	}
	adreno8_settle();
	adreno8_wr(header + 40, (read + aligned) % ADRENO8_HFI_QUEUE_DWORDS);
	adreno8_settle();
	return (int)dwords;
}

static bool
adreno8_hfi_reply(uint32_t id, const uint32_t *payload, uint32_t count)
{
	uint32_t msg[11];

	if (count == 0 || count > 10) {
		return false;
	}
	adreno8_hfi_seq = (adreno8_hfi_seq + 1) & 0xfff;
	msg[0] = (adreno8_hfi_seq << 20) | (1u << 16) | ((count + 1) << 8) | id;
	memcpy(msg + 1, payload, count * sizeof(*payload));
	return adreno8_queue_write(msg, count + 1);
}

static bool
adreno8_hfi_failed(void)
{
	static uint32_t diag21_hfi_fail_logs;

	if (diag21_hfi_fail_logs++ < 8) {
		annibale_gpu_diag21("hfi_failed step=%u", adreno8_step);
		adreno8_hfi_snapshot("fail");
	}
	if (adreno8_direct_ring) adreno8_ordinary_attempted = true;
	adreno8_ordinary_started = false;
	adreno8_hwsched_memory_failed();
	return false;
}

static bool
adreno8_hfi_health(void)
{
	uint32_t irq = adreno8_rd(adreno8_gmu.base + GMU_GMU2HOST_INFO);
	uint32_t init = adreno8_rd(adreno8_gmu.base + GMU_FW_INIT_RESULT);

	adreno8_wr(adreno8_gmu.base + GMU_GMU2HOST_CLR, irq & 5u);
	if ((irq & (1u << 15)) || (init & GMU_FW_FAILED)) {
		adreno8_hfi_why("gmu_fault", irq, init, adreno8_rd(adreno8_gmu.base + GMU_HFI_CTRL_STATUS), adreno8_step);
		printf("adreno8: %u: GMU fault during HFI: interrupt %#x init %#x\n", adreno8_step, irq, init);
		return false;
	}
	if ((adreno8_direct_ring || adreno8_gpu8_secure_mode == SECURE_MODE_TRANSLATION_B) && adreno8_gpu_faulted()) {
		adreno8_hfi_why("space_fault", adreno8_memory_fault_bits(), adreno8_gpu8_secure_mode, adreno8_direct_ring, 0);
		printf("adreno8: HFI stopped after an address-space fault\n");
		return false;
	}
	return true;
}

/*
 * How long the GPU worked, from the GMU's TS_RETIRE notifications (kgsl's hfi_ts_retire_cmd:
 * header, context, timestamp, type, then the 64-bit always-on counts at 19.2 MHz submitted_to_rb,
 * sop, eop, retired_on_gmu and active, then a version). The time is eop - sop, which kgsl reports
 * as the work's active time for GMU firmware older than HFI minor 4.
 */
static uint64_t retired_ticks;
uint64_t adreno8_retired_total;                 /* never reset: adreno8_speed_tick()'s measure of load */
static uint32_t retired_count, retired_by[7];
extern void annibale_tl(const char *format, ...) __printflike(1, 2);

/*
 * Boot-arg gpu_tl=1: a line for every submission retired, "tl: R TIMESTAMP sub US sop US eop US",
 * the always-on counts in microseconds: TIMESTAMP is the one tl: Q printed at the submission, so
 * the two give the time from the submission to the GPU starting on it, and how long it ran.
 */
static int retire_lines = -1;
#define LONG_SUBMISSION_US      250000

static void
adreno8_retire_note(const uint32_t *msg)
{
	static const uint64_t limits_us[6] = {100, 250, 500, 1000, 2000, 4000};
	uint64_t sop = msg[6] | (uint64_t)msg[7] << 32, eop = msg[8] | (uint64_t)msg[9] << 32;
	uint64_t ticks = eop > sop ? eop - sop : 0;
	unsigned bucket = 0;

	if (retire_lines < 0) {
		uint32_t on = 0;

		retire_lines = PE_parse_boot_argn("gpu_tl", &on, sizeof(on)) && on != 0;
	}
	if (retire_lines) {
		uint64_t submitted = msg[4] | (uint64_t)msg[5] << 32, nanos;
		static bool clocked;

		if (!clocked) {
			/* the two clocks side by side once, for matching these lines with the ones in mach time */
			uint32_t hi = adreno8_rd(adreno8_gmu.base + GMU_ALWAYS_ON_HI), lo = adreno8_rd(adreno8_gmu.base + GMU_ALWAYS_ON_LO);

			absolutetime_to_nanoseconds(mach_absolute_time(), &nanos);
			if (hi != adreno8_rd(adreno8_gmu.base + GMU_ALWAYS_ON_HI)) {
				lo = adreno8_rd(adreno8_gmu.base + GMU_ALWAYS_ON_LO);
				hi = adreno8_rd(adreno8_gmu.base + GMU_ALWAYS_ON_HI);
			}
			annibale_tl("tl: R clock ao %llu mach %llu\n", ((uint64_t)hi << 32 | lo) * 10 / 192, nanos / 1000);
			clocked = true;
		}

		annibale_tl("tl: R %u ctx %u sub %llu sop %llu eop %llu\n", msg[2], msg[1], submitted * 10 / 192, sop * 10 / 192, eop * 10 / 192);
	}

	if (ticks * 10 / 192 >= LONG_SUBMISSION_US) {
		printf("adreno8: ctx %u submission %u ran %llu ms on the GPU\n", msg[1], msg[2], ticks * 10 / 192 / 1000);
	}
	while (bucket < 6 && ticks * 10 / 192 >= limits_us[bucket]) bucket++;
	retired_by[bucket]++;
	retired_count++;
	retired_ticks += ticks;
	__atomic_fetch_add(&adreno8_retired_total, ticks, __ATOMIC_RELAXED);
}

/* What the notifications said since this was last asked (annibale_gpu_worked's contract). */
void
adreno8_hfi_worked(uint64_t *microseconds, uint32_t *count, uint32_t by[7])
{
	*microseconds = retired_ticks * 10 / 192;
	*count = retired_count;
	memcpy(by, retired_by, sizeof(retired_by));
	memset(retired_by, 0, sizeof(retired_by));
	retired_ticks = 0;
	retired_count = 0;
}

/*
 * The GMU's "hfi" interrupt (the K90 DT's gmu node: SPI 0x130, level-triggered) comes when the GMU
 * posts to the message queue, which it does for every TS_RETIRE. With boot-arg gpu_irq=1 (the
 * default) whoever waits for the GPU sleeps until the next one (adreno8_hfi_irq_pause) instead of
 * looking again every 200 us; the EOP word in memory stays the completion check, so a missed
 * interrupt costs at most the pause's limit. Over HFI_IRQ_FLOOD of them in 100 ms the interrupt is
 * masked again for the run and the waits go back to looking.
 */
#define ADRENO8_HFI_INTID       (32 + 0x130)
#define HFI_IRQ_FLOOD           20000
extern kern_return_t gic_v3_spi_attach(uint32_t intid, bool edge, void (*handler)(void *context, uint32_t intid), void *context);
extern void gic_v3_spi_mask(uint32_t intid);
static uint32_t hfi_irqs;                 /* (atomic) */
static bool hfi_irq_on;
static uint64_t hfi_irq_window;
static uint32_t hfi_irq_in_window;

static void
adreno8_hfi_interrupt(void *context __unused, uint32_t intid)
{
	uint64_t now = mach_absolute_time(), ns;
	uint32_t info = adreno8_rd(adreno8_gmu.base + GMU_GMU2HOST_INFO);

	adreno8_wr(adreno8_gmu.base + GMU_GMU2HOST_CLR, info & 5u);
	absolutetime_to_nanoseconds(now - hfi_irq_window, &ns);
	if (ns >= 100 * NSEC_PER_MSEC) {
		hfi_irq_window = now;
		hfi_irq_in_window = 0;
	}
	if (++hfi_irq_in_window > HFI_IRQ_FLOOD) {
		adreno8_wr(adreno8_gmu.base + GMU_GMU2HOST_MASK, ~0u);
		gic_v3_spi_mask(intid);
		hfi_irq_on = false;
	}
	__atomic_fetch_add(&hfi_irqs, 1, __ATOMIC_RELAXED);
	thread_wakeup((event_t)&hfi_irqs);
}

void
adreno8_hfi_irq_attach(void)
{
	uint32_t wanted = 1;

	PE_parse_boot_argn("gpu_irq", &wanted, sizeof(wanted));
	if (wanted == 0 || adreno8_direct_ring || adreno8_gmu.base == 0) {
		printf("adreno8: waits for the GPU look every 200 us (gpu_irq=%u)\n", wanted);
		return;
	}
	if (gic_v3_spi_attach(ADRENO8_HFI_INTID, false, adreno8_hfi_interrupt, NULL) != KERN_SUCCESS) {
		printf("adreno8: the GMU's interrupt %u could not be attached; waits look every 200 us\n", ADRENO8_HFI_INTID);
		return;
	}
	hfi_irq_on = true;
	adreno8_wr(adreno8_gmu.base + GMU_GMU2HOST_MASK, ~1u);     /* the message queue's bit only */
	printf("adreno8: waits for the GPU sleep until the GMU's message interrupt %u\n", ADRENO8_HFI_INTID);
}

uint32_t
adreno8_hfi_irq_count(void)
{
	return __atomic_load_n(&hfi_irqs, __ATOMIC_RELAXED);
}

/* `seen` is adreno8_hfi_irq_count() from before the caller's last look, so that one which came since is not slept through. */
void
adreno8_hfi_irq_pause(uint32_t seen, uint32_t poll_us, uint32_t longest_us)
{
	if (!hfi_irq_on) {
		delay_for_interval(poll_us, NSEC_PER_USEC);
		return;
	}
	assert_wait_timeout((event_t)&hfi_irqs, THREAD_UNINT, longest_us, NSEC_PER_USEC);
	if (__atomic_load_n(&hfi_irqs, __ATOMIC_RELAXED) != seen) {
		clear_wait(current_thread(), THREAD_AWAKENED);
	} else {
		thread_block(THREAD_CONTINUE_NULL);
	}
}

/* Gen8 F2H context_bad (HFI 150) layout, per CodeLinaro gen8 adreno_hfi.h:
 *   hdr, version, fault_info gc{ctxt_id,policy,ts}, fault_info lpac{ctxt_id,policy,ts},
 *   error, payload_section[] { u16 type; u16 dwords; u32 data[] (key,value pairs) }. */
#define ADRENO8_HFI_CTXT_BAD_VERSION      1u
#define ADRENO8_HFI_CTXT_BAD_MIN_WORDS    9u
#define ADRENO8_HFI_PAYLOAD_FAULT_REGS    1u
#define ADRENO8_HFI_PAYLOAD_RB            2u
#define ADRENO8_HFI_GPU_HW_HANG           601u
#define ADRENO8_HFI_INVALID_CTXT          0xffffffffu

static const char *
adreno8_hfi_error_name(uint32_t error)
{
	switch (error) {
	case ADRENO8_HFI_GPU_HW_HANG: return "GMU_GPU_HW_HANG";
	case 600u: return "GMU_CP_HW_ERROR";
	case 602u: return "GMU_GPU_PREEMPT_TIMEOUT";
	case 603u: return "GMU_GPU_SW_HANG";
	case 604u: return "GMU_CP_OPCODE_ERROR";
	default: return "unknown";
	}
}

static void
adreno8_hfi_dump_context_bad_payload(const uint32_t *msg, unsigned words, unsigned start)
{
	unsigned at = start;
	while (at < words) {
		if (words - at < 2u) {
			printf("adreno8: HFI 150 payload header truncated at word %u\n", at);
			return;
		}
		uint32_t hdr = msg[at++];
		uint32_t ptype = hdr & 0xffffu;
		uint32_t dwords = hdr >> 16;
		if (dwords > words - at) {
			printf("adreno8: HFI 150 payload type %u length %u exceeds message (%u left)\n",
			    ptype, dwords, words - at);
			return;
		}
		const uint32_t *data = &msg[at];
		if (ptype == ADRENO8_HFI_PAYLOAD_RB) {
			uint32_t rb_id = ~0u, rptr = ~0u, wptr = ~0u, sizedwords = ~0u;
			uint32_t queued_ts = ~0u, retired_ts = ~0u, addr_lo = 0, addr_hi = 0;
			for (uint32_t i = 0; i + 1u < dwords; i += 2u) {
				uint32_t key = data[i], val = data[i + 1u];
				switch (key) {
				case 1u: rb_id = val; break;
				case 2u: rptr = val; break;
				case 3u: wptr = val; break;
				case 4u: sizedwords = val; break;
				case 5u: queued_ts = val; break;
				case 6u: retired_ts = val; break;
				case 7u: addr_lo = val; break;
				case 8u: addr_hi = val; break;
				default: break;
				}
			}
			printf("adreno8: HFI 150 PAYLOAD_RB id=%u rptr=%#x wptr=%#x sizedwords=%#x "
			    "queued_ts=%u retired_ts=%u gpuaddr=%#x%08x dwords=%u\n",
			    rb_id, rptr, wptr, sizedwords, queued_ts, retired_ts, addr_hi, addr_lo, dwords);
		} else if (ptype == ADRENO8_HFI_PAYLOAD_FAULT_REGS) {
			printf("adreno8: HFI 150 PAYLOAD_FAULT_REGS dwords=%u:", dwords);
			for (uint32_t i = 0; i + 1u < dwords; i += 2u)
				printf(" k%u=%#x", data[i], data[i + 1u]);
			printf("\n");
		} else {
			printf("adreno8: HFI 150 payload type=%u dwords=%u:", ptype, dwords);
			for (uint32_t i = 0; i < dwords; i++)
				printf(" %#x", data[i]);
			printf("\n");
		}
		if (dwords & 1u)
			printf("adreno8: HFI 150 payload type %u has odd dword count %u\n", ptype, dwords);
		at += dwords;
	}
}

/* The ACK waiter and EOP polling use the same message handling. A bounded drain
 * keeps a producer that fills a queue continuously from extending a timeout. */
static bool
adreno8_hfi_pump(uint32_t request, bool *ack, unsigned *notices)
{
	uint32_t resp[ADRENO8_HFI_MAX_DWORDS], id = request & 0xff;

	if (!adreno8_hfi_health()) return false;
	for (unsigned queue = 2; queue != 0; queue--) {
		for (unsigned seen = 0; seen < ADRENO8_HFI_QUEUE_DWORDS / 4; seen++) {
			int words = adreno8_queue_read(queue, resp);
			uint32_t type, received_id;

			if (words == 0) break;
			if (words < 0) {
				adreno8_hfi_why("pump_qcorrupt", queue, request, resp[0], 0);
				printf("adreno8: %u: HFI queue %u has invalid indices or message length\n", adreno8_step, queue);
				return false;
			}
			type = (resp[0] >> 16) & 0xf;
			received_id = resp[0] & 0xff;
			if (type == 1) {
				if (words < 3) {
					adreno8_hfi_why("pump_short_ack", queue, resp[0], words, request);
					printf("adreno8: %u: short HFI ACK (%d words)\n", adreno8_step, words);
					return false;
				}
				/* Gen8 echoes the full header; warmboot recording may change bit 19. */
				if (!request || queue != 1 || (resp[1] & ~(1u << 19)) != request) {
					if ((*notices)++ < 8)
						printf("adreno8: %u: unrelated HFI ACK %#x; waiting for %#x\n", adreno8_step, resp[1], request);
					continue;
				}
				/* FEATURE_CTRL uses the v5 data/error ACK; startup requires both to be zero. */
				if (id == 11) {
					if (words < 4) {
						adreno8_hfi_why("pump_short_fc", resp[0], words, request, 0);
						printf("adreno8: %u: short FEATURE_CTRL ACK (%d words)\n", adreno8_step, words);
						return false;
					}
					printf("adreno8: %u: HFI 11 ACK: data %#x error %#x\n", adreno8_step, resp[2], resp[3]);
					if (resp[3] != 0) {
						adreno8_hfi_why("pump_fc_err", resp[0], resp[2], resp[3], request);
						return false;
					}
				}
				if (id == 30)
					printf("adreno8: %u: HFI 30 ACK: data %#x error %#x (%d words)\n", adreno8_step, resp[2], words > 3 ? resp[3] : 0, words);
				/* These HWSCHED messages share gen8_hfi_send_cmd_async's status contract. */
				bool hwsched = !adreno8_direct_ring &&
				    (id == 10 || id == 128 || id == 129 || id == 131 || id == 134);
				if (hwsched ? resp[2] == 0xffffffffu : resp[2] != 0) {
					adreno8_hfi_why("pump_ack_err", id, resp[2], resp[3], resp[0]);
					printf("adreno8: %u: HFI %u failed: %#x\n", adreno8_step, id, resp[2]);
					return false;
				}
				*ack = true;
			} else if (type == 0 && (received_id == 100 || received_id == 150)) {
				uint32_t ctx = words >= 2 ? resp[1] : 0;
				uint32_t ts = words >= 3 ? resp[2] : 0;
				uint32_t err = words >= 4 ? resp[3] : 0;

				printf("adreno8: %u: HFI fatal message %u data %#x (%d words)\n",
				    adreno8_step, received_id, ctx, words);
				for (int at = 0; at < words; at += 8) {
					char line[8 * 9 + 1];
					unsigned used = 0;
					for (int i = at; i < words && i < at + 8; i++)
						used += (unsigned)snprintf(line + used, sizeof(line) - used, " %08x", resp[i]);
					printf("adreno8: %u: HFI %u word %d:%s\n", adreno8_step, received_id, at, line);
				}
				/* Gen8 HFI 150 uses the versioned context_bad layout, not legacy
				 * {ctxt_id,policy,ts,error}. A version=1 message whose gc/lpac context IDs are
				 * 0xffffffff is a global GPU error (e.g. 601 GMU_GPU_HW_HANG), not a context fault. */
				if (received_id == 150 && words >= (int)ADRENO8_HFI_CTXT_BAD_MIN_WORDS &&
				    resp[1] == ADRENO8_HFI_CTXT_BAD_VERSION) {
					uint32_t gc_ctxt = resp[2], gc_policy = resp[3], gc_ts = resp[4];
					uint32_t lpac_ctxt = resp[5], lpac_policy = resp[6], lpac_ts = resp[7];
					uint32_t gerr = resp[8];

					printf("adreno8: %u: HFI 150 gen8: ver=%u gc{ctxt=%u policy=%u ts=%u} "
					    "lpac{ctxt=%u policy=%u ts=%u} error=%u(%s)\n",
					    adreno8_step, resp[1], gc_ctxt, gc_policy, gc_ts,
					    lpac_ctxt, lpac_policy, lpac_ts, gerr, adreno8_hfi_error_name(gerr));
					adreno8_hfi_dump_context_bad_payload(resp, (unsigned)words,
					    ADRENO8_HFI_CTXT_BAD_MIN_WORDS);
					if (gerr == ADRENO8_HFI_GPU_HW_HANG) {
						printf("adreno8: %u: GPU hang detected (GMU_GPU_HW_HANG); "
						    "no context fault recorded\n", adreno8_step);
					} else {
						bool recorded = false;
						if (gc_ctxt != ADRENO8_HFI_INVALID_CTXT)
							recorded = adreno8_context_record_fault(gc_ctxt, gc_ts, gerr);
						if (!recorded && lpac_ctxt != ADRENO8_HFI_INVALID_CTXT)
							recorded = adreno8_context_record_fault(lpac_ctxt, lpac_ts, gerr);
						if (recorded)
							continue;
					}
					adreno8_gpu_hang_dump();
					adreno8_hfi_why("pump_150", resp[1], resp[8], resp[2], words);
					return false;
				}
				if (received_id == 150)
					printf("adreno8: %u: HFI 150 legacy/short layout (%d words, ver=%#x) fallback\n",
					    adreno8_step, words, words >= 2 ? resp[1] : 0u);
				/* When preempt isolates a non-compositor app context, keep HFI alive for remaining contexts. */
				if (received_id == 150 && !adreno8_direct_ring &&
				    adreno8_context_record_fault(ctx, ts, err)) {
					continue;
				}
				/* The GMU reports the hang here, often before any wait times out and while
				 * GX is still up, so the CP state is read now. */
				if (received_id == 150)
					adreno8_gpu_hang_dump();
				adreno8_hfi_why("pump_150_legacy", received_id, ctx, ts, err);
				return false;
			} else if (type == 0 && received_id == 133) {
				/* EOP memory remains the completion check; this packet is a notification. */
				if (queue != 1 || words != 15) {
					adreno8_hfi_why("pump_133", queue, words, resp[0], request);
					return false;
				}
				adreno8_retire_note(resp);
			} else if (type == 0 && received_id == 101 && words >= 4) {
				if ((*notices)++ < 8)
					printf("adreno8: %u: GMU debug type %u timestamp %u data %#x\n", adreno8_step, resp[1], resp[2], resp[3]);
			} else if (type == 0 && (received_id == 20 || received_id == 110)) {
				uint32_t reply[10], reply_words = 0;
				if (adreno8_direct_ring || id != 10 || queue != 1 ||
				    !adreno8_hwsched_request(resp, (uint32_t)words, reply, &reply_words) ||
				    !adreno8_hfi_reply(received_id, reply, reply_words)) {
					adreno8_hfi_why("pump_start_req", received_id, words, reply_words, id);
					printf("adreno8: START resource request %u failed (%d words)\n", received_id, words);
					return false;
				}
			} else {
				if (id == 10 && queue == 1) {
					adreno8_hfi_why("pump_start_resp", resp[0], words, queue, id);
					printf("adreno8: unexpected START response %#x (%d words)\n", resp[0], words);
					return false;
				}
				if ((*notices)++ < 8)
					printf("adreno8: %u: unhandled HFI header %#x (%d words)\n", adreno8_step, resp[0], words);
			}
		}
	}
	return adreno8_hfi_health();
}

bool
adreno8_hfi_poll(void)
{
	unsigned notices = 0;
	bool ack = false;
	if (adreno8_direct_ring && adreno8_ordinary_attempted && !adreno8_ordinary_started) {
		adreno8_hfi_why("poll_ordinary", adreno8_step, adreno8_hfi_seq, 0, 0);
		return adreno8_hfi_failed();
	}
	if (adreno8_gmu.base == 0 || adreno8_hfi_view_table == 0 ||
	    adreno8_hfi_view_resp == 0 || adreno8_hfi_view_debug == 0) {
		adreno8_hfi_why("poll_views", adreno8_gmu.base, adreno8_hfi_view_table,
		    adreno8_hfi_view_resp, adreno8_hfi_view_debug);
		adreno8_hfi_failed();
		adreno8_gmu_post_mortem();
		return false;
	}
	if (!adreno8_hfi_pump(0, &ack, &notices)) {
		adreno8_hfi_why("poll_pump", adreno8_step, ack, notices, adreno8_hfi_seq);
		adreno8_hfi_failed();
		adreno8_gmu_post_mortem();
		return false;
	}
	return true;
}

bool
adreno8_hfi_send(uint32_t id, const uint32_t *payload, uint32_t count, const char *what)
{
	uint32_t msg[ADRENO8_HFI_MAX_DWORDS];
	uint64_t start, elapsed = 0;
	unsigned notices = 0;

	if (adreno8_direct_ring && adreno8_ordinary_attempted && !adreno8_ordinary_started) {
		adreno8_hfi_why_send("ordinary", id, what, adreno8_hfi_seq, 0);
		return adreno8_hfi_failed();
	}
	if (id > 0xff || count >= ADRENO8_HFI_MAX_DWORDS || (count != 0 && payload == NULL)) {
		adreno8_hfi_why_send("arg", id, what, count, 0);
		return adreno8_hfi_failed();
	}
	if ((adreno8_direct_ring || adreno8_gpu8_secure_mode == SECURE_MODE_TRANSLATION_B) && adreno8_gpu_faulted()) {
		adreno8_hfi_why_send("faulted", id, what, adreno8_memory_fault_bits(), adreno8_step);
		return adreno8_hfi_failed();
	}
	adreno8_hfi_seq = (adreno8_hfi_seq + 1) & 0xfff;
	msg[0] = (adreno8_hfi_seq << 20) | ((count + 1) << 8) | id;
	for (uint32_t i = 0; i < count; i++) msg[i + 1] = payload[i];
	{
		static uint32_t tx_logs;
		if (adreno8_hfi_trace && (id == 3 || id == 10 || id == 11 || id == 14 ||
		    id == 15) && tx_logs++ < 28)
			annibale_gpu_diag21("hfi_tx id=%u what=%s seq=%u n=%u p0=%#x p1=%#x",
			    id, what, msg[0] >> 20, count + 1, count > 0 ? msg[1] : 0,
			    count > 1 ? msg[2] : 0);
	}
	if (!adreno8_queue_write(msg, count + 1)) {
		adreno8_hfi_why_send("qwrite", id, what, msg[0] >> 20,
		    (adreno8_rd(adreno8_queue_header(0) + 40) & 0xffffu) |
		    (adreno8_rd(adreno8_queue_header(0) + 44) << 16));
		printf("adreno8: %u: could not queue HFI %u (%s)\n", adreno8_step, id, what);
		return adreno8_hfi_failed();
	}
	/* Start the ACK budget after queue publication and its optional diagnostic pauses. */
	start = mach_absolute_time();
	for (;;) {
		bool ack = false;
		absolutetime_to_nanoseconds(mach_absolute_time() - start, &elapsed);
		/* START includes synchronous memory mapping work; its total budget is five seconds. */
		if (elapsed >= (id == 10 ? 5000000000ULL : 1000000000ULL)) {
			adreno8_hfi_why_send("timeout", id, what, msg[0] >> 20, (uint32_t)elapsed);
			printf("adreno8: %u: HFI %u (%s) sequence %u timed out\n", adreno8_step, id, what, msg[0] >> 20);
			break;
		}
		if (!adreno8_hfi_pump(msg[0], &ack, &notices)) {
			adreno8_hfi_why_send("pumpfail", id, what, msg[0] >> 20, ack);
			break;
		}
		if (ack) return true;
		adreno8_sleep_us(100);
	}
	adreno8_hfi_why_send("fail", id, what, msg[0] >> 20, (uint32_t)elapsed);
	adreno8_hfi_failed();
	adreno8_gmu_post_mortem();
	return false;
}

/* ---- step 12: the queues ----------------------------------------------------------------------------------- */

bool
adreno8_step_queues(void)
{
	adreno8_hfi_tables_sent = false;
	if (!adreno8_cx_ready()) {
		return false;
	}
	if (!adreno8_gmu_runs) {
		printf("adreno8: %u: no firmware running to talk to: step 11\n", adreno8_step);
		return false;
	}
	adreno8_announce("initialize the gen8 HFI queues and poll status for 500 ms");
	if (adreno8_hfi_view_table == 0 || adreno8_hfi_view_cmd == 0 ||
	    adreno8_hfi_view_resp == 0 || adreno8_hfi_view_debug == 0) {
		printf("adreno8: %u: HFI queue mappings are incomplete\n", adreno8_step);
		return false;
	}
	printf("adreno8: %u: what the queues' table says now, read without cache: version %#x; command queue status %u index %u/%u, response queue status %u index %u/%u\n",
	    adreno8_step, adreno8_rd(adreno8_hfi_view_table), adreno8_rd(adreno8_hfi_view_table + ADRENO8_HFI_HEADER(0) * 4), adreno8_rd(adreno8_hfi_view_table + (ADRENO8_HFI_HEADER(0) + 10) * 4),
	    adreno8_rd(adreno8_hfi_view_table + (ADRENO8_HFI_HEADER(0) + 11) * 4), adreno8_rd(adreno8_hfi_view_table + ADRENO8_HFI_HEADER(1) * 4), adreno8_rd(adreno8_hfi_view_table + (ADRENO8_HFI_HEADER(1) + 10) * 4),
	    adreno8_rd(adreno8_hfi_view_table + (ADRENO8_HFI_HEADER(1) + 11) * 4));
	adreno8_put(&adreno8_gmu, "gmu2host clr", GMU_GMU2HOST_CLR, ~0u);
	adreno8_put(&adreno8_gmu, "gmu2host mask: poll messages and faults", GMU_GMU2HOST_MASK, ~0u);
	adreno8_put(&adreno8_gmu, "hfi ctrl init", GMU_HFI_CTRL_INIT, 1);
	if (!adreno8_wait_for(&adreno8_gmu, GMU_HFI_CTRL_STATUS, 1, 1, 500)) {
		printf("adreno8: %u: half a second and the queues' status word is still %#x\n", adreno8_step,
		    adreno8_rd(adreno8_gmu.base + GMU_HFI_CTRL_STATUS));
		adreno8_gmu_post_mortem();
		return false;
	}
	{
		uint32_t version = adreno8_get(&adreno8_gmu, "DTCM HFI version", GMU_DTCM_VERSIONS + 16);

		/* Gen8 switched the performance table to message 15 in HFI 2.6.1. */
		if ((version >> 28) != 2 || version < 0x20060001) {
			printf("adreno8: %u: unsupported HFI version %#x; requires v2.6.1 or later v2\n", adreno8_step, version);
			return false;
		}
	}
	adreno8_gmu_talks = true;
	printf("adreno8: %u: THE GMU'S MESSAGE QUEUES ARE UP\n", adreno8_step);
	return true;
}

/* ---- step 13: the speed and bandwidth tables ---------------------------------------------------------------- */

/*
 * What the messages carry (Linux: a6xx_gmu_rpmh_votes_init and a6xx_hfi_start's first two
 * messages). Every supply vote comes out of the RPMh static layout read in step 1; the bandwidth
 * rows are made the way a6xx_gmu_rpmh_bw_votes_init makes them, from the same layout, for the
 * static list of bandwidths. The table message is the a8xx one: the flat v1 message is what the
 * older chips get.
 */

static uint32_t adreno8_bw_votes[BW_COUNT][BCM_COUNT];

static bool
adreno8_fill_votes(void)
{
	for (unsigned i = 0; i < adreno8_gx_count; i++) {
		if (!adreno8_arc_vote("gfx.lvl", "gmxc.lvl", adreno8_gx_level[i], &adreno8_gx_votes[i]) ||
		    !adreno8_dep_vote(adreno8_gx_level[i], &adreno8_gx_dep_votes[i])) {
			return false;
		}
	}
	for (unsigned i = 0; i < 3; i++) {
		if (!adreno8_arc_vote("cx.lvl", "mx.lvl", adreno8_gmu_level[i], &adreno8_cx_votes[i])) {
			return false;
		}
	}
	printf("adreno8: %u: %u 3D-core speeds: %llu Hz votes %#x (depends %#x) ... %llu Hz votes %#x (depends %#x)\n", adreno8_step,
	    adreno8_gx_count, (uint64_t)adreno8_gx_hz[1], adreno8_gx_votes[1], adreno8_gx_dep_votes[1], (uint64_t)adreno8_gx_hz[adreno8_gx_count - 1], adreno8_gx_votes[adreno8_gx_count - 1],
	    adreno8_gx_dep_votes[adreno8_gx_count - 1]);
	printf("adreno8: %u: the GMU's own three speeds vote %#x %#x %#x\n", adreno8_step, adreno8_cx_votes[0], adreno8_cx_votes[1], adreno8_cx_votes[2]);
	return true;
}

/* Bandwidth votes follow gen8 build_bw_table and adreno_rpmh.c tcs_cmd_data. */

static bool
adreno8_fill_bw_votes(void)
{
	const struct adreno8_bcm_db *aux[BCM_COUNT];
	unsigned length[BCM_COUNT], bcm_count = 0;

	for (unsigned i = 0; i < BCM_COUNT; i++) {
		const uint8_t *data = NULL;

		if (adreno8_rpmh_lookup(adreno8_bcms[i].name, NULL, NULL, &data, &length[i]) == 0 || length[i] < sizeof(struct adreno8_bcm_db)) {
			printf("adreno8: %u: no RPMh description for \"%s\": no bandwidth table\n", adreno8_step, adreno8_bcms[i].name);
			return false;
		}
		aux[i] = (const struct adreno8_bcm_db *)data;   /* little endian both sides */
		if (!adreno8_bcms[i].fixed && (aux[i]->unit == 0 || aux[i]->width == 0 || adreno8_bcms[i].buswidth == 0)) {
			printf("adreno8: %u: invalid BCM unit or bus width for %s\n", adreno8_step, adreno8_bcms[i].name);
			return false;
		}
		bcm_count++;
	}
	for (unsigned bw_index = 0; bw_index < BW_COUNT; bw_index++) {
		uint32_t bw = adreno8_bw_kb[bw_index];

		for (unsigned i = 0; i < bcm_count; i++) {
			bool commit = i == bcm_count - 1 ||
			    (aux[i + 1] != NULL && aux[i]->vcd != aux[i + 1]->vcd);
			uint64_t peak;
			uint32_t vote;

			if (bw == 0) {
				adreno8_bw_votes[bw_index][i] = BCM_TCS_CMD(commit, false, 0, 0);
				continue;
			}
			if (adreno8_bcms[i].fixed) {
				vote = bw >= adreno8_bcms[i].perfmode_bw ? adreno8_bcms[i].perfmode : 0;
				adreno8_bw_votes[bw_index][i] = BCM_TCS_CMD(commit, true, 0, vote);
				continue;
			}
			peak = (uint64_t)bw * aux[i]->width / adreno8_bcms[i].buswidth;
			peak *= 1000;
			peak /= aux[i]->unit;
			vote = peak < 1 ? 1 : peak > 0x3fff ? 0x3fff : (uint32_t)peak;
			/* AB stays zero until GMU_AB_VOTE support is queried and the table is rebuilt. */
			adreno8_bw_votes[bw_index][i] = BCM_TCS_CMD(commit, true, 0, vote);
		}
	}
	printf("adreno8: %u: %u bandwidth rows for %u monitors: %u KB/s votes %#x %#x %#x ... %u KB/s votes %#x %#x %#x\n",
	    adreno8_step, BW_COUNT, bcm_count, adreno8_bw_kb[0], adreno8_bw_votes[0][0], adreno8_bw_votes[0][1], adreno8_bw_votes[0][2], adreno8_bw_kb[BW_COUNT - 1],
	    adreno8_bw_votes[BW_COUNT - 1][0], adreno8_bw_votes[BW_COUNT - 1][1], adreno8_bw_votes[BW_COUNT - 1][2]);
	return true;
}

bool
adreno8_step_tables(void)
{
	uint32_t tbl[128], bw[159], at, n;
	uint32_t ddr_addr[BCM_COUNT];

	adreno8_hfi_tables_sent = false;
	if (!adreno8_cx_ready()) {
		return false;
	}
	if (!adreno8_gmu_talks) {
		printf("adreno8: %u: nobody answers on the queues yet: step 12\n", adreno8_step);
		return false;
	}
	adreno8_announce("work out every supply vote from the RPMh layout of step 1, and hand the firmware the table of them (Linux: a8xx_hfi_send_perf_table: three words per 3D-core speed, two per GMU speed)");
	if (adreno8_gx_count < 2 || adreno8_gx_count > 17 || BW_COUNT > 16 || BCM_COUNT > 8) {
		printf("adreno8: %u: invalid HFI power table dimensions\n", adreno8_step);
		return false;
	}
	if (!adreno8_fill_votes()) {
		return false;
	}
	at = 0;
	tbl[at++] = 0;                        /* the table's version: v0, the only one */
	tbl[at++] = 1;                        /* HFI_TABLE_GPU_PERF */
	tbl[at++] = adreno8_gx_count;                 /* the 3D core's speeds */
	tbl[at++] = 3;                        /* words per one: the vote, the dependency, the kHz */
	for (unsigned i = 0; i < adreno8_gx_count; i++) {
		tbl[at++] = adreno8_gx_votes[i];
		tbl[at++] = adreno8_gx_dep_votes[i];
		tbl[at++] = adreno8_gx_hz[i] / 1000;
	}
	tbl[at++] = 3;                        /* the GMU's own speeds */
	tbl[at++] = 2;
	for (unsigned i = 0; i < 3; i++) {
		tbl[at++] = adreno8_cx_votes[i];
		tbl[at++] = adreno8_gmu_hz[i] / 1000;
	}
	n = at;
	if (!adreno8_hfi_send(15, tbl, n, "here is how to vote for power at every speed")) {
		return false;
	}
	printf("adreno8: %u: the speed table is in (%u words)\n", adreno8_step, n);

	adreno8_announce("and the bandwidth table: %u rows of the three memory monitors' RPMh words, the CN0 gate on and off, and the wait bits (Linux: a6xx_generate_bw_table, verbatim in shape)", BW_COUNT);
	if (!adreno8_fill_bw_votes()) {
		return false;
	}
	for (unsigned i = 0; i < BCM_COUNT; i++) {
		ddr_addr[i] = adreno8_rpmh_lookup(adreno8_bcms[i].name, NULL, NULL, NULL, NULL);
		if (ddr_addr[i] == 0) {
			printf("adreno8: %u: RPMh has no address for \"%s\"\n", adreno8_step, adreno8_bcms[i].name);
			return false;
		}
	}
	{
		uint32_t cn0 = adreno8_rpmh_lookup("CN0", NULL, NULL, NULL, NULL);

		if (cn0 == 0) {
			printf("adreno8: %u: RPMh has no \"CN0\": the firmware's memory gate is unknown\n", adreno8_step);
			return false;
		}
		memset(bw, 0, sizeof(bw));
		bw[0] = BW_COUNT;               /* bandwidth levels */
		bw[1] = 1;                      /* one CX monitor: CN0 */
		bw[2] = BCM_COUNT;              /* the three DDR-side ones */
		bw[3] = 1;                      /* wait for CN0's commit: row 0 has it */
		bw[4] = 0;
		for (unsigned j = 0; j < BCM_COUNT; j++) {
			if (adreno8_bw_votes[0][j] & (1u << 30)) {
				bw[4] |= 1u << j;   /* the commit bits of the first row, per Linux */
			}
		}
		bw[5] = cn0;                    /* CN0's address */
		bw[11] = BCM_TCS_CMD(true, false, 0, 0);      /* its off word */
		bw[17] = BCM_TCS_CMD(true, true, 0, 1u << 0); /* and its on word */
		for (unsigned j = 0; j < BCM_COUNT; j++) {
			bw[23 + j] = ddr_addr[j];
		}
		for (unsigned b = 0; b < BW_COUNT; b++) {
			for (unsigned j = 0; j < BCM_COUNT; j++) {
				bw[31 + b * 8 + j] = adreno8_bw_votes[b][j];
			}
		}
		if (!adreno8_hfi_send(3, bw, 159, "here is how to vote for bandwidth")) {
			return false;
		}
		printf("adreno8: %u: the bandwidth table is in\n", adreno8_step);
	}
	printf("adreno8: %u: THE FIRMWARE HAS ITS ORDERS: %u speeds, %u bandwidth levels\n", adreno8_step, adreno8_gx_count, BW_COUNT);
	adreno8_hfi_tables_sent = true;
	return true;
}

/* ---- step 15: minimum DCVS request --------------------------------------------------------------- */

/* Minimum votes follow START and precede OOB_GPU.
 * The probe votes the slowest speed of the bin's own table: index 1 of the firmware's speed
 * table, with the DDR bus index that table gives that speed. K90's shared table maps 160 MHz to
 * DDR index 2; onyx's bin 0xf2 table starts at 264 MHz with DDR index 1. This probe does not
 * access GX registers. */
bool
adreno8_step_gx_power(void)
{
	uint32_t msg[3];
	uint32_t power, floor_hz, floor_bus;

	if (!adreno8_cx_ready() || !adreno8_gmu_talks ||
	    !(adreno8_direct_ring ? adreno8_ordinary_ready() : adreno8_hwsched_ready())) {
		return false;
	}
	/* The bin's table must be in gx_hz/gx_level with speeds[0] as entry 1 (the slowest). */
	if (!adreno8_gpu8_keep || adreno8_gpu8_return || adreno8_gx_count < 2 ||
	    adreno8_speed_asked >= adreno8_gx_count ||
	    adreno8_gx_hz[1] != adreno8_speeds[0].hz || adreno8_gx_level[1] != adreno8_speeds[0].level) {
		printf("adreno8: %u: DCVS probe requires keep=1, return=0 and the bin's speed table; finish with host cold reset\n", adreno8_step);
		return false;
	}
	floor_hz = adreno8_gx_hz[1];
	floor_bus = adreno8_speeds[0].bus;
	msg[0] = 1;                                     /* DCVS_ACK_BLOCK; adreno8_speed_tick() raises the vote later. */
	msg[1] = 1;                                     /* firmware table index 1: the slowest speed */
	msg[2] = floor_bus;                             /* its DDR bus index, AB=0 */
	adreno8_announce("request the lowest speed of the bin's table and its bandwidth index; retain resources until host cold reset");
	/* A missing ACK cannot prove that the firmware left its power votes unchanged. */
	adreno8_reset_required = true;
	if (!adreno8_hfi_send(30, msg, 3, "minimum DCVS vote")) {
		return false;
	}
	power = adreno8_get(&adreno8_gmu, "power clock status after DCVS", GMU_PWR_CLK_STATUS);
	adreno8_get(&adreno8_gmu, "RPMh power state after DCVS", GMU_RPMH_POWER_STATE);
	printf("adreno8: %u: minimum DCVS vote (%u MHz, DDR index %u) acknowledged; GX status %#x (%s); GPU execution remains pending\n",
	    adreno8_step, floor_hz / 1000000, floor_bus, power, GMU_PWR_GX_UP(power) ? "power and clock on" : "power or clock off");
	return true;
}

/*
 * adreno8_speed=N above 1: the GPU's speed follows its load between the floor and speed N of
 * adreno8_boot_speeds (1 the slowest). Called with each submission under AnnibaleGPU's lock and
 * acting at most every 100 ms, on the GPU time of the submissions retired since (TS_RETIRE):
 *  - up to the lowest speed from speed 3 up to N that keeps the load under 35% of that speed when
 *    that time, scaled to speed 1, is 20% of the interval or more, or up to N within adreno8_touch_ms
 *    (default 300) of a touch (annibale_cpufreq.c's boost), waking from speed 1 immediately on touch;
 *  - back to the floor, adreno8_floor (default 1, 160 MHz), once it would have stayed below 10% at
 *    speed 1 for 500 ms, or down to speed 3 after 500 ms when a higher speed is no longer needed;
 *  - a thermal limit moved a step at a time, as annibale_cpufreq.c does for the processors: one
 *    speed down each tick that a GPU sensor reads 90 C or more, one up every 2 ticks while all read
 *    under 85 C; at 95 C, or without a reading, speed 1 at once. Battery >= 42 C caps at step_floor
 *    (release < 40 C) and >= 45 C caps at speed 1 (release < 43 C). The limit goes under the floor.
 * A vote the GMU does not acknowledge ends the changes for the run.
 */
#define SPEED_TICK_NS           100000000ull
#define SPEED_UP_PERMILLE       200
#define SPEED_TARGET_PERMILLE   350
#define SPEED_DOWN_PERMILLE     100
#define SPEED_DOWN_NS           500000000ull
#define SPEED_HOT_TENTHS        900
#define SPEED_COOL_TENTHS       850
#define SPEED_CUT_TENTHS        950
#define SPEED_BATT_WARM_C       42
#define SPEED_BATT_WARM_REL_C   40
#define SPEED_BATT_HOT_C        45
#define SPEED_BATT_HOT_REL_C    43
#define SPEED_RISE_TICKS        2
#define SPEED_DRAIN_US          20000
/*
 * The floor a lit panel is entitled to, and the floor a touch lifts the GPU to. Linux
 * (a6xx_gpu.c) never leaves the 3D core at its slowest speed while the display is on;
 * pkr110's adreno8_speed_tick() (Adreno 830) reached the same conclusion the hard way:
 * with the floor left at speed 1 the panel comes up at 264 MHz, the submissions that
 * would raise the vote are the ones the slow GPU cannot finish, and the clock never
 * climbs again (onyx run120: "minimum DCVS vote (264 MHz)", 0 speed changes).
 * Both are boot-args here: adreno8_floor=N (default 4) and adreno8_touch_ms=N.
 */
#define SPEED_ACTIVE_FLOOR      4u
#define SPEED_TOUCH_FLOOR       11u

uint32_t adreno8_speed_floor = 1, adreno8_touch_ms = 2500;
static uint32_t adreno8_speed_now = 1, adreno8_speed_changes, adreno8_speed_limit, adreno8_speed_cool_ticks;
static uint8_t adreno8_speed_batt_state;
static uint64_t adreno8_speed_ticked, adreno8_speed_busy_seen, adreno8_speed_light_since;
static uint64_t adreno8_boot_at;                /* first tick: the start of the boot grace */
static uint32_t adreno8_boot_ms = 45000;        /* boot-arg adreno8_boot_ms, 0: no grace */

/* For AnnibaleGPU's statistics: the speed voted last (the step 15 vote until a change) and the changes since. */
void
adreno8_speed_state(uint32_t *mhz, uint32_t *changes)
{
	*mhz = adreno8_gx_count > 1 ? adreno8_gx_hz[adreno8_speed_now] / 1000000 : 0;
	*changes = adreno8_speed_changes;
}

void
adreno8_speed_tick(void)
{
	extern bool annibale_perfctl_gpu_interactive_active(uint64_t now);
	extern bool annibale_gpu_focal_active(uint64_t now);
	uint64_t now = mach_absolute_time(), since, light, touched, touch_age, permille, busy_ns;
	uint32_t want = adreno8_speed_now, msg[3], floor, step_floor, touch_floor, load_want;
	int32_t tenths = 0;
	bool touch_boost, interactive_boost, boot_grace;

	if (adreno8_speed_asked <= 1 || adreno8_speed_asked >= adreno8_gx_count || !adreno8_hfi_tables_sent) {
		return;
	}
	if (adreno8_boot_at == 0) {
		/* Once per run, on the first submission after the tables are up. */
		uint32_t floor_arg = 0, touch_arg = 0;

		adreno8_boot_at = now;
		PE_parse_boot_argn("adreno8_boot_ms", &adreno8_boot_ms, sizeof(adreno8_boot_ms));
		if (PE_parse_boot_argn("adreno8_floor", &floor_arg, sizeof(floor_arg)) && floor_arg > 0) {
			adreno8_speed_floor = floor_arg;
		}
		if (PE_parse_boot_argn("adreno8_touch_ms", &touch_arg, sizeof(touch_arg)) && touch_arg > 0) {
			adreno8_touch_ms = touch_arg;
		}
		printf("adreno8: speed policy: floor %u (boot arg %u), touch floor %u for %u ms, boot grace %u ms\n",
		    adreno8_speed_floor, floor_arg, SPEED_TOUCH_FLOOR, adreno8_touch_ms, adreno8_boot_ms);
	}
	boot_grace = adreno8_boot_ms != 0 && now >= adreno8_boot_at &&
	    now - adreno8_boot_at < (uint64_t)adreno8_boot_ms * 1000000ULL;
	touched = annibale_cpufreq_touched();
	absolutetime_to_nanoseconds(now - touched, &touch_age);
	touch_boost = touched != 0 && touched <= now && touch_age < (uint64_t)adreno8_touch_ms * 1000000;
	interactive_boost = touch_boost || annibale_perfctl_gpu_interactive_active(now) || annibale_gpu_focal_active(now);
	absolutetime_to_nanoseconds(now - adreno8_speed_ticked, &since);
	if (adreno8_speed_ticked != 0 && since < SPEED_TICK_NS) {
		if (!interactive_boost || adreno8_speed_now > 1 || adreno8_speed_limit == 1) {
			return;
		}
		permille = 0;
	} else {
		busy_ns = (adreno8_retired_total - adreno8_speed_busy_seen) * 10000 / 192;
		permille = adreno8_speed_ticked != 0 && since != 0 ?
		    busy_ns * 1000 / since * adreno8_gx_hz[adreno8_speed_now] / adreno8_gx_hz[1] : 0;
		adreno8_speed_ticked = now;
		adreno8_speed_busy_seen = adreno8_retired_total;
	}
	if (adreno8_speed_limit == 0) {
		adreno8_speed_limit = adreno8_speed_asked;
	}
	if (!annibale_gpu_temperature(&tenths)) {
		/* No sensor on this port: with one the answer stops the speed, but here a
		 * missing reading must not read as "too hot" and drop the GPU to the floor
		 * forever (adreno8_no_thermal=1 says so). Without the flag the old drop stays. */
		if (adreno8_no_thermal) {
			tenths = SPEED_COOL_TENTHS;
		} else {
			adreno8_speed_limit = 1;
			adreno8_speed_cool_ticks = 0;
		}
	}
	if (tenths >= SPEED_CUT_TENTHS) {
		adreno8_speed_limit = 1;
		adreno8_speed_cool_ticks = 0;
	} else if (tenths >= SPEED_HOT_TENTHS) {
		adreno8_speed_limit -= adreno8_speed_limit > 1;
		adreno8_speed_cool_ticks = 0;
	} else if (tenths < SPEED_COOL_TENTHS && adreno8_speed_limit < adreno8_speed_asked &&
	    ++adreno8_speed_cool_ticks >= SPEED_RISE_TICKS) {
		adreno8_speed_limit++;
		adreno8_speed_cool_ticks = 0;
	}
	floor = adreno8_speed_floor < 1 ? 1 : adreno8_speed_floor > adreno8_speed_asked ? adreno8_speed_asked : adreno8_speed_floor;
	/* The panel is lit for all of this port's life: the core keeps at least the active floor,
	 * and a touch lifts it to the touch floor for adreno8_touch_ms. */
	floor = MIN(MAX(floor, SPEED_ACTIVE_FLOOR), adreno8_speed_asked);
	step_floor = MIN(MAX(floor, SPEED_ACTIVE_FLOOR), adreno8_speed_asked);
	touch_floor = MIN(MAX(step_floor, SPEED_TOUCH_FLOOR), adreno8_speed_asked);
	if (boot_grace) {
		floor = step_floor;
	}
	{
		int batt_c = annibale_battery_temperature();
		uint8_t next = adreno8_speed_batt_state;
		if (batt_c > -100) {
			if (batt_c >= SPEED_BATT_HOT_C) {
				next = 2;
			} else if (batt_c >= SPEED_BATT_WARM_C) {
				next = next == 2 && batt_c >= SPEED_BATT_HOT_REL_C ? 2 : 1;
			} else if (batt_c < SPEED_BATT_WARM_REL_C) {
				next = 0;
			} else if (next == 2 && batt_c < SPEED_BATT_HOT_REL_C) {
				next = 1;
			}
			adreno8_speed_batt_state = next;
		}
	}
	if (boot_grace && permille >= 150) {
		/* Boot: anything at all on screen is enough to ask for the step floor at once. */
		interactive_boost = true;
	}
	if (permille >= SPEED_UP_PERMILLE || interactive_boost) {
		load_want = (touch_boost || permille >= 700) ? touch_floor : step_floor;
		while (load_want < adreno8_speed_asked &&
		    (uint64_t)adreno8_gx_hz[load_want] * SPEED_TARGET_PERMILLE < permille * adreno8_gx_hz[1]) {
			load_want++;
		}
	} else if (permille < SPEED_DOWN_PERMILLE) {
		load_want = floor;
	} else {
		/* Deadband: hold the current speed rather than drop to step_floor under medium load. */
		load_want = adreno8_speed_now;
	}
	if (load_want > adreno8_speed_now) {
		want = load_want;
		adreno8_speed_light_since = 0;
	} else if (load_want < adreno8_speed_now) {
		if (adreno8_speed_light_since == 0) {
			adreno8_speed_light_since = now;
		}
		absolutetime_to_nanoseconds(now - adreno8_speed_light_since, &light);
		if (light >= SPEED_DOWN_NS) {
			want = load_want;
			adreno8_speed_light_since = 0;
		}
	} else {
		adreno8_speed_light_since = 0;
	}
	uint32_t batt_limit = adreno8_speed_batt_state == 2 ? 1u :
	    adreno8_speed_batt_state == 1 ? step_floor : adreno8_speed_asked;
	want = MIN(MAX(want, floor), MIN(adreno8_speed_limit, batt_limit));
	if (want == adreno8_speed_now) {
		return;
	}
	/* HFI changes the GX clock, voltage and DDR bandwidth with no batch in flight. A batch that
	 * runs longer than the limit keeps the speed as it is; the next tick asks again. */
	if (!adreno8_context_drained("GPU speed", SPEED_DRAIN_US)) {
		return;
	}
	msg[0] = 1;
	msg[1] = want;
	msg[2] = adreno8_speeds[want - 1].bus;
	if (!adreno8_hfi_send(30, msg, 3, "GPU speed")) {
		printf("adreno8: the GPU speed vote for %u MHz was not acknowledged; staying at %u MHz\n",
		    adreno8_gx_hz[want] / 1000000, adreno8_gx_hz[adreno8_speed_now] / 1000000);
		adreno8_speed_asked = 1;
		return;
	}
	adreno8_speed_now = want;
	adreno8_speed_changes++;
}

/* Only submissions call adreno8_speed_tick(); the processor governor's tick lowers an idle GPU's vote. */
void
adreno8_speed_idle_tick(void)
{
	uint64_t now = mach_absolute_time(), touched = annibale_cpufreq_touched(), idle, touch_age;

	if (adreno8_speed_now <= 1 || adreno8_speed_ticked == 0 || adreno8_speed_ticked > now) {
		return;
	}
	absolutetime_to_nanoseconds(now - adreno8_speed_ticked, &idle);
	absolutetime_to_nanoseconds(touched != 0 && touched <= now ? now - touched : now, &touch_age);
	if (idle >= SPEED_DOWN_NS && touch_age >= (uint64_t)adreno8_touch_ms * 1000000) {
		uint32_t before = adreno8_speed_now;

		adreno8_speed_tick();
		if (adreno8_speed_now < before) {
			printf("adreno8: idle GPU speed %u -> %u MHz\n", adreno8_gx_hz[before] / 1000000,
			    adreno8_gx_hz[adreno8_speed_now] / 1000000);
		}
	}
}

/* ---- step 16: the last look ------------------------------------------------------------------------------------ */

void
adreno8_hfi_dump_queues(const char *prefix)
{
	if (adreno8_hfi_view_table == 0) {
		return;
	}
	printf("%s: command %u/%u, response %u/%u, debug %u/%u\n", prefix,
	    adreno8_rd(adreno8_hfi_view_table + (ADRENO8_HFI_HEADER(0) + 10) * 4),
	    adreno8_rd(adreno8_hfi_view_table + (ADRENO8_HFI_HEADER(0) + 11) * 4),
	    adreno8_rd(adreno8_hfi_view_table + (ADRENO8_HFI_HEADER(1) + 10) * 4),
	    adreno8_rd(adreno8_hfi_view_table + (ADRENO8_HFI_HEADER(1) + 11) * 4),
	    adreno8_rd(adreno8_hfi_view_table + (ADRENO8_HFI_HEADER(2) + 10) * 4),
	    adreno8_rd(adreno8_hfi_view_table + (ADRENO8_HFI_HEADER(2) + 11) * 4));
}

void
adreno8_hfi_hang_dump(void)
{
	static const struct { const char *name; uint32_t off; } gmu_regs[] = {
		{ "GMU_PWR_CLK_STATUS", GMU_PWR_CLK_STATUS },
		{ "GMU_RPMH_POWER_STATE", GMU_RPMH_POWER_STATE },
		{ "GMU_FW_INIT_RESULT", GMU_FW_INIT_RESULT },
		{ "GMU_GMU2HOST_INFO", GMU_GMU2HOST_INFO },
		{ "GMU_GMU2HOST_MASK", GMU_GMU2HOST_MASK },
		{ "GMU_CX_BUSY_STATUS", GMU_CX_BUSY_STATUS },
		{ "GMU_AO_INTERRUPT_STATUS", GMU_AO_INTERRUPT_STATUS },
		{ "GMU_AHB_FENCE_STATUS", GMU_AHB_FENCE_STATUS },
		{ "GMU_HFI_CTRL_STATUS", GMU_HFI_CTRL_STATUS },
	};

	if (adreno8_gmu.base != 0) {
		for (unsigned i = 0; i < sizeof(gmu_regs) / sizeof(gmu_regs[0]); i++) {
			printf("adreno8: hang GMU %s = %#x\n",
			    gmu_regs[i].name, adreno8_rd(adreno8_gmu.base + gmu_regs[i].off));
			adreno8_settle();
		}
	}
	if (adreno8_gmu_space.is_on) {
		(void)adreno8_space_faulted(&adreno8_gmu_space);
	}
	adreno8_hfi_dump_queues("adreno8: hang HFI queues");
}

bool
adreno8_step_last_look(void)
{
	uint32_t ao, fence, power;
	char prefix[48];

	adreno8_announce("read GMU fault, interrupt, power, counter and queue status");
	if (adreno8_space_faulted(&adreno8_gmu_space)) {
		printf("adreno8: %u: NOTE: something was refused translation since we turned it on; the steps above had their answers anyway\n", adreno8_step);
	}
	ao = adreno8_get(&adreno8_gmu, "ao interrupt status", GMU_AO_INTERRUPT_STATUS);
	if (ao != 0) {
		printf("adreno8: %u: the GMU's urgent conditions: %#x%s%s%s\n", adreno8_step, ao, ao & 1 ? " [watchdog bit]" : "",
		    ao & 1u << 3 ? " [fence error]" : "", ao & 1u << 5 ? " [bus error]" : "");
	}
	fence = adreno8_get(&adreno8_gmu, "ahb fence status", GMU_AHB_FENCE_STATUS);
	if (fence != 0) {
		printf("adreno8: %u: NOTE: the fence has someone caught: %#x\n", adreno8_step, fence);
	}
	power = adreno8_get(&adreno8_gmu, "power clock status", GMU_PWR_CLK_STATUS);
	adreno8_get(&adreno8_gmu, "always on counter, high", GMU_ALWAYS_ON_HI);
	adreno8_get(&adreno8_gmu, "always on counter, low", GMU_ALWAYS_ON_LO);
	snprintf(prefix, sizeof(prefix), "adreno8: %u: the queues at the end", adreno8_step);
	adreno8_hfi_dump_queues(prefix);
	printf("adreno8: %u: GMU diagnostics complete; log %#x, GX power/clock status %#x\n",
	    adreno8_step, adreno8_gmu_log.address, power);
	return true;
}

/* Ordinary HFI reaches START without HWSCHED features or host resource replies.
 * Firmware state and all mappings remain retained until cold reset after an attempt. */
bool
adreno8_ordinary_start(void)
{
	const uint32_t ifpc[] = {9, 0, 0}, handle = 0;

	if (!adreno8_direct_ring || adreno8_ordinary_attempted || adreno8_step != 14 ||
	    adreno8_newest_step != 17 || !adreno8_cx_ready() || !adreno8_gmu_talks ||
	    !adreno8_hfi_tables_sent || !adreno8_gpu8_keep || adreno8_gpu8_return) {
		return adreno8_hfi_failed();
	}
	/* The caller serializes startup; attempted closes reentry after success or failure. */
	adreno8_reset_required = true;
	if (!adreno8_hfi_send(11, ifpc, 3, "disable ordinary HFI IFPC") ||
	    !adreno8_hfi_send(14, &handle, 1, "ordinary core firmware") ||
	    !adreno8_hfi_send(10, NULL, 0, "ordinary START") ||
	    !adreno8_clock_started()) {
		return adreno8_hfi_failed();
	}
	adreno8_ordinary_attempted = true;
	adreno8_ordinary_started = true;
	printf("adreno8: ordinary HFI START acknowledged; direct ring initialization is pending\n");
	return true;
}

bool
adreno8_ordinary_ready(void)
{
	return adreno8_direct_ring && adreno8_ordinary_started;
}

void
adreno8_hfi_reset_for_recovery(void)
{
	adreno8_gmu_talks = false;
	adreno8_hfi_tables_sent = false;
	adreno8_hfi_seq = 0;
	adreno8_speed_now = 1;
	adreno8_speed_limit = 0;
	adreno8_speed_cool_ticks = 0;
	adreno8_speed_ticked = 0;
	adreno8_speed_busy_seen = adreno8_retired_total;
	adreno8_speed_light_since = 0;
}

void
adreno8_hfi_irq_resume(void)
{
	if (!hfi_irq_on || adreno8_gmu.base == 0) {
		return;
	}
	hfi_irq_in_window = 0;
	adreno8_wr(adreno8_gmu.base + GMU_GMU2HOST_MASK, ~1u);
}
