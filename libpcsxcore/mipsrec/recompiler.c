/*
 * Mips-to-mips recompiler for pcsx4all
 *
 * Copyright (c) 2009 Ulrich Hecht
 * Copyright (c) 2017 modified by Dmitry Smagin, Daniel Silsby
 *
 * Permission is hereby granted, free of charge, to any person
 * obtaining a copy of this software and associated documentation
 * files (the "Software"), to deal in the Software without restriction,
 * including without limitation the rights to use, copy, modify, merge,
 * publish, distribute, sublicense, and/or sell copies of the Software,
 * and to permit persons to whom the Software is furnished to do so,
 * subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included
 * in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
 * OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
 * IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
 * DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
 * TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE
 * OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 *
 */

#include <stddef.h>
#include <unistd.h>
#include <sys/mman.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../psxcommon.h"
#include "../psxhle.h"
#include "../psxmem.h"
#include "../psxhw.h"
#include "../r3000a.h"
#include "../gte.h"
#include "../psxevents.h"
#include "../psxbios.h"
#include "../psxcounters.h"
#include "../psxinterpreter.h"
#include "../misc.h"

/*
 * PCSX-ReARMed compatibility: names the recompiler expects from PCSX4ALL.
 */

#ifndef unlikely
#define unlikely(x) __builtin_expect(!!(x), 0)
#endif

#include "rec_compat.h"
#include <dlfcn.h>

/* Emitted code calls C with PCSX4ALL's argument order (address, value);
 *  ReARMed's memory functions take the register struct first. */
static uint8_t  rec_mem_read8 (uint32_t a) { return psxMemRead8 (&psxRegs, a); }
static uint16_t rec_mem_read16(uint32_t a) { return psxMemRead16(&psxRegs, a); }
static uint32_t rec_mem_read32(uint32_t a) { return psxMemRead32(&psxRegs, a); }
static void rec_mem_write8 (uint32_t a, uint32_t v) { psxMemWrite8 (&psxRegs, a, v); }
static void rec_mem_write16(uint32_t a, uint32_t v) { psxMemWrite16(&psxRegs, a, v); }
static void rec_mem_write32(uint32_t a, uint32_t v) { psxMemWrite32(&psxRegs, a, v); }
/* Constant HW register addresses (rec_lsu_hw.cpp.h): straight to psxHw*,
 *  which is where psxMem* would end up, without its page lookup. */
static inline int rec_is_hwreg(uint32_t a)
{
	const uint32_t t = a >> 16;
	return (t == 0x1f80 || t == 0x9f80 || t == 0xbf80) && (a & 0xffff) >= 0x400;
}
static uint8_t  rec_hw_read8 (uint32_t a) { return rec_is_hwreg(a) ? psxHwRead8 (&psxRegs, a) : psxMemRead8 (&psxRegs, a); }
static uint16_t rec_hw_read16(uint32_t a) { return rec_is_hwreg(a) ? psxHwRead16(&psxRegs, a) : psxMemRead16(&psxRegs, a); }
static uint32_t rec_hw_read32(uint32_t a) { return rec_is_hwreg(a) ? psxHwRead32(&psxRegs, a) : psxMemRead32(&psxRegs, a); }
static void rec_hw_write8 (uint32_t a, uint32_t v) { if (rec_is_hwreg(a)) psxHwWrite8 (&psxRegs, a, v); else psxMemWrite8 (&psxRegs, a, v); }
static void rec_hw_write16(uint32_t a, uint32_t v) { if (rec_is_hwreg(a)) psxHwWrite16(&psxRegs, a, v); else psxMemWrite16(&psxRegs, a, v); }
static void rec_hw_write32(uint32_t a, uint32_t v) { if (rec_is_hwreg(a)) psxHwWrite32(&psxRegs, a, v); else psxMemWrite32(&psxRegs, a, v); }
#define psxMemRead8   rec_mem_read8
#define psxMemRead16  rec_mem_read16
#define psxMemRead32  rec_mem_read32
#define psxMemWrite8  rec_mem_write8
#define psxMemWrite16 rec_mem_write16
#define psxMemWrite32 rec_mem_write32
#define psxHwRead8    rec_hw_read8
#define psxHwRead16   rec_hw_read16
#define psxHwRead32   rec_hw_read32
#define psxHwWrite8   rec_hw_write8
#define psxHwWrite16  rec_hw_write16
#define psxHwWrite32  rec_hw_write32

/* PCSX4ALL's direct device calls (rec_lsu_hw.cpp.h) are not emitted for
 *  ReARMed: every HW register goes through psxMem*. These keep that code
 *  compiling; reaching one is a bug. */
static void rec_unreachable(void)
{
	SysPrintf("mipsrec: unexpected direct HW call\n");
	abort();
}
#define psxRcntRcount     rec_unreachable
#define psxRcntRmode      rec_unreachable
#define psxRcntRtarget    rec_unreachable
#define psxRcntWcount     rec_unreachable
#define psxRcntWmode      rec_unreachable
#define psxRcntWtarget    rec_unreachable
#define SPU_writeRegister rec_unreachable
#define sioRead8          rec_unreachable
#define sioRead16         rec_unreachable
#define sioRead32         rec_unreachable
#define sioReadBaud16     rec_unreachable
#define sioReadCtrl16     rec_unreachable
#define sioReadMode16     rec_unreachable
#define sioReadStat16     rec_unreachable
#define sioWrite8         rec_unreachable
#define sioWrite16        rec_unreachable
#define sioWrite32        rec_unreachable
#define sioWriteBaud16    rec_unreachable
#define sioWriteCtrl16    rec_unreachable
#define sioWriteMode16    rec_unreachable
#define mdecRead0         rec_unreachable
#define mdecRead1         rec_unreachable
#define mdecWrite0        rec_unreachable
#define mdecWrite1        rec_unreachable
#define cdrRead0          rec_unreachable
#define cdrRead1          rec_unreachable
#define cdrRead2          rec_unreachable
#define cdrRead3          rec_unreachable
#define cdrWrite0         rec_unreachable
#define cdrWrite1         rec_unreachable
#define cdrWrite2         rec_unreachable
#define cdrWrite3         rec_unreachable
#define GPU_writeData     rec_unreachable
#define GPU_readData      rec_unreachable
#define SPU_readRegister  rec_unreachable

/* An HLE opcode with no handler */
static void psxNULL(void)
{
	SysPrintf("mipsrec: unknown HLE op %08x at %08x\n", psxRegs.code, psxRegs.pc);
}

/* The recompiler's per-instruction cycle cost (24.8 fixed point) */
extern uint32_t cycle_multiplier;

/* Load-delay checks at compile time */
#include "rec_loaddelay.h"
#include "rec_offsets.h"

/* rec_entry.S uses these */
_Static_assert(offsetof(psxRegisters, pc) == RO_PC, "RO_PC");
_Static_assert(offsetof(psxRegisters, cycle) == RO_CYCLE, "RO_CYCLE");
_Static_assert(offsetof(psxRegisters, next_interupt) == RO_NEXT_INTERUPT, "RO_NEXT_INTERUPT");
_Static_assert(offsetof(psxRegisters, stop) == RO_STOP, "RO_STOP");
_Static_assert(offsetof(psxRegisters, biosFuncsHooked) == RO_BIOS_FUNCS_HOOKED, "RO_BIOS_FUNCS_HOOKED");
_Static_assert(offsetof(psxRegisters, biosBranchCheck) == RO_BIOS_BRANCH_CHECK, "RO_BIOS_BRANCH_CHECK");
_Static_assert(sizeof(psxRegs.stop) == 1 && sizeof(psxRegs.biosFuncsHooked) == 1, "u8 fields");

/* Standard console logging */
#define REC_LOG(...) printf("mipsrec: " __VA_ARGS__)
#ifndef REC_LOG
#define REC_LOG(...)
#endif

/* Verbose console logging (uncomment next line to enable) */
//#define REC_LOG_V REC_LOG
#ifndef REC_LOG_V
#define REC_LOG_V(...)
#endif

/* Use inlined-asm version of block dispatcher: */
#define ASM_EXECUTE_LOOP

/* Scan for and skip useless code in PS1 executable: */
#define USE_CODE_DISCARD

/* If HLE emulated BIOS is not in use, blocks return to dispatch loop directly */
#define USE_DIRECT_BLOCK_RETURN_JUMPS

/* If a block jumps backwards to the top of itself, use fast dispatch path.
 *  Every block's recompiled start address is saved before entry. To
 *  return to the dispatch loop, it jumps to a shorter version of dispatch
 *  loop that skips code table lookups and code invalidation checks.
 * This could *theoretically* cause a problem  with poorly-behaved
 *  self-modifying code, but so far no issues have been found.
 * NOTE: Option only has effect if USE_DIRECT_BLOCK_RETURN_JUMPS is enabled,
 *  which itself only has effect when HLE emulated BIOS is not in use.
 */
#define USE_DIRECT_FASTPATH_BLOCK_RETURN_JUMPS

/* Const propagation is applied to addresses */
#define USE_CONST_ADDRESSES

/* Const propagation is extended to optimize 'fuzzy' non-const addresses */
#define USE_CONST_FUZZY_ADDRESSES

/* Generate inline memory access or call psxMemRead/Write C functions */
#define USE_DIRECT_MEM_ACCESS

/* Virtual memory mapping options: */
#if defined(SHMEM_MIRRORING) || defined(TMPFS_MIRRORING)
	/* 2MB of PSX RAM (psxM) is now mapped+mirrored virtually, much like
	 *  a real PS1. We can skip mirror-region checks, the 'Einhander' game
	 *  fix. We can skip masking RAM addresses. We also map 0x1fxx_xxxx
	 *  regions (psxP,psxH) into this space, inlining scratchpad accesses.
	 *
	 * IMPORTANT: Don't enable if 'USE_DIRECT_MEM_ACCESS' isn't also enabled.
	 *            There'd be no benefit to a virtual mapping: all mem access
	 *            would be through indirect psxMemWrite/psxMemRead C funcs.
	 *            Even worse, we support a mapping starting at address 0, and
	 *            that is not compatible with psxMemWrite/psxMemRead funcs
	 *            because of how they handle NULL addresses in their LUTs.
	 */
	#ifdef USE_DIRECT_MEM_ACCESS
		#define USE_VIRTUAL_PSXMEM_MAPPING
	#else
		#warning "USE_DIRECT_MEM_ACCESS is undefined! Dynarec will emit slower C memory accesses."
	#endif

	/* Prefer virtually mapped/mirrored code block pointer array over using
	 *  psxRecLUT[]. This removes a layer of indirection from PC->block-ptr lookups,
	 *  allows faster block dispatch loops, and reduces cache/TLB pressure.
	 */
	#define USE_VIRTUAL_RECRAM_MAPPING

#else
	#warning "Neither SHMEM_MIRRORING nor TMPFS_MIRRORING are defined! Dynarec will use slower block dispatch loop and emit slower memory accesses. Check your Makefile!"
#endif // defined(SHMEM_MIRRORING) || defined(TMPFS_MIRRORING)

//#define WITH_DISASM
//#define DEBUGG printf

#include "mem_mapping.h"

/* Bit vector indicating which PS1 RAM pages contain the start of blocks.
 *  Used to determine when code invalidation in recClear() can be skipped.
 */
static uint8_t code_pages[0x200000/4096/8];

/* Pointers to the recompiled blocks go here. psxRecLUT[] uses upper 16 bits of
 *  a PC value as an index to lookup a block pointer stored in recRAM/recROM.
 */
static int8_t *recRAM;
static int8_t *recROM;
static uintptr_t psxRecLUT[0x10000];

#undef PC_REC
#undef PC_REC8
#undef PC_REC16
#undef PC_REC32
#define PC_REC(x)	((uintptr_t)psxRecLUT[(x) >> 16] + (((x) & 0xffff) * (REC_RAM_PTR_SIZE / 4)))
#define PC_REC8(x)	(*(uint8_t *)PC_REC(x))
#define PC_REC16(x)	(*(uint16_t*)PC_REC(x))
#define PC_REC32(x)	(*(uint32_t*)PC_REC(x))
/* Version of PC_REC() that uses faster virtual block ptr mapping */
#define PC_REC_MMAP(x)	(REC_RAM_VADDR | (((x) & 0x00ffffff) * (REC_RAM_PTR_SIZE / 4)))

#include "mips_codegen.h"
#include "disasm.h"
#include "host_asm.h"


/* Const-propagation data and functions */
typedef struct {
	uint32_t  constval;
	uint8_t is_const;

	uint8_t is_fuzzy_ram_addr;        /* GPR is not known-const, but at least known
	                                   to be address somewhere in RAM? */
	uint8_t is_fuzzy_nonram_addr;     /* GPR is not known-const, but at least known
	                                   to be address somewhere outside RAM? */
	uint8_t is_fuzzy_scratchpad_addr; /* GPR is not known-const, but at least known
	                                   to be address somewhere in 1KB scratcpad? */
} iRegisters;
static iRegisters iRegs[32];
static inline void ResetConsts()
{
	memset(&iRegs, 0, sizeof(iRegs));
	iRegs[0].is_const = 1;  // $r0 is always zero val
}
static inline uint8_t IsConst(const uint32_t reg)  { return iRegs[reg].is_const; }
static inline uint32_t  GetConst(const uint32_t reg) { return iRegs[reg].constval; }
static inline void SetUndef(const uint32_t reg)
{
	if (reg) {
		iRegs[reg].is_const = 0;
		iRegs[reg].is_fuzzy_ram_addr        = 0;
		iRegs[reg].is_fuzzy_nonram_addr     = 0;
		iRegs[reg].is_fuzzy_scratchpad_addr = 0;
	}
}
static inline void SetConst(const uint32_t reg, const uint32_t val)
{
	if (reg) {
		iRegs[reg].constval = val;
		iRegs[reg].is_const = 1;
		iRegs[reg].is_fuzzy_ram_addr        = 0;
		iRegs[reg].is_fuzzy_nonram_addr     = 0;
		iRegs[reg].is_fuzzy_scratchpad_addr = 0;
	}
}
static inline void SetFuzzyRamAddr(const uint32_t reg)        { iRegs[reg].is_fuzzy_ram_addr = 1; }
static inline uint8_t IsFuzzyRamAddr(const uint32_t reg)         { return iRegs[reg].is_fuzzy_ram_addr; }
static inline void SetFuzzyNonramAddr(const uint32_t reg)     { iRegs[reg].is_fuzzy_nonram_addr = 1; }
static inline uint8_t IsFuzzyNonramAddr(const uint32_t reg)      { return iRegs[reg].is_fuzzy_nonram_addr; }
static inline void SetFuzzyScratchpadAddr(const uint32_t reg) { iRegs[reg].is_fuzzy_scratchpad_addr = 1; }
static inline uint8_t IsFuzzyScratchpadAddr(const uint32_t reg)  { return iRegs[reg].is_fuzzy_scratchpad_addr; }


/* Code cache buffer
 *  Keep this statically allocated! This keeps it close to the
 *  .text section, so C code and recompiled code lie in the same 256MiB region.
 *  MIPS JAL/J opcodes in recompiled code that jump to C code require this.
 *  Dynamic allocation would get an anonymous mmap'ing, locating the recompiled
 *  code *far* too high in virtual address space.
 */
#define RECMEM_SIZE         (12 * 1024 * 1024)
#define RECMEM_SIZE_MAX     (RECMEM_SIZE-(512*1024))
/* ReARMed: blocks reach C through veneers kept at the end of the buffer
 *  (see rec_call_veneer()); compiling while a block is still running (an
 *  HLE softcall) may use the space between RECMEM_SIZE_MAX and this. */
#define RECMEM_VENEER_SLOTS 512
#define RECMEM_VENEER_BYTES (RECMEM_VENEER_SLOTS * 16)
#define RECMEM_SIZE_NESTED  (RECMEM_SIZE - RECMEM_VENEER_BYTES - (128*1024))
static uint8_t recMemBase[RECMEM_SIZE] __attribute__((aligned(4096)));
static uint32_t rec_stat_compiled, rec_stat_interpreted, rec_stat_resets;
static uint32_t rec_stat_jr_ds_fast, rec_stat_jr_ds_step;
static uint32_t rec_mem_limit = RECMEM_SIZE_MAX;   /* MIPSREC_MEM_LIMIT for tests */
static uint8_t rec_loop_on = 1;     /* rec_run_loop() between blocks; MIPSREC_LOOP=0: off */
static uint8_t rec_chain_on = 1;    /* chained block exits; MIPSREC_CHAIN=0: off */
static uint8_t rec_chain_patch_on = 1;  /* patch them to direct jumps; MIPSREC_CHAIN=1: don't */
static uint32_t rec_chain_kinds = ~0u;  /* MIPSREC_CHAIN_KINDS: 1 J, 2 JAL, 4 BEQ/BNE, 8 others */
static uint32_t rec_chain_bbc = ~0u;    /* biosBranchCheck the code was compiled for */
static uint32_t rec_stat_chain_direct, rec_stat_chain_indirect, rec_stat_chain_patched;
static uint32_t rec_dump_lo, rec_dump_hi; /* MIPSREC_DUMP=lo,hi: host code of blocks there (debug) */
static void rec_dump_block(uint32_t bpc, const uint32_t *s, const uint32_t *e)
{
	fprintf(stderr, "[dump] block %08x at %08lx words %ld cycle %u\n", bpc,
		(unsigned long)(uintptr_t)s, (long)(e - s), psxRegs.cycle);
	for (; s < e; s++) {
		uint32_t w = *s;
		fprintf(stderr, "[dw] %08lx %08x", (unsigned long)(uintptr_t)s, w);
		if ((w >> 26) == 3) {	/* jal: name the veneer's target */
			const uint32_t *v = (const uint32_t *)(((uintptr_t)s & 0xf0000000) | ((w & 0x03ffffff) << 2));
			uintptr_t t = ((v[0] & 0xffff) << 16) | (v[1] & 0xffff);
			Dl_info di;
			if (dladdr((void *)t, &di) && di.dli_sname)
				fprintf(stderr, " ; %s", di.dli_sname);
		}
		fputc('\n', stderr);
	}
}
static uint32_t rec_trace_every;    /* MIPSREC_TRACE=1: state to stderr once a PS1 second */
static uint32_t rec_trace_next;


uint32_t        *recMem;                /* Where does next emitted opcode in block go? */
static uint32_t *recMemStart;           /* Where did first emitted opcode in block go? */
static uint32_t pc;                     /* Recompiler pc */
static uint32_t oldpc;                  /* Recompiler pc at start of block */
uint32_t cycle_multiplier = 0x200;      /* Cycle advance per emulated instruction
                                      Default is 0x200 == 2.00 (24.8 fixed-pt) */

/* See comments in recExecute() regarding direct block returns */
static uintptr_t block_ret_addr;                /* Non-zero when blocks are using direct return jumps */
static uintptr_t block_fast_ret_addr;           /* Non-zero when blocks are using direct return jumps &
                                              dispatch loop fastpath is enabled */

static uint8_t psx_mem_mapped;                /* PS1 RAM mmap'd+mirrored at fixed address? (psxM) */
static uint8_t rec_mem_mapped;                /* Code ptr arrays mmap'd+mirrored at fixed address? (recRAM,recROM) */

/* Flags used during a recompilation phase */
static uint8_t branch;                        /* Current instruction lies in a BD slot? */
static uint8_t end_block;                     /* Has recompilation phase ended? */
static uint8_t skip_emitting_next_mflo;       /* Was a MULT/MULTU converted to 3-op MUL? See rec_mdu.cpp.h */
static uint8_t emit_code_invalidations;       /* Emit code invalidation for store instructions? */
static uint8_t flush_code_on_dma3_exe_load;   /* Flush code cache when psxDma3() detects EXE load? */

/* Flags/vals used to cache common values in temp regs in emitted code */
static uint8_t lsu_tmp_cache_valid;           /* LSU vals are cached in $at,$v1. See rec_lsu.cpp.h */
static uint8_t host_v0_reg_is_const;          /* PCs are cached in $v0. See rec_bcu.cpp.h */
static uint32_t  host_v0_reg_constval;
static uint8_t host_ra_reg_has_block_retaddr; /* Indirect-return address is cached in $ra. */


#ifdef WITH_DISASM
char	disasm_buffer[512];
#endif

#include "regcache.h"

static void recReset();
static void recRecompile();
static void recClear(uint32_t Addr, uint32_t Size);
static void recNotify(enum R3000Anote note, void *data);

extern void (*recBSC[64])();
extern void (*recSPC[64])();
extern void (*recREG[32])();
extern void (*recCP0[32])();
extern void (*recCP2[64])();
extern void (*recCP2BSC[32])();


#ifdef WITH_DISASM

#define make_stub_label(name) \
 { (void *)name, (char*)#name }

disasm_label stub_labels[] =
{
  make_stub_label(gteMFC2),
  make_stub_label(gteMTC2),
  make_stub_label(gteLWC2),
  make_stub_label(gteSWC2),
  make_stub_label(gteRTPS),
  make_stub_label(gteOP),
  make_stub_label(gteNCLIP),
  make_stub_label(gteDPCS),
  make_stub_label(gteINTPL),
  make_stub_label(gteMVMVA),
  make_stub_label(gteNCDS),
  make_stub_label(gteNCDT),
  make_stub_label(gteCDP),
  make_stub_label(gteNCCS),
  make_stub_label(gteCC),
  make_stub_label(gteNCS),
  make_stub_label(gteNCT),
  make_stub_label(gteSQR),
  make_stub_label(gteDCPL),
  make_stub_label(gteDPCT),
  make_stub_label(gteAVSZ3),
  make_stub_label(gteAVSZ4),
  make_stub_label(gteRTPT),
  make_stub_label(gteGPF),
  make_stub_label(gteGPL),
  make_stub_label(gteNCCT),
  make_stub_label(psxMemRead8),
  make_stub_label(psxMemRead16),
  make_stub_label(psxMemRead32),
  make_stub_label(psxMemWrite8),
  make_stub_label(psxMemWrite16),
  make_stub_label(psxMemWrite32),
  make_stub_label(psxHwRead8),
  make_stub_label(psxHwRead16),
  make_stub_label(psxHwRead32),
  make_stub_label(psxHwWrite8),
  make_stub_label(psxHwWrite16),
  make_stub_label(psxHwWrite32),
  make_stub_label(psxException),
  // Direct HW I/O:
  make_stub_label(cdrRead0),
  make_stub_label(cdrRead1),
  make_stub_label(cdrRead2),
  make_stub_label(cdrRead3),
  make_stub_label(cdrWrite0),
  make_stub_label(cdrWrite1),
  make_stub_label(cdrWrite2),
  make_stub_label(cdrWrite3),
  make_stub_label(GPU_writeData),
  make_stub_label(mdecRead0),
  make_stub_label(mdecRead1),
  make_stub_label(mdecWrite0),
  make_stub_label(mdecWrite1),
  make_stub_label(psxRcntRcount),
  make_stub_label(psxRcntRmode),
  make_stub_label(psxRcntRtarget),
  make_stub_label(psxRcntWcount),
  make_stub_label(psxRcntWmode),
  make_stub_label(psxRcntWtarget),
  make_stub_label(sioRead8),
  make_stub_label(sioRead16),
  make_stub_label(sioRead32),
  make_stub_label(sioReadBaud16),
  make_stub_label(sioReadCtrl16),
  make_stub_label(sioReadMode16),
  make_stub_label(sioReadStat16),
  make_stub_label(sioWrite8),
  make_stub_label(sioWrite16),
  make_stub_label(sioWrite32),
  make_stub_label(sioWriteBaud16),
  make_stub_label(sioWriteCtrl16),
  make_stub_label(sioWriteMode16),
  make_stub_label(SPU_writeRegister),
};

const uint32_t num_stub_labels = sizeof(stub_labels) / sizeof(disasm_label);

#define DISASM_INIT() \
do { \
	printf("Block PC %x (MIPS) -> %p\n", pc, recMemStart); \
} while (0)

#define DISASM_PSX(_PC_) \
do { \
	uint32_t opcode = *(uint32_t *)((char *)PSXM(_PC_)); \
	disasm_mips_instruction(opcode, disasm_buffer, _PC_, 0, 0); \
	printf("%08x: %08x %s\n", _PC_, opcode, disasm_buffer); \
} while (0)

#define DISASM_HOST() \
do { \
	printf("\n"); \
	uint8_t *tr_ptr = (uint8_t*)recMemStart; \
	for (; (uint32_t)tr_ptr < (uint32_t)recMem; tr_ptr += 4) { \
		uint32_t opcode = *(uint32_t*)tr_ptr; \
		disasm_mips_instruction(opcode, disasm_buffer, \
					(uint32_t)tr_ptr, stub_labels, \
					num_stub_labels); \
		printf("%08x: %s\t(0x%08x)\n", \
			(uint32_t)tr_ptr, disasm_buffer, opcode); \
	} \
	printf("\n"); \
} while (0)

#define DISASM_MSG printf

#else

#define DISASM_PSX(_PC_)
#define DISASM_HOST()
#define DISASM_INIT()
#define DISASM_MSG(...)

#endif


/* Block chaining. An exit to a constant PC in RAM jumps straight into the
 *  target's compiled code, doing what rec_run_loop() does between blocks:
 *  add the block's cycles to psxRegs.cycle, store pc and cycle, and stop
 *  chaining when an event is due (cycle - next_interupt >= 0) or the
 *  target isn't compiled; then it returns to the loop through $ra with no
 *  cycles left to add. A target that was already compiled when the exit
 *  was (a loop back to its own start, say) is reached with a direct J,
 *  after checking the code table still points there; others through the
 *  table with JR.
 * The loop's other checks between blocks stay C's, so exits that need
 *  them don't chain: the HLE BIOS vectors (A0h/B0h/C0h) and the HLE
 *  softcall return address (all in the first 64KB of RAM), and
 *  biosBranchCheck (a change of it resets the recompiler, see
 *  rec_after_block()). Events, frame ends (psxRegs.stop is set by an
 *  event) and pending resets are seen at the next return to the loop.
 * Emitted in place of rec_recompile_end_part2(), after $v0 = new PC
 *  (emitBlockReturnPC()) and $ra = block return (part1). */
/* Both forms of a chained exit's jump take 6 words, followed by the slow
 *  path (return to the loop). $t2 holds the code table entry for the target.
 *  An exit whose target wasn't compiled yet gets the JR form and is noted;
 *  when the target is compiled (at the end of recRecompile()), each noted
 *  exit to it is rewritten in the J form, to save the indirect jump. The J
 *  form checks the table entry still matches, so an exit patched for code
 *  that was since cleared or compiled again elsewhere just takes the slow
 *  path (or is patched again). The notes go with the code at recReset(). */
static inline void clear_insn_cache(void *start, void *end, int flags);

#define CHAIN_SITES_MAX 32768
#define CHAIN_HASH      4096
static struct { uint32_t *site; uint32_t pc; int32_t next; } chain_site[CHAIN_SITES_MAX];
static int32_t chain_head[CHAIN_HASH];
static uint32_t chain_nsites;

static void rec_chain_reset(void)
{
	memset(chain_head, 0xff, sizeof(chain_head));	/* -1: none */
	chain_nsites = 0;
}

static void rec_chain_write_jr(uint32_t *w)
{
	w[0] = 0x10000000 | (TEMP_2 << 21) | 5;		/* beqz $t2, slow */
	w[1] = 0;
	w[2] = 0x00000008 | (TEMP_2 << 21);		/* jr   $t2 */
	w[3] = 0;
	w[4] = 0;
	w[5] = 0;
}

static void rec_chain_write_j(uint32_t *w, uint32_t code)
{
	w[0] = 0x3c000000 | (TEMP_3 << 16) | (code >> 16);	/* lui  $t3, hi */
	w[1] = 0x34000000 | (TEMP_3 << 21) | (TEMP_3 << 16) | (code & 0xffff);
	w[2] = 0x14000000 | (TEMP_2 << 21) | (TEMP_3 << 16) | 3; /* bne $t2, $t3, slow */
	w[3] = 0;
	w[4] = 0x08000000 | ((code & 0x0fffffff) >> 2);		/* j    code */
	w[5] = 0;
}

/* The block for 'pc' was just compiled at 'code': point noted exits at it */
static void rec_chain_patch(uint32_t pc, uint32_t code)
{
	int32_t i;

	for (i = chain_head[(pc >> 2) & (CHAIN_HASH - 1)]; i >= 0; i = chain_site[i].next) {
		if (chain_site[i].pc != pc)
			continue;
		rec_chain_write_j(chain_site[i].site, code);
		clear_insn_cache(chain_site[i].site, chain_site[i].site + 6, 0);
		rec_stat_chain_patched++;
	}
}

static void rec_recompile_end_chain_k(uint32_t bpc, uint8_t use_fastpath_return, uint32_t kind)
{
	const uint32_t cycles = ADJUST_CLOCK((pc - oldpc) / 4);
	const uint32_t ent = (uint32_t)(REC_RAM_VADDR | (bpc & 0x00ffffff));
	uint32_t *skip1;
	uint32_t code;

	if (!rec_chain_on || !(rec_chain_kinds & kind) || !rec_mem_mapped || block_ret_addr || use_fastpath_return ||
	    (bpc & 3) || (bpc & 0x0f800000) || (bpc & 0x1fffff) < 0x10000 ||
	    bpc == psxRegs.biosBranchCheck) {
		rec_recompile_end_part2(use_fastpath_return);
		return;
	}
	code = PC_REC32(bpc);

	LUI(TEMP_2, (ent + 0x8000) >> 16);
	LW(TEMP_0, PERM_REG_1, off(cycle));
	LW(TEMP_1, PERM_REG_1, off(next_interupt));
	LW(TEMP_2, TEMP_2, ent & 0xffff);		// code table entry
	if (cycles <= 0x7fff) {
		ADDIU(TEMP_0, TEMP_0, cycles);
	} else {
		LI32(TEMP_3, cycles);
		ADDU(TEMP_0, TEMP_0, TEMP_3);
	}
	SW(TEMP_0, PERM_REG_1, off(cycle));
	SUBU(TEMP_1, TEMP_0, TEMP_1);
	skip1 = recMem;
	BGEZ(TEMP_1, 0);				// an event is due
	SW(MIPSREG_V0, PERM_REG_1, off(pc));		// <BD>
	if (code) {
		rec_chain_write_j(recMem, code);	// skips to slow when the
		rec_stat_chain_direct++;		//  entry has changed since
	} else {
		rec_chain_write_jr(recMem);		// skips to slow when not
		rec_stat_chain_indirect++;		//  compiled
		if (rec_chain_patch_on && chain_nsites < CHAIN_SITES_MAX) {
			const uint32_t h = (bpc >> 2) & (CHAIN_HASH - 1);
			chain_site[chain_nsites].site = recMem;
			chain_site[chain_nsites].pc = bpc;
			chain_site[chain_nsites].next = chain_head[h];
			chain_head[h] = (int32_t)chain_nsites++;
		}
	}
	recMem += 6;
	fixup_branch(skip1);
	JR(MIPSREG_RA);
	LI16(MIPSREG_V1, 0);				// <BD> cycles already added
}

#include "opcodes.h"

#ifndef HAVE_MIPS32R2_CACHE_OPS
#include <sys/cachectl.h>
#endif

static inline void clear_insn_cache(void *start, void *end, int flags)
{
#ifdef HAVE_MIPS32R2_CACHE_OPS
	// MIPS32r2 added fine-grained usermode cache flush ability (yes, please!)
	MIPS32R2_MakeCodeVisible(start, (char *)end - (char *)start);
#else
	// Use Linux system call (ends up flushing entire cache)
	#ifdef DYNAREC_SKIP_DCACHE_FLUSH
		// Faster, but only works if host's ICACHE pulls from DCACHE, not RAM
		int cache_to_flush = ICACHE;
	#else
		// Slower, but most compatible (flush both caches)
		int cache_to_flush = BCACHE; // ICACHE|DCACHE
	#endif

	cacheflush(start, (char *)end - (char *)start, cache_to_flush);
#endif
}


/* Set default recompilation options, and any per-game settings */
static void rec_set_options()
{
	// Default options
	emit_code_invalidations = 1;
	flush_code_on_dma3_exe_load = 0;

	// Per-game options
	// -> Use case-insensitive comparisons! Some CDs have lowercase CdromId.

	// 'Studio 33' game workarounds (other Studio 33 games seem to be OK)
	//  See comments in recNotify(), psxDma3().
	if (strncasecmp(CdromId, "SCES03886", 9) == 0  ||  // Formula 1 Arcade
	    strncasecmp(CdromId, "SLUS00870", 9) == 0  ||  // Formula 1 '99  NTSC US
	    strncasecmp(CdromId, "SCPS10101", 9) == 0  ||  // Formula 1 '99  NTSC J (untested)
	    strncasecmp(CdromId, "SCES01979", 9) == 0  ||  // Formula 1 '99  PAL  E (requires .SBI subchannel file)
	    strncasecmp(CdromId, "SLES01979", 9) == 0  ||  // Formula 1 '99  PAL  E (unknown revision, couldn't test)
	    strncasecmp(CdromId, "SCES03404", 9) == 0  ||  // Formula 1 2001 PAL  E,Fi (fixes broken AI/controls)
	    strncasecmp(CdromId, "SCES03423", 9) == 0)     // Formula 1 2001 PAL  Fr,G (fixes broken AI/controls)
	{
		REC_LOG("Using Icache workarounds for trouble games 'Formula One 99/2001/etc'.\n");
		emit_code_invalidations = 0;
		flush_code_on_dma3_exe_load = 1;
	}
}


static void recRecompile()
{
	// ReARMed: a full code buffer is handled by the caller, rec_exec_one()

	recMemStart = recMem;

	regReset();

	PC_REC32(psxRegs.pc) = (uint32_t)recMem;
	oldpc = pc = psxRegs.pc;

	// If 'pc' is in PS1 RAM, mark the page of RAM as containing the start of
	//  a block. For the range check, bit 27 is interpreted as a sign bit.
	if ((int32_t)(pc << 4) >= 0) {
		uint32_t masked_pc = pc & 0x1fffff;
		code_pages[masked_pc/4096/8] |= (1 << ((masked_pc/4096) & 7));
	}

	DISASM_INIT();

	rec_recompile_start();

	// Reset const-propagation
	ResetConsts();

	// Flag indicates when recompilation should stop
	end_block = 0;

	// See convertMultiplyTo3Op() and recMFLO() in rec_mdu.cpp.h
	skip_emitting_next_mflo = 0;

	// Flag indicates when values are cached by load/store emitters in $at,$v1
	lsu_tmp_cache_valid = 0;

	// Flag indicates when a PC value is cached in $v0. All dispatch loops set
	//  $v0 to block start PC before entry. See rec_bcu.cpp.h
	host_v0_reg_is_const = 1;
	host_v0_reg_constval = psxRegs.pc;

	// Flag indicates when $ra holds block return address. This is only used
	//  by blocks returning indirectly. The indirect-return dispatch loops
	//  set $ra before block entry. See rec_recompile_end_part1().
	host_ra_reg_has_block_retaddr = (block_ret_addr == 0);

	// Number of discardable instructions we are currently skipping
	int discard_cnt = 0;

	do {
		// Flag indicates if next instruction lies in a BD slot
		branch = 0;

		psxRegs.code = OPCODE_AT(pc);

#ifdef USE_CODE_DISCARD
		// If we are not already skipping past discardable code, scan
		//  for PS1 code sequence we can discard.
		if (discard_cnt == 0) {
			int discard_type = 0;
			discard_cnt = rec_discard_scan(pc, &discard_type);
			if (discard_cnt > 0)
				DISASM_MSG(" ->BEGIN code discard: %s\n", rec_discard_type_str(discard_type));
		}
#endif

		DISASM_PSX(pc);
		pc += 4;

#ifdef USE_CODE_DISCARD
		// Skip next discardable instruction in any sequence found.
		if (discard_cnt > 0) {
			--discard_cnt;
			if (discard_cnt == 0)
				DISASM_MSG(" ->END code discard.\n");
			continue;
		}
#endif

		// Recompile next instruction.
		recBSC[psxRegs.code>>26]();
		regUpdate();
	} while (!end_block);

	DISASM_HOST();
	clear_insn_cache(recMemStart, recMem, 0);

	if (unlikely(rec_dump_hi) && oldpc >= rec_dump_lo && oldpc < rec_dump_hi)
		rec_dump_block(oldpc, recMemStart, recMem);

	if (rec_chain_patch_on)
		rec_chain_patch(oldpc, (uint32_t)(uintptr_t)recMemStart);
}


/* ReARMed: emitted code reaches C functions through veneers. A PIC
 *  function (a libretro core is a shared library) expects its own address
 *  in $t9, which a bare JAL doesn't set; a veneer loads $t9 and jumps:
 *      lui $t9, %hi(target); ori $t9, $t9, %lo(target); jr $t9; nop
 *  Veneers live at the end of the code buffer, so the JAL always reaches.
 */
static uint32_t  *veneer_base;
static uintptr_t  veneer_target[RECMEM_VENEER_SLOTS];
static uint32_t   veneer_count;

uintptr_t rec_call_veneer(uintptr_t target)
{
	uint32_t i = (uint32_t)(target >> 2) % RECMEM_VENEER_SLOTS;
	uint32_t n;

	for (n = 0; n < RECMEM_VENEER_SLOTS; n++, i = (i + 1) % RECMEM_VENEER_SLOTS) {
		uint32_t *v = veneer_base + i * 4;
		if (veneer_target[i] == target)
			return (uintptr_t)v;
		if (veneer_target[i] == 0) {
			v[0] = 0x3c190000 | (uint32_t)(target >> 16);    // lui  $t9, hi
			v[1] = 0x37390000 | (uint32_t)(target & 0xffff); // ori  $t9, $t9, lo
			v[2] = 0x03200008;                               // jr   $t9
			v[3] = 0;                                        // nop
			clear_insn_cache(v, v + 4, 0);
			veneer_target[i] = target;
			veneer_count++;
			return (uintptr_t)v;
		}
	}
	SysPrintf("mipsrec: out of call veneers\n");
	abort();
}

static int recInit()
{
	REC_LOG("Initializing\n");

	recMem = (uint32_t*)recMemBase;

	// J/JAL reach only within one 256MB region
	if (((uintptr_t)recMemBase >> 28) != (((uintptr_t)recMemBase + RECMEM_SIZE - 1) >> 28)) {
		SysPrintf("mipsrec: code buffer %p crosses a 256MB boundary\n", recMemBase);
		return -1;
	}

	// The code buffer lives in .bss, which the kernel maps without execute
	//  permission: that only matters on CPUs with execute-inhibit (MIPS
	//  RIXI), but then every block would fault. Ask for it explicitly.
	{
		uintptr_t pg = (uintptr_t)sysconf(_SC_PAGESIZE);
		uintptr_t start = (uintptr_t)recMemBase & ~(pg - 1);
		uintptr_t end = ((uintptr_t)recMemBase + RECMEM_SIZE + pg - 1) & ~(pg - 1);
		if (mprotect((void*)start, end - start, PROT_READ|PROT_WRITE|PROT_EXEC) < 0)
			perror("mipsrec: mprotect(PROT_EXEC) of the code buffer");
	}

	veneer_base = (uint32_t *)(recMemBase + RECMEM_SIZE - RECMEM_VENEER_BYTES);

	{
		const char *e = getenv("MIPSREC_MEM_LIMIT");  /* testing: KB of code */
		rec_mem_limit = RECMEM_SIZE_MAX;
		if (e && atoi(e) > 0 && (uint32_t)atoi(e) * 1024 < RECMEM_SIZE_MAX)
			rec_mem_limit = (uint32_t)atoi(e) * 1024;
		e = getenv("MIPSREC_LOOP");
		rec_loop_on = !(e && e[0] == '0');
		e = getenv("MIPSREC_CHAIN");
		rec_chain_on = rec_loop_on && !(e && e[0] == '0');
		rec_chain_patch_on = rec_chain_on && !(e && e[0] == '1');
		e = getenv("MIPSREC_CHAIN_KINDS");
		if (e)
			rec_chain_kinds = strtoul(e, NULL, 0);
		e = getenv("MIPSREC_DUMP");
		if (e && sscanf(e, "%x,%x", &rec_dump_lo, &rec_dump_hi) != 2)
			rec_dump_hi = 0;
		e = getenv("MIPSREC_TRACE");
		rec_trace_every = (e && e[0] == '1') ? 33868800 : 0;
	}
	memset(veneer_target, 0, sizeof(veneer_target));
	veneer_count = 0;

	// The tables recRAM and recROM hold block code pointers for all valid PC
	//  values for a PS1 program, after masking away banking and/or mirroring.
	//  They are mapped/mirrored at a fixed address (REC_RAM_VADDR) when
	//  possible, which offloads the masking onto the host's TLB.
#ifdef USE_VIRTUAL_RECRAM_MAPPING
	if (!rec_mem_mapped && !recRAM && !recROM) {
		if (rec_mmap_rec_mem() >= 0) {
			rec_mem_mapped = 1;
			recRAM = (int8_t*)REC_RAM_VADDR;
			recROM = (int8_t*)REC_ROM_VADDR;
		}
	}
#endif

	if (!rec_mem_mapped && !recRAM) {
		recRAM = (int8_t*)malloc(REC_RAM_SIZE);
		recROM = (int8_t*)malloc(REC_ROM_SIZE);
		SysPrintf("mipsrec: using slower non-virtual block ptr lookups\n");
	}

	if (recRAM == NULL || recROM == NULL) {
		SysPrintf("mipsrec: error allocating memory\n");
		return -1;
	}

	recReset();

	for (int i = 0; i < 0x80; i++)
		psxRecLUT[i + 0x0000] = (uintptr_t)recRAM + (((i & 0x1f) << 16) * (REC_RAM_PTR_SIZE/4));

	memcpy(&psxRecLUT[0x8000], psxRecLUT, 0x80 * sizeof(psxRecLUT[0]));
	memcpy(&psxRecLUT[0xa000], psxRecLUT, 0x80 * sizeof(psxRecLUT[0]));

	for (int i = 0; i < 0x08; i++) {
		psxRecLUT[i + 0x1fc0] = (uintptr_t)recROM + ((i << 16) * (REC_RAM_PTR_SIZE/4));
		psxRecLUT[i + 0x9fc0] = psxRecLUT[i + 0x1fc0];
		psxRecLUT[i + 0xbfc0] = psxRecLUT[i + 0x1fc0];
	}

	// PS1 memory is set up by psxMemInit() (psxmem.c), which maps it at the
	//  fixed address the emitted code expects when it can.
	psx_mem_mapped = rec_psx_mem_is_mapped();
	if (!psx_mem_mapped)
		SysPrintf("mipsrec: emitting slower non-virtual mem access code\n");

	SysPrintf("mipsrec: code buffer %p, psx mem %s, block tables %s\n", recMemBase,
		psx_mem_mapped ? "mapped" : "not mapped", rec_mem_mapped ? "mapped" : "not mapped");
	return 0;
}


static void recShutdown()
{
	REC_LOG("Shutting down\n");
	SysPrintf("mipsrec: %u blocks compiled, %u interpreted, %u code buffer resets\n",
		rec_stat_compiled, rec_stat_interpreted, rec_stat_resets);

	// PS1 memory belongs to psxmem.c
	if (rec_mem_mapped) {
		rec_munmap_rec_mem();
	} else {
		free(recRAM);
		free(recROM);
	}
	recRAM = recROM = NULL;
	rec_mem_mapped = 0;
	psx_mem_mapped = 0;
}


/*
 * ---------------------------------------------------------------------------
 *  PCSX-ReARMed glue
 * ---------------------------------------------------------------------------
 *
 * Blocks are run one at a time from C through rec_run_block() (rec_entry.S).
 * PCSX4ALL's inline-asm dispatch loops and direct block-return jumps are not
 * used: they need a non-PIC executable, and a libretro core is a shared
 * library.
 */

/* ReARMed expects the dynarec to provide these (see lightrec/plugin.c). */
psxRegisters psxRegs;
Rcnt rcnts[4];

uint64_t rec_run_block(void *code, void *regs, uint32_t pc);
#ifdef REC_LOOP_STATS
int rec_run_loop(psxRegisters *regs, uint32_t *stats);
static uint32_t rec_loop_stats[2];	/* blocks run in the loop, self-loops */
#define rec_run_loop(r_) rec_run_loop(r_, rec_loop_stats)
#else
int rec_run_loop(psxRegisters *regs);
#endif

static uint32_t rec_depth;          /* nested block execution (HLE softcalls) */
static uint8_t  rec_reset_pending;  /* code buffer full while nested */

static inline int rec_pc_ok(uint32_t pc)
{
	/* RAM (8MB with mirrors) or BIOS ROM, in any segment */
	return (pc & 0x0f800000) == 0 || (pc & 0x0ff80000) == 0x0fc00000;
}

static inline uintptr_t *rec_block_ptr(uint32_t pc)
{
	if (rec_mem_mapped)
		return (uintptr_t *)PC_REC_MMAP(pc);
	return (uintptr_t *)PC_REC(pc);
}

/* Run whatever is at psxRegs.pc with the interpreter, up to and including
 *  the next branch and its delay slot, then flush its delayed loads so the
 *  recompiler finds all registers settled. AFTER_LOAD first: the interpreter
 *  keeps its own idea of which coprocessors are usable (setupCop), which
 *  only its own MTC0 updates; without this, a block with GTE instructions
 *  interpreted after recompiled code enabled the GTE raises a bogus
 *  coprocessor-unusable exception (Crash Bandicoot 3 at boot, Tekken 3
 *  loading a fight). new_dynarec does the same before interpreting. */
static void rec_int_sync(void);
static uint32_t rec_int_cu;

static void rec_interpret_block(psxRegisters *regs)
{
	rec_stat_interpreted++;
	rec_int_sync();
	psxInt.ExecuteBlock(regs, EXEC_CALLER_OTHER);
	psxInt.Notify(R3000ACPU_NOTIFY_BEFORE_SAVE, NULL);
	/* an MTC0 it ran set the table up for the SR it wrote */
	rec_int_cu = regs->CP0.n.SR & 0xf0000000;
}

static void rec_exec_one(psxRegisters *regs)
{
	const uint32_t pc = regs->pc;

	if (unlikely(!rec_pc_ok(pc))) {
		rec_interpret_block(regs);
		return;
	}

	uintptr_t *p = rec_block_ptr(pc);
	if (*p == 0) {
		uintptr_t used = (uintptr_t)recMem - (uintptr_t)recMemBase;
		if (unlikely(used >= rec_mem_limit)) {
			if (rec_depth <= 1) {
				/* No block is running: start the code buffer over */
				recReset();
			} else {
				/* A block is on the stack (an HLE softcall): its code
				 *  must stay. Reset once back at the top level, and
				 *  compile into the slack until then. */
				rec_reset_pending = 1;
				if (used >= RECMEM_SIZE_NESTED) {
					rec_interpret_block(regs);
					return;
				}
			}
		}
		recRecompile();
		rec_stat_compiled++;
	}

	uint64_t r = rec_run_block((void *)*p, regs, pc);
	regs->pc = (uint32_t)r;
	regs->cycle += (uint32_t)(r >> 32);
}

static inline void rec_after_block(psxRegisters *regs)
{
	if (unlikely(regs->biosFuncsHooked) &&
	    ((regs->pc & ~0xa0000010) == 0xa0 || (regs->pc & ~0xa0000000) == 0xc0))
		psxBiosJumpTest(regs);
	if (unlikely(regs->pc == regs->biosBranchCheck))
		psxBiosCheckBranch();
	if (unlikely(regs->biosBranchCheck != rec_chain_bbc)) {
		/* chained exits were compiled for the old value */
		rec_chain_bbc = regs->biosBranchCheck;
		if (rec_chain_on)
			rec_reset_pending = 1;
	}
	if (unlikely(rec_reset_pending) && rec_depth == 1)
		recReset();
}

/* Blocks run one after another in rec_run_loop() (rec_entry.S), which
 *  comes back here when C is needed: an event is due, stop is set, a block
 *  must be compiled or interpreted, or an HLE BIOS hook or branch check
 *  needs rec_after_block(). Each block is still preceded by the event and
 *  stop checks and followed by rec_after_block()'s, as in the loop below.
 *  (recExecuteBlock() runs one block at a time: HLE softcalls rely on it.) */
static void recExecute(psxRegisters *regs)
{
	const int loop = rec_loop_on && rec_mem_mapped;

	rec_depth++;
	for (;;) {
		if ((int32_t)(regs->cycle - regs->next_interupt) >= 0) {
			gen_interupt(&regs->CP0);
		}
		if (regs->stop)
			break;
		if (unlikely(rec_trace_every) && (int32_t)(regs->cycle - rec_trace_next) >= 0) {
			rec_trace_next = regs->cycle + rec_trace_every;
			fprintf(stderr, "[mipsrec] cyc=%u pc=%08x ra=%08x sp=%08x SR=%08x Cause=%08x "
				"EPC=%08x istat=%04x imask=%04x next=%u comp=%u interp=%u resets=%u jrds=%u/%u\n",
				regs->cycle, regs->pc, regs->GPR.n.ra, regs->GPR.n.sp,
				regs->CP0.n.SR, regs->CP0.n.Cause, regs->CP0.n.EPC,
				psxHu32(0x1070) & 0xffff, psxHu32(0x1074) & 0xffff,
				regs->next_interupt - regs->cycle, rec_stat_compiled,
				rec_stat_interpreted, rec_stat_resets, rec_stat_jr_ds_fast,
				rec_stat_jr_ds_step);
			if (rec_chain_on)
				fprintf(stderr, "[mipsrec] chain exits direct=%u indirect=%u patched=%u\n",
					rec_stat_chain_direct, rec_stat_chain_indirect,
					rec_stat_chain_patched);
#ifdef REC_LOOP_STATS
			fprintf(stderr, "[mipsrec] loop blocks=%u self=%u\n",
				rec_loop_stats[0], rec_loop_stats[1]);
#endif
		}
		if (!loop || !rec_run_loop(regs))
			rec_exec_one(regs);
		rec_after_block(regs);
	}
	rec_depth--;
}

static void recExecuteBlock(psxRegisters *regs, enum blockExecCaller caller)
{
	rec_depth++;
	if ((int32_t)(regs->cycle - regs->next_interupt) >= 0)
		gen_interupt(&regs->CP0);
	if (!(caller == EXEC_CALLER_HLE && regs->cpuInRecursion && psxBiosSoftcallEnded())) {
		rec_exec_one(regs);
		rec_after_block(regs);
	}
	rec_depth--;
}

/* Called from emitted code (via a veneer) for MTC0 to the Status register. */
void rec_mtc0_status(uint32_t val)
{
	if ((psxRegs.CP0.n.SR ^ val) & (1u << 16))
		psxMemOnIsolate((val >> 16) & 1);
	psxRegs.CP0.n.SR = val;
	/* Interrupts possibly enabled: have the dispatcher check right away. */
	if ((val & 0x401) == 0x401)
		psxRegs.next_interupt = psxRegs.cycle;
}

/* Called from emitted code after RFE, which can re-enable interrupts. */
void rec_force_event_check(void)
{
	psxRegs.next_interupt = psxRegs.cycle;
}

/* Called from emitted code for a JR/JALR whose delay slot loads the jump
 *  register (or similar load-delay cases). 'pc' is the address of the
 *  jump's delay slot; the jump itself is interpreted. Returns the new PC. */
uint32_t rec_interpret_jump(uint32_t pc)
{
	psxRegs.pc = pc - 4;
	rec_interpret_block(&psxRegs);
	return psxRegs.pc;
}

/* Might 'code' read or write GPR 'r'? Errs towards yes: past the formats
 *  below, it compares every register field. */
static int rec_insn_uses_gpr(uint32_t code, uint32_t r)
{
	const uint32_t op = code >> 26;
	const uint32_t rs = (code >> 21) & 0x1f, rt = (code >> 16) & 0x1f;

	if (r == 0)
		return 0;
	switch (op) {
	case 0x02:		/* J */
		return 0;
	case 0x03:		/* JAL */
		return r == 31;
	case 0x01:		/* BLTZ/BGEZ(AL) */
		return rs == r || ((code & (0x10 << 16)) && r == 31);
	case 0x10:		/* COP0 */
	case 0x12:		/* COP2 */
		if (code & (1u << 25))
			return 0;	/* RFE, a GTE command: no GPR */
		return rt == r;		/* MFCz/CFCz/MTCz/CTCz */
	case 0x32:		/* LWC2 */
	case 0x3a:		/* SWC2 */
		return rs == r;
	}
	return rs == r || rt == r || ((code >> 11) & 0x1f) == r;
}

/* The CU bits of SR the interpreter's coprocessor table was last set up
 *  for (psxInt.Notify(AFTER_LOAD) does that; so does its own MTC0). */
static uint32_t rec_int_cu = ~0u;

static void rec_int_sync(void)
{
	psxInt.Notify(R3000ACPU_NOTIFY_AFTER_LOAD, NULL);
	rec_int_cu = psxRegs.CP0.n.SR & 0xf0000000;
}

/* Called from emitted code for a JR whose delay slot holds a load: 'pc' is
 *  the delay slot, 'target' the jump target (read before the delay slot
 *  ran). Do the load here. Its value arrives one instruction late, which
 *  only matters when the instruction at the target uses that register:
 *  when it doesn't (a function epilogue's 'jr ra; lw s0,..(sp)', mostly),
 *  write it straight away; when it does, give it to the interpreter as a
 *  pending load and have it step through the target until it lands.
 *  Anything unusual goes to the interpreter whole. Returns the new PC. */
uint32_t rec_jr_ds_load(uint32_t pc, uint32_t target)
{
	const uint32_t code = OPCODE_AT(pc);
	const uint32_t op = code >> 26;
	const uint32_t rt = (code >> 16) & 0x1f;
	const uint32_t addr = psxRegs.GPR.r[(code >> 21) & 0x1f] + (int16_t)code;
	uint32_t val;

	/* LB LH LW LBU LHU only (LWL/LWR merge with the old value) */
	if (op < 0x20 || op > 0x25 || op == 0x22)
		goto interp;
	if ((target & 3) || !rec_pc_ok(target))
		goto interp;
	/* data breakpoints armed: the interpreter checks them */
	if ((psxRegs.CP0.n.DCIC & 0x06800000) == 0x06800000)
		goto interp;
	switch (op) {
	case 0x20: val = (int8_t)rec_mem_read8(addr); break;
	case 0x24: val = rec_mem_read8(addr); break;
	case 0x21:
		if (addr & 1)
			goto interp;
		val = (int16_t)rec_mem_read16(addr);
		break;
	case 0x25:
		if (addr & 1)
			goto interp;
		val = rec_mem_read16(addr);
		break;
	default: /* 0x23 */
		if (addr & 3)
			goto interp;
		val = rec_mem_read32(addr);
		break;
	}
	if (rec_insn_uses_gpr(OPCODE_AT(target), rt)) {
		/* the interpreter's coprocessor table must match SR (its
		 * load-delay state is clear whenever recompiled code runs);
		 * then the load as doLoad() leaves it */
		if ((psxRegs.CP0.n.SR & 0xf0000000) != rec_int_cu)
			rec_int_sync();
		psxRegs.dloadReg[psxRegs.dloadSel ^ 1] = rt;
		psxRegs.dloadVal[psxRegs.dloadSel ^ 1] = val;
		psxRegs.pc = target;
		execI(&psxRegs);	/* steps until no load is pending */
		rec_int_cu = psxRegs.CP0.n.SR & 0xf0000000;
		rec_stat_jr_ds_step++;
		return psxRegs.pc;
	}
	if (rt)
		psxRegs.GPR.r[rt] = val;
	rec_stat_jr_ds_fast++;
	return target;
interp:
	return rec_interpret_jump(pc);
}


/* Invalidate 'Size' code block pointers at word-aligned PS1 address 'Addr'. */
static void recClear(uint32_t Addr, uint32_t Size)
{
	const uint32_t masked_ram_addr = Addr & 0x1ffffc;

	if (Size == 0)
		return;
	if (Size >= 0x200000/4 || masked_ram_addr + Size*4 > 0x200000) {
		if (Size >= 0x200000/4) {
			Addr = 0;
			Size = 0x200000/4;
		} else {
			Size = (0x200000 - masked_ram_addr) / 4;
		}
	}

	// Check if the page(s) of PS1 RAM that 'Addr','Size' target contain the
	//  start of any blocks. If not, invalidation would have no effect and is
	//  skipped. This eliminates 99% of large unnecessary invalidations that
	//  occur when many games stream CD data in-game.
	uint32_t page = (Addr & 0x1ffffc)/4096;
	uint32_t end_page = (((Addr & 0x1ffffc) + (Size-1)*4)/4096) + 1;
	uint8_t has_code = 0;
	do {
		uint32_t pflag = 1 << (page & 7);  // Each byte in code_pages[] represents 8 pages
		has_code = code_pages[page/8] & pflag;
	} while ((++page != end_page) && !has_code);

	// NOTE: If PS1 mem is mapped/mirrored, make PC_REC_MMAP use the same virtual
	//       mirror region the game is already using, reducing TLB pressure.
	uintptr_t dst_base = !rec_mem_mapped ? (uintptr_t)recRAM : (uintptr_t)PC_REC_MMAP(Addr & ~0x1fffff);

	if (has_code) {
		void *dst = (void*)(dst_base + ((Addr & 0x1ffffc) * REC_RAM_PTR_SIZE/4));
		memset(dst, 0, Size*REC_RAM_PTR_SIZE);
	}
}


/* Lower 64KB of RAM is backed up while the cache is isolated: emitted stores
 *  go straight to RAM (no isolation check), and the BIOS cache flush writes
 *  zeroes there. Restored when the cache is unisolated. */
static uint8_t *isolate_backup;
static uint8_t  isolated;

static void recNotify(enum R3000Anote note, void *data)
{
	switch (note)
	{
		case R3000ACPU_NOTIFY_CACHE_ISOLATED:
			if (!isolated) {
				if (!isolate_backup)
					isolate_backup = malloc(0x10000);
				if (isolate_backup)
					memcpy(isolate_backup, psxRegs.ptrs.psxM, 0x10000);
				isolated = 1;
			}
			break;
		case R3000ACPU_NOTIFY_CACHE_UNISOLATED:
			if (isolated) {
				if (isolate_backup)
					memcpy(psxRegs.ptrs.psxM, isolate_backup, 0x10000);
				isolated = 0;
			}
			/* New code may have been loaded: flush everything. */
			recClear(0, 0x200000/4);
			break;
		case R3000ACPU_NOTIFY_BEFORE_SAVE:
			/* Registers live in psxRegs between blocks: nothing to sync. */
			break;
		case R3000ACPU_NOTIFY_AFTER_LOAD:
		case R3000ACPU_NOTIFY_AFTER_LOAD_STATE:
			rec_int_cu = ~0u;	/* resync the interpreter before using it */
			/* non-null 'data': HLE softcall sync only, RAM unchanged */
			if (data == NULL) {
				isolated = 0;
				recClear(0, 0x200000/4);
			}
			break;
		default:
			break;
	}
}


static void recReset()
{
	rec_stat_resets++;
	memset(code_pages, 0, sizeof(code_pages));
	memset(recRAM, 0, REC_RAM_SIZE);
	memset(recROM, 0, REC_ROM_SIZE);

	recMem = (uint32_t*)recMemBase;
	rec_reset_pending = 0;
	rec_chain_reset();

	regReset();

	// Set default recompilation options and any per-game options
	rec_set_options();
}

static void recCpuReset(void)
{
	recReset();
	isolated = 0;
	psxInt.Reset();
}

static void recApplyConfig(void)
{
	uint32_t mult = Config.cycle_multiplier_override &&
		Config.cycle_multiplier == CYCLE_MULT_DEFAULT
		? Config.cycle_multiplier_override : Config.cycle_multiplier;
	uint32_t new_mult = mult * 256 / 100;

	if (new_mult == 0)
		new_mult = 0x200;
	if (new_mult != cycle_multiplier) {
		cycle_multiplier = new_mult;
		/* Cycle counts are baked into emitted code */
		if (recRAM && rec_depth == 0)
			recReset();
		else
			rec_reset_pending = 1;
	}
	intApplyConfig();
	rec_int_cu = ~0u;	/* it set the coprocessor table up again */
}

static void recCpuShutdown(void)
{
	recShutdown();
}

R3000Acpu psxRec =
{
	recInit,
	recCpuReset,
	recExecute,
	recExecuteBlock,
	recClear,
	recNotify,
	recApplyConfig,
	recCpuShutdown
};
