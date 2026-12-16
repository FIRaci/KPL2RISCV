/*
 * RISC-V (RV32IM) Direct Assembly Buffer & Emitter for KPL Compiler.
 * Stores real RV32IM assembly instructions (no VM opcodes, no virtual stack).
 */

#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include "instructions.h"

CodeBlock* createCodeBlock(int maxSize) {
  CodeBlock* cb = (CodeBlock*) malloc(sizeof(CodeBlock));
  cb->code = (Instruction*) calloc((size_t)maxSize, sizeof(Instruction));
  cb->isTarget = (unsigned char*) calloc((size_t)(maxSize + 1), sizeof(unsigned char));
  cb->labelNames = (char**) calloc((size_t)(maxSize + 1), sizeof(char*));
  cb->codeSize = 0;
  cb->maxSize = maxSize;
  cb->nextLocalLbl = 0;
  return cb;
}

void freeCodeBlock(CodeBlock* cb) {
  int i;
  if (cb == NULL) return;
  if (cb->labelNames != NULL) {
    for (i = 0; i <= cb->maxSize; i++) {
      if (cb->labelNames[i] != NULL) free(cb->labelNames[i]);
    }
    free(cb->labelNames);
  }
  if (cb->isTarget != NULL) free(cb->isTarget);
  if (cb->code != NULL) free(cb->code);
  free(cb);
}

static Instruction* allocSlot(CodeBlock* cb) {
  if (cb->codeSize >= cb->maxSize) {
    fprintf(stderr, "CodeBlock overflow (max=%d)\n", cb->maxSize);
    exit(1);
  }
  return &cb->code[cb->codeSize++];
}

Instruction* emitAsm(CodeBlock* cb, const char* fmt, ...) {
  Instruction* slot = allocSlot(cb);
  va_list args;
  slot->kind = ASM_INSN;
  slot->target = DC_VALUE;
  slot->comment[0] = '\0';
  slot->prefix[0] = '\0';

  va_start(args, fmt);
  vsnprintf(slot->text, sizeof(slot->text), fmt, args);
  va_end(args);
  return slot;
}

Instruction* emitAsmWithComment(CodeBlock* cb, const char* comment, const char* fmt, ...) {
  Instruction* slot = allocSlot(cb);
  va_list args;
  slot->kind = ASM_INSN;
  slot->target = DC_VALUE;
  slot->prefix[0] = '\0';
  if (comment != NULL)
    snprintf(slot->comment, sizeof(slot->comment), "%s", comment);
  else
    slot->comment[0] = '\0';

  va_start(args, fmt);
  vsnprintf(slot->text, sizeof(slot->text), fmt, args);
  va_end(args);
  return slot;
}

Instruction* emitComment(CodeBlock* cb, const char* fmt, ...) {
  Instruction* slot = allocSlot(cb);
  va_list args;
  slot->kind = ASM_COMMENT;
  slot->target = DC_VALUE;
  slot->comment[0] = '\0';
  slot->prefix[0] = '\0';

  va_start(args, fmt);
  vsnprintf(slot->text, sizeof(slot->text), fmt, args);
  va_end(args);
  return slot;
}

Instruction* emitJump(CodeBlock* cb, const char* prefix, CodeAddress target) {
  Instruction* slot = allocSlot(cb);
  slot->kind = ASM_JUMP;
  slot->target = target;
  slot->text[0] = '\0';
  slot->comment[0] = '\0';
  snprintf(slot->prefix, sizeof(slot->prefix), "%s", prefix);
  if (target >= 0 && target <= cb->maxSize) {
    cb->isTarget[target] = 1;
  }
  return slot;
}

Instruction* emitJal(CodeBlock* cb, CodeAddress target, const char* comment) {
  Instruction* slot = allocSlot(cb);
  slot->kind = ASM_JAL;
  slot->target = target;
  slot->text[0] = '\0';
  snprintf(slot->prefix, sizeof(slot->prefix), "jal ra");
  if (comment != NULL)
    snprintf(slot->comment, sizeof(slot->comment), "%s", comment);
  else
    slot->comment[0] = '\0';
  if (target >= 0 && target <= cb->maxSize) {
    cb->isTarget[target] = 1;
  }
  return slot;
}

void markTargetLabel(CodeBlock* cb, CodeAddress target, const char* optName) {
  if (target < 0 || target > cb->maxSize) return;
  cb->isTarget[target] = 1;
  if (optName != NULL && cb->labelNames[target] == NULL) {
    cb->labelNames[target] = (char*) malloc(strlen(optName) + 1);
    strcpy(cb->labelNames[target], optName);
  }
}

int allocLocalLabel(CodeBlock* cb) {
  return cb->nextLocalLbl++;
}

/* Check if an unconditional jump at idx jumps straight to the next instruction */
static int isRedundantFallthroughJump(CodeBlock* cb, int idx) {
  Instruction* inst = &cb->code[idx];
  int k;
  if (inst->kind != ASM_JUMP || strcmp(inst->prefix, "j") != 0) return 0;
  if (inst->target <= idx) return 0;
  for (k = idx + 1; k < inst->target && k < cb->codeSize; k++) {
    if (cb->code[k].kind != ASM_COMMENT) return 0;
  }
  return (inst->target <= cb->codeSize);
}

static void formatLabel(CodeBlock* cb, int addr, char* out, size_t size) {
  if (cb->labelNames[addr] != NULL)
    snprintf(out, size, "%s", cb->labelNames[addr]);
  else
    snprintf(out, size, "L_%d", addr);
}

void printCodeBlock(CodeBlock* codeBlock) {
  saveCode(codeBlock, stdout);
}

void saveCode(CodeBlock* cb, FILE* f) {
  int i;
  char lblBuf[128];

  fprintf(f, ".text\n");
  fprintf(f, ".globl main\n");
  fprintf(f, "main:\n");

  for (i = 0; i < cb->codeSize; i++) {
    Instruction* inst = &cb->code[i];

    if (cb->isTarget[i] && i > 0) {
      formatLabel(cb, i, lblBuf, sizeof(lblBuf));
      fprintf(f, "%s:\n", lblBuf);
    }

    switch (inst->kind) {
    case ASM_COMMENT:
      fprintf(f, "%s\n", inst->text);
      break;

    case ASM_INSN:
      if (inst->comment[0] != '\0')
        fprintf(f, "    %-28s # %s\n", inst->text, inst->comment);
      else
        fprintf(f, "    %s\n", inst->text);
      break;

    case ASM_JUMP:
      if (isRedundantFallthroughJump(cb, i)) break;
      formatLabel(cb, inst->target, lblBuf, sizeof(lblBuf));
      if (strcmp(inst->prefix, "j") == 0)
        fprintf(f, "    j %s\n", lblBuf);
      else
        fprintf(f, "    %s, %s\n", inst->prefix, lblBuf);
      break;

    case ASM_JAL: {
      char jalText[160];
      formatLabel(cb, inst->target, lblBuf, sizeof(lblBuf));
      snprintf(jalText, sizeof(jalText), "jal ra, %s", lblBuf);
      if (inst->comment[0] != '\0')
        fprintf(f, "    %-28s # %s\n", jalText, inst->comment);
      else
        fprintf(f, "    %s\n", jalText);
      break;
    }
    }
  }

  if (cb->isTarget[cb->codeSize]) {
    formatLabel(cb, cb->codeSize, lblBuf, sizeof(lblBuf));
    fprintf(f, "%s:\n", lblBuf);
    fprintf(f, "    li a7, 10\n");
    fprintf(f, "    ecall\n");
  }
}
