// The "search lyrics" window: every result of every source, with a preview, for the user to pick from.
#pragma once
#include "settings.h"
#include <atomic>
#include <optional>

enum { WM_STEP = WM_APP + 20 }; // lParam: a Step, run and deleted by the window
inline void RunStep(LPARAM lp) { std::unique_ptr<Step> s((Step*)lp); (*s)(); }
inline void PostStep(HWND wnd, Step s)
{
	auto p = std::make_unique<Step>(std::move(s));
	if (PostMessageW(wnd, WM_STEP, 0, (LPARAM)p.get())) p.release();
}

// AIMP 5.40 crashes when a dialog appears while a submenu of its own is open, so whatever opens a window waits here until the menus are gone.
inline std::vector<Step> afterMenu;
inline void RunAfterMenu() // called by the desktop window's timer
{
	bool open = false;
	if (afterMenu.empty()) return;
	EnumThreadWindows(GetCurrentThreadId(), [](HWND h, LPARAM p) {
		wchar_t cls[32]{};
		GetClassNameW(h, cls, 32);
		if (IsWindowVisible(h) && !wcscmp(cls, L"TACLMenuPopupWindow")) *(bool*)p = true;
		return TRUE;
	}, (LPARAM)&open);
	if (open) return;
	Step s = std::move(afterMenu.front());
	afterMenu.erase(afterMenu.begin());
	s();
}

// One job at a time off the main thread. What it posts runs on the main thread, unless the job was stopped or replaced meanwhile.
struct Runner {
	HWND wnd = nullptr;
	std::thread t;
	std::shared_ptr<std::atomic<bool>> stop;
	int id = 0; // main thread only
	void Start(std::function<void(Finder&, const std::function<void(Step)>&)> work)
	{
		Stop();
		stop = std::make_shared<std::atomic<bool>>(false);
		t = std::thread([this, work, stop = stop, my = id, wnd = wnd] {
			winrt::init_apartment();
			try {
				Finder f([stop] { return stop->load(); });
				work(f, [&](Step s) { PostStep(wnd, [this, my, s] { if (my == id) s(); }); });
			} catch (...) {} // an exception here would take AIMP down
			winrt::uninit_apartment();
		});
	}
	void Stop()
	{
		if (stop) *stop = true;
		if (t.joinable()) t.join();
		id++;
	}
};

struct FormEvents : Object<IAIMPUIFormEvents> {
	std::function<bool()> closing; // false = stay open
	GUID Iid() const override { return IID_IAIMPUIFormEvents; }
	void WINAPI OnActivated(IAIMPUIForm*) override {}
	void WINAPI OnDeactivated(IAIMPUIForm*) override {}
	void WINAPI OnCreated(IAIMPUIForm*) override {}
	void WINAPI OnDestroyed(IAIMPUIForm*) override {}
	void WINAPI OnCloseQuery(IAIMPUIForm*, BOOL* can) override { *can = closing(); }
	void WINAPI OnLocalize(IAIMPUIForm*) override {}
	void WINAPI OnShortCut(IAIMPUIForm*, WORD, WORD, BOOL*) override {}
};

struct SearchForm : FormBuilder {
	Runner runner;
	Song song;
	std::vector<Hit> hits;
	bool tagged = false, choosing = false, touched = false, saved = false; // tagged: Japanese by its tags. choosing: the code moves the focus, not the user
	com_ptr<IAIMPUIEdit> title, artist;
	com_ptr<IAIMPUITreeList> list;
	com_ptr<IAIMPUIMemo> preview;
	com_ptr<IAIMPUILabel> status;
	com_ptr<IAIMPUIButton> use;
	std::function<Options()> options;
	std::function<Lines(const wstring&)> shown;
	std::function<wstring(Song&, const wstring&, bool backup)> save; // returns the place, empty = failed

	void Close()
	{
		runner.Stop();
		title = nullptr, artist = nullptr, list = nullptr, preview = nullptr, status = nullptr, use = nullptr;
		if (form) form->Release(FALSE);
		form = nullptr, ui = nullptr;
	}
	bool Create(HWND owner)
	{
		if (FAILED(core->QueryInterface(IID_IAIMPServiceUI, ui.put_void()))) return false;
		com_ptr<FormEvents> ev;
		ev.copy_from(new FormEvents);
		ev->closing = [this] { runner.Stop(); PostStep(runner.wnd, [this] { Close(); }); return true; }; // not from inside its own event
		if (FAILED(ui->CreateForm(owner, 0, MakeStr(L"aimp_eslyric_search").get(), ev.get(), &form))) return false;
		const int w = 900, h = 560;
		MONITORINFO mi{ sizeof mi };
		GetMonitorInfoW(MonitorFromWindow(owner, MONITOR_DEFAULTTOPRIMARY), &mi);
		Place(form, (mi.rcWork.left + mi.rcWork.right - w) / 2, (mi.rcWork.top + mi.rcWork.bottom - h) / 2, w, h);
		form->SetPlacementConstraints({ 0, 0, 360, 640 });
		form->SetValueAsInt32(AIMPUI_FORM_PROPID_CLOSEBYESCAPE, 1);

		auto top = Make<IAIMPUIPanel>(form, IID_IAIMPUIPanel, L"top"), bottom = Make<IAIMPUIPanel>(form, IID_IAIMPUIPanel, L"bottom");
		for (auto p : { top.get(), bottom.get() }) p->SetValueAsInt32(AIMPUI_PANEL_PROPID_BORDERS, 0);
		Place(top.get(), 0, 0, w, 42, ualTop);
		Place(bottom.get(), 0, 0, w, 42, ualBottom);
		auto field = [&](const wchar_t* name, const wchar_t* text, int x, int wide) {
			auto l = Make<IAIMPUILabel>(top.get(), IID_IAIMPUILabel, wstring(name) + L"Label");
			Place(l.get(), x, 13, 46, 17);
			Text(l.get(), AIMPUI_LABEL_PROPID_TEXT, text);
			auto e = Make<IAIMPUIEdit>(top.get(), IID_IAIMPUIEdit, name);
			Place(e.get(), x + 48, 10, wide, 22);
			return e;
		};
		title = field(L"title", L"標題", 10, 300);
		artist = field(L"artist", L"演出者", 370, 230);
		Button(top.get(), L"search", L"搜尋", 660, 9, 80, 25, [this] { Search(); })->SetValueAsInt32(AIMPUI_BUTTON_PROPID_DEFAULT, 1); // Enter
		use = Button(bottom.get(), L"use", L"儲存並使用", 10, 9, 110, 25, [this] { Use(); });
		status = Make<IAIMPUILabel>(bottom.get(), IID_IAIMPUILabel, L"status");
		Place(status.get(), 132, 13, 740, 17);

		preview = Make<IAIMPUIMemo>(form, IID_IAIMPUIMemo, L"preview");
		Place(preview.get(), 0, 0, 340, 100, ualRight);
		preview->SetValueAsInt32(AIMPUI_BASEEDIT_PROPID_READONLY, 1);
		auto events = new ListEvents;
		events->focused = [this] { if (!choosing) touched = true; Show(); };
		events->chosen = [this] { Use(); };
		list = List(form, L"list", events, { { L"標題", 120 }, { L"演出者", 80 }, { L"專輯", 60 }, { L"來源", 60 }, { L"類型", 170 }, { L"符合度", 54 } });
		Place(list.get(), 0, 0, 500, 100, ualClient);
		return true;
	}
	void Open(const Song& s, HWND owner)
	{
		if (!form && !Create(owner)) return Close();
		song = s, saved = false;
		Text(title.get(), AIMPUI_BASEEDIT_PROPID_TEXT, s.title);
		Text(artist.get(), AIMPUI_BASEEDIT_PROPID_TEXT, s.artist);
		Text(form, AIMPUI_FORM_PROPID_CAPTION, L"搜尋歌詞 - " + (s.artist.empty() ? s.title : s.artist + L" - " + s.title));
		form->SetValueAsInt32(AIMPUI_CONTROL_PROPID_VISIBLE, 1);
		SetForegroundWindow(form->GetHandle());
		Search();
	}
	void Status(const wstring& s) { Text(status.get(), AIMPUI_LABEL_PROPID_TEXT, s); }

	void Search()
	{
		Song s = song; // the typed words are only for searching: the lyrics are saved under the song's own name
		s.title = Value(title.get()), s.artist = Value(artist.get());
		runner.Stop();
		hits.clear(), list->Clear(), touched = false;
		tagged = HasKana(s.title + s.artist);
		Show();
		if (s.title.empty()) return Status(L"請先輸入標題");
		Status(L"搜尋中…");
		runner.Start([this, s, o = options()](Finder& f, auto& post) {
			std::vector<Hit> all;
			for (int step = 0; step < 3 && !f.aborted(); step++) {
				std::vector<Candidate> found;
				try { step == 0 ? f.SearchNetEase(s, o, found) : step == 1 ? f.SearchLrcLib(s, o, found) : f.RunScripts(s, o, true, found); } catch (...) {}
				std::stable_sort(found.begin(), found.end(), [](auto& a, auto& b) { return a.accepted != b.accepted ? a.accepted : a.score > b.score; });
				const size_t first = all.size();
				for (auto& c : found) {
					if (std::any_of(all.begin(), all.end(), [&](auto& h) { return c.neteaseId.empty() ? h.c.text == c.text : h.c.neteaseId == c.neteaseId; })) continue;
					Hit h{ c };
					if (!c.text.empty()) h.Look();
					all.push_back(h);
				}
				post([this, add = std::vector<Hit>(all.begin() + first, all.end())] { Add(add); });
				for (size_t i = first; i < all.size() && !f.aborted(); i++) {
					if (all[i].loaded) continue;
					try { all[i].c.text = f.Fetch(all[i].c); } catch (...) {}
					all[i].Look();
					post([this, i, h = all[i]] { hits[i] = h; Rows(); });
				}
				post([this, step] { if (step == 2) Arrange(); Suggest(); if (step == 2) Status(hits.empty() ? L"找不到歌詞，可以改標題或演出者再搜尋" : L"搜尋完成，共 " + std::to_wstring(hits.size()) + L" 筆。雙擊可直接儲存並使用"); });
			}
		});
	}
	void Add(const std::vector<Hit>& add)
	{
		com_ptr<IAIMPUITreeListNode> root;
		if (FAILED(list->GetRootNode(IID_IAIMPUITreeListNode, root.put_void()))) return;
		choosing = true;
		for (auto& h : add) {
			com_ptr<IAIMPUITreeListNode> n;
			if (FAILED(root->Add(n.put()))) break;
			n->SetValueAsInt32(AIMPUI_TL_NODE_PROPID_TAG, (int)hits.size());
			wstring artists = h.c.artist;
			while (!artists.empty() && artists.back() == L'/') artists.pop_back();
			int col = 0;
			for (auto& v : { h.c.title, artists, h.c.album, !h.c.source.empty() ? h.c.source : wstring(h.c.neteaseId.empty() ? L"LRCLIB" : L"網易雲"), wstring(), std::to_wstring((int)(std::clamp(h.c.score, 0., 1.) * 100 + .5)) + L"%" }) n->SetValue(col++, MakeStr(v).get());
			hits.push_back(h);
		}
		choosing = false;
		Rows();
	}
	void Rows() // the kind of each result: known only after its text has arrived
	{
		com_ptr<IAIMPUITreeListNode> root;
		if (FAILED(list->GetRootNode(IID_IAIMPUITreeListNode, root.put_void()))) return;
		const bool jp = IsJapanese(hits, tagged);
		for (int i = 0; i < (int)hits.size(); i++) {
			com_ptr<IAIMPUITreeListNode> n;
			if (SUCCEEDED(root->Get(i, IID_IAIMPUITreeListNode, n.put_void()))) n->SetValue(4, MakeStr(hits[i].Kind(jp)).get());
		}
		Show();
	}
	void Arrange() // the kinds of the user's own order go to the top, once all of them are known
	{
		const auto order = options().order;
		const bool jp = IsJapanese(hits, tagged);
		const auto h = Focused();
		const ptrdiff_t old = h ? h - hits.data() : -1;
		std::vector<std::pair<int, ptrdiff_t>> places; // the higher the better, old position
		for (auto& x : hits) places.push_back({ x.c.accepted ? std::max(3, x.Worth(jp, IsClose(hits, x), order)) : 3, &x - hits.data() });
		std::stable_sort(places.begin(), places.end(), [](auto& a, auto& b) { return a.first > b.first; });
		if (places.empty() || places[0].first == 3) return;
		std::vector<Hit> sorted;
		int focus = -1;
		for (auto& [worth, i] : places) {
			if (i == old) focus = (int)sorted.size();
			sorted.push_back(hits[i]);
		}
		choosing = true;
		list->Clear(), hits.clear(), Add(sorted);
		choosing = true;
		if (auto n = Node(list.get(), focus)) list->SetFocused(n.get());
		choosing = false;
		Show();
	}
	void Suggest()
	{
		com_ptr<IAIMPUITreeListNode> root, n;
		int best = BestHit(hits, IsJapanese(hits, tagged), options().order);
		if (touched || best < 0 || FAILED(list->GetRootNode(IID_IAIMPUITreeListNode, root.put_void())) || FAILED(root->Get(best, IID_IAIMPUITreeListNode, n.put_void()))) return;
		choosing = true;
		list->SetFocused(n.get());
		choosing = false;
		Show();
	}
	const Hit* Focused()
	{
		com_ptr<IAIMPUITreeListNode> n;
		int i = -1;
		if (!list || FAILED(list->GetFocused(IID_IAIMPUITreeListNode, n.put_void())) || !n || FAILED(n->GetValueAsInt32(AIMPUI_TL_NODE_PROPID_TAG, &i))) return nullptr;
		return i >= 0 && i < (int)hits.size() ? &hits[i] : nullptr;
	}
	wstring previewed;
	void Show()
	{
		if (!preview) return;
		auto h = Focused();
		wstring t;
		if (h && h->synced) {
			for (auto& [ms, rows] : shown(h->c.text))
				for (size_t i = 0; i < rows.size(); i++) {
					wchar_t at[16];
					swprintf_s(at, L"%02d:%02d  ", ms / 60000, ms / 1000 % 60);
					t += (i ? L"            " : at) + rows[i].text + L"\r\n";
				}
		} else if (h) t = h->loaded ? h->c.text.empty() ? L"（這筆沒有歌詞）" : std::regex_replace(h->c.text, std::wregex(L"\r?\n"), L"\r\n") : L"載入中…";
		if (t != previewed) Text(preview.get(), AIMPUI_BASEEDIT_PROPID_TEXT, previewed = t); // keeps the scroll position while other results come in
		use->SetValueAsInt32(AIMPUI_CONTROL_PROPID_ENABLED, h && h->synced);
	}
	void Use()
	{
		auto h = Focused();
		if (!h || !h->synced) return;
		wstring place = save(song, h->c.text, !saved); // only what was there before this window is worth a backup
		saved |= !place.empty();
		Status(place.empty() ? L"儲存失敗，請確認歌詞資料夾可以寫入" : L"已儲存到：" + place);
	}
};

// The text of one song's lyrics, times included, to be changed by hand.
struct EditForm : FormBuilder {
	HWND wnd = nullptr; // runs posted steps
	Song song;
	wstring before; // what the memo held when it was opened or last saved
	bool crlf = false, saved = false;
	com_ptr<IAIMPUIMemo> memo;
	com_ptr<IAIMPUILabel> status;
	std::function<wstring(Song&, const wstring&, bool backup)> save; // returns the place, empty = failed

	void Close()
	{
		memo = nullptr, status = nullptr;
		if (form) form->Release(FALSE);
		form = nullptr, ui = nullptr;
	}
	bool Save()
	{
		wstring shown = Value(memo.get()), t = shown;
		std::erase(t, L'\r');
		if (!IsSynced(t) && MessageBoxW(form->GetHandle(), L"有時間標記的歌詞不到 5 行。這樣的歌詞下次播放時不會被採用，還可能被自動搜尋的結果取代。\n\n仍要儲存嗎？", L"編輯歌詞", MB_ICONWARNING | MB_OKCANCEL) != IDOK) return false;
		if (crlf) t = std::regex_replace(t, std::wregex(L"\n"), L"\r\n");
		wstring place = save(song, t, !saved); // only what was there before this window is worth a backup
		Text(status.get(), AIMPUI_LABEL_PROPID_TEXT, place.empty() ? L"儲存失敗，請確認歌詞資料夾可以寫入" : L"已儲存到：" + place);
		if (place.empty()) return false;
		before = shown, saved = true;
		return true;
	}
	// False: the user goes on editing.
	bool Leave(UINT buttons = MB_YESNOCANCEL)
	{
		if (!form || Value(memo.get()) == before) return true;
		int answer = MessageBoxW(form->GetHandle(), (L"「" + song.title + L"」的歌詞有修改還沒儲存，要儲存嗎？").c_str(), L"編輯歌詞", MB_ICONQUESTION | buttons);
		return answer == IDNO || (answer == IDYES && Save());
	}
	void Open(const Song& s, const wstring& text, HWND owner)
	{
		if (form && s.path == song.path) return (void)SetForegroundWindow(form->GetHandle());
		if (!Leave()) return;
		Close();
		if (FAILED(core->QueryInterface(IID_IAIMPServiceUI, ui.put_void()))) return;
		com_ptr<FormEvents> ev;
		ev.copy_from(new FormEvents);
		ev->closing = [this] {
			if (!Leave()) return false;
			PostStep(wnd, [this] { Close(); }); // not from inside its own event
			return true;
		};
		if (FAILED(ui->CreateForm(owner, 0, MakeStr(L"aimp_eslyric_edit").get(), ev.get(), &form))) return;
		const int w = 620, h = 620;
		MONITORINFO mi{ sizeof mi };
		GetMonitorInfoW(MonitorFromWindow(owner, MONITOR_DEFAULTTOPRIMARY), &mi);
		Place(form, (mi.rcWork.left + mi.rcWork.right - w) / 2, (mi.rcWork.top + mi.rcWork.bottom - h) / 2, w, h);
		form->SetPlacementConstraints({ 0, 0, 300, 400 });
		Text(form, AIMPUI_FORM_PROPID_CAPTION, L"編輯歌詞 - " + (s.artist.empty() ? s.title : s.artist + L" - " + s.title));
		auto bottom = Make<IAIMPUIPanel>(form, IID_IAIMPUIPanel, L"bottom");
		bottom->SetValueAsInt32(AIMPUI_PANEL_PROPID_BORDERS, 0);
		Place(bottom.get(), 0, 0, w, 42, ualBottom);
		Button(bottom.get(), L"save", L"儲存", 10, 9, 80, 25, [this] { Save(); });
		status = Label(bottom.get(), L"status", L"格式：[分:秒.毫秒]歌詞；翻譯用同樣的時間另起一行", 102, 13, w - 120);
		memo = Make<IAIMPUIMemo>(form, IID_IAIMPUIMemo, L"text");
		Place(memo.get(), 0, 0, w, 100, ualClient);
		song = s, saved = false, crlf = text.find(L"\r\n") != wstring::npos;
		Text(memo.get(), AIMPUI_BASEEDIT_PROPID_TEXT, std::regex_replace(text, std::wregex(L"\r?\n"), L"\r\n"));
		before = Value(memo.get());
		form->SetValueAsInt32(AIMPUI_CONTROL_PROPID_VISIBLE, 1);
		SetForegroundWindow(form->GetHandle());
	}
};
