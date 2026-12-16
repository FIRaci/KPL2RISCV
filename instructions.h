/*
 * @copyright (c) 2008, Hedspi, Hanoi University of Technology
 * @author Huu-Duc Nguyen
 * @version 2.0 (Direct Register-Based RV32IM Target)
 */

#ifndef __INSTRUCTIONS_H__
#define __INSTRUCTIONS_H__

#include <stdio.h>

#define TRUE 1
#define FALSE 0
#define DC_VALUE -1
#define INT_SIZE 1
#define CHAR_SIZE 1

typedef int WORD;
typedef int CodeAddress;

typedef enum {
  ASM_INSN = 0,   /* Normal RISC-V assembly instruction line */
  ASM_COMMENT,    /* Comment / section header / register status line */
  ASM_JUMP,       /* Unconditional or conditional jump/branch to target label */
  ASM_JAL         /* Function/procedure call jal ra, L_<target> */
} AsmKind;

typedef struct Instruction_ {
  AsmKind kind;
  char text[256];
  char prefix[96];
  char comment[128];
  CodeAddress target;
  int savedValTop;
} Instruction;

typedef struct CodeBlock_ {
  Instruction* code;
  unsigned char* isTarget;
  char** labelNames;
  int codeSize;
  int maxSize;
  int nextLocalLbl;
} CodeBlock;

CodeBlock* createCodeBlock(int maxSize);
void freeCodeBlock(CodeBlock* codeBlock);

/* Emit direct RISC-V assembly lines */
Instruction* emitAsm(CodeBlock* cb, const char* fmt, ...);
Instruction* emitAsmWithComment(CodeBlock* cb, const char* comment, const char* fmt, ...);
Instruction* emitComment(CodeBlock* cb, const char* fmt, ...);
Instruction* emitJump(CodeBlock* cb, const char* prefix, CodeAddress target);
Instruction* emitJal(CodeBlock* cb, CodeAddress target, const char* comment);

/* Label helpers */
void markTargetLabel(CodeBlock* cb, CodeAddress target, const char* optName);
int allocLocalLabel(CodeBlock* cb);

/* Output */
void printCodeBlock(CodeBlock* codeBlock);
void saveCode(CodeBlock* codeBlock, FILE* f);

#endif
