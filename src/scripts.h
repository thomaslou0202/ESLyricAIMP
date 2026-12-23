// Runs ESLyric lyric-source scripts (searcher/*.js, with their lib/ and parser/ folders) in QuickJS.
#pragma once
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <string>
#include <vector>
#include "../third_party/quickjs/quickjs.h"

// ---------- binary formats the parsers need ----------
// zlib stream -> bytes, empty on damaged input.
inline std::string Inflate(const uint8_t* in, size_t n)
{
	struct Bad {};
	std::string out;
	size_t p = 2 * 8; // bit position, after the zlib header
	auto bits = [&](int c) { unsigned v = 0; for (int i = 0; i < c; i++, p++) { if (p / 8 >= n) throw Bad(); v |= (in[p / 8] >> (p % 8) & 1u) << i; } return v; };
	struct Tree { uint16_t count[16]{}, sym[288]{}; };
	auto build = [](Tree& t, const uint8_t* len, int m) {
		uint16_t at[16]{};
		t = {};
		for (int i = 0; i < m; i++) t.count[len[i]]++;
		t.count[0] = 0;
		for (int i = 1; i < 16; i++) at[i] = at[i - 1] + t.count[i - 1];
		for (int i = 0; i < m; i++) if (len[i]) t.sym[at[len[i]]++] = (uint16_t)i;
	};
	auto decode = [&](const Tree& t) {
		int code = 0, first = 0, index = 0;
		for (int l = 1; l < 16; l++) {
			code |= bits(1);
			if (code - t.count[l] < first) return (int)t.sym[index + code - first];
			index += t.count[l], first = (first + t.count[l]) << 1, code <<= 1;
		}
		throw Bad();
	};
	static const uint16_t lbase[] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 }, lext[] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 },
		dbase[] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 }, dext[] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };
	try {
		for (bool last = false; !last;) {
			last = bits(1);
			int type = bits(2);
			uint8_t len[320]{};
			Tree lit, dist;
			if (type == 0) {
				p = (p + 7) / 8 * 8;
				size_t c = bits(16);
				bits(16);
				if (p / 8 + c > n) throw Bad();
				out.append((const char*)in + p / 8, c), p += c * 8;
				continue;
			}
			if (type == 1) {
				for (int i = 0; i < 288; i++) len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
				build(lit, len, 288);
				std::fill(len, len + 30, (uint8_t)5);
				build(dist, len, 30);
			} else if (type == 2) {
				static const uint8_t order[] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
				int nl = bits(5) + 257, nd = bits(5) + 1, nc = bits(4) + 4;
				for (int i = 0; i < nc; i++) len[order[i]] = (uint8_t)bits(3);
				build(lit, len, 19);
				for (int i = 0; i < nl + nd;) {
					int s = decode(lit);
					if (s < 16) { len[i++] = (uint8_t)s; continue; }
					if (s == 16 && !i) throw Bad();
					uint8_t v = s == 16 ? len[i - 1] : 0;
					int rep = s == 16 ? 3 + bits(2) : s == 17 ? 3 + bits(3) : 11 + bits(7);
					if (i + rep > nl + nd) throw Bad();
					while (rep--) len[i++] = v;
				}
				if (nl > 286) throw Bad();
				build(dist, len + nl, nd);
				build(lit, len, nl);
			} else throw Bad();
			for (int s; (s = decode(lit)) != 256;) {
				if (s < 256) { out += (char)s; continue; }
				if (s > 285) throw Bad();
				size_t c = lbase[s - 257] + bits(lext[s - 257]);
				int d = decode(dist);
				if (d > 29) throw Bad();
				size_t back = dbase[d] + bits(dext[d]);
				if (back > out.size() || out.size() > 16 << 20) throw Bad();
				while (c--) out += out[out.size() - back];
			}
		}
	} catch (const Bad&) { return ""; }
	return out;
}

// QQ Music's lyric encoding: 3DES with little-endian words, two altered S-box entries and a shifted half of the key schedule.
inline std::string DecodeQrc(const uint8_t* in, size_t n)
{
	static const char sig[] = "[offset:0]\n";
	if (n > 11 && !memcmp(in, sig, 11)) in += 11, n -= 11;
	static const uint8_t PC1[] = { 57,49,41,33,25,17,9,1,58,50,42,34,26,18,10,2,59,51,43,35,27,19,11,3,60,52,44,36,63,55,47,39,31,23,15,7,62,54,46,38,30,22,14,6,61,53,45,37,29,21,13,5,28,20,12,4 },
		PC2[] = { 14,17,11,24,1,5,3,28,15,6,21,10,23,19,12,4,26,8,16,7,27,20,13,2,42,53,32,38,48,56,31,41,52,46,34,49,45,50,40,57,35,54,47,43,51,37,30,33 },
		P[] = { 16,7,20,21,29,12,28,17,1,15,23,26,5,18,31,10,2,8,24,14,32,27,3,9,19,13,30,6,22,11,4,25 };
	static const uint8_t S[8][64] = {
		{ 14,4,13,1,2,15,11,8,3,10,6,12,5,9,0,7,0,15,7,4,14,2,13,1,10,6,12,11,9,5,3,8,4,1,14,8,13,6,2,11,15,12,9,7,3,10,5,0,15,12,8,2,4,9,1,7,5,11,3,14,10,0,6,13 },
		{ 15,1,8,14,6,11,3,4,9,7,2,13,12,0,5,10,3,13,4,7,15,2,8,15,12,0,1,10,6,9,11,5,0,14,7,11,10,4,13,1,5,8,12,6,9,3,2,15,13,8,10,1,3,15,4,2,11,6,7,12,0,5,14,9 },
		{ 10,0,9,14,6,3,15,5,1,13,12,7,11,4,2,8,13,7,0,9,3,4,6,10,2,8,5,14,12,11,15,1,13,6,4,9,8,15,3,0,11,1,2,12,5,10,14,7,1,10,13,0,6,9,8,7,4,15,14,3,11,5,2,12 },
		{ 7,13,14,3,0,6,9,10,1,2,8,5,11,12,4,15,13,8,11,5,6,15,0,3,4,7,2,12,1,10,14,9,10,6,9,0,12,11,7,13,15,1,3,14,5,2,8,4,3,15,0,6,10,10,13,8,9,4,5,11,12,7,2,14 },
		{ 2,12,4,1,7,10,11,6,8,5,3,15,13,0,14,9,14,11,2,12,4,7,13,1,5,0,15,10,3,9,8,6,4,2,1,11,10,13,7,8,15,9,12,5,6,3,0,14,11,8,12,7,1,14,2,13,6,15,0,9,10,4,5,3 },
		{ 12,1,10,15,9,2,6,8,0,13,3,4,14,7,5,11,10,15,4,2,7,12,9,5,6,1,13,14,0,11,3,8,9,14,15,5,2,8,12,3,7,0,4,10,1,13,11,6,4,3,2,12,9,5,15,10,11,14,1,7,6,0,8,13 },
		{ 4,11,2,14,15,0,8,13,3,12,9,7,5,10,6,1,13,0,11,7,4,9,1,10,14,3,5,12,2,15,8,6,1,4,11,13,12,3,7,14,10,15,6,8,0,5,9,2,6,11,13,8,1,4,10,7,9,5,0,15,14,2,3,12 },
		{ 13,2,8,4,6,15,11,1,10,9,3,14,5,0,12,7,1,15,13,8,10,3,7,4,12,5,6,11,0,14,9,2,7,11,4,1,9,12,14,2,0,6,10,13,15,3,5,8,2,1,14,7,4,10,8,13,15,12,9,0,3,5,6,11 } };
	uint8_t IP[64], FP[64], E[48];
	for (int i = 0; i < 64; i++) IP[i] = (uint8_t)((i < 32 ? 58 + i / 8 * 2 : 57 + (i / 8 - 4) * 2) - i % 8 * 8);
	for (int i = 0; i < 64; i++) FP[IP[i] - 1] = (uint8_t)(i + 1);
	for (int i = 0; i < 48; i++) E[i] = (uint8_t)((i / 6 * 4 + i % 6 + 31) % 32 + 1);
	auto perm = [](uint64_t v, int width, const uint8_t* t, int count) { uint64_t r = 0; for (int i = 0; i < count; i++) r = r << 1 | (v >> (width - t[i]) & 1); return r; };
	auto load = [](const uint8_t* b) { uint32_t w[2]; memcpy(w, b, 8); return (uint64_t)w[0] << 32 | w[1]; };
	static const char key[] = "!@#)(*$%123ZXC!@!@#)(NHL";
	uint64_t keys[3][16];
	for (int k = 0; k < 3; k++) { // decrypt with the third key, encrypt with the second, decrypt with the first
		uint64_t v = perm(load((const uint8_t*)key + 16 - k * 8), 64, PC1, 56), c = v >> 28, d = v & 0xFFFFFFF;
		for (int i = 0; i < 16; i++) {
			int s = i < 2 || i == 8 || i == 15 ? 1 : 2;
			c = (c << s | c >> (28 - s)) & 0xFFFFFFF, d = (d << s | d >> (28 - s)) & 0xFFFFFFF;
			keys[k][k == 1 ? i : 15 - i] = perm(c << 29 | d << 1, 57, PC2, 48);
		}
	}
	std::string out(n / 8 * 8, 0);
	for (size_t at = 0; at < out.size(); at += 8) {
		uint64_t v = load(in + at);
		for (auto& ks : keys) {
			v = perm(v, 64, IP, 64);
			uint32_t l = (uint32_t)(v >> 32), r = (uint32_t)v;
			for (uint64_t k : ks) {
				uint64_t x = perm(r, 32, E, 48) ^ k;
				uint32_t f = 0;
				for (int i = 0; i < 8; i++) { int s = x >> (42 - 6 * i) & 63; f = f << 4 | S[i][(s & 32) | (s & 1) << 4 | (s >> 1 & 15)]; }
				f = l ^ (uint32_t)perm(f, 32, P, 32), l = r, r = f;
			}
			v = perm((uint64_t)r << 32 | l, 64, FP, 64);
		}
		uint32_t w[2] = { (uint32_t)(v >> 32), (uint32_t)v };
		memcpy(out.data() + at, w, 8);
	}
	return out;
}

// ---------- the ESLyric script API ----------
struct HttpReply { int status = 0; std::string body; std::vector<std::pair<std::wstring, std::wstring>> headers; };
struct ScriptEnv {
	std::filesystem::path root, file; // file: the searcher script
	std::wstring title, artist, rawTitle, rawArtist, album, path;
	double seconds = 0;
	std::function<bool()> stop;
	std::function<HttpReply(const std::wstring& method, const std::wstring& url, const std::vector<std::pair<std::wstring, std::wstring>>& headers, const std::string& body, int timeout)> http;
	std::function<std::wstring(const std::string&)> decode; // bytes in an unknown encoding -> text
	std::function<void(const std::wstring& title, const std::wstring& artist, const std::wstring& lyrics)> add;
};

// Errors and console output of all scripts go to log.txt, or a broken script could not be diagnosed.
inline void ScriptLog(const ScriptEnv& e, const std::wstring& s)
{
	static std::mutex m;
	std::lock_guard g(m);
	std::error_code ec;
	auto p = e.root / L"log.txt";
	bool fresh = std::filesystem::file_size(p, ec) > 1 << 20 || ec;
	std::ofstream f(p, std::ios::binary | (fresh ? std::ios::trunc : std::ios::app));
	std::wstring line = e.file.filename().wstring() + L": " + s.substr(0, 1000) + L"\r\n";
	std::string u(line.size() * 3, 0);
	u.resize(WideCharToMultiByte(CP_UTF8, 0, line.data(), (int)line.size(), u.data(), (int)u.size(), nullptr, nullptr));
	f << u;
}

inline const char kPrelude[] = R"JS((h => {
const G = globalThis, b2a = btoa, a2b = atob;
const U8 = x => typeof x === 'string' ? new Uint8Array(h.bytes(x)) : x instanceof ArrayBuffer ? new Uint8Array(x) : ArrayBuffer.isView(x) ? new Uint8Array(x.buffer, x.byteOffset, x.byteLength) : Uint8Array.from(x);
G.stringToArrayBuffer = s => h.bytes(String(s));
G.arrayBufferToString = b => h.text(U8(b));
// Unlike a browser's, these go through UTF-8.
G.btoa = s => { let r = ''; for (const c of U8(String(s))) r += String.fromCharCode(c); return b2a(r); };
G.atob = s => h.text(Uint8Array.from(a2b(s), c => c.charCodeAt(0)));
const log = (...a) => h.log(a.map(x => x instanceof Error ? x + '\n' + x.stack : String(x)).join(' '));
G.console = { log, info: log, warn: log, error: log, debug: log };
G.zlib = { uncompress: b => h.inflate(U8(b)) };
G.evalLib = p => { (0, eval)(h.lib(p)); };
G.messageLoop = G.runJobs = () => h.jobs();
G.request = (o, cb) => {
	if (typeof o === 'string') o = { url: o };
	const r = h.http(String(o.method || 'GET').toUpperCase(), String(o.url), Object.entries(o.headers || {}).flat().map(String), o.body == null ? null : U8(o.body), o.timeout | 0);
	try {
		if (!r) return cb('request failed', { statusCode: 0, headers: {} }, null);
		const headers = {};
		for (let i = 0; i < r[1].length; i += 2) headers[r[1][i].toLowerCase()] = r[1][i + 1];
		const bytes = new Uint8Array(r[2]);
		cb(null, { statusCode: r[0], headers }, o.raw ? bytes : h.text(bytes));
	} catch (e) { log(e); }
};
const entity = s => s.replace(/&(?:#x([0-9a-f]+)|#(\d+)|(amp|lt|gt|quot|apos));/gi, (_, x, d, n) => n ? { amp: '&', lt: '<', gt: '>', quot: '"', apos: "'" }[n.toLowerCase()] : String.fromCodePoint(x ? parseInt(x, 16) : +d));
class Node {
	constructor(name, attrs, text) { this.name = name; this.attrs = attrs || {}; this.text = text; this.kids = []; }
	all(name, out) { for (const k of this.kids) { if (k.name === name) out.push(k); k.all(name, out); } return out; }
	findElement(name) { const r = this.all(name, new List()); return r.length ? r : null; }
	getAttr(k) { return this.attrs[k] ?? null; }
	getFirstChild() { return this.kids[0] ?? null; }
	getCDATA() { return this.text ?? null; }
	getText() { return this.text ?? this.kids.map(k => k.getText()).join(''); }
}
class List extends Array { // scripts both iterate a findElement result and use it as its first node
	findElement(n) { return this[0].findElement(n); }
	getAttr(k) { return this[0].getAttr(k); }
	getFirstChild() { return this[0].getFirstChild(); }
	getCDATA() { return this[0].getCDATA(); }
	getText() { return this[0].getText(); }
}
G.mxml = { MXML_DESCEND: 1, MXML_DESCEND_FIRST: -1, MXML_NO_DESCEND: 0, loadString(s) {
	const top = new Node(''), open = [top];
	const re = /<!--[^]*?-->|<!\[CDATA\[([^]*?)\]\]>|<[?!][^>]*>|<\/([^\s>]+)\s*>|<([^\s\/>!?]+)((?:\s+[^\s=\/>]+\s*=\s*(?:"[^"]*"|'[^']*'))*)\s*(\/?)>|([^<]+)/g;
	for (let m; m = re.exec(s);) {
		const cur = open[open.length - 1];
		if (m[1] !== undefined) cur.kids.push(new Node('', null, m[1]));
		else if (m[2]) { const i = open.findLastIndex(n => n.name === m[2]); if (i > 0) open.length = i; }
		else if (m[3]) {
			const a = {};
			for (const x of m[4].matchAll(/([^\s=]+)\s*=\s*(?:"([^"]*)"|'([^']*)')/g)) a[x[1]] = entity(x[2] ?? x[3]);
			const n = new Node(m[3], a);
			cur.kids.push(n);
			if (!m[5]) open.push(n);
		} else if (m[6] && m[6].trim()) cur.kids.push(new Node('', null, entity(m[6])));
	}
	return top.kids.some(k => k.name) ? top : null;
} };
let parsers, svc;
const parse = l => {
	parsers ??= h.parsers().map(p => { const c = {}; p.getConfig(c); return [String(c.fileType || '').toLowerCase(), p]; });
	const p = parsers.find(x => x[0] === String(l.fileType).toLowerCase());
	if (!p) return log('no parser for ' + l.fileType), '';
	const c = { ...l, lyricText: '' };
	p[1].parseLyric(c);
	return c.lyricText;
};
const data = () => svc ??= JSON.parse(h.load() || '{}');
const man = {
	createLyric: () => ({ title: '', artist: '', album: '', lyricText: '', lyricData: null, fileType: '', location: '' }),
	addLyric(l) { try { h.add(String(l.title || ''), String(l.artist || ''), String((l.lyricData && l.fileType ? parse(l) : l.lyricText) || '')); } catch (e) { log(e); } },
	checkAbort: () => h.stop(),
	getSvcData: k => data()[k] ?? '',
	setSvcData(k, v) { data()[k] = v; h.save(JSON.stringify(svc)); },
};
return (script, meta) => {
	const cfg = {};
	script.getConfig?.(cfg);
	if (cfg.useRawMeta) meta.title = meta.rawTitle, meta.artist = meta.rawArtist;
	return script.getLyrics(meta, man);
};
}))JS";

class ScriptRun {
	using Str = std::wstring;
	ScriptEnv& env;
	JSRuntime* rt;
	JSContext* ctx = nullptr;

	Str Text(JSValueConst v)
	{
		size_t n = 0;
		auto p = JS_ToCStringLenUTF16(ctx, &n, v);
		if (!p) return L"";
		Str r((const wchar_t*)p, n);
		JS_FreeCStringUTF16(ctx, p);
		return r;
	}
	std::string Bytes(JSValueConst v)
	{
		size_t n = 0;
		auto p = JS_GetUint8Array(ctx, &n, v);
		return p ? std::string((const char*)p, n) : "";
	}
	JSValue New(const Str& s) { return JS_NewStringUTF16(ctx, (const uint16_t*)s.data(), s.size()); }
	JSValue NewBuffer(const std::string& s) { return JS_NewArrayBufferCopy(ctx, (const uint8_t*)s.data(), s.size()); }
	static std::string Utf8(const Str& s)
	{
		std::string u(s.size() * 3, 0);
		u.resize(WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), u.data(), (int)u.size(), nullptr, nullptr));
		return u;
	}
	static std::string Read(const std::filesystem::path& p)
	{
		std::ifstream f(p, std::ios::binary);
		std::string s(std::istreambuf_iterator<char>(f), {});
		return s.starts_with("\xEF\xBB\xBF") ? s.substr(3) : s;
	}
	std::filesystem::path DataFile() const { return env.root / L"data" / env.file.stem().concat(L".json"); }

	void LogError(JSValue e) // takes ownership
	{
		JSValue stack = JS_GetPropertyStr(ctx, e, "stack");
		ScriptLog(env, Text(e) + (JS_IsString(stack) ? L"\n" + Text(stack) : L""));
		JS_FreeValue(ctx, stack), JS_FreeValue(ctx, e);
		JS_FreeValue(ctx, JS_GetException(ctx));
	}
	void Jobs()
	{
		JSContext* c;
		for (int r; (r = JS_ExecutePendingJob(rt, &c)) != 0;)
			if (r < 0) { if (env.stop()) return; LogError(JS_GetException(ctx)); }
	}
	JSValue Load(const std::filesystem::path& p) // module namespace, or undefined
	{
		std::string src = Read(p), name = Utf8(p.generic_wstring());
		JSValue f = JS_Eval(ctx, src.c_str(), src.size(), name.c_str(), JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
		if (JS_IsException(f)) return LogError(JS_GetException(ctx)), JS_UNDEFINED;
		auto mod = (JSModuleDef*)JS_VALUE_GET_PTR(f);
		JSValue r = JS_EvalFunction(ctx, f);
		if (JS_IsException(r)) return LogError(JS_GetException(ctx)), JS_UNDEFINED;
		Jobs();
		bool ok = JS_PromiseState(ctx, r) != JS_PROMISE_REJECTED;
		if (!ok) LogError(JS_PromiseResult(ctx, r));
		JS_FreeValue(ctx, r);
		return ok ? JS_GetModuleNamespace(ctx, mod) : JS_UNDEFINED;
	}

	// Host functions, called from JavaScript as h.<name>.
	using Args = JSValueConst*;
	JSValue hBytes(Args a) { return NewBuffer(Utf8(Text(a[0]))); }
	JSValue hText(Args a) { return New(env.decode(Bytes(a[0]))); }
	JSValue hLog(Args a) { return ScriptLog(env, Text(a[0])), JS_UNDEFINED; }
	JSValue hStop(Args) { return JS_NewBool(ctx, env.stop()); }
	JSValue hJobs(Args) { return Jobs(), JS_UNDEFINED; }
	JSValue hLib(Args a) { return New(env.decode(Read(env.root / L"lib" / Text(a[0])))); }
	JSValue hLoad(Args) { return New(env.decode(Read(DataFile()))); }
	JSValue hSave(Args a)
	{
		std::error_code ec;
		std::filesystem::create_directories(DataFile().parent_path(), ec);
		std::ofstream(DataFile(), std::ios::binary) << Utf8(Text(a[0]));
		return JS_UNDEFINED;
	}
	JSValue hInflate(Args a)
	{
		std::string in = Bytes(a[0]), out = Inflate((const uint8_t*)in.data(), in.size());
		return out.empty() ? JS_NULL : NewBuffer(out);
	}
	JSValue hAdd(Args a) { return env.add(Text(a[0]), Text(a[1]), Text(a[2])), JS_UNDEFINED; }
	JSValue hParsers(Args)
	{
		JSValue arr = JS_NewArray(ctx);
		std::error_code ec;
		uint32_t n = 0;
		for (std::filesystem::directory_iterator i(env.root / L"parser", ec), end; !ec && i != end; i.increment(ec))
			if (i->path().extension() == L".js")
				if (JSValue m = Load(i->path()); !JS_IsUndefined(m)) JS_SetPropertyUint32(ctx, arr, n++, m);
		return arr;
	}
	JSValue hHttp(Args a)
	{
		std::vector<std::pair<Str, Str>> headers;
		auto item = [&](uint32_t i) { JSValue v = JS_GetPropertyUint32(ctx, a[2], i); Str s = Text(v); JS_FreeValue(ctx, v); return s; };
		int64_t len = 0;
		JS_GetLength(ctx, a[2], &len);
		for (uint32_t i = 0; i + 1 < len; i += 2) headers.push_back({ item(i), item(i + 1) });
		int timeout = 0;
		JS_ToInt32(ctx, &timeout, a[4]);
		if (env.stop()) return JS_NULL;
		HttpReply r = env.http(Text(a[0]), Text(a[1]), headers, JS_IsNull(a[3]) ? "" : Bytes(a[3]), timeout > 0 ? timeout : 8000);
		if (!r.status) return JS_NULL;
		JSValue out = JS_NewArray(ctx), hs = JS_NewArray(ctx);
		uint32_t n = 0;
		for (auto& [k, v] : r.headers) JS_SetPropertyUint32(ctx, hs, n++, New(k)), JS_SetPropertyUint32(ctx, hs, n++, New(v));
		JS_SetPropertyUint32(ctx, out, 0, JS_NewInt32(ctx, r.status));
		JS_SetPropertyUint32(ctx, out, 1, hs);
		JS_SetPropertyUint32(ctx, out, 2, NewBuffer(r.body));
		return out;
	}
	static ScriptRun& Self(JSContext* c) { return *(ScriptRun*)JS_GetContextOpaque(c); }
	template <JSValue (ScriptRun::*F)(Args)> static JSValue Call(JSContext* c, JSValueConst, int, Args a)
	{
		try { return (Self(c).*F)(a); } // C++ exceptions must not unwind through the C engine
		catch (...) { return JS_ThrowInternalError(c, "host function failed"); }
	}
	static JSValue Qrc(JSContext* c, JSValueConst, int, Args a)
	{
		size_t n = 0;
		auto p = JS_GetArrayBuffer(c, &n, a[0]);
		if (!p) return JS_EXCEPTION;
		try { std::string s = DecodeQrc(p, n); return JS_NewArrayBufferCopy(c, (const uint8_t*)s.data(), s.size()); }
		catch (...) { return JS_NULL; }
	}
	static char* Normalize(JSContext* c, const char* base, const char* name, void*)
	{
		try {
			std::filesystem::path n = Self(c).env.decode(name), b = Self(c).env.decode(base);
			std::string r = Utf8(((*name == '.' ? b.parent_path() : Self(c).env.root / L"lib") / n).lexically_normal().generic_wstring());
			return js_strdup(c, r.c_str());
		} catch (...) { return JS_ThrowInternalError(c, "bad module name"), nullptr; }
	}
	static JSModuleDef* Module(JSContext* c, const char* name, void*)
	{
		try {
			std::filesystem::path p = Self(c).env.decode(name);
			if (p.filename() == L"parser_ext.so") { // ESLyric's own is a 64-bit DLL; same function, built in
				auto m = JS_NewCModule(c, name, [](JSContext* c, JSModuleDef* m) { return JS_SetModuleExport(c, m, "decodeQrc", JS_NewCFunction(c, Qrc, "decodeQrc", 1)); });
				if (m) JS_AddModuleExport(c, m, "decodeQrc");
				return m;
			}
			if (std::error_code ec; !std::filesystem::is_regular_file(p, ec)) return JS_ThrowReferenceError(c, "module not found: %s", name), nullptr;
			std::string src = Read(p);
			JSValue f = JS_Eval(c, src.c_str(), src.size(), name, JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
			if (JS_IsException(f)) return nullptr;
			auto m = (JSModuleDef*)JS_VALUE_GET_PTR(f);
			JS_FreeValue(c, f);
			return m;
		} catch (...) { return JS_ThrowInternalError(c, "module failed"), nullptr; }
	}

public:
	ScriptRun(ScriptEnv& e) : env(e), rt(JS_NewRuntime())
	{
		if (!rt || !(ctx = JS_NewContext(rt))) return;
		JS_SetContextOpaque(ctx, this);
		JS_SetMemoryLimit(rt, 64 << 20);
		JS_SetMaxStackSize(rt, 384 << 10); // the host's threads have 1 MB
		JS_SetInterruptHandler(rt, [](JSContext*, void* p) -> int { return ((ScriptRun*)p)->env.stop(); }, this);
		JS_SetModuleLoaderFunc(rt, Normalize, Module, nullptr);
	}
	~ScriptRun()
	{
		if (ctx) JS_FreeContext(ctx);
		if (rt) JS_FreeRuntime(rt);
	}
	ScriptRun(const ScriptRun&) = delete;

	void Run()
	{
		if (!ctx) return;
		JSValue h = JS_NewObject(ctx), meta = JS_NewObject(ctx);
		const std::tuple<const char*, JSCFunction*, int> fns[] = {
			{ "bytes", Call<&ScriptRun::hBytes>, 1 }, { "text", Call<&ScriptRun::hText>, 1 }, { "log", Call<&ScriptRun::hLog>, 1 }, { "stop", Call<&ScriptRun::hStop>, 0 },
			{ "jobs", Call<&ScriptRun::hJobs>, 0 }, { "lib", Call<&ScriptRun::hLib>, 1 }, { "load", Call<&ScriptRun::hLoad>, 0 }, { "save", Call<&ScriptRun::hSave>, 1 },
			{ "inflate", Call<&ScriptRun::hInflate>, 1 }, { "add", Call<&ScriptRun::hAdd>, 3 }, { "parsers", Call<&ScriptRun::hParsers>, 0 }, { "http", Call<&ScriptRun::hHttp>, 5 } };
		for (auto& [n, f, c] : fns) JS_SetPropertyStr(ctx, h, n, JS_NewCFunction(ctx, f, n, c));
		const std::pair<const char*, const Str*> fields[] = { { "title", &env.title }, { "artist", &env.artist }, { "rawTitle", &env.rawTitle }, { "rawArtist", &env.rawArtist }, { "album", &env.album }, { "rawAlbum", &env.album }, { "path", &env.path } };
		for (auto& [n, v] : fields) JS_SetPropertyStr(ctx, meta, n, New(*v));
		JS_SetPropertyStr(ctx, meta, "duration", JS_NewFloat64(ctx, env.seconds));
		JSValue make = JS_Eval(ctx, kPrelude, sizeof kPrelude - 1, "prelude", JS_EVAL_TYPE_GLOBAL), run = JS_Call(ctx, make, JS_UNDEFINED, 1, &h);
		JSValue script = Load(env.file); // after the prelude: scripts use the API at the top level too
		if (JS_IsUndefined(script)) { for (JSValue v : { run, make, meta, h }) JS_FreeValue(ctx, v); return; }
		JSValue args[] = { script, meta }, r = JS_IsException(run) ? JS_EXCEPTION : JS_Call(ctx, run, JS_UNDEFINED, 2, args);
		if (!JS_IsException(r)) Jobs();
		else if (!env.stop()) LogError(JS_GetException(ctx));
		if (JS_IsPromise(r) && JS_PromiseState(ctx, r) == JS_PROMISE_REJECTED) LogError(JS_PromiseResult(ctx, r));
		for (JSValue v : { r, run, make, meta, h, script }) JS_FreeValue(ctx, v);
	}
};
