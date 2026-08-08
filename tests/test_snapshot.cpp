#include "snapshot.h"
#include "test_harness.h"

#include <ftxui/dom/elements.hpp>
#include <ftxui/screen/terminal.hpp>

#include <string>

namespace {

using namespace ftxui;

// FTXUI reduces a colour to what the terminal supports in the Color
// *constructor*, so what these cases are testing would otherwise depend on
// the TERM of whatever machine ran them -- and a CI runner has no terminal at
// all. `:export` asserts full colour support for exactly the same reason, so
// pinning it here tests the real path rather than a coincidence.
class WithTrueColor {
public:
  WithTrueColor() : previous_(Terminal::ColorSupport()) {
    Terminal::SetColorSupport(Terminal::Color::TrueColor);
  }
  ~WithTrueColor() { Terminal::SetColorSupport(previous_); }
  WithTrueColor(const WithTrueColor &) = delete;
  WithTrueColor &operator=(const WithTrueColor &) = delete;

private:
  Terminal::Color previous_;
};

// Renders `element` into a screen of a known size, which is what the exporter
// is handed at runtime.
Screen draw(Element element, int width = 24, int height = 3) {
  WithTrueColor full;
  Screen screen =
      Screen::Create(Dimension::Fixed(width), Dimension::Fixed(height));
  Render(screen, element);
  return screen;
}

bool has(const std::string &haystack, const std::string &needle) {
  return haystack.find(needle) != std::string::npos;
}

} // namespace

TEST(snapshot_format_is_read_from_a_name) {
  WithTrueColor full;
  SnapshotFormat format = SnapshotFormat::Svg;
  CHECK(parse_snapshot_format("html", format));
  CHECK(format == SnapshotFormat::Html);
  CHECK(parse_snapshot_format("HTML", format));
  CHECK(parse_snapshot_format("htm", format));
  CHECK(parse_snapshot_format("svg", format));
  CHECK(format == SnapshotFormat::Svg);
  CHECK(!parse_snapshot_format("png", format));
  CHECK(!parse_snapshot_format("", format));
}

TEST(snapshot_format_is_guessed_from_the_extension) {
  WithTrueColor full;
  CHECK(snapshot_format_for("shot.svg") == SnapshotFormat::Svg);
  CHECK(snapshot_format_for("shot.html") == SnapshotFormat::Html);
  CHECK(snapshot_format_for("/a/b/c.SVG") == SnapshotFormat::Svg);
  // Anything else, including no extension at all, is HTML.
  CHECK(snapshot_format_for("shot") == SnapshotFormat::Html);
  CHECK(snapshot_format_for("shot.txt") == SnapshotFormat::Html);
  CHECK(snapshot_format_for("") == SnapshotFormat::Html);
}

TEST(snapshot_html_is_a_whole_document) {
  WithTrueColor full;
  const Screen screen = draw(text("hello"));
  const std::string out = snapshot(screen, SnapshotFormat::Html, "a title");

  CHECK(has(out, "<!DOCTYPE html>"));
  CHECK(has(out, "<title>a title</title>"));
  CHECK(has(out, "</html>"));
  CHECK(has(out, "hello"));
  // Standalone: nothing to fetch, so it survives being emailed.
  CHECK(!has(out, "http://"));
  CHECK(!has(out, "https://"));
  CHECK(!has(out, "<script"));
}

TEST(snapshot_svg_is_a_whole_document) {
  WithTrueColor full;
  const Screen screen = draw(text("hello"));
  const std::string out = snapshot(screen, SnapshotFormat::Svg, "a title");

  CHECK(has(out, "<svg"));
  CHECK(has(out, "xmlns=\"http://www.w3.org/2000/svg\""));
  CHECK(has(out, "<title>a title</title>"));
  CHECK(has(out, "</svg>"));
  CHECK(has(out, "hello"));
  CHECK(!has(out, "<script"));
}

// The document is text, so anything that could close a tag has to be escaped.
TEST(snapshot_escapes_markup_in_the_content) {
  WithTrueColor full;
  const Screen screen = draw(text("<b>&\"x\"</b>"), 32);
  for (const SnapshotFormat format :
       {SnapshotFormat::Html, SnapshotFormat::Svg}) {
    const std::string out = snapshot(screen, format, "t");
    CHECK(!has(out, "<b>"));
    CHECK(has(out, "&lt;b&gt;"));
    CHECK(has(out, "&amp;"));
  }
}

TEST(snapshot_escapes_markup_in_the_title) {
  WithTrueColor full;
  const Screen screen = draw(text("x"));
  const std::string out =
      snapshot(screen, SnapshotFormat::Html, "</title><script>");
  CHECK(!has(out, "<script>"));
  CHECK(has(out, "&lt;script&gt;"));
}

TEST(snapshot_keeps_every_row) {
  WithTrueColor full;
  const Screen screen = draw(vbox({text("one"), text("two"), text("three")}));
  const std::string out = snapshot(screen, SnapshotFormat::Html, "t");
  CHECK(has(out, "one"));
  CHECK(has(out, "two"));
  CHECK(has(out, "three"));
}

// Colour is the reason to do this rather than take a text dump.
TEST(snapshot_carries_the_colours_across) {
  WithTrueColor full;
  const Screen screen = draw(text("red") | color(Color::Red));
  const std::string html = snapshot(screen, SnapshotFormat::Html, "t");
  CHECK(has(html, "color:#"));

  const Screen background = draw(text("bg") | bgcolor(Color::Blue));
  CHECK(has(snapshot(background, SnapshotFormat::Html, "t"), "background:#"));

  const Screen svg_screen = draw(text("red") | color(Color::Red));
  CHECK(has(snapshot(svg_screen, SnapshotFormat::Svg, "t"), "fill=\"#"));
}

TEST(snapshot_carries_truecolor_exactly) {
  WithTrueColor full;
  const Screen screen = draw(text("x") | color(Color::RGB(0xFF, 0x88, 0x00)));
  CHECK(has(snapshot(screen, SnapshotFormat::Html, "t"), "#ff8800"));
}

TEST(snapshot_carries_the_text_attributes) {
  WithTrueColor full;
  CHECK(has(snapshot(draw(text("x") | bold), SnapshotFormat::Html, "t"),
            "font-weight:bold"));
  CHECK(has(snapshot(draw(text("x") | underlined), SnapshotFormat::Html, "t"),
            "text-decoration:underline"));
  CHECK(has(snapshot(draw(text("x") | dim), SnapshotFormat::Html, "t"),
            "opacity:.6"));
  CHECK(has(snapshot(draw(text("x") | italic), SnapshotFormat::Html, "t"),
            "font-style:italic"));
}

// The cursor is drawn inverted. A terminal resolves that at paint time; a
// document has to be told, or the cursor vanishes from the picture.
TEST(snapshot_resolves_inversion_into_actual_colours) {
  WithTrueColor full;
  const Screen screen = draw(text("x") | color(Color::Red) |
                             bgcolor(Color::Blue) | inverted);
  const std::string out = snapshot(screen, SnapshotFormat::Html, "t");

  const Screen plain =
      draw(text("x") | color(Color::Red) | bgcolor(Color::Blue));
  const std::string plain_out = snapshot(plain, SnapshotFormat::Html, "t");

  // Same two colours, the other way round.
  CHECK(out != plain_out);
  CHECK(has(out, "color:#"));
  CHECK(has(out, "background:#"));
}

// Inverting the default pair must still swap something, or the cursor on an
// unstyled cell would be invisible.
TEST(snapshot_inverts_the_default_colours_too) {
  WithTrueColor full;
  const Screen screen = draw(text("x") | inverted);
  const std::string out = snapshot(screen, SnapshotFormat::Html, "t");
  CHECK(has(out, "background:#"));
  CHECK(has(out, "color:#"));
}

TEST(snapshot_of_an_empty_screen_is_still_valid) {
  WithTrueColor full;
  const Screen screen = draw(text(""), 4, 1);
  const std::string html = snapshot(screen, SnapshotFormat::Html, "t");
  CHECK(has(html, "</html>"));
  const std::string svg = snapshot(screen, SnapshotFormat::Svg, "t");
  CHECK(has(svg, "</svg>"));
}

TEST(snapshot_svg_size_follows_the_screen) {
  WithTrueColor full;
  const Screen wide = draw(text("x"), 80, 24);
  const std::string out = snapshot(wide, SnapshotFormat::Svg, "t");
  CHECK(has(out, "width=\"672\""));  // 80 cells x 8.4
  CHECK(has(out, "height=\"408\"")); // 24 rows x 17
}

// -------------------------------------------------------------- the colours

TEST(colour_to_rgb_knows_the_default_has_no_value) {
  WithTrueColor full;
  uint8_t r = 1, g = 2, b = 3;
  CHECK(!colour_to_rgb(Color::Default, false, r, g, b));
  CHECK(!colour_to_rgb(Color::Default, true, r, g, b));
  // Left untouched.
  CHECK_EQ(int(r), 1);
}

TEST(colour_to_rgb_reads_truecolor_back_exactly) {
  WithTrueColor full;
  uint8_t r = 0, g = 0, b = 0;
  CHECK(colour_to_rgb(Color::RGB(0x12, 0x34, 0x56), false, r, g, b));
  CHECK_EQ(int(r), 0x12);
  CHECK_EQ(int(g), 0x34);
  CHECK_EQ(int(b), 0x56);

  // And as a background, where the escape differs but the answer must not.
  CHECK(colour_to_rgb(Color::RGB(0x12, 0x34, 0x56), true, r, g, b));
  CHECK_EQ(int(r), 0x12);
  CHECK_EQ(int(b), 0x56);
}

// Every named colour the theme can produce has to come back as something,
// foreground and background alike -- these are the escapes the parser sees.
TEST(colour_to_rgb_handles_the_whole_palette) {
  WithTrueColor full;
  const Color palette[] = {
      Color::Black,   Color::Red,        Color::Green,     Color::Yellow,
      Color::Blue,    Color::Magenta,    Color::Cyan,      Color::GrayLight,
      Color::GrayDark, Color::RedLight,  Color::GreenLight, Color::YellowLight,
      Color::BlueLight, Color::MagentaLight, Color::CyanLight, Color::White,
      Color::Purple,
  };
  for (const Color &colour : palette) {
    uint8_t r = 0, g = 0, b = 0;
    CHECK(colour_to_rgb(colour, false, r, g, b));
    CHECK(colour_to_rgb(colour, true, r, g, b));
  }
}

TEST(colour_to_rgb_distinguishes_the_palette_entries) {
  WithTrueColor full;
  uint8_t r1 = 0, g1 = 0, b1 = 0, r2 = 0, g2 = 0, b2 = 0;
  CHECK(colour_to_rgb(Color::Red, false, r1, g1, b1));
  CHECK(colour_to_rgb(Color::Blue, false, r2, g2, b2));
  CHECK(r1 != r2 || g1 != g2 || b1 != b2);
}
