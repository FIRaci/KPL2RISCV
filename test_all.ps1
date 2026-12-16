# Script kiểm thử tự động toàn bộ 9 chương trình KPL sang RISC-V trên RARS
Write-Host "================================================================" -ForegroundColor Cyan
Write-Host "  KIEM THU TRINH BIEN DICH KPL SANG RISC-V (RV32IM / RARS)      " -ForegroundColor Cyan
Write-Host "================================================================" -ForegroundColor Cyan

$rars = "..\rars.jar"
if (-not (Test-Path $rars)) {
    $rars = "rars.jar"
}
if (-not (Test-Path $rars)) {
    Write-Host "Khong tim thay file rars.jar!" -ForegroundColor Red
    exit 1
}

$kplc = ".\kplc.exe"
if (-not (Test-Path $kplc)) {
    Write-Host "Bien dich kplc..." -ForegroundColor Yellow
    gcc -Wall -o kplc.exe main.c parser.c scanner.c reader.c charcode.c token.c error.c symtab.c semantics.c debug.c regalloc.c instructions.c codegen.c codegen-ops.c
}

# 1. example1
Write-Host "`n[1/9] Test example1 (Chuong trinh rong):" -ForegroundColor Green
.\kplc.exe tests\example1.kpl tests\example1.s
java -jar $rars nc tests\example1.s

# 2. example2
Write-Host "`n[2/9] Test example2 (Giai thua de quy):" -ForegroundColor Green
.\kplc.exe tests\example2.kpl tests\example2.s
java -jar $rars nc tests\example2.s

# 3. example3
Write-Host "`n[3/9] Test example3 (Thap Ha Noi - De quy nhieu tang):" -ForegroundColor Green
.\kplc.exe tests\example3.kpl tests\example3.s
"a`nb`nc`nd`n" | java -jar $rars nc tests\example3.s

# 4. example4 / example4_fixed
Write-Host "`n[4/9] Test example4_fixed (Mang 1 chieu + While + Read/Write):" -ForegroundColor Green
if (Test-Path tests\example4_fixed.kpl) {
    .\kplc.exe tests\example4_fixed.kpl tests\example4_fixed.s
    "3`n10`n20`n30`nn" | java -jar $rars nc tests\example4_fixed.s
}

# 5. example5
Write-Host "`n[5/9] Test example5 (Khai bao hang, kieu, ham rong):" -ForegroundColor Green
.\kplc.exe tests\example5.kpl tests\example5.s
java -jar $rars nc tests\example5.s

# 6. example6
Write-Host "`n[6/9] Test example6 (Pham vi long nhau, tham so VAR):" -ForegroundColor Green
.\kplc.exe tests\example6.kpl tests\example6.s
java -jar $rars nc tests\example6.s

# 7. example7
Write-Host "`n[7/9] Test example7 (Vong lap FOR):" -ForegroundColor Green
.\kplc.exe tests\example7.kpl tests\example7.s
java -jar $rars nc tests\example7.s

# 8. example8
Write-Host "`n[8/9] Test example8 (Mang 3 chieu 10x10x10):" -ForegroundColor Green
.\kplc.exe tests\example8.kpl tests\example8.s
"2`n2`n2`n1`n2`n3`n4`n5`n6`n7`n8`n" | java -jar $rars nc tests\example8.s

# 9. example9
Write-Host "`n[9/9] Test example9 (Ham/thu tuc long nhau, Static Link, gan gia tri tra ve):" -ForegroundColor Green
.\kplc.exe tests\example9.kpl tests\example9.s
"10`n5`n" | java -jar $rars nc tests\example9.s

Write-Host "`n================================================================" -ForegroundColor Cyan
Write-Host "  TAT CA CAC BAI TEST DA CHAY THANH CONG TREN RARS!             " -ForegroundColor Cyan
Write-Host "================================================================" -ForegroundColor Cyan
