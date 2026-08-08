#include "snapshot.h"

#include <ftxui/screen/color_info.hpp>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <sstream>
#include <vector>

namespace {

// The page's own foreground and background, used wherever a cell says
// "default". Chosen to look like a terminal rather than a document.
constexpr const char *kPageBackground = "#111417";
constexpr const char *kPageForeground = "#d8dee9";

// SVG has no notion of a character cell, so one is imposed. These match a
// 14px monospace closely enough that the grid does not drift across a wide
// screen; the glyphs are positioned per cell rather than per run, so a font
// whose advance differs slightly cannot accumulate error.
constexpr double kCellWidth = 8.4;
constexpr double kCellHeight = 17.0;
constexpr double kFontSize = 14.0;
constexpr double kBaseline = 13.0;

std::string lower(const std::string &text) {
  std::string out = text;
  std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return out;
}

std::string escape(const std::string &text) {
  std::string out;
  out.reserve(text.size());
  for (const char c : text) {
    switch (c) {
    case '&': out += "&amp;"; break;
    case '<': out += "&lt;"; break;
    case '>': out += "&gt;"; break;
    case '"': out += "&quot;"; break;
    case '\'': out += "&#39;"; break;
    default: out += c; break;
    }
  }
  return out;
}

std::string to_css(uint8_t red, uint8_t green, uint8_t blue) {
  static const char *digits = "0123456789abcdef";
  std::string out = "#";
  for (const uint8_t component : {red, green, blue}) {
    out += digits[component >> 4];
    out += digits[component & 0x0F];
  }
  return out;
}

// One cell's worth of styling. Cells that agree are emitted as a single span.
struct Style {
  std::string foreground; // "" means the page default.
  std::string background;
  bool bold = false;
  bool dim = false;
  bool italic = false;
  bool underlined = false;
  bool strikethrough = false;

  bool operator==(const Style &other) const {
    return foreground == other.foreground && background == other.background &&
           bold == other.bold && dim == other.dim && italic == other.italic &&
           underlined == other.underlined &&
           strikethrough == other.strikethrough;
  }
  bool operator!=(const Style &other) const { return !(*this == other); }
};

Style style_of(const ftxui::Pixel &pixel) {
  Style style;
  uint8_t red = 0, green = 0, blue = 0;

  // `inverted` is a terminal instruction, not a colour: resolve it here so
  // the document does not have to know what it means. The cursor is drawn
  // this way, and it has to survive into the file.
  const ftxui::Color foreground =
      pixel.inverted ? pixel.background_color : pixel.foreground_color;
  const ftxui::Color background =
      pixel.inverted ? pixel.foreground_color : pixel.background_color;

  if (colour_to_rgb(foreground, /*background=*/false, red, green, blue)) {
    style.foreground = to_css(red, green, blue);
  } else if (pixel.inverted) {
    // Inverting the default pair still has to produce a visible swap.
    style.foreground = kPageBackground;
  }

  if (colour_to_rgb(background, /*background=*/true, red, green, blue)) {
    style.background = to_css(red, green, blue);
  } else if (pixel.inverted) {
    style.background = kPageForeground;
  }

  style.bold = pixel.bold;
  style.dim = pixel.dim;
  style.italic = pixel.italic;
  style.underlined = pixel.underlined || pixel.underlined_double;
  style.strikethrough = pixel.strikethrough;
  return style;
}

std::string css_for(const Style &style) {
  std::string out;
  if (!style.foreground.empty()) {
    out += "color:" + style.foreground + ";";
  }
  if (!style.background.empty()) {
    out += "background:" + style.background + ";";
  }
  if (style.bold) {
    out += "font-weight:bold;";
  }
  if (style.dim) {
    out += "opacity:.6;";
  }
  if (style.italic) {
    out += "font-style:italic;";
  }
  if (style.underlined && style.strikethrough) {
    out += "text-decoration:underline line-through;";
  } else if (style.underlined) {
    out += "text-decoration:underline;";
  } else if (style.strikethrough) {
    out += "text-decoration:line-through;";
  }
  return out;
}

// A cell holding "" is one the renderer never wrote; it is a space.
std::string glyph(const ftxui::Pixel &pixel) {
  return pixel.character.empty() ? " " : pixel.character;
}

std::string to_html(const ftxui::Screen &screen, const std::string &title) {
  std::ostringstream out;
  out << "<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n"
      << "<meta charset=\"utf-8\">\n"
      << "<title>" << escape(title) << "</title>\n"
      << "<style>\n"
      << "  body { background:" << kPageBackground << "; color:"
      << kPageForeground << "; margin:0; padding:1rem; }\n"
      << "  pre { font-family: ui-monospace, \"DejaVu Sans Mono\", "
         "\"Cascadia Mono\", Menlo, Consolas, monospace;\n"
      << "        font-size:14px; line-height:1.21; margin:0;\n"
      << "        white-space:pre; overflow-x:auto; }\n"
      << "</style>\n</head>\n<body>\n<pre>";

  for (int y = 0; y < screen.dimy(); ++y) {
    Style current;
    bool open = false;
    std::string run;

    const auto flush = [&] {
      if (!run.empty()) {
        out << escape(run);
        run.clear();
      }
      if (open) {
        out << "</span>";
        open = false;
      }
    };

    for (int x = 0; x < screen.dimx(); ++x) {
      const ftxui::Pixel &pixel = screen.PixelAt(x, y);
      const Style style = style_of(pixel);
      if (!open || style != current) {
        flush();
        const std::string css = css_for(style);
        if (!css.empty()) {
          out << "<span style=\"" << css << "\">";
          open = true;
        }
        current = style;
      }
      run += glyph(pixel);
    }
    flush();
    out << "\n";
  }

  out << "</pre>\n</body>\n</html>\n";
  return out.str();
}

std::string to_svg(const ftxui::Screen &screen, const std::string &title) {
  const double width = screen.dimx() * kCellWidth;
  const double height = screen.dimy() * kCellHeight;

  std::ostringstream out;
  out << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << width
      << "\" height=\"" << height << "\" viewBox=\"0 0 " << width << " "
      << height << "\">\n"
      << "<title>" << escape(title) << "</title>\n"
      << "<rect width=\"100%\" height=\"100%\" fill=\"" << kPageBackground
      << "\"/>\n"
      << "<g font-family=\"ui-monospace,DejaVu Sans Mono,Menlo,Consolas,"
         "monospace\" font-size=\"" << kFontSize << "\">\n";

  // Backgrounds first, as runs: one rect per stretch of equal colour keeps
  // the file a fraction of the size of one rect per cell.
  for (int y = 0; y < screen.dimy(); ++y) {
    int run_start = -1;
    std::string run_colour;
    const auto flush = [&](int end_x) {
      if (run_start >= 0 && !run_colour.empty()) {
        out << "<rect x=\"" << run_start * kCellWidth << "\" y=\""
            << y * kCellHeight << "\" width=\""
            << (end_x - run_start) * kCellWidth << "\" height=\"" << kCellHeight
            << "\" fill=\"" << run_colour << "\"/>\n";
      }
      run_start = -1;
      run_colour.clear();
    };

    for (int x = 0; x < screen.dimx(); ++x) {
      const std::string colour = style_of(screen.PixelAt(x, y)).background;
      if (colour != run_colour) {
        flush(x);
        run_start = x;
        run_colour = colour;
      }
    }
    flush(screen.dimx());
  }

  // Then the glyphs, one <text> per run of equal styling. Every glyph carries
  // its own x, so a font whose advance differs slightly cannot drift.
  for (int y = 0; y < screen.dimy(); ++y) {
    int x = 0;
    while (x < screen.dimx()) {
      const Style style = style_of(screen.PixelAt(x, y));
      int end = x;
      std::vector<std::string> glyphs;
      while (end < screen.dimx() && style_of(screen.PixelAt(end, y)) == style) {
        glyphs.push_back(glyph(screen.PixelAt(end, y)));
        ++end;
      }

      // Leading and trailing spaces in a run draw nothing, and dropping them
      // is most of the difference in file size.
      size_t first = 0, last = glyphs.size();
      while (first < last && glyphs[first] == " ") {
        ++first;
      }
      while (last > first && glyphs[last - 1] == " ") {
        --last;
      }

      if (first < last) {
        std::string run;
        std::string positions;
        for (size_t i = first; i < last; ++i) {
          run += glyphs[i];
          if (!positions.empty()) {
            positions += " ";
          }
          positions += std::to_string((x + static_cast<int>(i)) * kCellWidth);
        }

        out << "<text x=\"" << positions << "\" y=\""
            << y * kCellHeight + kBaseline << "\"";
        if (!style.foreground.empty()) {
          out << " fill=\"" << style.foreground << "\"";
        } else {
          out << " fill=\"" << kPageForeground << "\"";
        }
        if (style.bold) {
          out << " font-weight=\"bold\"";
        }
        if (style.italic) {
          out << " font-style=\"italic\"";
        }
        if (style.dim) {
          out << " opacity=\".6\"";
        }
        if (style.underlined) {
          out << " text-decoration=\"underline\"";
        }
        out << ">" << escape(run) << "</text>\n";
      }

      x = std::max(end, x + 1);
    }
  }

  out << "</g>\n</svg>\n";
  return out.str();
}

} // namespace

bool colour_to_rgb(const ftxui::Color &colour, bool background, uint8_t &red,
                   uint8_t &green, uint8_t &blue) {
  // The SGR parameters the terminal would receive: "39"/"49" for the default,
  // "38;2;r;g;b" for truecolor, "38;5;n" for the 256-colour palette, and a
  // bare 30-37 / 90-97 (or 40-47 / 100-107) for the 16-colour one.
  const std::string sgr = colour.Print(background);

  std::vector<int> parts;
  std::string current;
  for (const char c : sgr) {
    if (c == ';') {
      parts.push_back(std::atoi(current.c_str()));
      current.clear();
    } else {
      current += c;
    }
  }
  if (!current.empty()) {
    parts.push_back(std::atoi(current.c_str()));
  }
  if (parts.empty()) {
    return false;
  }

  if (parts.size() >= 5 && parts[1] == 2) {
    red = static_cast<uint8_t>(parts[2]);
    green = static_cast<uint8_t>(parts[3]);
    blue = static_cast<uint8_t>(parts[4]);
    return true;
  }

  if (parts.size() >= 3 && parts[1] == 5) {
    const ftxui::ColorInfo info = ftxui::GetColorInfo(
        static_cast<ftxui::Color::Palette256>(parts[2]));
    red = info.red;
    green = info.green;
    blue = info.blue;
    return true;
  }

  if (parts.size() == 1) {
    int index = parts[0];
    if (index == 39 || index == 49) {
      return false; // The default has no colour of its own.
    }
    // Normalise to the 0-15 palette index.
    if (index >= 100) {
      index = index - 100 + 8;
    } else if (index >= 90) {
      index = index - 90 + 8;
    } else if (index >= 40) {
      index = index - 40;
    } else if (index >= 30) {
      index = index - 30;
    } else {
      return false;
    }
    const ftxui::ColorInfo info =
        ftxui::GetColorInfo(static_cast<ftxui::Color::Palette16>(index));
    red = info.red;
    green = info.green;
    blue = info.blue;
    return true;
  }

  return false;
}

bool parse_snapshot_format(const std::string &name, SnapshotFormat &out) {
  const std::string value = lower(name);
  if (value == "html" || value == "htm") {
    out = SnapshotFormat::Html;
    return true;
  }
  if (value == "svg") {
    out = SnapshotFormat::Svg;
    return true;
  }
  return false;
}

SnapshotFormat snapshot_format_for(const std::string &path) {
  const size_t dot = path.find_last_of('.');
  if (dot != std::string::npos) {
    SnapshotFormat format = SnapshotFormat::Html;
    if (parse_snapshot_format(path.substr(dot + 1), format)) {
      return format;
    }
  }
  return SnapshotFormat::Html;
}

const char *snapshot_format_name(SnapshotFormat format) {
  return format == SnapshotFormat::Svg ? "svg" : "html";
}

std::string snapshot(const ftxui::Screen &screen, SnapshotFormat format,
                     const std::string &title) {
  return format == SnapshotFormat::Svg ? to_svg(screen, title)
                                       : to_html(screen, title);
}
