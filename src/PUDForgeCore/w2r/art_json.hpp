// A JSON tree for the Remastered edition's own JSON files: TexturePacker atlases,
// Art/hd/sprites.json, the portrait sheets.
//
// hd_art.cpp reads atlases with a narrow scanner, which is right for an editor
// that only ever reads them. A mod rewrites them, and a rewrite has to give
// back everything it did not change — `meta`, keys no tool here knows about,
// the order the game's files list frames in — so this keeps the whole tree,
// keys in file order, and numbers as the text they were written as.
//
// The writer produces what RuneFoundry's System.Text.Json wrote
// (`WriteIndented`, the default encoder, CRLF as on Windows), so a file moved
// between the two programs does not change for nothing and an unchanged
// override is still recognised as unchanged.

#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace pf {
namespace w2r {

class JsonValue;
using JsonPtr = std::shared_ptr<JsonValue>;

class JsonValue {
 public:
  enum class Kind { Null, Bool, Number, String, Array, Object };

  static JsonPtr make_null();
  static JsonPtr make_bool(bool value);
  static JsonPtr make_int(long long value);
  static JsonPtr make_number(std::string digits);
  static JsonPtr make_string(std::string value);
  static JsonPtr make_array();
  static JsonPtr make_object();

  Kind kind() const { return kind_; }
  bool is_object() const { return kind_ == Kind::Object; }
  bool is_string() const { return kind_ == Kind::String; }
  bool is_number() const { return kind_ == Kind::Number; }

  /// A number as an int, when it is one. False for anything else, including
  /// a number with a fraction, which an atlas never holds.
  bool as_int(int& out) const;
  const std::string& text() const { return text_; }   ///< a string's value, a number's digits
  bool boolean() const { return flag_; }

  // Objects. Keys keep the order they were read or added in; setting a key
  // that exists replaces its value where it stands, as .NET's JsonObject does.
  const std::vector<std::pair<std::string, JsonPtr>>& fields() const { return fields_; }
  JsonPtr get(const std::string& key) const;
  void set(const std::string& key, JsonPtr value);
  int get_int(const std::string& key, int fallback) const;
  std::string get_string(const std::string& key) const;   ///< empty when absent

  std::vector<JsonPtr>& items() { return items_; }
  const std::vector<JsonPtr>& items() const { return items_; }

  JsonPtr clone() const;
  /// Structural equality, as JsonNode.DeepEquals: numbers compare by value.
  static bool equal(const JsonValue* a, const JsonValue* b);

 private:
  Kind kind_ = Kind::Null;
  bool flag_ = false;
  std::string text_;
  std::vector<JsonPtr> items_;
  std::vector<std::pair<std::string, JsonPtr>> fields_;
};

/// Parse a document. Null on anything that is not JSON.
JsonPtr parse_json(const char* text, size_t length);

/// Indented, two spaces, CRLF; the shape RuneFoundry wrote.
std::string write_json(const JsonValue& value);

/// A string escaped the way .NET's default encoder does it, quotes included.
std::string json_quote(const std::string& utf8);

}  // namespace w2r
}  // namespace pf
