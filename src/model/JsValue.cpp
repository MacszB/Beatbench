#include "model/JsValue.h"

#include <cmath>
#include <limits>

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

juce::String toJson (const juce::var& v)
{
    return juce::JSON::toString (v, juce::JSON::FormatOptions {}.withSpacing (juce::JSON::Spacing::none).withMaxDecimalPlaces (17));
}
} // namespace bb::js
