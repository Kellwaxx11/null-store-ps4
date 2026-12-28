// The game card's description: word wrap, the 12-line cap and the "..." ending.
// Runs the real Renderer and font through a recording backend, so the checks use
// the glyph positions the screen would get. Run from the repository root (it loads
// assets/font.ttf).
#include "graphics/RenderBackend.h"
#include "graphics/Renderer.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace ns;

namespace {

// The values the game card uses: StoreView.cpp (kDescriptionLines, the 1150 px box)
// and Theme.h (kFontSmall). Rows are kSize + 5 pixels apart.
constexpr int kSize = 19;
constexpr int kLines = 12;
constexpr float kX = 100.0f;
constexpr float kBaseline = 400.0f;
constexpr float kWidth = 1150.0f;
constexpr float kStep = kSize + 5.0f;

// Keeps every vertex it is given; each glyph is one quad of four vertices.
class Recording final : public RenderBackend {
public:
    std::vector<Vertex> vertices;

    bool init(int, int) override { return true; }
    void shutdown() override {}
    const char* name() const override { return "recording"; }
    TextureId createTexture(int, int, const uint8_t*, bool) override { return ++textures_; }
    bool updateTexture(TextureId, int, int, const uint8_t*) override { return true; }
    void destroyTexture(TextureId) override {}
    void beginFrame(const Color&) override {}
    void draw(const Vertex* data, size_t count, const DrawCommand*, size_t) override {
        vertices.insert(vertices.end(), data, data + count);
    }
    bool present() override { return true; }
    bool capture(std::vector<uint8_t>&) override { return false; }

private:
    TextureId textures_ = 0;
};

struct Glyph {
    float left, right, top, bottom;
    float centerY() const { return (top + bottom) * 0.5f; }
    float width() const { return right - left; }
};

// Draws the description the way the game card does and returns the glyphs grouped by row, top to bottom.
std::vector<std::vector<Glyph>> layout(Renderer& renderer, Recording& recording, const std::string& text)
{
    recording.vertices.clear();
    renderer.beginFrame(Color(0, 0, 0, 1));
    renderer.textLines(text, kX, kBaseline, kSize, Color(1, 1, 1, 1), kWidth, kLines);
    renderer.endFrame(); // submits the queued glyphs to the backend

    std::vector<Glyph> glyphs;
    for (size_t quad = 0; quad + 4 <= recording.vertices.size(); quad += 4) {
        Glyph glyph{ 1e9f, -1e9f, 1e9f, -1e9f };
        for (size_t i = quad; i < quad + 4; ++i) {
            const Vertex& v = recording.vertices[i];
            glyph.left = std::min(glyph.left, v.x);
            glyph.right = std::max(glyph.right, v.x);
            glyph.top = std::min(glyph.top, v.y);
            glyph.bottom = std::max(glyph.bottom, v.y);
        }
        glyphs.push_back(glyph);
    }
    std::sort(glyphs.begin(), glyphs.end(), [](const Glyph& a, const Glyph& b) { return a.centerY() < b.centerY(); });

    // Glyphs of one row sit within a few pixels of each other; rows are kStep apart.
    std::vector<std::vector<Glyph>> rows;
    for (const Glyph& glyph : glyphs) {
        if (rows.empty() || glyph.centerY() - rows.back().back().centerY() > kStep * 0.5f) {
            rows.emplace_back();
        }
        rows.back().push_back(glyph);
    }
    for (auto& row : rows) {
        std::sort(row.begin(), row.end(), [](const Glyph& a, const Glyph& b) { return a.left < b.left; });
    }
    return rows;
}

size_t visibleCharacters(const std::string& text)
{
    return static_cast<size_t>(std::count_if(text.begin(), text.end(), [](char ch) {
        return ch != ' ' && ch != '\n' && ch != '\r';
    }));
}

void expect(bool condition, const char* what)
{
    if (!condition) {
        std::cerr << "FAILED: " << what << "\n";
        std::abort();
    }
}

void expectInsideBox(const std::vector<std::vector<Glyph>>& rows, const char* what)
{
    for (const auto& row : rows) {
        for (const Glyph& glyph : row) {
            expect(glyph.left >= kX - 1.0f, what);
            expect(glyph.right <= kX + kWidth + 1.0f, what);
        }
    }
}

std::string repeated(const std::string& sentence, int times)
{
    std::string text;
    for (int i = 0; i < times; ++i) {
        text += sentence;
    }
    return text;
}

} // namespace

int main()
{
    auto backend = std::make_unique<Recording>();
    Recording& recording = *backend;
    Renderer renderer;
    if (!renderer.init(std::move(backend), 1920, 1080, "assets/font.ttf")) {
        std::cerr << "Renderer could not start (run from the repository root)\n";
        return 1;
    }

    // Width of one drawn "." (the ellipsis is three of them).
    const auto dots = layout(renderer, recording, ".");
    expect(dots.size() == 1 && dots[0].size() == 1, "a single dot draws one glyph");
    const float dotWidth = dots[0][0].width();

    // 1. A short description stays on one row and loses nothing.
    const std::string shortText = "A short description that fits on a single line.";
    auto rows = layout(renderer, recording, shortText);
    expect(rows.size() == 1, "short text uses one row");
    expect(rows[0].size() == visibleCharacters(shortText), "short text is drawn in full");
    expectInsideBox(rows, "short text stays inside the box");

    // 2. An explicit line break starts a new row.
    rows = layout(renderer, recording, "First line.\nSecond line.");
    expect(rows.size() == 2, "a line break makes two rows");
    expectInsideBox(rows, "broken lines stay inside the box");

    // 3. Text that wraps but fits in the cap is drawn in full, with no ellipsis.
    const std::string mediumText = repeated("The courier crosses the frozen river and reaches the old gate. ", 4);
    rows = layout(renderer, recording, mediumText);
    expect(rows.size() > 1 && rows.size() < kLines, "medium text wraps onto several rows");
    size_t drawn = 0;
    for (const auto& row : rows) {
        drawn += row.size();
    }
    expect(drawn == visibleCharacters(mediumText), "medium text is drawn in full");
    expectInsideBox(rows, "wrapped text stays inside the box");

    // 4. Text longer than the cap fills exactly 12 rows and ends with "...".
    const std::string longText = repeated("The courier crosses the frozen river and reaches the old gate. ", 60);
    rows = layout(renderer, recording, longText);
    expect(rows.size() == kLines, "long text fills exactly the 12-line cap");
    expectInsideBox(rows, "clipped text stays inside the box");
    drawn = 0;
    for (const auto& row : rows) {
        drawn += row.size();
    }
    expect(drawn < visibleCharacters(longText), "clipped text leaves characters out");
    const auto& last = rows.back();
    expect(last.size() >= 3, "last row has room for the ellipsis");
    for (size_t i = last.size() - 3; i < last.size(); ++i) {
        expect(std::fabs(last[i].width() - dotWidth) < 0.5f, "the last three glyphs are dots");
    }
    // The dots sit one advance apart, like the glyphs of "...".
    const float step = last[last.size() - 2].left - last[last.size() - 3].left;
    expect(std::fabs((last.back().left - last[last.size() - 2].left) - step) < 0.5f, "dots are evenly spaced");

    // 5. A word longer than a row is broken inside the word, not dropped or run over.
    rows = layout(renderer, recording, repeated("W", 1500)); // about 25 rows of text
    expect(rows.size() == kLines, "an unbroken word still fills the cap");
    expectInsideBox(rows, "an unbroken word stays inside the box");

    std::cout << "Description wrapping passed: one row, line breaks, full medium text, 12-line cap with \"...\".\n";
    return 0;
}
