/**
 * @file WebAssetsTest.cpp
 * @brief Unit tests for `vmxdeck::web_assets`, the embedded web mixer page.
 */

/* ==== Library Includes ==================================================== */
#include <gtest/gtest.h>
#include <vmxdeck/web_assets/WebAssets.h>

/* ==== Standard Library Includes =========================================== */
#include <string>
#include <string_view>

using vmxdeck::web_assets::findWebAsset;
using vmxdeck::web_assets::hasWebClientModule;

/* ==== Tests =============================================================== */

TEST(
    WebAssetsTest,
    ThePageIsEmbeddedWithItsTypes
)
{
    const auto index = findWebAsset("/index.html");
    ASSERT_TRUE(index.has_value());
    EXPECT_EQ(index->contentType, "text/html; charset=utf-8");
    EXPECT_TRUE(index->body.starts_with("<!DOCTYPE html>"));
    EXPECT_NE(index->body.find("app.js"), std::string_view::npos);

    for (const char *pPath : {"/app.js", "/vmxdeck-client.mjs"})
    {
        const auto script = findWebAsset(pPath);
        ASSERT_TRUE(script.has_value()) << pPath;
        EXPECT_EQ(script->contentType, "text/javascript; charset=utf-8");
        EXPECT_FALSE(script->body.empty());
    }
    const auto css = findWebAsset("/style.css");
    ASSERT_TRUE(css.has_value());
    EXPECT_EQ(css->contentType, "text/css; charset=utf-8");

    EXPECT_FALSE(findWebAsset("/").has_value()) << "the listener maps / itself";
    EXPECT_FALSE(findWebAsset("/../CMakeLists.txt").has_value());
    EXPECT_FALSE(findWebAsset("index.html").has_value());
}

TEST(
    WebAssetsTest,
    TheModuleIsEmbeddedWhenBuilt
)
{
    const auto wasm = findWebAsset("/vmxdeck_web_client.wasm");
    EXPECT_EQ(wasm.has_value(), hasWebClientModule());
    if (!wasm)
    {
        GTEST_SKIP() << "the web preset was not built before this one";
    }
    EXPECT_EQ(wasm->contentType, "application/wasm");
    ASSERT_GE(wasm->body.size(), 8U);
    EXPECT_EQ(wasm->body.substr(0U, 4U), std::string_view("\0asm", 4U));
}
