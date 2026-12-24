// Rykers Mod. GPL-3.0-or-later, see LICENSE. SPDX-License-Identifier: GPL-3.0-or-later
// A small JSON reader for the files beside a map (<map>.ents.json, .sounds.json, .env.json): UTF-8, checked, never deeper than 32, never throws on a bad file.
// No game calls. Included by mapcore.h.
#pragma once
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string>
#include <utility>
#include <vector>

namespace mjson {
enum Type : uint8_t { NUL, BOOL_, NUM, STR, ARR, OBJ };
struct Value {
    Type type = NUL;
    double num = 0;
    std::string str;
    std::vector<Value> arr;
    std::vector<std::pair<std::string, Value>> obj;
    const Value* get(const char* key) const {
        if (type == OBJ)
            for (const auto& p : obj)
                if (p.first == key) return &p.second;
        return nullptr;
    }
    bool is(Type t) const { return type == t; }
    float f(const char* key, float els = 0) const { const Value* v = get(key); return v && (v->type == NUM || v->type == BOOL_) && fabs(v->num) < 1e9 ? float(v->num) : els; }
    int i(const char* key, int els = 0) const { const Value* v = get(key); return v && (v->type == NUM || v->type == BOOL_) && fabs(v->num) < 2e9 ? int(v->num) : els; }
    std::string s(const char* key) const { const Value* v = get(key); return v && v->type == STR ? v->str : std::string(); }
};
class Reader {
    const char *p, *end;
    size_t left;  // values still allowed: a small file can't ask for gigabytes
    void space() { while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) ++p; }
    bool word(const char* w) { const char* q = p; while (*w) if (q >= end || *q++ != *w++) return false; return p = q, true; }
    static void utf8(uint32_t c, std::string* s) {
        if (c < 0x80) *s += char(c);
        else if (c < 0x800) *s += char(0xC0 | c >> 6), *s += char(0x80 | (c & 63));
        else if (c < 0x10000) *s += char(0xE0 | c >> 12), *s += char(0x80 | (c >> 6 & 63)), *s += char(0x80 | (c & 63));
        else *s += char(0xF0 | c >> 18), *s += char(0x80 | (c >> 12 & 63)), *s += char(0x80 | (c >> 6 & 63)), *s += char(0x80 | (c & 63));
    }
    bool hex(uint32_t* c) {
        if (end - p < 4) return false;
        *c = 0;
        for (int k = 0; k < 4; ++k, ++p) {
            const char h = *p;
            const int v = h >= '0' && h <= '9' ? h - '0' : h >= 'a' && h <= 'f' ? h - 'a' + 10 : h >= 'A' && h <= 'F' ? h - 'A' + 10 : -1;
            if (v < 0) return false;
            *c = *c << 4 | uint32_t(v);
        }
        return true;
    }
    bool string(std::string* s) {
        for (++p; p < end; ++p) {
            if (*p == '"') return ++p, true;
            if (uint8_t(*p) < 32) return false;
            if (*p != '\\') { *s += *p; continue; }
            if (++p >= end) return false;
            switch (*p) {
                case 'n': *s += '\n'; break;
                case 't': *s += '\t'; break;
                case 'r': *s += '\r'; break;
                case 'b': *s += '\b'; break;
                case 'f': *s += '\f'; break;
                case '"': case '\\': case '/': *s += *p; break;
                case 'u': {
                    uint32_t c = 0, d = 0;
                    ++p;
                    if (!hex(&c)) return false;
                    if (c >= 0xD800 && c < 0xDC00 && end - p >= 6 && p[0] == '\\' && p[1] == 'u') {
                        p += 2;
                        if (!hex(&d)) return false;
                        c = d >= 0xDC00 && d < 0xE000 ? 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00) : 0xFFFD;
                    }
                    utf8(c, s), --p;
                    break;
                }
                default: return false;
            }
        }
        return false;
    }
    bool value(Value* v, int deep) {
        space();
        if (p >= end || deep > 32 || !left--) return false;
        if (*p == '"') return v->type = STR, string(&v->str);
        if (*p == '{' || *p == '[') {
            const bool o = *p++ == '{';
            v->type = o ? OBJ : ARR;
            space();
            if (p < end && *p == (o ? '}' : ']')) return ++p, true;
            for (;;) {
                Value* to;
                if (o) {
                    space();
                    std::string k;
                    if (p >= end || *p != '"' || !string(&k)) return false;
                    space();
                    if (p >= end || *p++ != ':') return false;
                    v->obj.emplace_back(std::move(k), Value());
                    to = &v->obj.back().second;
                } else v->arr.emplace_back(), to = &v->arr.back();
                if (!value(to, deep + 1)) return false;
                space();
                if (p >= end) return false;
                if (*p == ',') { ++p; continue; }
                return *p++ == (o ? '}' : ']');
            }
        }
        if (word("true")) return v->type = BOOL_, v->num = 1, true;
        if (word("false")) return v->type = BOOL_, true;
        if (word("null")) return true;
        char b[48];
        size_t n = 0;
        while (p < end && n < 47 && ((*p >= '0' && *p <= '9') || *p == '-' || *p == '+' || *p == '.' || *p == 'e' || *p == 'E')) b[n++] = *p++;
        b[n] = 0;
        char* stop = nullptr;
        v->type = NUM, v->num = strtod(b, &stop);
        return n && !*stop && std::isfinite(v->num);
    }
public:
    Reader(const std::string& s) : p(s.data()), end(s.data() + s.size()), left(4000000) { if (s.size() >= 3 && !s.compare(0, 3, "\xEF\xBB\xBF")) p += 3; }
    bool read(Value* v) { return value(v, 0) && (space(), p == end); }
};
inline bool parse(const std::string& s, Value* v) { return Reader(s).read(v); }
// The file is one of ours and of a version we know; else why not
inline const char* open(const std::string& s, const char* format, Value* v) {
    if (!parse(s, v) || v->type != OBJ) return "it isn't good JSON";
    if (v->s("format") != format) return "it is another kind of file";
    if (v->i("version") != 1) return "it is of a version this Sandbox doesn't know";
    return nullptr;
}
}  // namespace mjson
