// A C/C++ lexer that is just precise enough for portability analysis:
// comments, line splices, string/char/raw-string literals, header names,
// preprocessor directive boundaries, identifiers, pp-numbers and punctuators.
// Tokens are views into the source buffer; positions are byte offsets.
#pragma once
#include <cstddef>
#include <string_view>
#include <vector>

namespace qnxport {

enum class Tok : unsigned char {
  Ident,
  Number,
  String,      // includes prefix and quotes, e.g. u8"abc" or R"x(...)x"
  Char,
  Punct,
  HeaderName,  // text between <> or "" after #include (no delimiters)
  Hash,        // '#' that starts a directive
  EndDirective // end of a directive's logical line
};

struct Token {
  Tok kind;
  std::string_view text;
  size_t pos;  // byte offset of the first character
};

std::vector<Token> lex(std::string_view src);

inline bool isIdStart(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || static_cast<unsigned char>(c) >= 0x80;
}
inline bool isIdChar(char c) { return isIdStart(c) || (c >= '0' && c <= '9'); }

}  // namespace qnxport
