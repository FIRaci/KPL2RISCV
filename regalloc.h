/*
 * RISC-V (RV32IM) Register Allocator & Register Descriptor for KPL Compiler.
 *
 * Tracks live status of all 32 RV32IM registers:
 *   - Which registers are IN USE vs FREE
 *   - What each occupied register holds (variable, param, temp, constant, reserved)
 *   - Callee-saved registers (s1..s11) assigned to scalar locals/params in leaf scopes
 *   - Temporary registers (t0..t5) with LRU eviction/caching for expressions
 */

#ifndef __REGALLOC_H__
#define __REGALLOC_H__

#include <stdio.h>
#include "symtab.h"

#define NUM_RISCV_REGS 32
#define MAX_SCOPE_REGS 11

typedef enum {
  REG_ZERO = 0,
  REG_RA   = 1,
  REG_SP   = 2,
  REG_GP   = 3,
  REG_TP   = 4,
  REG_T0   = 5,
  REG_T1   = 6,
  REG_T2   = 7,
  REG_S0   = 8,
  REG_S1   = 9,
  REG_A0   = 10,
  REG_A1   = 11,
  REG_A2   = 12,
  REG_A3   = 13,
  REG_A4   = 14,
  REG_A5   = 15,
  REG_A6   = 16,
  REG_A7   = 17,
  REG_S2   = 18,
  REG_S3   = 19,
  REG_S4   = 20,
  REG_S5   = 21,
  REG_S6   = 22,
  REG_S7   = 23,
  REG_S8   = 24,
  REG_S9   = 25,
  REG_S10  = 26,
  REG_S11  = 27,
  REG_T3   = 28,
  REG_T4   = 29,
  REG_T5   = 30,
  REG_T6   = 31
} RiscvReg;

typedef enum {
  RK_RESERVED = 0,  /* System/ABI fixed: zero, ra, sp, gp, tp, s0(fp), t6(scratch) */
  RK_FREE,          /* Available for allocation */
  RK_VAR,           /* Dedicated callee-saved register holding a local var/param */
  RK_CACHE_VAR,     /* Temp register caching a memory variable inside a basic block */
  RK_CONST,         /* Temp register holding a known constant */
  RK_TEMP,          /* Temp register holding an active expression value */
  RK_ARG            /* Argument / return value register (a0..a7) */
} RegKind;

typedef struct {
  RiscvReg reg;
  const char* name;
  RegKind kind;
  Object* symObj;
  int level;
  int offset;
  int constVal;
  int hasConst;
  int pinned;
  unsigned int lastUsed;
  char desc[64];
} RegInfo;

typedef struct {
  Object* obj;
  int offset;
  int isParam;
  int paramIndex;
  int isRefParam;
  RiscvReg reg;
} VarRegBinding;

/* Initialize/reset the full 32-register table */
void regInit(void);

/* Assign s1..s11 to scalar locals/params of current scope (if isLeaf != 0) */
void regSetupScope(Scope* scope, int isLeaf);

/* Query home register for a level-0 variable/parameter (-1 if in memory) */
RiscvReg regGetVarHome(int level, int offset);
int regGetScopeSavedCount(void);
RiscvReg regGetScopeSavedReg(int index);
int regGetScopeBindingCount(void);
const VarRegBinding* regGetScopeBinding(int index);

/* Temp & cache register management */
RiscvReg regAllocTemp(const char* desc);
RiscvReg regFindCachedVar(int level, int offset);
RiscvReg regFindCachedConst(int val);
void regBindCacheVar(RiscvReg reg, Object* obj, int level, int offset);
void regBindCacheConst(RiscvReg reg, int val);
void regSetTempDesc(RiscvReg reg, const char* desc);

/* Pin/unpin and release */
void regPin(RiscvReg reg);
void regUnpin(RiscvReg reg);
void regFree(RiscvReg reg);
void regInvalidateVarCache(int level, int offset);
void regInvalidateAllCaches(void);
int regCollectLivePinnedTemps(RiscvReg out[], int maxOut);

/* Inspection & reporting (which registers are used, holding what, and which are free) */
const char* regName(RiscvReg reg);
const RegInfo* regGetInfo(RiscvReg reg);
int regCountFreeTemps(void);
void regFormatInlineStatus(char* buf, size_t size);
void regPrintReport(FILE* f, const char* scopeName);

#endif
