#include "cpu_common.h"

/* 每个阶段通过 CPU 结构体中的暂存值传递数据。请补全以下六个阶段。 */
void fetch(CPU *cpu)
{
    uint64_t byte0 = read_mem(cpu, cpu->pc, 1);
    if (cpu->stat != AOK) return;
    cpu->icode = (int)(byte0 >> 4);
    cpu->ifun  = (int)(byte0 & 15);

    /* 1. icode / ifun 合法性校验 */
    if (cpu->icode > I_POPQ) { cpu->stat = INS; return; }
    switch (cpu->icode) {
    case I_RRMOVQ: if (cpu->ifun > 6) { cpu->stat = INS; return; } break;
    case I_ALU:    if (cpu->ifun > 3) { cpu->stat = INS; return; } break;
    case I_JMP:    if (cpu->ifun > 6) { cpu->stat = INS; return; } break;
    default:       if (cpu->ifun != 0) { cpu->stat = INS; return; } break;
    }

    /* 2. halt：置状态后立即结束本指令 */
    if (cpu->icode == I_HALT) { cpu->stat = HLT; return; }

    /* 3. 读寄存器字节（只有部分指令有） */
    cpu->rA = RNONE;
    cpu->rB = RNONE;
    switch (cpu->icode) {
    case I_RRMOVQ:
    case I_IRMOVQ:
    case I_RMMOVQ:
    case I_MRMOVQ:
    case I_ALU:
    case I_PUSHQ:
    case I_POPQ: {
        uint64_t byte1 = read_mem(cpu, cpu->pc + 1, 1);
        if (cpu->stat != AOK) return;
        cpu->rA = (int)(byte1 >> 4);
        cpu->rB = (int)(byte1 & 15);
        break;
    }
    default:
        break;
    }

    /* 4. 寄存器编码校验 */
    switch (cpu->icode) {
    case I_RRMOVQ:
    case I_RMMOVQ:
    case I_MRMOVQ:
    case I_ALU:
        if (cpu->rA == RNONE || cpu->rB == RNONE) { cpu->stat = INS; return; }
        break;
    case I_IRMOVQ:
        if (cpu->rA != RNONE || cpu->rB == RNONE) { cpu->stat = INS; return; }
        break;
    case I_PUSHQ:
    case I_POPQ:
        if (cpu->rA == RNONE || cpu->rB != RNONE) { cpu->stat = INS; return; }
        break;
    default:
        break;
    }

    /* 5. 立即数 + valP（本指令长度） */
    switch (cpu->icode) {
    case I_IRMOVQ:
    case I_RMMOVQ:
    case I_MRMOVQ:
        cpu->valC = read_mem(cpu, cpu->pc + 2, 8);
        cpu->valP = cpu->pc + 10;
        break;
    case I_JMP:
    case I_CALL:
        cpu->valC = read_mem(cpu, cpu->pc + 1, 8);
        cpu->valP = cpu->pc + 9;
        break;
    case I_NOP:
    case I_RET:
        cpu->valP = cpu->pc + 1;
        break;
    default:              /* rrmovq/cmovXX、OPq、pushq、popq */
        cpu->valP = cpu->pc + 2;
        break;
    }
}

void decode(CPU *cpu)
{
    cpu->valA = 0;
    cpu->valB = 0;

    switch (cpu->icode) {
    case I_RRMOVQ:
        cpu->valA = cpu->reg[cpu->rA];
        break;
    case I_RMMOVQ:
    case I_ALU:
        cpu->valA = cpu->reg[cpu->rA];
        cpu->valB = cpu->reg[cpu->rB];
        break;
    case I_MRMOVQ:
        cpu->valB = cpu->reg[cpu->rB];
        break;
    case I_PUSHQ:
        cpu->valA = cpu->reg[cpu->rA];
        cpu->valB = cpu->reg[RSP];
        break;
    case I_POPQ:
    case I_CALL:
    case I_RET:
        cpu->valA = cpu->reg[RSP];
        cpu->valB = cpu->reg[RSP];
        break;
    default:
        break;
    }
}

void execute(CPU *cpu)
{
    uint64_t a = cpu->valA;
    uint64_t b = cpu->valB;
    uint64_t r = 0;

    cpu->valE = 0;
    cpu->cnd = 0;

    switch (cpu->icode) {
    case I_RRMOVQ:
        cpu->valE = a;
        cpu->cnd = check_cond(cpu, cpu->ifun);
        break;
    case I_IRMOVQ:
        cpu->valE = cpu->valC;
        break;
    case I_RMMOVQ:
    case I_MRMOVQ:
        cpu->valE = b + cpu->valC;
        break;
    case I_ALU:
        switch (cpu->ifun) {
        case 0:                         /* addq */
            r = a + b;
            cpu->of = (int)((~(a ^ b) & (a ^ r)) >> 63);
            break;
        case 1:                         /* subq: valB - valA */
            r = b - a;
            cpu->of = (int)(((b ^ a) & (b ^ r)) >> 63);
            break;
        case 2:                         /* andq */
            r = a & b;
            cpu->of = 0;
            break;
        default:                        /* xorq */
            r = a ^ b;
            cpu->of = 0;
            break;
        }
        cpu->zf = (r == 0);
        cpu->sf = (int)(r >> 63);
        cpu->valE = r;
        break;
    case I_JMP:
        cpu->cnd = check_cond(cpu, cpu->ifun);
        break;
    case I_CALL:
    case I_PUSHQ:
        cpu->valE = b - 8;
        break;
    case I_RET:
    case I_POPQ:
        cpu->valE = b + 8;
        break;
    default:
        break;
    }
}

void memory_stage(CPU *cpu)
{
    cpu->valM = 0;

    switch (cpu->icode) {
    case I_RMMOVQ:
        write_mem(cpu, cpu->valE, 8, cpu->valA);
        break;
    case I_MRMOVQ:
        cpu->valM = read_mem(cpu, cpu->valE, 8);
        break;
    case I_PUSHQ:
        write_mem(cpu, cpu->valE, 8, cpu->valA);
        break;
    case I_POPQ:
        cpu->valM = read_mem(cpu, cpu->valA, 8);
        break;
    case I_CALL:
        write_mem(cpu, cpu->valE, 8, cpu->valP);
        break;
    case I_RET:
        cpu->valM = read_mem(cpu, cpu->valA, 8);
        break;
    default:
        break;
    }
}

void write_back(CPU *cpu)
{
    switch (cpu->icode) {
    case I_RRMOVQ:
        if (cpu->cnd) cpu->reg[cpu->rB] = cpu->valE;
        break;
    case I_IRMOVQ:
    case I_ALU:
        cpu->reg[cpu->rB] = cpu->valE;
        break;
    case I_MRMOVQ:
        cpu->reg[cpu->rA] = cpu->valM;
        break;
    case I_POPQ:
        cpu->reg[RSP] = cpu->valE;
        cpu->reg[cpu->rA] = cpu->valM;
        break;
    case I_PUSHQ:
    case I_CALL:
    case I_RET:
        cpu->reg[RSP] = cpu->valE;
        break;
    default:
        break;
    }
}

void update_pc(CPU *cpu)
{
    if (cpu->icode == I_CALL)
        cpu->pc = cpu->valC;
    else if (cpu->icode == I_JMP && cpu->cnd)
        cpu->pc = cpu->valC;
    else if (cpu->icode == I_RET)
        cpu->pc = cpu->valM;
    else
        cpu->pc = cpu->valP;
}
