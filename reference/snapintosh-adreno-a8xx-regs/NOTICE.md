# 参考源码来源与许可说明（Snapintosh A8xx 寄存器头）

本目录收录 `https://github.com/Snapintosh/Snapintosh` 的 `gpu/adreno-kext/include/AdrenoA8xxRegs.h` 单文件，**仅作常量交叉核对查表用，不参与本仓库任何编译或测试目标**。

| 项 | 内容 |
|---|---|
| 上游 | `Snapintosh/Snapintosh`，`main` @ 2026-12-31 抓取 |
| 文件 | `AdrenoA8xxRegs.h`，562 KB / 8,763 行，4,051 个 `A8XX_REG_*` 寄存器 + 2,682 组字段 `__SHIFT/__WIDTH/__MASK` |
| 许可 | 文件头自带 MIT 声明（"generated from Mesa's freedreno register database"，含 Copyright (C) 2013 Rob Clark 等原文） |
| 重要限制 | 它不是独立的第二来源：其内容派生自 Mesa 的 register DB。与本仓 pin 的 Mesa 生成头一致只能证明**没有转写漂移**，不能当硅证据 |

核对脚本 `tools/crosscheck_a8xx_regs.py`，报告 `evidence/T2.8-reg-crosscheck/a8xx-reg-crosscheck.txt`。
