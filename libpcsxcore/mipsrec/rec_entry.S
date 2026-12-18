/*
 * Block entry trampoline for the MIPS recompiler in PCSX-ReARMed.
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

/*
 * uint64_t rec_run_block(void *code, void *regs, uint32_t pc)
 *
 * Runs one recompiled block. Written in assembly (not inline asm in C) so
 * it works the same in a position-independent shared library, where C
 * code keeps $gp live and cannot name a label's address directly.
 *
 * What a block expects on entry (see recompiler.c, mips_codegen.h):
 *   $fp      = &psxRegs
 *   $v0      = psxRegs.pc
 *   $ra      = return address, also stored at 16($sp)
 *   0($sp)   = 16 free bytes for the C functions the block calls
 * A block keeps the PS1 registers it caches in $s0-$s7, uses the temporary
 * registers freely, and returns with
 *   $v0      = new psxRegs.pc
 *   $v1      = cycles to add to psxRegs.cycle
 * which, little-endian o32, is exactly a uint64_t return: low word new pc,
 * high word cycles. The caller stores both.
 */

	.text
	.set	push
	.set	noreorder
	.set	nomacro
	.set	noat

	.globl	rec_run_block
	.type	rec_run_block, @function
	.ent	rec_run_block
rec_run_block:
	addiu	$sp, $sp, -64
	sw	$ra, 60($sp)
	sw	$fp, 56($sp)
	sw	$s7, 52($sp)
	sw	$s6, 48($sp)
	sw	$s5, 44($sp)
	sw	$s4, 40($sp)
	sw	$s3, 36($sp)
	sw	$s2, 32($sp)
	sw	$s1, 28($sp)
	sw	$s0, 24($sp)
	sw	$gp, 20($sp)

	move	$fp, $a1		# $fp = &psxRegs
	bal	1f			# $ra = address of the 'lw $gp' below
	move	$v0, $a2		# <BD> $v0 = pc

	# Blocks return here.
	lw	$gp, 20($sp)
	lw	$s0, 24($sp)
	lw	$s1, 28($sp)
	lw	$s2, 32($sp)
	lw	$s3, 36($sp)
	lw	$s4, 40($sp)
	lw	$s5, 44($sp)
	lw	$s6, 48($sp)
	lw	$s7, 52($sp)
	lw	$fp, 56($sp)
	lw	$ra, 60($sp)
	jr	$ra
	addiu	$sp, $sp, 64		# <BD>

1:
	sw	$ra, 16($sp)		# blocks reload their return address here
	jr	$a0
	nop				# <BD>

	.end	rec_run_block
	.size	rec_run_block, .-rec_run_block

/*
 * int rec_run_loop(psxRegisters *regs)
 *
 * Runs recompiled blocks one after another from regs->pc, without coming
 * back to C between them, for as long as nothing needs C. It checks what
 * recExecute() checks around every block, in the same order:
 *   after a block: an HLE BIOS hook at the new pc (biosFuncsHooked set and
 *     pc at A0h/B0h/C0h), or pc == biosBranchCheck, ends the loop, so that
 *     rec_after_block() runs for that pc;
 *   before a block: an event due (cycle - next_interupt >= 0) or stop set
 *     ends it; so does a pc outside RAM and ROM, or one whose block isn't
 *     compiled yet.
 * Returns 0 if it ran no block (the caller then compiles or interprets the
 * block at regs->pc), 1 otherwise. regs->pc and regs->cycle are up to date
 * on return. The caller has just checked for events and stop.
 *
 * Needs the code pointer tables mapped at REC_RAM_VADDR (rec_mem_mapped):
 * the block for pc is *(REC_RAM_VADDR | (pc & 0xffffff)).
 *
 * Blocks are entered with jalr from one place, so $ra (and 16($sp), for
 * blocks that call C and reload it) is block_return, and the CPU's return
 * prediction gets their closing 'jr $ra' right.
 */
#include "rec_offsets.h"

/* $t0 = code for the block at pc $v0, or branch to 'fail' */
.macro	LOOKUP fail
	lui	$t0, 0x0f80
	and	$t0, $v0, $t0
	beqz	$t0, 7f			# RAM, any segment
	lui	$t2, RO_REC_RAM_VADDR_HI	# <BD>
	lui	$t0, 0x0ff8
	and	$t0, $v0, $t0
	lui	$t1, 0x0fc0
	bne	$t0, $t1, \fail		# not BIOS ROM either
	nop				# <BD>
7:	ins	$t2, $v0, 0, 24
	lw	$t0, 0($t2)
	beqz	$t0, \fail		# not compiled
	nop				# <BD>
.endm

	.globl	rec_run_loop
	.type	rec_run_loop, @function
	.ent	rec_run_loop
rec_run_loop:
	addiu	$sp, $sp, -80
	sw	$ra, 60($sp)
#ifdef REC_LOOP_STATS
	sw	$a1, 76($sp)		# uint32_t stats[2]: blocks, self-loops
	sw	$zero, 64($sp)
	sw	$zero, 68($sp)
	sw	$zero, 72($sp)
#endif
	sw	$fp, 56($sp)
	sw	$s7, 52($sp)
	sw	$s6, 48($sp)
	sw	$s5, 44($sp)
	sw	$s4, 40($sp)
	sw	$s3, 36($sp)
	sw	$s2, 32($sp)
	sw	$s1, 28($sp)
	sw	$s0, 24($sp)
	sw	$gp, 20($sp)

	move	$fp, $a0		# $fp = &psxRegs
	bal	1f
	lw	$v0, RO_PC($fp)		# <BD> $v0 = pc
1:	addiu	$t0, $ra, block_return - 1b
	sw	$t0, 16($sp)		# blocks reload their return address here

	LOOKUP	exit0
	b	run
	nop				# <BD>

	# a block returned: $v0 = new pc, $v1 = cycles, $t3 = regs->cycle
after_block:
#ifdef REC_LOOP_STATS
	lw	$t8, 64($sp)		# pc of the last block
	lw	$t9, 68($sp)
	addiu	$t9, $t9, 1
	sw	$t9, 68($sp)
	bne	$t8, $v0, 2f
	sw	$v0, 64($sp)		# <BD>
	lw	$t9, 72($sp)
	addiu	$t9, $t9, 1
	sw	$t9, 72($sp)
2:
#endif
	lw	$t4, RO_NEXT_INTERUPT($fp)
	lbu	$t5, RO_BIOS_FUNCS_HOOKED($fp)
	lw	$t6, RO_BIOS_BRANCH_CHECK($fp)
	addu	$t3, $t3, $v1
	sw	$t3, RO_CYCLE($fp)
	sw	$v0, RO_PC($fp)
	bnez	$t5, hooks
	subu	$t4, $t3, $t4		# <BD> >= 0: an event is due
hooks_done:
	beq	$v0, $t6, exit1		# pc == biosBranchCheck
	lbu	$t7, RO_STOP($fp)	# <BD>
	bgez	$t4, exit1
	nop				# <BD>
	bnez	$t7, exit1
	nop				# <BD>
	LOOKUP	exit1
run:
	jalr	$t0
	nop				# <BD>
block_return:
	b	after_block
	lw	$t3, RO_CYCLE($fp)	# <BD>

	# biosFuncsHooked: stop at (pc & ~0xa0000010) == 0xa0 (A0h and B0h)
	#  or (pc & ~0xa0000000) == 0xc0, as rec_after_block() tests
hooks:
	lui	$t0, 0x5fff
	ori	$t0, $t0, 0xffef
	and	$t0, $v0, $t0
	addiu	$t1, $zero, 0xa0
	beq	$t0, $t1, exit1
	lui	$t0, 0x5fff		# <BD>
	ori	$t0, $t0, 0xffff
	and	$t0, $v0, $t0
	addiu	$t1, $zero, 0xc0
	beq	$t0, $t1, exit1
	nop				# <BD>
	b	hooks_done
	nop				# <BD>

exit0:
	b	exit
	move	$v0, $zero		# <BD>
exit1:
	addiu	$v0, $zero, 1
exit:
#ifdef REC_LOOP_STATS
	lw	$t9, 76($sp)
	lw	$t8, 0($t9)
	lw	$t7, 68($sp)
	addu	$t8, $t8, $t7
	sw	$t8, 0($t9)
	lw	$t8, 4($t9)
	lw	$t7, 72($sp)
	addu	$t8, $t8, $t7
	sw	$t8, 4($t9)
#endif
	lw	$gp, 20($sp)
	lw	$s0, 24($sp)
	lw	$s1, 28($sp)
	lw	$s2, 32($sp)
	lw	$s3, 36($sp)
	lw	$s4, 40($sp)
	lw	$s5, 44($sp)
	lw	$s6, 48($sp)
	lw	$s7, 52($sp)
	lw	$fp, 56($sp)
	lw	$ra, 60($sp)
	jr	$ra
	addiu	$sp, $sp, 80		# <BD>

	.end	rec_run_loop
	.size	rec_run_loop, .-rec_run_loop
	.set	pop

	.section .note.GNU-stack,"",%progbits
