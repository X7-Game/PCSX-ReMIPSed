/*
 * rec_compat.h: names the MIPS recompiler (from PCSX4ALL) expects, for
 *  building it inside PCSX-ReARMed (the PCSX-ReMIPSed core).
 *
 * The instruction field macros are PCSX4ALL's (r3000a.h, GPLv2 or later).
 */

#ifndef REC_COMPAT_H
#define REC_COMPAT_H

#include "../psxcommon.h"
#include "../r3000a.h"
#include "../psxmem.h"

/* Instruction fields (PCSX4ALL r3000a.h) */
#define _PC_       psxRegs.pc
#define _fOp_(code)	((code >> 26)       )
#define _fFunct_(code)	((code      ) & 0x3F)
#define _fRd_(code)	((code >> 11) & 0x1F)
#define _fRt_(code)	((code >> 16) & 0x1F)
#define _fRs_(code)	((code >> 21) & 0x1F)
#define _fSa_(code)	((code >>  6) & 0x1F)
#define _fIm_(code)	((uint16_t)code)
#define _fTarget_(code)	(code & 0x03ffffff)
#define _fImm_(code)	((int16_t)code)
#define _fImmU_(code)	(code&0xffff)
#define _Op_     _fOp_(psxRegs.code)
#define _Funct_  _fFunct_(psxRegs.code)
#define _Rd_     _fRd_(psxRegs.code)
#define _Rt_     _fRt_(psxRegs.code)
#define _Rs_     _fRs_(psxRegs.code)
#define _Sa_     _fSa_(psxRegs.code)
#define _Im_     _fIm_(psxRegs.code)
#define _Target_ _fTarget_(psxRegs.code)
#define _Imm_	 _fImm_(psxRegs.code)
#define _ImmU_	 _fImmU_(psxRegs.code)


#endif /* REC_COMPAT_H */
