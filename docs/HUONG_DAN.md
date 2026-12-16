---
title: "Hướng dẫn biên dịch và kiểm thử trình biên dịch KPL"
subtitle: "Bài 5 – Sinh mã: trình biên dịch kplc và máy ảo kplrun"
date: "2026"
lang: vi
titlepage: true
titlepage-color: "1E3A5F"
titlepage-text-color: "FFFFFF"
titlepage-rule-color: "FFFFFF"
titlepage-rule-height: 2
toc: true
toc-own-page: true
toc-depth: 2
numbersections: true
colorlinks: true
mainfont: "Arial"
sansfont: "Arial"
monofont: "Consolas"
fontsize: 11pt
code-block-font-size: \small
header-left: "Hướng dẫn kplc & kplrun"
footer-left: "Chương trình dịch – Bài 5"
---

# Giới thiệu

Gói `kplc-complete` gồm hai chương trình viết bằng C:

| Chương trình | Vai trò |
|---|---|
| `kplc` | Trình biên dịch: dịch chương trình KPL (`.kpl`) sang mã của một máy ảo ngăn xếp, ghi ra file nhị phân. |
| `kplrun` | Máy ảo: nạp file mã do `kplc` sinh ra và thực thi. |

Quy trình làm việc luôn gồm hai bước:

```text
  chương trình KPL           file mã máy ảo              kết quả
  example2.kpl  ──kplc──>  example2.bin  ──kplrun──>  1 2 6 24 ...
```

Tài liệu này hướng dẫn:

1. Chuẩn bị môi trường trên macOS, Linux và Windows.
2. Biên dịch `kplc` và `kplrun` từ mã nguồn.
3. Dịch và chạy chương trình KPL.
4. Kiểm thử tự động và kiểm thử thủ công với bộ test có sẵn.
5. Gỡ lỗi: đọc thông báo lỗi, chạy từng lệnh trên máy ảo.
6. Viết thêm test mới.

## Cấu trúc thư mục

```text
kplc-complete/
├── Makefile              # build kplc + kplrun, chạy test
├── README.md             # tóm tắt
├── HUONG_DAN.md, .pdf    # tài liệu này
├── main.c                # chương trình chính của kplc
├── reader.c charcode.c   # đọc file nguồn, phân loại ký tự
├── scanner.c token.c     # phân tích từ vựng
├── parser.c              # phân tích cú pháp + gọi sinh mã
├── symtab.c semantics.c  # bảng ký hiệu, kiểm tra ngữ nghĩa
├── codegen.c             # các hàm sinh mã genXXX()
├── instructions.c        # tập lệnh máy ảo, ghi file mã
├── error.c debug.c       # báo lỗi, in bảng ký hiệu
├── interpreter/          # mã nguồn máy ảo kplrun
│   ├── main.c  VM_duongnn.c  vm_duongnn.h
│   ├── instructions.c  instructions.h
│   └── new_interpreter.dev, Makefile.win   # project Dev-C++
└── tests/
    ├── example1.kpl ... example9.kpl   # chương trình test
    └── expected/example1 ... example9  # mã chuẩn tương ứng
```

# Chuẩn bị môi trường

Cần có trình biên dịch C (`gcc` hoặc `clang`) và công cụ `make`.

## macOS

Cài Command Line Tools của Xcode (có sẵn `gcc` – thực chất là `clang` – và `make`):

```bash
xcode-select --install
```

Kiểm tra:

```bash
gcc --version
make --version
```

## Linux (Ubuntu/Debian)

```bash
sudo apt update
sudo apt install build-essential
```

## Windows

Có ba lựa chọn, xếp theo thứ tự khuyến nghị:

1. **WSL (Windows Subsystem for Linux):** cài Ubuntu từ Microsoft Store, sau đó làm như với Linux. Đây là cách ít gặp sự cố nhất.
2. **MSYS2 / MinGW-w64:** cài MSYS2 từ <https://www.msys2.org>, mở *MSYS2 UCRT64* rồi chạy

   ```bash
   pacman -S mingw-w64-ucrt-x86_64-gcc make
   ```

   Sau đó dùng `make` như trên Linux. Các file chạy sẽ có tên `kplc.exe`, `kplrun.exe`.
3. **Dev-C++:**
   - `kplc`: tạo project mới (*File → New → Project → Console Application*, chọn *C Project*), xoá file `main.c` mẫu mà Dev-C++ tạo sẵn, rồi thêm 12 file `.c` ở thư mục gốc vào project (*Project → Add to Project*). Đặt tên project là `kplc` để file chạy có tên `kplc.exe`. Chọn *Execute → Rebuild All*.
   - `kplrun`: mở `interpreter/new_interpreter.dev`, chọn *Execute → Rebuild All*. File chạy có tên `new_interpreter.exe`; nên đổi tên thành `kplrun.exe` cho thống nhất với tài liệu.
   - Chạy chương trình từ cửa sổ `cmd`, không bấm *Run* trong Dev-C++ vì chương trình cần tham số dòng lệnh.

> Trên Windows, trong các lệnh ở tài liệu này hãy bỏ tiền tố `./` và dùng `\` thay cho `/` nếu chạy trong `cmd`, ví dụ `kplc tests\example2.kpl example2.bin`. Lệnh `make test` cần môi trường có shell kiểu Unix (WSL hoặc MSYS2).

# Biên dịch kplc và kplrun

## Cách nhanh: dùng make

Mở terminal tại thư mục `kplc-complete` và chạy:

```bash
make
```

Kết quả mong đợi (rút gọn):

```text
gcc -c -Wall main.c
gcc -c -Wall parser.c
...
gcc main.o parser.o ... codegen.o -o kplc
gcc -Wall interpreter/main.c interpreter/VM_duongnn.c interpreter/instructions.c -o kplrun
```

Quá trình biên dịch **không được có warning hay error**. Sau khi xong, thư mục gốc có hai file chạy `kplc` và `kplrun`.

Các lệnh `make` hữu ích:

| Lệnh | Tác dụng |
|---|---|
| `make` | Biên dịch cả `kplc` và `kplrun` |
| `make kplc` | Chỉ biên dịch trình biên dịch |
| `make kplrun` | Chỉ biên dịch máy ảo |
| `make test` | Dịch toàn bộ `tests/*.kpl` và so sánh với `tests/expected/` |
| `make clean` | Xoá các file `.o`, `kplc`, `kplrun` và file tạm của test |

> Mỗi khi sửa một file `.h` của trình biên dịch, hãy chạy `make clean` rồi `make` để chắc chắn mọi file `.c` phụ thuộc đều được biên dịch lại (`Makefile` không theo dõi sự phụ thuộc của các file `.o` vào file header).

## Cách thủ công: gọi gcc trực tiếp

Nếu không có `make`, có thể biên dịch bằng hai lệnh:

```bash
gcc -Wall -o kplc main.c parser.c scanner.c reader.c charcode.c token.c \
    error.c symtab.c semantics.c debug.c instructions.c codegen.c

gcc -Wall -o kplrun interpreter/main.c interpreter/VM_duongnn.c \
    interpreter/instructions.c
```

> Lưu ý: máy ảo dùng file `instructions.c` **riêng** trong thư mục `interpreter/` (có thêm hàm `sprintInstruction`). Không trộn lẫn hai file `instructions.c` trong cùng một lệnh biên dịch.

## Kiểm tra nhanh sau khi biên dịch

Chạy hai chương trình không có tham số, mỗi chương trình phải in ra hướng dẫn sử dụng:

```text
$ ./kplc
kplc: no input file.
Usage: kplc input output [-dump]
   input: input kpl program
   output: executable
   -dump: code dump

$ ./kplrun
kplrun: no input file.
Usage: kplrun input [-s=stack_size] [-c=code_size] [-debug] [-dump]
   ...
```

# Dịch và chạy chương trình KPL

## Dịch bằng kplc

Cú pháp:

```text
./kplc <file.kpl> <file mã> [-dump]
```

- `<file.kpl>`: chương trình nguồn KPL.
- `<file mã>`: file nhị phân sẽ được tạo ra (tên tuỳ ý, tài liệu này dùng đuôi `.bin`).
- `-dump`: in mã máy ảo sinh ra lên màn hình.

Ví dụ với chương trình tính giai thừa `tests/example2.kpl`:

```pascal
Program Example2; (* Factorial *)
Var n : Integer;

Function F(n : Integer) : Integer;
  Begin
    If n = 0 Then F := 1 Else F := N * F (N - 1);
  End;

Begin
  For n := 1 To 7 Do
    Begin
      Call WriteLn;
      Call WriteI( F(n));
    End;
End. (* Factorial *)
```

```text
$ ./kplc tests/example2.kpl example2.bin -dump
0:  J 22
1:  J 2
2:  INT 5
3:  LV 0,4
4:  LC 0
5:  EQ
6:  FJ 11
7:  LA 0,0
8:  LC 1
9:  ST
10:  J 21
11:  LA 0,0
12:  LV 0,4
13:  INT 4
14:  LV 0,4
15:  LC 1
16:  SB
17:  DCT 5
18:  CALL 1,1
19:  ML
20:  ST
21:  EF
22:  INT 5
23:  LA 0,4
...
47:  DCT 1
48:  HL
```

Cách đọc đoạn mã trên:

| Địa chỉ | Mã | Ý nghĩa |
|---|---|---|
| 0 | `J 22` | Nhảy qua phần thân hàm `F` tới thân chương trình chính |
| 1–21 | | Hàm `F`: `J 2` nhảy qua phần khai báo con của `F` (ở đây không có), `INT 5` cấp frame (4 ô dành riêng + tham số `n`), `LA 0,0` lấy địa chỉ ô giá trị trả về, `EF` kết thúc hàm |
| 13–18 | `INT 4` … `CALL 1,1` | Gọi đệ quy `F(N-1)`: dành 4 ô, đẩy đối số, `DCT 5`, rồi `CALL` |
| 22 | `INT 5` | Cấp frame cho chương trình chính (4 ô dành riêng + biến `n`) |
| 23–47 | | Vòng lặp `FOR` |
| 48 | `HL` | Dừng máy |

## Chạy bằng kplrun

```text
./kplrun <file mã> [-debug] [-dump] [-s=<stack>] [-c=<code>]
```

| Tuỳ chọn | Tác dụng |
|---|---|
| *(không có)* | Chạy chương trình |
| `-dump` | Chỉ in mã đã nạp, **không chạy** |
| `-debug` | Chạy từng lệnh, cho phép xem stack (xem mục [Gỡ lỗi](#gỡ-lỗi)) |
| `-s=N` | Kích thước stack (mặc định 2048 ô nhớ) |
| `-c=N` | Số lệnh tối đa của chương trình (mặc định 1024) |

Ví dụ:

```text
$ ./kplrun example2.bin

1
2
6
24
120
720
5040
Press any key to exit...
```

Một số đặc điểm của máy ảo cần biết:

- `WRITEI` in số **liền nhau, không có dấu cách**. Muốn tách các số, chương trình KPL phải tự gọi `WRITEC(' ')` hoặc `WRITELN`.
- Sau khi chạy xong, máy ảo luôn in dòng `Press any key to exit...`.
- `READI` đọc một số nguyên (bỏ qua khoảng trắng phía trước).
- `READC` đọc **đúng một ký tự**, kể cả dấu cách và xuống dòng. Trên Linux, macOS và WSL, nếu ngay trước đó đã nhập một số bằng `READI` rồi bấm Enter, thì `READC` sẽ đọc được ký tự xuống dòng đó.
- Trước mỗi lần `READC`, máy ảo gọi `fflush(stdin)`. Lệnh này không có tác dụng trên Linux/macOS/WSL, nhưng với bản biên dịch bằng MinGW/Dev-C++ trên Windows nó **xoá phần dữ liệu đã gõ mà chưa được đọc**. Vì vậy trên Windows, khi chương trình dùng `READC`, hãy gõ từng ký tự rồi bấm Enter, và không nên đưa dữ liệu vào bằng file hoặc ống dẫn.

## Nhập dữ liệu từ file

Với chương trình cần nhập nhiều dữ liệu, nên chuẩn bị sẵn một file và dùng chuyển hướng đầu vào `<`:

```bash
printf '2 2 2\n1 2 3 4 5 6 7 8\n' > input8.txt
./kplc tests/example8.kpl example8.bin
./kplrun example8.bin < input8.txt
```

Hoặc dùng ống dẫn:

```bash
echo "5 3" | ./kplrun example9.bin
```

Lưu kết quả ra file để so sánh:

```bash
./kplrun example8.bin < input8.txt > output8.txt
```

# Kiểm thử

## Kiểm thử tự động: make test

Thư mục `tests/expected/` chứa mã chuẩn (do trình biên dịch mẫu sinh ra) cho từng chương trình trong `tests/`. Lệnh `make test` dịch từng file `.kpl` rồi so sánh **từng byte** với mã chuẩn:

```text
$ make test
example1: OK
example2: OK
example3: OK
example4: OK
example5: OK
example6: OK
example7: OK
example8: OK
example9: OK
```

- `OK`: mã sinh ra giống hệt mã chuẩn.
- `DIFFERENT`: mã sinh ra khác mã chuẩn, hoặc trình biên dịch báo lỗi và không tạo được file.

File mã do `make test` sinh ra được lưu tại `tests/<tên>.out`, có thể xem lại bằng `./kplrun tests/<tên>.out -dump`.

## Tìm chỗ khác nhau khi gặp DIFFERENT

So sánh hai bản in mã để thấy chính xác lệnh nào khác:

```bash
./kplc tests/example4.kpl my4.bin -dump > mine.txt
./kplrun tests/expected/example4 -dump > expected.txt
diff mine.txt expected.txt
```

Nếu hai file giống nhau, `diff` không in gì. Ví dụ minh hoạ một kết quả `diff` khi có khác biệt:

```text
17c17
< 17:  DCT 4
---
> 17:  DCT 5
```

nghĩa là tại địa chỉ 17, mã của bạn là `DCT 4` trong khi mã chuẩn là `DCT 5`. Trường hợp này thường do quên cộng số tham số khi gọi chương trình con (`DCT 4 + số tham số`).

> `kplrun -dump` chạy được trên mọi file mã, kể cả file mã chuẩn, nên đây là cách tiện nhất để "đọc" một file mã nhị phân.

## Kiểm thử thủ công: chạy và đối chiếu kết quả

Mã giống hệt mã chuẩn là điều kiện đủ, nhưng nên chạy thử để hiểu chương trình. Bảng dưới đây cho dữ liệu vào và kết quả mong đợi của từng test (dòng `Press any key to exit...` cuối cùng được lược bỏ):

| Test | Nội dung kiểm tra | Dữ liệu vào | Kết quả mong đợi |
|---|---|---|---|
| example1 | Chương trình rỗng | – | *(không in gì)* |
| example2 | Hàm đệ quy, gán giá trị trả về | – | `1 2 6 24 120 720 5040` (mỗi số một dòng) |
| example3 | Thủ tục đệ quy, `FOR` lồng nhau, `READC`/`WRITEC` | `abcd` | Tháp Hà Nội với 2, 3, 4 đĩa (3, 7, 15 bước) |
| example4 | Mảng, thủ tục, hàm không tham số, `WHILE` | `3 10 20 30` rồi `n` | `10 20 30` rồi một giá trị của `SUM` |
| example5 | Khai báo hằng, kiểu, hàm rỗng | – | *(không in gì)* |
| example6 | Phạm vi lồng nhau, tham số `VAR` | – | *(không in gì)* |
| example7 | Vòng lặp `FOR` | – | `1 2 3 4 5 6 7` (mỗi số một dòng) |
| example8 | Mảng 3 chiều | `2 2 2` rồi `1 2 3 4 5 6 7 8` | `36` |
| example9 | Hàm/thủ tục lồng nhau, static link, gán giá trị trả về cho hàm bao ngoài | `5 3` | `11` hai lần |

### Ví dụ: example3 – Tháp Hà Nội

```text
$ ./kplc tests/example3.kpl ex3.bin
$ echo "abcd" | ./kplrun ex3.bin
    a    b    c    d
1113
2212
3132

1112
2213
...
```

Mỗi dòng gồm bốn số in liền nhau: số thứ tự bước `I`, đĩa `N`, cọc nguồn `S`, cọc đích `Z`. Ví dụ `1113` là *bước 1: chuyển đĩa 1 từ cọc 1 sang cọc 3*; `3132` là *bước 3: chuyển đĩa 1 từ cọc 3 sang cọc 2*. Đếm số dòng của mỗi nhóm phải được 3, 7 và 15 bước.

> Trên Linux/macOS/WSL, phải nhập bốn ký tự **liền nhau** (`abcd`). Nếu nhập `a b c d`, `READC` sẽ đọc cả dấu cách. Trên Windows, gõ từng ký tự rồi bấm Enter (xem mục [Chạy bằng kplrun](#chạy-bằng-kplrun)).

### Ví dụ: example9 – static link

```text
$ echo "5 3" | ./kplrun ex9.bin
11
11
```

Chương trình đọc `t = 5`, `n = 3` rồi gọi `fsum(3)`. Hàm `fsum` gọi `psum2`, `psum2` gọi `psum1` (cả hai thủ tục đều khai báo bên trong `fsum`):

- `psum1` tính `s = 1 + 2 + 3 = 6` và in `s + t = 11`. Biến toàn cục `t` được truy cập qua hai mức static link.
- `psum1` còn gán `fsum := s + t`, tức là gán giá trị trả về cho hàm bao ngoài `fsum`.
- Chương trình chính in giá trị trả về của `fsum`, cũng là `11`.

Nếu static link hoặc mức lồng nhau (`level` trong các lệnh `LA`, `LV`, `CALL`) bị sinh sai, kết quả sẽ khác `11`.

### Lưu ý về example4

Chương trình example4 có hai lỗi **cố ý để lại** trong chính mã KPL (không phải lỗi của trình biên dịch):

- Hàm `SUM` tính `S` nhưng không gán `SUM := S`, nên giá trị in ra là giá trị còn sót trên stack, không phải tổng.
- Mảng `A` có 10 phần tử chỉ số `0..9`, nhưng vòng lặp chạy `1..N`; khi `N = 10`, `A(.10.)` ghi tràn sang biến `N`.

Bài tập: sửa example4 để in đúng tổng các phần tử.

# Gỡ lỗi

## Lỗi khi biên dịch chương trình KPL

Khi chương trình nguồn có lỗi, `kplc` in ra **dòng–cột** và mô tả lỗi rồi dừng, **không tạo file mã**:

```text
$ cat e1.kpl
PROGRAM E1;
VAR X : INTEGER;
BEGIN
  Y := 1
END.
$ ./kplc e1.kpl e1.bin
4-3:Undeclared identifier.
```

Một số thông báo thường gặp:

| Thông báo | Nguyên nhân | Ví dụ |
|---|---|---|
| `Undeclared identifier.` | Dùng tên chưa khai báo | `Y := 1` khi chỉ khai báo `X` |
| `Invalid factor.` | Biểu thức thiếu toán hạng | `X := 1 + END` |
| `Type inconsistency` | Hai vế khác kiểu | `X := 'a'` với `X : INTEGER` |
| `Missing ';'`, `Missing ...` | Thiếu từ khoá hoặc dấu | thiếu `;`, `THEN`, `DO`, `END` |
| `Duplicate identifier.` | Khai báo trùng tên trong cùng phạm vi | hai biến `X` |

> Khi chương trình nguồn có lỗi, `kplc` vẫn trả về mã thoát 0. Hãy đọc kỹ output: chỉ khi không có thông báo lỗi nào thì file mã mới được ghi. Nếu trước đó đã có một file mã cùng tên, file cũ **vẫn còn nguyên**, nên chạy `kplrun` lúc này sẽ chạy phiên bản cũ của chương trình.

## Lỗi khi chạy

Máy ảo báo hai loại lỗi thời gian chạy, in ra sau dòng `Press any key to exit...`:

```text
$ ./kplrun e4.bin            # chương trình có X := 1 / 0

Press any key to exit...Runtime error: Divide by zero!
```

```text
$ ./kplrun r.bin             # hàm đệ quy sâu 100000 mức

Press any key to exit...Runtime error: Stack overflow!
$ ./kplrun r.bin -s=1000000  # tăng kích thước stack
100000
Press any key to exit...
```

`Stack overflow!` thường do đệ quy quá sâu (cần tăng stack bằng `-s=`) hoặc đệ quy không có điểm dừng (lỗi trong chương trình KPL).

## Chạy từng lệnh với -debug

Chế độ `-debug` giúp quan sát máy ảo thực thi từng lệnh. Mỗi bước, máy ảo in ra

```text
  <số bước>-<địa chỉ> :  <lệnh>
```

**thực thi lệnh đó**, rồi chờ người dùng gõ lệnh điều khiển (gõ một chữ rồi bấm Enter):

| Phím | Tác dụng |
|---|---|
| Enter | Chạy lệnh kế tiếp |
| `v` | Xem toàn bộ stack, có đánh dấu `<- t` (đỉnh) và `<- b` (base của frame hiện tại) |
| `t` | Xem đỉnh stack: `Top (chỉ số) = giá trị` |
| `a` | Nhập `level offset`, in địa chỉ tuyệt đối tương ứng |
| `m` | Nhập `level offset`, in giá trị ô nhớ tại đó |
| `c` | Tắt chế độ debug, chạy tiếp tới hết |
| `h` | Dừng chương trình |

Ví dụ: chạy example2, bấm Enter ba lần rồi gõ `v`:

```text
$ ./kplrun example2.bin -debug
     0-0   :  J 22
     1-22  :  INT 5
     2-23  :  LA 0,4
     3-24  :  CV
v

                           ----------
                         0|          | <- b
                           ----------
                         1|          |
                           ----------
                         2|          |
                           ----------
                         3|          |
                           ----------
                         4|          |
                           ----------
                         5| 4        |
                           ----------
                         6| 4        | <- t
                           ----------
```

Sau `INT 5`, frame của chương trình chính chiếm các ô `0..4` (ô 4 là biến `n`). `LA 0,4` đẩy địa chỉ của `n` (bằng 4) lên ô 5, `CV` sao chép đỉnh stack lên ô 6 – đúng như mã sinh cho câu lệnh `FOR n := ...`.

Khi gỡ lỗi chương trình có gọi chương trình con, hãy dùng `v` ngay sau lệnh `CALL` để kiểm tra 4 ô dành riêng của frame mới:

```text
b+0   giá trị trả về (chỉ dùng cho hàm)
b+1   dynamic link  – base của frame bên gọi
b+2   địa chỉ trả về
b+3   static link   – base của frame bao ngoài theo cú pháp
b+4…  tham số, sau đó là biến cục bộ
```

## Xem mã của từng câu lệnh

Để kiểm tra mã sinh cho một cấu trúc cụ thể, hãy viết một chương trình **thật nhỏ** chỉ chứa cấu trúc đó, rồi dùng `-dump`. Ví dụ, để xem mã của `IF ... THEN ... ELSE`:

```pascal
PROGRAM T;
VAR X : INTEGER;
BEGIN
  IF X > 0 THEN X := 1 ELSE X := 2
END.
```

```bash
./kplc t.kpl t.bin -dump
```

# Viết thêm test mới

Nên tự viết thêm test cho những cấu trúc mà bộ test có sẵn chưa bao phủ đủ. Quy trình:

1. Tạo file `tests/mytest1.kpl`, chương trình nên **in ra kết quả** để có thể kiểm tra bằng mắt.
2. Tính trước kết quả mong đợi bằng tay.
3. Dịch và chạy:

   ```bash
   ./kplc tests/mytest1.kpl mytest1.bin -dump
   ./kplrun mytest1.bin
   ```

4. Nếu có mã chuẩn do giảng viên cung cấp, đặt vào `tests/expected/mytest1` rồi chạy `make test`.

Một số ý tưởng test:

| Cấu trúc | Điều cần kiểm tra |
|---|---|
| Biểu thức | Thứ tự ưu tiên `*` `/` trước `+` `-`; kết hợp trái: `10 - 3 - 2 = 5`; dấu âm `-X` |
| `IF` lồng nhau | `IF ... THEN IF ... THEN ... ELSE ...` (ELSE thuộc IF gần nhất) |
| `WHILE` | Vòng lặp không chạy lần nào khi điều kiện sai ngay từ đầu |
| `FOR` | `FOR I := 5 TO 1` không chạy lần nào; biến đếm sau vòng lặp |
| Mảng | Mảng 2 chiều, chỉ số là biểu thức `A(.I+1.)(.J*2.)` |
| Tham số `VAR` | Thủ tục hoán đổi `SWAP(VAR A : INTEGER; VAR B : INTEGER)` |
| Phạm vi | Biến cùng tên ở các mức lồng nhau khác nhau |
| Đệ quy | Fibonacci, tổ hợp C(n, k) |

Ví dụ một test cho tham số tham chiếu:

```pascal
PROGRAM SWAPTEST;
VAR X : INTEGER; Y : INTEGER;

PROCEDURE SWAP(VAR A : INTEGER; VAR B : INTEGER);
VAR T : INTEGER;
BEGIN
  T := A; A := B; B := T
END;

BEGIN
  X := 1; Y := 2;
  CALL SWAP(X, Y);
  CALL WRITEI(X); CALL WRITEC(' '); CALL WRITEI(Y)
END.
```

Kết quả mong đợi: `2 1`.

# Các lỗi thường gặp

| Hiện tượng | Nguyên nhân và cách xử lý |
|---|---|
| `ld: unknown file type in 'codegen.o'` hoặc `file format not recognized` | Có file `.o` cũ biên dịch trên máy khác (ví dụ trên Windows). Chạy `make clean` rồi `make`. |
| `command not found: make` / `gcc` | Chưa cài công cụ biên dịch, xem mục [Chuẩn bị môi trường](#chuẩn-bị-môi-trường). |
| `permission denied: ./kplc` | File chạy mất quyền thực thi (thường do giải nén). Chạy `chmod +x kplc kplrun` hoặc biên dịch lại. |
| `Can't read input file!` | Sai đường dẫn file `.kpl` (với `kplc`) hoặc file mã (với `kplrun`). Kiểm tra bằng `ls`. |
| Sửa file `.h` nhưng kết quả không thay đổi | `Makefile` không biên dịch lại các file `.c` dùng header đó. Chạy `make clean && make`. |
| `Runtime error: Stack overflow!` | Đệ quy quá sâu hoặc không dừng. Xem mục [Lỗi khi chạy](#lỗi-khi-chạy). |
| Chương trình đứng yên không in gì | Máy ảo đang chờ nhập dữ liệu (`READI`/`READC`), hoặc đang ở chế độ `-debug` chờ phím. |
| `READC` trả về ký tự lạ hoặc vòng lặp kết thúc sớm | `READC` đọc phải dấu cách hoặc xuống dòng còn lại sau lần nhập trước (xem mục [Chạy bằng kplrun](#chạy-bằng-kplrun)). |
| Kết quả là số rất lớn hoặc vô nghĩa | Đọc phải ô nhớ chưa khởi tạo: biến chưa gán, hàm quên gán giá trị trả về, hoặc chỉ số mảng vượt giới hạn. |

# Phụ lục: tập lệnh máy ảo

Ký hiệu: `s` là stack, `t` là chỉ số đỉnh stack, `b` là base của frame hiện tại, `pc` là bộ đếm chương trình, `base(p)` là base của frame cách `p` mức theo static link.

| Lệnh | Tên | Ý nghĩa |
|---|---|---|
| `LA p,q` | Load Address | `t := t+1; s[t] := base(p)+q` |
| `LV p,q` | Load Value | `t := t+1; s[t] := s[base(p)+q]` |
| `LC q` | Load Constant | `t := t+1; s[t] := q` |
| `LI` | Load Indirect | `s[t] := s[s[t]]` |
| `INT q` | Increment t | `t := t+q` |
| `DCT q` | Decrement t | `t := t-q` |
| `J q` | Jump | `pc := q` |
| `FJ q` | False Jump | `if s[t] = 0 then pc := q; t := t-1` |
| `HL` | Halt | Dừng chương trình |
| `ST` | Store | `s[s[t-1]] := s[t]; t := t-2` |
| `CALL p,q` | Call | `s[t+2] := b; s[t+3] := pc; s[t+4] := base(p); b := t+1; pc := q` |
| `EP` | Exit Procedure | `t := b-1; pc := s[b+2]; b := s[b+1]` |
| `EF` | Exit Function | `t := b; pc := s[b+2]; b := s[b+1]` |
| `RC` | Read Char | `t := t+1; s[t] := ký tự đọc được` |
| `RI` | Read Integer | `t := t+1; s[t] := số nguyên đọc được` |
| `WRC` | Write Char | In ký tự `s[t]`; `t := t-1` |
| `WRI` | Write Integer | In số nguyên `s[t]`; `t := t-1` |
| `WLN` | Write Line | Xuống dòng |
| `AD`, `SB`, `ML`, `DV` | Số học | `t := t-1; s[t] := s[t] op s[t+1]` |
| `NEG` | Negative | `s[t] := -s[t]` |
| `CV` | Copy Top | `s[t+1] := s[t]; t := t+1` |
| `EQ`, `NE`, `GT`, `LT`, `GE`, `LE` | So sánh | `t := t-1; s[t] := (s[t] op s[t+1]) ? 1 : 0` |

**Quy ước gọi chương trình con** (do `kplc` sinh ra):

```text
INT 4                 ; dành 4 ô: giá trị trả về, DL, RA, SL
<đẩy các đối số>      ; tham số trị: giá trị; tham số VAR: địa chỉ
DCT 4 + <số tham số>  ; đưa t về trước frame mới
CALL <level>,<địa chỉ>
```

Trong thân chương trình con: `INT <kích thước frame>` ở đầu, `EP` (thủ tục) hoặc `EF` (hàm) ở cuối. Sau `EF`, giá trị trả về nằm ở đỉnh stack của bên gọi.

**Mã của câu lệnh FOR** `FOR v := e1 TO e2 DO S`:

```text
<địa chỉ v>     CV      <e1>    ST      ; v := e1, giữ lại địa chỉ v
CV      LI                              ; đẩy giá trị v
L1:  <e2>  LE  FJ L2                    ; v <= e2 ?
<S>
CV  CV  LI  LC 1  AD  ST                ; v := v + 1
CV  LI  J L1                            ; đẩy lại giá trị v, quay lại
L2:  DCT 1                              ; bỏ địa chỉ v khỏi stack
```

# Phụ lục: tạo lại tài liệu này

Tài liệu được viết bằng Markdown và chuyển sang PDF bằng `pandoc` với template [Eisvogel](https://github.com/Wandmalfarbe/pandoc-latex-template):

```bash
pandoc HUONG_DAN.md -o HUONG_DAN.pdf \
  --template eisvogel --pdf-engine=xelatex
```

Cần cài `pandoc`, một bản TeX có `xelatex` (TeX Live hoặc MacTeX) và template Eisvogel. Phần đầu file `.md` dùng font Arial và Consolas; nếu máy không có các font này, hãy đổi `mainfont`, `sansfont`, `monofont` sang font khác có đủ chữ tiếng Việt.
