# Part B：室內光影（Directional / Point shadow、Area light、Volumetric light、NPR）+ FXAA

全部做在 `indoor/` 裡，參數預設值都照 spec（https://gpa2026.nappingsheep.com/）。
已在 Windows + VS2022 編譯過，所有 shader 都能在實機 driver 上編譯、link；
已用 indoor assets 實際截圖確認：shadow、point light、area light、volumetric、NPR 都有正確出現（地板是 marble.jpg，白色是正常的）。

## 每一幀的流程（`main.cpp` 的 `renderFrame`）
```
shadowPasses -> geometryPass -> SSAO -> lightingPass -> SSR -> volumetric -> bloom
-> compositePass（輸出到 LDR target）-> NPR 邊緣 -> FXAA（關掉時只是複製）-> 螢幕
```

## 各項目

| 項目 | 做法 | 檔案 |
|---|---|---|
| Directional shadow (3) | 1024 正交 shadow map，eye/look-at 用 Blinn-Phong 那組光源，near 0.1、far 10、range 5。去 acne：polygon offset + slope bias + normal offset + 5×5 PCF | `Shadow.cpp`、`shadow.vert`、`shadow_dir.frag`、`lighting.frag` 的 `directionalShadow()` |
| Point shadow (5) | 1024 cube map，near 0.22、far 10；六個面分開畫（不用 geometry shader），存 `距離/far`；20 個方向的 PCF | `Shadow.cpp`、`shadow_cube.frag`、`lighting.frag` 的 `pointShadow()` |
| Area light (5) | 位置 (1, 0.5, -0.5)、顏色 (0.8, 0.6, 0)。diffuse 用多邊形 edge integral（LTC 論文的 identity 情況，含 horizon clipping，不需要查表）；specular 用 representative point。只有正面發光（one-way），場景裡畫一個正面發光的矩形 | `lighting.frag` 的 `areaLight()`、`Model::makeQuad()` |
| Volumetric (5) | GPU Gems 3 ch.13：先畫 occlusion（有幾何 = 黑、背景 = 0.19、光源球 = 白），再做 100 samples 的 radial blur；exposure 0.2、decay 0.96815、weight 0.58767、density 0.926、sample weight 0.4。光源預設跟著方向光 × (5, 2.5, 5) | `Volumetric.cpp`、`volumetric_mask.frag`、`volumetric_scatter.frag` |
| NPR (2) | 3 階 step shading（在 lighting pass 量化）+ Sobel 邊緣；邊緣有兩種：Objects only（G-buffer depth + normal）、Final result（最終顏色亮度），對應 spec 的兩張範例圖 | `lighting.frag`、`npr_edge.frag` |
| SSAO (2，原本是 A 的) | view space 半球 kernel 64 samples、半徑 0.3、bias 0.025，4×4 noise 旋轉 + 4×4 blur；乘在 ambient 上（ImGui 可選擇乘在所有光源上） | `ScreenSpace.cpp`、`ssao.frag`、`ssao_blur.frag` |
| SSR (5，原本是 A 的) | view space ray march（96 步、最遠 4 m、厚度 0.15）+ 8 次 binary search；反射率用 Ks，預設只有朝上的表面（地板、桌面）會反射，因為幾乎所有材質 Ks 都是 0.5；邊緣 / 距離淡出 | `ScreenSpace.cpp`、`ssr.frag` |
| FXAA (2) | FXAA 3.11 quality 版（luma 邊緣偵測 + 12 步 edge search + subpixel） | `fxaa.frag` |

shadow map 只有在光源或參數改變時才重畫（場景是靜態的）。

## ImGui
新增 Directional light shadow、Point light shadow、Area light、Volumetric light、NPR、FXAA 六個區塊，每個都有開關；
光源位置可以拖曳（spec 要求即時移動），area light 有 yaw / pitch / roll 可以旋轉。
「Show」多了三個 debug 畫面：directional shadow map、volumetric occlusion、volumetric scattering。

## 自己做的假設
- spec 沒給 area light 大小：預設寬 0.6、高 1.0，朝 +X（yaw 90°），強度 3，都可以在 ImGui 調。
- volumetric 的光源球半徑 spec 沒給：預設 1.0。「Sample weight 0.4」當成 scattering 疊加到畫面的權重。
- NPR 預設關閉（demo 時再打開）；FXAA 預設開啟。

## 給 A
- texture unit：lighting pass 用了 6（dir shadow）、7（point shadow cube）；composite 用了 6–9。
- SSAO / SSR 的位置還是在 `lightingPass()` 和 volumetric 之間。

## 截圖 / 測試
```
main.exe --capture shot.ppm [--no-fxaa] [--npr] [--edge-mode 1|2] [--no-volumetric] [--no-area-light] [--no-shadows]
```
`--mode`：8 = directional shadow map，9 = volumetric occlusion，10 = volumetric scattering，11 = SSAO，12 = SSR（只有反射）。另外可以加 `--no-ssao`、`--no-ssr`。
