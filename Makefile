CFLAGS = -c -Wall
CC = gcc

OBJS = main.o parser.o scanner.o reader.o charcode.o token.o error.o symtab.o semantics.o debug.o regalloc.o instructions.o codegen.o codegen-ops.o

all: kplc

kplc: ${OBJS}
	${CC} ${OBJS} -o kplc

%.o: %.c
	${CC} ${CFLAGS} $<

test: kplc
	@powershell -ExecutionPolicy Bypass -File test_all.ps1

clean:
	rm -f *.o *~ kplc kplc.exe tests/*.s
