#include "graph/Formula.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

namespace bb::graph
{
namespace
{
enum Op : int
{
    number, theX, theT, slider, bpm, lineRef,
    neg, add, sub, mul, div, power, modulo,
    less, lessEq, more, moreEq, equal, notEqual, both, either,
    where, choose, call
};
enum Fn : int
{
    fSin, fCos, fTan, fAsin, fAcos, fAtan, fSinh, fCosh, fTanh, fExp, fLn, fLog, fSqrt, fAbs, fFloor, fCeil, fRound, fFrac, fSign, fSaw, fTri, fSquare,
    fMin, fMax, fMod, fClamp, fIf, fRand, fNoise, fPick, fHit, fEuclid, fSince
};
struct Name { const char* text; int fn; int least, most; };
constexpr int many = 200;
const Name functions[] { { "sin", fSin, 1, 1 }, { "cos", fCos, 1, 1 }, { "tan", fTan, 1, 1 }, { "asin", fAsin, 1, 1 }, { "arcsin", fAsin, 1, 1 }, { "acos", fAcos, 1, 1 },
                         { "arccos", fAcos, 1, 1 }, { "atan", fAtan, 1, 1 }, { "arctan", fAtan, 1, 1 }, { "sinh", fSinh, 1, 1 }, { "cosh", fCosh, 1, 1 }, { "tanh", fTanh, 1, 1 },
                         { "exp", fExp, 1, 1 }, { "ln", fLn, 1, 1 }, { "log", fLog, 1, 1 }, { "sqrt", fSqrt, 1, 1 }, { "abs", fAbs, 1, 1 }, { "floor", fFloor, 1, 1 },
                         { "ceil", fCeil, 1, 1 }, { "round", fRound, 1, 1 }, { "frac", fFrac, 1, 1 }, { "fract", fFrac, 1, 1 }, { "sign", fSign, 1, 1 }, { "sgn", fSign, 1, 1 },
                         { "saw", fSaw, 1, 1 }, { "tri", fTri, 1, 1 }, { "square", fSquare, 1, 1 }, { "min", fMin, 1, many }, { "max", fMax, 1, many }, { "mod", fMod, 2, 2 },
                         { "clamp", fClamp, 3, 3 }, { "if", fIf, 2, 3 }, { "rand", fRand, 1, 1 }, { "random", fRand, 1, 1 }, { "noise", fNoise, 1, 1 }, { "pick", fPick, 2, many },
                         { "hit", fHit, 2, many }, { "euclid", fEuclid, 3, 3 }, { "since", fSince, 2, many } };

struct Node
{
    int op = number, arg = 0;
    double value = 0;
    std::vector<std::shared_ptr<Node>> in;
};
using N = std::shared_ptr<Node>;
N node (int op, std::vector<N> in = {}, int arg = 0, double value = 0) { return std::make_shared<Node> (Node { op, arg, value, std::move (in) }); }
bool isRule (const N& n) { return (n->op >= less && n->op <= either) || (n->op == call && (n->arg == fHit || n->arg == fEuclid)); }

struct Trouble { juce::String text; };

class Reader
{
public:
    Reader (const juce::String& text, int line) : myLine (line)
    {
        const auto small = text.toLowerCase(); // (kept here: the pointer only points into it)
        for (auto p = small.getCharPointer(); ! p.isEmpty(); ++p)
            s.push_back (*p);
        // what the same sign looks like when it is pasted from a page
        std::vector<juce::juce_wchar> to;
        for (const auto c : s)
            switch (c)
            {
                case 0x2212: case 0x2013: to.push_back ('-'); break;
                case 0xb7: case 0xd7: case 0x2217: case 0x22c5: to.push_back ('*'); break;
                case 0xf7: to.push_back ('/'); break;
                case 0x2264: to.push_back ('<'); to.push_back ('='); break;
                case 0x2265: to.push_back ('>'); to.push_back ('='); break;
                case 0x2260: to.push_back ('!'); to.push_back ('='); break;
                default: to.push_back (c);
            }
        s = std::move (to);
        // "y =", "y3 =" and "f(x) =" in front
        for (size_t i = 0; i < s.size(); ++i)
            if (s[i] == '=' && (i == 0 || (s[i - 1] != '<' && s[i - 1] != '>' && s[i - 1] != '!' && s[i - 1] != '=')) && (i + 1 >= s.size() || s[i + 1] != '='))
            {
                juce::String left;
                for (size_t k = 0; k < i; ++k)
                    if (s[k] != ' ')
                        left << juce::String::charToString (s[k]);
                if (left == "f(x)" || left == "v" || (left.startsWithChar ('y') && left.substring (1).containsOnly ("0123456789")))
                    at = i + 1;
                break;
            }
    }

    N read()
    {
        auto n = expression();
        skip();
        if (at < s.size())
        {
            if (s[at] == ',' && at > 0 && digit (s[at - 1]) && at + 1 < s.size() && digit (s[at + 1]))
                throw Trouble { "Write decimals with a point: 0.5" };
            if (s[at] == ')' || s[at] == '}' || s[at] == ']')
                throw Trouble { "There is one closing bracket too many" };
            throw Trouble { "I can't read this from \"" + rest() + "\"" };
        }
        return n;
    }
    bool nothing() { skip(); return at >= s.size(); }

private:
    static bool digit (juce::juce_wchar c) { return c >= '0' && c <= '9'; }
    static bool letter (juce::juce_wchar c) { return c >= 'a' && c <= 'z'; }
    void skip() { while (at < s.size() && (s[at] == ' ' || s[at] == '\t' || s[at] == '\n' || s[at] == '\r' || s[at] == 0xa0)) ++at; }
    juce::juce_wchar peek() { skip(); return at < s.size() ? s[at] : 0; }
    bool take (juce::juce_wchar c) { if (peek() != c) return false; ++at; return true; }
    juce::String rest() const
    {
        juce::String r;
        for (size_t i = at; i < s.size() && i < at + 12; ++i)
            r << juce::String::charToString (s[i]);
        return r;
    }
    void need (juce::juce_wchar c)
    {
        if (! take (c))
            throw Trouble { "There is a " + juce::String::charToString (c) + " missing" + (peek() != 0 ? " before \"" + rest() + "\"" : juce::String (" at the end")) };
    }
    // the longest name that starts here ("4pix" is 4 * pi * x, "asin" isn't a * sin)
    juce::String word()
    {
        skip();
        static const char* const others[] { "pi", "tau", "phi", "e", "x", "t", "a", "b", "c", "d", "bpm", "and", "or", "in" };
        juce::String best;
        const auto fits = [&] (const char* w)
        {
            const juce::String t (w);
            if (t.length() <= best.length() || at + static_cast<size_t> (t.length()) > s.size())
                return;
            for (int i = 0; i < t.length(); ++i)
                if (s[at + static_cast<size_t> (i)] != t[i])
                    return;
            best = t;
        };
        for (auto& f : functions)
            fits (f.text);
        for (auto* w : others)
            fits (w);
        return best;
    }
    bool takeWord (const char* w)
    {
        if (word() != w)
            return false;
        at += std::char_traits<char>::length (w);
        return true;
    }
    bool isInfixMod()
    {
        if (word() != "mod")
            return false;
        size_t k = at + 3;
        while (k < s.size() && s[k] == ' ')
            ++k;
        return ! (k < s.size() && s[k] == '(');
    }
    // something that is multiplied without a sign: "2x", "3(x+1)", "4{x}"
    bool startsOperand()
    {
        const auto c = peek();
        if (c == '|')
            return bars == 0;
        if (letter (c))
        {
            const auto w = word();
            return w != "and" && w != "or" && w != "in" && ! isInfixMod();
        }
        return digit (c) || c == '.' || c == '(' || c == '[' || c == '{' || c == 0x3c0 || c == 0x3c4 || c == 0x230a || c == 0x2308 || c == 0x221a;
    }

    N expression()
    {
        if (++deep > 60)
            throw Trouble { "This is nested too deep" };
        rules.emplace_back();
        const int hadBars = std::exchange (bars, 0);
        auto n = anyOf();
        bars = hadBars;
        for (auto& r : rules.back())
            n = node (where, { n, r });
        rules.pop_back();
        --deep;
        return n;
    }
    N anyOf()
    {
        auto n = allOf();
        while (takeWord ("or"))
            n = node (either, { n, allOf() });
        return n;
    }
    N allOf()
    {
        auto n = compared();
        while (takeWord ("and"))
            n = node (both, { n, compared() });
        return n;
    }
    std::optional<int> sign()
    {
        const auto c = peek();
        const auto next = at + 1 < s.size() ? s[at + 1] : 0;
        if (c == '<') { at += next == '=' ? 2 : 1; return next == '=' ? lessEq : less; }
        if (c == '>') { at += next == '=' ? 2 : 1; return next == '=' ? moreEq : more; }
        if (c == '=') { at += next == '=' ? 2 : 1; return equal; }
        if (c == '!' && next == '=') { at += 2; return notEqual; }
        return {};
    }
    N compared()
    {
        auto left = sum();
        N all;
        const auto join = [&all] (N r) { all = all == nullptr ? r : node (both, { all, r }); };
        for (;;)
        {
            if (peek() == 0x2208 || word() == "in") // "s in {4, 5, 12}"
            {
                at += peek() == 0x2208 ? 1 : 2;
                const bool round = take ('(');
                if (! round)
                    need ('{');
                std::vector<N> list { left };
                do
                    list.push_back (sum());
                while (take (','));
                need (round ? ')' : '}');
                N found;
                for (size_t i = 1; i < list.size(); ++i)
                {
                    auto one = node (equal, { list[0], list[i] });
                    found = found == nullptr ? one : node (either, { found, one });
                }
                join (found);
                break;
            }
            const auto op = sign();
            if (! op)
                break;
            auto right = sum();
            join (node (*op, { left, right })); // ("0 < x < 4": both)
            left = right;
        }
        return all == nullptr ? left : all;
    }
    N sum()
    {
        auto n = product();
        for (;;)
        {
            if (take ('+'))
                n = node (add, { n, product() });
            else if (take ('-'))
                n = node (sub, { n, product() });
            else
                return n;
        }
    }
    N product()
    {
        auto n = signedPart();
        for (;;)
        {
            if (take ('*'))
                n = node (mul, { n, signedPart() });
            else if (take ('/'))
                n = node (div, { n, signedPart() });
            else if (take ('%'))
                n = node (modulo, { n, signedPart() });
            else if (isInfixMod())
            {
                at += 3;
                n = node (modulo, { n, signedPart() });
            }
            else if (peek() == '{')
            {
                if (auto more2 = braces (true))
                    n = node (mul, { n, more2 });
            }
            else if (startsOperand())
                n = node (mul, { n, raised() });
            else
                return n;
        }
    }
    N signedPart()
    {
        if (take ('-'))
            return node (neg, { signedPart() });
        if (take ('+'))
            return signedPart();
        return raised();
    }
    N raised()
    {
        auto n = part();
        if (take ('^'))
            return node (power, { n, signedPart() });
        double up = 0;
        bool any = false;
        for (;; ++at)
        {
            const auto c = at < s.size() ? s[at] : 0;
            const int d = c == 0xb2 ? 2 : c == 0xb3 ? 3 : c == 0xb9 ? 1 : c == 0x2070 ? 0 : c >= 0x2074 && c <= 0x2079 ? static_cast<int> (c - 0x2070) : -1;
            if (d < 0)
                break;
            up = up * 10 + d;
            any = true;
        }
        return any ? node (power, { n, node (number, {}, 0, up) }) : n;
    }
    // {...}: after something, a rule for the whole expression (nothing comes back), or a factor
    N braces (bool after)
    {
        need ('{');
        auto first = expression();
        if (take (':'))
        {
            // {c: a, d: b, e}
            std::vector<std::pair<N, N>> cases { { first, expression() } };
            N otherwise = node (number, {}, 0, std::numeric_limits<double>::quiet_NaN());
            while (take (','))
            {
                auto n = expression();
                if (take (':'))
                    cases.emplace_back (n, expression());
                else
                {
                    otherwise = n;
                    break;
                }
            }
            need ('}');
            for (size_t i = cases.size(); i-- > 0;)
                otherwise = node (choose, { cases[i].first, cases[i].second, otherwise });
            return otherwise;
        }
        if (isRule (first))
        {
            while (take (','))
                first = node (both, { first, expression() });
            need ('}');
            if (! after)
                return node (where, { node (number, {}, 0, 1), first });
            rules.back().push_back (first);
            return nullptr;
        }
        need ('}');
        return node (call, { first }, fFrac);
    }
    N part()
    {
        const auto c = peek();
        if (c == 0)
            throw Trouble { "Something is missing at the end" };
        if (digit (c) || c == '.')
        {
            juce::String num;
            while (at < s.size() && (digit (s[at]) || s[at] == '.'))
                num << juce::String::charToString (s[at++]);
            if (num.containsOnly ("."))
                throw Trouble { "There is a point without a number" };
            if (num.indexOfChar ('.') != num.lastIndexOfChar ('.'))
                throw Trouble { "\"" + num + "\" has two points" };
            return node (number, {}, 0, num.getDoubleValue());
        }
        if (c == '(' || c == '[')
        {
            ++at;
            auto n = expression();
            need (c == '(' ? ')' : ']');
            return n;
        }
        if (c == '{')
            return braces (false);
        if (c == '|')
        {
            ++at;
            ++bars;
            auto n = sum();
            --bars;
            need ('|');
            return node (call, { n }, fAbs);
        }
        if (c == 0x230a || c == 0x2308) // floor and ceiling brackets
        {
            ++at;
            auto n = expression();
            need (c + 1);
            return node (call, { n }, c == 0x230a ? fFloor : fCeil);
        }
        if (c == 0x221a) { ++at; return node (call, { raised() }, fSqrt); }
        if (c == 0x3c0) { ++at; return node (number, {}, 0, juce::MathConstants<double>::pi); }
        if (c == 0x3c4) { ++at; return node (number, {}, 0, juce::MathConstants<double>::twoPi); }
        if (c == 'y')
        {
            ++at;
            int k = 0;
            bool any = false;
            for (; at < s.size() && ((s[at] >= 0x2080 && s[at] <= 0x2089) || digit (s[at])); ++at, any = true)
                k = std::min (1000, k * 10 + static_cast<int> (digit (s[at]) ? s[at] - '0' : s[at] - 0x2080));
            if (! any)
                throw Trouble { "y is what this line gives. Use x, or y1, y2 for the lines above" };
            if (k < 1 || k > myLine)
                throw Trouble { myLine == 0 ? juce::String ("The first line can't use another one") : "This line can use y1" + (myLine > 1 ? " to y" + juce::String (myLine) : juce::String()) + " (the lines above it)" };
            return node (lineRef, {}, k - 1);
        }
        if (! letter (c))
            throw Trouble { "Something is missing before \"" + rest() + "\"" };
        const auto w = word();
        if (w.isEmpty() || w == "and" || w == "or" || w == "in")
        {
            juce::String whole;
            for (size_t i = at; i < s.size() && (letter (s[i]) || digit (s[i])); ++i)
                whole << juce::String::charToString (s[i]);
            throw Trouble { "I don't know \"" + whole + "\"" };
        }
        at += static_cast<size_t> (w.length());
        if (w == "x") return node (theX);
        if (w == "t") return node (theT);
        if (w == "e") return node (number, {}, 0, juce::MathConstants<double>::euler);
        if (w == "pi") return node (number, {}, 0, juce::MathConstants<double>::pi);
        if (w == "tau") return node (number, {}, 0, juce::MathConstants<double>::twoPi);
        if (w == "phi") return node (number, {}, 0, 1.6180339887498949);
        if (w == "bpm") return node (bpm);
        if (w.length() == 1)
            return node (slider, {}, w[0] - 'a');
        const auto* f = std::find_if (std::begin (functions), std::end (functions), [&w] (auto& x) { return w == x.text; });
        N up;
        if (f->most == 1 && take ('^')) // "sin^2 x"
            up = part();
        std::vector<N> args;
        if (take ('('))
        {
            do
                args.push_back (expression());
            while (take (','));
            need (')');
        }
        else if (f->most == 1)
        {
            // "sin 4 pi x": everything multiplied after it, up to the next function
            if (! startsOperand() && peek() != '-')
                throw Trouble { w + " needs something to work on: " + w + "(x)" };
            const bool minus = take ('-');
            auto n = raised();
            while (startsOperand())
            {
                if (peek() == '{')
                {
                    if (auto m = braces (true))
                        n = node (mul, { n, m });
                    continue;
                }
                if (std::any_of (std::begin (functions), std::end (functions), [k = word()] (auto& x) { return k == x.text; }))
                    break;
                if (s[at] == '(' && s[at - 1] == ' ') // "sin 2x (1 - x)": the bracket isn't the sine's
                    break;
                n = node (mul, { n, raised() });
            }
            args.push_back (minus ? node (neg, { n }) : n);
        }
        else
            throw Trouble { w + " needs brackets: " + w + "(...)" };
        if (static_cast<int> (args.size()) < f->least || static_cast<int> (args.size()) > f->most)
            throw Trouble { w + (f->most == many ? " needs at least " + juce::String (f->least) + " values" : f->least == f->most ? " needs " + juce::String (f->least) + (f->least == 1 ? " value" : " values") : " needs " + juce::String (f->least) + " or " + juce::String (f->most) + " values") + ", with commas between them" };
        if (f->fn == fMod)
            return node (modulo, std::move (args));
        if (f->fn == fIf)
        {
            if (args.size() == 2)
                args.push_back (node (number, {}, 0, std::numeric_limits<double>::quiet_NaN()));
            return node (choose, std::move (args));
        }
        auto n = node (call, std::move (args), f->fn);
        return up != nullptr ? node (power, { n, up }) : n;
    }

    std::vector<juce::juce_wchar> s;
    size_t at = 0;
    int myLine = 0, bars = 0, deep = 0;
    std::vector<std::vector<N>> rules;
};

// a number from 0 to 1 that is always the same for the same whole number
double hashed (double n)
{
    auto h = static_cast<uint64_t> (static_cast<int64_t> (std::clamp (n, -1e15, 1e15))) + 0x9e3779b97f4a7c15ull;
    h = (h ^ (h >> 30)) * 0xbf58476d1ce4e5b9ull;
    h = (h ^ (h >> 27)) * 0x94d049bb133111ebull;
    return static_cast<double> ((h ^ (h >> 31)) >> 11) / 9007199254740992.0;
}
double wrapped (double a, double b) { return a - b * std::floor (a / b); }
bool same (double a, double b) { return std::abs (a - b) < 1e-9; }
} // namespace

Formula::Formula (const juce::String& text, int line)
{
    try
    {
        if (text.length() > 2000)
            throw Trouble { "This is too long" };
        Reader r (text, line);
        if (r.nothing())
            return;
        const auto top = r.read();
        int now = 0;
        const std::function<void (const Node&)> write = [&] (const Node& n)
        {
            for (auto& i : n.in)
                write (*i);
            now += 1 - static_cast<int> (n.in.size());
            depth = std::max (depth, now + static_cast<int> (n.in.size()));
            code.push_back ({ n.op, n.op == call ? n.arg | (static_cast<int> (n.in.size()) << 8) : n.arg, n.value });
            if (code.size() > 4000)
                throw Trouble { "This is too long" };
        };
        write (*top);
    }
    catch (const Trouble& t)
    {
        code.clear();
        wrong = t.text;
    }
}

bool Formula::usesSlider (int i) const
{
    return std::any_of (code.begin(), code.end(), [i] (auto& s) { return s.op == slider && s.arg == i; });
}
std::vector<int> Formula::usesLines() const
{
    std::vector<int> out;
    for (auto& s : code)
        if (s.op == lineRef && std::find (out.begin(), out.end(), s.arg) == out.end())
            out.push_back (s.arg);
    return out;
}

void Formula::run (const Inputs& in, int n, double* out) const
{
    constexpr double none = std::numeric_limits<double>::quiet_NaN();
    if (code.empty())
    {
        std::fill (out, out + n, none);
        return;
    }
    thread_local std::vector<double> stack;
    if (stack.size() < static_cast<size_t> ((depth + 1) * block))
        stack.resize (static_cast<size_t> ((depth + 1) * block));
    double* top = stack.data() - block; // the newest value's row
    const auto two = [&] (auto f)
    {
        double* a = top - block;
        for (int i = 0; i < n; ++i)
            a[i] = f (a[i], top[i]);
        top = a;
    };
    const auto one = [&] (auto f) { for (int i = 0; i < n; ++i) top[i] = f (top[i]); };
    const auto rule = [&] (auto f) { two ([f] (double a, double b) { return std::isnan (a) || std::isnan (b) ? 0.0 : f (a, b) ? 1.0 : 0.0; }); };
    for (const auto& s : code)
    {
        switch (s.op)
        {
            case number: top += block; std::fill (top, top + n, s.value); break;
            case theX: top += block; std::copy (in.x, in.x + n, top); break;
            case theT: top += block; for (int i = 0; i < n; ++i) top[i] = in.x[i] * in.secondsPerBeat; break;
            case slider: top += block; std::fill (top, top + n, in.sliders[static_cast<size_t> (s.arg)]); break;
            case bpm: top += block; std::fill (top, top + n, 60 / in.secondsPerBeat); break;
            case lineRef:
                top += block;
                if (in.lines != nullptr && static_cast<size_t> (s.arg) < in.lines->size() && (*in.lines)[static_cast<size_t> (s.arg)].size() >= static_cast<size_t> (n))
                    std::copy_n ((*in.lines)[static_cast<size_t> (s.arg)].begin(), n, top);
                else
                    std::fill (top, top + n, none);
                break;
            case neg: one ([] (double a) { return -a; }); break;
            case add: two ([] (double a, double b) { return a + b; }); break;
            case sub: two ([] (double a, double b) { return a - b; }); break;
            case mul: two ([] (double a, double b) { return a * b; }); break;
            case div: two ([] (double a, double b) { return a / b; }); break;
            case power: two ([] (double a, double b) { return b == 2 ? a * a : std::pow (a, b); }); break;
            case modulo: two (wrapped); break;
            case less: rule ([] (double a, double b) { return a < b && ! same (a, b); }); break;
            case lessEq: rule ([] (double a, double b) { return a < b || same (a, b); }); break;
            case more: rule ([] (double a, double b) { return a > b && ! same (a, b); }); break;
            case moreEq: rule ([] (double a, double b) { return a > b || same (a, b); }); break;
            case equal: rule (same); break;
            case notEqual: rule ([] (double a, double b) { return ! same (a, b); }); break;
            case both: rule ([] (double a, double b) { return a != 0 && b != 0; }); break;
            case either: two ([] (double a, double b) { return (! std::isnan (a) && a != 0) || (! std::isnan (b) && b != 0) ? 1.0 : 0.0; }); break;
            case where: two ([] (double a, double b) { return ! std::isnan (b) && b != 0 ? a : none; }); break;
            case choose:
            {
                double *a = top - block, *c = top - 2 * block;
                for (int i = 0; i < n; ++i)
                    c[i] = ! std::isnan (c[i]) && c[i] != 0 ? a[i] : top[i];
                top = c;
                break;
            }
            case call:
            {
                const int args = s.arg >> 8;
                double* first = top - (args - 1) * block;
                const auto arg = [&] (int k, int i) { return first[k * block + i]; };
                switch (s.arg & 255)
                {
                    case fSin: one ([] (double a) { return std::sin (a); }); break;
                    case fCos: one ([] (double a) { return std::cos (a); }); break;
                    case fTan: one ([] (double a) { return std::tan (a); }); break;
                    case fAsin: one ([] (double a) { return std::asin (a); }); break;
                    case fAcos: one ([] (double a) { return std::acos (a); }); break;
                    case fAtan: one ([] (double a) { return std::atan (a); }); break;
                    case fSinh: one ([] (double a) { return std::sinh (a); }); break;
                    case fCosh: one ([] (double a) { return std::cosh (a); }); break;
                    case fTanh: one ([] (double a) { return std::tanh (a); }); break;
                    case fExp: one ([] (double a) { return std::exp (a); }); break;
                    case fLn: one ([] (double a) { return std::log (a); }); break;
                    case fLog: one ([] (double a) { return std::log10 (a); }); break;
                    case fSqrt: one ([] (double a) { return std::sqrt (a); }); break;
                    case fAbs: one ([] (double a) { return std::abs (a); }); break;
                    // (a hair above, so that 4 * .25 counts as 1)
                    case fFloor: one ([] (double a) { return std::floor (a + 1e-9); }); break;
                    case fCeil: one ([] (double a) { return std::ceil (a - 1e-9); }); break;
                    case fRound: one ([] (double a) { return std::floor (a + .5); }); break;
                    case fFrac: one ([] (double a) { return std::max (0.0, a - std::floor (a + 1e-9)) + (std::isnan (a) ? none : 0.0); }); break;
                    case fSign: one ([] (double a) { return std::isnan (a) ? a : a > 0 ? 1.0 : a < 0 ? -1.0 : 0.0; }); break;
                    case fSaw: one ([] (double a) { return 2 * wrapped (a, 1) - 1; }); break;
                    case fTri: one ([] (double a) { return 1 - 4 * std::abs (wrapped (a + .25, 1) - .5); }); break;
                    case fSquare: one ([] (double a) { return std::isnan (a) ? a : wrapped (a, 1) < .5 ? 1.0 : -1.0; }); break;
                    case fMin:
                    case fMax:
                        for (int i = 0; i < n; ++i)
                        {
                            double v = arg (0, i);
                            for (int k = 1; k < args; ++k)
                                if (const double o = arg (k, i); std::isnan (o) || ((s.arg & 255) == fMin ? o < v : o > v))
                                    v = o;
                            first[i] = v;
                        }
                        break;
                    case fClamp: for (int i = 0; i < n; ++i) first[i] = std::isnan (arg (0, i)) ? none : std::max (arg (1, i), std::min (arg (2, i), arg (0, i))); break;
                    case fRand: one ([] (double a) { return std::isnan (a) ? a : hashed (std::floor (a + 1e-9)); }); break;
                    case fNoise:
                        one ([] (double a)
                        {
                            const double k = std::floor (a), f = a - k, w = f * f * (3 - 2 * f);
                            return std::isnan (a) ? a : 2 * (hashed (k) * (1 - w) + hashed (k + 1) * w) - 1;
                        });
                        break;
                    case fPick:
                        for (int i = 0; i < n; ++i)
                        {
                            const double k = std::floor (arg (0, i) + 1e-9);
                            first[i] = std::isfinite (k) ? arg (1 + static_cast<int> (std::min (wrapped (k, args - 1), args - 2.0)), i) : none;
                        }
                        break;
                    case fHit:
                        for (int i = 0; i < n; ++i)
                        {
                            const double k = std::floor (arg (0, i) + 1e-9);
                            bool found = false;
                            for (int j = 1; j < args; ++j)
                                found = found || same (k, arg (j, i));
                            first[i] = found ? 1 : 0;
                        }
                        break;
                    case fEuclid: // hits spread as evenly as they go over the steps
                        for (int i = 0; i < n; ++i)
                        {
                            const double hits = std::floor (arg (0, i) + 1e-9), steps = std::max (1.0, std::floor (arg (1, i) + 1e-9)), k = std::floor (arg (2, i) + 1e-9);
                            first[i] = wrapped (wrapped (k, steps) * hits, steps) < hits ? 1 : 0;
                        }
                        break;
                    case fSince: // how long ago the last of these was; before the first one there is nothing
                        for (int i = 0; i < n; ++i)
                        {
                            const double v = arg (0, i);
                            double best = std::numeric_limits<double>::infinity();
                            for (int j = 1; j < args; ++j)
                                if (const double off = v - arg (j, i); off > -1e-9)
                                    best = std::min (best, std::max (0.0, off));
                            first[i] = std::isfinite (best) ? best : std::numeric_limits<double>::quiet_NaN();
                        }
                        break;
                    default: break;
                }
                top = first;
                break;
            }
            default: break;
        }
    }
    std::copy (top, top + n, out);
}

const std::vector<Formula::Help>& Formula::help()
{
    static const std::vector<Help> all {
        { "x", "beats from the start (4 in a bar)" },
        { "{x}  or  frac(x)", "starts over every beat: 0 to 1" },
        { "floor(x)", "whole beats: 0, 1, 2, 3 ..." },
        { "sin(pi x)", "a wave, one round every 2 beats" },
        { "e^(-9{x})", "a hit that falls away, every beat" },
        { "38e^(-9{x}) - 14", "the pitch drop of a kick" },
        { "pick(2x, 0, 3, 7, 12)", "these notes in turn, two a beat" },
        { "... {{2x} < 0.5}", "only heard where that is true" },
        { "{x < 4: 0, 5}", "0 before beat 4, then 5" },
        { "hit(mod(4x, 16), 0, 3, 6)", "true on these steps of a bar" },
        { "euclid(5, 16, 4x)", "5 hits spread over 16 steps" },
        { "since(mod(x, 4), 0, 1.5, 3)", "beats since the last of these: e^(-9 since(...)) is a hit on each" },
        { "y1 + 12", "line 1, an octave higher" },
        { "rand(4x)", "another number from 0 to 1 every step" },
        { "a, b, c, d", "sliders you can drag while it plays" },
        { "t", "seconds, for waves of your own" } };
    return all;
}
} // namespace bb::graph
