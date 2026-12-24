# ESLyric for AIMP

仿 foobar2000 [ESLyric](https://github.com/ESLyric/release) 的 AIMP 桌面歌詞外掛。獨立重寫，與 ESLyric 及 AIMP 官方無關。

適用 32 位元的 AIMP 5.40（Windows 10 以上）。

## 功能

- 桌面歌詞：暫停時自動隱藏、卡拉 OK 逐字、顯示／隱藏動畫、換行動畫（平滑可調方向與貝茲曲線，或淡入淡出）、字型與顏色（可設漸層）即時預覽
- 卡拉 OK 模式：有翻譯時顯示四行（目前句＋翻譯、下一句＋翻譯），各行大小與間距可分別調整
- 歌詞切換方式：「固定」目前句永遠在第一行；「切換」兩句在上下兩個位置輪流換，出現後不移動。兩種方式的對齊、切換動畫與卡拉 OK 設定分開記錄
- 歌詞處理：自訂動作清單，由上到下依序執行（簡繁轉換、空白行、移除或取代字元、字串、正則）
- 沒有歌詞時自動搜尋並儲存（網易雲、LRCLIB、ESLyric 的 JavaScript 搜尋腳本），優先選「原文＋中文翻譯」
- 搜尋優先度：自訂類型的先後（強化歌詞、原文＋中譯…），留空或都沒找到時用預設方式
- 手動搜尋視窗：列出所有來源的結果，標示類型（強化歌詞＝有逐字時間），可預覽後再選
- 編輯歌詞：歌詞上按右鍵，直接修改文字與時間
- 播放清單右鍵選單「ESLyric 歌詞」：搜尋、批次補齊、重新搜尋、寫入歌曲標籤、開啟歌詞檔
- 歌詞可存到歌詞資料夾、歌曲旁邊，或歌曲檔案的標籤
- 調整歌詞時間：歌詞上按右鍵，或 Shift + 滾輪（每格 0.5 秒，停手 5 秒後存檔）

## 安裝

用 AIMP 開啟 `aimp_eslyric.aimppack`，重新啟動 AIMP。設定在 AIMP「選項」視窗的 ESLyric 頁。

ESLyric 搜尋腳本不包含在內，請自行放到設定頁顯示的腳本資料夾。

## 建置

1. 安裝 Visual Studio Build Tools 2022（C++）與 Windows SDK。
2. 從 [AIMP 官方網站](https://www.aimp.ru) 下載 SDK（5.02 build 2360），把 C++ 標頭檔（`api*.h`）放到 `sdk/`。
3. 執行 `build.cmd`，輸出在 `build/`，並會跑自我測試。

## 第三方

- [QuickJS-ng](https://github.com/quickjs-ng/quickjs)（MIT，見 `third_party/quickjs/LICENSE`）
