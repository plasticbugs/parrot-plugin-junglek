// test.c -- lib/z80's smoke test: hand-assembled code on two Z80s sharing
// the core, checked instruction by instruction (each one's address and the
// total cycles as it starts, as MAME's trace shows them) and by registers.
// It checks the board's connections too: a handler that takes cycles
// (z80_adjust_icount) and one that ends the timeslice (z80_abort), the
// interrupt acknowledge (Z80_IRQACK, then Z80_IRQ_VECTOR), NMI, M1 and
// memory wait states, Z80_OPCODE and Z80_WR_PAGED; a handler of one CPU
// resetting the other; and that a CPU run in slices of a few cycles,
// stopping inside instructions and swapped with the other, runs exactly as
// in one long slice.
//
// Built with -DZ80_TEST_REFRESH, it checks Z80_REFRESH too (MAME's
// refresh_cb): the address and cycle of each opcode fetch's refresh,
// through prefixes, LD I,A and LD R,A, R's bit 7, HALT and an interrupt.
//
//   cc -std=c11 -O1 -g -fsanitize=address,undefined -Wall -Wextra -Wno-missing-field-initializers lib/z80/test.c -o z80test && ./z80test
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "z80.h"

static uint8_t mem[2][0x10000];
static int fails;

#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

// ---- the board -----------------------------------------------------------------------------
typedef struct { uint16_t pc; uint64_t total; } step_t;
static step_t steps[2][256];
static int nsteps[2];
static int fetches[2];                  // opcode fetches (Z80_OPCODE)
static int abort_on_out;                // OUT (0x20) ends the timeslice
static int reset_on_out;                // OUT (0x20) resets CPU 1
static int done_at_out = -1;
static int irq_log[8], nirq_log;        // 1 IRQACK, 2 the vector
static int wr_hooked;                   // CPU 0's writes to 0x8000 (sent to the handler)

static void trace(int cpu) {
	z80_regs_t r;
	z80_regs(cpu, &r);
	if (nsteps[cpu] < 256) steps[cpu][nsteps[cpu]++] = (step_t){r.pc, z80_total(cpu)};
}
static uint8_t board_in(int cpu, uint16_t port) {
	if (cpu == 0 && (port & 0xff) == 0x10) {
		z80_adjust_icount(cpu, -5);     // a slow port: 5 more cycles
		return 0x5a;
	}
	return 0xff;
}
static void board_out(int cpu, uint16_t port, uint8_t d) {
	(void)d;
	if (cpu == 0 && (port & 0xff) == 0x20 && abort_on_out) {
		done_at_out = z80_done(cpu);
		z80_abort(cpu);
	}
	if (cpu == 0 && (port & 0xff) == 0x20 && reset_on_out) z80_reset(1);
}
static void board_wr(int cpu, uint16_t a, uint8_t d) {
	if (cpu == 0 && a == 0x8000) wr_hooked++;
	mem[cpu][a] = d;
}
static void irqack(int cpu) { (void)cpu; if (nirq_log < 8) irq_log[nirq_log++] = 1; }
static int irq_vector(int cpu) {
	if (nirq_log < 8) irq_log[nirq_log++] = 2;
	z80_set_irq(cpu, 0);                // as MAME's HOLD_LINE: let go at the acknowledge
	return 0xff;
}

#define Z80_CPUS 2
#define Z80_WR(cpu, a, d) board_wr(cpu, a, d)
#define Z80_IN(cpu, port) board_in(cpu, port)
#define Z80_OUT(cpu, port, d) board_out(cpu, port, d)
#define Z80_IRQACK(cpu) irqack(cpu)
#define Z80_IRQ_VECTOR(cpu) irq_vector(cpu)
#define Z80_TRACE(cpu) trace(cpu)
// CPU 1's bus: 1 wait in each M1, 2 in each access at 0x8000 and up
#define Z80_M1_WAIT(cpu, a) ((cpu) == 1)
#define Z80_RD_WAIT(cpu, a) ((cpu) == 1 && (a) >= 0x8000 ? 2 : 0)
#define Z80_WR_WAIT(cpu, a) ((cpu) == 1 && (a) >= 0x8000 ? 2 : 0)
#define Z80_OPCODE(cpu, a, op) (fetches[cpu]++)
#define Z80_WR_PAGED(cpu, a) ((cpu) != 0 || (a) != 0x8000)
#ifdef Z80_TEST_REFRESH
// each refresh: its address and the CPU's total cycles at it (synced)
typedef struct { uint16_t a; uint64_t at; } refresh_t;
static refresh_t refs[2][64];
static int nrefs[2];
static int abort_at_refresh = -1;       // this refresh address ends the timeslice
static void on_refresh(int cpu, uint16_t a) {
	if (nrefs[cpu] < 64) refs[cpu][nrefs[cpu]++] = (refresh_t){a, z80_total(cpu)};
	if (a == abort_at_refresh) z80_abort(cpu);
}
#define Z80_REFRESH(cpu, a) on_refresh(cpu, a)
static int refresh_only_i = -1;         // Z80_REFRESH_IF passes only this I
#define Z80_REFRESH_IF(cpu, a) (refresh_only_i < 0 || (a) >> 8 == refresh_only_i)
#endif
#include "z80.c"

// ---- the programs --------------------------------------------------------------------------
static const uint8_t prog0[] = {
	0x31, 0x00, 0xf0,       // 0000 LD SP,F000h     10
	0x3e, 0x12,             // 0003 LD A,12h         7
	0x06, 0x34,             // 0005 LD B,34h         7
	0x80,                   // 0007 ADD A,B          4
	0x21, 0x00, 0x80,       // 0008 LD HL,8000h     10
	0x77,                   // 000B LD (HL),A        7
	0xdb, 0x10,             // 000C IN A,(10h)      11, +5 by the port
	0xd3, 0x20,             // 000E OUT (20h),A     11
	0x0e, 0x03,             // 0010 LD C,3           7
	0x0d,                   // 0012 DEC C            4
	0x20, 0xfd,             // 0013 JR NZ,0012h     12 / 7
	0xed, 0x56,             // 0015 IM 1             8
	0xfb,                   // 0017 EI               4
	0x00,                   // 0018 NOP              4
	0x18, 0xfe,             // 0019 JR 0019h        12
};
static const uint8_t isr0[] = {0x3c, 0xed, 0x4d};      // 0038 INC A 4; RETI 14 (no EI: IFF1 stays 0)
static const uint8_t nmi0[] = {0xed, 0x45};            // 0066 RETN 14

static const uint8_t prog1[] = {
	0x21, 0x00, 0x80,       // 0000 LD HL,8000h     10 + 1
	0x7e,                   // 0003 LD A,(HL)        7 + 1 + 2
	0x3c,                   // 0004 INC A            4 + 1
	0x77,                   // 0005 LD (HL),A        7 + 1 + 2
	0xdd, 0x21, 0x34, 0x12, // 0006 LD IX,1234h     14 + 2
	0xcb, 0x27,             // 000A SLA A            8 + 2
	0x18, 0xfe,             // 000C JR 000Ch        12 + 1
};
static const step_t want1[] = {
	{0x0000, 0}, {0x0003, 11}, {0x0004, 21}, {0x0005, 26}, {0x0006, 36}, {0x000a, 52}, {0x000c, 62}, {0x000c, 75}, {0x000c, 88},
};

static void setup(void) {
	memset(mem, 0, sizeof mem);
	memcpy(mem[0], prog0, sizeof prog0);
	memcpy(mem[0] + 0x38, isr0, sizeof isr0);
	memcpy(mem[0] + 0x66, nmi0, sizeof nmi0);
	memcpy(mem[1], prog1, sizeof prog1);
	mem[1][0x8000] = 0x40;
	for (int c = 0; c < 2; c++) {
		for (int p = 0; p < 256; p++) {
			z80_rd_page[c][p] = mem[c] + (p << 8);
			z80_wr_page[c][p] = mem[c] + (p << 8);
		}
		z80_start(c);
		z80_reset(c);
	}
	memset(nsteps, 0, sizeof nsteps);
	memset(fetches, 0, sizeof fetches);
	nirq_log = 0;
	wr_hooked = 0;
	abort_on_out = 0;
	reset_on_out = 0;
	done_at_out = -1;
}

static void check_steps(int cpu, const step_t *want, int n, const char *what) {
	CHECK(nsteps[cpu] >= n, "%s: %d instructions traced, want %d", what, nsteps[cpu], n);
	for (int i = 0; i < n && i < nsteps[cpu]; i++)
		CHECK(steps[cpu][i].pc == want[i].pc && steps[cpu][i].total == want[i].total,
		      "%s: instruction %d at %04X, %llu cycles; want %04X, %llu", what, i, steps[cpu][i].pc,
		      (unsigned long long)steps[cpu][i].total, want[i].pc, (unsigned long long)want[i].total);
}

#ifdef Z80_TEST_REFRESH
// MAME's refresh_cb (z80.lst's rop): in each opcode fetch, M1 - 2 cycles
// in (after the M1's wait), the address (I << 8) | (R2 & 0x80) | (R & 0x7f)
// with R not yet counted for this fetch. Prefixes are fetches; DD CB's
// offset and operation bytes aren't. HALT fetches again every 4 cycles.
// The interrupt acknowledge counts R but calls nothing.
static const uint8_t prog_r[] = {
	0x31, 0x00, 0xf0,       // 0000 LD SP,F000h     10
	0x3e, 0x81,             // 0003 LD A,81h         7
	0xed, 0x47,             // 0005 LD I,A           9
	0x3e, 0xfe,             // 0007 LD A,FEh         7
	0xed, 0x4f,             // 0009 LD R,A           9   R = FE, its bit 7 kept apart
	0x00,                   // 000B NOP              4
	0x00,                   // 000C NOP              4   R counts past 7F: bit 7 stays 1
	0xdd, 0x21, 0x34, 0x12, // 000D LD IX,1234h     14
	0xdd, 0xcb, 0x05, 0x06, // 0011 RLC (IX+5)      23
	0xcb, 0x00,             // 0015 RLC B            8
	0xed, 0x56,             // 0017 IM 1             8
	0xfb,                   // 0019 EI               4
	0x76,                   // 001A HALT             4, then a fetch every 4
};
static const refresh_t want_r[] = {
	{0x0000, 2}, {0x0001, 12}, {0x0002, 19}, {0x0003, 23},  // LD SP; LD A; LD I,A's ED and 47 (I still 00)
	{0x8104, 28}, {0x8105, 35}, {0x8106, 39},                // LD A; LD R,A's ED and 47
	{0x81fe, 44}, {0x81ff, 48},                               // the NOPs: R = FE, FF
	{0x8180, 52}, {0x8181, 56},                               // DD 21: R's count is 00, its bit 7 still 1
	{0x8182, 66}, {0x8183, 70},                               // DD CB: two fetches, the d and op bytes none
	{0x8184, 89}, {0x8185, 93},                               // CB 00
	{0x8186, 97}, {0x8187, 101},                              // ED 56
	{0x8188, 105}, {0x8189, 109},                             // EI; HALT
	{0x818a, 113}, {0x818b, 117},                             // halted: a fetch every 4 cycles
	{0x818d, 134},                                            // the interrupt at 119 counts R (0C) with no
	                                                          // refresh; IM 1's 13 cycles; INC A at 0038
};
#define WANT_R ((int)(sizeof want_r / sizeof want_r[0]))

static void setup_refresh(void) {
	setup();
	memset(mem[0], 0, 0x100);
	memcpy(mem[0], prog_r, sizeof prog_r);
	memcpy(mem[0] + 0x38, isr0, sizeof isr0);
	memset(nrefs, 0, sizeof nrefs);
}

// from want_r[from]
static void check_refresh_from(const char *what, int from) {
	const int n = WANT_R - from;
	CHECK(nrefs[0] == n, "%s: %d refreshes, want %d", what, nrefs[0], n);
	for (int i = 0; i < n && i < nrefs[0]; i++) {
		const refresh_t *w = &want_r[from + i];
		CHECK(refs[0][i].a == w->a && refs[0][i].at == w->at, "%s: refresh %d at %04X, %llu cycles; want %04X, %llu", what, i,
		      refs[0][i].a, (unsigned long long)refs[0][i].at, w->a, (unsigned long long)w->at);
	}
}
static void check_refresh(const char *what) { check_refresh_from(what, 0); }

static void test_refresh(void) {
	int ran;
	// into the second halted fetch (115-119), then the interrupt, taken as
	// that fetch ends
	setup_refresh();
	z80_run(0, 117);
	z80_set_irq(0, 1);
	z80_run(0, 135 - 117);
	check_refresh("refresh");
	z80_regs_t r;
	z80_regs(0, &r);
	CHECK(r.i == 0x81, "I %02X, want 81", r.i);

	// the same in slices of 1 to 5 cycles, stopping inside fetches: each
	// refresh once, at its cycle
	setup_refresh();
	int k = 0;
	while (z80_total(0) <= 115) z80_run(0, 1 + k++ % 5);
	CHECK(z80_total(0) <= 119, "slices: %llu cycles, past the halted fetch", (unsigned long long)z80_total(0));
	z80_set_irq(0, 1);
	while (z80_total(0) < 135) {
		int n = 1 + k++ % 5;
		if (z80_total(0) + (uint64_t)n > 135) n = (int)(135 - z80_total(0));
		z80_run(0, n);
	}
	check_refresh("refresh, slices of 1-5");

	// a refresh handler that ends the timeslice: the slice ends with the
	// fetch's last 2 cycles, and the next one carries on from there
	setup_refresh();
	abort_at_refresh = 0x8180;          // DD at 50, its refresh at 52
	ran = z80_run(0, 1000);
	abort_at_refresh = -1;
	CHECK(ran == 54, "a refresh's abort: ran %d, want 54", ran);
	z80_run(0, 117 - 54);
	z80_set_irq(0, 1);
	z80_run(0, 135 - 117);
	check_refresh("refresh, ended by its handler");

	// Z80_REFRESH_IF: only the refreshes it passes reach the handler (here
	// those with I = 81: all but the first 4), at the same cycles
	setup_refresh();
	refresh_only_i = 0x81;
	z80_run(0, 117);
	z80_set_irq(0, 1);
	z80_run(0, 135 - 117);
	refresh_only_i = -1;
	check_refresh_from("refresh, Z80_REFRESH_IF", 4);

	// CPU 1's M1 wait comes before the refresh: LD HL's fetch at 0, refresh at 1 + 2
	setup();
	memset(nrefs, 0, sizeof nrefs);
	z80_run(1, 11);
	CHECK(nrefs[1] == 1 && refs[1][0].a == 0x0000 && refs[1][0].at == 3, "CPU 1's refresh: %d, at %llu", nrefs[1],
	      nrefs[1] ? (unsigned long long)refs[1][0].at : 0ull);
}
#endif

int main(void) {
	// CPU 0: the handlers, an interrupt and an NMI
	setup();
	abort_on_out = 1;
	int ran = z80_run(0, 1000);
	CHECK(ran == 72, "the OUT's abort: ran %d, want 72 (to the OUT's end)", ran);
	CHECK(done_at_out == 68, "z80_done in the OUT's handler: %d, want 68", done_at_out);
	abort_on_out = 0;
	ran = z80_run(0, 138 - 72);         // to the NOP's end
	CHECK(ran == 66, "ran %d, want 66", ran);
	CHECK(z80_total(0) == 138, "total %llu, want 138", (unsigned long long)z80_total(0));
	z80_set_irq(0, 1);
	ran = z80_run(0, 169 + 12 - 138);   // the interrupt, INC A, RETI, one JR
	z80_set_nmi(0, 1);
	ran = z80_run(0, 40);               // the NMI, RETN, JRs
	z80_set_nmi(0, 0);
	static const step_t want0[] = {
		{0x0000, 0}, {0x0003, 10}, {0x0005, 17}, {0x0007, 24}, {0x0008, 28}, {0x000b, 38}, {0x000c, 45},
		{0x000e, 61}, {0x0010, 72}, {0x0012, 79}, {0x0013, 83}, {0x0012, 95}, {0x0013, 99}, {0x0012, 111},
		{0x0013, 115}, {0x0015, 122}, {0x0017, 130}, {0x0018, 134},
		{0x0038, 151}, {0x0039, 155}, {0x0019, 169},            // IM 1: 13 cycles; INC A; RETI
		{0x0066, 192}, {0x001b - 2, 206},                       // NMI after the JR at 169..181: 11 cycles; RETN
	};
	check_steps(0, want0, (int)(sizeof want0 / sizeof want0[0]), "CPU 0");
	CHECK(nirq_log == 2 && irq_log[0] == 1 && irq_log[1] == 2, "the acknowledge: IRQACK then the vector (%d calls)", nirq_log);
	CHECK(wr_hooked == 1 && mem[0][0x8000] == 0x46, "Z80_WR_PAGED: %d writes to the handler, [8000] %02X", wr_hooked, mem[0][0x8000]);
	z80_regs_t r;
	z80_regs(0, &r);
	CHECK(r.af >> 8 == 0x5b && r.bc == 0x3400 && r.hl == 0x8000 && r.sp == 0xf000 && r.im == 1 && r.iff1 == 0,
	      "CPU 0's registers: AF %04X BC %04X HL %04X SP %04X IM %d IFF1 %d", r.af, r.bc, r.hl, r.sp, r.im, r.iff1);

	// CPU 0's OUT resets CPU 1 (part way through its program) while CPU 0 runs
	setup();
	z80_run(1, 40);
	reset_on_out = 1;
	ran = z80_run(0, 138);
	CHECK(ran == 138, "CPU 0 resetting CPU 1: ran %d, want 138", ran);
	check_steps(0, want0, 18, "CPU 0, resetting CPU 1");
	z80_regs(0, &r);
	CHECK(r.af >> 8 == 0x5a && r.bc == 0x3400 && r.hl == 0x8000 && r.sp == 0xf000 && r.im == 1 && r.iff1 == 1,
	      "CPU 0 after resetting CPU 1: AF %04X BC %04X HL %04X SP %04X IM %d IFF1 %d", r.af, r.bc, r.hl, r.sp, r.im, r.iff1);
	z80_regs(1, &r);
	CHECK(r.pc == 0 && z80_total(1) == 0, "CPU 1 reset by CPU 0: PC %04X, total %llu", r.pc, (unsigned long long)z80_total(1));
	nsteps[1] = 0;
	z80_run(1, 90);
	check_steps(1, want1, (int)(sizeof want1 / sizeof want1[0]), "CPU 1 after its reset");

	// CPU 1: wait states, in one long slice
	setup();
	ran = z80_run(1, 90);
	check_steps(1, want1, (int)(sizeof want1 / sizeof want1[0]), "CPU 1, one slice");
	z80_regs(1, &r);
	CHECK(r.af >> 8 == 0x82 && r.hl == 0x8000 && r.ix == 0x1234 && mem[1][0x8000] == 0x41,
	      "CPU 1's registers: AF %04X HL %04X IX %04X [8000] %02X", r.af, r.hl, r.ix, mem[1][0x8000]);
	const uint16_t af_long = r.af;
	const uint64_t total_long = z80_total(1);
	const int fetches_long = fetches[1];

	// the same in slices of 1 to 5 cycles, swapped with CPU 0 at each
	setup();
	uint64_t want_total = total_long;
	for (int k = 0; z80_total(1) < want_total; k++) {
		int n = 1 + k % 5;
		if (z80_total(1) + (uint64_t)n > want_total) n = (int)(want_total - z80_total(1));
		z80_run(1, n);
		z80_run(0, 3);
	}
	check_steps(1, want1, (int)(sizeof want1 / sizeof want1[0]), "CPU 1, slices of 1-5");
	z80_regs(1, &r);
	CHECK(r.af == af_long && r.ix == 0x1234 && mem[1][0x8000] == 0x41, "CPU 1 in slices: AF %04X (want %04X) IX %04X", r.af,
	      af_long, r.ix);
	CHECK(z80_total(1) == total_long, "CPU 1 in slices: total %llu, want %llu", (unsigned long long)z80_total(1),
	      (unsigned long long)total_long);
	CHECK(fetches[1] == fetches_long, "CPU 1 in slices: %d opcode fetches, want %d", fetches[1], fetches_long);

#ifdef Z80_TEST_REFRESH
	test_refresh();
#endif
	if (fails) {
		printf("lib/z80: %d failed\n", fails);
		return 1;
	}
	printf("lib/z80: ok\n");
	return 0;
}
