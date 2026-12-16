/* 
 * @copyright (c) 2008, Hedspi, Hanoi University of Technology
 * @author Huu-Duc Nguyen
 * @version 2.0 (Direct Register-Based RV32IM Target)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "reader.h"
#include "parser.h"
#include "codegen.h"

int dumpCode = 0;
int showRegStatus = 0;
int optLevel = 2;

void printUsage(void) {
  printf("Usage: kplc input output [-dump] [-reg] [-O0|-O1|-O2]\n");
  printf("   input: input kpl program\n");
  printf("   output: RISC-V assembly (.s)\n");
  printf("   -dump: print generated RISC-V assembly to stdout\n");
  printf("   -reg: include live register allocator map comments & summary\n");
  printf("   -O0/-O1/-O2: optimization level (default -O2)\n");
}

int analyseParam(char* param) {
  if (strcmp(param, "-dump") == 0) {
    dumpCode = 1;
    return 1;
  }
  if (strcmp(param, "-reg") == 0) {
    showRegStatus = 1;
    return 1;
  }
  if (strcmp(param, "-O0") == 0) { optLevel = 0; return 1; }
  if (strcmp(param, "-O1") == 0) { optLevel = 1; return 1; }
  if (strcmp(param, "-O2") == 0) { optLevel = 2; return 1; }
  return 0;
}

int main(int argc, char *argv[]) {
  int i;

  if (argc <= 1) {
    printf("kplc: no input file.\n");
    printUsage();
    return -1;
  }

  if (argc <= 2) {
    printf("kplc: no output file.\n");
    printUsage();
    return -1;
  }

  for (i = 3; i < argc; i++)
    analyseParam(argv[i]);

  initCodeBuffer();
  setOptLevel(optLevel);
  setRegTraceMode(showRegStatus);

  if (compile(argv[1]) == IO_ERROR) {
    printf("Can\'t read input file!\n");
    return -1;
  }

  if (serialize(argv[2]) == IO_ERROR) {
    printf("Can\'t write output file!\n");
    return -1;
  }

  if (dumpCode) printCodeBuffer();
  if (showRegStatus) printRegisterAllocationSummary();

  cleanCodeBuffer();

  return 0;
}
