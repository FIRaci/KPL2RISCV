/*
 * RISC-V (RV32IM) Direct Codegen: Expressions, Arrays, Comparisons,
 * Branches, and Predefined RARS I/O (ecall).
 */

#include <stdio.h>
#include <string.h>
#include "codegen-internal.h"

extern Object* readiFunction;
extern Object* readcFunction;
extern Object* writeiProcedure;
extern Object* writecProcedure;
extern Object* writelnProcedure;

/* ------------------------------------------------------------------ */
/* Peephole: retarget immediately preceding temp computation into dst */
/* ------------------------------------------------------------------ */

static int isRetargetableMnemonic(const char* op) {
  return (strcmp(op, "li") == 0   || strcmp(op, "mv") == 0   ||
          strcmp(op, "neg") == 0  || strcmp(op, "add") == 0  ||
          strcmp(op, "addi") == 0 || strcmp(op, "sub") == 0  ||
          strcmp(op, "mul") == 0  || strcmp(op, "div") == 0  ||
          strcmp(op, "slli") == 0 || strcmp(op, "srai") == 0 ||
          strcmp(op, "lw") == 0   || strcmp(op, "xor") == 0  ||
          strcmp(op, "xori") == 0 || strcmp(op, "slt") == 0);
}

/* Try rewriting last ASM_INSN destination `tempReg` directly into `dstReg` */
static int tryRetargetLastInsn(RiscvReg tempReg, RiscvReg dstReg) {
  Instruction* last;
  char op[16], rest[240], newBuf[256];
  const char* tName = regName(tempReg);
  size_t tLen = strlen(tName);
  const char* p;

  if (getOptLevel() < 2) return 0;
  if (codeBlock->codeSize <= 0) return 0;
  last = &codeBlock->code[codeBlock->codeSize - 1];
  if (last->kind != ASM_INSN) return 0;

  if (sscanf(last->text, "%15s %239[^\n]", op, rest) != 2) return 0;
  if (!isRetargetableMnemonic(op)) return 0;

  p = rest;
  if (strncmp(p, tName, tLen) != 0) return 0;
  if (p[tLen] != ',' && p[tLen] != '\0') return 0;

  snprintf(newBuf, sizeof(newBuf), "%s %s%s", op, regName(dstReg), p + tLen);
  snprintf(last->text, sizeof(last->text), "%s", newBuf);
  return 1;
}

/* ------------------------------------------------------------------ */
/* Load Indirect (LI), Store (ST), Copy Top (CV)                      */
/* ------------------------------------------------------------------ */

void genLI(void) {
  ValDesc v = valPop();
  ValDesc res;
  memset(&res, 0, sizeof(res));

  if (v.kind == VAL_ADDR) {
    if (v.isRefPtr) {
      /* Dereference VAR parameter pointer */
      RiscvReg ptrReg = materializeToReg(&v, "ptr");
      RiscvReg dst = regAllocTemp("deref");
      regPin(dst);
      emitAsmWithComment(codeBlock, v.obj ? v.obj->name : "deref",
                         "lw %s, 0(%s)", regName(dst), regName(ptrReg));
      regUnpin(ptrReg);
      regFree(ptrReg);
      res.kind = VAL_REG;
      res.reg = dst;
      valPush(res);
      return;
    }
    /* Scalar variable LValue -> convert lazily back to VAL_VAR */
    res.kind = VAL_VAR;
    res.obj = v.obj;
    res.level = v.level;
    res.offset = v.offset;
    valPush(res);
    return;
  }

  if (v.kind == VAL_VAR && v.isRefPtr) {
    /* VAR param value is a byte pointer; dereference it */
    RiscvReg ptrReg = materializeToReg(&v, "var-ptr");
    RiscvReg dst = regAllocTemp("var-deref");
    regPin(dst);
    emitAsmWithComment(codeBlock, v.obj ? v.obj->name : "var-deref",
                       "lw %s, 0(%s)", regName(dst), regName(ptrReg));
    if (regGetVarHome(v.level, v.offset) == (RiscvReg)-1) {
      regUnpin(ptrReg);
      regFree(ptrReg);
    }
    res.kind = VAL_REG;
    res.reg = dst;
    valPush(res);
    return;
  }

  if (v.kind == VAL_INDEXED_ADDR) {
    int byteOff = (v.offset + v.extraOffset) * 4;
    RiscvReg dst = regAllocTemp("arr-elem");
    regPin(dst);
    if (v.level == 0) {
      if (v.hasIdxReg) {
        emitAsm(codeBlock, "slli t6, %s, 2", regName(v.idxReg));
        emitAsm(codeBlock, "add t6, s0, t6");
        emitLoadFromFrame(dst, REG_T6, byteOff, "array load");
      } else {
        emitLoadFromFrame(dst, REG_S0, byteOff, "array const-load");
      }
    } else {
      emitWalkStaticLink(v.level, REG_T6);
      if (v.hasIdxReg) {
        RiscvReg addrReg = regAllocTemp("arr-ptr");
        emitAsm(codeBlock, "slli %s, %s, 2", regName(addrReg), regName(v.idxReg));
        emitAsm(codeBlock, "add t6, t6, %s", regName(addrReg));
        regFree(addrReg);
      }
      emitLoadFromFrame(dst, REG_T6, byteOff, "outer array load");
    }
    valReleaseRegs(&v);
    res.kind = VAL_REG;
    res.reg = dst;
    valPush(res);
    return;
  }

  /* Generic pointer in reg */
  {
    RiscvReg ptrReg = materializeToReg(&v, "ptr");
    RiscvReg dst = regAllocTemp("indirect");
    regPin(dst);
    emitAsm(codeBlock, "lw %s, 0(%s)", regName(dst), regName(ptrReg));
    valReleaseRegs(&v);
    res.kind = VAL_REG;
    res.reg = dst;
    valPush(res);
  }
}

void genST(void) {
  ValDesc rhs = valPop();
  ValDesc lhs = valPop();

  /* Case 1: Assigning to a VAR parameter (pointer stored in param home) */
  if ((lhs.kind == VAL_VAR || lhs.kind == VAL_ADDR) && lhs.isRefPtr) {
    ValDesc ptrDesc = lhs;
    ptrDesc.kind = VAL_VAR;
    RiscvReg ptrReg = materializeToReg(&ptrDesc, "var-ptr");
    RiscvReg valReg = materializeToReg(&rhs, "val");
    emitAsmWithComment(codeBlock, lhs.obj ? lhs.obj->name : "store-var-param",
                       "sw %s, 0(%s)", regName(valReg), regName(ptrReg));
    releaseMaterialized(&rhs, valReg);
    if (regGetVarHome(lhs.level, lhs.offset) == (RiscvReg)-1) {
      regUnpin(ptrReg);
      regFree(ptrReg);
    }
    return;
  }

  /* Case 2: Assigning to scalar local / param / function return slot */
  if (lhs.kind == VAL_ADDR) {
    RiscvReg home = regGetVarHome(lhs.level, lhs.offset);
    if (home != (RiscvReg)-1) {
      /* Variable lives directly in a RISC-V register (s1..s11)! */
      if (rhs.kind == VAL_REG && tryRetargetLastInsn(rhs.reg, home)) {
        regUnpin(rhs.reg);
        regFree(rhs.reg);
      } else {
        materializeIntoTargetReg(&rhs, home, lhs.obj ? lhs.obj->name : "assign-reg");
        valReleaseRegs(&rhs);
      }
      return;
    }

    /* Variable lives in stack frame slot (offset * 4) */
    {
      RiscvReg valReg = materializeToReg(&rhs, "val");
      if (lhs.level == 0) {
        emitStoreToFrame(valReg, REG_S0, lhs.offset * 4, lhs.obj ? lhs.obj->name : "store");
      } else {
        emitWalkStaticLink(lhs.level, REG_T6);
        emitStoreToFrame(valReg, REG_T6, lhs.offset * 4, lhs.obj ? lhs.obj->name : "store-outer");
      }
      regInvalidateVarCache(lhs.level, lhs.offset);
      if (rhs.kind == VAL_REG && valReg != REG_ZERO) {
        regBindCacheVar(valReg, lhs.obj, lhs.level, lhs.offset);
        regUnpin(valReg);
      } else {
        releaseMaterialized(&rhs, valReg);
      }
      return;
    }
  }

  /* Case 3: Assigning to array element */
  if (lhs.kind == VAL_INDEXED_ADDR) {
    int byteOff = (lhs.offset + lhs.extraOffset) * 4;
    RiscvReg valReg = materializeToReg(&rhs, "arr-val");

    if (lhs.level == 0) {
      if (lhs.hasIdxReg) {
        if (isImm12(byteOff)) {
          emitAsm(codeBlock, "slli t6, %s, 2", regName(lhs.idxReg));
          emitAsm(codeBlock, "add t6, s0, t6");
          emitAsmWithComment(codeBlock, "array store", "sw %s, %d(t6)", regName(valReg), byteOff);
        } else {
          RiscvReg addrReg = regAllocTemp("arr-addr");
          emitAsm(codeBlock, "slli %s, %s, 2", regName(addrReg), regName(lhs.idxReg));
          emitAsm(codeBlock, "add %s, s0, %s", regName(addrReg), regName(addrReg));
          emitStoreToFrame(valReg, addrReg, byteOff, "array store");
          regFree(addrReg);
        }
      } else {
        emitStoreToFrame(valReg, REG_S0, byteOff, "array const-store");
      }
    } else {
      RiscvReg addrReg = regAllocTemp("outer-arr-addr");
      emitWalkStaticLink(lhs.level, addrReg);
      if (lhs.hasIdxReg) {
        emitAsm(codeBlock, "slli t6, %s, 2", regName(lhs.idxReg));
        emitAsm(codeBlock, "add %s, %s, t6", regName(addrReg), regName(addrReg));
      }
      emitStoreToFrame(valReg, addrReg, byteOff, "outer array store");
      regFree(addrReg);
    }

    releaseMaterialized(&rhs, valReg);
    valReleaseRegs(&lhs);
  }
}

void genMultiST(int count) {
  ValDesc lhs[32];
  ValDesc rhs[32];
  int i;

  if (count <= 0) return;
  if (count == 1) {
    genST();
    return;
  }
  if (count > 32) count = 32;

  /* Pop RHS values and LHS targets in reverse order */
  for (i = count - 1; i >= 0; i--) {
    rhs[i] = valPop();
  }
  for (i = count - 1; i >= 0; i--) {
    lhs[i] = valPop();
  }

  /* Snapshot all non-constant RHS values into independent temp regs before any store */
  for (i = 0; i < count; i++) {
    if (rhs[i].kind != VAL_CONST && rhs[i].kind != VAL_REG) {
      RiscvReg tmp = regAllocTemp("multi-rhs");
      regPin(tmp);
      materializeIntoTargetReg(&rhs[i], tmp, "multi-rhs");
      valReleaseRegs(&rhs[i]);
      rhs[i].kind = VAL_REG;
      rhs[i].reg = tmp;
      rhs[i].isRefPtr = 0;
    }
  }

  /* Perform all stores simultaneously */
  for (i = 0; i < count; i++) {
    valPush(lhs[i]);
    valPush(rhs[i]);
    genST();
  }
}

void genCV(void) {
  ValDesc* top = valPeek();
  ValDesc copy;
  if (top == NULL) return;
  copy = *top;
  if (copy.kind == VAL_REG) {
    /* Materialize duplicate into fresh temp reg if ever needed */
    RiscvReg r = regAllocTemp("dup");
    regPin(r);
    emitAsm(codeBlock, "mv %s, %s", regName(r), regName(copy.reg));
    copy.reg = r;
  } else if (copy.kind == VAL_INDEXED_ADDR && copy.hasIdxReg) {
    regPin(copy.idxReg);
  }
  valPush(copy);
}

/* ------------------------------------------------------------------ */
/* Arithmetic & Unary ops (with constant folding + addi + shift)      */
/* ------------------------------------------------------------------ */

static int isPowerOfTwo(int x, int* shiftOut) {
  int s = 0;
  if (x <= 0 || (x & (x - 1)) != 0) return 0;
  while ((x >> s) > 1) s++;
  *shiftOut = s;
  return 1;
}

void genAD(void) {
  ValDesc rhs = valPop();
  ValDesc lhs = valPop();
  ValDesc res;
  memset(&res, 0, sizeof(res));

  /* Array address calculation: VAL_ADDR/VAL_INDEXED_ADDR + wordOffset */
  if (lhs.kind == VAL_ADDR || lhs.kind == VAL_INDEXED_ADDR) {
    res = lhs;
    if (res.kind == VAL_ADDR) {
      res.kind = VAL_INDEXED_ADDR;
      res.extraOffset = 0;
      res.hasIdxReg = 0;
    }
    if (rhs.kind == VAL_CONST) {
      res.extraOffset += rhs.constVal;
    } else {
      RiscvReg rr = materializeToReg(&rhs, "idx");
      if (!res.hasIdxReg) {
        if (rhs.kind == VAL_REG) {
          res.hasIdxReg = 1;
          res.idxReg = rr;
        } else {
          RiscvReg idxCopy = regAllocTemp("idx");
          regPin(idxCopy);
          emitAsm(codeBlock, "mv %s, %s", regName(idxCopy), regName(rr));
          releaseMaterialized(&rhs, rr);
          res.hasIdxReg = 1;
          res.idxReg = idxCopy;
        }
      } else {
        emitAsm(codeBlock, "add %s, %s, %s", regName(res.idxReg), regName(res.idxReg), regName(rr));
        releaseMaterialized(&rhs, rr);
      }
    }
    valPush(res);
    return;
  }

  /* Constant folding */
  if (getOptLevel() >= 1 && lhs.kind == VAL_CONST && rhs.kind == VAL_CONST) {
    res.kind = VAL_CONST;
    res.constVal = lhs.constVal + rhs.constVal;
    valPush(res);
    return;
  }

  /* Register + Immediate 12-bit -> addi */
  if (getOptLevel() >= 1 && rhs.kind == VAL_CONST && isImm12(rhs.constVal)) {
    RiscvReg rl = materializeToReg(&lhs, "add-l");
    RiscvReg dst = (lhs.kind == VAL_REG && regGetInfo(rl)->kind == RK_TEMP) ? rl : regAllocTemp("sum");
    if (dst != rl) regPin(dst);
    emitAsm(codeBlock, "addi %s, %s, %d", regName(dst), regName(rl), rhs.constVal);
    if (dst != rl) releaseMaterialized(&lhs, rl);
    res.kind = VAL_REG;
    res.reg = dst;
    valPush(res);
    return;
  }
  if (getOptLevel() >= 1 && lhs.kind == VAL_CONST && isImm12(lhs.constVal)) {
    RiscvReg rr = materializeToReg(&rhs, "add-r");
    RiscvReg dst = (rhs.kind == VAL_REG && regGetInfo(rr)->kind == RK_TEMP) ? rr : regAllocTemp("sum");
    if (dst != rr) regPin(dst);
    emitAsm(codeBlock, "addi %s, %s, %d", regName(dst), regName(rr), lhs.constVal);
    if (dst != rr) releaseMaterialized(&rhs, rr);
    res.kind = VAL_REG;
    res.reg = dst;
    valPush(res);
    return;
  }

  /* General reg + reg -> add */
  {
    RiscvReg rl = materializeToReg(&lhs, "add-l");
    RiscvReg rr = materializeToReg(&rhs, "add-r");
    RiscvReg dst;
    if (lhs.kind == VAL_REG && regGetInfo(rl)->kind == RK_TEMP) {
      dst = rl;
      emitAsm(codeBlock, "add %s, %s, %s", regName(dst), regName(rl), regName(rr));
      releaseMaterialized(&rhs, rr);
    } else if (rhs.kind == VAL_REG && regGetInfo(rr)->kind == RK_TEMP) {
      dst = rr;
      emitAsm(codeBlock, "add %s, %s, %s", regName(dst), regName(rl), regName(rr));
      releaseMaterialized(&lhs, rl);
    } else {
      dst = regAllocTemp("sum");
      regPin(dst);
      emitAsm(codeBlock, "add %s, %s, %s", regName(dst), regName(rl), regName(rr));
      releaseMaterialized(&lhs, rl);
      releaseMaterialized(&rhs, rr);
    }
    res.kind = VAL_REG;
    res.reg = dst;
    valPush(res);
  }
}

void genSB(void) {
  ValDesc rhs = valPop();
  ValDesc lhs = valPop();
  ValDesc res;
  memset(&res, 0, sizeof(res));

  if (getOptLevel() >= 1 && lhs.kind == VAL_CONST && rhs.kind == VAL_CONST) {
    res.kind = VAL_CONST;
    res.constVal = lhs.constVal - rhs.constVal;
    valPush(res);
    return;
  }

  if (getOptLevel() >= 1 && rhs.kind == VAL_CONST && isImm12(-rhs.constVal)) {
    RiscvReg rl = materializeToReg(&lhs, "sub-l");
    RiscvReg dst = (lhs.kind == VAL_REG && regGetInfo(rl)->kind == RK_TEMP) ? rl : regAllocTemp("diff");
    if (dst != rl) regPin(dst);
    emitAsm(codeBlock, "addi %s, %s, %d", regName(dst), regName(rl), -rhs.constVal);
    if (dst != rl) releaseMaterialized(&lhs, rl);
    res.kind = VAL_REG;
    res.reg = dst;
    valPush(res);
    return;
  }

  {
    RiscvReg rl = materializeToReg(&lhs, "sub-l");
    RiscvReg rr = materializeToReg(&rhs, "sub-r");
    RiscvReg dst;
    if (lhs.kind == VAL_REG && regGetInfo(rl)->kind == RK_TEMP) {
      dst = rl;
      emitAsm(codeBlock, "sub %s, %s, %s", regName(dst), regName(rl), regName(rr));
      releaseMaterialized(&rhs, rr);
    } else if (rhs.kind == VAL_REG && regGetInfo(rr)->kind == RK_TEMP) {
      dst = rr;
      emitAsm(codeBlock, "sub %s, %s, %s", regName(dst), regName(rl), regName(rr));
      releaseMaterialized(&lhs, rl);
    } else {
      dst = regAllocTemp("diff");
      regPin(dst);
      emitAsm(codeBlock, "sub %s, %s, %s", regName(dst), regName(rl), regName(rr));
      releaseMaterialized(&lhs, rl);
      releaseMaterialized(&rhs, rr);
    }
    res.kind = VAL_REG;
    res.reg = dst;
    valPush(res);
  }
}

void genML(void) {
  ValDesc rhs = valPop();
  ValDesc lhs = valPop();
  ValDesc res;
  int shift = 0;
  memset(&res, 0, sizeof(res));

  if (getOptLevel() >= 1 && lhs.kind == VAL_CONST && rhs.kind == VAL_CONST) {
    res.kind = VAL_CONST;
    res.constVal = lhs.constVal * rhs.constVal;
    valPush(res);
    return;
  }

  /* Identity & power-of-two optimizations */
  if (getOptLevel() >= 1 && rhs.kind == VAL_CONST && rhs.constVal == 1) { valPush(lhs); return; }
  if (getOptLevel() >= 1 && lhs.kind == VAL_CONST && lhs.constVal == 1) { valPush(rhs); return; }
  if (getOptLevel() >= 1 && ((rhs.kind == VAL_CONST && rhs.constVal == 0) ||
      (lhs.kind == VAL_CONST && lhs.constVal == 0))) {
    valReleaseRegs(&lhs);
    valReleaseRegs(&rhs);
    res.kind = VAL_CONST;
    res.constVal = 0;
    valPush(res);
    return;
  }
  if (getOptLevel() >= 1 && rhs.kind == VAL_CONST && isPowerOfTwo(rhs.constVal, &shift)) {
    RiscvReg rl = materializeToReg(&lhs, "mul-l");
    RiscvReg dst = (lhs.kind == VAL_REG && regGetInfo(rl)->kind == RK_TEMP) ? rl : regAllocTemp("prod");
    if (dst != rl) regPin(dst);
    emitAsm(codeBlock, "slli %s, %s, %d", regName(dst), regName(rl), shift);
    if (dst != rl) releaseMaterialized(&lhs, rl);
    res.kind = VAL_REG;
    res.reg = dst;
    valPush(res);
    return;
  }

  {
    RiscvReg rl = materializeToReg(&lhs, "mul-l");
    RiscvReg rr = materializeToReg(&rhs, "mul-r");
    RiscvReg dst;
    if (lhs.kind == VAL_REG && regGetInfo(rl)->kind == RK_TEMP) {
      dst = rl;
      emitAsm(codeBlock, "mul %s, %s, %s", regName(dst), regName(rl), regName(rr));
      releaseMaterialized(&rhs, rr);
    } else if (rhs.kind == VAL_REG && regGetInfo(rr)->kind == RK_TEMP) {
      dst = rr;
      emitAsm(codeBlock, "mul %s, %s, %s", regName(dst), regName(rl), regName(rr));
      releaseMaterialized(&lhs, rl);
    } else {
      dst = regAllocTemp("prod");
      regPin(dst);
      emitAsm(codeBlock, "mul %s, %s, %s", regName(dst), regName(rl), regName(rr));
      releaseMaterialized(&lhs, rl);
      releaseMaterialized(&rhs, rr);
    }
    res.kind = VAL_REG;
    res.reg = dst;
    valPush(res);
  }
}

void genDV(void) {
  ValDesc rhs = valPop();
  ValDesc lhs = valPop();
  ValDesc res;
  memset(&res, 0, sizeof(res));

  if (getOptLevel() >= 1 && lhs.kind == VAL_CONST && rhs.kind == VAL_CONST && rhs.constVal != 0) {
    res.kind = VAL_CONST;
    res.constVal = lhs.constVal / rhs.constVal;
    valPush(res);
    return;
  }

  {
    RiscvReg rl = materializeToReg(&lhs, "div-l");
    RiscvReg rr = materializeToReg(&rhs, "div-r");
    RiscvReg dst;
    if (lhs.kind == VAL_REG && regGetInfo(rl)->kind == RK_TEMP) {
      dst = rl;
      emitAsm(codeBlock, "div %s, %s, %s", regName(dst), regName(rl), regName(rr));
      releaseMaterialized(&rhs, rr);
    } else if (rhs.kind == VAL_REG && regGetInfo(rr)->kind == RK_TEMP) {
      dst = rr;
      emitAsm(codeBlock, "div %s, %s, %s", regName(dst), regName(rl), regName(rr));
      releaseMaterialized(&lhs, rl);
    } else {
      dst = regAllocTemp("quot");
      regPin(dst);
      emitAsm(codeBlock, "div %s, %s, %s", regName(dst), regName(rl), regName(rr));
      releaseMaterialized(&lhs, rl);
      releaseMaterialized(&rhs, rr);
    }
    res.kind = VAL_REG;
    res.reg = dst;
    valPush(res);
  }
}

void genNEG(void) {
  ValDesc v = valPop();
  ValDesc res;
  memset(&res, 0, sizeof(res));

  if (v.kind == VAL_CONST) {
    res.kind = VAL_CONST;
    res.constVal = -v.constVal;
    valPush(res);
    return;
  }
  {
    RiscvReg r = materializeToReg(&v, "neg-src");
    RiscvReg dst = (v.kind == VAL_REG && regGetInfo(r)->kind == RK_TEMP) ? r : regAllocTemp("neg");
    if (dst != r) {
      regPin(dst);
      emitAsm(codeBlock, "neg %s, %s", regName(dst), regName(r));
      releaseMaterialized(&v, r);
    } else {
      emitAsm(codeBlock, "neg %s, %s", regName(dst), regName(r));
    }
    res.kind = VAL_REG;
    res.reg = dst;
    valPush(res);
  }
}

/* ------------------------------------------------------------------ */
/* Comparisons & Conditional / Unconditional Branches                 */
/* ------------------------------------------------------------------ */

static void emitCmp(CmpOp op) {
  ValDesc rhs = valPop();
  ValDesc lhs = valPop();
  ValDesc res;
  memset(&res, 0, sizeof(res));
  res.kind = VAL_CMP;
  res.cmpOp = op;

  if (getOptLevel() >= 1 && lhs.kind == VAL_CONST && rhs.kind == VAL_CONST) {
    int a = lhs.constVal, b = rhs.constVal;
    res.cmpConstValid = 1;
    switch (op) {
    case CMP_EQ: res.cmpStaticResult = (a == b); break;
    case CMP_NE: res.cmpStaticResult = (a != b); break;
    case CMP_LT: res.cmpStaticResult = (a < b);  break;
    case CMP_LE: res.cmpStaticResult = (a <= b); break;
    case CMP_GT: res.cmpStaticResult = (a > b);  break;
    case CMP_GE: res.cmpStaticResult = (a >= b); break;
    }
    valPush(res);
    return;
  }

  /* Defer branch instruction directly into genFJ() */
  res.cmpConstValid = 0;
  res.cmpLhsReg = materializeToReg(&lhs, "cmp-l");
  if (getOptLevel() >= 1 && rhs.kind == VAL_CONST && rhs.constVal == 0) {
    res.cmpRhsIsConst = 1;
    res.cmpRhsConst = 0;
    res.cmpRhsReg = REG_ZERO;
  } else {
    res.cmpRhsIsConst = 0;
    res.cmpRhsReg = materializeToReg(&rhs, "cmp-r");
  }
  valPush(res);
}

void genEQ(void) { emitCmp(CMP_EQ); }
void genNE(void) { emitCmp(CMP_NE); }
void genLT(void) { emitCmp(CMP_LT); }
void genLE(void) { emitCmp(CMP_LE); }
void genGT(void) { emitCmp(CMP_GT); }
void genGE(void) { emitCmp(CMP_GE); }

Instruction* genJ(CodeAddress label) {
  regInvalidateAllCaches();
  return emitJump(codeBlock, "j", label);
}

Instruction* genFJ(CodeAddress label) {
  ValDesc cond = valPop();
  Instruction* jmp = NULL;
  char prefix[96];

  if (cond.kind == VAL_CMP) {
    if (cond.cmpConstValid) {
      if (!cond.cmpStaticResult)
        jmp = emitJump(codeBlock, "j", label);
      else
        jmp = emitJump(codeBlock, "# always true", label); /* never taken placeholder */
      if (jmp != NULL) jmp->savedValTop = valTop;
      regInvalidateAllCaches();
      return jmp;
    }

    const char* rl = regName(cond.cmpLhsReg);
    const char* rr = regName(cond.cmpRhsReg);
    /* Branch when condition is FALSE (inverse condition) */
    switch (cond.cmpOp) {
    case CMP_EQ: snprintf(prefix, sizeof(prefix), "bne %s, %s", rl, rr); break;
    case CMP_NE: snprintf(prefix, sizeof(prefix), "beq %s, %s", rl, rr); break;
    case CMP_LT: snprintf(prefix, sizeof(prefix), "bge %s, %s", rl, rr); break;
    case CMP_GE: snprintf(prefix, sizeof(prefix), "blt %s, %s", rl, rr); break;
    case CMP_GT: snprintf(prefix, sizeof(prefix), "ble %s, %s", rl, rr); break;
    case CMP_LE: snprintf(prefix, sizeof(prefix), "bgt %s, %s", rl, rr); break;
    }
    valReleaseRegs(&cond);
    regInvalidateAllCaches();
    jmp = emitJump(codeBlock, prefix, label);
    if (jmp != NULL) jmp->savedValTop = valTop;
    return jmp;
  }

  {
    RiscvReg cr = materializeToReg(&cond, "cond");
    snprintf(prefix, sizeof(prefix), "beq %s, zero", regName(cr));
    valReleaseRegs(&cond);
    regInvalidateAllCaches();
    jmp = emitJump(codeBlock, prefix, label);
    if (jmp != NULL) jmp->savedValTop = valTop;
    return jmp;
  }
}

void updateJ(Instruction* jmp, CodeAddress label) {
  regInvalidateAllCaches();
  if (jmp == NULL) return;
  jmp->target = label;
  markTargetLabel(codeBlock, label, NULL);
}

void updateFJ(Instruction* jmp, CodeAddress label) {
  regInvalidateAllCaches();
  if (jmp == NULL) return;
  while (valTop > jmp->savedValTop) {
    ValDesc extra = valPop();
    valReleaseRegs(&extra);
  }
  if (strcmp(jmp->prefix, "# always true") == 0) {
    jmp->kind = ASM_COMMENT;
    snprintf(jmp->text, sizeof(jmp->text), "# (const branch always true)");
    return;
  }
  jmp->target = label;
  markTargetLabel(codeBlock, label, NULL);
}

CodeAddress getCurrentCodeAddress(void) {
  regInvalidateAllCaches();
  return codeBlock->codeSize;
}

/* ------------------------------------------------------------------ */
/* Predefined RARS I/O (ecall 1, 5, 11, 12)                           */
/* ------------------------------------------------------------------ */

int isPredefinedFunction(Object* func) {
  return ((func == readiFunction) || (func == readcFunction));
}

int isPredefinedProcedure(Object* proc) {
  return ((proc == writeiProcedure) || (proc == writecProcedure) || (proc == writelnProcedure));
}

void genPredefinedProcedureCall(Object* proc) {
  if (proc == writeiProcedure) genWRI();
  else if (proc == writecProcedure) genWRC();
  else if (proc == writelnProcedure) genWLN();
}

void genPredefinedFunctionCall(Object* func) {
  if (func == readiFunction) genRI();
  else if (func == readcFunction) genRC();
}

void genRI(void) {
  ValDesc res;
  RiscvReg dst = regAllocTemp("readi");
  regPin(dst);
  emitAsmWithComment(codeBlock, "READI -> a0", "li a7, 5");
  emitAsm(codeBlock, "ecall");
  emitAsm(codeBlock, "mv %s, a0", regName(dst));
  memset(&res, 0, sizeof(res));
  res.kind = VAL_REG;
  res.reg = dst;
  valPush(res);
}

void genRC(void) {
  ValDesc res;
  RiscvReg dst = regAllocTemp("readc");
  regPin(dst);
  emitAsmWithComment(codeBlock, "READC -> a0", "li a7, 12");
  emitAsm(codeBlock, "ecall");
  emitAsm(codeBlock, "mv %s, a0", regName(dst));
  memset(&res, 0, sizeof(res));
  res.kind = VAL_REG;
  res.reg = dst;
  valPush(res);
}

void genWRI(void) {
  ValDesc v = valPop();
  materializeIntoTargetReg(&v, REG_A0, "arg -> a0");
  valReleaseRegs(&v);
  emitAsmWithComment(codeBlock, "WRITEI(a0)", "li a7, 1");
  emitAsm(codeBlock, "ecall");
}

void genWRC(void) {
  ValDesc v = valPop();
  materializeIntoTargetReg(&v, REG_A0, "char -> a0");
  valReleaseRegs(&v);
  emitAsmWithComment(codeBlock, "WRITEC(a0)", "li a7, 11");
  emitAsm(codeBlock, "ecall");
}

void genWLN(void) {
  emitAsmWithComment(codeBlock, "WRITELN ('\\n')", "li a0, 10");
  emitAsm(codeBlock, "li a7, 11");
  emitAsm(codeBlock, "ecall");
}
