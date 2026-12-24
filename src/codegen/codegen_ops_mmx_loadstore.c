#include <stdint.h>
#include <86box/86box.h>
#include "cpu.h"
#include <86box/mem.h>
#include <86box/plat_unused.h>

#include "x86.h"
#include "x86_flags.h"
#include "x86seg_common.h"
#include "x86seg.h"
#include "386_common.h"
#include "codegen.h"
#include "codegen_accumulate.h"
#include "codegen_ir.h"
#include "codegen_ops.h"
#include "codegen_ops_mmx_loadstore.h"
#include "codegen_ops_sse_loadstore.h"
#include "codegen_ops_helpers.h"

uint32_t
ropMOVD_r_d(codeblock_t *block, ir_data_t *ir, UNUSED(uint8_t opcode), uint32_t fetchdat, uint32_t op_32, uint32_t op_pc)
{
    int dest_reg = (fetchdat >> 3) & 7;
    int vector = op_sse_xmm ? IREG_XMM(dest_reg) : IREG_MM(dest_reg);

    REQUIRE_GUEST_FEATURE(op_sse_xmm ? CPU_FEATURE_SSE2 : CPU_FEATURE_MMX);
    if (op_sse_xmm)
        uop_SSE_ENTER(ir);
    else
        uop_MMX_ENTER(ir);
    codegen_mark_code_present(block, cs + op_pc, 1);
    if ((fetchdat & 0xc0) == 0xc0) {
        int src_reg = fetchdat & 7;
        uop_MOVZX(ir, vector, IREG_32(src_reg));
    } else {
        x86seg *target_seg;

        uop_MOV_IMM(ir, IREG_oldpc, cpu_state.oldpc);
        target_seg = codegen_generate_ea(ir, op_ea_seg, fetchdat, op_ssegs, &op_pc, op_32, 0);
        codegen_check_seg_read(block, ir, target_seg);
        CHECK_SEG_LIMITS(block, ir, target_seg, IREG_eaaddr, 3);
        uop_MEM_LOAD_REG(ir, IREG_temp0, ireg_seg_base(target_seg), IREG_eaaddr);
        uop_MOVZX(ir, vector, IREG_temp0);
    }
    codegen_mmx_written(ir, dest_reg);

    return op_pc + 1;
}

uint32_t
ropMOVD_d_r(codeblock_t *block, ir_data_t *ir, UNUSED(uint8_t opcode), uint32_t fetchdat, uint32_t op_32, uint32_t op_pc)
{
    int src_reg = (fetchdat >> 3) & 7;
    int vector = op_sse_xmm ? IREG_XMM(src_reg) : IREG_MM(src_reg);

    REQUIRE_GUEST_FEATURE(op_sse_xmm ? CPU_FEATURE_SSE2 : CPU_FEATURE_MMX);
    /*0F 7E is SMINT on a Cyrix in SMM, and blocks aren't kept apart by SMM
      (nothing sets CPU_STATUS_SMM): a block compiled outside SMM can run in it*/
    if (cpu_iscyrix)
        return 0;

    if (op_sse_xmm)
        uop_SSE_ENTER(ir);
    else
        uop_MMX_ENTER(ir);
    codegen_mark_code_present(block, cs + op_pc, 1);
    if ((fetchdat & 0xc0) == 0xc0) {
        int dest_reg = fetchdat & 7;
        if (codegen_reg_in_place) {
            /*To memory, as the call would leave it, no register loaded*/
            uop_NOP_BARRIER(ir);
            uop_MOVZX(ir, IREG_temp0, vector);
            uop_STORE_PTR_REG(ir, &cpu_state.regs[dest_reg].l, IREG_temp0, 4);
        } else
            uop_MOVZX(ir, IREG_32(dest_reg), vector);
    } else {
        x86seg *target_seg;

        uop_MOV_IMM(ir, IREG_oldpc, cpu_state.oldpc);
        target_seg = codegen_generate_ea(ir, op_ea_seg, fetchdat, op_ssegs, &op_pc, op_32, 0);
        codegen_check_seg_write(block, ir, target_seg);
        CHECK_SEG_LIMITS(block, ir, target_seg, IREG_eaaddr, 3);
        uop_MOVZX(ir, IREG_temp0, vector);
        uop_MEM_STORE_REG(ir, ireg_seg_base(target_seg), IREG_eaaddr, IREG_temp0);
    }

    return op_pc + 1;
}

uint32_t
ropMOVQ_r_q(codeblock_t *block, ir_data_t *ir, uint8_t opcode, uint32_t fetchdat, uint32_t op_32, uint32_t op_pc)
{
    int dest_reg = (fetchdat >> 3) & 7;

    if (op_sse_xmm) /* 66 0F 6F MOVDQA */
        return ropMOVAPS_r_d(block, ir, opcode, fetchdat, op_32, op_pc);

    REQUIRE_GUEST_FEATURE(CPU_FEATURE_MMX);
    uop_MMX_ENTER(ir);
    codegen_mark_code_present(block, cs + op_pc, 1);
    if ((fetchdat & 0xc0) == 0xc0) {
        int src_reg = fetchdat & 7;
        uop_MOV(ir, IREG_MM(dest_reg), IREG_MM(src_reg));
    } else {
        x86seg *target_seg;

        uop_MOV_IMM(ir, IREG_oldpc, cpu_state.oldpc);
        target_seg = codegen_generate_ea(ir, op_ea_seg, fetchdat, op_ssegs, &op_pc, op_32, 0);
        codegen_check_seg_read(block, ir, target_seg);
        CHECK_SEG_LIMITS(block, ir, target_seg, IREG_eaaddr, 7);
        uop_MEM_LOAD_REG(ir, IREG_MM(dest_reg), ireg_seg_base(target_seg), IREG_eaaddr);
    }
    codegen_mmx_written(ir, dest_reg);

    return op_pc + 1;
}

uint32_t
ropMOVQ_q_r(codeblock_t *block, ir_data_t *ir, uint8_t opcode, uint32_t fetchdat, uint32_t op_32, uint32_t op_pc)
{
    int src_reg = (fetchdat >> 3) & 7;

    if (op_sse_xmm) /* 66 0F 7F MOVDQA */
        return ropMOVAPS_d_r(block, ir, opcode, fetchdat, op_32, op_pc);

    REQUIRE_GUEST_FEATURE(CPU_FEATURE_MMX);
    uop_MMX_ENTER(ir);
    codegen_mark_code_present(block, cs + op_pc, 1);
    if ((fetchdat & 0xc0) == 0xc0) {
        int dest_reg = fetchdat & 7;
        uop_MOV(ir, IREG_MM(dest_reg), IREG_MM(src_reg));
        codegen_mmx_written(ir, dest_reg);
    } else {
        x86seg *target_seg;

        uop_MOV_IMM(ir, IREG_oldpc, cpu_state.oldpc);
        target_seg = codegen_generate_ea(ir, op_ea_seg, fetchdat, op_ssegs, &op_pc, op_32, 0);
        codegen_check_seg_write(block, ir, target_seg);
        /*The handler sums the end of this one in 64 bits: past 4 GB it
          faults in a flat segment too*/
        if (codegen_reg_in_place)
            uop_CMN_IMM_JC(ir, IREG_eaaddr, 7, (target_seg == &cpu_state.seg_ss) ? codegen_ss_rout : codegen_gpf_rout);
        CHECK_SEG_LIMITS(block, ir, target_seg, IREG_eaaddr, 7);
        uop_MEM_STORE_REG(ir, ireg_seg_base(target_seg), IREG_eaaddr, IREG_MM(src_reg));
    }

    return op_pc + 1;
}

uint32_t
ropPSHUFW(codeblock_t *block, ir_data_t *ir, uint8_t opcode, uint32_t fetchdat, uint32_t op_32, uint32_t op_pc)
{
    int     dest_reg = (fetchdat >> 3) & 7;
    int     src_reg;
    uint8_t imm;

    if (op_sse_xmm) /* 66 0F 70 PSHUFD */
        return ropSHUF_xmm(block, ir, opcode, fetchdat, op_32, op_pc);
    if (block->flags & CODEBLOCK_NO_IMMEDIATES)
        return 0;

    REQUIRE_GUEST_FEATURE(CPU_FEATURE_MMX);
    REQUIRE_GUEST_FEATURE(CPU_FEATURE_SSE);
    uop_MMX_ENTER(ir);
    codegen_mark_code_present(block, cs + op_pc, 1);
    if ((fetchdat & 0xc0) == 0xc0) {
        src_reg = IREG_MM(fetchdat & 7);
    } else {
        x86seg *target_seg;

        uop_MOV_IMM(ir, IREG_oldpc, cpu_state.oldpc);
        target_seg = codegen_generate_ea(ir, op_ea_seg, fetchdat, op_ssegs, &op_pc, op_32, 0);
        codegen_check_seg_read(block, ir, target_seg);
        CHECK_SEG_LIMITS(block, ir, target_seg, IREG_eaaddr, 7);
        uop_MEM_LOAD_REG(ir, IREG_temp0_Q, ireg_seg_base(target_seg), IREG_eaaddr);
        src_reg = IREG_temp0_Q;
    }

    imm = fastreadb(cs + op_pc + 1);
    uop_PSHUFW(ir, IREG_MM(dest_reg), src_reg, imm);
    codegen_mark_code_present(block, cs + op_pc + 1, 1);
    return op_pc + 2;
}

uint32_t
ropPINSRW(codeblock_t *block, ir_data_t *ir, UNUSED(uint8_t opcode), uint32_t fetchdat, uint32_t op_32, uint32_t op_pc)
{
    int reg = (fetchdat >> 3) & 7;
    int dest = op_sse_xmm ? IREG_XMM(reg) : IREG_MM(reg);
    int src = IREG_16(fetchdat & 7);
    x86seg *seg = NULL;

    if (block->flags & CODEBLOCK_NO_IMMEDIATES)
        return 0;
    REQUIRE_GUEST_FEATURE(op_sse_xmm ? CPU_FEATURE_SSE2 : CPU_FEATURE_SSE);
    if (!op_sse_xmm)
        REQUIRE_GUEST_FEATURE(CPU_FEATURE_MMX);
    codegen_mark_code_present(block, cs + op_pc, 1);
    if ((fetchdat & 0xc0) != 0xc0) {
        uop_MOV_IMM(ir, IREG_oldpc, cpu_state.oldpc);
        seg = codegen_generate_ea(ir, op_ea_seg, fetchdat, op_ssegs, &op_pc, op_32, 0);
    }
    uint8_t imm = fastreadb(cs + op_pc + 1) & (op_sse_xmm ? 7 : 3);
    codegen_mark_code_present(block, cs + op_pc + 1, 1);
    if (seg) {
        codegen_check_seg_read(block, ir, seg);
        CHECK_SEG_LIMITS(block, ir, seg, IREG_eaaddr, 1);
    }
    if (op_sse_xmm)
        uop_SSE_ENTER(ir);
    else
        uop_MMX_ENTER(ir);
    if (seg) {
        src = IREG_temp0_W;
        uop_MEM_LOAD_REG(ir, src, ireg_seg_base(seg), IREG_eaaddr);
    }
    uop_PINSRW(ir, dest, dest, src, imm);
    if (!op_sse_xmm)
        uop_STORE_PTR_IMM_16(ir, MMEP[reg], 0xffff);
    return op_pc + 2;
}

uint32_t
ropPEXTRW(codeblock_t *block, ir_data_t *ir, UNUSED(uint8_t opcode), uint32_t fetchdat, UNUSED(uint32_t op_32), uint32_t op_pc)
{
    if ((fetchdat & 0xc0) != 0xc0 || (block->flags & CODEBLOCK_NO_IMMEDIATES))
        return 0;

    REQUIRE_GUEST_FEATURE(op_sse_xmm ? CPU_FEATURE_SSE2 : CPU_FEATURE_SSE);
    if (!op_sse_xmm)
        REQUIRE_GUEST_FEATURE(CPU_FEATURE_MMX);
    uint8_t imm = fastreadb(cs + op_pc + 1) & (op_sse_xmm ? 7 : 3);
    codegen_mark_code_present(block, cs + op_pc, 2);
    if (op_sse_xmm)
        uop_SSE_ENTER(ir);
    else
        uop_MMX_ENTER(ir);
    int src = fetchdat & 7;
    uop_PEXTRW(ir, IREG_32((fetchdat >> 3) & 7), op_sse_xmm ? IREG_XMM(src) : IREG_MM(src), imm);
    return op_pc + 2;
}

uint32_t
ropPMOVMSKB(codeblock_t *block, ir_data_t *ir, UNUSED(uint8_t opcode), uint32_t fetchdat, UNUSED(uint32_t op_32), uint32_t op_pc)
{
    if ((fetchdat & 0xc0) != 0xc0)
        return 0;

    REQUIRE_GUEST_FEATURE(op_sse_xmm ? CPU_FEATURE_SSE2 : CPU_FEATURE_SSE);
    if (op_sse_xmm)
        uop_SSE_ENTER(ir);
    else {
        REQUIRE_GUEST_FEATURE(CPU_FEATURE_MMX);
        uop_MMX_ENTER(ir);
    }
    codegen_mark_code_present(block, cs + op_pc, 1);
    int src = fetchdat & 7;
    uop_PMOVMSKB(ir, IREG_32((fetchdat >> 3) & 7), op_sse_xmm ? IREG_XMM(src) : IREG_MM(src));
    return op_pc + 1;
}
