#include "mgr_mods_report.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <variant>

namespace mgr_mods {
namespace {

// Minimal JSON reader for the converter report: objects, arrays, strings, numbers, true/false/null.
struct Value;
using Object = std::map<std::string, Value, std::less<>>;
using Array = std::vector<Value>;
struct Value {
  std::variant<std::monostate, bool, double, std::string, std::shared_ptr<Array>, std::shared_ptr<Object>> v;

  const Object* object() const {
    const auto* p = std::get_if<std::shared_ptr<Object>>(&v);
    return p ? p->get() : nullptr;
  }
  const Array* array() const {
    const auto* p = std::get_if<std::shared_ptr<Array>>(&v);
    return p ? p->get() : nullptr;
  }
  const std::string* string() const { return std::get_if<std::string>(&v); }
  const double* number() const { return std::get_if<double>(&v); }
};

constexpr int kMaxDepth = 32;  // report nesting is 4 levels; deeper input is rejected

class Parser {
 public:
  explicit Parser(std::string_view text) : s_(text) {}

  bool Parse(Value& out) {
    if (!ParseValue(out, 0)) return false;
    SkipSpace();
    return pos_ == s_.size() || Fail("text after the end of the report");
  }
  const std::string& error() const { return error_; }

 private:
  bool Fail(const char* what) {
    if (error_.empty()) error_ = std::string(what) + " at byte " + std::to_string(pos_);
    return false;
  }
  void SkipSpace() {
    while (pos_ < s_.size() && (s_[pos_] == ' ' || s_[pos_] == '\n' || s_[pos_] == '\r' || s_[pos_] == '\t')) ++pos_;
  }
  bool Literal(std::string_view word) {
    if (s_.substr(pos_, word.size()) != word) return Fail("unknown word");
    pos_ += word.size();
    return true;
  }

  bool ParseValue(Value& out, int depth) {
    if (depth > kMaxDepth) return Fail("nested too deep");
    SkipSpace();
    if (pos_ >= s_.size()) return Fail("unexpected end");
    switch (s_[pos_]) {
      case '{': return ParseObject(out, depth);
      case '[': return ParseArray(out, depth);
      case '"': {
        std::string text;
        if (!ParseString(text)) return false;
        out.v = std::move(text);
        return true;
      }
      case 't': out.v = true; return Literal("true");
      case 'f': out.v = false; return Literal("false");
      case 'n': out.v = std::monostate{}; return Literal("null");
      default: return ParseNumber(out);
    }
  }

  bool ParseNumber(Value& out) {
    const size_t start = pos_;
    while (pos_ < s_.size() && std::string_view("+-.eE0123456789").find(s_[pos_]) != std::string_view::npos) ++pos_;
    if (start == pos_) return Fail("unexpected character");
    const std::string token(s_.substr(start, pos_ - start));
    char* end = nullptr;
    const double value = std::strtod(token.c_str(), &end);
    if (end != token.c_str() + token.size() || !std::isfinite(value)) return Fail("bad number");
    out.v = value;
    return true;
  }

  static void AppendUtf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) {
      out += char(cp);
    } else if (cp < 0x800) {
      out += char(0xC0 | (cp >> 6));
      out += char(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
      out += char(0xE0 | (cp >> 12));
      out += char(0x80 | ((cp >> 6) & 0x3F));
      out += char(0x80 | (cp & 0x3F));
    } else {
      out += char(0xF0 | (cp >> 18));
      out += char(0x80 | ((cp >> 12) & 0x3F));
      out += char(0x80 | ((cp >> 6) & 0x3F));
      out += char(0x80 | (cp & 0x3F));
    }
  }

  bool Hex4(uint32_t& out) {
    if (pos_ + 4 > s_.size()) return Fail("short \\u escape");
    out = 0;
    for (int i = 0; i < 4; ++i) {
      const char c = s_[pos_++];
      out <<= 4;
      if (c >= '0' && c <= '9') out |= uint32_t(c - '0');
      else if (c >= 'a' && c <= 'f') out |= uint32_t(c - 'a' + 10);
      else if (c >= 'A' && c <= 'F') out |= uint32_t(c - 'A' + 10);
      else return Fail("bad \\u escape");
    }
    return true;
  }

  bool ParseEscape(std::string& out) {
    if (pos_ >= s_.size()) return Fail("unexpected end");
    const char c = s_[pos_++];
    switch (c) {
      case '"': case '\\': case '/': out += c; return true;
      case 'b': out += '\b'; return true;
      case 'f': out += '\f'; return true;
      case 'n': out += '\n'; return true;
      case 'r': out += '\r'; return true;
      case 't': out += '\t'; return true;
      case 'u': {
        uint32_t cp = 0;
        if (!Hex4(cp)) return false;
        if (cp >= 0xD800 && cp < 0xDC00 && s_.substr(pos_, 2) == "\\u") {  // surrogate pair
          pos_ += 2;
          uint32_t low = 0;
          if (!Hex4(low)) return false;
          cp = low >= 0xDC00 && low < 0xE000 ? 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00)
                                             : 0xFFFD;
        } else if (cp >= 0xD800 && cp < 0xE000) {
          cp = 0xFFFD;  // a lone surrogate has no UTF-8 form
        }
        AppendUtf8(out, cp);
        return true;
      }
      default: return Fail("bad escape");
    }
  }

  bool ParseString(std::string& out) {
    ++pos_;  // opening quote
    while (pos_ < s_.size()) {
      const char c = s_[pos_++];
      if (c == '"') return true;
      if (c == '\\') {
        if (!ParseEscape(out)) return false;
      } else {
        out += c;
      }
    }
    return Fail("unterminated string");
  }

  bool ParseArray(Value& out, int depth) {
    auto array = std::make_shared<Array>();
    ++pos_;
    SkipSpace();
    if (pos_ < s_.size() && s_[pos_] == ']') return ++pos_, out.v = array, true;
    while (true) {
      Value item;
      if (!ParseValue(item, depth + 1)) return false;
      array->push_back(std::move(item));
      SkipSpace();
      if (pos_ < s_.size() && s_[pos_] == ',') { ++pos_; continue; }
      if (pos_ < s_.size() && s_[pos_] == ']') { ++pos_; break; }
      return Fail("expected , or ]");
    }
    out.v = array;
    return true;
  }

  bool ParseObject(Value& out, int depth) {
    auto object = std::make_shared<Object>();
    ++pos_;
    SkipSpace();
    if (pos_ < s_.size() && s_[pos_] == '}') return ++pos_, out.v = object, true;
    while (true) {
      SkipSpace();
      std::string key;
      if (pos_ >= s_.size() || s_[pos_] != '"' || !ParseString(key)) return Fail("expected a key");
      SkipSpace();
      if (pos_ >= s_.size() || s_[pos_++] != ':') return Fail("expected :");
      Value item;
      if (!ParseValue(item, depth + 1)) return false;
      (*object)[std::move(key)] = std::move(item);
      SkipSpace();
      if (pos_ < s_.size() && s_[pos_] == ',') { ++pos_; continue; }
      if (pos_ < s_.size() && s_[pos_] == '}') { ++pos_; break; }
      return Fail("expected , or }");
    }
    out.v = object;
    return true;
  }

  std::string_view s_;
  size_t pos_ = 0;
  std::string error_;
};

const Value* Field(const Object& object, std::string_view key) {
  const auto it = object.find(key);
  return it == object.end() ? nullptr : &it->second;
}

std::string Text(const Object& object, std::string_view key) {
  const Value* value = Field(object, key);
  return value && value->string() ? *value->string() : std::string();
}

constexpr int kMaxCount = 1000000;
constexpr uintmax_t kMaxReportBytes = 16u << 20;

int Count(const Object* counts, std::string_view key) {
  const Value* value = counts ? Field(*counts, key) : nullptr;
  if (!value || !value->number()) return 0;
  return int(std::clamp(*value->number(), 0.0, double(kMaxCount)));
}

// Mirrors Report.problems(): a failed archive child is listed on its own, else the item's reason.
void AddProblems(const Object& item, std::vector<std::string>& out) {
  const std::string status = Text(item, "status");
  std::vector<std::string> failed_children;
  if (const Value* children = Field(item, "children"); children && children->array()) {
    for (const auto& child : *children->array()) {
      const Object* c = child.object();
      if (!c || Text(*c, "status") != "failed") continue;
      const std::string reason = Text(*c, "reason");
      failed_children.push_back(reason.empty() ? Text(*c, "path") + ": failed" : reason);
    }
  }
  if ((status == "failed" || status == "partial") && failed_children.empty()) {
    const std::string reason = Text(item, "reason");
    out.push_back(reason.empty() ? Text(item, "path") + ": " + status : reason);
  }
  out.insert(out.end(), failed_children.begin(), failed_children.end());
}

}  // namespace

std::optional<ModconvReport> ParseModconvReport(std::string_view json, std::string* error) {
  auto fail = [&](std::string why) -> std::optional<ModconvReport> {
    if (error) *error = std::move(why);
    return std::nullopt;
  };
  Value root;
  Parser parser(json);
  if (!parser.Parse(root)) return fail(parser.error());
  const Object* top = root.object();
  if (!top) return fail("report is not a JSON object");
  const Value* version = Field(*top, "version");
  if (!version || !version->number() || *version->number() != double(kModconvReportVersion))
    return fail("report version is not " + std::to_string(kModconvReportVersion));
  ModconvReport report;
  if (const Value* input = Field(*top, "input"); input && input->object()) report.input_kind = Text(*input->object(), "kind");
  const Value* counts = Field(*top, "counts");
  const Object* c = counts ? counts->object() : nullptr;
  report.converted = Count(c, "converted");
  report.reused = Count(c, "reused");
  report.skipped = Count(c, "skipped");
  report.failed = Count(c, "failed");
  report.partial = Count(c, "partial");
  if (const Value* items = Field(*top, "items"); items && items->array())
    for (const auto& item : *items->array())
      if (const Object* o = item.object()) AddProblems(*o, report.problems);
  return report;
}

std::optional<ModconvReport> ReadModconvReport(const std::filesystem::path& file, std::string* error) {
  std::error_code size_ec;
  const auto size = std::filesystem::file_size(file, size_ec);
  if (!size_ec && size > kMaxReportBytes) {
    if (error) *error = "report is too large";
    return std::nullopt;
  }
  std::ifstream in(file, std::ios::binary);
  if (!in) return std::nullopt;
  std::ostringstream text;
  text << in.rdbuf();
  return ParseModconvReport(text.str(), error);
}

}  // namespace mgr_mods
