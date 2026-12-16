# Trình Biên Dịch KPL sang RISC-V (RV32IM / RARS) — Sinh Mã Thanh Ghi Trực Tiếp

**Bài tập lớn môn Thực hành Chương trình Dịch (IT3323)**  
**Sinh viên thực hiện:** Bế Quốc Thành — MSSV: `20235830`  
**Kiến trúc đích:** RISC-V RV32IM trên trình giả lập **RARS**

---

## 1. Điểm nổi bật của kiến trúc mới (Zero Stack-Machine)

- **Không dùng máy ảo ngăn xếp trung gian:** Bỏ hoàn toàn `enum OpCode`, bỏ vùng đệm `__stack`, bỏ các lệnh giả lập `LA / LV / LI / LC push-pop`.
- **Giữ nguyên 100% Frontend:** `scanner.c`, `parser.c`, `symtab.c`, `semantics.c`, `token.c`, `error.c` giữ nguyên bản gốc.
- **Bộ quản lý & phân bổ thanh ghi (`regalloc.c`, `regalloc.h`):**
  - Theo dõi trạng thái của toàn bộ **32 thanh ghi RISC-V**: thanh ghi nào đang **USED** (giữ biến nào, tham số nào, hằng số hay giá trị tạm nào) và thanh ghi nào đang **FREE**.
  - Tự động cấp phát `s1..s11` cho các biến vô hướng & tham số trong hàm lá (*leaf scope*), giúp biến được giữ trực tiếp trên thanh ghi (ví dụ `A := 4; B := A + 5;` sinh thẳng `li s1, 4` và `addi s2, s1, 5`).
  - Dùng nhóm thanh ghi tạm `t0..t5` kèm cache nội khối cơ bản (LRU eviction) và tự động lưu/khôi phục các thanh ghi tạm còn sống qua lời gọi hàm đệ quy.
- **Chuẩn ABI & Stack phần cứng RISC-V:**
  - Dùng thanh ghi `sp` phần cứng đi xuống (`addi sp, sp, -frameBytes`), con trỏ khung `s0` (`fp`), địa chỉ quay về `ra`, truyền tham số `a0..a7`, giá trị trả về `a0`, Static Link qua `t6` lưu tại `12(s0)`.
  - Tối ưu toán hạng hằng (*constant folding*), cộng/trừ immediate 12-bit (`addi`), nhân lũy thừa 2 bằng dịch bit (`slli`), hợp nhất so sánh + rẽ nhánh (`beq`, `bne`, `blt`, `bge`, `bgt`, `ble`).

---

## 2. Cấu trúc các module Backend mới

| File | Vai trò |
|---|---|
| `regalloc.h`, `regalloc.c` | Bộ theo dõi & cấp phát thanh ghi RISC-V (`RegInfo regTable[32]`), xuất báo cáo `-reg` |
| `instructions.h`, `instructions.c` | Bộ đệm lưu trực tiếp các dòng lệnh hợp ngữ RV32IM, quản lý nhãn & xóa nhảy thừa |
| `codegen-internal.h` | Định nghĩa ngăn xếp mô tả toán hạng lúc biên dịch (`ValDesc`) & hàm tiện ích dùng chung |
| `codegen.h`, `codegen.c` | Sinh prologue/epilogue hàm, khung kích hoạt, gọi thủ tục/hàm chuẩn ABI (`a0..a7`), Static Link |
| `codegen-ops.c` | Sinh trực tiếp phép gán, mảng đa chiều, số học, rẽ nhánh hợp nhất và I/O `ecall` RARS |
| `main.c` | Hỗ trợ cờ `-dump` (in hợp ngữ `.s`) và `-reg` (in bản đồ thanh ghi đang dùng/trống) |

---

## 3. Hướng dẫn biên dịch và sử dụng

### 3.1. Biên dịch trình biên dịch `kplc`
```powershell
mingw32-make
# hoặc dùng gcc trực tiếp:
gcc -Wall -o kplc.exe main.c parser.c scanner.c reader.c charcode.c token.c error.c symtab.c semantics.c debug.c regalloc.c instructions.c codegen.c codegen-ops.c
```

### 3.2. Dịch file KPL sang RISC-V assembly (`.s`) và xem bảng thanh ghi
```powershell
.\kplc.exe tests\test_regalloc.kpl tests\test_regalloc.s -dump -reg
java -jar ..\rars.jar nc tests\test_regalloc.s
```

### 3.3. Kiểm thử tự động toàn bộ 9 chương trình mẫu trên RARS
```powershell
.\test_all.ps1
```
*(Trên Linux / macOS / WSL: `bash test_all.sh`)*
