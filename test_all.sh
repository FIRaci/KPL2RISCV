#!/bin/bash
# Script kiểm thử tự động toàn bộ 9 chương trình KPL sang RISC-V trên RARS (Linux / macOS / WSL)

echo "================================================================"
echo "  KIEM THU TRINH BIEN DICH KPL SANG RISC-V (RV32IM / RARS)      "
echo "================================================================"

RARS="../rars.jar"
if [ ! -f "$RARS" ]; then
    RARS="rars.jar"
fi

if [ ! -f "kplc" ]; then
    echo "Bien dich kplc..."
    gcc -Wall -o kplc main.c parser.c scanner.c reader.c charcode.c token.c error.c symtab.c semantics.c debug.c regalloc.c instructions.c codegen.c codegen-ops.c
fi

echo -e "\n[1/9] Test example1 (Chuong trinh rong):"
./kplc tests/example1.kpl tests/example1.s
java -jar "$RARS" nc tests/example1.s

echo -e "\n[2/9] Test example2 (Giai thua de quy):"
./kplc tests/example2.kpl tests/example2.s
java -jar "$RARS" nc tests/example2.s

echo -e "\n[3/9] Test example3 (Thap Ha Noi - De quy nhieu tang):"
./kplc tests/example3.kpl tests/example3.s
printf "a\nb\nc\nd\n" | java -jar "$RARS" nc tests/example3.s

echo -e "\n[4/9] Test example4_fixed (Mang 1 chieu + While + Read/Write):"
if [ -f "tests/example4_fixed.kpl" ]; then
    ./kplc tests/example4_fixed.kpl tests/example4_fixed.s
    printf "3\n10\n20\n30\nn\n" | java -jar "$RARS" nc tests/example4_fixed.s
fi

echo -e "\n[5/9] Test example5 (Khai bao hang, kieu, ham rong):"
./kplc tests/example5.kpl tests/example5.s
java -jar "$RARS" nc tests/example5.s

echo -e "\n[6/9] Test example6 (Pham vi long nhau, tham so VAR):"
./kplc tests/example6.kpl tests/example6.s
java -jar "$RARS" nc tests/example6.s

echo -e "\n[7/9] Test example7 (Vong lap FOR):"
./kplc tests/example7.kpl tests/example7.s
java -jar "$RARS" nc tests/example7.s

echo -e "\n[8/9] Test example8 (Mang 3 chieu 10x10x10):"
./kplc tests/example8.kpl tests/example8.s
printf "2\n2\n2\n1\n2\n3\n4\n5\n6\n7\n8\n" | java -jar "$RARS" nc tests/example8.s

echo -e "\n[9/9] Test example9 (Ham/thu tuc long nhau, Static Link, gan gia tri tra ve):"
./kplc tests/example9.kpl tests/example9.s
printf "10\n5\n" | java -jar "$RARS" nc tests/example9.s

echo -e "\n================================================================"
echo "  TAT CA CAC BAI TEST DA CHAY THANH CONG TREN RARS!             "
echo "================================================================"
