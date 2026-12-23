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
enum Kind { kCheck, kCombo, kSpin, kColor, kText, kFolder, kFont, kMemo, kButton, kScripts };
enum Opt {
	oShow, oTopMost, oHideNoLyrics, oHidePaused, oHideFull, oAnim, oAnimMs, oLocked, oTwoLines, oShowRef, oAlign1, oAlign2, oKaraoke, oFps, oWidth, oLineAnim, oLineDir, oLineMs, oResetPos,
	oFontName, oFontSize, oBold, oItalic, oColHi, oColUnplayed, oColRow2, oEffect, oEffColor, oEffWidth, oLineGap, oHoverColor, oHoverAlpha,
	oAutoSearch, oLocalFirst, oSrcFile, oSrcTag, oSrc163, oSrcLrclib, oScripts, oScriptDir, oOpenScripts, oMinScore, oFolder, oSubDirs, oSkipSongs,
	oConvert, oConvertRef, oBlank, oLineFilter,
	oSaveMode, oSavePlace, oSaveName, oSaveEnc, oCount
};
struct Def { const wchar_t* key; Kind kind; int page; const wchar_t* label; int def = 0, lo = 0, hi = 0; const wchar_t* text = L""; }; // text: combo items or the default string
inline const wchar_t* const kPages[] = { L"桌面歌詞", L"字型與色彩", L"歌詞搜尋", L"歌詞來源", L"歌詞處理", L"歌詞儲存" };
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
	{ L"Align1", kCombo, 0, L"首行對齊", 1, 0, 0, L"靠左對齊|置中對齊|靠右對齊" },
	{ L"Align2", kCombo, 0, L"次行對齊", 1, 0, 0, L"靠左對齊|置中對齊|靠右對齊" },
	{ L"Karaoke", kCombo, 0, L"卡拉OK模式", 0, 0, 0, L"關|當顯示增強型歌詞時開啟|總是開啟" },
	{ L"Fps", kSpin, 0, L"卡拉OK渲染幀率", 30, 10, 60 },
	{ L"Width", kSpin, 0, L"寬度（螢幕的 %）", 70, 20, 100 },
	{ L"LineAnim", kCombo, 0, L"歌詞切換動畫", 1, 0, 0, L"無|平滑|淡入淡出" },
	{ L"LineDir", kCombo, 0, L"平滑方向", 0, 0, 0, L"向上|向下|向左|向右" },
	{ L"LineMs", kSpin, 0, L"歌詞切換時間（毫秒）", 300, 50, 2000 },
	{ L"", kButton, 0, L"重設位置" },

	{ L"FontName", kFont, 1, L"字型", 0, 0, 0, L"Microsoft JhengHei UI" },
	{ L"FontSize", kSpin, 1, L"字型大小", 36, 14, 120 },
	{ L"Bold", kCheck, 1, L"粗體", 1 },
	{ L"Italic", kCheck, 1, L"斜體", 0 },
	{ L"ColorPlayed", kColor, 1, L"突顯色彩（目前行、已播放）", 0xFFFFFF },
	{ L"ColorUnplayed", kColor, 1, L"未播放色彩（卡拉OK）", 0x9AA4B2 },
	{ L"ColorRow2", kColor, 1, L"普通色彩（第二行）", 0xB8DBFF },
	{ L"Effect", kCombo, 1, L"樣式", 1, 0, 0, L"無|描邊|陰影|輝光" },
	{ L"EffectColor", kColor, 1, L"描邊／陰影／輝光顏色", 0x000000 },
	{ L"EffectWidth", kSpin, 1, L"描邊／陰影／輝光寬度", 2, 1, 12 },
	{ L"LineGap", kSpin, 1, L"行間距", 4, 0, 100 },
	{ L"HoverColor", kColor, 1, L"懸停背景顏色", 0x000000 },
	{ L"HoverAlpha", kSpin, 1, L"懸停背景濃度（%）", 45, 0, 100 },

	{ L"AutoSearch", kCheck, 2, L"曲目開始播放時自動搜尋歌詞（關閉時只用本機歌詞）", 1 },
	{ L"LocalFirst", kCheck, 2, L"搜尋到本機歌詞則不繼續搜尋外部歌詞來源", 1 },
	{ L"SrcFile", kCheck, 3, L"本機檔案（歌詞目錄、歌曲旁的 .lrc）", 1 },
	{ L"SrcTag", kCheck, 3, L"音訊標籤（內嵌歌詞）", 1 },
	{ L"SrcNetEase", kCheck, 3, L"網易雲音樂（線上）", 1 },
	{ L"SrcLrclib", kCheck, 3, L"LRCLIB（線上）", 1 },
	{ L"ScriptsOff", kScripts, 3, L"ESLyric 腳本", 0, 0, 0, L"netease.js\nlrclib.js\nmusixmatch.js" }, // the first two are built in; Musixmatch hands out dummy tokens
	{ L"ScriptDir", kFolder, 3, L"腳本資料夾（空白＝AIMP 設定檔\\aimp_eslyric\\scripts）" },
	{ L"", kButton, 3, L"開啟腳本資料夾" },
	{ L"MinScore", kSpin, 2, L"歌詞最小匹配度（%）", 60, 0, 100 },
	{ L"LyricsDir", kFolder, 2, L"歌詞目錄（空白＝文件\\Lyrics）" },
	{ L"SubDirs", kCheck, 2, L"搜尋子目錄", 0 },
	{ L"SkipSongs", kMemo, 2, L"搜尋篩選器：標題、演出者或路徑符合任一行時不搜尋（可用正則）" },

	{ L"Convert", kCombo, 4, L"簡繁轉換", 0, 0, 0, L"不轉換|轉換為簡體|轉換為繁體" },
	{ L"ConvertRef", kCheck, 4, L"存在參照歌詞時僅轉換參照歌詞（日文原文一律不轉換）", 1 },
	{ L"BlankLines", kCombo, 4, L"空白行", 0, 0, 0, L"保持不變|連續空白行顯示為一行|始終不顯示" },
	{ L"LineFilter", kMemo, 4, L"顯示篩選器：隱藏符合任一行的歌詞（正則，如 作[词詞]|作曲）" },

	{ L"SaveMode", kCombo, 5, L"儲存策略", 1, 0, 0, L"手動儲存|載入後自動儲存|播放60秒或1/3長度時自動儲存" },
	{ L"SavePlace", kCombo, 5, L"儲存位置", 0, 0, 0, L"歌詞目錄|曲目所在目錄（與歌曲同檔名）|歌曲檔案的歌詞標籤（內嵌歌詞）" },
	{ L"SaveName", kText, 5, L"儲存檔名（%artist% %title% %album% %filename%）", 0, 0, 0, L"%artist% - %title%" },
	{ L"SaveEncoding", kCombo, 5, L"儲存編碼", 0, 0, 0, L"UTF-8|UTF-16 LE" },
};
inline bool IsString(Kind k) { return k == kText || k == kFolder || k == kFont || k == kMemo || k == kScripts; }

struct Settings {
	int n[oCount]{};
	wstring s[oCount];
	Settings() { for (int i = 0; i < oCount; i++) n[i] = kDefs[i].def, s[i] = kDefs[i].kind == kCombo ? L"" : kDefs[i].text; }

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
		for (int i = 0; i < oCount; i++) {
			auto& d = kDefs[i];
			com_ptr<IAIMPString> v;
			if (!IsString(d.kind)) n[i] = Limit(d, Get(d.key, d.def));
			else if (c && SUCCEEDED(c->GetValueAsString(Key(d.key).get(), v.put()))) {
				s[i] = FromStr(v.get());
				std::replace(s[i].begin(), s[i].end(), L'\t', L'\n'); // the ini holds one line per value
			}
		}
	}
	void Store() const
	{
		auto c = Config();
		for (int i = 0; c && i < oCount; i++) {
			auto& d = kDefs[i];
			if (d.kind == kButton) continue;
			if (!IsString(d.kind)) { Put(d.key, n[i]); continue; }
			wstring v = s[i];
			std::erase(v, L'\r');
			std::replace(v.begin(), v.end(), L'\n', L'\t');
			c->SetValueAsString(Key(d.key).get(), MakeStr(v).get());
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
		o.online = n[oAutoSearch], o.localFirst = n[oLocalFirst], o.files = n[oSrcFile], o.tags = n[oSrcTag], o.netease = n[oSrc163], o.lrclib = n[oSrcLrclib];
		o.subdirs = n[oSubDirs], o.minScore = n[oMinScore], o.autoSave = n[oSaveMode] == 1, o.besideSong = n[oSavePlace] == 1, o.toTag = n[oSavePlace] == 2, o.utf16 = n[oSaveEnc] == 1;
		return o;
	}
};

// ---------- preferences page ----------
struct OnChange : Object<IAIMPUIChangeEvents> {
	std::function<void()> f;
	OnChange(std::function<void()> f) : f(std::move(f)) {}
	GUID Iid() const override { return IID_IAIMPUIChangeEvents; }
	void WINAPI OnChanged(IUnknown*) override { f(); }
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
};
struct Page : Object<IAIMPOptionsDialogFrame>, FormBuilder {
	Settings draft;
	bool loading = false;
	com_ptr<IAIMPUIWinControl> ctl[oCount];
	com_ptr<IAIMPUILabel> swatch[oCount];
	std::vector<std::pair<wstring, com_ptr<IAIMPUICheckBox>>> scripts; // file name, box
	std::function<Settings()> current;
	std::function<void(const Settings&)> apply;
	std::function<void()> resetPosition;
	std::function<void(HDC, SIZE, const Settings&, bool hover)> paint;
	HWND preview = nullptr; // our own window: raw, DestroyFrame closes it
	bool over = false;

	GUID Iid() const override { return IID_IAIMPOptionsDialogFrame; }
	HRESULT WINAPI GetName(IAIMPString** s) override { return *s = MakeStr(L"ESLyric").detach(), S_OK; }

	void Changed()
	{
		com_ptr<IAIMPServiceOptionsDialog> d;
		if (loading) return;
		for (int i = oFontName; i <= oHoverAlpha; i++) ReadValue(i);
		if (preview) InvalidateRect(preview, nullptr, FALSE); // null would repaint every window
		if (SUCCEEDED(core->QueryInterface(IID_IAIMPServiceOptionsDialog, d.put_void()))) d->FrameModified(this);
	}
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
		self->paint(dc, { r.right, r.bottom }, self->draft, self->over);
		EndPaint(h, &ps);
		return 0;
	}
	// Sits below the scrolling options, so it stays in view while they are changed.
	void AddPreview(IAIMPUIWinControl* tab, int left, int wide)
	{
		auto box = Make<IAIMPUIPanel>(tab, IID_IAIMPUIPanel, L"preview");
		if (!box) return;
		box->SetValueAsInt32(AIMPUI_PANEL_PROPID_BORDERS, 0);
		Place(box.get(), 0, 0, wide, 148, ualBottom);
		auto l = Make<IAIMPUILabel>(box.get(), IID_IAIMPUILabel, L"previewLabel");
		Place(l.get(), left, 6, wide, 17);
		Text(l.get(), AIMPUI_LABEL_PROPID_TEXT, L"預設字型樣式（左右為深、淺色背景；滑鼠移入可看懸停背景）");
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
			static COLORREF custom[16];
			int v = draft.n[i];
			CHOOSECOLORW cc{ sizeof cc, owner };
			cc.rgbResult = RGB(v >> 16 & 255, v >> 8 & 255, v & 255);
			cc.lpCustColors = custom;
			cc.Flags = CC_FULLOPEN | CC_RGBINIT;
			if (!ChooseColorW(&cc)) return;
			draft.n[i] = GetRValue(cc.rgbResult) << 16 | GetGValue(cc.rgbResult) << 8 | GetBValue(cc.rgbResult);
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
	static wstring ListKey(const wstring& s) { return L"\n" + s + L"\n"; }
	void ShowValue(int i)
	{
		if (i == oScripts)
			for (auto& [file, box] : scripts) box->SetValueAsInt32(AIMPUI_CHECKBOX_PROPID_STATE, ListKey(draft.s[i]).find(ListKey(file)) == wstring::npos);
		auto c = ctl[i].get();
		if (!c) return;
		switch (kDefs[i].kind) {
		case kCheck: c->SetValueAsInt32(AIMPUI_CHECKBOX_PROPID_STATE, draft.n[i]); break;
		case kCombo: c->SetValueAsInt32(AIMPUI_COMBOBOX_PROPID_ITEMINDEX, draft.n[i]); break;
		case kSpin: c->SetValueAsInt32(AIMPUI_SPINEDIT_PROPID_VALUE, draft.n[i]); break;
		case kFont: Text(c, AIMPUI_BUTTON_PROPID_CAPTION, draft.s[i]); break;
		case kColor: {
			wchar_t t[16];
			swprintf_s(t, L"#%06X", draft.n[i]);
			Text(c, AIMPUI_BUTTON_PROPID_CAPTION, t);
			if (swatch[i]) swatch[i]->SetValueAsInt32(AIMPUI_LABEL_PROPID_TEXTCOLOR, draft.n[i]);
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
			if (p == 1) AddPreview(tab.get(), 12, 420);
			sheet[p] = Make<IAIMPUIScrollBox>(tab.get(), IID_IAIMPUIScrollBox, L"scroll" + std::to_wstring(p));
			sheet[p]->SetValueAsInt32(AIMPUI_SCROLLBOX_PROPID_BORDERS, 0);
			Place(sheet[p].get(), 0, 0, r.right, r.bottom, ualClient);
			y[p] = 10;
		}
		const int left = 12, field = 230, wide = 420;
		for (int i = 0; i < oCount; i++) {
			auto& d = kDefs[i];
			auto host = sheet[d.page].get();
			int& top = y[d.page];
			wstring name = L"opt" + std::to_wstring(i);
			auto changed = [this] { return new OnChange([this] { Changed(); }); };
			auto clicked = [this, i] { return new OnChange([this, i] { Click(i); }); };
			bool labelAbove = d.kind == kMemo || d.kind == kText || d.kind == kFolder;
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
			case kColor: case kFont: case kButton: {
				auto c = Make<IAIMPUIButton>(host, IID_IAIMPUIButton, name, clicked());
				if (d.kind == kButton) Text(c.get(), AIMPUI_BUTTON_PROPID_CAPTION, d.label);
				Place(c.get(), d.kind == kButton ? left : field, top, d.kind == kFont ? wide + left - field : i == oOpenScripts ? 130 : 90, h);
				ctl[i] = c;
				if (d.kind != kColor) break;
				swatch[i] = Make<IAIMPUILabel>(host, IID_IAIMPUILabel, L"clr" + std::to_wstring(i));
				Place(swatch[i].get(), field + 98, top + 3, 60, 17);
				Text(swatch[i].get(), AIMPUI_LABEL_PROPID_TEXT, L"████");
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
		if (preview) InvalidateRect(preview, nullptr, FALSE); // null would repaint every window
	}
	void WINAPI DestroyFrame() override
	{
		for (int i = 0; i < oCount; i++) ctl[i] = nullptr, swatch[i] = nullptr;
		scripts.clear();
		if (preview) DestroyWindow(preview), UnregisterClassW(L"AimpESLyricPreview", hInst);
		preview = nullptr, over = false;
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
