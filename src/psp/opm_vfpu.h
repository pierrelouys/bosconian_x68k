/* YM2151 inner loop on the PSP's VFPU: up to 4 channels in lockstep, a run of samples per call (see opm.c, OPM_VFPU).
   Float model: phase in quarter-waves (vsin takes x for sin(pi/2*x)), operator gain 2^(-att/64), modulation 16*out,
   connection algorithms as per-lane weights. Everything the loop needs lives in the 32 quad registers. */
#ifndef OPM_VFPU_H
#define OPM_VFPU_H
/* One row = one quad, one lane = one channel. Operator index 0..3 = M1, M2, C1, C2 (register order). */
enum {
    G_PH = 0,                      /* rows 0..3: phase of each operator (updated by the run, not wrapped) */
    G_INC = 4,                     /* rows 4..7: phase step, vibrato already applied */
    G_GAIN = 8,                    /* rows 8..11: linear gain, envelope + total level + tremolo */
    G_FB1 = 12, G_FB2, G_FBS,      /* feedback history (updated) and strength */
    G_WXA, G_WYA, G_WYX, G_WZA, G_WZX, G_WZY,   /* modulation weights (x16): C1<-M1; M2<-M1,C1; C2<-M1,C1,M2 */
    G_OA, G_OX, G_OY, G_OZ,        /* carrier weights of M1, C1, M2, C2 */
    G_PANL, G_PANR,
    G_ROWS
};
typedef struct { float r[G_ROWS][4]; } __attribute__((aligned(16))) OpmGroup;
/* n >= 1 samples. lr: n stereo pairs (the sum of the 4 lanes). c2: n quads, the C2 outputs (for the noise channel),
   16-byte aligned. */
void opm_vfpu_run(OpmGroup *g, float *lr, float *c2, int n);
/* The same for two groups at once, instruction-interleaved (generated: tools/gen_opm_vfpu2.py); lra/c2a belong to ga, lrb/c2b to gb. */
void opm_vfpu_run2(OpmGroup *ga, OpmGroup *gb, float *lra, float *c2a, float *lrb, float *c2b, int n);
#endif
