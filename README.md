# GPA 2026 Final Project

| 資料夾 | 內容 |
|---|---|
| `indoor/` | 室內場景（Indoor architecture rendering） |
| `outdoor/` | 室外場景（Outdoor environment rendering） |
| `PART_A.md` | Part A（deferred shading、Blinn-Phong、normal mapping、bloom）說明與給 B / C 的接口 |

## 第一次設定

`assets/` 和 `builder/external/`（assimp、glfw、glm 等，約 300 MB）太大，所以沒有放進 repo。
請從課程給的 zip 複製過來：

```
final_indoor_student/assets            -> indoor/assets
final_indoor_student/builder/external  -> indoor/builder/external
final_outdoor_student/assets           -> outdoor/assets
final_outdoor_student/builder/external -> outdoor/builder/external
```

## 編譯（在 indoor/ 或 outdoor/ 底下執行）

```powershell
cmake -S builder -B build -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DASSIMP_BUILD_TESTS=OFF -DASSIMP_BUILD_ASSIMP_TOOLS=OFF
cmake --build build --config Release --parallel
.\build\Release\CG2026.exe
```

## 繳交前

依照規定的結構複製成 `Group_XX_Indoor/`、`Group_XX_Outdoor/`（assets、shaders、src、main.exe、builder、report），
並且**不要**上傳 `build/` 和 `builder/`。
