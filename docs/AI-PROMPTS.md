# AI 协作提示词集（NativeAdrenoMetalV2 · onyx A825）

> 直接复制使用。与 `evidence/onyx-ios26-docs/docs/plan/2026-12-29-unixnu-adaptation-ai-prompts.md` 配套；本文件额外加入「对标 Gen8 成功项目补齐差距」的提示词。

---

## 0. 总纲（每个会话开头必贴）

```text
你在协助移植原生 GPU 驱动 NativeAdrenoMetalV2 到 Redmi Turbo 4 Pro / POCO F7
（onyx，SM8735，Adreno 825 chip_id 0x44030000，Gen8.6.0，1280x2772@120Hz，
目标 iOS 27.2 24B119；当前基线 iOS 26.6.2 23G90 / XNU 12377.121.6 构建基线，
16 KiB CPU 页 + 4 KiB GPU/SMMU 页）。任何上机结论必须标明是 23G90 基线还是 24B119 目标，
不得用基线日志充当目标验收（见 docs/TARGET.md）。
仓库：CPAht/NativeAdrenoMetalV2-onyx-A825，先读 README.md、docs/STATUS.md、
docs/TRUTH.md、docs/GAP-ANALYSIS.md、docs/BENCHMARKS.md 再动手。

铁律：
1. 一切硬件写入必须有原厂固件/Android live/XNU MMIO 真值来源；查不到就标「缺真值」，
   禁止猜改寄存器、TLMM stride、eGPIO 位、PMIC、MACROTILE_MODE。
2. 单变量改码；一次只改一个开关/一个子系统；上机前给构建命令、sha256、回退镜像与判据。
3. 编译通过 ≠ 真机可用；主机测试通过 ≠ 原生栈跑通；区分「K90 Adreno8 内核线」与
   「NativeAdrenoMetalV2 用户态原生线」两条证据链，不得互相冒充。
4. 不采纳 metal2vulkan / Turnip 路线；不把 A740/A830/A840 常量或 sheng FPS 数字照搬进 A825。
5. 不提交 Apple IPSW / 厂商固件 / 签名 blob；大二进制只登记路径与 SHA-256。
6. 外部 API 只做只读分析与给思路，修改代码只由本地完成；输出要标注证据路径。
```

---

## 1. 只读对标与差距分析专用（外部 API / 外脑）

```text
只读分析任务，不要写代码、不要改文件。
基于 docs/BENCHMARKS.md 与 docs/GAP-ANALYSIS.md，对照：
- 总体最成功：breezeczz/UniXNU-caihong (77★, A750, macOS 27.3, 9/9 验收)
- 工程体系：zus12873/unixnu-huanmeng (71★, A740, 22 fork + PR 回灌)
- CI 工程化：TongHuaQWQ/UniXNU-uke-macOS (27★, A732, Metal 10561, 独立 bundle workflow)
- 最接近 Gen8 + iOS 26：chashaochang/NativeMetal-Adreno830 (93 提交, Mesa.patch 22 文件,
  NativeMetal.patch 49 文件, Stage-3 真机通过)

请回答：针对 onyx A825 (0x44030000, GMEM 0x260000, UBWC5/swizzle6, 4 CCU/2 slice,
1280x2772@120Hz) 的 T1「Mesa gen8 IR3 静态构建树 + ir3_pipeline 参数化」，
哪几处 A830 的 Mesa.patch 可以结构性复用、哪几处必须按 A825 重取真值？
给文件路径级清单和逐项依据；不要给出任何未经真值支持的寄存器数值。
证据包只使用 docs/STATUS.md + docs/TRUTH.md + evidence/W02/GPU/S0-S7-STATUS.md
+ evidence/W03/GPU/S5-pm4-a825-emitter.md（<= 35 KB）。
```

---

## 2. 单变量代码修改专用

```text
目标：只改一个变量 —— <填写：例如 cpp/air-to-nir/src/ir3_pipeline.cpp 的 chip_id 分派>。
要求：
1. 先列出将要修改的文件与精确行号，以及对应的真值来源；
2. 给出最小 diff，禁止顺带修改其它子系统或顺手「优化」；
3. 给出主机验证命令（run_air_tests.py / run_cpp_tests.py / cargo test --workspace 等）；
4. 给出真机上机命令、预期日志行、PASS/FAIL 判据与回退方式；
5. 明确写出本改动「未验证」的部分，不得用编译通过代替真机通过。
```

---

## 3. T1：Mesa gen8 IR3 编译链补齐

```text
当前现状：source/nativemetal-825/cpp/air-to-nir/src/air_to_nir_cabi.cpp:268-272
识别 NM_AIR_CHIP_ADRENO_825 但拒绝编译，因为 manifests/mesa_pin.json 钉住的
Mesa 85fda3b36405 不含 gen8 IR3 后端。
参考：chashaochang/NativeMetal-Adreno830 的 Mesa.patch（22 文件）与
本机 evidence/W1/GPU/freedreno_devices.py 中的 FD825 设备参数。

请设计最小可行方案：
- 需要哪些 Mesa gen8 静态库与构建选项（保留 HAVE_FUNC_ATTRIBUTE_PACKED=1 ABI 断言）；
- ir3_pipeline.cpp 如何按 chip_id 0x44030000 分派而不破坏 A740 路径；
- Format-v3 磁盘缓存、air-v3 / pso-v1 缓存是否兼容；
- 主机验收先跑哪几个测试，真机第一现场看什么日志；
- 与 docs/STATUS.md §3 P0 的门禁如何对齐。
只给方案与代码位置，不猜 A825 设备寄存器真值。
```

---

## 4. T2：`cpp/pm4-a825` 全量发射器

```text
基线：source/nativemetal-825/cpp/pm4-a825 已有 pm4_a825_hw.h、ib_writer_a825.*、
emitter_a825.*（39 dword sysmem A2D clear，A8XX 0x85xx bank）与 ASan/UBSan 测试
（见 evidence/W03/GPU/S5-pm4-a825-emitter.md）。
任务：规划下一个最小增量（gmem / UBWC5 / descriptors / sysmem_3d 四选一）。
约束：
- 只使用 Mesa 85fda3b36405 生成头中的 A8XX_* VARIANT 模板；
- 禁止出现 A7XX 0x8400..0x840b bank；
- 所有 A825 常量必须能回溯到 docs/TRUTH.md；
- 附 cffdump 等价校验与逐比特主机测试设计；
- 给出 run_cpp_tests.py 接线与回退方式。
```

---

## 5. T3：`AnnibaleTransport` 与 120 Hz GOP 对接

```text
现状：source/nativemetal-825/rust/backend-xnu-adreno/src/annibale.rs 只有 157 行 ABI 映射表；
真机 diag50/diag56（基线 23G90）中 NativeAdrenoMetalV2 已通过 K90 AnnibaleGPU 链路（不含 pm4-a825 发射器）产生
[NM-V2 pid=...] 提交与 FENCE-DONE，同时内核侧刚修好 diag50 TLBIVA 64 位掩码、
diag56 非页对齐 IB 检查（见 patches/9901-onyx-gpu-diag46-56-uncommitted.patch）。
任务：设计 AnnibaleTransport 21 方法如何映射到已验证的 AnnibaleGPU user client，
并把 evidence/W02/GPU/S7-panel-gop-truth.md 的面板/GOP/DSC/UBWC swizzle 6 真值
接到 XNU 显示路径。要求逐方法列出真值依据、失败回退和不可回退门禁
（BO_FAIL=0 / wrc=0 / smmu_fault=0 / context_fail=0 / didFinishFirstBoot=1）。
```

---

## 6. 上机判据与 FAIL 分诊专用

```text
上机结果见 <粘贴日志路径>。按以下判据判定，禁止凭单条日志宣称成功：
PASS 必要条件：check_capture.py PASS、BO_FAIL=0、wrc=0、didFinishFirstBoot=1、
  smmu_fault=0、context_fail=0、GPU_REPORT why=faulted=0、
  Failed to allocate MTLTexture=0、[NM-V2] 提交有对应 FENCE-DONE。
FAIL 时先分诊：0 字节（loader cmdline NUL / 打包）、早期 init 静默复位（成对 breadcrumb）、
  IB unmapped（页对齐检查）、SMMU permission fault（TLBIVA 高位 / guard PTE）、
  NO_RANGE reserve（用户态 IOVA 分配器与内核延迟释放冲突）。
给出首错行号、前后 20 行、对应源码位置与下一步单变量实验；不要一次改多项。
```

---

## 7. 结构性止损判定

```text
对 <子系统/方案> 做结构性可移植性裁决。要求：
1. 列出 Android 侧实际总线/固件/协议栈（来自 docs/TRUTH.md 与原始证据）；
2. 列出 iOS/XNU 侧已有或缺失的对应机制；
3. 若属于不同协议栈/无 PCI/私有闭源固件栈且与现有实现不兼容，
   明确给出「结构性不可移植」结论并止损，不提猜测性寄存器写入方案；
4. 记录可借鉴的方法论层内容（如分层/供电/时序方法），与不可搬用的寄存器常量分开。
```

---

## 8. 证据包打包规范（外部 API 输入）

```text
证据包 <= 35 KB；只含：docs/STATUS.md 相关段、docs/TRUTH.md 相关行、
对应 diag 报告与关键日志摘录（首错前后 20 行）、源码精确行号。
密钥、设备唯一标识、完整 1 MB 以上日志、厂商二进制不进包。
API 只输出分析与思路，代码改动由本地完成并走单变量上机。
```
