# NOTICE — `mesa-85fda-ir3-opt.patch`

- **文件**：`mesa-85fda-ir3-opt.patch`（1261 行，8 个文件，全部在 `src/freedreno/ir3/`）
- **上游来源**：`https://github.com/UniXNU/NativeMetal`，PR **#154**，commit **`8558ee1`**
  （"perf(ir3,cache): add generic Mesa 85fda ir3 opts and async no-fsync disk cache"），作者 **`ye3912`**
- **目标版本**：Mesa **`85fda3b36405bcaea8bffc64aa4f2651dc90770d`** —— 与本仓 `manifests/mesa_pin.json` 钉的
  pin **完全相同**；补丁文件名与 PR 标题都写明 `85fda`。
- **许可**：该补丁作用于 Mesa（MIT），本仓仅作参照原件保存，不修改、不再分发二进制。
- **本仓对它的处理**（不是"拿来主义"，有验证记录）：
  - 在 T1 pin 快照 `/Users/ht/WorkBuddy/mesa-gen8-a825-t1/mesa` 上 `patch -p1 --dry-run` **8/8 文件干净**
    （无 fuzz、无 reject），随后实应用；
  - `ninja -C build-host src/freedreno/ir3/libfreedreno_ir3.a` **33/33 编过**，新增导出符号
    `_ir3_nir_cap_icache_loop_unroll`、`_ir3_sched_set_tight_sy_cap`；
  - 记录见 `evidence/T2-mesa-ir3-opt/apply-build.log`、正文见 `docs/T2.16-upstream-borrow-20261231.md` §1。
- **边界（务必先读）**：pin `85fda3b3` 的 ir3 **没有 gen8 后端**，本补丁只改善 A740/A750 路径，
  **不替代 Mesa pin 升级，也不给 A825 任何 IR3 能力**。运行时 A/B 未做。

> 保留本文件是为了遵守用户既有约定：外部参考 vendor 进 `reference/` 时必须附出处与许可说明，
> 且不得把"上游已验证"当成"我们已验证"。
