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
	.set	pop

	.section .note.GNU-stack,"",%progbits
