# W03 / S5 — pm4-a825 发射器（IBWriter + sysmem A2D clear）

日期：2026-12-29
仓库：`/Users/ht/WorkBuddy/nativemetal-825`（分支 `feat/adreno825-ios26`，基 `19d7e705`）

## 1. 源码与行号

| 文件 | 内容 |
|---|---|
| `cpp/pm4-a825/include/pm4_a825/emitter_a825.hpp:22` | `A825ClearFormat::Rgba8Unorm` |
| 同上 `:27-40` | `SysmemClearDesc{va,width,height,stride_bytes,format,r,g,b,a,srgb}`、`kA825A2DClearDwords = 39u` |
| 同上 `:48/:53/:56` | `validate_sysmem_clear()` / `emit_sysmem_a2d_clear()` / `pack_clear_color_rgba8()` |
| `cpp/pm4-a825/src/emitter_a825.cpp:72-156` | A825 专用 39 dword 序列（全部走 Mesa 模板 pack，不碰 a740 常量） |
| 同上 `:78` | `A6XX_RB_A2D_PIXEL_CNTL(PIXEL_OP_DISABLED)` → REG `0x8c01` |
| 同上 `:82` | `A6XX_RB_A2D_BLT_CNTL(...)` → REG `0x8c00` |
| 同上 `:94` | `TPL1_A2D_BLT_CNTL(A8XX, .type=A6XX_TEX_2D)` → REG `0xb2d2` |
| 同上 `:98` | `SP_A2D_OUTPUT_INFO(A7XX, half_precision=false, ifmt=OUTPUT_IFMT_2D_FLOAT, FMT6_8_8_8_8_UNORM)` → REG `0xa9bf` |
| 同上 `:106` | `RB_A2D_CLEAR_COLOR_DW0..3`（pkt4, 4 regs）REG `0x8c2c..0x8c2f` |
| 同上 `:110-125` | `DEST_BUFFER_INFO` `0x8c17` + BASE_LO/HI `0x8c18/19` + PITCH `0x8c1a`（pack 内 `>>6`）；FLAG_BUFFER_BASE `0x8c20` pkt4×3 全 0 |
| 同上 `:132-151` | `GRAS_A2D_DEST_TL/BR` `0x8505/0x8506`、`SRC_XMIN..YMAX` `0x8501..0x8504`（值 `x<<8`）、`SCISSOR_TL/BR` `0x8507/0x8508` —— 全部 A8XX `0x85xx` bank |
| 同上 `:155-156` | `CP_BLIT_0(.op=BLIT_OP_SCALE)` → `CP_BLIT`(44) pkt7 count=1 = 1 个 CP_BLIT_SCALE |
| `cpp/pm4-a825/include/pm4_a825/pm4_a825_hw.h:16,23,26-29` | `NM_A825_CHIP_ID 0x44030000`、`UBWC_VERSION 5`、`NUM_CCU 4`、`NUM_SLICES 2`、`TILE_ALIGN 64x32`（真机探测值，非 740/K90 常量） |
| `tools/run_cpp_tests.py:708-760` | `run_pm4_a825_tests()` 已接入 `ib_writer_a825.cpp`/`emitter_a825.cpp`/`pm4_a825_emitter_test.cpp` 与 `-I cpp/pm4-a740/third_party/mesa-registers/generated` |

## 2. 常量真值证据（Mesa 85fda3b36405 生成头）

- `A8XX` chip enum = 8（`generated/adreno_common.xml.h`）。
- `GRAS_A2D_BLT_CNTL` / `GRAS_A2D_SRC_*` / `GRAS_A2D_DEST_*` / `GRAS_A2D_SCISSOR_*` 模板支持 `(A8XX, …)` → `0x85xx`；A7XX 为 `0x84xx`（测试断言序列里绝不出现 `0x8400..0x840b`）。
- `TPL1_A2D_BLT_CNTL(A8XX)` = `0xb2d2`，无 `start_offset_texels`。
- `SP_A2D_OUTPUT_INFO` 无 A8XX 变体，用 A7XX = `0xa9bf`。
- `A6XX_RB_A2D_DEST_BUFFER_PITCH` pack 内置 `>>6`，assert 16 位（因此 `stride>>6 <= 0xFFFF` 校验）。
- `A8XX_GRAS_A2D_*` 独立 struct 的 pack 函数未生成，必须走 VARIANT 模板。

## 3. 编译命令（ASan/UBSan，0 warning）

```
g++ -std=c++20 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-omit-frame-pointer \
  -I/Users/ht/WorkBuddy/nativemetal-825/cpp/pm4-a825/include \
  -I/Users/ht/WorkBuddy/nativemetal-825/cpp/pm4-a740/third_party/mesa-registers/generated \
  /Users/ht/WorkBuddy/nativemetal-825/cpp/pm4-a825/src/pm4_a825_chip.cpp \
  /Users/ht/WorkBuddy/nativemetal-825/cpp/pm4-a825/src/ib_writer_a825.cpp \
  /Users/ht/WorkBuddy/nativemetal-825/cpp/pm4-a825/src/emitter_a825.cpp \
  /Users/ht/WorkBuddy/nativemetal-825/cpp/pm4-a825/tests/pm4_a825_emitter_test.cpp \
  -o /tmp/a825build/pm4_a825_emitter_test && /tmp/a825build/pm4_a825_emitter_test
```

完整 stdout：`S5-w03-tests.log`（含 `run_pm4_a825_tests` 接线调用）。结果：

- `PASS: pm4-a825 IB writer + sysmem A2D clear emitter (ASan/UBSan clean)`（9 项 ok）
- `PASS: pm4_a825_hw live truth + A740/A830 leak rejection + GMEM tile budget`
- `run_pm4_a825_tests OK`（走 `tools/run_cpp_tests.py` 入口）

## 4. 测试覆盖要点

- 寄存器真值：A8XX GRAS `0x8500..0x8508`、TPL1 `0xb2d2`、SP `0xa9bf`、RB `0x8c00..0x8c2f`；A7XX GRAS `0x8400` 被拒。
- chip 门控：拒 `0x43050a01`/`0x43051401`/`0x44050001`，只放 `0x44030000`。
- validate：va=0 / 未 64B 对齐 / 宽高越界 / stride 未对齐或不足 width*4 或 `stride>>6 > 0xFFFF` 全拒。
- 颜色打包：`(1,0.5,0,1)→255/128/0/255`；sRGB `0.5→188`；NaN→0。
- 包解码：14 packet / 39 dword / DEST_BR=(1279,2771) / SRC=(0,1279,0,2771) / `CP_BLIT op=SCALE`。
- 预算分段：`max_dwords_per_ib=48` 每段 2 preamble+39=41，第二段重发 `RM6_DIRECT_RENDER`；`max_segments=1→TooManySegments` 且 IB 不变；`UnsplitPass`/`NoOpenSegment`。
- `.rd` 导出：`RD_CHIP_ID` size 8 = `0x44030000`，tag `NativeMetal-pm4-a825`；base 4K 未对齐→InvalidArgument。
- `IbWriter` 原语 + `context_reg_bunch` 仅收 `0x8000..0xBFFF` 且 bit10=0。

## 5. 失败回退开关

- 纯离线库：未接入任何真机路径；`run_pm4_a825_tests` 只在 `cpp/pm4-a825/src/pm4_a825_chip.cpp` 存在时执行。
- 回退：`git checkout -- cpp/pm4-a825 tools/run_cpp_tests.py`（或直接不编译该目录）即可，无内核/用户态依赖。
- 尚未做：S3 Mesa gen8 静态库、S6 `AnnibaleTransport` 21 方法、S7 120Hz/GOP 对接、`MACROTILE_MODE` 真值。