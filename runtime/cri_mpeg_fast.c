/* Native fast-path replacements for CRI Sofdec2 (CriVmpv) MPEG-1/2 video decoder kernels.
 *
 * Bayonetta 2 plays CRI USM movies through Sofdec2's software MPEG decoder (CriVmpv) running
 * single-threaded on CriManaDecodeThread. Lifted AArch64->C code for the 8x8 NEON IDCT
 * (f_7101156208, 189 NEON insns -> ~2,888 lifted scalar insns), the jump-table AC VLC loops
 * (f_7101150a9c / f_7101150ccc), the 16 motion-compensation kernels (f_710114ea54..0x710115030c),
 * and the 8x8 block store/add loops (f_710114e1bc / f_710114e4fc) exceeds the 33.3 ms frame
 * budget by ~4-5x on mobile ARM cores, causing CriMana to drop most frames.
 *
 * All 25 kernels below are invoked solely via indirect calls (call_indirect -> g_fn_hash)
 * and are overridden in hostrt.c (opt-out with B2_NO_CRI_FAST=1). Each replacement is
 * bit-exact with the original code in targets/exefs/main.elf. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifdef __aarch64__
#include <arm_neon.h>
#endif
#include "runtime.h"
#include "hostrt.h"

#define ADDR_IDCT8X8       0x7101156208ULL
#define ADDR_PUT_BLOCKS    0x710114e1bcULL
#define ADDR_ADD_BLOCKS    0x710114e4fcULL
#define ADDR_MC_PUT_8_00   0x710114ea54ULL
#define ADDR_MC_PUT_8_01   0x710114eac0ULL
#define ADDR_MC_PUT_8_10   0x710114ebb0ULL
#define ADDR_MC_PUT_8_11   0x710114ec98ULL
#define ADDR_MC_PUT_16_00  0x710114ee14ULL
#define ADDR_MC_PUT_16_01  0x710114eec0ULL
#define ADDR_MC_PUT_16_10  0x710114f074ULL
#define ADDR_MC_PUT_16_11  0x710114f21cULL
#define ADDR_MC_AVG_8_00   0x710114f3b0ULL
#define ADDR_MC_AVG_8_01   0x710114f588ULL
#define ADDR_MC_AVG_8_10   0x710114f834ULL
#define ADDR_MC_AVG_8_11   0x710114faccULL
#define ADDR_MC_AVG_16_00  0x710114fe88ULL
#define ADDR_MC_AVG_16_01  0x7101150034ULL
#define ADDR_MC_AVG_16_10  0x71011501a8ULL
#define ADDR_MC_AVG_16_11  0x710115030cULL
#define ADDR_VLC_INTRA_M1  0x71011508b0ULL
#define ADDR_VLC_INTRA_M2  0x71011509b8ULL
#define ADDR_VLC_INTER_1ST 0x7101150a9cULL
#define ADDR_VLC_AC_LOOP   0x7101150cccULL
#define ADDR_MB_INTRA      0x7101150fd0ULL
#define ADDR_MB_INTER      0x710115115cULL

/* ---------------------------------------------------------------- 8x8 NEON IDCT (f_7101156208) */
#ifdef __aarch64__
/* Exact 189-instruction AArch64 NEON 8x8 IDCT from main.elf 0x1156208..0x11564f8.
 * Pure leaf function: touches only x0, w8, v0..v7, v16..v31 (all AAPCS64 caller-saved). */
extern void cri_idct8x8_neon_asm(int16_t *block);
__asm__(
    ".text\n"
    ".p2align 4\n"
    ".hidden cri_idct8x8_neon_asm\n"
    ".globl cri_idct8x8_neon_asm\n"
    ".type cri_idct8x8_neon_asm, %function\n"
    "cri_idct8x8_neon_asm:\n"
    "ldp q6, q2, [x0]\n"
    "ldp q3, q1, [x0, #0x40]\n"
    "ext v21.16b, v2.16b, v2.16b, #0x8\n"
    "mov v18.16b, v6.16b\n"
    "ext v17.16b, v6.16b, v6.16b, #0x8\n"
    "ldp q5, q16, [x0, #0x20]\n"
    "ldp q4, q7, [x0, #0x60]\n"
    "ext v19.16b, v16.16b, v16.16b, #0x8\n"
    "ext v20.16b, v5.16b, v5.16b, #0x8\n"
    "mov w8, #0x2d41\n"
    "mov v16.d[1], v7.d[0]\n"
    "mov v18.d[1], v3.d[0]\n"
    "ext v3.16b, v3.16b, v3.16b, #0x8\n"
    "mov v2.d[1], v1.d[0]\n"
    "ext v1.16b, v1.16b, v1.16b, #0x8\n"
    "trn1 v23.4s, v2.4s, v16.4s\n"
    "mov v17.d[1], v3.d[0]\n"
    "ext v3.16b, v7.16b, v7.16b, #0x8\n"
    "mov v19.d[1], v3.d[0]\n"
    "ext v3.16b, v4.16b, v4.16b, #0x8\n"
    "mov v5.d[1], v4.d[0]\n"
    "trn1 v22.4s, v18.4s, v5.4s\n"
    "trn2 v5.4s, v18.4s, v5.4s\n"
    "trn2 v16.4s, v2.4s, v16.4s\n"
    "mov v20.d[1], v3.d[0]\n"
    "trn1 v24.4s, v17.4s, v20.4s\n"
    "mov v21.d[1], v1.d[0]\n"
    "trn2 v4.4s, v21.4s, v19.4s\n"
    "dup v0.8h, w8\n"
    "mov w8, #0x22a3\n"
    "dup v6.8h, w8\n"
    "trn2 v17.4s, v17.4s, v20.4s\n"
    "mov w8, #0x187e\n"
    "trn1 v18.4s, v21.4s, v19.4s\n"
    "trn2 v19.8h, v22.8h, v23.8h\n"
    "dup v1.8h, w8\n"
    "trn1 v20.8h, v5.8h, v16.8h\n"
    "trn2 v5.8h, v5.8h, v16.8h\n"
    "trn2 v16.8h, v24.8h, v18.8h\n"
    "trn2 v21.8h, v17.8h, v4.8h\n"
    "mov w8, #0x539f\n"
    "dup v2.8h, w8\n"
    "trn1 v17.8h, v17.8h, v4.8h\n"
    "sub v26.8h, v16.8h, v5.8h\n"
    "sub v4.8h, v19.8h, v21.8h\n"
    "add v16.8h, v16.8h, v5.8h\n"
    "ext v5.16b, v1.16b, v1.16b, #0x8\n"
    "sub v25.8h, v20.8h, v17.8h\n"
    "add v17.8h, v20.8h, v17.8h\n"
    "sub v28.8h, v26.8h, v4.8h\n"
    "ext v7.16b, v6.16b, v6.16b, #0x8\n"
    "smull v31.4s, v28.4h, v5.4h\n"
    "smull2 v30.4s, v28.8h, v1.8h\n"
    "ext v3.16b, v0.16b, v0.16b, #0x8\n"
    "add v27.8h, v21.8h, v19.8h\n"
    "smull v21.4s, v4.4h, v7.4h\n"
    "smull2 v29.4s, v4.8h, v6.8h\n"
    "ext v4.16b, v2.16b, v2.16b, #0x8\n"
    "smlsl v31.4s, v26.4h, v4.4h\n"
    "smlsl2 v30.4s, v26.8h, v2.8h\n"
    "smull v26.4s, v25.4h, v3.4h\n"
    "smull2 v25.4s, v25.8h, v0.8h\n"
    "sqrshrn v26.4h, v26.4s, #0xd\n"
    "sub v19.8h, v27.8h, v16.8h\n"
    "add v16.8h, v27.8h, v16.8h\n"
    "sqrshrn2 v26.8h, v25.4s, #0xd\n"
    "smull v25.4s, v19.4h, v3.4h\n"
    "smlsl v21.4s, v28.4h, v5.4h\n"
    "smull2 v19.4s, v19.8h, v0.8h\n"
    "smlsl2 v29.4s, v28.8h, v1.8h\n"
    "trn1 v18.8h, v24.8h, v18.8h\n"
    "sqrshrn v25.4h, v25.4s, #0xd\n"
    "sqrshrn2 v25.8h, v19.4s, #0xd\n"
    "sqrshrn v19.4h, v21.4s, #0xd\n"
    "trn1 v21.8h, v22.8h, v23.8h\n"
    "sqrshrn v23.4h, v31.4s, #0xd\n"
    "add v20.8h, v18.8h, v21.8h\n"
    "sub v18.8h, v21.8h, v18.8h\n"
    "sqrshrn2 v19.8h, v29.4s, #0xd\n"
    "sqrshrn2 v23.8h, v30.4s, #0xd\n"
    "sub v21.8h, v20.8h, v17.8h\n"
    "add v20.8h, v17.8h, v20.8h\n"
    "sub v17.8h, v26.8h, v17.8h\n"
    "sub v22.8h, v20.8h, v16.8h\n"
    "add v20.8h, v16.8h, v20.8h\n"
    "sub v16.8h, v19.8h, v16.8h\n"
    "sub v19.8h, v25.8h, v16.8h\n"
    "add v25.8h, v17.8h, v18.8h\n"
    "sub v17.8h, v18.8h, v17.8h\n"
    "add v23.8h, v19.8h, v23.8h\n"
    "add v18.8h, v16.8h, v25.8h\n"
    "sub v16.8h, v25.8h, v16.8h\n"
    "sub v25.8h, v17.8h, v19.8h\n"
    "add v17.8h, v19.8h, v17.8h\n"
    "sub v26.8h, v21.8h, v23.8h\n"
    "add v21.8h, v23.8h, v21.8h\n"
    "ext v24.16b, v20.16b, v20.16b, #0x8\n"
    "ext v19.16b, v17.16b, v17.16b, #0x8\n"
    "ext v23.16b, v18.16b, v18.16b, #0x8\n"
    "mov v17.d[1], v16.d[0]\n"
    "ext v16.16b, v16.16b, v16.16b, #0x8\n"
    "mov v20.d[1], v21.d[0]\n"
    "ext v21.16b, v21.16b, v21.16b, #0x8\n"
    "mov v18.d[1], v25.d[0]\n"
    "ext v25.16b, v25.16b, v25.16b, #0x8\n"
    "mov v19.d[1], v16.d[0]\n"
    "ext v16.16b, v26.16b, v26.16b, #0x8\n"
    "mov v24.d[1], v21.d[0]\n"
    "ext v21.16b, v22.16b, v22.16b, #0x8\n"
    "mov v23.d[1], v25.d[0]\n"
    "mov v26.d[1], v22.d[0]\n"
    "trn1 v22.4s, v24.4s, v19.4s\n"
    "mov v16.d[1], v21.d[0]\n"
    "trn1 v21.4s, v20.4s, v17.4s\n"
    "trn2 v17.4s, v20.4s, v17.4s\n"
    "trn1 v20.4s, v18.4s, v26.4s\n"
    "trn2 v18.4s, v18.4s, v26.4s\n"
    "trn2 v19.4s, v24.4s, v19.4s\n"
    "trn2 v24.4s, v23.4s, v16.4s\n"
    "trn1 v23.4s, v23.4s, v16.4s\n"
    "trn2 v25.8h, v21.8h, v20.8h\n"
    "trn1 v20.8h, v21.8h, v20.8h\n"
    "trn2 v21.8h, v17.8h, v18.8h\n"
    "trn1 v17.8h, v17.8h, v18.8h\n"
    "trn2 v26.8h, v19.8h, v24.8h\n"
    "trn2 v27.8h, v22.8h, v23.8h\n"
    "trn1 v18.8h, v19.8h, v24.8h\n"
    "add v16.8h, v17.8h, v18.8h\n"
    "sub v19.8h, v25.8h, v26.8h\n"
    "sub v17.8h, v17.8h, v18.8h\n"
    "sub v18.8h, v27.8h, v21.8h\n"
    "trn1 v22.8h, v22.8h, v23.8h\n"
    "add v21.8h, v27.8h, v21.8h\n"
    "smull v7.4s, v19.4h, v7.4h\n"
    "smull2 v6.4s, v19.8h, v6.8h\n"
    "sub v19.8h, v18.8h, v19.8h\n"
    "add v25.8h, v26.8h, v25.8h\n"
    "add v23.8h, v22.8h, v20.8h\n"
    "sub v20.8h, v20.8h, v22.8h\n"
    "smull v22.4s, v17.4h, v3.4h\n"
    "sub v26.8h, v25.8h, v21.8h\n"
    "add v21.8h, v25.8h, v21.8h\n"
    "smull2 v25.4s, v19.8h, v1.8h\n"
    "sub v24.8h, v23.8h, v16.8h\n"
    "add v23.8h, v16.8h, v23.8h\n"
    "smull v3.4s, v26.4h, v3.4h\n"
    "smlsl v7.4s, v19.4h, v5.4h\n"
    "smull2 v17.4s, v17.8h, v0.8h\n"
    "smull v5.4s, v19.4h, v5.4h\n"
    "sqrshrn v22.4h, v22.4s, #0xd\n"
    "smlsl2 v25.4s, v18.8h, v2.8h\n"
    "add v2.8h, v21.8h, v23.8h\n"
    "smlsl2 v6.4s, v19.8h, v1.8h\n"
    "sqrshrn v1.4h, v7.4s, #0xd\n"
    "smull2 v0.4s, v26.8h, v0.8h\n"
    "smlsl v5.4s, v18.4h, v4.4h\n"
    "sqrshrn2 v22.8h, v17.4s, #0xd\n"
    "sqrshrn v3.4h, v3.4s, #0xd\n"
    "sqrshrn2 v3.8h, v0.4s, #0xd\n"
    "srshr v2.8h, v2.8h, #0x6\n"
    "sub v26.8h, v23.8h, v21.8h\n"
    "sqrshrn2 v1.8h, v6.4s, #0xd\n"
    "str q2, [x0]\n"
    "sub v2.8h, v22.8h, v16.8h\n"
    "sqrshrn v0.4h, v5.4s, #0xd\n"
    "add v4.8h, v2.8h, v20.8h\n"
    "sub v1.8h, v1.8h, v21.8h\n"
    "add v5.8h, v1.8h, v4.8h\n"
    "sqrshrn2 v0.8h, v25.4s, #0xd\n"
    "sub v4.8h, v4.8h, v1.8h\n"
    "sub v2.8h, v20.8h, v2.8h\n"
    "sub v1.8h, v3.8h, v1.8h\n"
    "add v0.8h, v1.8h, v0.8h\n"
    "sub v3.8h, v2.8h, v1.8h\n"
    "add v1.8h, v1.8h, v2.8h\n"
    "srshr v5.8h, v5.8h, #0x6\n"
    "srshr v1.8h, v1.8h, #0x6\n"
    "sub v2.8h, v24.8h, v0.8h\n"
    "add v0.8h, v0.8h, v24.8h\n"
    "srshr v4.8h, v4.8h, #0x6\n"
    "srshr v3.8h, v3.8h, #0x6\n"
    "srshr v2.8h, v2.8h, #0x6\n"
    "srshr v0.8h, v0.8h, #0x6\n"
    "stp q5, q1, [x0, #0x10]\n"
    "srshr v1.8h, v26.8h, #0x6\n"
    "stp q3, q4, [x0, #0x50]\n"
    "stp q2, q0, [x0, #0x30]\n"
    "str q1, [x0, #0x70]\n"
    "ret\n"
    ".size cri_idct8x8_neon_asm, .-cri_idct8x8_neon_asm\n"
);

static void cri_idct8x8_fast(Ctx *c) {
    cri_idct8x8_neon_asm((int16_t *)(uintptr_t)c->x[0]);
}
#endif

/* ---------------------------------------------------------------- 8x8 block put / add (f_710114e1bc, f_710114e4fc) */
typedef struct {
    int16_t *src;
    uint8_t *dst;
    int32_t stride;
    int32_t pad;
} CriBlockJob;

#ifndef __aarch64__
static inline uint8_t clamp_u8(int32_t v) {
    return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
}
#endif

static void cri_put_blocks_fast(Ctx *c) {
    const CriBlockJob *job = (const CriBlockJob *)(uintptr_t)c->x[0];
    if (!job) return;
    while (job->src) {
        const int16_t *s = job->src;
        uint8_t *d = job->dst;
        int64_t stride = (int64_t)job->stride;
#ifdef __aarch64__
        for (int y = 0; y < 8; y++, s += 8, d += stride) {
            vst1_u8(d, vqmovun_s16(vld1q_s16(s)));
        }
#else
        for (int y = 0; y < 8; y++, s += 8, d += stride) {
            for (int x = 0; x < 8; x++) d[x] = clamp_u8(s[x]);
        }
#endif
        job++;
    }
}

static void cri_add_blocks_fast(Ctx *c) {
    const CriBlockJob *job = (const CriBlockJob *)(uintptr_t)c->x[0];
    if (!job) return;
    while (job->src) {
        const int16_t *s = job->src;
        uint8_t *d = job->dst;
        int64_t stride = (int64_t)job->stride;
#ifdef __aarch64__
        for (int y = 0; y < 8; y++, s += 8, d += stride) {
            int16x8_t cur = vreinterpretq_s16_u16(vmovl_u8(vld1_u8(d)));
            int16x8_t res = vqaddq_s16(cur, vld1q_s16(s));
            vst1_u8(d, vqmovun_s16(res));
        }
#else
        for (int y = 0; y < 8; y++, s += 8, d += stride) {
            for (int x = 0; x < 8; x++) d[x] = clamp_u8((int32_t)d[x] + (int32_t)s[x]);
        }
#endif
        job++;
    }
}

/* ---------------------------------------------------------------- 16 Motion Compensation kernels (f_710114ea54..0x710115030c) */
#define MC_ARGS \
    const uint8_t *s = (const uint8_t *)(uintptr_t)c->x[0]; \
    uint8_t *d = (uint8_t *)(uintptr_t)c->x[1]; \
    int64_t sy = (int64_t)(int32_t)c->x[2]; \
    int64_t stride = (int64_t)(int32_t)c->x[3]; \
    int32_t h = (int32_t)c->x[4]; \
    (void)sy; \
    if (h < 1) return

static void cri_mc_put_8_00(Ctx *c) {
    MC_ARGS;
#ifdef __aarch64__
    for (int32_t y = 0; y < h; y++, s += stride, d += stride)
        vst1_u8(d, vld1_u8(s));
#else
    for (int32_t y = 0; y < h; y++, s += stride, d += stride)
        memcpy(d, s, 8);
#endif
}

static void cri_mc_put_8_01(Ctx *c) {
    MC_ARGS;
    const uint8_t *s2 = s + sy;
#ifdef __aarch64__
    for (int32_t y = 0; y < h; y++, s += stride, s2 += stride, d += stride)
        vst1_u8(d, vrhadd_u8(vld1_u8(s), vld1_u8(s2)));
#else
    for (int32_t y = 0; y < h; y++, s += stride, s2 += stride, d += stride)
        for (int x = 0; x < 8; x++) d[x] = (uint8_t)((s[x] + s2[x] + 1) >> 1);
#endif
}

static void cri_mc_put_8_10(Ctx *c) {
    MC_ARGS;
#ifdef __aarch64__
    for (int32_t y = 0; y < h; y++, s += stride, d += stride)
        vst1_u8(d, vrhadd_u8(vld1_u8(s), vld1_u8(s + 1)));
#else
    for (int32_t y = 0; y < h; y++, s += stride, d += stride)
        for (int x = 0; x < 8; x++) d[x] = (uint8_t)((s[x] + s[x + 1] + 1) >> 1);
#endif
}

static void cri_mc_put_8_11(Ctx *c) {
    MC_ARGS;
    const uint8_t *s2 = s + sy;
#ifdef __aarch64__
    for (int32_t y = 0; y < h; y++, s += stride, s2 += stride, d += stride) {
        uint16x8_t sum = vaddq_u16(vaddl_u8(vld1_u8(s), vld1_u8(s + 1)),
                                   vaddl_u8(vld1_u8(s2), vld1_u8(s2 + 1)));
        vst1_u8(d, vrshrn_n_u16(sum, 2));
    }
#else
    for (int32_t y = 0; y < h; y++, s += stride, s2 += stride, d += stride)
        for (int x = 0; x < 8; x++) d[x] = (uint8_t)((s[x] + s[x + 1] + s2[x] + s2[x + 1] + 2) >> 2);
#endif
}

static void cri_mc_put_16_00(Ctx *c) {
    MC_ARGS;
#ifdef __aarch64__
    for (int32_t y = 0; y < h; y++, s += stride, d += stride)
        vst1q_u8(d, vld1q_u8(s));
#else
    for (int32_t y = 0; y < h; y++, s += stride, d += stride)
        memcpy(d, s, 16);
#endif
}

static void cri_mc_put_16_01(Ctx *c) {
    MC_ARGS;
    const uint8_t *s2 = s + sy;
#ifdef __aarch64__
    for (int32_t y = 0; y < h; y++, s += stride, s2 += stride, d += stride)
        vst1q_u8(d, vrhaddq_u8(vld1q_u8(s), vld1q_u8(s2)));
#else
    for (int32_t y = 0; y < h; y++, s += stride, s2 += stride, d += stride)
        for (int x = 0; x < 16; x++) d[x] = (uint8_t)((s[x] + s2[x] + 1) >> 1);
#endif
}

static void cri_mc_put_16_10(Ctx *c) {
    MC_ARGS;
#ifdef __aarch64__
    for (int32_t y = 0; y < h; y++, s += stride, d += stride)
        vst1q_u8(d, vrhaddq_u8(vld1q_u8(s), vld1q_u8(s + 1)));
#else
    for (int32_t y = 0; y < h; y++, s += stride, d += stride)
        for (int x = 0; x < 16; x++) d[x] = (uint8_t)((s[x] + s[x + 1] + 1) >> 1);
#endif
}

static void cri_mc_put_16_11(Ctx *c) {
    MC_ARGS;
    const uint8_t *s2 = s + sy;
#ifdef __aarch64__
    for (int32_t y = 0; y < h; y++, s += stride, s2 += stride, d += stride) {
        uint8x16_t r0a = vld1q_u8(s),      r0b = vld1q_u8(s + 1);
        uint8x16_t r1a = vld1q_u8(s2),     r1b = vld1q_u8(s2 + 1);
        uint16x8_t lo = vaddq_u16(vaddl_u8(vget_low_u8(r0a), vget_low_u8(r0b)),
                                  vaddl_u8(vget_low_u8(r1a), vget_low_u8(r1b)));
        uint16x8_t hi = vaddq_u16(vaddl_high_u8(r0a, r0b),
                                  vaddl_high_u8(r1a, r1b));
        vst1q_u8(d, vcombine_u8(vrshrn_n_u16(lo, 2), vrshrn_n_u16(hi, 2)));
    }
#else
    for (int32_t y = 0; y < h; y++, s += stride, s2 += stride, d += stride)
        for (int x = 0; x < 16; x++) d[x] = (uint8_t)((s[x] + s[x + 1] + s2[x] + s2[x + 1] + 2) >> 2);
#endif
}

static void cri_mc_avg_8_00(Ctx *c) {
    MC_ARGS;
#ifdef __aarch64__
    for (int32_t y = 0; y < h; y++, s += stride, d += stride)
        vst1_u8(d, vrhadd_u8(vld1_u8(d), vld1_u8(s)));
#else
    for (int32_t y = 0; y < h; y++, s += stride, d += stride)
        for (int x = 0; x < 8; x++) d[x] = (uint8_t)((d[x] + s[x] + 1) >> 1);
#endif
}

static void cri_mc_avg_8_01(Ctx *c) {
    MC_ARGS;
    const uint8_t *s2 = s + sy;
#ifdef __aarch64__
    for (int32_t y = 0; y < h; y++, s += stride, s2 += stride, d += stride)
        vst1_u8(d, vrhadd_u8(vld1_u8(d), vrhadd_u8(vld1_u8(s), vld1_u8(s2))));
#else
    for (int32_t y = 0; y < h; y++, s += stride, s2 += stride, d += stride)
        for (int x = 0; x < 8; x++) d[x] = (uint8_t)((d[x] + ((s[x] + s2[x] + 1) >> 1) + 1) >> 1);
#endif
}

static void cri_mc_avg_8_10(Ctx *c) {
    MC_ARGS;
#ifdef __aarch64__
    for (int32_t y = 0; y < h; y++, s += stride, d += stride)
        vst1_u8(d, vrhadd_u8(vld1_u8(d), vrhadd_u8(vld1_u8(s), vld1_u8(s + 1))));
#else
    for (int32_t y = 0; y < h; y++, s += stride, d += stride)
        for (int x = 0; x < 8; x++) d[x] = (uint8_t)((d[x] + ((s[x] + s[x + 1] + 1) >> 1) + 1) >> 1);
#endif
}

static void cri_mc_avg_8_11(Ctx *c) {
    MC_ARGS;
    const uint8_t *s2 = s + sy;
#ifdef __aarch64__
    for (int32_t y = 0; y < h; y++, s += stride, s2 += stride, d += stride) {
        uint16x8_t sum = vaddq_u16(vaddl_u8(vld1_u8(s), vld1_u8(s + 1)),
                                   vaddl_u8(vld1_u8(s2), vld1_u8(s2 + 1)));
        vst1_u8(d, vrhadd_u8(vld1_u8(d), vrshrn_n_u16(sum, 2)));
    }
#else
    for (int32_t y = 0; y < h; y++, s += stride, s2 += stride, d += stride)
        for (int x = 0; x < 8; x++)
            d[x] = (uint8_t)((d[x] + ((s[x] + s[x + 1] + s2[x] + s2[x + 1] + 2) >> 2) + 1) >> 1);
#endif
}

static void cri_mc_avg_16_00(Ctx *c) {
    MC_ARGS;
#ifdef __aarch64__
    for (int32_t y = 0; y < h; y++, s += stride, d += stride)
        vst1q_u8(d, vrhaddq_u8(vld1q_u8(d), vld1q_u8(s)));
#else
    for (int32_t y = 0; y < h; y++, s += stride, d += stride)
        for (int x = 0; x < 16; x++) d[x] = (uint8_t)((d[x] + s[x] + 1) >> 1);
#endif
}

static void cri_mc_avg_16_01(Ctx *c) {
    MC_ARGS;
    const uint8_t *s2 = s + sy;
#ifdef __aarch64__
    for (int32_t y = 0; y < h; y++, s += stride, s2 += stride, d += stride)
        vst1q_u8(d, vrhaddq_u8(vld1q_u8(d), vrhaddq_u8(vld1q_u8(s), vld1q_u8(s2))));
#else
    for (int32_t y = 0; y < h; y++, s += stride, s2 += stride, d += stride)
        for (int x = 0; x < 16; x++) d[x] = (uint8_t)((d[x] + ((s[x] + s2[x] + 1) >> 1) + 1) >> 1);
#endif
}

static void cri_mc_avg_16_10(Ctx *c) {
    MC_ARGS;
#ifdef __aarch64__
    for (int32_t y = 0; y < h; y++, s += stride, d += stride)
        vst1q_u8(d, vrhaddq_u8(vld1q_u8(d), vrhaddq_u8(vld1q_u8(s), vld1q_u8(s + 1))));
#else
    for (int32_t y = 0; y < h; y++, s += stride, d += stride)
        for (int x = 0; x < 16; x++) d[x] = (uint8_t)((d[x] + ((s[x] + s[x + 1] + 1) >> 1) + 1) >> 1);
#endif
}

static void cri_mc_avg_16_11(Ctx *c) {
    MC_ARGS;
    const uint8_t *s2 = s + sy;
#ifdef __aarch64__
    for (int32_t y = 0; y < h; y++, s += stride, s2 += stride, d += stride) {
        uint8x16_t r0a = vld1q_u8(s),      r0b = vld1q_u8(s + 1);
        uint8x16_t r1a = vld1q_u8(s2),     r1b = vld1q_u8(s2 + 1);
        uint16x8_t lo = vaddq_u16(vaddl_u8(vget_low_u8(r0a), vget_low_u8(r0b)),
                                  vaddl_u8(vget_low_u8(r1a), vget_low_u8(r1b)));
        uint16x8_t hi = vaddq_u16(vaddl_high_u8(r0a, r0b),
                                  vaddl_high_u8(r1a, r1b));
        uint8x16_t pred = vcombine_u8(vrshrn_n_u16(lo, 2), vrshrn_n_u16(hi, 2));
        vst1q_u8(d, vrhaddq_u8(vld1q_u8(d), pred));
    }
#else
    for (int32_t y = 0; y < h; y++, s += stride, s2 += stride, d += stride)
        for (int x = 0; x < 16; x++)
            d[x] = (uint8_t)((d[x] + ((s[x] + s[x + 1] + s2[x] + s2[x + 1] + 2) >> 2) + 1) >> 1);
#endif
}

#undef MC_ARGS

/* ---------------------------------------------------------------- VLC + Dequant (f_71011508b0 / 09b8 / 0a9c / 0ccc) */
typedef struct {
    int32_t  run;           /* +0x00 */
    int32_t  level;         /* +0x04 */
    int32_t  sign;          /* +0x08 (0 or -1) */
    int32_t  nbits;         /* +0x0c */
    int32_t  first_pos;     /* +0x10 */
    int32_t  last_pos;      /* +0x14 */
    int8_t  *zz_ptr;        /* +0x18 */
    int16_t *block;         /* +0x20 */
    uint8_t *qmat;          /* +0x28 */
    int32_t  qscale;        /* +0x30 */
    int32_t  pad34;         /* +0x34 */
    int32_t *dc_pred_ptr;   /* +0x38 */
    uint8_t *dc_vlc_tbl;    /* +0x40 */
    int32_t  is_inter;      /* +0x48 */
} CriBlockCtx;

typedef struct {
    const uint8_t *tbl;     /* +0x00: uint16_t entries indexed by byte offset (v & ~1) */
    uint32_t       shift;   /* +0x08 */
    uint32_t       pad;     /* +0x0c */
} CriLongVlcDesc;

static inline uint32_t load_be32(const uint8_t *p) {
    uint32_t v;
    memcpy(&v, p, 4);
#if defined(__GNUC__) || defined(__clang__)
    return __builtin_bswap32(v);
#else
    return ((v & 0xffu) << 24) | ((v & 0xff00u) << 8) | ((v >> 8) & 0xff00u) | (v >> 24);
#endif
}

static inline uint32_t bs_peek32(uint32_t buf0, uint32_t buf1, int32_t bits_used) {
    return bits_used ? (buf0 | (buf1 >> ((32u - (uint32_t)bits_used) & 31u))) : buf0;
}

static inline void bs_consume(uint32_t *buf0, uint32_t *buf1, int32_t *bits_used,
                              const uint8_t **ptr, uint32_t n) {
    int32_t total = *bits_used + (int32_t)n;
    int32_t rem = total - 32;
    if (rem < 0) {
        *buf0 <<= (n & 31u);
        *bits_used = total;
    } else {
        const uint8_t *p = *ptr;
        *buf0 = *buf1 << ((uint32_t)rem & 31u);
        *buf1 = load_be32(p);
        *ptr = p + 4;
        *bits_used = rem;
    }
}

static inline int32_t cri_vlc_ac_loop_impl(uint8_t *d, CriBlockCtx *b) {
    uint32_t buf0 = *(const uint32_t *)(d + 0x980);
    uint32_t buf1 = *(const uint32_t *)(d + 0x984);
    int32_t bits_used = *(const int32_t *)(d + 0x988);
    const uint8_t *ptr = *(const uint8_t *const *)(d + 0x990);

    const uint32_t *short_vlc = *(const uint32_t *const *)(d + 0x998);
    const int16_t *prescale = *(const int16_t *const *)(d + 0x9e0);
    const int8_t *long_vlc_idx = *(const int8_t *const *)(d + 0x9e8);
    const CriLongVlcDesc *long_vlc_desc = *(const CriLongVlcDesc *const *)(d + 0x9f0);

    int8_t *zzp = b->zz_ptr;
    int16_t *block = b->block;
    const uint8_t *qmat = b->qmat;
    int32_t qscale = b->qscale;
    int32_t is_inter = b->is_inter;
    int32_t last_pos = b->last_pos;
    int32_t last_level = b->level;
    int32_t last_sign = b->sign;
    int had_coeff = 0;

    for (;;) {
        uint32_t w2 = bs_peek32(buf0, buf1, bits_used);
        uint32_t idx = w2 >> 26;
        int32_t run, level, sign;
        uint32_t nbits;

        if (__builtin_expect(idx >= 32u, 1)) {
            if (idx < 48u) {
                /* EOB: 2 bits */
                bs_consume(&buf0, &buf1, &bits_used, &ptr, 2u);
                b->run = -1;
                b->nbits = 2;
                break;
            }
            /* run=0, level=1, 3 bits (48..55: +, 56..63: -) */
            run = 0;
            level = 1;
            sign = (idx >= 56u) ? -1 : 0;
            nbits = 3u;
        } else if (__builtin_expect(idx >= 2u, 1)) {
            /* Short VLC table: 7-bit index ubfx(w2, 24, 7) */
            uint32_t entry = short_vlc[(w2 >> 24) & 0x7fu];
            nbits = entry >> 16;
            sign = -(int32_t)(((w2 << 1) >> ((33u - nbits) & 31u)) & 1u);
            run = (int32_t)(entry & 0xffu);
            level = (int32_t)((entry >> 8) & 0xffu);
        } else if (idx == 0u) {
            /* Long VLC table */
            int32_t tidx = (int32_t)long_vlc_idx[w2 >> 21];
            const CriLongVlcDesc *desc = &long_vlc_desc[tidx];
            uint32_t sh = desc->shift;
            uint32_t v = w2 >> (sh & 31u);
            nbits = 32u - sh;
            sign = -(int32_t)(v & 1u);
            uint16_t entry;
            memcpy(&entry, desc->tbl + (v & ~1u), 2);
            run = (int32_t)(entry & 0xffu);
            level = (int32_t)(entry >> 8);
        } else {
            /* idx == 1: MPEG-1 Escape (20-bit or 28-bit) */
            run = (int32_t)((w2 >> 20) & 0x3fu);
            int32_t lv = (int32_t)(int8_t)((w2 >> 12) & 0xffu);
            if ((lv & 0x7f) != 0) {
                nbits = 20u;
            } else {
                int32_t hi = (int32_t)((w2 >> 12) << 24);
                lv = (int32_t)(((w2 >> 4) & 0xffu) | (uint32_t)(hi >> 23));
                nbits = 28u;
            }
            sign = lv >> 31;
            level = (lv ^ sign) - sign;
        }

        bs_consume(&buf0, &buf1, &bits_used, &ptr, nbits);

        zzp += run + 1;
        int32_t pos = (int32_t)(*zzp);
        last_pos = pos;
        last_level = level;
        last_sign = sign;
        had_coeff = 1;

        int32_t q = ((is_inter + (level << 1)) * qscale * (int32_t)qmat[pos]) >> 4;
        q = (q - 1) | 1;
        q = (q ^ sign) - sign;
        int32_t res = q * (int32_t)prescale[pos] + 0x400;
        block[pos] = (int16_t)((uint32_t)res >> 11);
    }

    *(uint32_t *)(d + 0x980) = buf0;
    *(uint32_t *)(d + 0x984) = buf1;
    *(int32_t  *)(d + 0x988) = bits_used;
    *(const uint8_t **)(d + 0x990) = ptr;

    if (had_coeff) {
        b->level = last_level;
        b->sign = last_sign;
        b->zz_ptr = zzp;
        b->last_pos = last_pos;
    }
    int32_t first_pos = b->first_pos;
    if (last_pos != first_pos) {
        last_pos = -last_pos;
        b->last_pos = last_pos;
    }
    return last_pos;
}

static inline int32_t call_ac_tail(uint8_t *d, CriBlockCtx *b, Ctx *c) {
    uint64_t ac_fn = *(const uint64_t *)(d + 0xf28);
    if (__builtin_expect(ac_fn == ADDR_VLC_AC_LOOP, 1))
        return cri_vlc_ac_loop_impl(d, b);
    c->x[0] = (uint64_t)(uintptr_t)d;
    c->x[1] = (uint64_t)(uintptr_t)b;
    call_indirect(c, ac_fn);
    return (int32_t)c->x[0];
}

static inline int32_t cri_vlc_intra_m1_impl(uint8_t *d, CriBlockCtx *b, Ctx *c) {
    uint32_t buf0 = *(const uint32_t *)(d + 0x980);
    uint32_t buf1 = *(const uint32_t *)(d + 0x984);
    int32_t bits_used = *(const int32_t *)(d + 0x988);
    const uint8_t *ptr = *(const uint8_t *const *)(d + 0x990);

    uint32_t w12 = buf0 >> 16;
    if (bits_used >= 17)
        w12 |= buf1 >> ((48u - (uint32_t)bits_used) & 31u);

    uint8_t entry = b->dc_vlc_tbl[w12 >> 9];
    uint32_t size = entry >> 4;
    uint32_t len = entry & 0xfu;
    int32_t dc_diff = 0;

    if (size != 0) {
        const int16_t *dc_mask = *(const int16_t *const *)(d + 0x9d8);
        int32_t mask = (int32_t)dc_mask[len];
        len += size;
        uint32_t val = (w12 & (uint32_t)mask) >> ((16u - len) & 31u);
        uint32_t half = 1u << ((size - 1u) & 31u);
        if ((val & half) == 0)
            val = (uint32_t)((int32_t)val + (int32_t)(1u - (half << 1)));
        dc_diff = (int32_t)(val << 3);
    }

    bs_consume(&buf0, &buf1, &bits_used, &ptr, len);

    int32_t pred = *b->dc_pred_ptr + dc_diff;
    *b->dc_pred_ptr = pred;
    b->block[0] = (int16_t)(pred << 3);
    b->first_pos = 0;
    b->last_pos = 0;
    b->zz_ptr = *(int8_t *const *)(d + 0x9d0);

    *(uint32_t *)(d + 0x980) = buf0;
    *(uint32_t *)(d + 0x984) = buf1;
    *(int32_t  *)(d + 0x988) = bits_used;
    *(const uint8_t **)(d + 0x990) = ptr;

    return call_ac_tail(d, b, c);
}

static inline int32_t cri_vlc_intra_m2_impl(uint8_t *d, CriBlockCtx *b, Ctx *c) {
    uint32_t buf0 = *(const uint32_t *)(d + 0x980);
    uint32_t buf1 = *(const uint32_t *)(d + 0x984);
    int32_t bits_used = *(const int32_t *)(d + 0x988);
    const uint8_t *ptr = *(const uint8_t *const *)(d + 0x990);

    uint32_t w11 = bs_peek32(buf0, buf1, bits_used);
    uint8_t entry = b->dc_vlc_tbl[w11 >> 22];
    uint32_t len = entry & 0xfu;
    uint32_t size = entry >> 4;
    int32_t dc_diff = 0;
    uint32_t consume = len;

    if (size != 0) {
        int32_t shifted = (int32_t)(w11 << (len & 31u));
        int32_t v = (shifted >> 1) ^ (int32_t)0x80000000u;
        uint32_t sh = size ^ 31u;
        dc_diff = (v >> (sh & 31u)) + (int32_t)((uint32_t)v >> 31);
        consume = len + size;
    }

    bs_consume(&buf0, &buf1, &bits_used, &ptr, consume);

    int32_t pred = *b->dc_pred_ptr + dc_diff;
    *b->dc_pred_ptr = pred;
    b->block[0] = (int16_t)(pred << 3);
    b->first_pos = 0;
    b->last_pos = 0;
    b->zz_ptr = *(int8_t *const *)(d + 0x9d0);

    *(uint32_t *)(d + 0x980) = buf0;
    *(uint32_t *)(d + 0x984) = buf1;
    *(int32_t  *)(d + 0x988) = bits_used;
    *(const uint8_t **)(d + 0x990) = ptr;

    return call_ac_tail(d, b, c);
}

static inline int32_t cri_vlc_inter_first_impl(uint8_t *d, CriBlockCtx *b, Ctx *c) {
    memset(b->block, 0, 128);

    uint32_t buf0 = *(const uint32_t *)(d + 0x980);
    uint32_t buf1 = *(const uint32_t *)(d + 0x984);
    int32_t bits_used = *(const int32_t *)(d + 0x988);
    const uint8_t *ptr = *(const uint8_t *const *)(d + 0x990);

    uint32_t w12 = bs_peek32(buf0, buf1, bits_used);
    uint32_t idx = w12 >> 26;
    int32_t run, level, sign;
    uint32_t nbits;

    if (__builtin_expect(idx >= 32u, 1)) {
        run = 0;
        level = 1;
        sign = (idx >= 48u) ? -1 : 0;
        nbits = 2u;
    } else if (__builtin_expect(idx >= 2u, 1)) {
        const uint32_t *short_vlc = *(const uint32_t *const *)(d + 0x998);
        uint32_t entry = short_vlc[(w12 >> 24) & 0x7fu];
        nbits = entry >> 16;
        sign = -(int32_t)(((w12 << 1) >> ((33u - nbits) & 31u)) & 1u);
        run = (int32_t)(entry & 0xffu);
        level = (int32_t)((entry >> 8) & 0xffu);
    } else if (idx == 0u) {
        const int8_t *long_vlc_idx = *(const int8_t *const *)(d + 0x9e8);
        const CriLongVlcDesc *long_vlc_desc = *(const CriLongVlcDesc *const *)(d + 0x9f0);
        int32_t tidx = (int32_t)long_vlc_idx[w12 >> 21];
        const CriLongVlcDesc *desc = &long_vlc_desc[tidx];
        uint32_t sh = desc->shift;
        uint32_t v = w12 >> (sh & 31u);
        nbits = 32u - sh;
        sign = -(int32_t)(v & 1u);
        uint16_t entry;
        memcpy(&entry, desc->tbl + (v & ~1u), 2);
        run = (int32_t)(entry & 0xffu);
        level = (int32_t)(entry >> 8);
    } else {
        run = (int32_t)((w12 >> 20) & 0x3fu);
        int32_t lv = (int32_t)(int8_t)((w12 >> 12) & 0xffu);
        if ((lv & 0x7f) != 0) {
            nbits = 20u;
        } else {
            int32_t hi = (int32_t)((w12 >> 12) << 24);
            lv = (int32_t)(((w12 >> 4) & 0xffu) | (uint32_t)(hi >> 23));
            nbits = 28u;
        }
        sign = lv >> 31;
        level = (lv ^ sign) - sign;
    }

    b->run = run;
    b->level = level;
    b->sign = sign;
    b->nbits = (int32_t)nbits;

    bs_consume(&buf0, &buf1, &bits_used, &ptr, nbits);

    int8_t *zz = *(int8_t *const *)(d + 0x9d0);
    b->zz_ptr = zz + run;
    int32_t pos = (int32_t)zz[run];
    b->first_pos = pos;
    b->last_pos = pos;

    int32_t q = (((level << 1) | 1) * b->qscale * (int32_t)b->qmat[pos]) >> 4;
    q = (q - 1) | 1;
    q = (q ^ sign) - sign;
    const int16_t *prescale = *(const int16_t *const *)(d + 0x9e0);
    int32_t res = q * (int32_t)prescale[pos] + 0x400;
    b->block[pos] = (int16_t)((uint32_t)res >> 11);

    *(uint32_t *)(d + 0x980) = buf0;
    *(uint32_t *)(d + 0x984) = buf1;
    *(int32_t  *)(d + 0x988) = bits_used;
    *(const uint8_t **)(d + 0x990) = ptr;

    return call_ac_tail(d, b, c);
}

static void cri_vlc_ac_loop_fast(Ctx *c) {
    int32_t r = cri_vlc_ac_loop_impl((uint8_t *)(uintptr_t)c->x[0],
                                     (CriBlockCtx *)(uintptr_t)c->x[1]);
    c->x[0] = (uint32_t)r;
}

static void cri_vlc_intra_m1_fast(Ctx *c) {
    int32_t r = cri_vlc_intra_m1_impl((uint8_t *)(uintptr_t)c->x[0],
                                      (CriBlockCtx *)(uintptr_t)c->x[1], c);
    c->x[0] = (uint32_t)r;
}

static void cri_vlc_intra_m2_fast(Ctx *c) {
    int32_t r = cri_vlc_intra_m2_impl((uint8_t *)(uintptr_t)c->x[0],
                                      (CriBlockCtx *)(uintptr_t)c->x[1], c);
    c->x[0] = (uint32_t)r;
}

static void cri_vlc_inter_first_fast(Ctx *c) {
    int32_t r = cri_vlc_inter_first_impl((uint8_t *)(uintptr_t)c->x[0],
                                         (CriBlockCtx *)(uintptr_t)c->x[1], c);
    c->x[0] = (uint32_t)r;
}

/* ---------------------------------------------------------------- Per-MB VLC+IDCT drivers (f_7101150fd0, f_710115115c) */
static inline int32_t call_intra_vlc(uint8_t *d, CriBlockCtx *b, Ctx *c) {
    uint64_t fn = *(const uint64_t *)(d + 0xf18);
    if (__builtin_expect(fn == ADDR_VLC_INTRA_M1, 1))
        return cri_vlc_intra_m1_impl(d, b, c);
    if (fn == ADDR_VLC_INTRA_M2)
        return cri_vlc_intra_m2_impl(d, b, c);
    c->x[0] = (uint64_t)(uintptr_t)d;
    c->x[1] = (uint64_t)(uintptr_t)b;
    call_indirect(c, fn);
    return (int32_t)c->x[0];
}

static inline int32_t call_inter_vlc(uint8_t *d, CriBlockCtx *b, Ctx *c) {
    uint64_t fn = *(const uint64_t *)(d + 0xf20);
    if (__builtin_expect(fn == ADDR_VLC_INTER_1ST, 1))
        return cri_vlc_inter_first_impl(d, b, c);
    c->x[0] = (uint64_t)(uintptr_t)d;
    c->x[1] = (uint64_t)(uintptr_t)b;
    call_indirect(c, fn);
    return (int32_t)c->x[0];
}

static inline void call_block_idct(uint8_t *d, int16_t *blk, int32_t vlc_ret, Ctx *c) {
    uint64_t fn = *(const uint64_t *)(d + 0xe38);
#ifdef __aarch64__
    if (__builtin_expect(fn == ADDR_IDCT8X8, 1)) {
        cri_idct8x8_neon_asm(blk);
        return;
    }
#endif
    c->x[0] = (uint64_t)(uintptr_t)blk;
    c->x[1] = (uint32_t)vlc_ret;
    call_indirect(c, fn);
}

static void cri_mb_intra_fast(Ctx *c) {
    uint8_t *d = (uint8_t *)(uintptr_t)c->x[0];
    memset(d, 0, 0x300);

    CriBlockCtx *b = (CriBlockCtx *)(d + 0xa00);
    b->qmat = d + 0x300;
    b->qscale = *(const int32_t *)(d + 0xe48);
    b->is_inter = 0;

    int16_t *const *blocks = (int16_t *const *)(d + 0xec8);
    int32_t rets[6];

    b->dc_vlc_tbl = *(uint8_t *const *)(d + 0xf38);
    b->dc_pred_ptr = (int32_t *)(d + 0xeac);
    for (int i = 0; i < 4; i++) {
        b->block = blocks[i];
        rets[i] = call_intra_vlc(d, b, c);
    }

    b->dc_vlc_tbl = *(uint8_t *const *)(d + 0xf40);
    b->dc_pred_ptr = (int32_t *)(d + 0xeb0);
    b->block = blocks[4];
    rets[4] = call_intra_vlc(d, b, c);

    b->dc_pred_ptr = (int32_t *)(d + 0xeb4);
    b->block = blocks[5];
    rets[5] = call_intra_vlc(d, b, c);

    for (int i = 0; i < 6; i++)
        call_block_idct(d, blocks[i], rets[i], c);

    c->x[0] = 0;
}

static void cri_mb_inter_fast(Ctx *c) {
    uint8_t *d = (uint8_t *)(uintptr_t)c->x[0];
    CriBlockCtx *b = (CriBlockCtx *)(d + 0xa00);
    b->qmat = d + 0x340;
    b->qscale = *(const int32_t *)(d + 0xe48);
    b->is_inter = 1;

    uint32_t cbp = *(const uint32_t *)(d + 0xea8);
    int16_t *const *blocks = (int16_t *const *)(d + 0xec8);
    int32_t rets[6] = {0};

    for (int i = 0; i < 6; i++) {
        if ((cbp >> (29 - i)) & 1u) {
            b->block = blocks[i];
            rets[i] = call_inter_vlc(d, b, c);
        }
    }

    cbp = *(const uint32_t *)(d + 0xea8);
    for (int i = 0; i < 6; i++) {
        if ((cbp >> (29 - i)) & 1u)
            call_block_idct(d, blocks[i], rets[i], c);
    }

    c->x[0] = 0;
}

/* ---------------------------------------------------------------- Registration hook called by hostrt.c */
void cri_mpeg_register_overrides(void (*reg)(uint64_t addr, void (*fn)(Ctx *))) {
    const char *e = getenv("B2_NO_CRI_FAST");
    if (e && e[0] && e[0] != '0') return;
#ifdef __aarch64__
    reg(ADDR_IDCT8X8,       cri_idct8x8_fast);
#endif
    reg(ADDR_PUT_BLOCKS,    cri_put_blocks_fast);
    reg(ADDR_ADD_BLOCKS,    cri_add_blocks_fast);
    reg(ADDR_MC_PUT_8_00,   cri_mc_put_8_00);
    reg(ADDR_MC_PUT_8_01,   cri_mc_put_8_01);
    reg(ADDR_MC_PUT_8_10,   cri_mc_put_8_10);
    reg(ADDR_MC_PUT_8_11,   cri_mc_put_8_11);
    reg(ADDR_MC_PUT_16_00,  cri_mc_put_16_00);
    reg(ADDR_MC_PUT_16_01,  cri_mc_put_16_01);
    reg(ADDR_MC_PUT_16_10,  cri_mc_put_16_10);
    reg(ADDR_MC_PUT_16_11,  cri_mc_put_16_11);
    reg(ADDR_MC_AVG_8_00,   cri_mc_avg_8_00);
    reg(ADDR_MC_AVG_8_01,   cri_mc_avg_8_01);
    reg(ADDR_MC_AVG_8_10,   cri_mc_avg_8_10);
    reg(ADDR_MC_AVG_8_11,   cri_mc_avg_8_11);
    reg(ADDR_MC_AVG_16_00,  cri_mc_avg_16_00);
    reg(ADDR_MC_AVG_16_01,  cri_mc_avg_16_01);
    reg(ADDR_MC_AVG_16_10,  cri_mc_avg_16_10);
    reg(ADDR_MC_AVG_16_11,  cri_mc_avg_16_11);
    reg(ADDR_VLC_INTRA_M1,  cri_vlc_intra_m1_fast);
    reg(ADDR_VLC_INTRA_M2,  cri_vlc_intra_m2_fast);
    reg(ADDR_VLC_INTER_1ST, cri_vlc_inter_first_fast);
    reg(ADDR_VLC_AC_LOOP,   cri_vlc_ac_loop_fast);
    reg(ADDR_MB_INTRA,      cri_mb_intra_fast);
    reg(ADDR_MB_INTER,      cri_mb_inter_fast);
}
