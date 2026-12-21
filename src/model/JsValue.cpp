#include "model/JsValue.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace bb::js
{
namespace
{
constexpr double nan = std::numeric_limits<double>::quiet_NaN();

double stringToNumber (const juce::String& raw)
{
    // JavaScript StringToNumber: trimmed; "" -> 0; decimal, Infinity, 0x/0o/0b.
    const auto s = raw.trim();
    if (s.isEmpty())
        return 0.0;
    if (s == "Infinity" || s == "+Infinity")
        return std::numeric_limits<double>::infinity();
    if (s == "-Infinity")
        return -std::numeric_limits<double>::infinity();

    const auto lower = s.toLowerCase();
    auto parseRadix = [] (const juce::String& digits, int radix) -> double
    {
        if (digits.isEmpty())
            return nan;
        double value = 0.0;
        for (auto c : digits)
        {
            const int d = juce::CharacterFunctions::getHexDigitValue (c);
            if (d < 0 || d >= radix)
                return nan;
            value = value * radix + d;
        }
        return value;
    };
    if (lower.startsWith ("0x")) return parseRadix (s.substring (2), 16);
    if (lower.startsWith ("0o")) return parseRadix (s.substring (2), 8);
    if (lower.startsWith ("0b")) return parseRadix (s.substring (2), 2);

    // Strict decimal literal: [+-] digits [. digits] [e [+-] digits]
    const auto* p = s.toRawUTF8();
    const char* q = p;
    if (*q == '+' || *q == '-') ++q;
    bool digits = false;
    while (*q >= '0' && *q <= '9') { ++q; digits = true; }
    if (*q == '.') { ++q; while (*q >= '0' && *q <= '9') { ++q; digits = true; } }
    if (! digits)
        return nan;
    if (*q == 'e' || *q == 'E')
    {
        ++q;
        if (*q == '+' || *q == '-') ++q;
        bool expDigits = false;
        while (*q >= '0' && *q <= '9') { ++q; expDigits = true; }
        if (! expDigits)
            return nan;
    }
    if (*q != 0)
        return nan;
    return std::strtod (p, nullptr);
}
} // namespace

juce::var object() { return juce::var (new Obj()); }

juce::var obj (std::initializer_list<std::pair<juce::Identifier, juce::var>> props)
{
    auto o = object();
    for (auto& [k, v] : props)
        set (o, k, v);
    return o;
}

juce::var array (juce::Array<juce::var> items) { return juce::var (items); }

bool isObject (const juce::var& v) { return v.getDynamicObject() != nullptr && ! v.isArray(); }
bool isArray (const juce::var& v) { return v.isArray(); }
bool isNullish (const juce::var& v) { return v.isVoid() || v.isUndefined(); }

bool truthy (const juce::var& v)
{
    if (isNullish (v)) return false;
    if (v.isBool()) return static_cast<bool> (v);
    if (v.isInt() || v.isInt64() || v.isDouble())
    {
        const double d = static_cast<double> (v);
        return d != 0.0 && ! std::isnan (d);
    }
    if (v.isString()) return v.toString().isNotEmpty();
    return true; // objects, arrays, functions
}

juce::var get (const juce::var& obj, const juce::Identifier& key)
{
    if (auto* o = obj.getDynamicObject())
        return o->getProperty (key);
    return {};
}

bool has (const juce::var& obj, const juce::Identifier& key)
{
    if (auto* o = obj.getDynamicObject())
        return o->hasProperty (key);
    return false;
}

void set (const juce::var& obj, const juce::Identifier& key, const juce::var& value)
{
    if (auto* o = obj.getDynamicObject())
        o->setProperty (key, value);
}

void remove (const juce::var& obj, const juce::Identifier& key)
{
    if (auto* o = obj.getDynamicObject())
        o->removeProperty (key);
}

void setIfNullish (const juce::var& obj, const juce::Identifier& key, const juce::var& value)
{
    if (isNullish (get (obj, key)))
        set (obj, key, value);
}

double toNumber (const juce::var& v)
{
    if (v.isUndefined()) return nan;
    if (v.isVoid()) return 0.0; // a JSON null held as a value
    if (v.isBool()) return static_cast<bool> (v) ? 1.0 : 0.0;
    if (v.isInt() || v.isInt64() || v.isDouble()) return static_cast<double> (v);
    if (v.isString()) return stringToNumber (v.toString());
    if (v.isArray())
    {
        // [] -> 0, [x] -> +x, longer -> NaN (via Array.prototype.toString)
        if (v.size() == 0) return 0.0;
        if (v.size() == 1) return toNumber (v[0]);
        return nan;
    }
    return nan;
}

double toNumber (const juce::var& obj, const juce::Identifier& key)
{
    if (! has (obj, key))
        return nan;                // undefined
    return toNumber (get (obj, key)); // a present null is 0
}

double clamp (double v, double lo, double hi)
{
    if (std::isnan (v) || std::isnan (lo) || std::isnan (hi))
        return nan;
    return std::max (lo, std::min (hi, v));
}

juce::var shallowCopy (const juce::var& obj)
{
    if (! isObject (obj))
        return {};
    auto copy = object();
    spreadInto (copy, obj);
    return copy;
}

void spreadInto (const juce::var& target, const juce::var& source)
{
    auto* t = target.getDynamicObject();
    auto* s = source.getDynamicObject();
    if (t == nullptr || s == nullptr || source.isArray())
        return;
    for (auto& p : s->getProperties())
        t->setProperty (p.name, p.value);
}

juce::var deepCopy (const juce::var& v)
{
    if (v.isArray())
    {
        juce::Array<juce::var> items;
        for (auto& item : *v.getArray())
            items.add (deepCopy (item));
        return items;
    }
    if (auto* o = v.getDynamicObject())
    {
        auto copy = object();
        for (auto& p : o->getProperties())
            copy.getDynamicObject()->setProperty (p.name, deepCopy (p.value));
        return copy;
    }
    return v;
}

bool deepEqual (const juce::var& a, const juce::var& b, juce::String* where)
{
    auto fail = [where] (const juce::String& what) { if (where != nullptr) *where = what; return false; };

    const bool aNum = a.isInt() || a.isInt64() || a.isDouble();
    const bool bNum = b.isInt() || b.isInt64() || b.isDouble();
    if (aNum || bNum)
    {
        if (! (aNum && bNum)) return fail (a.toString() + " vs " + b.toString());
        const double x = a, y = b;
        return x == y || (std::isnan (x) && std::isnan (y)) ? true : fail (juce::String (x, 17) + " vs " + juce::String (y, 17));
    }
    if (a.isArray() || b.isArray())
    {
        if (! (a.isArray() && b.isArray())) return fail ("array vs non-array");
        if (a.size() != b.size()) return fail ("array length " + juce::String (a.size()) + " vs " + juce::String (b.size()));
        for (int i = 0; i < a.size(); ++i)
        {
            juce::String inner;
            if (! deepEqual (a[i], b[i], &inner)) return fail ("[" + juce::String (i) + "] " + inner);
        }
        return true;
    }
    auto* oa = a.getDynamicObject();
    auto* ob = b.getDynamicObject();
    if (oa != nullptr || ob != nullptr)
    {
        if (oa == nullptr || ob == nullptr) return fail ("object vs non-object");
        const auto& pa = oa->getProperties();
        const auto& pb = ob->getProperties();
        for (auto& p : pa)
            if (! pb.contains (p.name)) return fail ("." + p.name.toString() + " only on the left");
        for (auto& p : pb)
            if (! pa.contains (p.name)) return fail ("." + p.name.toString() + " only on the right");
        for (auto& p : pa)
        {
            juce::String inner;
            if (! deepEqual (p.value, *pb.getVarPointer (p.name), &inner)) return fail ("." + p.name.toString() + " " + inner);
        }
        return true;
    }
    if (isNullish (a) || isNullish (b))
        return isNullish (a) && isNullish (b) ? true : fail ("null vs " + (isNullish (a) ? b : a).toString());
    if (a.isBool() || b.isBool())
        return a.isBool() && b.isBool() && static_cast<bool> (a) == static_cast<bool> (b) ? true : fail ("bool differs");
    return a.toString() == b.toString() ? true : fail ("'" + a.toString() + "' vs '" + b.toString() + "'");
}

bool looseEquals (const juce::var& a, const juce::var& b)
{
    if (isNullish (a) || isNullish (b))
        return isNullish (a) && isNullish (b);
    const bool aNum = a.isInt() || a.isInt64() || a.isDouble() || a.isBool();
    const bool bNum = b.isInt() || b.isInt64() || b.isDouble() || b.isBool();
    if (a.isString() && b.isString())
        return a.toString() == b.toString();
    if ((aNum || a.isString()) && (bNum || b.isString()))
        return toNumber (a) == toNumber (b); // NaN never equals
    if (a.getDynamicObject() != nullptr || b.getDynamicObject() != nullptr || a.isArray() || b.isArray())
        return a.getDynamicObject() == b.getDynamicObject() && a.getArray() == b.getArray();
    return false;
}

double jsRound (double v)
{
    if (! std::isfinite (v))
        return v;
    const double r = std::floor (v);
    return v - r >= 0.5 ? r + 1.0 : r;
}

juce::String numberToString (double v)
{
    if (std::isnan (v)) return "NaN";
    if (v == 0.0) return "0";
    if (std::isinf (v)) return v < 0 ? "-Infinity" : "Infinity";

    std::string out;
    if (v < 0) { out += '-'; v = -v; }

    // Shortest round-trip digits: "d.ddde+XX" from to_chars in scientific form.
    char buf[64];
    const auto res = std::to_chars (buf, buf + sizeof (buf), v, std::chars_format::scientific);
    const std::string sci (buf, res.ptr);
    const auto ePos = sci.find ('e');
    std::string digits;
    for (size_t i = 0; i < ePos; ++i)
        if (sci[i] != '.') digits += sci[i];
    while (digits.size() > 1 && digits.back() == '0') digits.pop_back();
    const int k = static_cast<int> (digits.size());
    const int n = std::stoi (sci.substr (ePos + 1)) + 1; // value = 0.digits * 10^n

    if (k <= n && n <= 21)
        out += digits + std::string (static_cast<size_t> (n - k), '0');
    else if (0 < n && n <= 21)
        out += digits.substr (0, static_cast<size_t> (n)) + "." + digits.substr (static_cast<size_t> (n));
    else if (-6 < n && n <= 0)
        out += "0." + std::string (static_cast<size_t> (-n), '0') + digits;
    else
    {
        out += digits.substr (0, 1);
        if (k > 1) out += "." + digits.substr (1);
        out += (n - 1 >= 0 ? "e+" : "e-") + std::to_string (std::abs (n - 1));
    }
    return juce::String::fromUTF8 (out.c_str(), static_cast<int> (out.size()));
}

namespace
{
struct JsonParser
{
    const std::string& s;
    size_t i = 0;
    juce::String error;

    bool fail (const juce::String& what)
    {
        if (error.isEmpty()) error = what + " at offset " + juce::String (static_cast<juce::int64> (i));
        return false;
    }
    void skipSpace() { while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i; }
    bool literal (const char* word)
    {
        const size_t len = std::strlen (word);
        if (s.compare (i, len, word) != 0) return false;
        i += len;
        return true;
    }

    static void appendUtf8 (std::string& out, juce::uint32 cp)
    {
        if (cp < 0x80) out += static_cast<char> (cp);
        else if (cp < 0x800) { out += static_cast<char> (0xC0 | (cp >> 6)); out += static_cast<char> (0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) { out += static_cast<char> (0xE0 | (cp >> 12)); out += static_cast<char> (0x80 | ((cp >> 6) & 0x3F)); out += static_cast<char> (0x80 | (cp & 0x3F)); }
        else { out += static_cast<char> (0xF0 | (cp >> 18)); out += static_cast<char> (0x80 | ((cp >> 12) & 0x3F)); out += static_cast<char> (0x80 | ((cp >> 6) & 0x3F)); out += static_cast<char> (0x80 | (cp & 0x3F)); }
    }

    bool hex4 (juce::uint32& out)
    {
        if (i + 4 > s.size()) return fail ("Bad \\u escape");
        out = 0;
        for (int k = 0; k < 4; ++k)
        {
            const int d = juce::CharacterFunctions::getHexDigitValue (static_cast<juce::juce_wchar> (static_cast<unsigned char> (s[i++])));
            if (d < 0) return fail ("Bad \\u escape");
            out = out * 16 + static_cast<juce::uint32> (d);
        }
        return true;
    }

    bool parseString (juce::String& result)
    {
        ++i; // opening quote
        std::string out;
        while (true)
        {
            if (i >= s.size()) return fail ("Unterminated string");
            const auto c = static_cast<unsigned char> (s[i]);
            if (c == '"') { ++i; break; }
            if (c < 0x20) return fail ("Control character in string");
            if (c != '\\') { out += static_cast<char> (c); ++i; continue; }
            if (++i >= s.size()) return fail ("Unterminated string");
            const char e = s[i++];
            switch (e)
            {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u':
                {
                    juce::uint32 cp = 0;
                    if (! hex4 (cp)) return false;
                    if (cp >= 0xD800 && cp < 0xDC00 && s.compare (i, 2, "\\u") == 0)
                    {
                        const size_t save = i;
                        i += 2;
                        juce::uint32 lo = 0;
                        if (! hex4 (lo)) return false;
                        if (lo >= 0xDC00 && lo < 0xE000) cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        else i = save;
                    }
                    if (cp >= 0xD800 && cp < 0xE000) cp = 0xFFFD; // a lone surrogate cannot live in UTF-8
                    appendUtf8 (out, cp);
                    break;
                }
                default: return fail ("Bad escape");
            }
        }
        result = juce::String::fromUTF8 (out.c_str(), static_cast<int> (out.size()));
        return true;
    }

    bool parseNumber (juce::var& result)
    {
        const size_t start = i;
        if (s[i] == '-') ++i;
        if (i >= s.size()) return fail ("Bad number");
        if (s[i] == '0') ++i;
        else if (s[i] >= '1' && s[i] <= '9') while (i < s.size() && std::isdigit (static_cast<unsigned char> (s[i]))) ++i;
        else return fail ("Bad number");
        if (i < s.size() && s[i] == '.')
        {
            ++i;
            if (i >= s.size() || ! std::isdigit (static_cast<unsigned char> (s[i]))) return fail ("Bad number");
            while (i < s.size() && std::isdigit (static_cast<unsigned char> (s[i]))) ++i;
        }
        if (i < s.size() && (s[i] == 'e' || s[i] == 'E'))
        {
            ++i;
            if (i < s.size() && (s[i] == '+' || s[i] == '-')) ++i;
            if (i >= s.size() || ! std::isdigit (static_cast<unsigned char> (s[i]))) return fail ("Bad number");
            while (i < s.size() && std::isdigit (static_cast<unsigned char> (s[i]))) ++i;
        }
        double d = 0.0;
        const auto r = std::from_chars (s.data() + start, s.data() + i, d);
        if (r.ec == std::errc::result_out_of_range)
            d = s[start] == '-' ? -std::numeric_limits<double>::infinity() : std::numeric_limits<double>::infinity();
        result = d;
        return true;
    }

    bool parseValue (juce::var& result, int depth)
    {
        if (depth > 512) return fail ("Nested too deeply");
        skipSpace();
        if (i >= s.size()) return fail ("Unexpected end");
        const char c = s[i];
        if (c == '{')
        {
            ++i;
            auto obj = object();
            skipSpace();
            if (i < s.size() && s[i] == '}') { ++i; result = obj; return true; }
            while (true)
            {
                skipSpace();
                if (i >= s.size() || s[i] != '"') return fail ("Expected a key");
                juce::String key;
                if (! parseString (key)) return false;
                skipSpace();
                if (i >= s.size() || s[i] != ':') return fail ("Expected ':'");
                ++i;
                juce::var value;
                if (! parseValue (value, depth + 1)) return false;
                obj.getDynamicObject()->setProperty (juce::Identifier (key.isEmpty() ? juce::String ("\x01") : key), value);
                skipSpace();
                if (i < s.size() && s[i] == ',') { ++i; continue; }
                if (i < s.size() && s[i] == '}') { ++i; break; }
                return fail ("Expected ',' or '}'");
            }
            result = obj;
            return true;
        }
        if (c == '[')
        {
            ++i;
            juce::Array<juce::var> items;
            skipSpace();
            if (i < s.size() && s[i] == ']') { ++i; result = items; return true; }
            while (true)
            {
                juce::var value;
                if (! parseValue (value, depth + 1)) return false;
                items.add (value);
                skipSpace();
                if (i < s.size() && s[i] == ',') { ++i; continue; }
                if (i < s.size() && s[i] == ']') { ++i; break; }
                return fail ("Expected ',' or ']'");
            }
            result = items;
            return true;
        }
        if (c == '"') { juce::String str; if (! parseString (str)) return false; result = str; return true; }
        if (c == '-' || (c >= '0' && c <= '9')) return parseNumber (result);
        if (literal ("true")) { result = true; return true; }
        if (literal ("false")) { result = false; return true; }
        if (literal ("null")) { result = juce::var(); return true; }
        return fail ("Unexpected character");
    }
};

void appendJsonString (std::string& out, const juce::String& str)
{
    out += '"';
    const auto* p = str.toRawUTF8();
    for (; *p != 0; ++p)
    {
        const auto c = static_cast<unsigned char> (*p);
        switch (c)
        {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20)
                {
                    char hex[8];
                    std::snprintf (hex, sizeof (hex), "\\u%04x", c);
                    out += hex;
                }
                else
                {
                    out += static_cast<char> (c);
                }
        }
    }
    out += '"';
}

// Integer-like key ("0", "17", below 2^32 - 1): JavaScript lists these first, ascending.
bool arrayIndexKey (const juce::String& key, juce::uint32& index)
{
    if (key.isEmpty() || key.length() > 10 || ! key.containsOnly ("0123456789") || (key.length() > 1 && key[0] == '0'))
        return false;
    const auto value = key.getLargeIntValue();
    if (value >= 4294967295LL)
        return false;
    index = static_cast<juce::uint32> (value);
    return true;
}

void appendJson (std::string& out, const juce::var& v)
{
    if (v.isUndefined() || v.isVoid()) { out += "null"; return; }
    if (v.isBool()) { out += static_cast<bool> (v) ? "true" : "false"; return; }
    if (v.isInt() || v.isInt64() || v.isDouble())
    {
        const double d = v;
        out += std::isfinite (d) ? numberToString (d).toStdString() : "null";
        return;
    }
    if (v.isString()) { appendJsonString (out, v.toString()); return; }
    if (v.isArray())
    {
        out += '[';
        bool first = true;
        for (auto& item : *v.getArray())
        {
            if (! first) out += ',';
            first = false;
            appendJson (out, item); // undefined in an array is written as null
        }
        out += ']';
        return;
    }
    if (auto* o = v.getDynamicObject())
    {
        std::vector<std::pair<juce::uint32, int>> indexKeys;
        std::vector<int> otherKeys;
        const auto& props = o->getProperties();
        for (int k = 0; k < props.size(); ++k)
        {
            if (props.getValueAt (k).isUndefined() || props.getValueAt (k).isMethod())
                continue; // JSON.stringify drops undefined and functions
            juce::uint32 index = 0;
            if (arrayIndexKey (props.getName (k).toString(), index)) indexKeys.emplace_back (index, k);
            else otherKeys.push_back (k);
        }
        std::sort (indexKeys.begin(), indexKeys.end());
        out += '{';
        bool first = true;
        auto writeKey = [&] (int k)
        {
            if (! first) out += ',';
            first = false;
            auto name = props.getName (k).toString();
            appendJsonString (out, name == "\x01" ? juce::String() : name);
            out += ':';
            appendJson (out, props.getValueAt (k));
        };
        for (auto& [index, k] : indexKeys) writeKey (k);
        for (auto k : otherKeys) writeKey (k);
        out += '}';
        return;
    }
    out += "null";
}
} // namespace

juce::Result parseJson (const juce::String& text, juce::var& result)
{
    const std::string utf8 = text.toStdString();
    JsonParser parser { utf8 };
    juce::var value;
    if (! parser.parseValue (value, 0))
        return juce::Result::fail (parser.error);
    parser.skipSpace();
    if (parser.i != utf8.size())
        return juce::Result::fail ("Unexpected text after the JSON at offset " + juce::String (static_cast<juce::int64> (parser.i)));
    result = value;
    return juce::Result::ok();
}

juce::String toJson (const juce::var& v)
{
    std::string out;
    appendJson (out, v);
    return juce::String::fromUTF8 (out.c_str(), static_cast<int> (out.size()));
}
} // namespace bb::js
