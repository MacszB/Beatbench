#pragma once

#include <juce_core/juce_core.h>

#include <functional>

// JavaScript-style helpers on juce::var, so the web app's model code (core.js)
// ports line for line. A parsed JSON `null` and a missing key are both a void
// var in JUCE; where JavaScript tells them apart (`+null` is 0, `+undefined`
// is NaN) the helpers look at whether the key is present.
namespace bb::js
{
using Obj = juce::DynamicObject;

juce::var object();                                    // {}
juce::var obj (std::initializer_list<std::pair<juce::Identifier, juce::var>> props); // {k: v, ...} in order
juce::var array (juce::Array<juce::var> items = {});   // [...]

bool isObject (const juce::var& v);                    // plain object (not an array)
bool isArray (const juce::var& v);
bool isNullish (const juce::var& v);                   // null or undefined
bool truthy (const juce::var& v);                      // JavaScript truthiness

// Property access; `get` on a non-object gives undefined.
juce::var get (const juce::var& obj, const juce::Identifier& key);
bool has (const juce::var& obj, const juce::Identifier& key);
void set (const juce::var& obj, const juce::Identifier& key, const juce::var& value);
void remove (const juce::var& obj, const juce::Identifier& key);

// obj.key ??= value
void setIfNullish (const juce::var& obj, const juce::Identifier& key, const juce::var& value);

// JavaScript ToNumber (`+x`) of a value, and of obj.key (absent -> NaN, null -> 0).
double toNumber (const juce::var& v);
double toNumber (const juce::var& obj, const juce::Identifier& key);

// B.clamp(v, a, b) = Math.max(a, Math.min(b, v)); NaN in, NaN out (like JavaScript).
double clamp (double v, double lo, double hi);

// A shallow copy of an object (properties in order); undefined for non-objects.
juce::var shallowCopy (const juce::var& obj);

// {...target, ...source}: copies source's own properties onto target (in place).
// Non-objects (undefined, null, numbers) spread nothing, as in JavaScript.
void spreadInto (const juce::var& target, const juce::var& source);

// A deep copy (objects and arrays are copied, not shared).
juce::var deepCopy (const juce::var& v);

// Deep equality for tests: numbers compare by value (int 1 == double 1.0),
// object keys in any order.
bool deepEqual (const juce::var& a, const juce::var& b, juce::String* whereDifferent = nullptr);

// JavaScript `a == b` for the values JSON can hold.
bool looseEquals (const juce::var& a, const juce::var& b);

// Math.round: halves round towards +infinity.
double jsRound (double v);

// ECMAScript Number::toString(10), as JSON.stringify prints finite numbers.
juce::String numberToString (double v);

// JSON.parse: every number becomes a double, null a void var; objects keep their
// key order. Fails with a message naming the offset.
juce::Result parseJson (const juce::String& text, juce::var& result);

// JSON.stringify(v) (compact), byte for byte: integer-like keys first, absent
// (undefined) properties never written, NaN and Infinity written as null.
juce::String toJson (const juce::var& v);
} // namespace bb::js
