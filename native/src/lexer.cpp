#include "lexer.hpp"

namespace qnxport {
namespace {

bool isStringPrefix(std::string_view id) {
  return id == "L" || id == "u" || id == "U" || id == "u8" || id == "R" || id == "LR" || id == "uR" || id == "UR" ||
         id == "u8R";
}

class Lexer {
 public:
  explicit Lexer(std::string_view s) : s_(s) { out_.reserve(s.size() / 5 + 16); }

  std::vector<Token> run() {
    while (i_ < s_.size()) step();
    if (inDirective_) emit(Tok::EndDirective, i_, i_);
    return std::move(out_);
  }

 private:
  std::string_view s_;
  size_t i_ = 0;
  bool atLineStart_ = true;
  bool inDirective_ = false;
  int directiveTokens_ = 0;  // tokens seen since '#'
  bool expectHeader_ = false;
  std::vector<Token> out_;

  char at(size_t k) const { return k < s_.size() ? s_[k] : '\0'; }

  void emit(Tok kind, size_t b, size_t e) {
    out_.push_back({kind, s_.substr(b, e - b), b});
    if (kind != Tok::Hash && kind != Tok::EndDirective) {
      atLineStart_ = false;
      if (inDirective_) {
        ++directiveTokens_;
        if (directiveTokens_ == 1 && kind == Tok::Ident) {
          auto t = s_.substr(b, e - b);
          expectHeader_ = (t == "include" || t == "include_next" || t == "import");
        } else if (directiveTokens_ > 1) {
          expectHeader_ = false;
        }
      }
    }
  }

  /** Length of a backslash-newline splice at k, or 0. */
  size_t splice(size_t k) const {
    if (at(k) != '\\') return 0;
    if (at(k + 1) == '\n') return 2;
    if (at(k + 1) == '\r' && at(k + 2) == '\n') return 3;
    return 0;
  }

  void newline() {
    if (inDirective_) {
      emit(Tok::EndDirective, i_, i_);
      inDirective_ = false;
      expectHeader_ = false;
    }
    atLineStart_ = true;
    ++i_;
  }

  void quoted(char q, size_t start) {  // i_ at opening quote
    ++i_;
    while (i_ < s_.size()) {
      char c = s_[i_];
      if (c == '\\') { i_ += 2; continue; }
      if (c == q) { ++i_; break; }
      if (c == '\n') break;  // unterminated: stop at end of line
      ++i_;
    }
    emit(q == '"' ? Tok::String : Tok::Char, start, i_);
  }

  void rawString(size_t start) {  // i_ at the opening quote of R"delim(
    size_t d = i_ + 1;
    size_t paren = d;
    while (paren < s_.size() && s_[paren] != '(' && paren - d <= 16 && s_[paren] != '\n') ++paren;
    if (at(paren) != '(') { quoted('"', start); return; }
    std::string_view delim = s_.substr(d, paren - d);
    size_t k = paren + 1;
    while (k < s_.size()) {
      if (s_[k] == ')' && s_.substr(k + 1, delim.size()) == delim && at(k + 1 + delim.size()) == '"') {
        k += delim.size() + 2;
        break;
      }
      ++k;
    }
    i_ = k;
    emit(Tok::String, start, i_);
  }

  void step() {
    const char c = s_[i_];
    if (size_t sp = splice(i_)) { i_ += sp; return; }
    if (c == '\n') { newline(); return; }
    if (c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v') { ++i_; return; }

    // comments
    if (c == '/' && at(i_ + 1) == '/') {
      while (i_ < s_.size() && s_[i_] != '\n') {
        if (size_t sp = splice(i_)) i_ += sp; else ++i_;
      }
      return;
    }
    if (c == '/' && at(i_ + 1) == '*') {
      size_t e = s_.find("*/", i_ + 2);
      i_ = e == std::string_view::npos ? s_.size() : e + 2;
      return;
    }

    // directive start
    if (c == '#' && atLineStart_ && !inDirective_) {
      inDirective_ = true;
      directiveTokens_ = 0;
      emit(Tok::Hash, i_, i_ + 1);
      atLineStart_ = false;
      ++i_;
      return;
    }

    // header names
    if (expectHeader_ && (c == '<' || c == '"')) {
      const char close = c == '<' ? '>' : '"';
      size_t e = i_ + 1;
      while (e < s_.size() && s_[e] != close && s_[e] != '\n') ++e;
      emit(Tok::HeaderName, i_ + 1, e);
      expectHeader_ = false;
      i_ = e < s_.size() && s_[e] == close ? e + 1 : e;
      return;
    }

    if (c == '"') { quoted('"', i_); return; }
    if (c == '\'') { quoted('\'', i_); return; }

    // pp-number
    if ((c >= '0' && c <= '9') || (c == '.' && at(i_ + 1) >= '0' && at(i_ + 1) <= '9')) {
      size_t b = i_++;
      while (i_ < s_.size()) {
        char d = s_[i_];
        if ((d == '+' || d == '-') && (s_[i_ - 1] == 'e' || s_[i_ - 1] == 'E' || s_[i_ - 1] == 'p' || s_[i_ - 1] == 'P')) { ++i_; continue; }
        if (isIdChar(d) || d == '.' || (d == '\'' && isIdChar(at(i_ + 1)))) { ++i_; continue; }
        break;
      }
      emit(Tok::Number, b, i_);
      return;
    }

    // identifiers (and literal prefixes)
    if (isIdStart(c)) {
      size_t b = i_;
      while (i_ < s_.size() && isIdChar(s_[i_])) ++i_;
      std::string_view id = s_.substr(b, i_ - b);
      if ((at(i_) == '"' || at(i_) == '\'') && isStringPrefix(id)) {
        if (id.back() == 'R' && at(i_) == '"') rawString(b);
        else quoted(at(i_), b);
        return;
      }
      emit(Tok::Ident, b, i_);
      return;
    }

    // punctuators (two-character ones that matter for #if expressions)
    static constexpr std::string_view two[] = {"&&", "||", "==", "!=", "<=", ">=", "<<", ">>", "::", "->", "##"};
    for (auto t : two) {
      if (s_.substr(i_, 2) == t) { emit(Tok::Punct, i_, i_ + 2); i_ += 2; return; }
    }
    emit(Tok::Punct, i_, i_ + 1);
    ++i_;
  }
};

}  // namespace

std::vector<Token> lex(std::string_view src) { return Lexer(src).run(); }

}  // namespace qnxport
