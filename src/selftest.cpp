// selftest            -> asserts
// selftest songs.tsv  -> looks up title<TAB>artist<TAB>ms<TAB>path lines online and prints the pick (saves nothing)
#undef NDEBUG
#include "lyrics.h"
#include <cassert>
#include <cstdio>
#include <mutex>
#include <thread>

int wmain(int argc, wchar_t** argv)
{
	winrt::init_apartment();
	auto l = ParseLrc(L"[ti:x]\r\n[offset:500]\n[00:01.50][01:02.003] hi <00:01.60>there\n[00:01.5]翻譯\n[00:09]\nplain");
	std::vector<std::pair<int, int>> words{ { 3, 1100 } };
	assert(l.size() == 3 && l[1000].size() == 2 && l[1000][0].text == L"hi there" && l[1000][0].words == words && l[1000][1].text == L"翻譯" && l.count(61503) && l[8500].empty());
	auto kara = ParseLrc(L"[00:01.00]\u3053[00:01.50]\u306E[00:02.00]\n[00:03.00][00:05.00]x");
	assert(kara.size() == 3 && kara[1000][0].text == L"\u3053\u306E" && kara[1000][0].words.size() == 2 && kara[1000][0].words[0] == std::pair(1, 1500) && kara[5000][0].text == L"x");
	wstring sh = L"[ti:x]\r\n[00:10.00]a\n[00:12.00]b";
	assert(ParseLrc(Shift(sh, 500)).begin()->first == 9500 && ParseLrc(Shift(Shift(sh, -1000), -500)).begin()->first == 11500 && Shift(Shift(sh, 1000), -1000) == sh);
	assert(ParseLrc(Shift(L"[ti:x]\n[offset: +300]\n[00:10.00]a", 500)).begin()->first == 9200);
	{
		namespace f2 = std::filesystem;
		f2::path d = f2::temp_directory_path() / (L"eslyric_bak" + std::to_wstring(GetCurrentProcessId())), p = d / L"x.lrc";
		assert(Backup(p, "") && !f2::exists(d)); // nothing there, nothing to keep
		assert(Backup(p, "one") && Backup(p, "two") && Backup(p, "one") && Backup(p, "two"));
		assert(ReadBytes(d / L"x.lrc.bak") == "one" && ReadBytes(d / L"x.lrc.bak2") == "two" && !f2::exists(d / L"x.lrc.bak3"));
		f2::remove_all(d);
	}
	{
		auto hit = [](const wchar_t* a, const wchar_t* b, double score) {
			Hit h;
			for (int i = 1; i < 7; i++) for (auto t : { a, b }) if (t) h.c.text += L"[00:0" + std::to_wstring(i) + L"]" + t + L"\n";
			h.c.score = score, h.c.accepted = true, h.Look();
			return h;
		};
		auto en = hit(L"love", L"愛情", .9), en1 = hit(L"love", nullptr, .95), other = hit(L"こい", L"愛情", .6), ja = hit(L"こい", nullptr, .9);
		assert(!IsJapanese({ en, other }, false) && en.Kind(false) == L"原文＋中譯" && BestHit({ en1, en }, false) == 1); // a far result says nothing about the song
		assert(IsJapanese({ en1, ja }, false) && en1.Kind(true) == L"羅馬字／僅翻譯" && BestHit({ en1, ja }, true) == 1);
		auto word = hit(L"a<00:07>b", L"愛情", .9), last = hit(L"ab<00:07>", L"愛情", .9);
		assert(word.Kind(false) == L"強化歌詞（原文＋中譯）" && last.Kind(false) == L"原文＋中譯"); // a time at the end of a line says nothing about its words
		assert(word.Is(kWords, false) && word.Is(kWordsPair, false) && word.Is(kPairOfTexts, false) && !word.Is(kWordsOriginal, false) && !last.Is(kWords, false) && en1.Is(kOriginal, false) && en1.Is(kRomaji, true));
		auto farWord = hit(L"a<00:07>b", nullptr, .7), nearWord = hit(L"a<00:07>b", nullptr, .85);
		assert(BestHit({ en, nearWord }, false, { kWords }) == 1 && BestHit({ en, farWord }, false, { kWords }) == 0); // another version is not wanted for being of the right kind
		assert(BestHit({ en, nearWord, en1 }, false, { kRomaji, kOriginal }) == 1 && BestHit({ en1, en }, false, { kWords }) == BestHit({ en1, en }, false)); // the first of a kind; none found = the usual choice
		assert(BestHit({ ja, other }, true) == 0 && BestHit({}, true) == -1); // a translation does not make up for being another version
	}
	auto near_ = [](float a, float b) { return fabsf(a - b) < .002f; };
	assert(near_(Bezier(L"0.25, 0.1, 0.25, 1", .5f), .8024f) && near_(Bezier(L"0,0,1,1", .3f), .3f) && near_(Bezier(L"(.42，0，.58，1)", .5f), .5f)); // values of CSS ease, linear, ease-in-out
	assert(Bezier(L".3, 1.6, .6, 1", .5f) > 1 && Bezier(L"5,0,9,1", 1) == 1 && Bezier(L"x", 0) == 0 && Bezier(L"1, 2", .4f) == Bezier(L"0.4, 0, 0.2, 1", .4f));
	assert(!IsSynced(L"just\nplain\ntext\nno\ntimes\nhere"));
	auto ok = [](Song s, Candidate c, int ms) { Score(s, c, ms); return c.accepted; };
	Song s{ L"", L"愛言葉Ⅳ", L"DECO*27;初音ミク", L"", 200000 };
	assert(ok(s, { L"愛言葉IV (feat. 初音ミク)", L"DECO27/初音未来/" }, 201000));
	assert(!ok(s, { L"ヴァンパイア", L"DECO*27/" }, 200000));       // same artist, other song
	assert(!ok(s, { L"愛言葉Ⅳ", L"someone else/" }, 230000));      // other artist and length
	assert(!ok({ L"", L"Thunder", L"Imagine Dragons", L"", 187000 }, { L"Thunder", L"AC/DC" }, 292000));
	assert(ok({ L"", L"カゲロウデイズ", L"じん;初音ミク", L"", 252000 }, { L"カゲロウ・デイズ", L"じん/" }, 234000)); // kana-only title, longer MV
	assert(!ok({ L"", L"HIGHER", L"八木禎治;IA", L"", 200000 }, { L"Higher", L"斑比Bambii/" }, 200500));
	assert(ok({ L"", L"GO! GO! MANIAC", L"放學後TEA TIME", L"", 200000 }, { L"GO! GO! MANIAC", L"放課後ティータイム/" }, 200500));
	{ // processing rules: in order, karaoke positions follow the text
		auto run = [](const wchar_t* t, std::vector<Rule> r, bool refOnly = false) { return Process(ParseLrc(t), r, refOnly); };
		auto p = run(L"[00:01]作词 : x\n[00:02]会う\n[00:02]国会\n[00:03]\n[00:04]\n[00:05]国\n", { { true, aDelRegex, L"", L"[broken" }, { true, aDelRegex, L"", L".*(?:作[词詞]).*" }, { true, aMergeBlank }, { true, aTraditional } });
		assert(p.size() == 3 && !p.count(1000) && p[2000][0].text == L"会う" && p[2000][1].text == L"國會" && p.count(3000) && !p.count(4000) && p[5000][0].text == L"国");
		assert(run(L"[00:01]国\n[00:02]", { { true, aDropBlank }, { true, aTraditional } }, true).at(1000)[0].text == L"國" && run(L"[00:01]国", { { false, aTraditional } }).at(1000)[0].text == L"国");
		auto one = [&](const wchar_t* t, int action, const wchar_t* a = L"", const wchar_t* b = L"") { auto r = run((L"[00:01]" + wstring(t)).c_str(), { { true, action, L"", a, b } }); return r.empty() ? L"-" : r[1000][0].text; };
		assert(one(L"a.b(c)", aDelChars, L".()") == L"abc" && one(L"a.b", aDelText, L".") == L"ab" && one(L"a (x) b (y)", aDelWild, L" (*)") == L"a b" && one(L"作词:x", aDelWild, L"作?*") == L"-" && one(L"ab", aDelText) == L"ab");
		assert(one(L"a-b_c", aSetChars, L"-_", L"$&") == L"a$&b$&c" && one(L"x+x", aSetText, L"x+", L"y") == L"yx" && one(L"John Doe", aSetRegex, L"(\\w+) (\\w+)", L"$2 $1") == L"Doe John");
		assert(run(L"[00:01]♪ a", { { true, aDelText, L"", L"♪" }, { true, aTrim } })[1000][0].text == L"a" && run(L"[00:01]♪ a", { { true, aTrim }, { true, aDelText, L"", L"♪" } })[1000][0].text == L" a");
		auto k = run(L"[00:01]ab<00:02>cd<00:03>ef<00:04>", { { true, aSetText, L"", L"bc", L"XYZ" }, { true, aDelText, L"", L"a" } })[1000][0];
		assert(k.text == L"XYZdef" && k.words == (std::vector<std::pair<int, int>>{ { 0, 2000 }, { 4, 3000 }, { 6, 4000 } }));
		std::vector<Rule> all{ { true, aSetRegex, L"n", L"a|b ", L" " }, { false, aDropBlank } };
		assert(ParseRules(RulesText(all)) == all && ParseRules(L"").empty() && ParseRules(L"x\n1\x1f" L"99\x1f").empty());
	}
	auto g = ParseGradient(L"#80FFFF #0000FF @45");
	assert(g.colors.size() == 2 && g.colors[0] == 0x80FFFF && g.angle == 45 && ParseGradient(GradientText(g)).colors == g.colors && ColorAt(g, .5f) == 0x4080FF && ColorAt(g, 1) == 0xFF);
	assert(ParseGradient(L"8454143").colors == std::vector<int>{ 0x80FFFF } && ParseGradient(L"").colors.size() == 1);
	assert(Convert(L"后来头发", true) == L"後來頭髮" && Convert(L"皇后", true) == L"皇后" && Convert(L"後來", false) == L"后来");
	Options o{ L"C:\\L", L"%album%/%filename% %x%" };
	Song f{ L"D:\\m\\a.b.mp3", L"t", L"r", L"", 0, L"%title%" };
	assert(SavePath(f, o) == L"C:\\L\\%title%_a.b %x%.lrc");
	o.besideSong = true;
	assert(SavePath(f, o) == L"D:\\m\\a.b.lrc");
	f.embedded = L"[00:01]a\n[00:02]b\n[00:03]c\n[00:04]d\n[00:05]e";
	o.besideSong = false, o.toTag = true;
	assert(FindLocal(f, o) == f.embedded);
	o.tags = false, o.files = false;
	assert(FindLocal(f, o).empty());
	{ // language preference
		auto lrc = [](std::initializer_list<const wchar_t*> rows) {
			wstring t;
			for (int i = 0; i < 6; i++) for (auto r : rows) t += L"[00:0" + std::to_wstring(i) + L"]" + r + L"\n";
			return t;
		};
		auto both = lrc({ L"君を待つ", L"等待着你" }), kana = lrc({ L"君を待つ" }), roma = lrc({ L"kimi o matsu" }), roma2 = lrc({ L"kimi o matsu", L"等待着你" });
		assert(LangRank(both, false) == 3 && LangRank(kana, false) == 2 && LangRank(roma, true) == 1 && LangRank(roma2, true) == 1);
		assert(LangRank(lrc({ L"我等你" }), false) == 3 && LangRank(roma, false) == 2 && LangRank(L"[00:01]作词 : a\n" + roma, false) == 2);
		Finder fd([] { return false; });
		auto top = [&](std::vector<Candidate> v, std::vector<int> order = {}, bool* done = nullptr) {
			for (auto& c : v) c.accepted = true;
			bool best = fd.Rank({ L"", L"Title", L"X" }, v, order);
			if (done) *done = best;
			return v[0].source;
		};
		bool done;
		std::vector<Candidate> three{ { L"", L"", L"", both, 1, true, L"b" }, { L"", L"", L"", kana, .95, true, L"k" }, { L"", L"", L"", L"[00:01]君<00:02>を\n" + kana, .95, true, L"w" } };
		assert(top(three, {}, &done) == L"b" && done && top(three, { kWords }, &done) == L"w" && done && top(three, { kChinese, kOriginal }, &done) == L"k" && !done); // not done: the first kind may still turn up elsewhere
		assert(top({ three[0], three[1] }, { kWords }, &done) == L"b" && !done);
		assert(top({ { L"", L"", L"", roma, 1, true, L"r" }, { L"", L"", L"", kana, .8, true, L"k" }, { L"", L"", L"", both, .95, true, L"b" } }) == L"b");
		assert(top({ { L"", L"", L"", roma, 1, true, L"r" }, { L"", L"", L"", kana, .8, true, L"k" } }) == L"k");
		assert(top({ { L"", L"", L"", kana, 1, true, L"k" }, { L"", L"", L"", both, .7, true, L"far" } }) == L"k");
		assert(top({ { L"", L"", L"", kana, 1, true, L"k" }, { L"", L"", L"7", kana, .95, true, L"163" } }) == L"163");
	}
	assert(Widen("\xEF\xBB\xBF\xE6\xAD\x8C") == L"歌" && Widen("\xE6\xAD\x8C") == L"歌" && Widen(std::string("\xFF\xFE\x4C\x6B", 4)) == L"歌");
	{ // script engine: API, module import, parser, errors
		namespace f2 = std::filesystem;
		auto root = f2::temp_directory_path() / (L"eslyric_selftest" + std::to_wstring(GetCurrentProcessId()));
		f2::remove_all(root);
		for (auto d : { L"searcher", L"parser", L"lib/m" }) f2::create_directories(root / d);
		auto put = [&](const char* n, const char* t) { std::ofstream(root / n, std::ios::binary) << t; };
		put("lib/m/a.js", "import {two} from './b.js'; export default n => n * two;");
		put("lib/m/b.js", "export const two = 2;");
		put("lib/g.js", "var fromLib = 'lib';");
		put("parser/p.js", "export function getConfig(c) { c.fileType = 'tst'; } export function parseLyric(c) { c.lyricText = arrayBufferToString(zlib.uncompress(c.lyricData)); }");
		put("searcher/s.js", "\xEF\xBB\xBFimport dbl from 'm/a.js'; evalLib('g.js'); export function getConfig(c) { c.name = 'n'; }\n"
			"export function getLyrics(meta, man) { const l = man.createLyric(); const x = mxml.loadString('<a><s id=\"1\"><n><![CDATA[&k]]></n></s><s id=\"2\" v=\"x&amp;y\"/></a>').findElement('s');\n"
			"l.title = [meta.title, meta.duration, dbl(21), fromLib, x.length, x[1].getAttr('v'), x.findElement('n').getFirstChild().getCDATA(), atob(btoa('夜é')), man.getSvcData('t')].join('|'); man.setSvcData('t', 'T');\n"
			"let b; request({url: 'u', method: 'post', headers: {A: 'b'}, body: [104, 105], raw: true}, (e, r, body) => { b = r.statusCode + r.headers.x + body[0]; }); l.artist = b;\n"
			"l.lyricData = new Uint8Array([120,156,75,76,74,132,3,0,29,165,4,142]).buffer; l.fileType = 'TST'; man.addLyric(l); Promise.resolve().then(() => { l.title = 'late'; man.addLyric(l); }); }");
		put("searcher/loop.js", "export function getLyrics() { for (;;); }");
		put("searcher/deep.js", "export function getLyrics() { const f = () => f() + 1; f(); }");
		std::vector<wstring> got;
		ScriptEnv e;
		e.root = root, e.title = L"T", e.seconds = 1.5, e.decode = Widen;
		ULONGLONG until = GetTickCount64() + 3000;
		e.stop = [&] { return GetTickCount64() > until; };
		e.http = [](auto& m, auto& u, auto& h, auto& b, int) { assert(m == L"POST" && u == L"u" && h.size() == 1 && h[0].second == L"b" && b == "hi"); return HttpReply{ 200, "\x07", { { L"X", L"y" } } }; };
		e.add = [&](auto& t, auto& a, auto& l) { got.push_back(t + L"/" + a + L"/" + l); };
		for (int i = 0; i < 2; i++) e.file = root / L"searcher/s.js", ScriptRun(e).Run();
		assert(got.size() == 4 && got[0] == L"T|1.5|42|lib|2|x&y|&k|夜é|/200y7/abaaaaaaaaaa" && got[1].starts_with(L"late/") && got[2].find(L"夜é|T/") != wstring::npos);
		e.file = root / L"searcher/deep.js", ScriptRun(e).Run();
		assert(ReadText(root / L"log.txt").find(L"RangeError") != wstring::npos);
		until = GetTickCount64() + 200, e.file = root / L"searcher/loop.js", ScriptRun(e).Run(); // has to come back
		const uint8_t bad[] = { 120, 156, 255, 255, 1, 2, 3 };
		assert(Inflate(bad, 7).empty());
		f2::remove_all(root);
	}
	puts("asserts ok");
	if (argc < 2) return 0;

	wstring all = ReadText(argv[1]);
	std::vector<Song> songs;
	std::wistringstream in(all);
	for (wstring row; std::getline(in, row);) {
		std::wistringstream r(row);
		Song x; wstring ms;
		std::getline(r, x.title, L'\t'), std::getline(r, x.artist, L'\t'), std::getline(r, ms, L'\t'), std::getline(r, x.path, L'\t');
		x.ms = _wtoi(ms.c_str());
		songs.push_back(x);
	}
	std::mutex m;
	size_t next = 0, local = 0, online = 0;
	std::vector<std::thread> pool;
	for (int i = 0; i < 4; i++) pool.emplace_back([&] {
		winrt::init_apartment();
		Options o;
		if (argc > 2) o.scripts = argv[2];
		if (argc > 4) o.order = { _wtoi(argv[4]) }; // the kind to look for first
		if (argc > 3 && !wcscmp(argv[3], L"-online")) o.files = o.tags = false, o.scriptsOff = L"netease.js\nlrclib.js\nmusixmatch.js";
		else if (argc > 3) { // this script alone
			o.netease = o.lrclib = o.files = o.tags = false;
			for (auto& p : Finder::Scripts(o)) if (p.stem() != argv[3]) o.scriptsOff += p.filename().wstring() + L"\n";
		}
		Finder f([] { return false; });
		for (;;) {
			Song x;
			{ std::lock_guard g(m); if (next == songs.size()) return; x = songs[next++]; }
			Candidate c; int idx = 0;
			auto began = GetTickCount64();
			wstring t = FindLocal(x, o), src = L"local";
			if (t.empty()) t = f.Find(x, o, idx, false, L"", &c), src = !c.source.empty() ? c.source : c.neteaseId.empty() ? L"lrclib" : L"163";
			std::lock_guard g(m);
			(t.empty() ? next : src == L"local" ? local : online) += t.empty() ? 0 : 1;
			puts(winrt::to_string((t.empty() ? L"MISS   " : src + L"  ") + x.title + L" | " + x.artist + L"  =>  " + c.title + L" | " + c.artist + L"  " + std::to_wstring(c.score).substr(0, 4) + [&] { Hit h{ c }; h.c.text = t, h.Look(); return L"  " + h.Kind(HasKana(x.title + x.artist + t)); }() + L"  rank " + std::to_wstring(t.empty() ? 0 : LangRank(t, HasKana(x.title + x.artist + t))) + L"  " + std::to_wstring((GetTickCount64() - began) / 100) + L"ds").c_str());
		}
	});
	for (auto& t : pool) t.join();
	printf("total %zu local %zu online %zu\n", songs.size(), local, online);
}
