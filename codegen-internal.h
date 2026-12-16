/*
 * Internal shared types & helpers between codegen.c and codegen-ops.c
 */

#ifndef __CODEGEN_INTERNAL_H__
#define __CODEGEN_INTERNAL_H__

#include "codegen.h"
#include "regalloc.h"
#include "instructions.h"

#define MAX_VAL_STACK 128
#define MAX_CALL_STACK 32
#define MAX_SCOPE_TRACK 64

typedef enum {
  CMP_EQ = 0,
  CMP_NE,
  CMP_LT,
  CMP_LE,
  CMP_GT,
  CMP_GE
} CmpOp;

typedef enum {
  VAL_CONST = 0,
  VAL_VAR,
  VAL_ADDR,
  VAL_INDEXED_ADDR,
  VAL_REG,
  VAL_CMP
} ValKind;

typedef struct {
  ValKind kind;
  int constVal;
  Object* obj;
  int level;
  int offset;       /* frame word offset (or baseOffset for VAL_INDEXED_ADDR) */
  int extraOffset;  /* additional constant word offset for VAL_INDEXED_ADDR */
  int isRefPtr;     /* 1 if VAR parameter pointer */
  RiscvReg reg;
  int hasIdxReg;
  RiscvReg idxReg;
  CmpOp cmpOp;
  int cmpConstValid;
  RiscvReg cmpLhsReg;
  RiscvReg cmpRhsReg;
  int cmpRhsIsConst;
  int cmpRhsConst;
  int cmpStaticResult;
} ValDesc;

typedef struct {
  int argStartIdx;  /* index in valStack where call arguments start */
} CallCtx;

typedef struct {
  Scope* scope;
  int frameBytes;
  int isLeaf;
  int isProgram;
} ActiveBlockInfo;

extern CodeBlock* codeBlock;
extern SymTab* symtab;

extern ValDesc valStack[MAX_VAL_STACK];
extern int valTop;

extern CallCtx callStack[MAX_CALL_STACK];
extern int callTop;

extern ActiveBlockInfo blockStack[MAX_SCOPE_TRACK];
extern int blockTop;

extern int emitRegTraceComments;

/* Value stack helpers */
void valPush(ValDesc v);
ValDesc valPop(void);
ValDesc* valPeek(void);
void valReleaseRegs(ValDesc* v);

/* Low-level RISC-V helpers */
int isImm12(int val);
void emitWalkStaticLink(int level, RiscvReg dstReg);
void emitLoadFromFrame(RiscvReg dst, RiscvReg base, int byteOffset, const char* comment);
void emitStoreToFrame(RiscvReg src, RiscvReg base, int byteOffset, const char* comment);
void emitAddImmSafe(RiscvReg dst, RiscvReg src, int imm, const char* comment);

/* Materialize any ValDesc into a concrete RISC-V register (pinned if temp) */
RiscvReg materializeToReg(ValDesc* v, const char* desc);
void releaseMaterialized(ValDesc* orig, RiscvReg r);
void materializeIntoTargetReg(ValDesc* v, RiscvReg targetReg, const char* comment);

#endif
