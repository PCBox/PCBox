#include "codegen_backend_x86-64_defs.h"

/* Raised from 0x4000 - too small to hold both status variants (16/32-bit,
   flat/non-flat) of hot code at once, causing recompile thrash - and from
   0x10000, which Windows 2000's boot overran: it evicted and compiled again
   15-30 thousand blocks a second. Block indices are 32-bit. */
#define BLOCK_SIZE  0x20000
#define BLOCK_MASK  0x1ffff
#define BLOCK_START 0

#define HASH_SIZE   0x20000
#define HASH_MASK   0x1ffff

/* The block hash takes the physical address's bits above 128K too: with the
   low 17 alone, code at the same offset in different 128K regions (the
   kernel's and a driver's, two processes' copies) fought for one slot and
   went to the tree walk each time. */
#define HASH(l)     (((l) ^ ((l) >> 17)) & 0x1ffff)

#define BLOCK_MAX   0x3c0

/* The block frame, from RSP up. System V: the IR temporaries and the scratch
   slots (STACK_* in codegen_backend_x86-64_uops.c) from 0x10 up to the MXCSR
   scratch at 0x60. Windows x64: the 32-byte home area, which callees may
   write, then the same slots 0x10 higher (CODEGEN_TEMP_BASE), up to the MXCSR
   scratch at 0x70, then the saves of XMM6-XMM15 at 16-byte intervals. Both
   sizes leave RSP 16-byte aligned after the prologue's pushes, for helper
   calls, and every epilogue releases what the prologue took. Moving the XMM
   saves changes the prologue's length: CODEGEN_LINK_ENTRY_OFFSET. */
#define CODEGEN_SYSV_FRAME  0x68
#define CODEGEN_WIN64_FRAME 0x128
#define CODEGEN_XMM6_SAVE   0x80
#define CODEGEN_XMM7_SAVE   (CODEGEN_XMM6_SAVE + 16)

#define CODEGEN_BACKEND_HAS_MOV_IMM
#define CODEGEN_BACKEND_HAS_MEM_REGS
#define CODEGEN_BACKEND_HAS_SSE_REGS
#define CODEGEN_BACKEND_HAS_SSE_RECHECK
#define CODEGEN_BACKEND_HAS_SSE_MXCSR
#define CODEGEN_BACKEND_SLOW_STORES
#define CODEGEN_BACKEND_HAS_CMP_ULT
#define CODEGEN_BACKEND_HAS_CMP_SLT
#define CODEGEN_BACKEND_HAS_CMP_Z
#define CODEGEN_BACKEND_HAS_PARITY
#define CODEGEN_BACKEND_HAS_OVERFLOW
#define CODEGEN_BACKEND_HAS_CMOV_Z
#define CODEGEN_BACKEND_HAS_DIVMOD
#define CODEGEN_BACKEND_HAS_LAZY_WRITEBACK
/* The fault paths of the SSE checks and the 128-bit accesses' slow paths go
   behind the block, with the register state captured where they branch
   from (codegen_reg_capture). */
#define CODEGEN_BACKEND_HAS_COLD_STUBS

#ifdef _WIN64
#    define CODEGEN_BACKEND_HAS_SELECTIVE_XMM
/* The allocator records every XMM register loaded or written by this block. */
extern uint16_t codegen_win64_xmm_used;
#endif

#define CODEGEN_HAS_SSE

#define CODEGEN_HOST_CPU_FEATURE_SSE3   (1ULL << 0)
#define CODEGEN_HOST_CPU_FEATURE_SSSE3  (1ULL << 1)
#define CODEGEN_HOST_CPU_FEATURE_SSE4_1 (1ULL << 2)
#define CODEGEN_HOST_CPU_FEATURE_SSE4_2 (1ULL << 3)
#define CODEGEN_HOST_CPU_FEATURE_AVX    (1ULL << 4)
#define CODEGEN_HOST_CPU_FEATURE_AVX2   (1ULL << 5)
#define CODEGEN_HOST_CPU_FEATURE_BMI1   (1ULL << 6)
#define CODEGEN_HOST_CPU_FEATURE_BMI2   (1ULL << 7)
#define CODEGEN_HOST_CPU_FEATURE_AVX512 (1ULL << 8)

extern uint64_t codegen_host_cpu_features;

static inline int
codegen_host_cpu_has_feature(uint64_t feature)
{
    return (codegen_host_cpu_features & feature) == feature;
}
/* The integer uops of the SETcc, BSWAP, BSF/BSR, CMPXCHG and multiply
   handlers: CMP_SET, TEST_SET, BSF, BSR, BSWAP, IMUL, IMUL_HI, IMUL_OV and
   MUL_HI. A backend without them leaves those instructions to the
   interpreter. */
#define CODEGEN_BACKEND_HAS_INT_UOPS
/* FCOM_SIGNED_ZERO, the FCOMPP compare that tells -0 from +0. A backend
   without it leaves FCOMPP to the interpreter on a 287XL or later. */
#define CODEGEN_BACKEND_HAS_FCOM_SIGNED_ZERO
/* FCOM_CHKCOP, the FCOM, FCOMP and FCOMPP compare with x87_compare()'s
   CHKCOP case. A backend without it compiles them with FCOM (FCOMPP with
   FCOM_SIGNED_ZERO), which leave that case out. */
#define CODEGEN_BACKEND_HAS_FCOM_CHKCOP
/* FADD_RC_S, FADD of memory with RC other than nearest at 24-bit precision.
   A backend without it leaves that to the interpreter. */
#define CODEGEN_BACKEND_HAS_FADD_RC_S
/* The exits of the uops that can leave the block charge what imm_data2 adds
   to cycles on their exit path (codegen_exit_cycles). A backend without it
   leaves those cycles uncharged there, but for codegen_exit_on_one's, which
   it charges in the IR. */
#define CODEGEN_BACKEND_HAS_EXIT_CYCLES
/* CMN_IMM_JC and CMP_JNWITHIN_TOP, the SS limit tests of a push or pop on a
   flat or wide 32-bit stack with the carry of its end. A backend without
   them makes those tests with an add and a compare (CHECK_STACK_LIMITS). */
#define CODEGEN_BACKEND_HAS_STACK_LIMIT_UOPS
/* codegen_retf_rout and codegen_call_far_rout, the protected-mode RETF and
   CALL far at the same level on cs_load_cache. A backend without them calls
   pmoderetf_pm_fast() and dynarec_call_far_w/l(). */
#define CODEGEN_BACKEND_HAS_FAR_ROUT
/* CALL far in real and virtual 8086 mode compiled in the IR (call_far_rm(),
   codegen_ops_jump.c). A backend without it calls dynarec_call_far_w/l. */
#define CODEGEN_BACKEND_HAS_CALL_FAR_RM
/* The accesses and checks whose only way out of the block is a fault
   (codegen_uop_is_lazy) leave the dirty integer registers and the pending
   immediates in place and store them on that way out only, in a stub after
   the block (codegen_lazy_stubs_emit). A backend without it writes them
   back before each of those uops. */
#define CODEGEN_BACKEND_HAS_LAZY_WRITEBACK
void codegen_lazy_stubs_emit(codeblock_t *block);
/*LOAD_PTR_IDX, STORE_PTR_IDX and STORE_PTR_REG: what compiles softfloat x87
  instructions (codegen_ops_fpu_sf.c)*/
#define CODEGEN_BACKEND_HAS_PTR_IDX

/* Blocks jump straight to their successor when nothing between them needs
   the C loop (codegen_link.h). The option below adds work to every loop
   iteration that the link routine does not repeat; so do the debug registers
   on 486 and later processors, which turn linking off at run time
   (codegen_init(), codegen_reset()). */
#if !defined(USE_GDBSTUB)
#    define CODEGEN_BACKEND_HAS_BLOCK_LINK
/* A slot whose target changes keeps the targets it held before in a set,
   tried after a key mismatch (codegen_link.h). */
#    define CODEGEN_BACKEND_HAS_LINK_SETS
/* A block whose bytes writes do not track (CODEBLOCK_CHECKED) starts with a
   compare of those bytes with memory, which every entry, the dispatcher's
   and a link's, goes through (codegen_entry_check). A backend without it
   leaves every block tracked by writes. */
#    define CODEGEN_BACKEND_HAS_ENTRY_CHECK
void codegen_link_exit(codeblock_t *block);
/* 0: blocks end with the plain return and the loop never links them. */
extern int codegen_block_link;
/* The emitters report every call and every store to cpu_state: before those
   that can change what the link routine's short way leaves out, the code
   clears cpu_state.link_short (build_link_routine()). */
#    define CODEGEN_BACKEND_HAS_LINK_SHORT
void codegen_link_call(codeblock_t *block, const void *dest, int is_local);
void codegen_link_store(codeblock_t *block, const void *p, int size);
#else
#    define codegen_link_call(block, dest, is_local) ((void) 0)
#    define codegen_link_store(block, p, size)       ((void) 0)
#endif
