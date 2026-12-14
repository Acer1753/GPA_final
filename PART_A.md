# Part A：Deferred shading、Blinn-Phong、Normal mapping、Bloom

室內、室外兩個專案都已實作，並在 Linux + Mesa（llvmpipe）上編譯、執行、截圖確認過。
**還沒有在 Windows 上測過**，12/16 執行檔測試前請務必用 demo 規格的電腦跑一次。

## 怎麼放進專案

| 資料夾 | 做法 |
|---|---|
| `indoor/src`、`indoor/shaders` | 整個覆蓋 template 的 `src/`、`shaders/`（`main.cpp` 會被取代，原本只是 ImGui demo） |
| `outdoor/src/StudentRenderer.cpp` | 取代原檔 |
| `outdoor/src/deferred/`、`outdoor/shaders/deferred/` | 新增資料夾，直接放進去 |

框架檔案（`main.cpp`、`framework/`、`terrain/` 等）**都沒有改動**。
放好之後重新執行一次 `cmake -S builder -B build ...`，讓 CMake 抓到新檔案。

---

## 室內（Indoor）

### 已完成的評分項目
- **Render scene correctly**：用 Assimp 載入房間和 trice（位置 `(2.05, 0.628725, -1.9)`，縮放 0.001），讀 mtl 的 Ka/Kd/Ks/Ns/map_Kd/map_Bump，葉子 alpha < 0.5 會 discard。
  初始相機 eye `(4, 1, -1.5)`、center `(3, 1, -1.5)`；ImGui 可以直接改 eye/center；視窗可以 resize。
  操作：滑鼠拖曳旋轉，W/A/S/D 移動，Q/E 下降/上升，按住 Shift 加速。
- **Deferred shading**：ImGui 的「Show」下拉選單可以切換 5 個 G-buffer（world position、world normal、ambient、diffuse、specular），vector 用 `normalize(v)*0.5+0.5` 顯示。
- **Blinn-Phong**：Ia 0.1、Id 0.7、Is 0.2；材質的 Ka、Ks、Ns 取自 mtl，diffuse 有 map_Kd 就用貼圖，沒有就用 Kd。
- **Normal mapping**：trice 使用 `tricnorm.jpg`，可用 checkbox 開關。
- **Bloom**：point light 在 `(1.87659, 0.4625, 0.103928)`，衰減係數 (1, 0.7, 0.14)；在光源位置畫半徑 0.22 的發光球（程式內產生，不需要 Sphere.obj），bloom 可用 checkbox 開關。

### 自己做的假設（如果助教另有說明，再一起調整）
- Blinn-Phong 頁面寫的「Eye position (-2.845, 2.028, -1.293)」，我當成**方向光的位置**，look-at 用 shadow 頁面的 `(0.542, -0.141, -0.422)`，光的方向是從 position 指向 look-at。兩者都可以在 ImGui 拖曳調整（shadow 規格要求光源可以即時移動）。
- point light 顏色預設白色，發光球強度預設 4（HDR）。

### 每一幀的流程（`main.cpp` 的 `renderFrame`）
```
shadowPasses -> geometryPass -> SSAO -> lightingPass -> SSR -> volumetric -> bloom -> compositePass -> NPR edges -> FXAA
```
（B 的部分已完成，見 `PART_B.md`。）

### G-buffer layout（`GBuffer.h`）
| attachment | 變數 | 格式 | 內容 |
|---|---|---|---|
| 0 | `g_gbuffer.position` | RGBA32F | world position，w = 1 代表該像素有幾何 |
| 1 | `g_gbuffer.normal` | RGBA16F | world normal（已套用 normal map） |
| 2 | `g_gbuffer.ambient` | RGBA8 | Ka × diffuse |
| 3 | `g_gbuffer.diffuse` | RGBA8 | diffuse color |
| 4 | `g_gbuffer.specular` | RGBA16F | rgb = Ks，a = Ns |
| 5 | `g_gbuffer.emissive` | RGBA16F | 自發光（bloom 的來源） |
| depth | `g_gbuffer.depth` | DEPTH24 | 可以拿來取樣（SSAO / SSR 用） |

光照結果存在 `g_hdr.color`（RGBA16F），而且和 G-buffer 共用同一張 depth。

### 給 B（陰影 / NPR / volumetric 等）
- `shaders/lighting.frag` 裡已經預留 `directionalShadow()` 和 `pointShadow()`，目前都回傳 1.0，把實作填進去就可以。
- texture unit 0–5 已經被 G-buffer 佔用，shadow map 請從 **unit 6 開始**用；要設的 uniform 寫在 `main.cpp` 的 `lightingPass()` 裡。
- 光源位置、look-at 已經有 `g.dirLightPos` / `g.dirLightTarget`，ImGui 也已經可以調整。

### 報告用截圖
```
main.exe --capture shot.ppm --mode 2 --eye 2.6,0.85,-1.6 --center 2.05,0.7,-1.9
```
`--mode`：0 = 最終畫面，1–5 = 五個 G-buffer，6 = emissive，7 = bloom。另外可以加 `--no-normal-map`、`--no-bloom`。

---

## 室外（Outdoor）

### 已完成的評分項目
- **Render scene correctly**：god view 和 player view 兩個視窗都畫出地形、magic stone（位置 `(25.92, 18.27, 11.75)`）、飛機（用 `airplaneModelMatrix()`）；player frustum 只畫在 god view；ImGui 有 Teleport 0/1/2 按鈕；fog 保留。
- **Deferred shading**：ImGui 的「Show」可以切換 5 個 G-buffer；切換到 G-buffer 時會設定 `Framework::rawDebug = true`，所以 G-buffer 畫面不會被套 gamma。
- **Blinn-Phong**：方向光 L = (0.4, 0.5, 0.8)，Ia 0.2、Id 0.64、Is 0.16；地形 Ks 0、Ns 1；飛機和石頭 Ks 1、Ns 32；ambient 等於 diffuse。
- **Normal mapping**：magic stone 使用 `StylMagicRocks_NormalOpenGL.png`，可用 checkbox 開關。
- **Bloom**：firefly 方塊是自發光的，bloom 可用 checkbox 開關，也可以調整 threshold、blur 次數、強度。

### 給 C（GPU-driven culling / CSM / firefly 點光源）
- **植被與建築**：在 `StudentRenderer.cpp` 的 `drawSceneGeometry()` 裡標了 `TODO(C)` 的位置畫。shader 要輸出和 `shaders/deferred/gbuffer_mesh.frag` 一樣的 6 個 output（location 0–5，格式見上面的表）。植被的 Ks = 0、Ns = 1、ambient = diffuse。
- **Cascade shadow map**：填 `shaders/deferred/lighting.frag` 的 `directionalShadow()`；shadow map 一樣從 texture unit 6 開始用。
- **Firefly 點光源**：
  - 方塊目前已經會畫，只畫和 player frustum 有交集的（用 `Framework::visibleFireflies()`），也有「Firefly cubes」checkbox。
  - 光照的部分請填 `lighting.frag` 的 `pointLights()`。
  - 如果要做 1000 隻 firefly 的效能排名，方塊要改成 instanced draw（目前是一隻一個 draw call）。
- **注意**：stb_image 的實作放在 `deferred/GLUtil.cpp`，**不要再 `#define STB_IMAGE_IMPLEMENTATION`**，要讀貼圖請用 `glutil::loadTexture()`。
- 每個 viewport 的 lighting 是分開做的（`lightingPass(view)`），所以 shader 裡拿到的 `uCameraPos` 就是該 view 的相機位置。
