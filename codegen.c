/*
 * @copyright (c) 2008, Hedspi, Hanoi University of Technology
 * @author Huu-Duc Nguyen
 * @version 2.0 (Direct Register-Based RV32IM Target)
 *
 * Core codegen: scope/block prologue-epilogue, variable/address resolution,
 * compile-time value stack, and subprogram calls with ABI argument registers.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "reader.h"
#include "codegen-internal.h"

#define CODE_SIZE 50000

extern SymTab* symtab;

CodeBlock* codeBlock;

ValDesc valStack[MAX_VAL_STACK];
int valTop = 0;

CallCtx callStack[MAX_CALL_STACK];
int callTop = 0;

ActiveBlockInfo blockStack[MAX_SCOPE_TRACK];
int blockTop = 0;

static Scope* prologuedScopes[MAX_SCOPE_TRACK];
static int prologuedCount = 0;
static char lastScopeName[64] = "main";

int emitRegTraceComments = 0;
static int currentOptLevel = 2;

void setOptLevel(int level) {
  if (level < 0) level = 0;
  if (level > 2) level = 2;
  currentOptLevel = level;
}

int getOptLevel(void) {
  return currentOptLevel;
}

/* ------------------------------------------------------------------ */
/* Compile-time value stack & low-level RISC-V helpers                */
/* ------------------------------------------------------------------ */

void valPush(ValDesc v) {
  if (valTop >= MAX_VAL_STACK) {
    fprintf(stderr, "Compile-time value stack overflow\n");
    exit(1);
  }
  valStack[valTop++] = v;
}

ValDesc valPop(void) {
  if (valTop <= 0) {
    fprintf(stderr, "Compile-time value stack underflow\n");
    exit(1);
  }
  return valStack[--valTop];
}

ValDesc* valPeek(void) {
  if (valTop <= 0) return NULL;
  return &valStack[valTop - 1];
}

void valReleaseRegs(ValDesc* v) {
  if (v->kind == VAL_REG) {
    regUnpin(v->reg);
    regFree(v->reg);
  } else if (v->kind == VAL_INDEXED_ADDR && v->hasIdxReg) {
    regUnpin(v->idxReg);
    regFree(v->idxReg);
  } else if (v->kind == VAL_CMP && !v->cmpConstValid) {
    if (v->cmpLhsReg >= 0) { regUnpin(v->cmpLhsReg); regFree(v->cmpLhsReg); }
    if (!v->cmpRhsIsConst && v->cmpRhsReg >= 0) { regUnpin(v->cmpRhsReg); regFree(v->cmpRhsReg); }
  }
}

int isImm12(int val) {
  return (val >= -2048 && val <= 2047);
}

void emitAddImmSafe(RiscvReg dst, RiscvReg src, int imm, const char* comment) {
  if (imm == 0) {
    if (dst != src) emitAsmWithComment(codeBlock, comment, "mv %s, %s", regName(dst), regName(src));
    return;
  }
  if (isImm12(imm)) {
    emitAsmWithComment(codeBlock, comment, "addi %s, %s, %d", regName(dst), regName(src), imm);
  } else {
    emitAsm(codeBlock, "li t6, %d", imm);
    emitAsmWithComment(codeBlock, comment, "add %s, %s, t6", regName(dst), regName(src));
  }
}

void emitWalkStaticLink(int level, RiscvReg dstReg) {
  int k;
  if (level == 0) {
    if (dstReg != REG_S0) emitAsm(codeBlock, "mv %s, s0", regName(dstReg));
    return;
  }
  emitAsm(codeBlock, "lw %s, 12(s0)", regName(dstReg));
  for (k = 1; k < level; k++) {
    emitAsm(codeBlock, "lw %s, 12(%s)", regName(dstReg), regName(dstReg));
  }
}

void emitLoadFromFrame(RiscvReg dst, RiscvReg base, int byteOffset, const char* comment) {
  if (isImm12(byteOffset)) {
    emitAsmWithComment(codeBlock, comment, "lw %s, %d(%s)", regName(dst), byteOffset, regName(base));
  } else {
    emitAsm(codeBlock, "li t6, %d", byteOffset);
    emitAsm(codeBlock, "add t6, %s, t6", regName(base));
    emitAsmWithComment(codeBlock, comment, "lw %s, 0(t6)", regName(dst));
  }
}

void emitStoreToFrame(RiscvReg src, RiscvReg base, int byteOffset, const char* comment) {
  if (isImm12(byteOffset)) {
    emitAsmWithComment(codeBlock, comment, "sw %s, %d(%s)", regName(src), byteOffset, regName(base));
  } else {
    emitAsm(codeBlock, "li t6, %d", byteOffset);
    emitAsm(codeBlock, "add t6, %s, t6", regName(base));
    emitAsmWithComment(codeBlock, comment, "sw %s, 0(t6)", regName(src));
  }
}

RiscvReg materializeToReg(ValDesc* v, const char* desc) {
  RiscvReg r;
  char statusBuf[160];

  if (v->kind == VAL_REG) {
    return v->reg;
  }

  if (v->kind == VAL_CONST) {
    if (currentOptLevel >= 1 && v->constVal == 0) return REG_ZERO;
    if (currentOptLevel >= 1) {
      r = regFindCachedConst(v->constVal);
      if (r != (RiscvReg)-1) {
        regPin(r);
        return r;
      }
    }
    r = regAllocTemp(desc);
    regPin(r);
    if (currentOptLevel >= 1) regBindCacheConst(r, v->constVal);
    if (emitRegTraceComments) {
      regFormatInlineStatus(statusBuf, sizeof(statusBuf));
      emitAsmWithComment(codeBlock, statusBuf, "li %s, %d", regName(r), v->constVal);
    } else {
      emitAsm(codeBlock, "li %s, %d", regName(r), v->constVal);
    }
    return r;
  }

  if (v->kind == VAL_VAR) {
    RiscvReg home = regGetVarHome(v->level, v->offset);
    if (home != (RiscvReg)-1) {
      return home;
    }
    if (currentOptLevel >= 1) {
      r = regFindCachedVar(v->level, v->offset);
      if (r != (RiscvReg)-1) {
        regPin(r);
        return r;
      }
    }
    r = regAllocTemp(desc);
    regPin(r);
    if (v->level == 0) {
      emitLoadFromFrame(r, REG_S0, v->offset * 4,
                        v->obj ? v->obj->name : "local");
    } else {
      emitWalkStaticLink(v->level, REG_T6);
      emitLoadFromFrame(r, REG_T6, v->offset * 4,
                        v->obj ? v->obj->name : "outer-var");
    }
    if (currentOptLevel >= 1) regBindCacheVar(r, v->obj, v->level, v->offset);
    return r;
  }

  if (v->kind == VAL_ADDR) {
    r = regAllocTemp("addr");
    regPin(r);
    if (v->level == 0) {
      emitAddImmSafe(r, REG_S0, v->offset * 4, v->obj ? v->obj->name : "addr");
    } else {
      emitWalkStaticLink(v->level, r);
      emitAddImmSafe(r, r, v->offset * 4, v->obj ? v->obj->name : "outer-addr");
    }
    return r;
  }

  if (v->kind == VAL_INDEXED_ADDR) {
    int byteOff = (v->offset + v->extraOffset) * 4;
    r = regAllocTemp("elem-addr");
    regPin(r);
    if (v->level == 0) {
      emitAddImmSafe(r, REG_S0, byteOff, NULL);
    } else {
      emitWalkStaticLink(v->level, r);
      emitAddImmSafe(r, r, byteOff, NULL);
    }
    if (v->hasIdxReg) {
      emitAsm(codeBlock, "slli t6, %s, 2", regName(v->idxReg));
      emitAsm(codeBlock, "add %s, %s, t6", regName(r), regName(r));
    }
    return r;
  }

  return REG_T0;
}

void releaseMaterialized(ValDesc* orig, RiscvReg r) {
  const RegInfo* info;
  if (r < 0 || r >= NUM_RISCV_REGS) return;
  info = regGetInfo(r);
  if (info == NULL || info->kind == RK_RESERVED || info->kind == RK_VAR) return;
  regUnpin(r);
  if (orig != NULL && (orig->kind == VAL_VAR || orig->kind == VAL_CONST)) {
    /* Leave unpinned in RK_CACHE_VAR / RK_CONST so subsequent reads can reuse it */
    return;
  }
  regFree(r);
}

void materializeIntoTargetReg(ValDesc* v, RiscvReg targetReg, const char* comment) {
  if (v->kind == VAL_CONST) {
    if (v->constVal == 0)
      emitAsmWithComment(codeBlock, comment, "mv %s, zero", regName(targetReg));
    else
      emitAsmWithComment(codeBlock, comment, "li %s, %d", regName(targetReg), v->constVal);
    return;
  }
  if (v->kind == VAL_VAR) {
    RiscvReg home = regGetVarHome(v->level, v->offset);
    if (home != (RiscvReg)-1) {
      if (home != targetReg)
        emitAsmWithComment(codeBlock, comment, "mv %s, %s", regName(targetReg), regName(home));
      return;
    }
    RiscvReg cached = regFindCachedVar(v->level, v->offset);
    if (cached != (RiscvReg)-1) {
      if (cached != targetReg)
        emitAsmWithComment(codeBlock, comment, "mv %s, %s", regName(targetReg), regName(cached));
      return;
    }
    if (v->level == 0) {
      emitLoadFromFrame(targetReg, REG_S0, v->offset * 4, comment);
    } else {
      emitWalkStaticLink(v->level, REG_T6);
      emitLoadFromFrame(targetReg, REG_T6, v->offset * 4, comment);
    }
    return;
  }
  if (v->kind == VAL_REG) {
    if (v->reg != targetReg)
      emitAsmWithComment(codeBlock, comment, "mv %s, %s", regName(targetReg), regName(v->reg));
    return;
  }
  {
    RiscvReg r = materializeToReg(v, "tmp");
    if (r != targetReg)
      emitAsmWithComment(codeBlock, comment, "mv %s, %s", regName(targetReg), regName(r));
    regUnpin(r);
    regFree(r);
  }
}

/* ------------------------------------------------------------------ */
/* Scope / block management & nested level                            */
/* ------------------------------------------------------------------ */

int computeNestedLevel(Scope* scope) {
  int level = 0;
  Scope* tmp = symtab->currentScope;
  while (tmp != scope) {
    tmp = tmp->outer;
    level ++;
  }
  return level;
}

static int hasScopePrologue(Scope* s) {
  int i;
  for (i = 0; i < prologuedCount; i++) {
    if (prologuedScopes[i] == s) return 1;
  }
  return 0;
}

static int isLeafScope(Scope* scope) {
  ObjectNode* node;
  if (scope == NULL) return 1;
  for (node = scope->objList; node != NULL; node = node->next) {
    if (node->object->kind == OBJ_FUNCTION || node->object->kind == OBJ_PROCEDURE)
      return 0;
  }
  return 1;
}

static void emitBlockPrologue(Scope* scope, int baseFrameWords) {
  Object* owner = scope->owner;
  int isProgram = (owner != NULL && owner->kind == OBJ_PROGRAM);
  int isLeaf = (currentOptLevel >= 2) ? isLeafScope(scope) : 0;
  int savedCount, frameBytes, i;
  char lblName[64];

  if (prologuedCount < MAX_SCOPE_TRACK)
    prologuedScopes[prologuedCount++] = scope;

  snprintf(lastScopeName, sizeof(lastScopeName), "%s",
           (owner != NULL && owner->name[0] != '\0') ? owner->name : "main");

  regSetupScope(scope, isLeaf);
  savedCount = regGetScopeSavedCount();
  frameBytes = (baseFrameWords + savedCount) * 4;

  if (blockTop < MAX_SCOPE_TRACK) {
    blockStack[blockTop].scope = scope;
    blockStack[blockTop].frameBytes = frameBytes;
    blockStack[blockTop].isLeaf = isLeaf;
    blockStack[blockTop].isProgram = isProgram;
    blockTop++;
  }

  /* Name subprogram labels nicely */
  if (owner != NULL && !isProgram) {
    CodeAddress entryAddr = (owner->kind == OBJ_FUNCTION)
      ? owner->funcAttrs->codeAddress
      : owner->procAttrs->codeAddress;
    snprintf(lblName, sizeof(lblName), "%s_%s_%d",
             owner->kind == OBJ_FUNCTION ? "func" : "proc",
             owner->name, entryAddr);
    markTargetLabel(codeBlock, entryAddr, lblName);
  }

  emitComment(codeBlock, "\n# ==== %s: %s (%s) ====",
              isProgram ? "PROGRAM" : (owner->kind == OBJ_FUNCTION ? "FUNCTION" : "PROCEDURE"),
              owner != NULL ? owner->name : "?",
              isLeaf ? "leaf -> scalar vars in registers s1..s11" : "non-leaf -> vars in stack frame");

  if (emitRegTraceComments) {
    /* Emit static register allocation map comment */
    int bCount = regGetScopeBindingCount();
    if (bCount > 0) {
      char line[256];
      size_t pos = (size_t)snprintf(line, sizeof(line), "# RegAlloc: ");
      for (i = 0; i < bCount && pos < sizeof(line) - 24; i++) {
        const VarRegBinding* b = regGetScopeBinding(i);
        pos += (size_t)snprintf(line + pos, sizeof(line) - pos, "%s->%s(%s) ",
                                regName(b->reg), b->obj->name,
                                b->isRefParam ? "var-ptr" : (b->isParam ? "param" : "local"));
      }
      emitComment(codeBlock, "%s", line);
    } else {
      emitComment(codeBlock, "# RegAlloc: memory-backed frame (subprograms present)");
    }
  }

  /* Allocate hardware stack frame (sp grows downward) */
  emitAddImmSafe(REG_SP, REG_SP, -frameBytes, "alloc RISC-V stack frame");

  if (!isProgram) {
    emitStoreToFrame(REG_S0, REG_SP, 4, "save caller fp (s0)");
    emitStoreToFrame(REG_RA, REG_SP, 8, "save return address (ra)");
    emitStoreToFrame(REG_T6, REG_SP, 12, "save static link (t6)");
  }
  emitAsmWithComment(codeBlock, "set frame pointer s0 = sp", "mv s0, sp");

  if (!isProgram) {
    /* Save callee-saved s-registers used by this subprogram */
    for (i = 0; i < savedCount; i++) {
      RiscvReg sr = regGetScopeSavedReg(i);
      emitStoreToFrame(sr, REG_S0, (baseFrameWords + i) * 4, "save callee-saved reg");
    }

    /* Receive incoming ABI arguments a0..a7 into parameter homes */
    ObjectNode* pList = (owner->kind == OBJ_FUNCTION)
      ? owner->funcAttrs->paramList
      : owner->procAttrs->paramList;
    int pIdx = 0;
    for (; pList != NULL; pList = pList->next, pIdx++) {
      Object* param = pList->object;
      int pOff = param->paramAttrs->localOffset;
      RiscvReg pReg = regGetVarHome(0, pOff);
      if (pIdx < 8) {
        RiscvReg argReg = (RiscvReg)(REG_A0 + pIdx);
        if (pReg != (RiscvReg)-1) {
          emitAsmWithComment(codeBlock, param->name, "mv %s, %s", regName(pReg), regName(argReg));
        } else {
          emitStoreToFrame(argReg, REG_S0, pOff * 4, param->name);
        }
      } else {
        /* Extra args (>8) passed on caller stack just above frameBytes */
        int callerArgByte = frameBytes + (pIdx - 8) * 4;
        if (pReg != (RiscvReg)-1) {
          emitLoadFromFrame(pReg, REG_S0, callerArgByte, param->name);
        } else {
          emitLoadFromFrame(REG_T6, REG_S0, callerArgByte, param->name);
          emitStoreToFrame(REG_T6, REG_S0, pOff * 4, param->name);
        }
      }
    }
  }
}

/* ------------------------------------------------------------------ */
/* Variable, parameter, return-value entrypoints called by parser.c   */
/* ------------------------------------------------------------------ */

void genVariableAddress(Object* var) {
  genLA(computeNestedLevel(VARIABLE_SCOPE(var)), VARIABLE_OFFSET(var));
  if (valTop > 0) valStack[valTop - 1].obj = var;
}

void genVariableValue(Object* var) {
  genLV(computeNestedLevel(VARIABLE_SCOPE(var)), VARIABLE_OFFSET(var));
  if (valTop > 0) valStack[valTop - 1].obj = var;
}

void genParameterAddress(Object* param) {
  genLA(computeNestedLevel(PARAMETER_SCOPE(param)), PARAMETER_OFFSET(param));
  if (valTop > 0) valStack[valTop - 1].obj = param;
}

void genParameterValue(Object* param) {
  genLV(computeNestedLevel(PARAMETER_SCOPE(param)), PARAMETER_OFFSET(param));
  if (valTop > 0) {
    valStack[valTop - 1].obj = param;
    valStack[valTop - 1].isRefPtr = (param->paramAttrs->kind == PARAM_REFERENCE);
  }
}

void genReturnValueAddress(Object* func) {
  genLA(computeNestedLevel(FUNCTION_SCOPE(func)), RETURN_VALUE_OFFSET);
  if (valTop > 0) valStack[valTop - 1].obj = func;
}

void genReturnValueValue(Object* func) {
  genLV(computeNestedLevel(FUNCTION_SCOPE(func)), RETURN_VALUE_OFFSET);
  if (valTop > 0) valStack[valTop - 1].obj = func;
}

void genLA(int level, int offset) {
  ValDesc v;
  memset(&v, 0, sizeof(v));
  v.kind = VAL_ADDR;
  v.level = level;
  v.offset = offset;
  valPush(v);
}

void genLV(int level, int offset) {
  ValDesc v;
  memset(&v, 0, sizeof(v));
  v.kind = VAL_VAR;
  v.level = level;
  v.offset = offset;
  valPush(v);
}

void genLC(WORD constant) {
  ValDesc v;
  memset(&v, 0, sizeof(v));
  v.kind = VAL_CONST;
  v.constVal = constant;
  valPush(v);
}

void genINT(int delta) {
  if (!hasScopePrologue(symtab->currentScope)) {
    emitBlockPrologue(symtab->currentScope, delta);
  } else {
    /* Call preparation: mark start of call arguments on valStack */
    if (callTop < MAX_CALL_STACK) {
      callStack[callTop++].argStartIdx = valTop;
    }
  }
}

void genDCT(int delta) {
  if (callTop > 0 && delta >= RESERVED_WORDS) {
    /* End of call arguments preparation — handled in genProcedureCall/genFunctionCall */
    return;
  }
  /* End of FOR loop: pop leftover loop variable VAL_ADDR */
  if (delta == 1 && valTop > 0) {
    ValDesc leftover = valPop();
    valReleaseRegs(&leftover);
  }
}

/* ------------------------------------------------------------------ */
/* Subprogram calls & returns                                         */
/* ------------------------------------------------------------------ */

static void emitSubprogCall(Object* subprog, int isFunction) {
  int paramCount = isFunction ? subprog->funcAttrs->paramCount : subprog->procAttrs->paramCount;
  ObjectNode* paramList = isFunction ? subprog->funcAttrs->paramList : subprog->procAttrs->paramList;
  CodeAddress targetAddr = isFunction ? subprog->funcAttrs->codeAddress : subprog->procAttrs->codeAddress;
  int level = computeNestedLevel(isFunction ? subprog->funcAttrs->scope->outer : subprog->procAttrs->scope->outer);

  int argBase = (callTop > 0) ? callStack[--callTop].argStartIdx : (valTop - paramCount);
  ValDesc args[32];
  int i;

  /* Track leaf s-reg variables passed by VAR so we flush before & reload after call */
  struct { RiscvReg reg; int byteOff; } refReloads[16];
  int refReloadCount = 0;

  /* Collect caller-saved live pinned temp regs below argBase */
  RiscvReg liveTemps[16];
  int liveTempCount;

  if (argBase + paramCount != valTop) {
    /* Safety fallback */
    argBase = valTop - paramCount;
  }

  for (i = paramCount - 1; i >= 0; i--) {
    args[i] = valPop();
  }

  /* Flush any leaf s-reg passed by VAR before setting up arguments */
  {
    ObjectNode* pNode = paramList;
    for (i = 0; i < paramCount && pNode != NULL; i++, pNode = pNode->next) {
      if (pNode->object->paramAttrs->kind == PARAM_REFERENCE &&
          args[i].kind == VAL_ADDR) {
        RiscvReg home = regGetVarHome(args[i].level, args[i].offset);
        if (home != (RiscvReg)-1) {
          emitStoreToFrame(home, REG_S0, args[i].offset * 4, "flush var-arg to frame");
          if (refReloadCount < 16) {
            refReloads[refReloadCount].reg = home;
            refReloads[refReloadCount].byteOff = args[i].offset * 4;
            refReloadCount++;
          }
        }
      }
    }
  }

  /* Collect live pinned temps ONLY from expressions below this call (exclude args) */
  liveTempCount = 0;
  for (i = 0; i < valTop && liveTempCount < 16; i++) {
    if (valStack[i].kind == VAL_REG && regGetInfo(valStack[i].reg)->kind == RK_TEMP) {
      int dup = 0, j;
      for (j = 0; j < liveTempCount; j++) {
        if (liveTemps[j] == valStack[i].reg) { dup = 1; break; }
      }
      if (!dup) liveTemps[liveTempCount++] = valStack[i].reg;
    } else if (valStack[i].kind == VAL_INDEXED_ADDR && valStack[i].hasIdxReg &&
               regGetInfo(valStack[i].idxReg)->kind == RK_TEMP) {
      int dup = 0, j;
      for (j = 0; j < liveTempCount; j++) {
        if (liveTemps[j] == valStack[i].idxReg) { dup = 1; break; }
      }
      if (!dup) liveTemps[liveTempCount++] = valStack[i].idxReg;
    }
  }
  if (liveTempCount > 0) {
    emitAddImmSafe(REG_SP, REG_SP, -liveTempCount * 4, "save live temps across call");
    for (i = 0; i < liveTempCount; i++) {
      emitStoreToFrame(liveTemps[i], REG_SP, i * 4, "save live temp");
    }
  }

  /* Push extra stack arguments (>8) if any */
  int stackArgs = (paramCount > 8) ? (paramCount - 8) : 0;
  if (stackArgs > 0) {
    emitAddImmSafe(REG_SP, REG_SP, -stackArgs * 4, "push stack args");
    for (i = 8; i < paramCount; i++) {
      RiscvReg r = materializeToReg(&args[i], "arg");
      emitStoreToFrame(r, REG_SP, (i - 8) * 4, "stack arg");
      valReleaseRegs(&args[i]);
    }
  }

  /* Put first 8 arguments into a0..a7 */
  {
    ObjectNode* pNode = paramList;
    int limit = (paramCount < 8) ? paramCount : 8;
    for (i = 0; i < limit && pNode != NULL; i++, pNode = pNode->next) {
      RiscvReg dst = (RiscvReg)(REG_A0 + i);
      if (pNode->object->paramAttrs->kind == PARAM_REFERENCE &&
          args[i].kind == VAL_VAR && args[i].isRefPtr) {
        /* Re-passing a VAR param by VAR: copy pointer directly */
        materializeIntoTargetReg(&args[i], dst, pNode->object->name);
      } else {
        materializeIntoTargetReg(&args[i], dst, pNode->object->name);
      }
      valReleaseRegs(&args[i]);
    }
  }

  /* Compute Static Link in t6 before call */
  if (level == 0) {
    emitAsmWithComment(codeBlock, "static link -> current s0", "mv t6, s0");
  } else {
    emitWalkStaticLink(level, REG_T6);
  }

  emitJal(codeBlock, targetAddr, subprog->name);

  if (stackArgs > 0) {
    emitAddImmSafe(REG_SP, REG_SP, stackArgs * 4, "pop stack args");
  }

  regInvalidateAllCaches();

  if (liveTempCount > 0) {
    for (i = 0; i < liveTempCount; i++) {
      emitLoadFromFrame(liveTemps[i], REG_SP, i * 4, "restore live temp");
    }
    emitAddImmSafe(REG_SP, REG_SP, liveTempCount * 4, "pop saved temps");
  }

  /* Reload any leaf s-reg variables that were passed by VAR */
  for (i = 0; i < refReloadCount; i++) {
    emitLoadFromFrame(refReloads[i].reg, REG_S0, refReloads[i].byteOff, "reload var-arg");
  }

  if (isFunction) {
    ValDesc res;
    RiscvReg resReg = regAllocTemp("call-ret");
    regPin(resReg);
    emitAsmWithComment(codeBlock, subprog->name, "mv %s, a0", regName(resReg));
    memset(&res, 0, sizeof(res));
    res.kind = VAL_REG;
    res.reg = resReg;
    valPush(res);
  }
}

void genProcedureCall(Object* proc) {
  emitSubprogCall(proc, 0);
}

void genFunctionCall(Object* func) {
  emitSubprogCall(func, 1);
}

void genCALL(int level, CodeAddress label) {
  if (level == 0) emitAsm(codeBlock, "mv t6, s0");
  else emitWalkStaticLink(level, REG_T6);
  emitJal(codeBlock, label, NULL);
  regInvalidateAllCaches();
}

static void emitBlockEpilogue(int isFunction) {
  ActiveBlockInfo info;
  int savedCount, baseFrameWords, i;

  if (blockTop <= 0) return;
  info = blockStack[--blockTop];
  savedCount = regGetScopeSavedCount();
  baseFrameWords = info.frameBytes / 4 - savedCount;

  if (isFunction) {
    emitLoadFromFrame(REG_A0, REG_S0, 0, "return value -> a0");
  }

  /* Restore callee-saved s-registers */
  for (i = 0; i < savedCount; i++) {
    RiscvReg sr = regGetScopeSavedReg(i);
    emitLoadFromFrame(sr, REG_S0, (baseFrameWords + i) * 4, "restore callee-saved reg");
  }

  emitLoadFromFrame(REG_RA, REG_S0, 8, "restore ra");
  emitLoadFromFrame(REG_S0, REG_S0, 4, "restore caller s0");
  emitAddImmSafe(REG_SP, REG_SP, info.frameBytes, "deallocate frame");
  emitAsm(codeBlock, "ret");

  /* Restore caller scope register info in case outer statements follow */
  if (blockTop > 0) {
    ActiveBlockInfo* parent = &blockStack[blockTop - 1];
    regSetupScope(parent->scope, parent->isLeaf);
  } else {
    regInit();
  }
}

void genEP(void) {
  emitBlockEpilogue(0);
}

void genEF(void) {
  emitBlockEpilogue(1);
}

void genHL(void) {
  emitAsmWithComment(codeBlock, "exit program", "li a7, 10");
  emitAsm(codeBlock, "ecall");
  if (blockTop > 0) blockTop--;
}

/* ------------------------------------------------------------------ */
/* Lifecycle & serialization                                          */
/* ------------------------------------------------------------------ */

void initCodeBuffer(void) {
  codeBlock = createCodeBlock(CODE_SIZE);
  valTop = 0;
  callTop = 0;
  blockTop = 0;
  prologuedCount = 0;
  regInit();
}

void printCodeBuffer(void) {
  printCodeBlock(codeBlock);
}

void cleanCodeBuffer(void) {
  freeCodeBlock(codeBlock);
}

void setRegTraceMode(int enabled) {
  emitRegTraceComments = enabled;
}

void printRegisterAllocationSummary(void) {
  /* Suppressed: register allocation summary footer removed per user preference */
}

int serialize(char* fileName) {
  FILE* f = fopen(fileName, "w");
  if (f == NULL) return IO_ERROR;
  saveCode(codeBlock, f);
  fclose(f);
  return IO_SUCCESS;
}
