#include "model/JsValue.h"

#include <catch2/catch_test_macros.hpp>

namespace
{
juce::String fixture (const char* name)
{
    return juce::File (BB_FIXTURES_DIR).getChildFile ("model").getChildFile (name).loadFileAsString();
}

juce::var parsed (const juce::String& text)
{
    juce::var v;
    const auto result = bb::js::parseJson (text, v);
    INFO (result.getErrorMessage());
    REQUIRE (result.wasOk());
    return v;
}
} // namespace

TEST_CASE ("JSON writer matches JSON.stringify byte for byte", "[model][json]")
{
    // The .min.json files are JSON.stringify's own output (tools/make-model-fixtures.mjs).
    for (auto [pretty, compact] : { std::pair { "awkward.json", "awkward.min.json" }, std::pair { "demo.json", "demo.min.json" } })
    {
        INFO (pretty);
        const auto expected = fixture (compact).trimEnd();
        REQUIRE (expected.isNotEmpty());
        CHECK (bb::js::toJson (parsed (fixture (pretty))) == expected);
        CHECK (bb::js::toJson (parsed (expected)) == expected);
    }
}

TEST_CASE ("Numbers print as JavaScript prints them", "[model][json]")
{
    using bb::js::numberToString;
    CHECK (numberToString (0.1) == "0.1");
    CHECK (numberToString (1.0 / 3.0) == "0.3333333333333333");
    CHECK (numberToString (1e21) == "1e+21");
    CHECK (numberToString (1e20) == "100000000000000000000");
    CHECK (numberToString (1e-7) == "1e-7");
    CHECK (numberToString (1.5e-7) == "1.5e-7");
    CHECK (numberToString (0.000001) == "0.000001");
    CHECK (numberToString (-0.0) == "0");
    CHECK (numberToString (5e-324) == "5e-324");
    CHECK (numberToString (-1.5) == "-1.5");
}

TEST_CASE ("JavaScript semantics helpers", "[model][json]")
{
    using namespace bb::js;
    CHECK (jsRound (2.5) == 3.0);
    CHECK (jsRound (-2.5) == -2.0);
    CHECK (jsRound (0.49999999999999994) == 0.0);
    CHECK (toNumber (juce::var ("400")) == 400.0);
    CHECK (toNumber (juce::var ("")) == 0.0);
    CHECK (std::isnan (toNumber (juce::var ("x"))));
    CHECK (toNumber (juce::var()) == 0.0); // a JSON null

    auto obj = parsed ("{\"a\":null}");
    CHECK (toNumber (obj, "a") == 0.0);
    CHECK (std::isnan (toNumber (obj, "missing")));
    CHECK (looseEquals (juce::var ("12"), juce::var (12.0)));
    CHECK_FALSE (looseEquals (juce::var(), juce::var (0.0)));
    CHECK (looseEquals (juce::var(), juce::var::undefined()));

    juce::var bad;
    CHECK (parseJson ("{\"a\":1,}", bad).failed());
    CHECK (parseJson ("[1] x", bad).failed());
}
