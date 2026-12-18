/*
 * psxRegisters offsets and the code pointer table address, for rec_entry.S.
 * recompiler.c checks them against the C definitions at compile time.
 *
 * Copyright (c) 2026 X7 Game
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
 */

#ifndef REC_OFFSETS_H
#define REC_OFFSETS_H

#define RO_PC                520   /* psxRegisters.pc */
#define RO_CYCLE             528   /* psxRegisters.cycle */
#define RO_NEXT_INTERUPT     784   /* psxRegisters.next_interupt */
#define RO_STOP              812   /* psxRegisters.stop (u8) */
#define RO_BIOS_FUNCS_HOOKED 818   /* psxRegisters.biosFuncsHooked (u8) */
#define RO_BIOS_BRANCH_CHECK 828   /* psxRegisters.biosBranchCheck */

/* upper half of REC_RAM_VADDR (mem_mapping.h); its lower 24 bits are 0 */
#define RO_REC_RAM_VADDR_HI  0x2000

#endif
