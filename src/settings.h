// The settings table, and the "ESLyric" page in AIMP's preferences that is generated from it.
#pragma once
#include "lyrics.h"
#include "apiPlugin.h"
#include "apiGUI.h"
#include "apiOptions.h"
#include <shellapi.h>
#include <commdlg.h>
#pragma comment(lib, "comdlg32.lib")

using winrt::com_ptr;
extern IAIMPCore* core;
extern HINSTANCE hInst;

// ---------- AIMP helpers ----------
inline com_ptr<IAIMPString> MakeStr(const wstring& s)
{
	com_ptr<IAIMPString> r;
	if (SUCCEEDED(core->CreateObject(IID_IAIMPString, r.put_void()))) r->SetData(const_cast<wchar_t*>(s.data()), (int)s.size());
	return r;
}
inline wstring FromStr(IAIMPString* s) { return s ? wstring(s->GetData(), s->GetLength()) : L""; }

template <class T> struct Object : T {
	LONG refs = 0;
	HRESULT WINAPI QueryInterface(REFIID iid, void** out) override
	{
		if (!out) return E_POINTER;
		*out = iid == IID_IUnknown || iid == Iid() ? this : nullptr;
		return *out ? (AddRef(), S_OK) : E_NOINTERFACE;
	}
	ULONG WINAPI AddRef() override { return InterlockedIncrement(&refs); }
	ULONG WINAPI Release() override
	{
		LONG r = InterlockedDecrement(&refs);
		if (!r) delete this;
		return r;
	}
	virtual ~Object() = default;
	virtual GUID Iid() const { return IID_IUnknown; }
};

// ---------- table ----------
// New lyrics source: put an ESLyric script in the scripts folder (kScripts lists them). Built-in ones: a row here, a flag in Options, a call in Finder::BuiltIn.
enum Kind { kCheck, kCombo, kSpin, kColor, kText, kFolder, kFont, kMemo, kButton, kScripts, kGradient, kRules };
enum Opt {
	oShow, oTopMost, oHideNoLyrics, oHidePaused, oHideFull, oAnim, oAnimMs, oLocked, oTwoLines, oShowRef, oWidth, oSwitch, oAlign1, oAlign2, oLineAnim, oLineDir, oLineMs, oLineCurve, oResetPos,
	oFontName, oFontSize, oBold, oItalic, oColHi, oColRow2, oEffect, oEffColor, oEffWidth, oLineGap, oHoverColor, oHoverAlpha,
	oKaraoke, oFps, oColUnplayed, oKSize1, oKRef1, oKSize2, oKRef2, oKRefGap, oKGap, // four in a row: the sizes of Painter's rows
	oAutoSearch, oLocalFirst, oSrcFile, oSrcTag, oSrc163, oSrcLrclib, oScripts, oScriptDir, oOpenScripts, oMinScore, oOrder, oFolder, oSubDirs, oSkipSongs,
	oRules, oConvertRef,
	oSaveMode, oSavePlace, oSaveName, oSaveEnc, oCount
};
struct Def { const wchar_t* key; Kind kind; int page; const wchar_t* label; int def = 0, lo = 0, hi = 0; const wchar_t* text = L""; }; // text: combo items or the default string
inline const wchar_t* const kPages[] = { L"桌面歌詞", L"字型與色彩", L"卡拉OK模式", L"歌詞搜尋", L"歌詞來源", L"歌詞處理", L"歌詞儲存" };
inline const Def kDefs[oCount] = {
	{ L"Show", kCheck, 0, L"啟用桌面歌詞", 1 },
	{ L"TopMost", kCheck, 0, L"桌面歌詞始終置於最上層", 1 },
	{ L"HideNoLyrics", kCheck, 0, L"無同步歌詞時隱藏桌面歌詞（關閉時改為顯示歌名）", 1 },
	{ L"HidePaused", kCheck, 0, L"播放暫停時隱藏桌面歌詞", 1 },
	{ L"HideFullscreen", kCheck, 0, L"桌面其他視窗全螢幕時隱藏桌面歌詞", 0 },
	{ L"Anim", kCombo, 0, L"顯示／隱藏動畫", 1, 0, 0, L"無|淡入淡出|滑動|縮放" },
	{ L"AnimMs", kSpin, 0, L"動畫播放時間（毫秒）", 300, 50, 5000 },
	{ L"Locked", kCheck, 0, L"鎖定桌面歌詞位置（滑鼠穿透，按住 Ctrl 暫時解鎖）", 0 },
	{ L"TwoLines", kCombo, 0, L"顯示行數", 1, 0, 0, L"顯示單行|顯示雙行" },
	{ L"ShowRef", kCheck, 0, L"顯示參照行歌詞（翻譯）", 1 },
	{ L"Width", kSpin, 0, L"寬度（螢幕的 %）", 70, 20, 100 },
	{ L"LineSwitch", kCombo, 0, L"歌詞切換方式", 0, 0, 0, L"固定|切換" },
	{ L"Align1", kCombo, 0, L"首行對齊", 1, 0, 0, L"靠左對齊|置中對齊|靠右對齊" },
	{ L"Align2", kCombo, 0, L"次行對齊", 1, 0, 0, L"靠左對齊|置中對齊|靠右對齊" },
	{ L"LineAnim", kCombo, 0, L"歌詞切換動畫", 1, 0, 0, L"無|平滑|淡入淡出" },
	{ L"LineDir", kCombo, 0, L"平滑方向", 0, 0, 0, L"向上|向下|向左|向右" },
	{ L"LineMs", kSpin, 0, L"歌詞切換時間（毫秒）", 300, 50, 2000 },
	{ L"LineCurve", kText, 0, L"平滑的貝茲曲線（x1, y1, x2, y2；空白＝預設）", 0, 0, 0, L"0.4, 0, 0.2, 1" },
	{ L"", kButton, 0, L"重設位置" },

	{ L"FontName", kFont, 1, L"字型", 0, 0, 0, L"Microsoft JhengHei UI" },
	{ L"FontSize", kSpin, 1, L"字型大小", 36, 14, 120 },
	{ L"Bold", kCheck, 1, L"粗體", 1 },
	{ L"Italic", kCheck, 1, L"斜體", 0 },
	{ L"ColorPlayed", kGradient, 1, L"突顯色彩（目前行、已播放）", 0, 0, 0, L"#FFFFFF" },
	{ L"ColorRow2", kGradient, 1, L"普通色彩（第二行、參照行）", 0, 0, 0, L"#B8DBFF" },
	{ L"Effect", kCombo, 1, L"樣式", 1, 0, 0, L"無|描邊|陰影|輝光" },
	{ L"EffectColor", kGradient, 1, L"描邊／陰影／輝光顏色", 0, 0, 0, L"#000000" },
	{ L"EffectWidth", kSpin, 1, L"描邊／陰影／輝光寬度", 2, 1, 12 },
	{ L"LineGap", kSpin, 1, L"行間距", 4, 0, 100 },
	{ L"HoverColor", kColor, 1, L"懸停背景顏色", 0x000000 },
	{ L"HoverAlpha", kSpin, 1, L"懸停背景濃度（%）", 45, 0, 100 },

	{ L"Karaoke", kCombo, 2, L"卡拉OK模式", 0, 0, 0, L"關|當顯示增強型歌詞時開啟|總是開啟" },
	{ L"Fps", kSpin, 2, L"渲染幀率", 30, 10, 60 },
	{ L"ColorUnplayed", kGradient, 2, L"未播放色彩（含下一句）", 0, 0, 0, L"#9AA4B2" },
	{ L"KaraokeSize1", kSpin, 2, L"第一句大小（字型大小的 %）", 100, 20, 200 },
	{ L"KaraokeRef1", kSpin, 2, L"第一句參照行大小（%）", 70, 20, 200 },
	{ L"KaraokeSize2", kSpin, 2, L"第二句大小（%）", 80, 20, 200 },
	{ L"KaraokeRef2", kSpin, 2, L"第二句參照行大小（%）", 56, 20, 200 },
	{ L"KaraokeRefGap", kSpin, 2, L"原文與參照行的間距", 0, 0, 100 },
	{ L"KaraokeGap", kSpin, 2, L"兩句之間的間距", 10, 0, 100 },

	{ L"AutoSearch", kCheck, 3, L"曲目開始播放時自動搜尋歌詞（關閉時只用本機歌詞）", 1 },
	{ L"LocalFirst", kCheck, 3, L"搜尋到本機歌詞則不繼續搜尋外部歌詞來源", 1 },
	{ L"SrcFile", kCheck, 4, L"本機檔案（歌詞目錄、歌曲旁的 .lrc）", 1 },
	{ L"SrcTag", kCheck, 4, L"音訊標籤（內嵌歌詞）", 1 },
	{ L"SrcNetEase", kCheck, 4, L"網易雲音樂（線上）", 1 },
	{ L"SrcLrclib", kCheck, 4, L"LRCLIB（線上）", 1 },
	{ L"ScriptsOff", kScripts, 4, L"ESLyric 腳本", 0, 0, 0, L"netease.js\nlrclib.js\nmusixmatch.js" }, // the first two are built in; Musixmatch hands out dummy tokens
	{ L"ScriptDir", kFolder, 4, L"腳本資料夾（空白＝AIMP 設定檔\\aimp_eslyric\\scripts）" },
	{ L"", kButton, 4, L"開啟腳本資料夾" },
	{ L"MinScore", kSpin, 3, L"歌詞最小匹配度（%）", 60, 0, 100 },
	{ L"SearchOrder", kRules, 3, L"搜尋優先度：越上面的類型越優先（留空或都沒找到＝預設方式）" },
	{ L"LyricsDir", kFolder, 3, L"歌詞目錄（空白＝文件\\Lyrics）" },
	{ L"SubDirs", kCheck, 3, L"搜尋子目錄", 0 },
	{ L"SkipSongs", kMemo, 3, L"搜尋篩選器：標題、演出者或路徑符合任一行時不搜尋（可用正則）" },

	{ L"Rules", kRules, 5, L"處理歌詞內容，打勾的動作由上到下依序執行：" },
	{ L"ConvertRef", kCheck, 5, L"繁簡轉換時存在參照歌詞則僅轉換參照歌詞（日文原文一律不轉換）", 1 },

	{ L"SaveMode", kCombo, 6, L"儲存策略", 1, 0, 0, L"手動儲存|載入後自動儲存|播放60秒或1/3長度時自動儲存" },
	{ L"SavePlace", kCombo, 6, L"儲存位置", 0, 0, 0, L"歌詞目錄|曲目所在目錄（與歌曲同檔名）|歌曲檔案的歌詞標籤（內嵌歌詞）" },
	{ L"SaveName", kText, 6, L"儲存檔名（%artist% %title% %album% %filename%）", 0, 0, 0, L"%artist% - %title%" },
	{ L"SaveEncoding", kCombo, 6, L"儲存編碼", 0, 0, 0, L"UTF-8|UTF-16 LE" },
};
inline bool IsString(Kind k) { return k == kText || k == kFolder || k == kFont || k == kMemo || k == kScripts || k == kGradient || k == kRules; }
inline const wchar_t* const kActions[aCount] = { L"轉換為簡體", L"轉換為繁體", L"移除全部空白行", L"壓縮連續空白行", L"移除行首空白字元", L"移除字元", L"移除字串", L"萬用字元移除", L"正則移除", L"取代字元", L"取代字串", L"正則取代" };

// Both ways of changing lines (oSwitch) keep their own alignment, animation and karaoke page.
inline bool PerMode(int i) { return (i >= oAlign1 && i <= oLineCurve) || (i >= oKaraoke && i <= oKGap); }

struct Settings {
	int n[oCount]{}, n2[oCount]{}; // n2, s2: the PerMode ones of the way that is not selected
	wstring s[oCount], s2[oCount];
	Settings()
	{
		for (int i = 0; i < oCount; i++) n[i] = n2[i] = kDefs[i].def, s[i] = s2[i] = kDefs[i].kind == kCombo ? L"" : kDefs[i].text;
		n2[oKSize2] = n2[oKSize1], n2[oKRef2] = n2[oKRef1]; // taking turns, both lines look alike
	}
	void Swap() { for (int i = 0; i < oCount; i++) if (PerMode(i)) std::swap(n[i], n2[i]), std::swap(s[i], s2[i]); }
	static wstring KeyOf(int i, bool alternate) { return (PerMode(i) && alternate ? L"Alt" : L"") + wstring(kDefs[i].key); }

	static com_ptr<IAIMPServiceConfig> Config()
	{
		com_ptr<IAIMPServiceConfig> c;
		core->QueryInterface(IID_IAIMPServiceConfig, c.put_void());
		return c;
	}
	static com_ptr<IAIMPString> Key(const wstring& k) { return MakeStr(L"aimp_eslyric\\" + k); }
	static int Get(const wchar_t* key, int def)
	{
		int v;
		auto c = Config();
		return c && SUCCEEDED(c->GetValueAsInt32(Key(key).get(), &v)) ? v : def;
	}
	static void Put(const wchar_t* key, int v) { if (auto c = Config()) c->SetValueAsInt32(Key(key).get(), v); }
	static int Limit(const Def& d, int v)
	{
		if (d.kind == kSpin) return std::clamp(v, d.lo, d.hi);
		if (d.kind == kCombo) return v < 0 || v > (int)std::count(d.text, d.text + wcslen(d.text), L'|') ? d.def : v;
		return v;
	}
	void Load()
	{
		auto c = Config();
		auto read = [&](int i, bool alternate, int& number, wstring& str) { // keeps what is there if nothing is saved
			auto& d = kDefs[i];
			com_ptr<IAIMPString> v;
			if (!IsString(d.kind)) number = Limit(d, Get(KeyOf(i, alternate).c_str(), number));
			else if (c && SUCCEEDED(c->GetValueAsString(Key(KeyOf(i, alternate)).get(), v.put()))) {
				str = FromStr(v.get());
				std::replace(str.begin(), str.end(), L'\t', L'\n'); // the ini holds one line per value
			}
		};
		for (int i = 0; i < oCount; i++) {
			read(i, false, n[i], s[i]);
			if (!PerMode(i)) continue;
			n2[i] = i == oKSize2 ? n2[oKSize1] : i == oKRef2 ? n2[oKRef1] : n[i], s2[i] = s[i]; // the first time, start from the other way
			read(i, true, n2[i], s2[i]);
		}
		if (n[oSwitch]) Swap();
		// Older versions had three separate settings for what are rules now.
		com_ptr<IAIMPString> filter;
		std::vector<Rule> old;
		int convert = Get(L"Convert", 0), blank = Get(L"BlankLines", 0);
		if (!c) return;
		if (SUCCEEDED(c->GetValueAsString(Key(L"LineFilter").get(), filter.put()))) {
			std::wistringstream in(FromStr(filter.get()));
			for (wstring p; std::getline(in, p, L'\t');) if (!p.empty()) old.push_back({ true, aDelRegex, L"", L".*(?:" + p + L").*" });
		}
		if (blank) old.push_back({ true, blank == 1 ? aMergeBlank : aDropBlank });
		if (convert) old.push_back({ true, convert == 1 ? aSimplified : aTraditional });
		if (old.empty()) return;
		s[oRules] = RulesText(old) + s[oRules];
		Store();
		for (auto k : { L"Convert", L"BlankLines", L"LineFilter" }) c->Delete(Key(k).get());
		c->FlushCache();
	}
	void Store() const
	{
		auto c = Config();
		auto write = [&](int i, bool alternate, int number, wstring v) {
			if (!IsString(kDefs[i].kind)) return Put(KeyOf(i, alternate).c_str(), number);
			std::erase(v, L'\r');
			std::replace(v.begin(), v.end(), L'\n', L'\t');
			c->SetValueAsString(Key(KeyOf(i, alternate)).get(), MakeStr(v).get());
		};
		for (int i = 0; c && i < oCount; i++) {
			if (kDefs[i].kind == kButton) continue;
			write(i, n[oSwitch], n[i], s[i]);
			if (PerMode(i)) write(i, !n[oSwitch], n2[i], s2[i]);
		}
		if (c) c->FlushCache();
	}
	void Set(Opt o, int v) { n[o] = v, Put(kDefs[o].key, v); }
	fs::path ScriptRoot() const
	{
		com_ptr<IAIMPString> p;
		if (!s[oScriptDir].empty()) return s[oScriptDir];
		return SUCCEEDED(core->GetPath(AIMP_CORE_PATH_PROFILE, p.put())) ? fs::path(FromStr(p.get())) / L"aimp_eslyric" / L"scripts" : fs::path();
	}
	Options Lookup() const
	{
		Options o;
		o.scripts = ScriptRoot(), o.scriptsOff = s[oScripts];
		o.dir = s[oFolder], o.name = s[oSaveName];
		for (auto& r : ParseRules(s[oOrder], kKinds)) if (r.on) o.order.push_back(r.action);
		o.online = n[oAutoSearch], o.localFirst = n[oLocalFirst], o.files = n[oSrcFile], o.tags = n[oSrcTag], o.netease = n[oSrc163], o.lrclib = n[oSrcLrclib];
		o.subdirs = n[oSubDirs], o.minScore = n[oMinScore], o.autoSave = n[oSaveMode] == 1, o.besideSong = n[oSavePlace] == 1, o.toTag = n[oSavePlace] == 2, o.utf16 = n[oSaveEnc] == 1;
		return o;
	}
};

// ---------- preferences page ----------
using Step = std::function<void()>;
struct OnChange : Object<IAIMPUIChangeEvents> {
	std::function<void()> f;
	OnChange(std::function<void()> f) : f(std::move(f)) {}
	GUID Iid() const override { return IID_IAIMPUIChangeEvents; }
	void WINAPI OnChanged(IUnknown*) override { f(); }
};
struct ListEvents : Object<IAIMPUITreeListEvents> {
	Step focused = [] {}, chosen = [] {}, checked = [] {};
	GUID Iid() const override { return IID_IAIMPUITreeListEvents; }
	void WINAPI OnColumnClick(IAIMPUITreeList*, int) override {}
	void WINAPI OnFocusedColumnChanged(IAIMPUITreeList*) override {}
	void WINAPI OnFocusedNodeChanged(IAIMPUITreeList*) override { focused(); }
	void WINAPI OnNodeChecked(IAIMPUITreeList*, IAIMPUITreeListNode*) override { checked(); }
	void WINAPI OnNodeDblClicked(IAIMPUITreeList*, IAIMPUITreeListNode*) override { chosen(); }
	void WINAPI OnSelectionChanged(IAIMPUITreeList*) override {}
	void WINAPI OnSorted(IAIMPUITreeList*) override {}
	void WINAPI OnStructChanged(IAIMPUITreeList*) override {}
};
// A list whose rows are painted in a colour.
struct ColorListEvents : ListEvents, IAIMPUITreeListCustomDrawEvents {
	std::function<int(int)> color;
	HRESULT WINAPI QueryInterface(REFIID iid, void** out) override
	{
		if (!out || iid != IID_IAIMPUITreeListCustomDrawEvents) return ListEvents::QueryInterface(iid, out);
		*out = static_cast<IAIMPUITreeListCustomDrawEvents*>(this);
		return AddRef(), S_OK;
	}
	ULONG WINAPI AddRef() override { return ListEvents::AddRef(); }
	ULONG WINAPI Release() override { return ListEvents::Release(); }
	void WINAPI OnCustomDrawNode(IAIMPUITreeList*, HDC, RECT, IAIMPUITreeListNode*, BOOL*) override {}
	void WINAPI OnCustomDrawNodeCell(IAIMPUITreeList*, HDC dc, RECT r, IAIMPUITreeListNode* n, IAIMPUITreeListColumn* column, BOOL* handled) override
	{
		int i = 0, col = 0;
		if (!column || FAILED(column->GetValueAsInt32(AIMPUI_TL_COLUMN_PROPID_INDEX, &col)) || col || FAILED(n->GetValueAsInt32(AIMPUI_TL_NODE_PROPID_INDEX, &i))) return;
		InflateRect(&r, -4, -3);
		int c = color(i);
		HBRUSH b = CreateSolidBrush(RGB(c >> 16 & 255, c >> 8 & 255, c & 255));
		FillRect(dc, &r, b);
		DeleteObject(b);
		*handled = TRUE;
	}
	void WINAPI OnGetNodeBackground(IAIMPUITreeList*, IAIMPUITreeListNode*, DWORD*) override {}
};
// IAIMPUIDrawEvents as AIMP really calls it: Delphi hands a const record over by address, the SDK header says by value.
struct IDrawEvents : IUnknown { virtual void WINAPI OnDraw(IUnknown*, HDC, const RECT*) = 0; };
struct DrawEvents : Object<IDrawEvents> {
	std::function<void(HDC, RECT)> f;
	DrawEvents(std::function<void(HDC, RECT)> f) : f(std::move(f)) {}
	GUID Iid() const override { return IID_IAIMPUIDrawEvents; }
	void WINAPI OnDraw(IUnknown*, HDC dc, const RECT* r) override { f(dc, *r); }
};
struct FormBuilder {
	com_ptr<IAIMPServiceUI> ui;
	IAIMPUIForm* form = nullptr; // raw: it hides IUnknown::Release with its own Release(BOOL)
	static void Place(IAIMPUIControl* c, int x, int y, int w, int h, TAIMPUIControlAlignment al = ualNone, RECT anchors = { 1, 1, 0, 0 })
	{
		TAIMPUIControlPlacement p{ al, {}, anchors, { x, y, x + w, y + h } };
		c->SetPlacement(p);
	}
	template <class T> com_ptr<T> Make(IAIMPUIWinControl* parent, REFIID iid, const wstring& name, IUnknown* events = nullptr)
	{
		com_ptr<T> c;
		com_ptr<IUnknown> keep;
		keep.copy_from(events);
		ui->CreateControl(form, parent, MakeStr(name).get(), events, iid, c.put_void());
		return c;
	}
	static void Text(IAIMPPropertyList* c, int prop, const wstring& s) { c->SetValueAsObject(prop, MakeStr(s).get()); }
	static wstring Value(IAIMPPropertyList* e)
	{
		com_ptr<IAIMPString> v;
		return SUCCEEDED(e->GetValueAsObject(AIMPUI_BASEEDIT_PROPID_TEXT, IID_IAIMPString, v.put_void())) ? FromStr(v.get()) : L"";
	}
	com_ptr<IAIMPUIButton> Button(IAIMPUIWinControl* in, const wstring& name, const wstring& text, int x, int y, int w, int h, Step f)
	{
		auto b = Make<IAIMPUIButton>(in, IID_IAIMPUIButton, name, new OnChange(std::move(f)));
		Place(b.get(), x, y, w, h);
		Text(b.get(), AIMPUI_BUTTON_PROPID_CAPTION, text);
		return b;
	}
	com_ptr<IAIMPUILabel> Label(IAIMPUIWinControl* in, const wstring& name, const wstring& text, int x, int y, int w)
	{
		auto l = Make<IAIMPUILabel>(in, IID_IAIMPUILabel, name);
		Place(l.get(), x, y, w, 17);
		Text(l.get(), AIMPUI_LABEL_PROPID_TEXT, text);
		return l;
	}
	com_ptr<IAIMPUITreeList> List(IAIMPUIWinControl* in, const wstring& name, ListEvents* events, std::initializer_list<std::pair<const wchar_t*, int>> columns)
	{
		auto list = Make<IAIMPUITreeList>(in, IID_IAIMPUITreeList, name, events);
		for (auto [prop, v] : { std::pair{ AIMPUI_TL_PROPID_ALLOW_DELETING, 0 }, { AIMPUI_TL_PROPID_ALLOW_EDITING, 0 }, { AIMPUI_TL_PROPID_ALLOW_MULTISELECT, 0 }, { AIMPUI_TL_PROPID_SORTING_MODE, 0 }, { AIMPUI_TL_PROPID_COLUMN_AUTOWIDTH, 1 } }) list->SetValueAsInt32(prop, v);
		for (auto [caption, wide] : columns) {
			com_ptr<IAIMPUITreeListColumn> c;
			if (FAILED(list->AddColumn(IID_IAIMPUITreeListColumn, c.put_void()))) continue;
			Text(c.get(), AIMPUI_TL_COLUMN_PROPID_CAPTION, caption);
			c->SetValueAsInt32(AIMPUI_TL_COLUMN_PROPID_WIDTH, wide);
		}
		return list;
	}
	static com_ptr<IAIMPUITreeListNode> Node(IAIMPUITreeList* list, int i)
	{
		com_ptr<IAIMPUITreeListNode> root, n;
		if (i >= 0 && SUCCEEDED(list->GetRootNode(IID_IAIMPUITreeListNode, root.put_void()))) root->Get(i, IID_IAIMPUITreeListNode, n.put_void());
		return n;
	}
	static int FocusedRow(IAIMPUITreeList* list)
	{
		com_ptr<IAIMPUITreeListNode> n;
		int i = -1;
		if (SUCCEEDED(list->GetFocused(IID_IAIMPUITreeListNode, n.put_void())) && n) n->GetValueAsInt32(AIMPUI_TL_NODE_PROPID_INDEX, &i);
		return i;
	}
	static void PaintGradient(HDC dc, RECT r, const Gradient& g)
	{
		for (int x = r.left, w = std::max(1L, r.right - r.left - 1); x < r.right; x++) {
			RECT line{ x, r.top, x + 1, r.bottom };
			int c = ColorAt(g, (x - r.left) / (float)w);
			SetDCBrushColor(dc, RGB(c >> 16 & 255, c >> 8 & 255, c & 255));
			FillRect(dc, &line, (HBRUSH)GetStockObject(DC_BRUSH));
		}
	}
};
inline bool PickColor(HWND owner, int& v)
{
	static COLORREF custom[16];
	CHOOSECOLORW cc{ sizeof cc, owner };
	cc.rgbResult = RGB(v >> 16 & 255, v >> 8 & 255, v & 255);
	cc.lpCustColors = custom;
	cc.Flags = CC_FULLOPEN | CC_RGBINIT;
	if (!ChooseColorW(&cc)) return false;
	v = GetRValue(cc.rgbResult) << 16 | GetGValue(cc.rgbResult) << 8 | GetBValue(cc.rgbResult);
	return true;
}
// ESLyric's colour dialog: a list of colours, more than one makes a gradient, and its angle.
struct ColorDialog : FormBuilder {
	Gradient g;
	com_ptr<IAIMPUITreeList> list;
	com_ptr<IAIMPUISpinEdit> angle;
	com_ptr<IAIMPUIControl> bar;
	std::function<void(const Gradient&)> changed;

	void Rows(int focus)
	{
		com_ptr<IAIMPUITreeListNode> root;
		list->Clear();
		if (FAILED(list->GetRootNode(IID_IAIMPUITreeListNode, root.put_void()))) return;
		for (int c : g.colors) {
			com_ptr<IAIMPUITreeListNode> n;
			wchar_t t[16];
			swprintf_s(t, L"#%06X", c);
			if (SUCCEEDED(root->Add(n.put()))) n->SetValue(1, MakeStr(t).get());
		}
		if (auto n = Node(list.get(), std::min(focus, (int)g.colors.size() - 1))) list->SetFocused(n.get());
		Show();
	}
	void Show() { changed(g), bar->SetValueAsInt32(AIMPUI_CONTROL_PROPID_VISIBLE, 0), bar->SetValueAsInt32(AIMPUI_CONTROL_PROPID_VISIBLE, 1); } // there is no repaint call
	void Add()
	{
		int c = g.colors.back();
		if (g.colors.size() < 16 && PickColor(form->GetHandle(), c)) g.colors.push_back(c), Rows((int)g.colors.size() - 1);
	}
	void Change()
	{
		int i = FocusedRow(list.get());
		if (i >= 0 && i < (int)g.colors.size() && PickColor(form->GetHandle(), g.colors[i])) Rows(i);
	}
	void Remove()
	{
		int i = FocusedRow(list.get());
		if (g.colors.size() > 1 && i >= 0 && i < (int)g.colors.size()) g.colors.erase(g.colors.begin() + i), Rows(i);
	}
	bool Run(HWND owner, const wstring& title, Gradient& value)
	{
		if (FAILED(core->QueryInterface(IID_IAIMPServiceUI, ui.put_void())) || FAILED(ui->CreateForm(owner, 0, MakeStr(L"aimp_eslyric_color").get(), nullptr, &form))) return false;
		const int w = 300, h = 300;
		RECT o;
		g = value;
		GetWindowRect(GetAncestor(owner, GA_ROOT), &o);
		form->SetValueAsInt32(AIMPUI_FORM_PROPID_BORDERSTYLE, AIMPUI_FLAGS_BORDERSTYLE_DIALOG);
		form->SetValueAsInt32(AIMPUI_FORM_PROPID_CLOSEBYESCAPE, 1);
		Place(form, (o.left + o.right - w) / 2, (o.top + o.bottom - h) / 2, w, h);
		Text(form, AIMPUI_FORM_PROPID_CAPTION, title);
		auto events = new ColorListEvents;
		events->color = [this](int i) { return i >= 0 && i < (int)g.colors.size() ? g.colors[i] : 0; };
		events->chosen = [this] { Change(); };
		list = List(form, L"colors", events, { { L"色彩清單", 100 }, { L"", 70 } });
		Place(list.get(), 10, 10, 180, 150);
		Button(form, L"add", L"新增…", 198, 10, 84, 25, [this] { Add(); });
		Button(form, L"change", L"變更…", 198, 41, 84, 25, [this] { Change(); });
		Button(form, L"remove", L"移除", 198, 72, 84, 25, [this] { Remove(); });
		bar = Make<IAIMPUIPaintBox>(form, IID_IAIMPUIPaintBox, L"bar", new DrawEvents([this](HDC dc, RECT r) { PaintGradient(dc, r, g); }));
		Place(bar.get(), 10, 170, 272, 16);
		Label(form, L"angleLabel", L"漸層角度（0 左到右、90 上到下）", 10, 199, 206);
		angle = Make<IAIMPUISpinEdit>(form, IID_IAIMPUISpinEdit, L"angle", new OnChange([this] { angle->GetValueAsInt32(AIMPUI_SPINEDIT_PROPID_VALUE, &g.angle), changed(g); }));
		angle->SetValueAsInt32(AIMPUI_SPINEDIT_PROPID_MAXVALUE, 359);
		Place(angle.get(), 220, 196, 62, 22);
		angle->SetValueAsInt32(AIMPUI_SPINEDIT_PROPID_VALUE, g.angle);
		Button(form, L"ok", L"確定", 106, 230, 84, 25, [] {})->SetValueAsInt32(AIMPUI_BUTTON_PROPID_MODALRESULT, AIMPUI_FLAGS_MODALRESULT_OK);
		Button(form, L"cancel", L"取消", 198, 230, 84, 25, [] {})->SetValueAsInt32(AIMPUI_BUTTON_PROPID_MODALRESULT, AIMPUI_FLAGS_MODALRESULT_CANCEL);
		Rows(0);
		bool ok = form->ShowModal() == AIMPUI_FLAGS_MODALRESULT_OK;
		if (ok) value = g;
		list = nullptr, angle = nullptr, bar = nullptr;
		form->Release(FALSE);
		return ok;
	}
};
// Rules with a check box each, buttons to arrange them, and the fields of the selected one below, as AIMP's list has no drop-down cells.
struct RuleList : FormBuilder {
	std::vector<Rule> rules;
	com_ptr<IAIMPUITreeList> list;
	com_ptr<IAIMPUIEdit> text[3]; // name, parameters; not there if the action is all a rule has
	com_ptr<IAIMPUIComboBox> action;
	const wchar_t* const* names = nullptr; // of the actions
	int count = 0;
	bool loading = false;
	Step changed;

	void Show(int focus) // the list from `rules`, then the fields
	{
		com_ptr<IAIMPUITreeListNode> root;
		const bool was = std::exchange(loading, true);
		list->Clear();
		if (SUCCEEDED(list->GetRootNode(IID_IAIMPUITreeListNode, root.put_void())))
			for (size_t i = 0; i < rules.size(); i++) {
				com_ptr<IAIMPUITreeListNode> n;
				if (SUCCEEDED(root->Add(n.put()))) n->SetValueAsInt32(AIMPUI_TL_NODE_PROPID_CHECKED, rules[i].on), ShowRow((int)i);
			}
		if (auto n = Node(list.get(), std::min(focus, (int)rules.size() - 1))) list->SetFocused(n.get());
		loading = was;
		ShowFields();
	}
	void ShowRow(int i)
	{
		auto& r = rules[i];
		auto n = Node(list.get(), i);
		int col = 0;
		if (!n) return;
		if (!text[0]) return (void)n->SetValue(0, MakeStr(names[r.action]).get());
		for (auto& v : { r.name, wstring(names[r.action]), r.TakesA() ? r.a : L"", r.TakesB() ? r.b : L"" }) n->SetValue(col++, MakeStr(v).get());
	}
	Rule* Current()
	{
		int i = list ? FocusedRow(list.get()) : -1;
		return i >= 0 && i < (int)rules.size() ? &rules[i] : nullptr;
	}
	void ShowFields()
	{
		const bool was = std::exchange(loading, true);
		Rule none, *r = Current();
		const bool on[] = { !!r, r && r->TakesA(), r && r->TakesB() };
		if (!r) r = &none;
		const wstring* v[] = { &r->name, &r->a, &r->b };
		for (int i = 0; i < 3 && text[i]; i++) {
			if (Value(text[i].get()) != *v[i]) Text(text[i].get(), AIMPUI_BASEEDIT_PROPID_TEXT, *v[i]); // not while typing: it would move the caret
			text[i]->SetValueAsInt32(AIMPUI_CONTROL_PROPID_ENABLED, on[i]);
		}
		action->SetValueAsInt32(AIMPUI_COMBOBOX_PROPID_ITEMINDEX, on[0] ? r->action : -1);
		action->SetValueAsInt32(AIMPUI_CONTROL_PROPID_ENABLED, on[0]);
		loading = was;
	}
	void Edit()
	{
		Rule* r = Current();
		if (loading || !r) return;
		if (text[0]) r->name = Value(text[0].get()), r->a = Value(text[1].get()), r->b = Value(text[2].get());
		action->GetValueAsInt32(AIMPUI_COMBOBOX_PROPID_ITEMINDEX, &r->action);
		r->action = std::clamp(r->action, 0, count - 1);
		ShowRow(int(r - rules.data())), ShowFields(), changed();
	}
	void Check()
	{
		if (loading) return;
		for (size_t i = 0; i < rules.size(); i++) {
			int on = rules[i].on;
			if (auto n = Node(list.get(), (int)i)) n->GetValueAsInt32(AIMPUI_TL_NODE_PROPID_CHECKED, &on);
			rules[i].on = on;
		}
		changed();
	}
	void Add()
	{
		Rule r;
		if (!text[0]) // twice the same would be of no use
			for (r.action = 0; r.action < count - 1 && std::any_of(rules.begin(), rules.end(), [&](auto& x) { return x.action == r.action; });) r.action++;
		rules.push_back(r), Show((int)rules.size() - 1), changed();
	}
	void Move(int by) // 0 = remove
	{
		Rule* r = Current();
		if (!r) return;
		int i = int(r - rules.data()), to = i + by;
		if (by && (to < 0 || to >= (int)rules.size())) return;
		if (by) std::swap(rules[i], rules[to]);
		else rules.erase(rules.begin() + i);
		Show(to), changed();
	}
	// id: start of the control names, which have to differ within a form. Returns where the next control can go.
	int Create(const FormBuilder& page, IAIMPUIWinControl* host, const wstring& id, bool fields, int left, int top, int wide)
	{
		ui = page.ui, form = page.form;
		auto events = new ListEvents;
		events->focused = [this] { if (!loading) ShowFields(); };
		events->checked = [this] { Check(); };
		if (fields) list = List(host, id + L"s", events, { { L"名稱", 100 }, { L"動作", 120 }, { L"參數1", 100 }, { L"參數2", 100 } });
		else list = List(host, id + L"s", events, { { L"類型", 420 } });
		list->SetValueAsInt32(AIMPUI_TL_PROPID_CHECKBOXES, 1);
		const int high = fields ? 170 : 105;
		Place(list.get(), left, top, wide, high);
		top += high + 8;
		Button(host, id + L"Add", L"新增", left, top, 80, 25, [this] { Add(); });
		Button(host, id + L"Del", L"移除", left + 88, top, 80, 25, [this] { Move(0); });
		Button(host, id + L"Up", L"上移", left + 176, top, 80, 25, [this] { Move(-1); });
		Button(host, id + L"Down", L"下移", left + 264, top, 80, 25, [this] { Move(1); });
		top += 35;
		const wchar_t* labels[] = { L"名稱", fields ? L"動作" : L"類型", L"參數1（要找的內容）", L"參數2（取代為）" };
		for (int i = fields ? 0 : 1; i < (fields ? 4 : 2); i++, top += 28) {
			Label(host, id + L"Label" + std::to_wstring(i), labels[i], left, top + 3, 130);
			com_ptr<IAIMPUIControl> c;
			if (i == 1) {
				action = Make<IAIMPUIComboBox>(host, IID_IAIMPUIComboBox, id + L"Action", new OnChange([this] { Edit(); }));
				action->SetValueAsInt32(AIMPUI_COMBOBOX_PROPID_STYLE, 1);
				for (int a = 0; a < count; a++) action->Add(MakeStr(names[a]).get(), 0);
				c = action;
			} else c = text[i ? i - 1 : 0] = Make<IAIMPUIEdit>(host, IID_IAIMPUIEdit, id + L"Text" + std::to_wstring(i), new OnChange([this] { Edit(); }));
			Place(c.get(), left + 138, top, wide - 138, 22);
		}
		return top;
	}
	void Close()
	{
		list = nullptr, action = nullptr, ui = nullptr, form = nullptr;
		for (auto& t : text) t = nullptr;
	}
};
struct Page : Object<IAIMPOptionsDialogFrame>, FormBuilder {
	Settings draft;
	bool loading = false;
	com_ptr<IAIMPUIWinControl> ctl[oCount];
	com_ptr<IAIMPUIControl> swatch[oCount];
	std::vector<std::pair<wstring, com_ptr<IAIMPUICheckBox>>> scripts; // file name, box
	std::function<Settings()> current;
	std::function<void(const Settings&)> apply;
	std::function<void()> resetPosition;
	std::function<void(HDC, SIZE, const Settings&, bool hover, bool karaoke)> paint;
	HWND preview[2]{}; // fonts and karaoke; our own windows: raw, DestroyFrame closes them
	RuleList rules, order;
	com_ptr<IAIMPUILabel> wayLabel;
	bool over = false;

	GUID Iid() const override { return IID_IAIMPOptionsDialogFrame; }
	HRESULT WINAPI GetName(IAIMPString** s) override { return *s = MakeStr(L"ESLyric").detach(), S_OK; }

	void Changed()
	{
		com_ptr<IAIMPServiceOptionsDialog> d;
		if (loading) return;
		if (int way = draft.n[oSwitch]; ReadValue(oSwitch), way != draft.n[oSwitch]) { // the controls still show the other way's settings
			for (int i = 0; i < oCount; i++) if (PerMode(i)) ReadValue(i);
			draft.Swap();
			loading = true;
			for (int i = 0; i < oCount; i++) if (PerMode(i) || i == oSwitch) ShowValue(i);
			loading = false;
		}
		for (int i = oFontName; i <= oKGap; i++) ReadValue(i);
		Repaint();
		if (SUCCEEDED(core->QueryInterface(IID_IAIMPServiceOptionsDialog, d.put_void()))) d->FrameModified(this);
	}
	void Repaint() { for (HWND p : preview) if (p) InvalidateRect(p, nullptr, FALSE); } // null would repaint every window
	static LRESULT CALLBACK PreviewProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
	{
		if (msg == WM_NCCREATE) SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW*)lp)->lpCreateParams);
		auto self = (Page*)GetWindowLongPtrW(h, GWLP_USERDATA);
		if (msg == WM_ERASEBKGND) return 1;
		if (self && ((msg == WM_MOUSEMOVE && !self->over) || msg == WM_MOUSELEAVE)) { // shows the hover background, as on the desktop
			self->over = msg == WM_MOUSEMOVE;
			TRACKMOUSEEVENT t{ sizeof t, TME_LEAVE, h };
			if (self->over) TrackMouseEvent(&t);
			InvalidateRect(h, nullptr, FALSE);
		}
		if (msg != WM_PAINT || !self) return DefWindowProcW(h, msg, wp, lp);
		PAINTSTRUCT ps;
		RECT r;
		HDC dc = BeginPaint(h, &ps);
		GetClientRect(h, &r);
		self->paint(dc, { r.right, r.bottom }, self->draft, self->over, h == self->preview[1]);
		EndPaint(h, &ps);
		return 0;
	}
	// Sits below the scrolling options, so it stays in view while they are changed.
	void AddPreview(HWND& preview, IAIMPUIWinControl* tab, int left, int wide)
	{
		auto box = Make<IAIMPUIPanel>(tab, IID_IAIMPUIPanel, L"preview");
		if (!box) return;
		box->SetValueAsInt32(AIMPUI_PANEL_PROPID_BORDERS, 0);
		Place(box.get(), 0, 0, wide, 148, ualBottom);
		Label(box.get(), L"previewLabel", L"預設字型樣式（左右為深、淺色背景；滑鼠移入可看懸停背景）", left, 6, wide);
		WNDCLASSW wc{ 0, PreviewProc, 0, 0, hInst, nullptr, LoadCursor(nullptr, IDC_ARROW), nullptr, nullptr, L"AimpESLyricPreview" };
		RegisterClassW(&wc);
		preview = CreateWindowExW(0, wc.lpszClassName, L"", WS_CHILD | WS_VISIBLE, left, 28, wide, 112, box->GetHandle(), nullptr, hInst, this);
	}

	void Click(int i)
	{
		HWND owner = form->GetHandle();
		if (i == oResetPos) return resetPosition();
		if (i == oOpenScripts) {
			std::error_code ec;
			ReadValue(oScriptDir);
			fs::path p = draft.ScriptRoot();
			for (auto d : { L"searcher", L"parser", L"lib" }) fs::create_directories(p / d, ec);
			ShellExecuteW(owner, L"open", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
			return;
		}
		if (kDefs[i].kind == kColor) {
			if (!PickColor(owner, draft.n[i])) return;
		} else if (kDefs[i].kind == kGradient) {
			ColorDialog d;
			const wstring old = draft.s[i];
			Gradient g = ParseGradient(old);
			d.changed = [&](const Gradient& now) { draft.s[i] = GradientText(now), Repaint(); };
			bool ok = d.Run(owner, kDefs[i].label, g);
			draft.s[i] = ok ? GradientText(g) : old, Repaint();
			if (!ok) return;
		} else if (kDefs[i].kind == kFont) {
			LOGFONTW lf{ -16 };
			lf.lfCharSet = DEFAULT_CHARSET;
			wcsncpy_s(lf.lfFaceName, draft.s[i].c_str(), _TRUNCATE);
			CHOOSEFONTW cf{ sizeof cf, owner };
			cf.lpLogFont = &lf;
			cf.Flags = CF_INITTOLOGFONTSTRUCT | CF_NOVERTFONTS | CF_NOSIZESEL | CF_NOSTYLESEL | CF_NOSCRIPTSEL;
			if (!ChooseFontW(&cf)) return;
			draft.s[i] = lf.lfFaceName;
		}
		ShowValue(i);
		Changed();
	}
	void Browse(int i)
	{
		com_ptr<IFileOpenDialog> d;
		com_ptr<IShellItem> r;
		DWORD f = 0;
		PWSTR p = nullptr;
		if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(d.put())))) return;
		d->GetOptions(&f);
		d->SetOptions(f | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
		if (FAILED(d->Show(form->GetHandle())) || FAILED(d->GetResult(r.put())) || FAILED(r->GetDisplayName(SIGDN_FILESYSPATH, &p))) return;
		Text(ctl[i].get(), AIMPUI_BASEEDIT_PROPID_TEXT, p);
		CoTaskMemFree(p);
		Changed();
	}
	RuleList* Rules(int i)
	{
		auto l = i == oRules ? &rules : i == oOrder ? &order : nullptr;
		return l && l->list ? l : nullptr;
	}
	static wstring ListKey(const wstring& s) { return L"\n" + s + L"\n"; }
	void ShowValue(int i)
	{
		if (i == oScripts)
			for (auto& [file, box] : scripts) box->SetValueAsInt32(AIMPUI_CHECKBOX_PROPID_STATE, ListKey(draft.s[i]).find(ListKey(file)) == wstring::npos);
		if (i == oSwitch && wayLabel) Text(wayLabel.get(), AIMPUI_LABEL_PROPID_TEXT, draft.n[i] ? L"「歌詞切換方式」為「切換」時的設定（與「固定」分開記錄）" : L"「歌詞切換方式」為「固定」時的設定（與「切換」分開記錄）");
		if (auto l = Rules(i)) l->rules = ParseRules(draft.s[i], l->count), l->Show(std::max(0, FocusedRow(l->list.get())));
		auto c = ctl[i].get();
		if (!c) return;
		switch (kDefs[i].kind) {
		case kCheck: c->SetValueAsInt32(AIMPUI_CHECKBOX_PROPID_STATE, draft.n[i]); break;
		case kCombo: c->SetValueAsInt32(AIMPUI_COMBOBOX_PROPID_ITEMINDEX, draft.n[i]); break;
		case kSpin: c->SetValueAsInt32(AIMPUI_SPINEDIT_PROPID_VALUE, draft.n[i]); break;
		case kFont: Text(c, AIMPUI_BUTTON_PROPID_CAPTION, draft.s[i]); break;
		case kColor: case kGradient: {
			Gradient g = kDefs[i].kind == kColor ? Gradient{ { draft.n[i] } } : ParseGradient(draft.s[i]);
			wchar_t t[16];
			swprintf_s(t, L"#%06X", g.colors[0]);
			Text(c, AIMPUI_BUTTON_PROPID_CAPTION, g.colors.size() > 1 ? L"漸層（" + std::to_wstring(g.colors.size()) + L" 色）" : t);
			if (swatch[i]) swatch[i]->SetValueAsInt32(AIMPUI_CONTROL_PROPID_VISIBLE, 0), swatch[i]->SetValueAsInt32(AIMPUI_CONTROL_PROPID_VISIBLE, 1); // repaints it
			break;
		}
		case kText: case kFolder: case kMemo: Text(c, AIMPUI_BASEEDIT_PROPID_TEXT, std::regex_replace(draft.s[i], std::wregex(L"\r?\n"), L"\r\n")); break;
		}
	}
	void ReadValue(int i)
	{
		if (i == oScripts) { // names of scripts that are not in the folder right now stay as they are
			std::wistringstream old(draft.s[i]);
			wstring off;
			for (wstring n; std::getline(old, n);)
				if (!n.empty() && std::none_of(scripts.begin(), scripts.end(), [&](auto& x) { return x.first == n; })) off += n + L"\n";
			for (auto& [file, box] : scripts) {
				int on = 1;
				box->GetValueAsInt32(AIMPUI_CHECKBOX_PROPID_STATE, &on);
				if (!on) off += file + L"\n";
			}
			draft.s[i] = off;
		}
		if (auto l = Rules(i)) draft.s[i] = RulesText(l->rules);
		auto c = ctl[i].get();
		if (!c) return;
		com_ptr<IAIMPString> v;
		switch (kDefs[i].kind) {
		case kCheck: c->GetValueAsInt32(AIMPUI_CHECKBOX_PROPID_STATE, &draft.n[i]); break;
		case kCombo: c->GetValueAsInt32(AIMPUI_COMBOBOX_PROPID_ITEMINDEX, &draft.n[i]); break;
		case kSpin: c->GetValueAsInt32(AIMPUI_SPINEDIT_PROPID_VALUE, &draft.n[i]); break;
		case kText: case kFolder: case kMemo:
			if (SUCCEEDED(c->GetValueAsObject(AIMPUI_BASEEDIT_PROPID_TEXT, IID_IAIMPString, v.put_void()))) draft.s[i] = FromStr(v.get());
			break;
		}
		if (!IsString(kDefs[i].kind)) draft.n[i] = Settings::Limit(kDefs[i], draft.n[i]);
	}

	HWND WINAPI CreateFrame(HWND parent) override
	{
		if (FAILED(core->QueryInterface(IID_IAIMPServiceUI, ui.put_void()))) return nullptr;
		if (FAILED(ui->CreateForm(parent, AIMPUI_SERVICE_CREATEFORM_FLAGS_CHILD, MakeStr(L"aimp_eslyric_options").get(), nullptr, &form))) return nullptr;
		RECT r;
		GetClientRect(parent, &r);
		Place(form, 0, 0, r.right, r.bottom);
		auto pages = Make<IAIMPUIPageControl>(form, IID_IAIMPUIPageControl, L"pages");
		Place(pages.get(), 0, 0, r.right, r.bottom, ualClient);
		com_ptr<IAIMPUIScrollBox> sheet[std::size(kPages)];
		int y[std::size(kPages)];
		for (int p = 0; p < (int)std::size(kPages); p++) {
			com_ptr<IAIMPUITabSheet> tab;
			pages->Add(MakeStr(L"page" + std::to_wstring(p)).get(), tab.put());
			Text(tab.get(), AIMPUI_TABSHEET_PROPID_CAPTION, kPages[p]);
			if (p == 1 || p == 2) AddPreview(preview[p - 1], tab.get(), 12, 420);
			sheet[p] = Make<IAIMPUIScrollBox>(tab.get(), IID_IAIMPUIScrollBox, L"scroll" + std::to_wstring(p));
			sheet[p]->SetValueAsInt32(AIMPUI_SCROLLBOX_PROPID_BORDERS, 0);
			Place(sheet[p].get(), 0, 0, r.right, r.bottom, ualClient);
			y[p] = 10;
		}
		const int left = 12, field = 230, wide = 420;
		wayLabel = Label(sheet[2].get(), L"way", L"", left, y[2] - 4, wide), y[2] += 18;
		for (int i = 0; i < oCount; i++) {
			auto& d = kDefs[i];
			auto host = sheet[d.page].get();
			int& top = y[d.page];
			wstring name = L"opt" + std::to_wstring(i);
			auto changed = [this] { return new OnChange([this] { Changed(); }); };
			auto clicked = [this, i] { return new OnChange([this, i] { Click(i); }); };
			bool labelAbove = d.kind == kMemo || d.kind == kText || d.kind == kFolder || d.kind == kRules;
			if (d.kind == kScripts) {
				Options o;
				o.scripts = current().ScriptRoot();
				auto files = Finder::Scripts(o, true);
				auto head = Make<IAIMPUILabel>(host, IID_IAIMPUILabel, name);
				Place(head.get(), left, top + 8, wide, 17);
				Text(head.get(), AIMPUI_LABEL_PROPID_TEXT, files.empty() ? L"ESLyric 腳本：資料夾裡還沒有腳本" : L"ESLyric 腳本（資料夾有變動時，重開設定就會更新）");
				top += 32;
				for (auto& f : files) {
					static const std::wregex title(LR"(\.name\s*=\s*["'`]([^"'`]+))");
					std::wsmatch m;
					wstring src = ReadText(f), file = f.filename();
					auto c = Make<IAIMPUICheckBox>(host, IID_IAIMPUICheckBox, L"script" + std::to_wstring(scripts.size()), changed());
					Text(c.get(), AIMPUI_CHECKBOX_PROPID_CAPTION, std::regex_search(src, m, title) ? m[1].str() + L"（" + file + L"）" : file);
					Place(c.get(), left, top, wide, 22);
					scripts.push_back({ file, c });
					top += 28;
				}
				continue;
			}
			if (d.kind != kCheck && d.kind != kButton) {
				auto l = Make<IAIMPUILabel>(host, IID_IAIMPUILabel, L"lbl" + std::to_wstring(i));
				Place(l.get(), left, top + (labelAbove ? 4 : 3), labelAbove ? wide : field - left - 8, 17);
				Text(l.get(), AIMPUI_LABEL_PROPID_TEXT, d.label);
				if (labelAbove) top += 24;
			}
			if (d.kind == kRules) {
				auto& l = i == oRules ? rules : order;
				l.names = i == oRules ? kActions : kKindNames, l.count = i == oRules ? (int)aCount : (int)kKinds;
				l.changed = [this] { Changed(); };
				top = l.Create(*this, host, i == oRules ? L"rule" : L"order", i == oRules, left, top, wide);
				if (i == oOrder) Label(host, L"orderHint", L"沒寫「強化」的類型，逐字版也算。明顯是別的版本的結果不會優先。", left, top, wide), top += 24;
				top += 10;
				continue;
			}
			int h = 22;
			switch (d.kind) {
			case kCheck: {
				auto c = Make<IAIMPUICheckBox>(host, IID_IAIMPUICheckBox, name, changed());
				Text(c.get(), AIMPUI_CHECKBOX_PROPID_CAPTION, d.label);
				Place(c.get(), left, top, wide, h);
				ctl[i] = c;
				break;
			}
			case kCombo: {
				auto c = Make<IAIMPUIComboBox>(host, IID_IAIMPUIComboBox, name, changed());
				c->SetValueAsInt32(AIMPUI_COMBOBOX_PROPID_STYLE, 1); // pick only, no typing
				std::wistringstream items(d.text);
				for (wstring t; std::getline(items, t, L'|');) c->Add(MakeStr(t).get(), 0);
				Place(c.get(), field, top, wide + left - field, h);
				ctl[i] = c;
				break;
			}
			case kSpin: {
				auto c = Make<IAIMPUISpinEdit>(host, IID_IAIMPUISpinEdit, name, changed());
				c->SetValueAsInt32(AIMPUI_SPINEDIT_PROPID_MINVALUE, d.lo);
				c->SetValueAsInt32(AIMPUI_SPINEDIT_PROPID_MAXVALUE, d.hi);
				Place(c.get(), field, top, 90, h);
				ctl[i] = c;
				break;
			}
			case kColor: case kGradient: case kFont: case kButton: {
				auto c = Make<IAIMPUIButton>(host, IID_IAIMPUIButton, name, clicked());
				if (d.kind == kButton) Text(c.get(), AIMPUI_BUTTON_PROPID_CAPTION, d.label);
				Place(c.get(), d.kind == kButton ? left : field, top, d.kind == kFont ? wide + left - field : i == oOpenScripts ? 130 : d.kind == kGradient || d.kind == kColor ? 110 : 90, h);
				ctl[i] = c;
				if (d.kind != kColor && d.kind != kGradient) break;
				swatch[i] = Make<IAIMPUIPaintBox>(host, IID_IAIMPUIPaintBox, L"clr" + std::to_wstring(i), new DrawEvents([this, i](HDC dc, RECT r) { PaintGradient(dc, r, kDefs[i].kind == kColor ? Gradient{ { draft.n[i] } } : ParseGradient(draft.s[i])); }));
				Place(swatch[i].get(), field + 118, top + 3, 80, 16);
				break;
			}
			case kText: case kFolder: {
				auto c = Make<IAIMPUIEdit>(host, IID_IAIMPUIEdit, name, changed());
				if (d.kind == kFolder) {
					com_ptr<IAIMPUIEditButton> b;
					com_ptr<IUnknown> click;
					click.copy_from(new OnChange([this, i] { Browse(i); }));
					if (SUCCEEDED(c->AddButton(click.get(), b.put()))) Text(b.get(), AIMPUI_EDITBUTTON_PROPID_CAPTION, L"…");
				}
				Place(c.get(), left, top, wide, h);
				ctl[i] = c;
				break;
			}
			case kMemo: {
				auto c = Make<IAIMPUIMemo>(host, IID_IAIMPUIMemo, name, changed());
				Place(c.get(), left, top, wide, h = 80);
				ctl[i] = c;
				break;
			}
			}
			top += h + 6;
		}
		ShowAll(current());
		return form->GetHandle();
	}
	void ShowAll(const Settings& s)
	{
		draft = s;
		loading = true; // setting a control raises its change event
		for (int i = 0; i < oCount; i++) ShowValue(i);
		loading = false;
		Repaint();
	}
	void WINAPI DestroyFrame() override
	{
		for (int i = 0; i < oCount; i++) ctl[i] = nullptr, swatch[i] = nullptr;
		scripts.clear();
		rules.Close(), order.Close(), wayLabel = nullptr;
		for (HWND& p : preview) if (p) DestroyWindow(std::exchange(p, nullptr));
		UnregisterClassW(L"AimpESLyricPreview", hInst);
		over = false;
		if (form) form->Release(FALSE);
		form = nullptr;
		ui = nullptr;
	}
	void WINAPI Notification(int id) override
	{
		if (!form) return;
		if (id == AIMP_SERVICE_OPTIONSDIALOG_NOTIFICATION_LOAD) ShowAll(current());
		if (id == AIMP_SERVICE_OPTIONSDIALOG_NOTIFICATION_RESET) ShowAll(Settings()), Changed();
		if (id == AIMP_SERVICE_OPTIONSDIALOG_NOTIFICATION_SAVE) {
			for (int i = 0; i < oCount; i++) ReadValue(i);
			apply(draft);
		}
	}
};
