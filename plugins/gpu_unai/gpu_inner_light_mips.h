#ifndef _OP_LIGHT_MIPS_H_
#define _OP_LIGHT_MIPS_H_

////////////////////////////////////////////////////////////////////////////////
// Texture lighting for MIPS32r2 with the DSP ASE r2 (-mdspr2), little-endian.
//
// The same LightLUT lookups as gpuLightingTXTGeneric() and
// gpuLightingTXTGouraudGeneric() in gpu_inner_light.h, with the bit-field
// instructions ext/ins and the DSP ASE's indexed byte load lbux. Each index
// is texel component << 5 | light component, and LightLUT entries are at
// most 31, so 'ins' puts the three results together as the shifts and ORs
// do. Results are the same, bit for bit. On the R36SX (MIPS 74Kc) this took
// the Gouraud lookup from 22 instructions to 13 and was worth about 3% in
// PCSX4ALL's gpu_unai.
////////////////////////////////////////////////////////////////////////////////

GPU_INLINE uint_fast16_t gpuLightingTXTMIPS(uint_fast16_t uSrc, u32 bgr0888)
{
	// The light is the same for the whole polygon, so its part of each index
	// goes into the table addresses, which the compiler can compute outside
	// the span loop. bgr0888's top byte (pad8) is always 0, so b5 < 32 and
	// adding it gives the same index as ORing it.
	const u8 *lr = gpu_unai.LightLUT + ((bgr0888 >>  3) & 0x1f);
	const u8 *lg = gpu_unai.LightLUT + ((bgr0888 >> 11) & 0x1f);
	const u8 *lb = gpu_unai.LightLUT +  (bgr0888 >> 19);
	u32 r, g, b;
	asm("sll   %[r], %[src], 5      \n"
	    "andi  %[g], %[src], 0x3e0  \n"
	    "srl   %[b], %[src], 5      \n"
	    "andi  %[r], %[r], 0x3e0    \n"
	    "andi  %[b], %[b], 0x3e0    \n"
	    "lbux  %[r], %[r](%[lr])    \n"
	    "lbux  %[g], %[g](%[lg])    \n"
	    "lbux  %[b], %[b](%[lb])    \n"
	    "ins   %[r], %[g], 5, 5     \n"
	    "ins   %[r], %[b], 10, 5    \n"
	    : [r] "=&r" (r), [g] "=&r" (g), [b] "=&r" (b)
	    : [src] "r" ((u32)uSrc), [lr] "r" (lr), [lg] "r" (lg), [lb] "r" (lb),
	      "m" (*(const u8 (*)[32 * 32])gpu_unai.LightLUT));
	return r | (uSrc & 0x8000);
}

GPU_INLINE uint_fast16_t gpuLightingTXTGouraudMIPS(uint_fast16_t uSrc, gcol_t gCol)
{
	// gCol.raw32[0] holds c.r (bits 0-15) and c.g (16-31), raw32[1] c.b;
	// each light component is its top 5 bits (c >> 11)
	u32 r, g, b, t0, t1;
	asm("ext   %[r], %[lo], 11, 5   \n"
	    "ext   %[g], %[lo], 27, 5   \n"
	    "ext   %[b], %[hi], 11, 5   \n"
	    "srl   %[t0], %[src], 5     \n"
	    "srl   %[t1], %[src], 10    \n"
	    "ins   %[r], %[src], 5, 5   \n"
	    "ins   %[g], %[t0], 5, 5    \n"
	    "ins   %[b], %[t1], 5, 5    \n"
	    "lbux  %[r], %[r](%[lut])   \n"
	    "lbux  %[g], %[g](%[lut])   \n"
	    "lbux  %[b], %[b](%[lut])   \n"
	    "ins   %[r], %[g], 5, 5     \n"
	    "ins   %[r], %[b], 10, 5    \n"
	    : [r] "=&r" (r), [g] "=&r" (g), [b] "=&r" (b),
	      [t0] "=&r" (t0), [t1] "=&r" (t1)
	    : [lo] "r" (gCol.raw32[0]), [hi] "r" (gCol.raw32[1]),
	      [src] "r" ((u32)uSrc), [lut] "r" (gpu_unai.LightLUT),
	      "m" (*(const u8 (*)[32 * 32])gpu_unai.LightLUT));
	return r | (uSrc & 0x8000);
}

#define gpuLightingTXT gpuLightingTXTMIPS
#define gpuLightingTXTGouraud gpuLightingTXTGouraudMIPS

#endif  //_OP_LIGHT_MIPS_H_
