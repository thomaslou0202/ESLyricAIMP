// AIMP plugin: ESLyric-style desktop lyrics. Hides while paused; finds and saves lyrics for songs that have none.
#include "search.h"
#include "apiPlayer.h"
#include "apiMenu.h"
#include "apiTagEditor.h"
#include "apiPlaylists.h"
#include "apiFileManager.h"
#include <d2d1.h>
#include <dwrite.h>
#include <windowsx.h>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>

#pragma comment(linker, "/export:AIMPPluginGetHeader=_AIMPPluginGetHeader@4")

static const wchar_t* const kClass = L"AimpESLyricWindow";
enum { WM_LYRICS = WM_APP + 1, WM_MENU, ID_SHOW = 1, ID_LOCK, ID_NEXT, ID_SEARCH, ID_EDIT, ID_SAVE, ID_OPTIONS, ID_SHIFT, ID_OPEN = 50, ID_BATCH };

HINSTANCE hInst;
IAIMPCore* core;
static com_ptr<IAIMPServicePlayer> player;
static com_ptr<Page> page;

static wstring InfoStr(IAIMPFileInfo* info, int id)
{
	com_ptr<IAIMPString> s;
	return SUCCEEDED(info->GetValueAsObject(id, IID_IAIMPString, s.put_void())) ? FromStr(s.get()) : L"";
}

// ---------- lyrics in the song file's own tag ----------
static bool UsesTag(const Song& s, const Options& o) { return o.toTag && s.path.find(L':', 2) == wstring::npos; } // "file.cue:3" has no tag of its own
static bool HasTagLyrics(const Song& s, const Options& o) { return UsesTag(s, o) && !s.embedded.empty(); }
// Main thread only: AIMP refuses tag access from any other. It also lets go of the file if it is playing.
static bool SaveTag(const Song& s, const wstring& text)
{
	com_ptr<IAIMPServiceFileTagEditor> service;
	com_ptr<IAIMPFileTagEditor> file;
	if (FAILED(core->QueryInterface(IID_IAIMPServiceFileTagEditor, service.put_void()))) return false;
	if (FAILED(service->EditFile(MakeStr(s.path).get(), IID_IAIMPFileTagEditor, file.put_void()))) return false;
	bool set = false;
	for (int i = 0; i < file->GetTagCount(); i++) { // only this field: SetToAll would copy every field into every tag
		com_ptr<IAIMPFileTag> tag;
		if (SUCCEEDED(file->GetTag(i, IID_IAIMPFileTag, tag.put_void()))) set |= SUCCEEDED(tag->SetValueAsObject(AIMP_FILEINFO_PROPID_LYRICS, MakeStr(text).get()));
	}
	return set && SUCCEEDED(file->Save());
}
// Where these lyrics are now, or empty if they could not be saved. Main thread only.
static wstring Store(Song& s, const wstring& text, const Options& o, bool backup)
{
	fs::path p = SavePath(s, o);
	if (UsesTag(s, o) && (!backup || Backup(fs::path(p).replace_extension(L".tag"), winrt::to_string(s.embedded))) && SaveTag(s, text)) return s.embedded = text, L"歌曲檔案的標籤";
	if (backup && !Backup(p, ReadBytes(p))) return L"";
	return Save(s, text, o) ? p.wstring() : L"";
}

// ---------- songs from AIMP ----------
static Song SongOf(IAIMPFileInfo* info)
{
	Song s;
	double sec = 0;
	s.path = InfoStr(info, AIMP_FILEINFO_PROPID_FILENAME);
	s.title = InfoStr(info, AIMP_FILEINFO_PROPID_TITLE);
	s.artist = InfoStr(info, AIMP_FILEINFO_PROPID_ARTIST);
	s.album = InfoStr(info, AIMP_FILEINFO_PROPID_ALBUM);
	info->GetValueAsFloat(AIMP_FILEINFO_PROPID_DURATION, &sec);
	s.ms = (int)(sec * 1000);
	return s;
}
static bool IsFile(const Song& s) { return s.path.size() > 2 && s.path[1] == L':'; } // not a radio stream
// The selection in the playlist on screen, the focused song first.
static std::vector<Song> SelectedSongs()
{
	std::vector<Song> r;
	com_ptr<IAIMPServicePlaylistManager> lists;
	com_ptr<IAIMPPlaylist> list;
	com_ptr<IAIMPPropertyList> props;
	int focus = -1;
	if (FAILED(core->QueryInterface(IID_IAIMPServicePlaylistManager, lists.put_void())) || FAILED(lists->GetActivePlaylist(list.put())) || !list) return r;
	if (SUCCEEDED(list->QueryInterface(IID_IAIMPPropertyList, props.put_void()))) props->GetValueAsInt32(AIMP_PLAYLIST_PROPID_FOCUSINDEX, &focus);
	for (int i = 0, n = list->GetItemCount(); i < n; i++) {
		com_ptr<IAIMPPlaylistItem> item;
		com_ptr<IAIMPFileInfo> info;
		com_ptr<IAIMPString> path;
		int on = 0;
		if (FAILED(list->GetItem(i, IID_IAIMPPlaylistItem, item.put_void())) || FAILED(item->GetValueAsInt32(AIMP_PLAYLISTITEM_PROPID_SELECTED, &on)) || !on) continue;
		Song s;
		if (SUCCEEDED(item->GetValueAsObject(AIMP_PLAYLISTITEM_PROPID_FILEINFO, IID_IAIMPFileInfo, info.put_void())) && info) s = SongOf(info.get());
		if (SUCCEEDED(item->GetValueAsObject(AIMP_PLAYLISTITEM_PROPID_FILENAME, IID_IAIMPString, path.put_void()))) s.path = FromStr(path.get());
		if (!IsFile(s)) continue;
		if (s.title.empty()) s.title = fs::path(s.path).stem();
		r.push_back(s);
		if (i == focus) std::swap(r.front(), r.back());
	}
	return r;
}
// Lyrics in the tag: the playlist does not keep them, so they are read from the file.
static void ReadEmbedded(Song& s)
{
	com_ptr<IAIMPServiceFileInfo> service;
	com_ptr<IAIMPFileInfo> info;
	if (FAILED(core->QueryInterface(IID_IAIMPServiceFileInfo, service.put_void())) || FAILED(core->CreateObject(IID_IAIMPFileInfo, info.put_void()))) return;
	if (SUCCEEDED(service->GetFileInfoFromFileURI(MakeStr(s.path).get(), 0, info.get()))) s.embedded = InfoStr(info.get(), AIMP_FILEINFO_PROPID_LYRICS);
}
static HWND ActiveWindow() // AIMP's own, or none
{
	DWORD pid = 0;
	HWND h = GetForegroundWindow();
	GetWindowThreadProcessId(h, &pid);
	return pid == GetCurrentProcessId() ? h : nullptr;
}
static int Say(const wstring& text, UINT flags = MB_ICONINFORMATION) { return MessageBoxW(ActiveWindow(), text.c_str(), L"ESLyric 歌詞", flags); }

// ---------- one command for many songs ----------
struct CancelEvent : Object<IAIMPUIProgressDialogEvents> {
	Step f;
	GUID Iid() const override { return IID_IAIMPUIProgressDialogEvents; }
	void WINAPI OnCanceled() override { f(); }
};
struct Batch {
	enum Mode { kMissing, kReplace, kToTag };
	enum Result { kSaved, kKept, kNone, kFailed, kResults };
	Runner runner;
	Mode mode{};
	Options opt;
	std::vector<Song> songs;
	size_t at = 0;
	bool busy = false;
	int count[kResults]{};
	wstring missed;
	com_ptr<IAIMPUIProgressDialog> dialog;
	std::function<void(const Song&, const wstring&)> saved;

	void Begin(Mode m, std::vector<Song> list, const Options& o)
	{
		if (busy) return (void)Say(L"上一批還在處理，請等它完成。");
		if (list.empty()) return (void)Say(L"請先選取要處理的歌曲。");
		if (m == kReplace && list.size() > 1 && Say(L"要重新搜尋 " + std::to_wstring(list.size()) + L" 首歌並取代現有的歌詞嗎？\n\n原本的歌詞會先備份成 .bak 檔。", MB_ICONQUESTION | MB_OKCANCEL) != IDOK) return;
		mode = m, songs = std::move(list), opt = o, at = 0, busy = true, missed.clear();
		std::fill(count, count + kResults, 0);
		opt.files = opt.tags = opt.localFirst = true; // whatever is there counts as existing
		com_ptr<IAIMPServiceUI> ui;
		com_ptr<CancelEvent> cancel;
		cancel.copy_from(new CancelEvent);
		cancel->f = [this] { PostStep(runner.wnd, [this] { Finish(true); }); };
		if (SUCCEEDED(core->QueryInterface(IID_IAIMPServiceUI, ui.put_void())) && SUCCEEDED(ui->CreateObject(nullptr, cancel.get(), IID_IAIMPUIProgressDialog, dialog.put_void()))) {
			dialog->SetValueAsObject(AIMPUI_PROGRESSDLG_PROPID_CAPTION, MakeStr(L"ESLyric 歌詞").get());
			dialog->Started();
		}
		Next();
	}
	void Next()
	{
		if (at == songs.size()) return Finish(false);
		Song& s = songs[at];
		if (dialog) dialog->Progress(at, songs.size(), MakeStr(s.artist.empty() ? s.title : s.artist + L" - " + s.title).get());
		ReadEmbedded(s);
		// Slow parts here, saving on the main thread because of the tags.
		runner.Start([this, s, o = opt, mode = mode](Finder& f, auto& post) {
			wstring text;
			Result r = kNone;
			try {
				int index = 0;
				Options files = o;
				files.tags = false;
				if (mode == kToTag) text = FindLocal(s, files);
				else if (mode == kMissing && (HasTagLyrics(s, o) || !FindLocal(s, o).empty())) r = kKept;
				else text = f.Find(s, o, index, false);
			} catch (...) {}
			post([this, text, r] { Got(text, r); });
		});
	}
	void Got(const wstring& text, Result r)
	{
		Song& s = songs[at];
		if (!text.empty()) {
			Options o = opt;
			if (mode == kToTag) o.toTag = true;
			if (text == (UsesTag(s, o) ? s.embedded : ReadText(SavePath(s, o)))) r = kKept;
			else if (mode == kToTag) r = UsesTag(s, o) && Backup(SavePath(s, o).replace_extension(L".tag"), winrt::to_string(s.embedded)) && SaveTag(s, text) ? kSaved : kFailed;
			else r = Store(s, text, o, true).empty() ? kFailed : kSaved;
			if (r == kSaved && mode != kToTag) saved(s, text);
		}
		count[r]++;
		if (r >= kNone && count[kNone] + count[kFailed] <= 15) missed += L"\n" + (s.artist.empty() ? s.title : s.artist + L" - " + s.title) + (r == kFailed ? L"（儲存失敗）" : L"");
		at++;
		Next();
	}
	void Finish(bool cancelled)
	{
		if (!busy) return;
		busy = false;
		runner.Stop();
		if (dialog) dialog->Finished();
		dialog = nullptr;
		wstring t = cancelled ? L"已取消，處理了 " + std::to_wstring(at) + L" / " + std::to_wstring(songs.size()) + L" 首。" : L"處理完成，共 " + std::to_wstring(songs.size()) + L" 首。";
		const wchar_t* names[] = { mode == kToTag ? L"寫入標籤" : L"儲存歌詞", mode == kMissing ? L"已有歌詞，略過" : L"內容相同，略過", mode == kToTag ? L"沒有歌詞檔" : L"找不到歌詞", L"儲存失敗" };
		t += L"\n";
		for (int i = 0; i < kResults; i++) if (count[i]) t += L"\n" + wstring(names[i]) + L"：" + std::to_wstring(count[i]) + L" 首";
		if (!missed.empty()) t += L"\n" + missed + (count[kNone] + count[kFailed] > 15 ? L"\n…" : L"");
		afterMenu.push_back([t] { Say(t); });
	}
};

// ---------- background lookup: one thread, the newest request wins ----------
struct Request { Song song; Options opt; int id = 0; bool manual = false; int index = 0; wstring current; };
struct Reply { int id, index; wstring text; bool manual, unsaved = false, save = false; }; // save: the window has to write it into the tag
struct SaveJob { Song song; Options opt; wstring text; };

struct Worker {
	std::mutex m;
	std::condition_variable cv;
	std::optional<Request> pending;
	std::vector<SaveJob> saves; // unlike lookups, none of these may be dropped
	bool stop = false;
	std::thread t;

	void Start(HWND wnd) { stop = false; t = std::thread([this, wnd] { Run(wnd); }); }
	void Stop()
	{
		{ std::lock_guard g(m); stop = true; }
		cv.notify_all();
		if (t.joinable()) t.join();
	}
	void Post(Request r)
	{
		{ std::lock_guard g(m); pending = std::move(r); }
		cv.notify_all();
	}
	void PostSave(SaveJob j)
	{
		{ std::lock_guard g(m); saves.push_back(std::move(j)); }
		cv.notify_all();
	}
	static void Lookup(Finder& finder, const Request& r, Reply& out)
	{
		auto& o = r.opt;
		if (!r.manual && o.localFirst) out.text = FindLocal(r.song, o);
		if (out.text.empty() && (o.online || r.manual)) {
			out.text = finder.Find(r.song, o, out.index, r.manual, r.current);
			if (r.manual) out.index++;
			// An automatic search never replaces synced lyrics the user already has.
			out.unsaved = !out.text.empty() && (r.manual || !IsSynced(UsesTag(r.song, o) ? r.song.embedded : ReadText(SavePath(r.song, o))));
			// A tag has no backup copy, so plain lyrics in it are replaced only when the user asks.
			if (out.unsaved && o.autoSave && (r.manual || !HasTagLyrics(r.song, o))) {
				out.save = UsesTag(r.song, o);
				if (!out.save) out.unsaved = !Save(r.song, out.text, o);
			}
		}
		if (out.text.empty() && !r.manual && !o.localFirst) out.text = FindLocal(r.song, o);
	}
	void Run(HWND wnd)
	{
		winrt::init_apartment();
		{
			Finder finder([this] { std::lock_guard g(m); return stop || pending; });
			for (;;) {
				std::vector<SaveJob> jobs;
				std::optional<Request> r;
				bool quit;
				{
					std::unique_lock g(m);
					cv.wait(g, [this] { return stop || pending || !saves.empty(); });
					quit = stop;
					jobs.swap(saves);
					r.swap(pending);
				}
				for (auto& j : jobs) try { Save(j.song, j.text, j.opt); } catch (...) {}
				if (quit) break;
				if (!r) continue;
				auto reply = std::make_unique<Reply>(Reply{ r->id, r->index, L"", r->manual });
				try { Lookup(finder, *r, *reply); } catch (...) { reply->text.clear(); } // an exception here would take AIMP down
				if (PostMessageW(wnd, WM_LYRICS, 0, (LPARAM)reply.get())) reply.release();
			}
		}
		winrt::uninit_apartment();
	}
};

// ---------- drawing, shared by the desktop window and the preview on the settings page ----------
struct Painter {
	enum Shape { kPlain, kPlainRef, kPair, kPairRefs }; // plain: rows 0 and 1 (kPlainRef: 1 is there even if only one line is to be shown). pair: 0 and 1 = a line and its reference, 2 and 3 = another one
	struct Block { // what is on screen
		wstring row[4];
		float sung = -1; // karaoke progress in characters, -1 = off
		int shape = kPlain, lead = 0, waiting = oColUnplayed; // lead: the row being sung, 0 or 2. waiting: colour of the other line of a pair
		bool operator==(const Block&) const = default;
	};
	struct Turn { Block old; ULONGLONG from = 0; float done = 1; }; // the lines being replaced, since when, and how far (0 to 1); from 0 = none
	Settings cfg;
	com_ptr<ID2D1Factory> d2d;
	com_ptr<IDWriteFactory> dwrite;
	com_ptr<ID2D1DCRenderTarget> rt;
	wstring family;
	DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_NORMAL;
	DWRITE_FONT_STRETCH stretch = DWRITE_FONT_STRETCH_NORMAL;

	bool Init()
	{
		return SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d.put()))
			&& SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(dwrite.put())));
	}
	// Size and top of each row (size 0 = not used); returns the height of all.
	float Layout(int shape, float size[4], float top[4]) const
	{
		const float s = (float)cfg.n[oFontSize];
		std::fill(size, size + 4, 0.f), std::fill(top, top + 4, 0.f);
		size[0] = s, top[0] = s * .1f;
		if (!cfg.n[oTwoLines] && shape == kPlain) return s * 1.75f;
		if (shape < kPair) return size[1] = s * .7f, top[1] = s * 1.6f + cfg.n[oLineGap], s * 2.9f + cfg.n[oLineGap];
		float y = s * .1f;
		for (int i = 0; i < 4; i++) {
			if (i % 2 && shape != kPairRefs) continue;
			if (i) y += cfg.n[i == 2 ? oKGap : oKRefGap];
			size[i] = s * cfg.n[oKSize1 + i] / 100, top[i] = y;
			y += size[i] * 1.5f;
		}
		return y + s * .1f;
	}
	bool Alternates(int shape) const { return cfg.n[oSwitch] && shape >= kPair; } // the two lines are replaced in turn and never trade places
	int Height(int shape) const { float size[4], top[4]; return (int)Layout(shape, size, top); }
	// Names from the font dialog are GDI ones ("Segoe UI Semibold"); DirectWrite wants family + weight.
	void ResolveFont()
	{
		LOGFONTW lf{};
		lf.lfWeight = cfg.n[oBold] ? FW_BOLD : FW_NORMAL;
		lf.lfCharSet = DEFAULT_CHARSET;
		wcsncpy_s(lf.lfFaceName, cfg.s[oFontName].c_str(), _TRUNCATE);
		family = cfg.s[oFontName], weight = (DWRITE_FONT_WEIGHT)lf.lfWeight, stretch = DWRITE_FONT_STRETCH_NORMAL;
		com_ptr<IDWriteGdiInterop> gdi;
		com_ptr<IDWriteFont> font;
		com_ptr<IDWriteFontFamily> fam;
		com_ptr<IDWriteLocalizedStrings> names;
		wchar_t name[128];
		if (FAILED(dwrite->GetGdiInterop(gdi.put())) || FAILED(gdi->CreateFontFromLOGFONT(&lf, font.put()))) return;
		if (FAILED(font->GetFontFamily(fam.put())) || FAILED(fam->GetFamilyNames(names.put())) || FAILED(names->GetString(0, name, 128))) return;
		family = name, stretch = font->GetStretch();
		weight = cfg.n[oBold] ? std::max(DWRITE_FONT_WEIGHT_BOLD, font->GetWeight()) : font->GetWeight();
	}
	static D2D1::ColorF Color(int rgb, float alpha = 1) { return D2D1::ColorF((UINT32)rgb, alpha); }
	// The gradient spans the characters themselves, not the empty space of the line.
	com_ptr<ID2D1Brush> Brush(const wstring& colors, const D2D1_RECT_F& box, float alpha = 1)
	{
		const Gradient g = ParseGradient(colors);
		const float a = g.angle * 3.14159f / 180, cx = (box.left + box.right) / 2, cy = (box.top + box.bottom) / 2;
		const float half = (fabsf(cosf(a)) * (box.right - box.left) + fabsf(sinf(a)) * (box.bottom - box.top)) / 2, dx = cosf(a) * half, dy = sinf(a) * half;
		D2D1_GRADIENT_STOP stops[16];
		const UINT32 n = (UINT32)g.colors.size();
		com_ptr<ID2D1Brush> r;
		if (n > 1) {
			com_ptr<ID2D1GradientStopCollection> c;
			com_ptr<ID2D1LinearGradientBrush> b;
			for (UINT32 i = 0; i < n; i++) stops[i] = { i / (n - 1.f), Color(g.colors[i]) };
			if (SUCCEEDED(rt->CreateGradientStopCollection(stops, n, c.put())) && SUCCEEDED(rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({ cx - dx, cy - dy }, { cx + dx, cy + dy }), c.get(), b.put()))) r = b;
		} else {
			com_ptr<ID2D1SolidColorBrush> b;
			if (SUCCEEDED(rt->CreateSolidColorBrush(Color(g.colors[0]), b.put()))) r = b;
		}
		if (r) r->SetOpacity(alpha);
		return r;
	}
	// played >= 0: that many characters are drawn in `color`, the rest in the unplayed colour.
	void DrawRow(const wstring& s, float size, float top, float width, int align, const wstring& color, float played = -1)
	{
		if (s.empty()) return;
		com_ptr<IDWriteTextFormat> f;
		com_ptr<IDWriteTextLayout> l;
		DWRITE_TEXT_METRICS m;
		const float pad = 10, room = width - 2 * pad, scale = size / cfg.n[oFontSize];
		for (int pass = 0; pass < 2; pass++) { // second pass shrinks a line that is too long
			f = nullptr, l = nullptr;
			if (FAILED(dwrite->CreateTextFormat(family.c_str(), nullptr, weight, cfg.n[oItalic] ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL, stretch, size, L"zh-TW", f.put()))) return;
			f->SetTextAlignment(align == 0 ? DWRITE_TEXT_ALIGNMENT_LEADING : align == 1 ? DWRITE_TEXT_ALIGNMENT_CENTER : DWRITE_TEXT_ALIGNMENT_TRAILING);
			f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
			if (FAILED(dwrite->CreateTextLayout(s.data(), (UINT32)s.size(), f.get(), room, size * 1.5f, l.put())) || FAILED(l->GetMetrics(&m))) return;
			if (m.width <= room) break;
			size *= room / m.width * .99f;
		}
		DWRITE_LINE_METRICS lm;
		UINT32 count;
		if (FAILED(l->GetLineMetrics(&lm, 1, &count))) return;
		const float base = top + lm.baseline;
		const D2D1_RECT_F box{ pad + m.left, base - size * .88f, pad + m.left + m.width, base + size * .12f };
		auto draw = [&](ID2D1Brush* b, float dx = 0, float dy = 0) { if (b) rt->DrawTextLayout({ pad + dx, top + dy }, l.get(), b); };
		int effect = cfg.n[oEffect];
		float r = std::max(1.f, cfg.n[oEffWidth] * scale);
		// shortcut: outline and glow are offset copies of the text, use glyph outlines if wide ones look rough
		auto edge = Brush(cfg.s[oEffColor], box, effect == 3 ? .6f / (r + 1) : .55f);
		if (effect == 2) draw(edge.get(), r, r);
		else if (effect)
			for (float ring = effect == 1 ? r : 1; ring <= r; ring++)
				for (int i = 0, n = r > 3 ? 16 : 8; i < n; i++) draw(edge.get(), ring * cosf(i * 6.2832f / n), ring * sinf(i * 6.2832f / n));
		draw(Brush(played < 0 ? color : cfg.s[oColUnplayed], box).get());
		if (played <= 0) return;
		float x, y;
		DWRITE_HIT_TEST_METRICS hit;
		UINT32 at = std::min((UINT32)played, (UINT32)s.size() - 1);
		if (FAILED(l->HitTestTextPosition(at, FALSE, &x, &y, &hit))) return;
		x = hit.left + hit.width * std::clamp((played - hit.textPosition) / std::max(1u, hit.length), 0.f, 1.f);
		rt->PushAxisAlignedClip({ 0, 0, pad + x, 10000 }, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
		draw(Brush(color, box).get());
		rt->PopAxisAlignedClip();
	}
	// width: room for the text before `m` is applied. backdrop: half dark, half light instead of transparent.
	bool Draw(HDC dc, SIZE sz, float width, const Block& now, D2D1_COLOR_F back, const D2D1::Matrix3x2F& m, bool backdrop = false, const Turn* turn = nullptr)
	{
		auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
		RECT all{ 0, 0, sz.cx, sz.cy };
		if ((!rt && FAILED(d2d->CreateDCRenderTarget(&props, rt.put()))) || FAILED(rt->BindDC(dc, &all))) return false;
		rt->BeginDraw();
		rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
		rt->SetTransform(D2D1::Matrix3x2F::Identity());
		com_ptr<ID2D1SolidColorBrush> brush;
		if (!backdrop) rt->Clear(back);
		else if (rt->Clear(Color(0x262626)); SUCCEEDED(rt->CreateSolidColorBrush(Color(0xE4E4E4), brush.put()))) {
			rt->FillRectangle({ sz.cx / 2.f, 0, (float)sz.cx, (float)sz.cy }, brush.get());
			brush->SetColor(back);
			rt->FillRectangle({ 0, 0, (float)sz.cx, (float)sz.cy }, brush.get());
		}
		auto rows = [&](const Block& t, float dx, float dy, float alpha, int first, int last) {
			float size[4], top[4];
			com_ptr<ID2D1Layer> layer; // fades text and outline as one
			if (alpha <= 0) return;
			rt->SetTransform(D2D1::Matrix3x2F::Translation(dx, dy) * m);
			bool fade = alpha < 1 && SUCCEEDED(rt->CreateLayer(nullptr, layer.put()));
			if (fade) rt->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), alpha), layer.get());
			Layout(t.shape, size, top);
			for (int i = first; i < last; i++)
				if (size[i]) DrawRow(t.row[i], size[i], top[i], width, cfg.n[i > (t.shape < kPair ? 0 : 1) ? oAlign2 : oAlign1], cfg.s[i == t.lead ? oColHi : i % 2 ? oColRow2 : t.waiting], i == t.lead ? t.sung : -1);
			if (fade) rt->PopLayer();
		};
		const float x = turn && turn->from ? turn->done : 1;
		const float e = cfg.n[oLineAnim] == 1 ? Bezier(cfg.s[oLineCurve], x) : x * x * (3 - 2 * x);
		auto change = [&](int first, int last, float height) {
			float dx = 0, dy = 0;
			if (cfg.n[oLineAnim] == 1) dx = width * ((cfg.n[oLineDir] == 3) - (cfg.n[oLineDir] == 2)), dy = height * ((cfg.n[oLineDir] == 1) - (cfg.n[oLineDir] == 0));
			if (x < 1) rows(turn->old, dx * e, dy * e, 1 - 1.5f * e, first, last); // mostly gone before the new lines show, so they stay readable
			rows(now, dx * (e - 1), dy * (e - 1), 1.5f * e - .5f, first, last);
		};
		if (x < 1 && Alternates(now.shape) && turn->old.shape == now.shape) { // only the line that is replaced moves, inside its own half
			float size[4], top[4], height = Layout(now.shape, size, top), middle = top[2] - cfg.n[oKGap] / 2.f;
			for (int i = 0; i < 4; i += 2) {
				if (std::equal(now.row + i, now.row + i + 2, turn->old.row + i)) { rows(now, 0, 0, 1, i, i + 2); continue; }
				rt->SetTransform(m);
				rt->PushAxisAlignedClip({ 0, i ? middle : 0, width, i ? height : middle }, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
				change(i, i + 2, i ? height - middle : middle);
				rt->PopAxisAlignedClip();
			}
		} else change(0, 4, (float)sz.cy);
		if (SUCCEEDED(rt->EndDraw())) return true;
		rt = nullptr; // device lost: a new one on the next draw
		return false;
	}
};

// ---------- desktop window ----------
struct Desktop : Painter {
	Painter preview; // not a static: releasing Direct2D while the DLL unloads keeps AIMP from exiting
	HWND wnd = nullptr;
	Worker worker;
	Song song;
	Lines lines;
	wstring text;
	int requestId = 0, nextIndex = 0, shifted = 0, wheel = 0; // shifted: how far the user moved the current lyrics, ms
	ULONGLONG checked = 0, ticked = 0, moved = 0; // moved: time of a shift that is still to be saved, 0 = none
	ULONGLONG noteUntil = 0;
	float shown = 0; // progress of the show/hide animation, 0 = hidden
	bool searching = false, unsaved = false, hover = false, interactive = true, dirty = true, visible = false, moving = false, picked = false;
	bool hasRefs = false, hasWords = false; // of the current lyrics
	Block view;
	int line = 0; // number of the line in row 0
	POINT base{}; // where the window is with two plain lines; it grows from there for four
	Turn turn;
	SearchForm search;
	EditForm edit;
	Batch batch;

	bool Create()
	{
		if (!Init()) return false;
		cfg.Load();
		ResolveFont();
		WNDCLASSW wc{};
		wc.lpfnWndProc = Proc;
		wc.hInstance = hInst;
		wc.lpszClassName = kClass;
		wc.hCursor = LoadCursor(nullptr, IDC_SIZEALL);
		RegisterClassW(&wc);
		RECT wa;
		SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
		int w = Width(wa), h = Height(kPlain);
		POINT p{ Settings::Get(L"X", Home(wa).x), Settings::Get(L"Y", Home(wa).y) };
		if (!MonitorFromPoint({ p.x + w / 2, p.y + h / 2 }, MONITOR_DEFAULTTONULL)) p = Home(wa);
		base = p;
		wnd = CreateWindowExW(WS_EX_LAYERED | (cfg.n[oTopMost] ? WS_EX_TOPMOST : 0) | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kClass, L"", WS_POPUP, p.x, p.y, w, h, nullptr, nullptr, hInst, this);
		if (!wnd) return false;
		search.runner.wnd = batch.runner.wnd = wnd;
		search.options = [this] { return cfg.Lookup(); };
		search.shown = [this](auto& t) { return Shown(t); };
		search.save = [this](Song& s, const wstring& t, bool backup) {
			wstring place = ::Store(s, t, cfg.Lookup(), backup);
			if (!place.empty()) Adopt(s, t);
			return place;
		};
		edit.wnd = wnd, edit.save = search.save;
		batch.saved = [this](auto& s, auto& t) { Adopt(s, t); };
		worker.Start(wnd);
		StartTimer();
		return true;
	}
	void Destroy()
	{
		Flush();
		edit.Leave(MB_YESNO), edit.Close();
		search.Close();
		batch.runner.Stop(), batch.dialog = nullptr;
		afterMenu.clear();
		worker.Stop();
		if (wnd) DestroyWindow(wnd);
		UnregisterClassW(kClass, hInst);
	}
	int Width(const RECT& wa) const { return (wa.right - wa.left) * cfg.n[oWidth] / 100; }
	POINT Home(const RECT& wa) const { return { wa.left + (wa.right - wa.left - Width(wa)) / 2, wa.bottom - Height(kPlain) - 40 }; }
	void StartTimer() { SetTimer(wnd, 1, moving ? USER_TIMER_MINIMUM : cfg.n[oKaraoke] ? 1000 / cfg.n[oFps] : 50, nullptr); }
	// In the lower half of the screen the window grows upwards.
	int Rise(int y) const
	{
		MONITORINFO mi{ sizeof mi };
		GetMonitorInfoW(MonitorFromWindow(wnd, MONITOR_DEFAULTTONEAREST), &mi);
		return y + Height(kPlain) / 2 > (mi.rcMonitor.top + mi.rcMonitor.bottom) / 2 ? Height(view.shape) - Height(kPlain) : 0;
	}
	void SavePos() // after the user has moved the window
	{
		RECT r;
		GetWindowRect(wnd, &r);
		int rise = Height(view.shape) - Height(kPlain);
		base = { r.left, r.top + Rise(r.top + rise) };
		Settings::Put(L"X", base.x), Settings::Put(L"Y", base.y);
	}
	// Refits the window to the settings and the number of lines, around its current centre or at the default place.
	void Fit(bool home = false)
	{
		RECT r;
		MONITORINFO mi{ sizeof mi };
		GetWindowRect(wnd, &r);
		GetMonitorInfoW(MonitorFromWindow(wnd, MONITOR_DEFAULTTONEAREST), &mi);
		int w = Width(mi.rcWork);
		base = home ? Home(mi.rcWork) : POINT{ (r.left + r.right - w) / 2, base.y };
		SetWindowPos(wnd, cfg.n[oTopMost] ? HWND_TOPMOST : HWND_NOTOPMOST, base.x, base.y - Rise(base.y), w, Height(view.shape), SWP_NOACTIVATE);
		Settings::Put(L"X", base.x), Settings::Put(L"Y", base.y);
		dirty = true;
	}
	void Apply(const Settings& s)
	{
		bool lookup = false;
		for (int i = oAutoSearch; i <= oSkipSongs; i++) lookup |= cfg.n[i] != s.n[i] || cfg.s[i] != s.s[i];
		Flush();
		cfg = s;
		cfg.Store();
		ResolveFont();
		SetLines();
		Fit();
		StartTimer();
		if (lookup) song = {}; // searched again on the next tick
		dirty = true;
	}

	void Ask(bool manual) { Flush(), searching = manual; worker.Post({ song, cfg.Lookup(), ++requestId, manual, manual ? nextIndex : 0, shifted ? Shift(text, -shifted) : text }); }
	Lines Shown(const wstring& t) const { return Process(ParseLrc(t), ParseRules(cfg.s[oRules]), cfg.n[oConvertRef]); }
	void SetLines()
	{
		lines = Shown(text), hasRefs = hasWords = false;
		for (auto& [t, rows] : lines) hasRefs |= rows.size() > 1, hasWords |= !rows.empty() && !rows[0].words.empty();
	}
	void SetText(const wstring& t, bool isNew = false) { text = t, SetLines(), unsaved = isNew, shifted = 0; }
	// Kept with the lyrics, following the save mode like a new search result.
	void Move(int ms)
	{
		int sum = shifted + ms;
		SetText(Shift(text, ms), true);
		shifted = sum, picked = true;
		noteUntil = GetTickCount64() + 1500;
		if (cfg.n[oSaveMode] == 1) moved = GetTickCount64(); // the wheel sends many of these: saved once, by Tick
	}
	void Flush() { if (moved) SaveNow(); }
	void SaveNow()
	{
		auto o = cfg.Lookup();
		unsaved = false, moved = 0;
		if (UsesTag(song, o) && SaveTag(song, text)) song.embedded = text;
		else worker.PostSave({ song, o, text }); // also when the file cannot take a tag (read-only, unknown format): an .lrc in the lyrics folder
	}

	// Shows lyrics just saved for a song, if that is the one playing.
	void Adopt(const Song& s, const wstring& t)
	{
		if (s.path != song.path) return;
		++requestId, searching = false, moved = 0; // whatever was still on its way is out of date
		song.embedded = s.embedded;
		SetText(t), picked = true;
	}
	void Command(int id) // from AIMP's playlist menu
	{
		if (id == ID_SEARCH) {
			auto list = SelectedSongs();
			return list.empty() ? (void)Say(L"請先選取歌曲。") : OpenSearch(list[0]);
		}
		if (id != ID_OPEN) return batch.Begin((Batch::Mode)(id - ID_BATCH), SelectedSongs(), cfg.Lookup());
		auto list = SelectedSongs();
		if (list.empty()) return (void)Say(L"請先選取歌曲。");
		fs::path p;
		auto o = cfg.Lookup();
		o.files = true, o.toTag = o.tags = false;
		FindLocal(list[0], o, &p);
		if (p.empty()) {
			ReadEmbedded(list[0]);
			return (void)Say(IsSynced(list[0].embedded) ? L"這首歌的歌詞存在歌曲檔案的標籤裡，沒有歌詞檔。" : L"這首歌還沒有歌詞檔。");
		}
		if ((INT_PTR)ShellExecuteW(nullptr, L"open", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL) <= 32) // no program for .lrc
			ShellExecuteW(nullptr, L"open", L"notepad.exe", (L"\"" + p.wstring() + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
	}
	void OpenSearch(Song s)
	{
		if (s.path == song.path) Flush();
		ReadEmbedded(s);
		search.Open(s, ActiveWindow());
	}

	void CheckTrack()
	{
		com_ptr<IAIMPFileInfo> info;
		Song s;
		if (SUCCEEDED(player->GetInfo(info.put())) && info) {
			double sec = 0;
			s = SongOf(info.get());
			if (SUCCEEDED(player->GetDuration(&sec)) && sec > 0) s.ms = (int)(sec * 1000);
		}
		if (s.path == song.path && s.title == song.title && s.artist == song.artist) return;
		Flush();
		if (info) s.embedded = InfoStr(info.get(), AIMP_FILEINFO_PROPID_LYRICS);
		song = s;
		nextIndex = 0;
		++requestId; // drop replies for the previous track
		searching = false;
		SetText(L"");
		// Local files only: a radio stream's position has nothing to do with the song's own time.
		if (IsFile(s) && !s.title.empty() && !AnyMatch(cfg.s[oSkipSongs], { &s.title, &s.artist, &s.path })) Ask(false);
	}

	bool FullscreenApp() const
	{
		HWND f = GetForegroundWindow();
		DWORD pid = 0;
		wchar_t cls[16]{};
		RECT r;
		MONITORINFO mi{ sizeof mi };
		if (!f || f == GetShellWindow() || (GetWindowLongW(f, GWL_STYLE) & WS_CAPTION) == WS_CAPTION) return false;
		GetWindowThreadProcessId(f, &pid);
		GetClassNameW(f, cls, 16);
		if (pid == GetCurrentProcessId() || !wcscmp(cls, L"WorkerW") || !GetWindowRect(f, &r)) return false; // WorkerW = the desktop
		GetMonitorInfoW(MonitorFromWindow(wnd, MONITOR_DEFAULTTONEAREST), &mi);
		RECT both;
		return IntersectRect(&both, &r, &mi.rcMonitor) && EqualRect(&both, &mi.rcMonitor);
	}
	// How many characters of the line starting at `start` are sung at `now`.
	float Sung(const Row& row, int start, int end, int now) const
	{
		if (!cfg.n[oKaraoke] || (cfg.n[oKaraoke] == 1 && row.words.empty())) return -1;
		int len = (int)row.text.size(), c0 = 0, t0 = start, c1 = len, t1 = std::max(end, start + 1);
		if (row.words.empty()) t1 = std::min(t1, start + 10000); // do not crawl through an instrumental break
		for (auto& [c, t] : row.words) {
			if (t > now) { c1 = c, t1 = t; break; }
			c0 = c, t0 = t;
		}
		return t1 <= t0 ? (float)c1 : c0 + (c1 - c0) * std::clamp((now - t0) / float(t1 - t0), 0.f, 1.f);
	}

	void Tick()
	{
		if (GetTickCount64() - checked >= 500) checked = GetTickCount64(), CheckTrack();
		double sec = 0;
		int state = player->GetState(), now = 0, at = 0; // 0 stopped, 1 paused, 2 playing
		bool playing = state && SUCCEEDED(player->GetPosition(&sec)), want = playing && cfg.n[oShow] && (state == 2 || !cfg.n[oHidePaused]);
		Block b;
		const bool two = cfg.n[oTwoLines], refs = hasRefs && cfg.n[oShowRef], karaoke = cfg.n[oKaraoke] == 2 || (cfg.n[oKaraoke] == 1 && hasWords);
		if (!lines.empty() && two && (karaoke || cfg.n[oSwitch])) b.shape = refs ? kPairRefs : kPair;
		if (!lines.empty() && !two && refs) b.shape = kPlainRef;
		if (!karaoke) b.waiting = oColRow2;
		now = (int)(sec * 1000);
		if (playing && unsaved && cfg.n[oSaveMode] == 2 && (picked || !HasTagLyrics(song, cfg.Lookup())) && (now >= 60000 || (song.ms > 0 && now >= song.ms / 3))) SaveNow();
		auto next = lines.upper_bound(now);
		at = (int)std::distance(lines.begin(), next);
		if (Alternates(b.shape)) b.lead = at % 2 ? 0 : 2; // odd lines at the top, even ones at the bottom
		wstring *first = &b.row[b.lead], *second = &b.row[b.shape < kPair ? 1 : 2 - b.lead]; // second: the next line, or a note in its place. Each is followed by its reference
		if (lines.empty()) {
			want &= !cfg.n[oHideNoLyrics] && !song.title.empty();
			b.row[0] = song.artist.empty() ? song.title : song.artist + L" - " + song.title;
		} else if (want) {
			if (next != lines.begin()) {
				auto& [start, cur] = *std::prev(next);
				if (cur.size() > 0) first[0] = cur[0].text, b.sung = Sung(cur[0], start, next == lines.end() ? song.ms : next->first, now);
				if (cur.size() > 1 && cfg.n[oShowRef]) first[1] = cur[1].text;
			}
			if (two && second->empty() && next != lines.end() && !next->second.empty()) {
				second[0] = next->second[0].text;
				if (b.shape == kPairRefs && next->second.size() > 1) second[1] = next->second[1].text;
			}
		}
		if (moved && GetTickCount64() - moved > 5000) SaveNow();
		const bool room = two || b.shape == kPlainRef; // with a single row the lyrics themselves have to stay visible
		if (GetTickCount64() < noteUntil && room) {
			wchar_t t[40];
			swprintf_s(t, shifted ? L"歌詞調%s %.1f 秒" : L"歌詞時間已還原", shifted > 0 ? L"快" : L"慢", abs(shifted) / 1000.f);
			second[0] = t, second[1].clear();
		}
		if (searching && room) second[0] = L"搜尋中…", second[1].clear();
		else if (searching) b.row[0] = L"搜尋中…", b.sung = -1;
		if (want && cfg.n[oHideFull] && FullscreenApp()) want = false;
		// While it is being hidden the window keeps its last text.
		if (want && b != view) {
			if (cfg.n[oLineAnim] && shown > 0 && at != line && !std::equal(b.row, b.row + 4, view.row)) turn = { view, GetTickCount64() }; // not for notes like "searching"
			std::swap(view, b), dirty = true;
			if (b.shape != view.shape) Fit();
		}
		if (want) line = at;

		POINT pt;
		RECT rc;
		GetCursorPos(&pt), GetWindowRect(wnd, &rc);
		bool over = want && PtInRect(&rc, pt), inter = !cfg.n[oLocked] || (over && GetAsyncKeyState(VK_CONTROL) < 0);
		if (over && inter != hover) hover = inter, dirty = true;
		if (!over && hover && !(GetAsyncKeyState(VK_LBUTTON) < 0)) hover = false, dirty = true;
		if (inter != interactive) {
			interactive = inter;
			LONG ex = GetWindowLongW(wnd, GWL_EXSTYLE);
			SetWindowLongW(wnd, GWL_EXSTYLE, inter ? ex & ~WS_EX_TRANSPARENT : ex | WS_EX_TRANSPARENT);
		}
		ULONGLONG t = GetTickCount64();
		if (shown != (float)want) {
			float step = cfg.n[oAnim] ? (t - ticked) / (float)cfg.n[oAnimMs] : 1;
			shown = std::clamp(shown + (want ? step : -step), 0.f, 1.f), dirty = true;
		}
		ticked = t;
		if (turn.from) {
			turn.done = std::min(1.f, (t - turn.from) / (float)cfg.n[oLineMs]), dirty = true;
			if (turn.done >= 1) turn.from = 0;
		}
		if (bool m = shown != (float)want || turn.from; m != moving) moving = m, StartTimer(); // a faster timer until it is done
		if (shown > 0 && dirty) Render();
		if (shown > 0 != visible) visible = shown > 0, ShowWindow(wnd, visible ? SW_SHOWNOACTIVATE : SW_HIDE);
	}

	void Render()
	{
		RECT rc;
		GetWindowRect(wnd, &rc);
		SIZE sz{ rc.right - rc.left, rc.bottom - rc.top };
		HDC dc = CreateCompatibleDC(nullptr);
		BITMAPINFO bi{ { sizeof(BITMAPINFOHEADER), sz.cx, -sz.cy, 1, 32 } };
		void* bits;
		HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
		HGDIOBJ old = SelectObject(dc, bmp);
		// Fully transparent pixels let clicks through, so an unlocked window keeps alpha 1/255.
		auto back = Color(cfg.n[oHoverColor], std::max(hover ? cfg.n[oHoverAlpha] / 100.f : 0, cfg.n[oLocked] && !hover ? 0 : 1.f / 255));
		float e = shown * shown * (3 - 2 * shown); // ease in and out
		auto m = D2D1::Matrix3x2F::Identity();
		if (cfg.n[oAnim] == 2) m = D2D1::Matrix3x2F::Translation(0, (1 - e) * sz.cy * .6f);
		if (cfg.n[oAnim] == 3) m = D2D1::Matrix3x2F::Scale(.6f + .4f * e, .6f + .4f * e, { sz.cx / 2.f, sz.cy / 2.f });
		if (bmp && Draw(dc, sz, (float)sz.cx, view, back, m, false, &turn)) {
			GdiFlush();
			POINT zero{};
			BLENDFUNCTION bf{ AC_SRC_OVER, 0, (BYTE)(e * 255 + .5f), AC_SRC_ALPHA };
			UpdateLayeredWindow(wnd, nullptr, nullptr, &sz, dc, &zero, 0, &bf, ULW_ALPHA);
			dirty = false;
		}
		SelectObject(dc, old);
		DeleteObject(bmp);
		DeleteDC(dc);
	}

	void Menu()
	{
		HMENU m = CreatePopupMenu();
		AppendMenuW(m, cfg.n[oShow] ? MF_CHECKED : 0, ID_SHOW, L"顯示桌面歌詞");
		AppendMenuW(m, cfg.n[oLocked] ? MF_CHECKED : 0, ID_LOCK, L"鎖定位置（滑鼠穿透，按住 Ctrl 暫時解鎖）");
		AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
		AppendMenuW(m, song.title.empty() ? MF_GRAYED : 0, ID_NEXT, L"歌詞不對，換下一個搜尋結果");
		AppendMenuW(m, song.title.empty() || !IsFile(song) ? MF_GRAYED : 0, ID_SEARCH, L"搜尋歌詞…");
		AppendMenuW(m, song.title.empty() || !IsFile(song) ? MF_GRAYED : 0, ID_EDIT, L"編輯歌詞…");
		const std::pair<int, const wchar_t*> shifts[] = { { 1000, L"歌詞調快 1 秒" }, { 500, L"歌詞調快 0.5 秒" }, { -500, L"歌詞調慢 0.5 秒" }, { -1000, L"歌詞調慢 1 秒" } };
		AppendMenuW(m, unsaved ? 0 : MF_GRAYED, ID_SAVE, L"儲存歌詞");
		AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
		for (int i = 0; i < 4; i++) AppendMenuW(m, lines.empty() ? MF_GRAYED : 0, ID_SHIFT + i, shifts[i].second);
		AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
		AppendMenuW(m, 0, ID_OPTIONS, L"設定…");
		POINT p;
		GetCursorPos(&p);
		SetForegroundWindow(wnd); // otherwise the menu stays open when clicking elsewhere
		int id = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, wnd, nullptr);
		DestroyMenu(m);
		if (id == ID_SHOW) cfg.Set(oShow, !cfg.n[oShow]);
		if (id == ID_LOCK) cfg.Set(oLocked, !cfg.n[oLocked]), dirty = true;
		if (id == ID_NEXT) Ask(true);
		if (id == ID_SEARCH) OpenSearch(song);
		if (id == ID_EDIT) Flush(), edit.Open(song, text, ActiveWindow());
		if (id == ID_SAVE && unsaved) SaveNow();
		if (id >= ID_SHIFT && id < ID_OPEN && !lines.empty()) Move(shifts[id - ID_SHIFT].first);
		com_ptr<IAIMPServiceOptionsDialog> d;
		if (id == ID_OPTIONS && SUCCEEDED(core->QueryInterface(IID_IAIMPServiceOptionsDialog, d.put_void()))) d->FrameShow(page.get(), TRUE);
	}

	LRESULT Handle(UINT msg, WPARAM wp, LPARAM lp)
	{
		switch (msg) {
		case WM_TIMER: Tick(), RunAfterMenu(); return 0;
		case WM_STEP: RunStep(lp); return 0;
		case WM_NCHITTEST: return HTCAPTION; // drag anywhere
		case WM_NCRBUTTONUP:
		case WM_MENU: Menu(); return 0;
		case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
		case WM_EXITSIZEMOVE: SavePos(); return 0;
		case WM_MOUSEWHEEL:
			if (GET_KEYSTATE_WPARAM(wp) & MK_SHIFT) { // before Ctrl, which also has to be held while the window is locked
				wheel += GET_WHEEL_DELTA_WPARAM(wp);
				int steps = wheel / WHEEL_DELTA; // touchpads send fractions of a step
				wheel %= WHEEL_DELTA;
				if (steps && !lines.empty()) Move(steps * 500);
			} else if (GET_KEYSTATE_WPARAM(wp) & MK_CONTROL) {
				cfg.Set(oFontSize, std::clamp(cfg.n[oFontSize] + (GET_WHEEL_DELTA_WPARAM(wp) > 0 ? 2 : -2), kDefs[oFontSize].lo, kDefs[oFontSize].hi));
				Fit();
			}
			return 0;
		case WM_LYRICS: {
			std::unique_ptr<Reply> r((Reply*)lp);
			if (r->id != requestId) return 0;
			searching = false;
			if (!r->text.empty()) {
				SetText(r->text, r->unsaved), nextIndex = r->index, picked = r->manual;
				if (r->save) SaveNow();
			} else if (r->manual) MessageBeep(MB_ICONWARNING), nextIndex = 0; // no more results: start over next time
			return 0;
		}
		}
		return DefWindowProcW(wnd, msg, wp, lp);
	}
	static LRESULT CALLBACK Proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
	{
		if (msg == WM_NCCREATE) {
			auto self = (Desktop*)((CREATESTRUCTW*)lp)->lpCreateParams;
			self->wnd = h;
			SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)self);
		}
		auto self = (Desktop*)GetWindowLongPtrW(h, GWLP_USERDATA);
		return self ? self->Handle(msg, wp, lp) : DefWindowProcW(h, msg, wp, lp);
	}
};
static std::unique_ptr<Desktop> desktop;

// ---------- plugin ----------
struct MenuClick : Object<IAIMPActionEvent> {
	int id;
	MenuClick(int id) : id(id) {}
	GUID Iid() const override { return IID_IAIMPActionEvent; }
	void WINAPI OnExecute(IUnknown*) override
	{
		if (!desktop) return;
		if (!id) PostMessageW(desktop->wnd, WM_MENU, 0, 0);
		else afterMenu.push_back([id = id] { desktop->Command(id); });
	}
};
struct Plugin : Object<IAIMPPlugin> {
	PWCHAR WINAPI InfoGet(int i) override
	{
		return const_cast<PWCHAR>(i == AIMP_PLUGIN_INFO_NAME ? L"ESLyric 風格桌面歌詞"
			: i == AIMP_PLUGIN_INFO_AUTHOR ? L"thoma"
			: i == AIMP_PLUGIN_INFO_SHORT_DESCRIPTION ? L"桌面歌詞：暫停時自動隱藏，沒有歌詞時自動搜尋並存檔" : L"");
	}
	DWORD WINAPI InfoGetCategories() override { return AIMP_PLUGIN_CATEGORY_ADDONS; }
	HRESULT WINAPI Initialize(IAIMPCore* c) override
	{
		core = c;
		core->AddRef();
		if (FAILED(core->QueryInterface(IID_IAIMPServicePlayer, player.put_void()))) return Finalize(), E_FAIL;
		desktop = std::make_unique<Desktop>();
		if (!desktop->Create()) return Finalize(), E_FAIL;
		AddMenu();
		page.copy_from(new Page);
		page->current = [] { return desktop ? desktop->cfg : Settings(); };
		page->apply = [](const Settings& s) { if (desktop) desktop->Apply(s); };
		page->resetPosition = [] { if (desktop) desktop->Fit(true); };
		page->paint = [](HDC dc, SIZE sz, const Settings& s, bool hover, bool karaoke) {
			if (!desktop) return;
			auto& p = desktop->preview;
			if (!p.d2d && !p.Init()) return;
			p.cfg = s, p.cfg.n[oTwoLines] = 1;
			p.ResolveFont();
			Painter::Block b{ { L"已播放歌詞 未播放歌詞", L"第二行歌詞 Lyrics うた" }, 6 };
			if (karaoke) b = { { L"已播放歌詞 未播放歌詞", L"第一句的參照行（翻譯）", L"下一句歌詞 Lyrics うた", L"第二句的參照行（翻譯）" }, 6, Painter::kPairRefs };
			float k = std::min(1.f, sz.cy / (float)p.Height(b.shape)); // big fonts are scaled down to fit
			p.Draw(dc, sz, sz.cx / k, b, Painter::Color(s.n[oHoverColor], hover ? s.n[oHoverAlpha] / 100.f : 0), D2D1::Matrix3x2F::Scale(k, k), true);
		};
		core->RegisterExtension(IID_IAIMPServiceOptionsDialog, page.get());
		return S_OK;
	}
	void AddMenu()
	{
		com_ptr<IAIMPServiceMenuManager> menus;
		if (FAILED(core->QueryInterface(IID_IAIMPServiceMenuManager, menus.put_void()))) return;
		auto add = [&](IAIMPMenuItem* parent, const wchar_t* id, const wchar_t* name, int command) {
			com_ptr<IAIMPMenuItem> item;
			if (!parent || FAILED(core->CreateObject(IID_IAIMPMenuItem, item.put_void()))) return item;
			item->SetValueAsObject(AIMP_MENUITEM_PROPID_ID, MakeStr(id).get());
			item->SetValueAsObject(AIMP_MENUITEM_PROPID_NAME, MakeStr(name).get());
			item->SetValueAsObject(AIMP_MENUITEM_PROPID_PARENT, parent);
			if (command >= 0) item->SetValueAsObject(AIMP_MENUITEM_PROPID_EVENT, new MenuClick(command));
			core->RegisterExtension(IID_IAIMPServiceMenuManager, item.get());
			return item;
		};
		com_ptr<IAIMPMenuItem> tools, songs;
		menus->GetBuiltIn(AIMP_MENUID_COMMON_UTILITIES, tools.put());
		add(tools.get(), L"aimp_eslyric.menu", L"桌面歌詞（ESLyric）…", 0);
		menus->GetBuiltIn(AIMP_MENUID_PLAYER_PLAYLIST_CONTEXT_FUNCTIONS, songs.put());
		auto sub = add(songs.get(), L"aimp_eslyric.songs", L"ESLyric 歌詞", -1);
		add(sub.get(), L"aimp_eslyric.search", L"搜尋歌詞…", ID_SEARCH);
		add(sub.get(), L"aimp_eslyric.missing", L"自動搜尋並儲存（略過已有歌詞的）", ID_BATCH + Batch::kMissing);
		add(sub.get(), L"aimp_eslyric.replace", L"重新搜尋並取代現有歌詞", ID_BATCH + Batch::kReplace);
		add(sub.get(), L"aimp_eslyric.totag", L"把歌詞寫入歌曲標籤", ID_BATCH + Batch::kToTag);
		add(sub.get(), L"aimp_eslyric.open", L"開啟歌詞檔", ID_OPEN);
	}
	HRESULT WINAPI Finalize() override
	{
		if (desktop) desktop->Destroy();
		desktop.reset();
		page = nullptr;
		player = nullptr;
		if (core) core->Release();
		core = nullptr;
		winrt::clear_factory_cache();
		return S_OK;
	}
	void WINAPI SystemNotification(int, IUnknown*) override {}
};

extern "C" HRESULT WINAPI AIMPPluginGetHeader(IAIMPPlugin** out)
{
	*out = new Plugin;
	(*out)->AddRef();
	return S_OK;
}
BOOL WINAPI DllMain(HINSTANCE h, DWORD, LPVOID)
{
	hInst = h;
	return TRUE;
}
