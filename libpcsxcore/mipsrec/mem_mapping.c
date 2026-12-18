/*
 * Mips-to-mips recompiler for pcsx4all
 *
 * Copyright (c) 2009 Ulrich Hecht
 * Copyright (c) 2018 modified by Dmitry Smagin, Daniel Silsby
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

/* This is used for direct writes in mips recompiler, as well as mapping
 *  of PS1 PC values to block code ptrs (replaces use of psxRecLUT[]).
 *
 * PCSX-ReARMed version: PS1 memory is set up from psxMemInit() (psxmem.c)
 *  through rec_mmap_psx_mem(), which fills in psxRegs.ptrs. Shared memory
 *  comes from memfd_create() (as in lightrec/mem.c), or a POSIX shm object
 *  if that is missing.
 */

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <stdio.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include "mem_mapping.h"
#include "../psxcommon.h"
#include "../psxmem.h"
#include "../r3000a.h"

/* Fixed-address mapping that fails instead of silently replacing whatever
 *  is already mapped there (plain MAP_FIXED would). MAP_FIXED_NOREPLACE:
 *  Linux 4.17+; an older kernel takes it as a hint, so the address is
 *  checked too. */
#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif
static void* map_fixed(void* addr, size_t len, int flags, int fd)
{
	void* p = mmap(addr, len, PROT_READ|PROT_WRITE,
			flags|MAP_FIXED_NOREPLACE, fd, 0);
	if (p != MAP_FAILED && p != addr) {
		munmap(p, len);
		errno = EEXIST;
		p = MAP_FAILED;
	}
	return p;
}

static int shared_fd(const char *name, size_t size)
{
	int fd = -1;
#ifdef SYS_memfd_create
	fd = syscall(SYS_memfd_create, name, 0);
#endif
	if (fd < 0) {
		char path[64];
		snprintf(path, sizeof(path), "/%s_%d", name, (int)getpid());
		fd = shm_open(path, O_RDWR|O_CREAT|O_EXCL, S_IRUSR|S_IWUSR);
		if (fd >= 0)
			shm_unlink(path);
	}
	if (fd >= 0 && ftruncate(fd, size) < 0) {
		close(fd);
		fd = -1;
	}
	return fd;
}

static uint8_t psx_mem_mapped;
static uint8_t *psxR_alloc;

int rec_psx_mem_is_mapped(void)
{
	return psx_mem_mapped;
}

/* Map PSX RAM regions 0x0000_0000..0x007f_ffff and Expansion-ROM/HW-I/O
 *  regions 0x1f00_0000..0x1f80_ffff to a fixed virtual address region
 *  starting at PSX_MEM_VADDR (0x1000_0000), and fill in psxRegs.ptrs.
 *
 *  This allows three things for the dynarec:
 *   1.) 2MB RAM region is mirrored 4X just like on the real hardware.
 *       Games like Einhander need the mirroring, where the effective addr
 *       of a base reg + negative offset can cross into the prior region.
 *   2.) 1KB scratchpad region access can be rolled into RAM accesses.
 *   3.) Virtual addr can be generated with single LUI() and the lower
 *       28 bits of PSX effective addr can just be inserted.
 *
 *  The BIOS ROM (psxR) is not part of this region: emitted code reads it
 *   through C, and it is allocated separately here.
 */
int rec_mmap_psx_mem(void)
{
	int memfd = -1;
	unsigned maps = 0;
	void *p;

	long page_size = sysconf(_SC_PAGESIZE);
	if (page_size > 65536) {
		SysPrintf("mipsrec: page size %ld too large for PS1 memory mirroring\n", page_size);
		return -1;
	}

	memfd = shared_fd("mipsrec_psxmem", 0x200000);
	if (memfd < 0) {
		SysPrintf("mipsrec: no shared memory for PS1 RAM (%d)\n", errno);
		goto fail;
	}

	// 2MB of RAM and three mirrors, up to 0x7fffff
	for (; maps < 4; maps++) {
		p = map_fixed((void*)(uintptr_t)(PSX_MEM_VADDR + 0x200000*maps), 0x200000, MAP_SHARED, memfd);
		if (p == MAP_FAILED) {
			SysPrintf("mipsrec: mapping PS1 RAM at %p failed (%d)\n",
				(void*)(uintptr_t)(PSX_MEM_VADDR + 0x200000*maps), errno);
			goto fail;
		}
	}

	// 8MB Expansion ROM + 64KB scratchpad/HW I/O, at the same offsets as on
	//  a PS1: psxP at 0x1f00_0000, psxH at 0x1f80_0000. Only touched pages
	//  take host RAM.
	p = map_fixed((void*)(uintptr_t)(PSX_MEM_VADDR + 0x0f000000), 0x0f810000 - 0x0f000000,
			MAP_PRIVATE|MAP_ANONYMOUS, -1);
	if (p == MAP_FAILED) {
		SysPrintf("mipsrec: mapping PS1 I/O region failed (%d)\n", errno);
		goto fail;
	}

	psxR_alloc = mmap(NULL, 0x80000, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
	if (psxR_alloc == MAP_FAILED) {
		psxR_alloc = NULL;
		munmap((void*)(uintptr_t)(PSX_MEM_VADDR + 0x0f000000), 0x0f810000 - 0x0f000000);
		goto fail;
	}

	close(memfd);

	psxRegs.ptrs.psxM = (u8 *)(uintptr_t)PSX_MEM_VADDR;
	psxRegs.ptrs.psxP = (u8 *)(uintptr_t)(PSX_MEM_VADDR + 0x0f000000);
	psxRegs.ptrs.psxH = (u8 *)(uintptr_t)(PSX_MEM_VADDR + 0x0f800000);
	psxRegs.ptrs.psxR = psxR_alloc;
	psx_mem_mapped = 1;
	SysPrintf("mipsrec: PS1 memory mapped at %p\n", psxRegs.ptrs.psxM);
	return 0;

fail:
	if (maps)
		munmap((void*)(uintptr_t)PSX_MEM_VADDR, 0x200000*maps);
	if (memfd >= 0)
		close(memfd);
	psx_mem_mapped = 0;
	return -1;
}

void rec_munmap_psx_mem(void)
{
	if (!psx_mem_mapped)
		return;
	munmap((void*)(uintptr_t)PSX_MEM_VADDR, 0x800000);
	munmap((void*)(uintptr_t)(PSX_MEM_VADDR + 0x0f000000), 0x0f810000 - 0x0f000000);
	if (psxR_alloc)
		munmap(psxR_alloc, 0x80000);
	psxR_alloc = NULL;
	psxRegs.ptrs.psxM = psxRegs.ptrs.psxP = psxRegs.ptrs.psxH = psxRegs.ptrs.psxR = NULL;
	psx_mem_mapped = 0;
}


/* Map/mirror recRAM code pointer table to fixed virtual address REC_RAM_VADDR
 *  (0x2000_0000), mirrored like PS1 RAM, and recROM at REC_ROM_VADDR, which
 *  matches where the ROM lies in PS1 address space (lower 24 bits).
 */
int rec_mmap_rec_mem(void)
{
	int memfd;
	unsigned maps = 0;
	void *p;

	long page_size = sysconf(_SC_PAGESIZE);
	if (page_size > 524288)
		return -1;

	memfd = shared_fd("mipsrec_recram", REC_RAM_SIZE);
	if (memfd < 0)
		return -1;

	for (; maps < 4; maps++) {
		p = map_fixed((void*)(uintptr_t)(REC_RAM_VADDR + REC_RAM_SIZE*maps), REC_RAM_SIZE, MAP_SHARED, memfd);
		if (p == MAP_FAILED) {
			SysPrintf("mipsrec: mapping block table at %p failed (%d)\n",
				(void*)(uintptr_t)(REC_RAM_VADDR + REC_RAM_SIZE*maps), errno);
			goto fail;
		}
	}

	p = map_fixed((void*)(uintptr_t)REC_ROM_VADDR, REC_ROM_SIZE, MAP_PRIVATE|MAP_ANONYMOUS, -1);
	if (p == MAP_FAILED)
		goto fail;

	close(memfd);
	return 0;

fail:
	if (maps)
		munmap((void*)(uintptr_t)REC_RAM_VADDR, REC_RAM_SIZE*maps);
	close(memfd);
	return -1;
}

void rec_munmap_rec_mem(void)
{
	munmap((void*)(uintptr_t)REC_RAM_VADDR, REC_RAM_SIZE*4);
	munmap((void*)(uintptr_t)REC_ROM_VADDR, REC_ROM_SIZE);
}
