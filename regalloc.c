/*
 * RISC-V (RV32IM) Register Allocator & Register Descriptor for KPL Compiler.
 */

#include <stdio.h>
#include <string.h>
#include "regalloc.h"

static const char* ABI_NAMES[NUM_RISCV_REGS] = {
  "zero", "ra", "sp", "gp", "tp",
  "t0", "t1", "t2", "s0", "s1",
  "a0", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
  "s2", "s3", "s4", "s5", "s6", "s7", "s8", "s9", "s10", "s11",
  "t3", "t4", "t5", "t6"
};

/* Pool of callee-saved registers assigned to local variables & params */
static const RiscvReg SAVED_POOL[MAX_SCOPE_REGS] = {
  REG_S1, REG_S2, REG_S3, REG_S4, REG_S5, REG_S6,
  REG_S7, REG_S8, REG_S9, REG_S10, REG_S11
};

/* Pool of caller-saved temp registers for expression evaluation (excludes a0, a7 used by ecall/ret) */
#define NUM_TEMP_POOL 12
static const RiscvReg TEMP_POOL[NUM_TEMP_POOL] = {
  REG_T0, REG_T1, REG_T2, REG_T3, REG_T4, REG_T5,
  REG_A6, REG_A5, REG_A4, REG_A3, REG_A2, REG_A1
};

static RegInfo regTable[NUM_RISCV_REGS];
static unsigned int lruClock = 1;

static VarRegBinding scopeBindings[MAX_SCOPE_REGS];
static int scopeBindingCount = 0;

static void clearRegEntry(RiscvReg r) {
  regTable[r].kind = RK_FREE;
  regTable[r].symObj = NULL;
  regTable[r].level = -1;
  regTable[r].offset = -1;
  regTable[r].constVal = 0;
  regTable[r].hasConst = 0;
  regTable[r].pinned = 0;
  regTable[r].lastUsed = 0;
  regTable[r].desc[0] = '\0';
}

static int isReservedSystemReg(RiscvReg r) {
  return (r == REG_ZERO || r == REG_RA || r == REG_SP ||
          r == REG_GP   || r == REG_TP || r == REG_S0 || r == REG_T6);
}

void regInit(void) {
  int i;
  lruClock = 1;
  scopeBindingCount = 0;
  for (i = 0; i < NUM_RISCV_REGS; i++) {
    regTable[i].reg = (RiscvReg)i;
    regTable[i].name = ABI_NAMES[i];
    clearRegEntry((RiscvReg)i);
    if (isReservedSystemReg((RiscvReg)i)) {
      regTable[i].kind = RK_RESERVED;
      if (i == REG_ZERO) snprintf(regTable[i].desc, 64, "const 0 (hardwired)");
      else if (i == REG_RA) snprintf(regTable[i].desc, 64, "return address");
      else if (i == REG_SP) snprintf(regTable[i].desc, 64, "hardware stack ptr");
      else if (i == REG_S0) snprintf(regTable[i].desc, 64, "frame pointer (fp)");
      else if (i == REG_T6) snprintf(regTable[i].desc, 64, "scratch / static-link");
      else snprintf(regTable[i].desc, 64, "ABI global/thread ptr");
    }
  }
}

void regSetupScope(Scope* scope, int isLeaf) {
  ObjectNode* node;
  int paramIdx = 0;

  regInit();
  if (scope == NULL || !isLeaf) return;

  for (node = scope->objList; node != NULL; node = node->next) {
    Object* obj = node->object;
    if (scopeBindingCount >= MAX_SCOPE_REGS) break;

    if (obj->kind == OBJ_PARAMETER) {
      RiscvReg r = SAVED_POOL[scopeBindingCount];
      VarRegBinding* b = &scopeBindings[scopeBindingCount++];
      b->obj = obj;
      b->offset = obj->paramAttrs->localOffset;
      b->isParam = 1;
      b->paramIndex = paramIdx++;
      b->isRefParam = (obj->paramAttrs->kind == PARAM_REFERENCE);
      b->reg = r;

      regTable[r].kind = RK_VAR;
      regTable[r].symObj = obj;
      regTable[r].level = 0;
      regTable[r].offset = b->offset;
      regTable[r].pinned = 1;
      snprintf(regTable[r].desc, 64, "%s %s",
               b->isRefParam ? "var-param" : "param", obj->name);
    } else if (obj->kind == OBJ_VARIABLE &&
               obj->varAttrs->type->typeClass != TP_ARRAY) {
      RiscvReg r = SAVED_POOL[scopeBindingCount];
      VarRegBinding* b = &scopeBindings[scopeBindingCount++];
      b->obj = obj;
      b->offset = obj->varAttrs->localOffset;
      b->isParam = 0;
      b->paramIndex = -1;
      b->isRefParam = 0;
      b->reg = r;

      regTable[r].kind = RK_VAR;
      regTable[r].symObj = obj;
      regTable[r].level = 0;
      regTable[r].offset = b->offset;
      regTable[r].pinned = 1;
      snprintf(regTable[r].desc, 64, "var %s", obj->name);
    }
  }
}

RiscvReg regGetVarHome(int level, int offset) {
  int i;
  if (level != 0) return (RiscvReg)-1;
  for (i = 0; i < scopeBindingCount; i++) {
    if (scopeBindings[i].offset == offset)
      return scopeBindings[i].reg;
  }
  return (RiscvReg)-1;
}

int regGetScopeSavedCount(void) {
  return scopeBindingCount;
}

RiscvReg regGetScopeSavedReg(int index) {
  return scopeBindings[index].reg;
}

int regGetScopeBindingCount(void) {
  return scopeBindingCount;
}

const VarRegBinding* regGetScopeBinding(int index) {
  return &scopeBindings[index];
}

RiscvReg regAllocTemp(const char* desc) {
  int i;
  RiscvReg victim = (RiscvReg)-1;
  unsigned int oldest = 0xFFFFFFFFu;

  /* 1. Prefer strictly FREE register in temp pool */
  for (i = 0; i < NUM_TEMP_POOL; i++) {
    RiscvReg r = TEMP_POOL[i];
    if (regTable[r].kind == RK_FREE) {
      clearRegEntry(r);
      regTable[r].kind = RK_TEMP;
      regTable[r].lastUsed = lruClock++;
      if (desc != NULL) snprintf(regTable[r].desc, 64, "%s", desc);
      return r;
    }
  }

  /* 2. Reuse oldest unpinned cache/const register */
  for (i = 0; i < NUM_TEMP_POOL; i++) {
    RiscvReg r = TEMP_POOL[i];
    if (!regTable[r].pinned &&
        (regTable[r].kind == RK_CACHE_VAR || regTable[r].kind == RK_CONST)) {
      if (regTable[r].lastUsed < oldest) {
        oldest = regTable[r].lastUsed;
        victim = r;
      }
    }
  }
  if (victim != (RiscvReg)-1) {
    clearRegEntry(victim);
    regTable[victim].kind = RK_TEMP;
    regTable[victim].lastUsed = lruClock++;
    if (desc != NULL) snprintf(regTable[victim].desc, 64, "%s", desc);
    return victim;
  }

  /* 3. Fallback: unpinned temp or unused saved register */
  for (i = 0; i < MAX_SCOPE_REGS; i++) {
    RiscvReg r = SAVED_POOL[i];
    if (regTable[r].kind == RK_FREE) {
      clearRegEntry(r);
      regTable[r].kind = RK_TEMP;
      regTable[r].lastUsed = lruClock++;
      if (desc != NULL) snprintf(regTable[r].desc, 64, "%s", desc);
      return r;
    }
  }

  return REG_T0;
}

RiscvReg regFindCachedVar(int level, int offset) {
  int i;
  RiscvReg home = regGetVarHome(level, offset);
  if (home != (RiscvReg)-1) {
    regTable[home].lastUsed = lruClock++;
    return home;
  }
  for (i = 0; i < NUM_TEMP_POOL; i++) {
    RiscvReg r = TEMP_POOL[i];
    if (regTable[r].kind == RK_CACHE_VAR &&
        regTable[r].level == level && regTable[r].offset == offset) {
      regTable[r].lastUsed = lruClock++;
      return r;
    }
  }
  return (RiscvReg)-1;
}

RiscvReg regFindCachedConst(int val) {
  int i;
  if (val == 0) return REG_ZERO;
  for (i = 0; i < NUM_TEMP_POOL; i++) {
    RiscvReg r = TEMP_POOL[i];
    if (regTable[r].kind == RK_CONST && regTable[r].hasConst &&
        regTable[r].constVal == val) {
      regTable[r].lastUsed = lruClock++;
      return r;
    }
  }
  return (RiscvReg)-1;
}

void regBindCacheVar(RiscvReg reg, Object* obj, int level, int offset) {
  if (reg < 0 || reg >= NUM_RISCV_REGS) return;
  if (regTable[reg].kind == RK_RESERVED || regTable[reg].kind == RK_VAR) return;
  regTable[reg].kind = RK_CACHE_VAR;
  regTable[reg].symObj = obj;
  regTable[reg].level = level;
  regTable[reg].offset = offset;
  regTable[reg].hasConst = 0;
  regTable[reg].lastUsed = lruClock++;
  snprintf(regTable[reg].desc, 64, "cached %s(%d,%d)",
           obj != NULL ? obj->name : "v", level, offset);
}

void regBindCacheConst(RiscvReg reg, int val) {
  if (reg < 0 || reg >= NUM_RISCV_REGS) return;
  if (regTable[reg].kind == RK_RESERVED || regTable[reg].kind == RK_VAR) return;
  regTable[reg].kind = RK_CONST;
  regTable[reg].symObj = NULL;
  regTable[reg].level = -1;
  regTable[reg].offset = -1;
  regTable[reg].constVal = val;
  regTable[reg].hasConst = 1;
  regTable[reg].lastUsed = lruClock++;
  snprintf(regTable[reg].desc, 64, "const %d", val);
}

void regSetTempDesc(RiscvReg reg, const char* desc) {
  if (reg < 0 || reg >= NUM_RISCV_REGS) return;
  if (regTable[reg].kind == RK_TEMP && desc != NULL)
    snprintf(regTable[reg].desc, 64, "%s", desc);
}

void regPin(RiscvReg reg) {
  if (reg >= 0 && reg < NUM_RISCV_REGS && regTable[reg].kind != RK_RESERVED)
    regTable[reg].pinned++;
}

void regUnpin(RiscvReg reg) {
  if (reg >= 0 && reg < NUM_RISCV_REGS && regTable[reg].pinned > 0)
    regTable[reg].pinned--;
}

void regFree(RiscvReg reg) {
  if (reg < 0 || reg >= NUM_RISCV_REGS) return;
  if (regTable[reg].kind == RK_RESERVED || regTable[reg].kind == RK_VAR) return;
  clearRegEntry(reg);
}

void regInvalidateVarCache(int level, int offset) {
  int i;
  for (i = 0; i < NUM_TEMP_POOL; i++) {
    RiscvReg r = TEMP_POOL[i];
    if (regTable[r].kind == RK_CACHE_VAR &&
        regTable[r].level == level && regTable[r].offset == offset) {
      clearRegEntry(r);
    }
  }
}

void regInvalidateAllCaches(void) {
  int i;
  for (i = 0; i < NUM_TEMP_POOL; i++) {
    RiscvReg r = TEMP_POOL[i];
    if (!regTable[r].pinned &&
        (regTable[r].kind == RK_CACHE_VAR || regTable[r].kind == RK_CONST ||
         regTable[r].kind == RK_TEMP)) {
      clearRegEntry(r);
    }
  }
}

int regCollectLivePinnedTemps(RiscvReg out[], int maxOut) {
  int i, n = 0;
  for (i = 0; i < NUM_TEMP_POOL && n < maxOut; i++) {
    RiscvReg r = TEMP_POOL[i];
    if (regTable[r].kind == RK_TEMP && regTable[r].pinned > 0) {
      out[n++] = r;
    }
  }
  return n;
}

const char* regName(RiscvReg reg) {
  if (reg < 0 || reg >= NUM_RISCV_REGS) return "??";
  return ABI_NAMES[reg];
}

const RegInfo* regGetInfo(RiscvReg reg) {
  if (reg < 0 || reg >= NUM_RISCV_REGS) return NULL;
  return &regTable[reg];
}

int regCountFreeTemps(void) {
  int i, count = 0;
  for (i = 0; i < NUM_TEMP_POOL; i++) {
    if (regTable[TEMP_POOL[i]].kind == RK_FREE) count++;
  }
  return count;
}

void regFormatInlineStatus(char* buf, size_t size) {
  int i, first = 1;
  size_t pos = 0;
  pos += (size_t)snprintf(buf + pos, size - pos, "USED[");
  for (i = 0; i < NUM_RISCV_REGS && pos < size - 16; i++) {
    if (regTable[i].kind != RK_FREE && regTable[i].kind != RK_RESERVED) {
      pos += (size_t)snprintf(buf + pos, size - pos, "%s%s=%s",
                              first ? "" : ", ", regTable[i].name, regTable[i].desc);
      first = 0;
    }
  }
  if (first) pos += (size_t)snprintf(buf + pos, size - pos, "none");
  pos += (size_t)snprintf(buf + pos, size - pos, "] FREE_TEMP=%d", regCountFreeTemps());
}

void regPrintReport(FILE* f, const char* scopeName) {
  int i, freeCount = 0;
  fprintf(f, "# --- Register Allocation Map (%s) ---\n",
          scopeName != NULL ? scopeName : "scope");
  for (i = 0; i < NUM_RISCV_REGS; i++) {
    if (regTable[i].kind == RK_VAR || regTable[i].kind == RK_TEMP ||
        regTable[i].kind == RK_CACHE_VAR || regTable[i].kind == RK_CONST) {
      fprintf(f, "#   %-4s : [USED] %s\n", regTable[i].name, regTable[i].desc);
    } else if (regTable[i].kind == RK_FREE) {
      freeCount++;
    }
  }
  fprintf(f, "#   FREE (%d): ", freeCount);
  for (i = 0; i < NUM_RISCV_REGS; i++) {
    if (regTable[i].kind == RK_FREE)
      fprintf(f, "%s ", regTable[i].name);
  }
  fprintf(f, "\n# ------------------------------------------\n");
}
