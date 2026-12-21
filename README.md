# 截图
<img width="1920" height="1080" alt="Capturer_2026-12-22_004450_763" src="https://github.com/user-attachments/assets/aedc85f1-d0b1-4a55-819d-8fda0c0d84d4" />
<img width="1920" height="1080" alt="Capturer_2026-12-22_004510_002" src="https://github.com/user-attachments/assets/0f37433d-4587-424d-93ee-c58c74d23471" />



# ExGangWars Enhanced

基于 [ExGangWars](https://github.com/CookiePLMonster/ExGangWars) 的 GTA San Andreas ASI 帮派战争扩展。

本模组保留 ExGangWars 原有的 CJ 主动帮派战争，同时增加自动帮派战争、地图 MOD Zone 支持、真实 NPC 战斗、战场资源加载、领地持久化、地图标记和战争提示。

> 适用于 **GTA San Andreas 1.0 US**。需要可用的 ASI Loader。不要与原版 `ExGangWars.asi` 同时安装。
>
> **重要：本模组会把地图地盘归属和帮派信息写入 GTA SA 原版 ZoneInfo，并随存档保存。建议开新存档游玩；如果要使用旧存档，请先备份。**

## 近期变更

- FLA Zone 支持已实测：`[IPL] Navigation zones = 440` 时，本模组读取到 `capacity=440`，并成功扫描超过原版 380 的 Zone（测试中 `navigation=381, mapped=380`）；扩展后的 NavigationZone/ZoneInfo 数组和容量均由游戏函数动态解析。
- Zone 扫描改为通过游戏函数解析当前 NavigationZone/ZoneInfo 数组基址，并读取游戏实际容量；安装 fastman92 Limit Adjuster 并提高 `[IPL] Navigation zones` 后，本模组可以跟随其扩展后的数组，不再固定为 380。
- NPC 随机武器池改为由 `RandomWeaponIDs` 显式控制。默认池为 9 把稳定枪械加催泪瓦斯；自动扫描全部武器的行为已撤回，默认不再随机到 RPG、手榴弹、燃烧瓶等武器。
- 新增 `RandomNPCArmorChance`：每个 NPC 默认有 20% 概率额外获得 100 护甲；防弹衣作为独立护甲处理，不作为武器。
- 保留此前的自定义 NPC 雷达标记、自动战争开始/结束提示、NPC 任务清理和延迟释放等改动。
- README 补充地图 Zone、武器 ID 和 NPC Ped Group/模型 ID 的 MOD 内容限制。

## 功能特性

### 原版 ExGangWars 兼容

- 保留 CJ 主动对所有可战斗帮派发动战争的补丁。
- 保留 `[GangN]` 的 `TurfColour`、`CanFightWith` 和 `AttackBlip` 配置。
- CJ 战争的区域范围限定为原版 57 个 CJ 战争 Zone，以及 `[EnhancedZones]` 中显式启用的 Zone。
- 原版 57 个 CJ 战争 Zone 包括 Los Santos 的 53 个常驻帮派领地和 El Corona/Little Mexico 的 4 个 Aztecas 任务区。
- San Fierro 的 12 个帮派区（Rifa、Da Nang、Triads）默认不参与 Enhanced、不参与 CJ 战争、不显示领地颜色、不计入领地统计；需要时可通过 `[EnhancedZones]` 显式启用，并保留其原版 GangStrength 和帮派人口。

### Zone 与地图 MOD 支持

- 扫描游戏当前加载的全部 Navigation Zone，包括地图 MOD 新增的 Zone。原版数组容量为 380；使用 fastman92 Limit Adjuster 扩展 `Navigation zones` 后，本模组会通过游戏函数读取扩展后的数组和实际容量。
- 使用 Zone Label 作为稳定识别名；重复 Label 使用 `#1`、`#2` 后缀。
- 检测共享 ZoneInfo，并为参与 Enhanced 的 Zone 分配独立 ZoneInfo，避免修改一个领地的 GangStrength 影响另一个领地。
- 领地归属和 GangStrength 保存在 GTA SA 原版 ZoneInfo 数据中，不使用独立 `.dat` 文件，随原版存档保存。
- 首次初始化 INI 指定的领地默认归 Grove Street；已有存档数据不会被重置。
- 支持 `[EnhancedZones]` 和 `[ZoneStrength]`，可指定原版普通区域、San Fierro 区域、地图 MOD 区域以及自定义初始强度。

### 自动帮派战争

- 独立的状态机：定时选择领地、随机选择攻击方、无人参与时按概率结算。
- 真实战斗触发采用目标 Zone 的**水平距离**判定：玩家进入目标 Zone，或距离目标 Zone 矩形边界 `PlayerActivationDistance` 米以内时触发；不再使用相邻 Zone 判定。
- 默认触发半径为 50 米；设为 0 表示只在目标 Zone 内触发。
- 资源加载使用目标区域内离玩家最近的点，而不是 Zone 中心，减少因资源未加载导致的开战超时。
- 真实 NPC 战斗有倒计时。到期时存活人数较多的一方获胜；人数相同则防守方保留领地；设为 0 表示不限时。
- 自动战争进行期间阻止原版 CJ 战争抢占同一真实战场；原版战争进行期间暂停自动调度。

### NPC 战斗

- 每个 NPC 从对应帮派 Ped Group 的可用模型列表中独立均匀随机选择模型（允许重复）。当前读取引擎 Ped Group 数组，只使用前 21 个模型且 Group ID 必须小于 57；模型 ID 必须小于 30000。详情见 [MOD 内容支持限制](#mod-内容支持限制)。
- 每个 NPC 的武器从 `RandomWeaponIDs` 列出的武器 ID 中独立均匀随机选择，不再自动扫描全部武器。默认列表保持之前稳定的 9 把枪加催泪瓦斯（`17`），以降低刚加入大量新武器时出现兼容性和稳定性问题的风险。MOD 新增武器只要在游戏武器表中有有效定义，把其 ID 加入 `RandomWeaponIDs` 即可参与随机；`RandomNPCWeapons=0` 时固定使用 Micro Uzi。
- 防弹衣不是 `GiveWeapon` 可装备的武器，不能作为武器 ID 进入武器池。本模组把防弹衣实现为独立随机护甲：每个 NPC 默认有 20% 概率获得 100 护甲，同时仍会获得一把随机武器；`RandomNPCArmorChance` 可在 INI 调整，设为 0 关闭。
- NPC 使用局部关系与攻击任务战斗，不修改全局帮派关系。
- NPC 数量由 `[DynamicWar]` 中的 `NPCCountPerSide` 决定，当前代码没有每边人数硬上限。
- 生成策略优先选择玩家附近、可容纳足够道路节点的局部簇；每个节点最多生成 `BattleMaxNPCsPerNode` 个 NPC，附近节点不足时才在节点周围 4 米内叠加生成。
- 生成的 NPC 使用 Handle 管理；死亡、离开战场和战争结束后不会立即删除，先清除攻击任务和锁定目标，再交还游戏人口系统自然清理。

### 地图与提示

- 战场中的每个存活 NPC 使用对应帮派颜色绘制雷达标记；标记由模组直接绘制，不占用游戏原版有限的 `CRadar` Blip Trace 池，因此双方全部 NPC 都能显示标记。
- 标记在 NPC 死亡、离开战场和战争结束后消失；可由 `ShowNPCBlips` 关闭。
- 自动帮派战争开始和结束时，可通过 `ShowWarNotifications` 在左上角显示原版黑框帮助提示，提示包含目标 Zone 的 label 和 text label。
- 当前战争通知针对 Enhanced 自动战争；原版 CJ 主动发起的战争保留原版提示。

### 存档与安全

- 本模组会把地图领地归属和 GangStrength 写入 GTA SA 原版 ZoneInfo，并随存档保存。因此建议开新存档游玩；如果要继续使用旧存档，请先备份。
- 自动战争进行中的临时状态不写入存档；读档后自动战争重新等待。
- 战争正常结束后不删除存活 NPC，而是恢复关系并交给游戏正常人口/距离系统管理。
- 离开战场的 NPC 先标记为移出战斗并延迟清理，不在战斗过程中直接 `CPopulation::RemovePed()`。
- 兼容 GTA SA 1.0 US 原版补丁地址；当前构建目标为 x86。

## 安装

1. 备份游戏目录，避免覆盖原版文件。
2. 移除或禁用游戏根目录原有的 `ExGangWars.asi`，避免两套补丁重复安装。
3. 确保游戏已有 ASI Loader。
4. 建议开新存档游玩；如果要读取旧存档，请先备份。
5. 将 `ExGangWarsEnhanced.asi` 和 `ExGangWarsEnhanced.ini` 放到 `gta_sa.exe` 所在目录。
6. 启动游戏，日志写入 `ExGangWarsEnhanced.log`。

如果游戏中存在原版 `ExGangWars.ini`，本模组会读取 `ExGangWarsEnhanced.ini` 并在缺少配置项时回退到 `ExGangWars.ini`。全新安装只需要 `ExGangWarsEnhanced.ini`。

## 主要配置

配置示例和完整注释见 [ExGangWarsEnhanced.ini](ExGangWarsEnhanced.ini)。

| 配置项 | 说明 |
|---|---|
| `NPCCountPerSide` | 每边生成人数。下限为 1，无代码硬上限；完全按 INI 数值生成。默认 24。 |
| `PlayerActivationDistance` | 目标 Zone 边界外触发真实战斗的距离（米）。默认 50；设为 0 只在目标 Zone 内触发。 |
| `BattleSpawnClusterRadius` | 寻找局部道路节点簇的范围（米）。默认 35。 |
| `BattleMaxNPCsPerNode` | 单节点最多 NPC 数，范围 1-16；默认 4。降低此项会使用更多节点分散 NPC，但需要附近有足够节点。 |
| `RandomNPCWeapons` | 是否从 `RandomWeaponIDs` 中随机抽取 NPC 武器；默认 1。关闭时固定 Micro Uzi。 |
| `RandomWeaponIDs` | 逗号分隔的武器 ID 列表；默认 `22,24,25,26,28,29,30,31,32,17`。只有列表中的有效武器 ID 会进入随机池；MOD 武器 ID 也加在这里。 |
| `RandomNPCArmorChance` | 每个 NPC 额外获得 100 护甲的概率（0-100）；默认 20。防弹衣作为独立属性处理，不作为武器抽取。 |
| `ShowNPCBlips` | 是否绘制 NPC 自定义雷达标记；默认 1。 |
| `ShowWarNotifications` | 是否显示自动战争开始/结束提示；默认 1。 |
| `BattleTimeLimitSeconds` | 真实战斗倒计时秒数；0 表示不限时。默认 180。 |
| `FirstWarDelaySeconds` | 读档/新游戏后第一场自动战争等待时间。默认 30。 |
| `WarIntervalSeconds` | 两场自动战争之间的间隔。默认 30。 |
| `UnattendedWarSeconds` | 无人参与时自动结算的等待时间。默认 120。 |
| `EnableRealBattle` | 是否启用真实 NPC 战斗；默认 1。设为 0 可只调试无人参与结算。 |
| `PreferNearbyTestZone` | 测试用：优先选择玩家当前领地或最近领地；正常游戏默认 0。 |
| `EnableOriginalGangZones` | 是否启用原版帮派 Zone 的 CJ 战争支持；默认 1。 |
| `[EnhancedZones]` | 额外启用 INI 指定的原版区域或地图 MOD Zone。 |
| `[ZoneStrength]` | INI 指定的初始 GangStrength。 |

`ShowWarNotifications` 的提示内容示例：

```text
Gang war started in zone LIND1A (LIND)
Gang war ended in zone LIND1A (LIND)
```

## 构建

需要：

- Visual Studio 2022/2026 的 x86 C++ Build Tools（工程使用 C++23）。
- CMake 3.20 或更高。
- 已按 GTA SA 1.0 US 目标构建的 [Plugin-SDK](https://github.com/DK22Pac/plugin-sdk)，包含 `plugin_sa`、`shared` 和 `output/lib/Plugin.lib`（Debug 为 `Plugin_d.lib`）。

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A Win32 `
  -DPLUGIN_SDK_DIR="C:/path/to/plugin-sdk"
cmake --build build --config Release
```

如果使用 Visual Studio 2026，请把生成器替换为 `"Visual Studio 18 2026"`。也可以先设置环境变量 `PLUGIN_SDK_DIR` 再运行 CMake。

输出文件：

```text
build/Release/ExGangWarsEnhanced.asi
```

## 已知问题

- **高人数下仍可能卡死或闪退。** 当前测试中每边 40 人相对稳定，但每边 64 人曾出现卡死/闪退。已进行的生命周期和任务清理修复降低了相关风险，但尚未完全解决高人数问题。`NPCCountPerSide` 已移除代码硬上限，完全按 INI 配置，请自行控制人数。
- 运行时对象池统计和动态人数上限尚未加入；当前人数下限仍为 1，上限由 INI 决定。
- 高人数时大量 NPC 会明显增加 AI、任务和渲染负担；这不只是 Ped Pool 容量问题。
- 默认武器池已回退到稳定的 9 把枪加催泪瓦斯。如果手动把 RPG、手榴弹、燃烧瓶等爆炸/范围武器 ID 加入 `RandomWeaponIDs`，会显著增加爆炸、火焰、自伤和高人数下的混乱程度，可能加剧卡死/闪退问题。
- 战争通知使用原版帮助提示，可能替换当前显示的其他帮助文字。

## 兼容性与限制

- 二进制补丁针对 GTA SA 1.0 US；其他版本不保证可用。
- 自动战争临时状态不写入存档；读档后会自动战争重新等待。
- 当前战争通知只覆盖 Enhanced 自动战争，不覆盖原版 CJ 主动战争。
- 需要 ASI Loader；不要与原版 `ExGangWars.asi` 同时安装。

## MOD 内容支持限制

| 内容 | 当前支持 | 限制 |
|---|---|---|
| 地图 MOD 新增 Zone | 可在 `[EnhancedZones]` 中指定为帮派 Zone | 必须是 Navigation Zone，不能只是 map zone；原版约 380 个 Navigation Zone/ZoneInfo；使用 fastman92 Limit Adjuster 的 `[IPL] Navigation zones` 扩容后，本模组会读取扩展后的实际容量（FLA 同时扩展 ZoneInfo）；共享 ZoneInfo 且数组已满时会被排除 |
| 武器 MOD 新增武器 | 将武器 ID 加入 `RandomWeaponIDs` 后可随机 | 仅接受 0-79 号 ID（游戏 `MAX_WEAPON_INFOS` 为 80）；必须有有效武器信息、模型和槽位，无效 ID 会被跳过并记录警告 |
| 帮派 Ped Group 新增模型 | 加入现有帮派 Ped Group 的可用槽位后可随机 | Group ID 必须在 0-56 范围内；每组最多 21 个模型；模型 ID 必须小于 30000 |

### NPC 模型限制说明

这些限制来自当前实现与游戏引擎数据：

- `CPopulation::m_PedGroups[57][21]` 和 `CPopulation::m_nNumPedsInGroup[57]` 是引擎固定数组，当前 Mod 的 `Group < 57` 和每组 21 个模型上限直接对应它们。
- `pedgrp.dat` 的加载器每组最多读取 21 个模型，第 22 个及之后的模型不会被游戏加载。
- `model < 30000` 是本模组自己的检查；`CEntity::m_nModelIndex` 是 16 位有符号 `short`，游戏的实体模型索引实际上限为 32767。因此理论上可以把 30000 上限放宽到 32767，但不能超过该范围。
- FLA 的 `[PED STREAMING] Pedgrp peds per group` 可以扩展游戏每组的模型数量，但本模组当前仍按 21 个模型读取，尚未接入该扩展；Ped Group 数量也仍固定为 57。
- 当前没有实现“每帮派额外模型列表”来绕过 Ped Group 57/21 限制。如果只针对自动战争 NPC 做这种列表，可以绕过引擎 Ped Group，但不会改变游戏原版帮派人口系统；要让原版 Ped Group 本身支持更多 Group 或更多模型，需要扩展引擎数组/加载器或使用相应 Limit Adjuster。

## 测试配置

`tests/` 中保留了若干手动测试用 INI 配置，覆盖自动战争、真实战斗、倒计时、生成距离和 NPC 清理等场景。它们是手动测试配置，不是自动化测试套件，可按需上传或忽略。

## 致谢

- [ExGangWars](https://github.com/CookiePLMonster/ExGangWars) 原作者 Silent 及贡献者。
- [Plugin-SDK](https://github.com/DK22Pac/plugin-sdk) 作者 DK22Pac 及贡献者。
- [GTA Reversed](https://github.com/gta-reversed/gta-reversed) 研究对象和社区。

## 许可证

MIT。详见 [LICENSE](LICENSE)。
