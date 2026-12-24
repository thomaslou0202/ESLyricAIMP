// Lyric parsing, matching, local lookup and online search. No AIMP or window code, so selftest.cpp can use it alone.
#pragma once
#include <windows.h>
#include <shlobj.h>
#include <unknwn.h>
#include <icu.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Web.Http.h>
#include <winrt/Windows.Web.Http.Headers.h>
#include <winrt/Windows.Web.Http.Filters.h>
#include <winrt/Windows.Storage.Streams.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <regex>
#include <sstream>
#include <thread>
#include <string>
#include <vector>
#include "scripts.h"

namespace fs = std::filesystem;
using std::wstring;
using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Foundation::Uri;
struct Row { wstring text; std::vector<std::pair<int, int>> words; }; // words: character index -> ms, enhanced LRC only
using Lines = std::map<int, std::vector<Row>>; // start ms -> original line, then translation

struct Song { wstring path, title, artist, embedded; int ms = 0; wstring album; bool operator==(const Song&) const = default; };
struct Options { // the lookup half of the settings page
	wstring dir, name = L"%artist% - %title%"; // empty dir = Documents\Lyrics
	bool online = true, localFirst = true, files = true, tags = true, netease = true, lrclib = true, subdirs = false, autoSave = true, besideSong = false, toTag = false, utf16 = false;
	int minScore = 60;
	fs::path scripts; // folder with searcher/, parser/ and lib/; empty = none
	wstring scriptsOff; // file names, one per line
	std::vector<int> order; // LyricKind, the most wanted first; empty = the built-in choice
	bool operator==(const Options&) const = default;
};
struct Candidate { wstring title, artist, neteaseId, text; double score = 0; bool accepted = false; wstring source; int rank = 0; wstring album; };

// ---------- LRC ----------
inline Lines ParseLrc(const wstring& text)
{
	static const std::wregex stamp(LR"(^\s*\[(\d+):(\d+)(?:[.:](\d+))?\])"), offs(LR"(^\s*\[offset:\s*([+-]?\d+)\s*\])", std::regex::icase), word(LR"([<\[](\d+):(\d+)(?:[.:](\d+))?[>\]])"); // word times: <..>, or [..] in older karaoke files
	Lines out;
	int offset = 0;
	std::wsmatch m;
	auto ms = [&] { return (_wtoi(m[1].str().c_str()) * 60 + _wtoi(m[2].str().c_str())) * 1000 + _wtoi((m[3].str() + L"000").substr(0, 3).c_str()); };
	for (size_t p = 0; p < text.size();) {
		size_t e = std::min(text.find_first_of(L"\r\n", p), text.size());
		wstring line = text.substr(p, e - p);
		p = e + 1;
		if (std::regex_search(line, m, offs)) { offset = _wtoi(m[1].str().c_str()); continue; }
		std::vector<int> times;
		while (std::regex_search(line, m, stamp)) {
			times.push_back(ms());
			line = m.suffix();
		}
		Row row;
		while (std::regex_search(line, m, word)) {
			row.text += m.prefix();
			row.words.push_back({ (int)row.text.size(), ms() - offset });
			line = m.suffix();
		}
		row.text += line;
		size_t a = row.text.find_first_not_of(L" \t\u3000"), b = row.text.find_last_not_of(L" \t\u3000");
		row.text = a == wstring::npos ? L"" : row.text.substr(a, b - a + 1);
		for (auto& w : row.words) w.first = std::clamp(w.first - (int)(a == wstring::npos ? 0 : a), 0, (int)row.text.size());
		for (int t : times) {
			auto& v = out[std::max(0, t - offset)];
			if (!row.text.empty()) v.push_back(row);
		}
	}
	return out;
}
// Moves all lines `ms` earlier (negative: later) through the LRC offset tag, so the original times stay in the file.
inline wstring Shift(const wstring& text, int ms)
{
	static const std::wregex tag(LR"(\[offset:\s*([+-]?\d+)\s*\][ \t]*\r?\n?)", std::regex::icase);
	std::wsmatch m;
	wstring rest = text;
	if (std::regex_search(text, m, tag)) ms += _wtoi(m[1].str().c_str()), rest = m.prefix().str() + m.suffix().str();
	return ms ? L"[offset:" + std::to_wstring(ms) + L"]\n" + rest : rest;
}
inline bool IsSynced(const wstring& text) { return ParseLrc(text).size() >= 5; }

// ---------- language preference ----------
inline bool HasKana(const wstring& s) { return std::any_of(s.begin(), s.end(), [](wchar_t c) { return c >= 0x3041 && c <= 0x30FA; }); }
inline bool HasHan(const wstring& s) { return std::any_of(s.begin(), s.end(), [](wchar_t c) { return c >= 0x4E00 && c <= 0x9FFF; }); }
// 3 = original with a Chinese translation (or a Chinese song), 2 = original only, 1 = romaji or a bare translation of a Japanese song.
// Counted by share, because credits like "作词" show up in any language.
inline int LangRank(const wstring& text, bool japanese)
{
	int lines = 0, kana = 0, han = 0, translated = 0;
	for (auto& [t, rows] : ParseLrc(text)) {
		if (rows.empty()) continue;
		lines++;
		if (HasKana(rows[0].text)) kana++;
		else if (HasHan(rows[0].text)) han++;
		translated += std::any_of(rows.begin() + 1, rows.end(), [](auto& r) { return HasHan(r.text) && !HasKana(r.text); });
	}
	auto most = [&](int n) { return n * 5 >= lines; };
	if (!lines) return 0;
	if (most(kana)) return most(translated) ? 3 : 2;
	if (japanese) return 1;
	return most(han) || most(translated) ? 3 : 2;
}

// ---------- display processing ----------
// One pattern per line; a pattern being typed wrong only disables itself.
inline bool AnyMatch(const wstring& patterns, std::initializer_list<const wstring*> texts)
{
	std::wistringstream in(patterns);
	for (wstring p; std::getline(in, p);) {
		if (!p.empty() && p.back() == L'\r') p.pop_back();
		if (p.empty()) continue;
		try {
			std::wregex re(p, std::regex::icase);
			for (auto t : texts) if (std::regex_search(*t, re)) return true;
		} catch (const std::regex_error&) {}
	}
	return false;
}
// ICU converts by phrase (后来 -> 後來, 皇后 stays), LCMapString only by character. Needs Windows 10 1903. UI thread only.
inline wstring Convert(const wstring& s, bool traditional)
{
	static UTransliterator* open[2];
	auto& t = open[traditional];
	UErrorCode e = U_ZERO_ERROR;
	if (!t) t = utrans_openU(traditional ? u"Hans-Hant" : u"Hant-Hans", -1, UTRANS_FORWARD, nullptr, -1, nullptr, &e);
	wstring b = s;
	b.resize(s.size() * 2 + 16);
	int32_t len = (int32_t)s.size(), limit = len;
	if (t) utrans_transUChars(t, (UChar*)b.data(), &len, (int32_t)b.size(), 0, &limit, &e);
	return !t || U_FAILURE(e) ? s : b.substr(0, len);
}
// The rules of the 歌詞處理 page, run from top to bottom. The numbers are saved: add new actions at the end.
enum Action { aSimplified, aTraditional, aDropBlank, aMergeBlank, aTrim, aDelChars, aDelText, aDelWild, aDelRegex, aSetChars, aSetText, aSetRegex, aCount };
struct Rule {
	bool on = true;
	int action = aTraditional;
	wstring name, a, b;
	bool TakesA() const { return action >= aDelChars; }
	bool TakesB() const { return action >= aSetChars; }
	bool operator==(const Rule&) const = default;
};
// One rule per line, every field closed by 0x1F, so that spaces at the end of a field survive the ini file.
inline std::vector<Rule> ParseRules(const wstring& s, int count = aCount)
{
	std::vector<Rule> out;
	std::wistringstream in(s);
	for (wstring line; std::getline(in, line);) {
		std::wistringstream row(line);
		wstring on, action;
		Rule r;
		std::getline(row, on, L'\x1f'), std::getline(row, action, L'\x1f'), std::getline(row, r.name, L'\x1f'), std::getline(row, r.a, L'\x1f'), std::getline(row, r.b, L'\x1f');
		r.on = on == L"1", r.action = _wtoi(action.c_str());
		if (!action.empty() && r.action >= 0 && r.action < count) out.push_back(r);
	}
	return out;
}
inline wstring RulesText(const std::vector<Rule>& rules)
{
	wstring s;
	for (auto& r : rules) s += (r.on ? L"1\x1f" : L"0\x1f") + std::to_wstring(r.action) + L"\x1f" + r.name + L"\x1f" + r.a + L"\x1f" + r.b + L"\x1f\n";
	return s;
}
inline std::wregex Pattern(const Rule& r)
{
	wstring p;
	const bool chars = r.action == aDelChars || r.action == aSetChars, wild = r.action == aDelWild;
	if (r.action == aTrim) p = L"^\\s+";
	else if (r.action == aDelRegex || r.action == aSetRegex) p = r.a;
	else
		for (size_t i = 0; i < r.a.size(); i++) {
			wchar_t c = r.a[i];
			if (chars && i) p += L'|';
			if (wild && c == L'*') { p += i + 1 < r.a.size() ? L".*?" : L".*"; continue; } // shortest match, so "(*)" takes one pair of brackets
			if (wild && c == L'?') { p += L'.'; continue; }
			if (wcschr(L"\\^$.|?*+()[]{}", c)) p += L'\\';
			p += c;
		}
	return std::wregex(p, r.action == aDelWild || r.action == aDelRegex || r.action == aSetRegex ? std::regex::icase | std::regex::ECMAScript : std::regex::ECMAScript);
}
// Replaces every match and moves the karaoke word positions along.
inline void Edit(Row& row, const std::wregex& re, const wstring& with)
{
	wstring out;
	int done = 0;
	size_t w = 0;
	auto words = [&](int upTo, bool kept) { for (; w < row.words.size() && row.words[w].first < upTo; w++) row.words[w].first = (int)out.size() + (kept ? row.words[w].first - done : 0); };
	for (std::wsregex_iterator i(row.text.begin(), row.text.end(), re), end; i != end; ++i) {
		int at = (int)i->position();
		words(at, true);
		out.append(row.text, done, at - done);
		done = at;
		words(at + (int)i->length(), false); // a word that began in the replaced part begins with the replacement
		out += i->format(with);
		done = at + (int)i->length();
	}
	words(INT_MAX, true);
	row.text = out.append(row.text, done);
}
inline Lines Process(Lines in, const std::vector<Rule>& rules, bool refOnly)
{
	for (auto& r : rules) {
		if (!r.on || (r.TakesA() && r.a.empty())) continue;
		if (r.action <= aTraditional) {
			bool hasRef = false, japanese = false;
			for (auto& [t, rows] : in) hasRef |= rows.size() > 1, japanese |= !rows.empty() && HasKana(rows[0].text);
			for (auto& [t, rows] : in)
				for (size_t i = 0; i < rows.size(); i++)
					if (i || !(japanese || (refOnly && hasRef))) // converting Japanese kanji would corrupt them
						rows[i].text = Convert(rows[i].text, r.action == aTraditional);
		} else if (r.action <= aMergeBlank) {
			bool last = false;
			std::erase_if(in, [&](auto& x) {
				bool blank = x.second.empty(), drop = blank && (r.action == aDropBlank || last);
				last = blank;
				return drop;
			});
		} else try { // a pattern typed wrong only disables its own rule
			const std::wregex re = Pattern(r);
			wstring with = r.TakesB() ? r.b : L"";
			if (r.action != aSetRegex) with = std::regex_replace(with, std::wregex(L"\\$"), L"$$$$"); // only there $1 has a meaning
			std::erase_if(in, [&](auto& x) {
				auto& rows = x.second;
				if (rows.empty()) return false;
				for (auto& row : rows) Edit(row, re, with);
				std::erase_if(rows, [](auto& row) { return row.text.empty(); });
				return rows.empty(); // a line that was removed is not a blank line
			});
		} catch (const std::regex_error&) {}
	}
	return in;
}

// ---------- colours ----------
// "#RRGGBB #RRGGBB @90": evenly spaced colours and the direction in degrees, 0 = left to right, 90 = top to bottom.
struct Gradient { std::vector<int> colors; int angle = 90; };
inline Gradient ParseGradient(const wstring& s)
{
	Gradient g;
	std::wistringstream in(s);
	for (wstring t; in >> t;) {
		if (t[0] == L'@') g.angle = _wtoi(t.c_str() + 1);
		else if (g.colors.size() < 16) g.colors.push_back((t[0] == L'#' ? wcstol(t.c_str() + 1, nullptr, 16) : _wtoi(t.c_str())) & 0xFFFFFF); // without #: a single colour saved by an older version
	}
	if (g.colors.empty()) g.colors = { 0xFFFFFF };
	return g;
}
inline wstring GradientText(const Gradient& g)
{
	wstring s;
	wchar_t t[16];
	for (int c : g.colors) swprintf_s(t, L"#%06X ", c), s += t;
	return s + L"@" + std::to_wstring(g.angle);
}
inline int ColorAt(const Gradient& g, float x) // x: 0 to 1
{
	x = std::clamp(x, 0.f, 1.f) * (g.colors.size() - 1);
	size_t i = std::min((size_t)x, g.colors.size() - 1), j = std::min(i + 1, g.colors.size() - 1);
	int c = 0;
	for (int s : { 16, 8, 0 }) c |= int((g.colors[i] >> s & 255) * (1 - (x - i)) + (g.colors[j] >> s & 255) * (x - i) + .5f) << s;
	return c;
}

// ---------- animation ----------
// CSS cubic-bezier: `curve` holds x1, y1, x2, y2; anything else means the default. y may leave 0..1 to overshoot.
inline float Bezier(wstring curve, float x)
{
	float c[4];
	for (auto& ch : curve) if (wcschr(L",，、;()", ch)) ch = L' ';
	std::wistringstream in(curve);
	if (!(in >> c[0] >> c[1] >> c[2] >> c[3])) c[0] = .4f, c[1] = 0, c[2] = .2f, c[3] = 1;
	c[0] = std::clamp(c[0], 0.f, 1.f), c[2] = std::clamp(c[2], 0.f, 1.f); // time must not run backwards
	c[1] = std::clamp(c[1], -2.f, 3.f), c[3] = std::clamp(c[3], -2.f, 3.f);
	if (x <= 0 || x >= 1) return x <= 0 ? 0.f : 1.f;
	auto at = [](float a, float b, float t) { return 3 * a * t * (1 - t) * (1 - t) + 3 * b * t * t * (1 - t) + t * t * t; };
	float lo = 0, hi = 1;
	for (int i = 0; i < 20; i++) (at(c[0], c[2], (lo + hi) / 2) < x ? lo : hi) = (lo + hi) / 2;
	return at(c[1], c[3], lo);
}

// ---------- similarity ----------
inline wstring Map(const wstring& s, DWORD flags)
{
	if (s.empty()) return s;
	wstring r(s.size() * 2, 0);
	r.resize(LCMapStringEx(L"zh-CN", flags, s.data(), (int)s.size(), r.data(), (int)r.size(), 0, 0, 0));
	return r;
}
// Width, case, Traditional/Simplified and punctuation all stop mattering.
inline wstring Norm(const wstring& s)
{
	if (s.empty()) return s;
	wstring r(s.size() * 4 + 16, 0);
	r.resize(std::max(0, NormalizeString(NormalizationKC, s.data(), (int)s.size(), r.data(), (int)r.size())));
	r = Map(Map(r, LCMAP_LOWERCASE), LCMAP_SIMPLIFIED_CHINESE);
	// IsCharAlphaNumericW says no to kana, so keep that block (minus the middle dot) by hand.
	std::erase_if(r, [](wchar_t c) { return !IsCharAlphaNumericW(c) && !(c >= 0x3041 && c <= 0x30FF && c != 0x30FB); });
	return r;
}
inline double Sim(const wstring& a, const wstring& b)
{
	if (a.empty() || b.empty()) return 0;
	std::vector<size_t> d(b.size() + 1);
	for (size_t j = 0; j <= b.size(); j++) d[j] = j;
	for (size_t i = 1; i <= a.size(); i++)
		for (size_t j = 1, diag = d[0]++; j <= b.size(); j++) {
			size_t up = d[j];
			d[j] = std::min({ up + 1, d[j - 1] + 1, diag + (a[i - 1] != b[j - 1]) });
			diag = up;
		}
	double lev = 1.0 - (double)d[b.size()] / std::max(a.size(), b.size());
	bool contains = std::min(a.size(), b.size()) >= 2 && (a.find(b) != wstring::npos || b.find(a) != wstring::npos);
	return std::max(lev, contains ? 0.8 : 0.0);
}
inline wstring MainTitle(const wstring& t)
{
	static const std::wregex junk(LR"(\([^)]*\)|（[^）]*）|\[[^\]]*\]|【[^】]*】|\s(feat|ft)\b.*)", std::regex::icase);
	wstring r = std::regex_replace(t, junk, L"");
	return Norm(r).empty() ? t : r;
}
inline std::vector<wstring> Artists(const wstring& s)
{
	static const std::wregex sep(LR"([;/、,，&×()（）]|\b(?:feat|ft)\b\.?)", std::regex::icase);
	std::vector<wstring> r;
	for (std::wsregex_token_iterator i(s.begin(), s.end(), sep, -1), e; i != e; ++i)
		if (!Norm(*i).empty()) r.push_back(*i);
	return r;
}
// ms == 0 means the candidate's length is unknown.
inline void Score(const Song& s, Candidate& c, int ms)
{
	double title = std::max(Sim(Norm(s.title), Norm(c.title)), Sim(Norm(MainTitle(s.title)), Norm(MainTitle(c.title)))), artist = 0;
	for (auto& a : Artists(s.artist)) for (auto& b : Artists(c.artist)) artist = std::max(artist, Sim(Norm(a), Norm(b)));
	double sec = ms && s.ms ? abs(ms - s.ms) / 1000.0 : 10;
	// The untouched title breaks ties, so the original beats a same-length remix.
	c.score = title * .45 + Sim(Norm(s.title), Norm(c.title)) * .05 + artist * .3 + std::max(0.0, 1 - sec / 30) * .2;
	// Without an artist match, title plus length only counts for titles long enough to be distinctive ("HIGHER" is not).
	int weight = 0;
	for (wchar_t ch : Norm(MainTitle(s.title))) weight += ch < 128 ? 1 : 2;
	c.accepted = (artist >= .7 && (title >= .9 ? sec <= 30 : title >= .75 && sec <= 15)) || (title >= .95 && sec <= 2 && weight >= 8);
}

// ---------- files ----------
inline wstring Widen(const std::string& b)
{
	auto conv = [&](UINT cp, DWORD flags, size_t skip) {
		wstring r(b.size(), 0);
		r.resize(MultiByteToWideChar(cp, flags, b.data() + skip, (int)(b.size() - skip), r.data(), (int)r.size()));
		return r;
	};
	if (b.starts_with("\xFF\xFE")) return wstring((const wchar_t*)(b.data() + 2), (b.size() - 2) / 2);
	if (b.starts_with("\xEF\xBB\xBF")) return conv(CP_UTF8, 0, 3);
	wstring r = conv(CP_UTF8, MB_ERR_INVALID_CHARS, 0);
	return r.empty() ? conv(CP_ACP, 0, 0) : r;
}
inline std::string ReadBytes(const fs::path& p)
{
	std::ifstream f(p, std::ios::binary);
	return std::string(std::istreambuf_iterator<char>(f), {});
}
inline wstring ReadText(const fs::path& p) { return Widen(ReadBytes(p)); }
// Default is the place ESLyric uses: Documents\Lyrics
inline fs::path LyricsDir(const Options& o)
{
	if (!o.dir.empty()) return o.dir;
	PWSTR p = nullptr;
	SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &p);
	fs::path r = fs::path(p ? p : L".") / L"Lyrics";
	CoTaskMemFree(p);
	return r;
}
inline fs::path SavePath(const Song& s, const Options& o)
{
	if (o.besideSong && s.path.find(L':', 2) == wstring::npos) // "file.cue:3": all tracks would share one file
		return fs::path(s.path).replace_extension(L".lrc");
	wstring n, f = o.name.empty() ? Options().name : o.name;
	const std::pair<wstring, wstring> fields[] = { { L"%artist%", s.artist }, { L"%title%", s.title }, { L"%album%", s.album }, { L"%filename%", fs::path(s.path).stem() } };
	for (size_t i = 0; i < f.size();) {
		auto it = std::find_if(std::begin(fields), std::end(fields), [&](auto& x) { return !f.compare(i, x.first.size(), x.first); });
		if (it == std::end(fields)) n += f[i++];
		else n += it->second, i += it->first.size();
	}
	for (auto& c : n) if (c < 32 || wcschr(L"\\/:*?\"<>|", c)) c = L'_';
	return LyricsDir(o) / (n.substr(0, 180) + L".lrc");
}
inline wstring FindLocal(const Song& s, const Options& o, fs::path* where = nullptr) // where: the file it came from, if any
{
	if (o.toTag && o.tags && IsSynced(s.embedded)) return s.embedded; // where Save puts them goes first
	if (o.files)
		for (auto& p : { SavePath(s, o), fs::path(s.path).replace_extension(L".lrc") })
			if (wstring t = ReadText(p); IsSynced(t)) {
				if (where) *where = p;
				return t;
			}
	if (o.tags && IsSynced(s.embedded)) return s.embedded;
	if (!o.files) return L"";
	// Files saved by foobar2000 can spell the artist differently.
	std::error_code ec;
	Candidate best;
	fs::path file;
	auto check = [&](const fs::directory_entry& e) {
		wstring n = e.path().stem();
		size_t d = n.find(L" - ");
		if (d == wstring::npos || _wcsicmp(e.path().extension().c_str(), L".lrc")) return;
		Candidate c{ n.substr(d + 3), n.substr(0, d) };
		Score(s, c, 0);
		if (c.accepted && Sim(Norm(MainTitle(s.title)), Norm(MainTitle(c.title))) >= .95 && c.score > best.score) best = c, file = e.path();
	};
	if (o.subdirs) for (fs::recursive_directory_iterator i(LyricsDir(o), fs::directory_options::skip_permission_denied, ec), end; !ec && i != end; i.increment(ec)) check(*i);
	else for (fs::directory_iterator i(LyricsDir(o), ec), end; !ec && i != end; i.increment(ec)) check(*i);
	wstring t = file.empty() ? L"" : ReadText(file);
	if (!IsSynced(t)) return L"";
	if (where) *where = file;
	return t;
}
// Puts a copy aside as .bak, .bak2, ... before something the user has is replaced. False = could not, so do not replace it.
inline bool Backup(const fs::path& p, const std::string& bytes)
{
	std::error_code ec;
	for (int i = 1; i < 1000 && !bytes.empty(); i++) {
		fs::path b = fs::path(p).concat(i > 1 ? L".bak" + std::to_wstring(i) : L".bak");
		if (fs::exists(b, ec)) {
			if (ReadBytes(b) == bytes) return true;
			continue;
		}
		fs::create_directories(b.parent_path(), ec);
		std::ofstream f(b, std::ios::binary);
		f.write(bytes.data(), bytes.size());
		f.close();
		return !f.fail();
	}
	return bytes.empty();
}
inline bool Save(const Song& s, const wstring& text, const Options& o)
{
	std::error_code ec;
	fs::path p = SavePath(s, o), tmp = fs::path(p).concat(L".tmp");
	fs::create_directories(p.parent_path(), ec);
	std::string u = o.utf16 ? "\xFF\xFE" + std::string((const char*)text.data(), text.size() * 2) : "\xEF\xBB\xBF" + winrt::to_string(text);
	std::ofstream f(tmp, std::ios::binary);
	f.write(u.data(), u.size());
	f.close();
	if (!f) { fs::remove(tmp, ec); return false; }
	CopyFileW(p.c_str(), fs::path(p).concat(L".bak").c_str(), TRUE); // keeps the user's first version
	for (int i = 0; i < 10; i++, Sleep(100)) // antivirus or the indexer can hold a fresh file for a moment
		if (MoveFileExW(tmp.c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
	fs::remove(tmp, ec);
	return false;
}

// ---------- results as the search window lists them ----------
// What the user can put in order on the 歌詞搜尋 page. The numbers are saved: add new kinds at the end.
enum LyricKind { kWords, kWordsPair, kWordsChinese, kWordsOriginal, kPairOfTexts, kChinese, kOriginal, kRomaji, kKinds }; // kWords...: with times inside the lines
inline const wchar_t* const kKindNames[kKinds] = { L"強化歌詞（不限語言）", L"強化歌詞（原文＋中譯）", L"強化歌詞（中文）", L"強化歌詞（原文）", L"原文＋中譯", L"中文", L"原文", L"羅馬字／僅翻譯" };
struct Hit {
	Candidate c;
	bool loaded = false, synced = false, pair = false, enhanced = false; // pair: two texts for some line. enhanced: times inside the lines
	int japanese = 0, other = 0; // LangRank for either kind of song
	void Look() // slow, so not on the main thread
	{
		auto l = ParseLrc(c.text);
		loaded = true, synced = l.size() >= 5;
		pair = std::any_of(l.begin(), l.end(), [](auto& x) { return x.second.size() > 1; });
		enhanced = std::any_of(l.begin(), l.end(), [](auto& x) { return !x.second.empty() && std::any_of(x.second[0].words.begin(), x.second[0].words.end(), [&](auto& w) { return w.first > 0 && w.first < (int)x.second[0].text.size(); }); });
		japanese = LangRank(c.text, true), other = LangRank(c.text, false);
	}
	int Rank(bool jp) const { return !synced ? 0 : jp ? japanese : other; }
	int Plain(bool jp) const { return Rank(jp) == 3 ? (pair ? kPairOfTexts : kChinese) : Rank(jp) == 2 ? kOriginal : kRomaji; }
	bool Is(int kind, bool jp) const
	{
		if (!synced || (kind <= kWordsOriginal && !enhanced)) return false;
		return kind == kWords || (kind <= kWordsOriginal ? kind - kWordsPair + kPairOfTexts : kind) == Plain(jp);
	}
	// How much it is wanted: LangRank, or more than that for the kinds in the user's order. Being of a good kind does not make up for being another version (not close).
	int Worth(bool jp, bool close, const std::vector<int>& order) const
	{
		for (size_t i = 0; close && i < order.size(); i++) if (Is(order[i], jp)) return 3 + int(order.size() - i);
		return std::min(Rank(jp), close ? 3 : 2);
	}
	wstring Kind(bool jp) const
	{
		if (!loaded) return L"載入中…";
		if (c.text.empty()) return L"沒有歌詞";
		if (!synced) return L"沒有時間軸";
		wstring kind = kKindNames[Plain(jp)];
		return enhanced ? L"強化歌詞（" + kind + L"）" : kind;
	}
};
// About as close as the closest one: the others can be a different song or version.
inline bool IsClose(const std::vector<Hit>& hits, const Hit& h)
{
	return h.c.accepted && std::none_of(hits.begin(), hits.end(), [&](auto& x) { return x.c.accepted && x.c.score > h.c.score + .1; });
}
inline bool IsJapanese(const std::vector<Hit>& hits, bool tagged)
{
	return tagged || std::any_of(hits.begin(), hits.end(), [&](auto& h) { return h.japanese > 1 && IsClose(hits, h); });
}
// Preferred kind first, then the earlier one: hits are kept by source and closeness. -1 = nothing usable.
inline int BestHit(const std::vector<Hit>& hits, bool jp, const std::vector<int>& order = {})
{
	int best = -1, top = 0;
	for (int i = 0; i < (int)hits.size(); i++) {
		int rank = !hits[i].c.accepted ? 0 : hits[i].Worth(jp, IsClose(hits, hits[i]), order);
		if (rank > top) top = rank, best = i;
	}
	return best;
}

// ---------- online ----------
struct Finder {
	std::function<bool()> aborted;
	winrt::Windows::Web::Http::HttpClient http{ nullptr };
	Finder(std::function<bool()> a) : aborted(std::move(a))
	{
		winrt::Windows::Web::Http::Filters::HttpBaseProtocolFilter f; // scripts send their own Cookie header
		f.CookieUsageBehavior(winrt::Windows::Web::Http::Filters::HttpCookieUsageBehavior::NoCookies);
		http = winrt::Windows::Web::Http::HttpClient(f);
	}

	// status 0 = no answer (offline, refused, timed out, stopped)
	HttpReply Send(const wstring& method, const wstring& url, const std::vector<std::pair<wstring, wstring>>& headers, const std::string& body, int timeout, const std::function<bool()>& stop)
	{
		using namespace winrt::Windows::Web::Http;
		HttpReply r;
		const ULONGLONG until = GetTickCount64() + timeout;
		// Polled because wait_for() may only be called once per operation.
		auto wait = [&](auto op) {
			while (op.Status() == winrt::Windows::Foundation::AsyncStatus::Started && GetTickCount64() < until && !stop()) Sleep(20);
			if (op.Status() != winrt::Windows::Foundation::AsyncStatus::Completed) op.Cancel(), winrt::throw_hresult(E_ABORT);
			return op.GetResults();
		};
		try {
			HttpRequestMessage q{ HttpMethod{ method }, Uri{ url } };
			if (!body.empty()) {
				winrt::Windows::Storage::Streams::Buffer b((uint32_t)body.size());
				b.Length((uint32_t)body.size());
				memcpy(b.data(), body.data(), body.size());
				q.Content(HttpBufferContent(b));
			}
			bool agent = false;
			for (auto& [k, v] : headers) {
				agent |= !_wcsicmp(k.c_str(), L"User-Agent");
				if (!_wcsicmp(k.c_str(), L"Host")) continue; // always the one in the URL
				if (_wcsnicmp(k.c_str(), L"Content-", 8)) q.Headers().TryAppendWithoutValidation(k, v);
				else if (q.Content()) q.Content().Headers().TryAppendWithoutValidation(k, v);
			}
			if (!agent) q.Headers().TryAppendWithoutValidation(L"User-Agent", L"Mozilla/5.0");
			auto a = wait(http.SendRequestAsync(q));
			auto data = wait(a.Content().ReadAsBufferAsync());
			r.body.assign((const char*)data.data(), data.Length());
			for (auto h : a.Headers()) r.headers.push_back({ wstring(h.Key()), wstring(h.Value()) });
			r.status = (int)a.StatusCode();
		} catch (const winrt::hresult_error&) {}
		return r;
	}
	wstring Get(const wstring& url)
	{
		auto r = Send(L"GET", url, {}, "", 8000, aborted);
		return r.status == 200 ? Widen(r.body) : L"";
	}
	static wstring Str(const JsonObject& o, const wchar_t* k)
	{
		auto v = o.TryLookup(k);
		return v && v.ValueType() == winrt::Windows::Data::Json::JsonValueType::String ? wstring(v.GetString()) : L"";
	}
	// The services send null or odd types for missing fields and the JSON getters throw on those: skip that item only.
	template <class F> static void Try(F f) { try { f(); } catch (const winrt::hresult_error&) {} }

	void NetEase(const Song& s, const wstring& query, std::vector<Candidate>& out)
	{
		JsonObject root;
		if (!JsonObject::TryParse(Get(L"https://music.163.com/api/search/get?type=1&limit=10&s=" + wstring(Uri::EscapeComponent(query))), root)) return;
		winrt::Windows::Data::Json::JsonArray songs;
		Try([&] { songs = root.GetNamedObject(L"result").GetNamedArray(L"songs"); });
		for (auto v : songs) Try([&] {
			auto o = v.GetObject();
			Candidate c{ Str(o, L"name") };
			for (auto a : o.GetNamedArray(L"artists", {})) c.artist += Str(a.GetObject(), L"name") + L"/";
			Try([&] { c.album = Str(o.GetNamedObject(L"album"), L"name"); });
			c.neteaseId = std::to_wstring((long long)o.GetNamedNumber(L"id", 0));
			int ms = (int)o.GetNamedNumber(L"duration", 0);
			Score(s, c, ms);
			for (const wchar_t* k : { L"alias", L"transNames" }) // translated or alternative titles
				if (auto arr = o.TryLookup(k); arr && arr.ValueType() == winrt::Windows::Data::Json::JsonValueType::Array)
					for (auto t : arr.GetArray()) {
						Candidate alt = c;
						alt.title = t.GetString();
						Score(s, alt, ms);
						if (alt.score > c.score) c = alt;
					}
			out.push_back(c);
		});
	}
	void LrcLib(const Song& s, const wstring& query, std::vector<Candidate>& out)
	{
		winrt::Windows::Data::Json::JsonArray list;
		if (!winrt::Windows::Data::Json::JsonArray::TryParse(Get(L"https://lrclib.net/api/search?q=" + wstring(Uri::EscapeComponent(query))), list)) return;
		for (auto v : list) Try([&] {
			auto o = v.GetObject();
			Candidate c{ Str(o, L"trackName"), Str(o, L"artistName"), L"", Str(o, L"syncedLyrics") };
			if (c.text.empty()) return;
			c.album = Str(o, L"albumName");
			Score(s, c, (int)(o.GetNamedNumber(L"duration", 0) * 1000));
			out.push_back(c);
		});
	}
	static std::vector<fs::path> Scripts(const Options& o, bool all = false)
	{
		std::vector<fs::path> r;
		std::error_code ec;
		if (o.scripts.empty()) return r;
		for (fs::directory_iterator i(o.scripts / L"searcher", ec), end; !ec && i != end; i.increment(ec))
			if (!_wcsicmp(i->path().extension().c_str(), L".js") && (all || (L"\n" + o.scriptsOff + L"\n").find(L"\n" + i->path().filename().wstring() + L"\n") == wstring::npos)) r.push_back(i->path());
		return r;
	}
	// All scripts side by side. An automatic search is over as soon as one finds a close result of the best kind.
	void RunScripts(const Song& s, const Options& o, bool manual, std::vector<Candidate>& out)
	{
		std::mutex m;
		std::atomic<bool> enough = false;
		std::vector<std::thread> pool;
		auto artists = Artists(s.artist);
		const ULONGLONG until = GetTickCount64() + 20000;
		for (auto& file : Scripts(o)) pool.emplace_back([&, file] {
			winrt::init_apartment();
			try {
				ScriptEnv e;
				e.root = o.scripts, e.file = file, e.rawTitle = s.title, e.rawArtist = s.artist, e.album = s.album, e.path = s.path, e.seconds = s.ms / 1000.0;
				e.title = MainTitle(s.title), e.artist = artists.empty() ? s.artist : artists[0];
				e.stop = [&] { return enough || aborted() || GetTickCount64() > until; };
				e.http = [&](auto& method, auto& url, auto& headers, auto& body, int timeout) { return Send(method, url, headers, body, timeout, e.stop); };
				e.decode = Widen;
				e.add = [&](const wstring& title, const wstring& artist, const wstring& text) {
					Lines l = ParseLrc(text);
					if (!IsSynced(text)) return;
					Candidate c{ title, artist, L"", text };
					Score(s, c, 0);
					// Scripts do not report a length, so the last line has to fit the song instead.
					int end = l.empty() ? 0 : l.rbegin()->first;
					if (s.ms && (end > s.ms + 10000 || end < s.ms * 2 / 5)) c.accepted = false;
					c.accepted &= c.score * 100 >= o.minScore;
					c.source = file.stem();
					Hit h{ c };
					h.Look();
					std::lock_guard g(m);
					const bool close = std::none_of(out.begin(), out.end(), [&](auto& x) { return x.accepted && x.score > c.score + .1; });
					if (c.accepted && !manual && h.Worth(HasKana(s.title + s.artist), close, o.order) == Best(o.order)) enough = true;
					out.push_back(std::move(c));
				};
				ScriptRun(e).Run();
			} catch (...) {} // one bad script must not end the others
			winrt::uninit_apartment();
		});
		for (auto& t : pool) t.join();
	}
	void SearchNetEase(const Song& s, const Options& o, std::vector<Candidate>& out)
	{
		if (!o.netease) return;
		auto artists = Artists(s.artist);
		wstring title = MainTitle(s.title), full = artists.empty() ? title : title + L" " + artists[0];
		auto hit = [&] { return std::any_of(out.begin(), out.end(), [](auto& c) { return c.accepted; }); };
		NetEase(s, full, out);
		if (!hit() && !aborted()) NetEase(s, title, out);
		for (auto& c : out) c.accepted &= c.score * 100 >= o.minScore;
	}
	void SearchLrcLib(const Song& s, const Options& o, std::vector<Candidate>& out)
	{
		auto artists = Artists(s.artist);
		if (!o.lrclib || aborted()) return;
		LrcLib(s, artists.empty() ? MainTitle(s.title) : MainTitle(s.title) + L" " + artists[0], out);
		for (auto& c : out) c.accepted &= c.score * 100 >= o.minScore;
	}
	wstring Fetch(const Candidate& c)
	{
		if (c.neteaseId.empty()) return c.text;
		JsonObject root;
		if (!JsonObject::TryParse(Get(L"https://music.163.com/api/song/lyric?lv=-1&tv=-1&id=" + c.neteaseId), root)) return L"";
		wstring lrc, tr;
		Try([&] { lrc = Str(root.GetNamedObject(L"lrc"), L"lyric"); });
		Try([&] { tr = Str(root.GetNamedObject(L"tlyric"), L"lyric"); });
		return tr.empty() ? lrc : lrc + L"\n" + tr;
	}
	// Best kind of lyrics first, then NetEase before the others, then the closest match.
	// Returns whether the first one is of the best kind, so that searching on is pointless.
	static int Best(const std::vector<int>& order) { return 3 + (int)order.size(); }
	bool Rank(const Song& s, std::vector<Candidate>& list, const std::vector<int>& order = {})
	{
		auto closer = [](auto& a, auto& b) { return a.accepted != b.accepted ? a.accepted : a.score > b.score; };
		std::stable_sort(list.begin(), list.end(), closer);
		bool japanese = HasKana(s.title + s.artist);
		int fetched = 0;
		std::vector<Hit> looks(list.size());
		auto worth = [&](Candidate& c) {
			auto& h = looks[&c - list.data()];
			if (!h.loaded) h.c = c, h.Look();
			return h.Worth(japanese, c.score >= list[0].score - .1, order);
		};
		for (auto& c : list) {
			if (!c.accepted || aborted()) break;
			if (c.text.empty() && fetched++ < 5) c.text = Fetch(c); // the rest are not worth a request each
			if (!IsSynced(c.text)) { c.accepted = false; continue; }
			japanese |= LangRank(c.text, true) > 1; // kana in any version tells that a Latin-only one is romaji
			if (worth(c) == Best(order)) break;
		}
		for (auto& c : list) c.rank = !c.accepted || c.text.empty() ? 0 : worth(c);
		std::stable_sort(list.begin(), list.end(), [&](auto& a, auto& b) {
			if (a.accepted != b.accepted || !a.accepted) return closer(a, b);
			if (a.rank != b.rank) return a.rank > b.rank;
			return a.neteaseId.empty() != b.neteaseId.empty() ? b.neteaseId.empty() : a.score > b.score;
		});
		return !list.empty() && list[0].rank == Best(order);
	}
	wstring Pick(std::vector<Candidate>& list, int& index, bool manual, const wstring& current, Candidate* used)
	{
		for (int tries = 0; index < (int)list.size() && tries < 6 && !aborted(); index++, tries++) {
			if (!manual && !list[index].accepted) break;
			wstring t = list[index].text.empty() ? Fetch(list[index]) : list[index].text;
			if (t == current || !IsSynced(t)) continue;
			if (used) *used = list[index];
			return t;
		}
		return L"";
	}
	// Automatic: accepted candidates only, one source after the other until there is one of the best kind.
	// Manual: every source, starting at `index`, which comes back as the position used.
	Song listedSong;
	Options listedFor;
	std::vector<Candidate> listed;
	wstring Find(const Song& s, const Options& o, int& index, bool manual, const wstring& current = L"", Candidate* used = nullptr)
	{
		if (!manual) {
			std::vector<Candidate> list;
			int first = 0;
			for (int step = 0; step < 3 && !aborted(); step++) {
				step == 0 ? SearchNetEase(s, o, list) : step == 1 ? SearchLrcLib(s, o, list) : RunScripts(s, o, false, list);
				if (Rank(s, list, o.order)) break;
			}
			return Pick(list, first, false, current, used);
		}
		if (listed.empty() || listedSong != s || listedFor != o) { // kept, so stepping through results searches once
			listed.clear();
			SearchNetEase(s, o, listed);
			SearchLrcLib(s, o, listed);
			RunScripts(s, o, true, listed);
			Rank(s, listed, o.order);
			listedSong = s, listedFor = o;
			if (aborted()) return listed.clear(), L"";
		}
		return Pick(listed, index, true, current, used);
	}
};
