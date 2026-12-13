#include "ports.hpp"

#include <algorithm>
#include <cctype>
#include <set>
#include <string_view>
#include <unordered_map>


namespace qnxport {
namespace {

/** Lowercase, without '-', '_', '.' and '+': "aws-c-common" → "awsccommon", "grpc++" → "grpc". */
std::string key(std::string_view s) {
  std::string k;
  for (char c : s) {
    if (c == '-' || c == '_' || c == '.' || c == '+') continue;
    k += char(std::tolower(static_cast<unsigned char>(c)));
  }
  return k;
}

// Names a build file uses for a library → the port's directory name (keys as produced by key()).
const std::unordered_map<std::string, std::string>& aliases() {
  static const std::unordered_map<std::string, std::string> m = {
      {"z", "zlib"}, {"uv", "libuv"}, {"png", "libpng"}, {"png16", "libpng"}, {"jpeg", "libjpeg-turbo"}, {"turbojpeg", "libjpeg-turbo"},
      {"xml2", "libxml2"}, {"expat", "libexpat"}, {"eigen3", "eigen"}, {"sqlite3", "sqlite"}, {"bz2", "bzip2"}, {"gtest", "googletest"},
      {"gmock", "googletest"}, {"gtestmain", "googletest"}, {"ev", "libev"}, {"event", "libevent"}, {"eventcore", "libevent"},
      {"eventpthreads", "libevent"}, {"zmq", "libzmq"}, {"zeromq", "libzmq"}, {"yaml", "libyaml"}, {"yaml01", "libyaml"},
      {"usb10", "libusb"}, {"usb", "libusb"}, {"ffi", "libffi"}, {"iconv", "libiconv"}, {"ssh2", "libssh2"},
      {"websockets", "libwebsockets"}, {"lua51", "lua"}, {"lua52", "lua"}, {"lua53", "lua"}, {"lua54", "lua"},
      {"cares", "c-ares"}, {"pcre28", "pcre2"}, {"pcre2posix", "pcre2"}, {"brotlienc", "brotli"}, {"brotlidec", "brotli"},
      {"brotlicommon", "brotli"}, {"absl", "abseil-cpp"}, {"abseil", "abseil-cpp"}, {"pixman1", "pixman"}, {"glib20", "glib"},
      {"gobject20", "glib"}, {"gio20", "glib"}, {"sdl2", "SDL"}, {"sdl3", "SDL"}, {"opencv4", "opencv"}, {"tbb", "oneTBB"},
      {"sndfile", "libsndfile"}, {"openal", "openal-soft"}, {"xkbcommon", "libxkbcommon"}, {"waylandclient", "wayland"},
      {"waylandserver", "wayland"}, {"yuv", "libyuv"}, {"capnp", "capnproto"}, {"capnproto", "capnproto"}, {"fastcdr", "Fast-CDR"},
      {"fastrtps", "Fast-DDS"}, {"fastdds", "Fast-DDS"}, {"vsomeip3", "vsomeip"}, {"automotivedlt", "dlt-daemon"}, {"dlt", "dlt-daemon"},
      {"icuuc", "icu"}, {"icui18n", "icu"}, {"icudata", "icu"}, {"s2n", "s2n-tls"}, {"datrie", "libdatrie"}, {"thai", "libthai"},
      {"intl", "gettext-runtime"}, {"metal", "libmetal"}, {"openamp", "open-amp"}, {"amqpcpp", "amqp-cpp"}, {"torch", "pytorch"},
      {"tensorflowlite", "tensorflow"}, {"graphite2", "graphite"}, {"freetype2", "freetype"}, {"gdkpixbuf20", "gdk-pixbuf"},
      {"gtk3", "gtk"}, {"gtk4", "gtk"}, {"cjson", "cJSON"}, {"protobuflite", "protobuf"}, {"libprotobuf", "protobuf"},
      {"grpcpp", "grpc"}, {"zstd", "zstd"}, {"lz4", "lz4"}, {"foonathanmemory", "foonathan_memory_vendor"}, {"lelycore", "lely-core"},
      {"openblas", "OpenBLAS"}, {"suitesparseconfig", "SuiteSparse"}, {"onnxruntime", "onnxruntime"}, {"jsoncpp", ""},
  };
  return m;
}

// Port names that are also common words: only trusted from find_package()/pkg-config/project(), never from a -l or directory name.
bool genericName(std::string_view port) {
  static const std::set<std::string_view> s = {"memory", "tree", "check", "bash", "vim", "perl5", "rust", "qt", "benchmark",
                                               "numpy", "numpy2", "pandas", "tftp-hpa", "ros2", "SDL", "icu"};
  return s.count(port) > 0;
}

/** The port for a library/project name, or "" when there is none. */
std::string lookup(std::string_view name) {
  static const std::unordered_map<std::string, std::string> idx = [] {
    std::unordered_map<std::string, std::string> m;
    for (std::string_view p : QNX_PORTS) m[key(p)] = std::string(p);
    return m;
  }();
  std::string k = key(name);
  if (k.empty()) return {};
  if (auto a = aliases().find(k); a != aliases().end()) return a->second;
  if (auto it = idx.find(k); it != idx.end()) return it->second;
  if (k.rfind("lib", 0) == 0) {
    if (auto it = idx.find(k.substr(3)); it != idx.end()) return it->second;
    if (auto a = aliases().find(k.substr(3)); a != aliases().end()) return a->second;
  } else if (auto it = idx.find("lib" + k); it != idx.end()) {
    return it->second;
  }
  return {};
}

int lineOf(const std::string& text, size_t pos) { return int(std::count(text.begin(), text.begin() + long(pos), '\n')); }

bool identChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == '.' || c == '+'; }

/** Words inside the parentheses that follow `fn(` (case-insensitive), for each call. Calls back with (word, offset). */
template <class F>
void callArgs(const std::string& text, std::string_view fn, F&& each) {
  std::string lower(text.size(), ' ');
  std::transform(text.begin(), text.end(), lower.begin(), [](char c) { return char(std::tolower(static_cast<unsigned char>(c))); });
  for (size_t p = lower.find(fn); p != std::string::npos; p = lower.find(fn, p + 1)) {
    if (p > 0 && (identChar(text[p - 1]))) continue;
    size_t q = p + fn.size();
    while (q < text.size() && (text[q] == ' ' || text[q] == '\t')) ++q;
    if (q >= text.size() || text[q] != '(') continue;
    const size_t close = text.find(')', q);
    if (close == std::string::npos) continue;
    std::vector<std::pair<std::string, size_t>> words;
    for (size_t i = q + 1; i < close;) {
      if (!identChar(text[i]) && text[i] != ':') { ++i; continue; }
      size_t j = i;
      while (j < close && (identChar(text[j]) || text[j] == ':')) ++j;
      words.emplace_back(text.substr(i, j - i), i);
      i = j;
    }
    each(words);
  }
}

}  // namespace


std::vector<PortHit> findQnxPorts(const std::string& rootName, const std::vector<NamedText>& buildFiles,
                                  const std::vector<std::string>& vendoredDirs) {
  std::vector<PortHit> hits;
  std::set<std::string> seen;
  auto add = [&](const std::string& name, bool strong, std::string via, const std::string& file, int line, bool self = false) {
    std::string port = lookup(name);
    if (port.empty() || (!strong && genericName(port))) return;
    if (self) {
      for (auto& h : hits) if (h.port == port) h.self = true;  // keep the first sighting, but mark it
    }
    if (!seen.insert(port).second) return;
    hits.push_back({port, std::move(via), file, line, self});
  };

  // The project itself: CMake project(), meson project(), AC_INIT(), or the directory name.
  for (const auto& b : buildFiles) {
    const bool top = b.rel.find('/') == std::string::npos;
    if (!top) continue;
    callArgs(b.text, "project", [&](auto& w) {
      if (!w.empty()) add(w[0].first, true, "project(" + w[0].first + ")", b.rel, lineOf(b.text, w[0].second), true);
    });
    callArgs(b.text, "ac_init", [&](auto& w) {
      if (!w.empty()) add(w[0].first, true, "AC_INIT(" + w[0].first + ")", b.rel, lineOf(b.text, w[0].second), true);
    });
  }
  if (hits.empty()) add(rootName, true, "directory name", "", -1, true);

  for (const auto& b : buildFiles) {
    // find_package(ZLIB) / find_dependency(ZLIB)
    for (std::string_view fn : {"find_package", "find_dependency"})
      callArgs(b.text, fn, [&](auto& w) {
        if (!w.empty()) add(w[0].first, true, std::string(fn) + "(" + w[0].first + ")", b.rel, lineOf(b.text, w[0].second));
      });
    // pkg_check_modules(VAR [REQUIRED] mod>=1.0 ...), PKG_CHECK_MODULES([VAR], [mod >= 1])
    for (std::string_view fn : {"pkg_check_modules", "pkg_search_module"})
      callArgs(b.text, fn, [&](auto& w) {
        for (size_t i = 1; i < w.size(); ++i) {
          const std::string& m = w[i].first;
          if (m == "REQUIRED" || m == "QUIET" || m == "IMPORTED_TARGET" || m == "GLOBAL" || m == "NO_CMAKE_PATH" ||
              std::isdigit(static_cast<unsigned char>(m[0])))
            continue;
          add(m, true, "pkg-config " + m, b.rel, lineOf(b.text, w[i].second));
        }
      });
    // meson: dependency('zlib')
    callArgs(b.text, "dependency", [&](auto& w) {
      if (!w.empty()) add(w[0].first, true, "dependency('" + w[0].first + "')", b.rel, lineOf(b.text, w[0].second));
    });
    // Imported targets: ZLIB::ZLIB, CURL::libcurl, GTest::gtest
    for (size_t p = b.text.find("::"); p != std::string::npos; p = b.text.find("::", p + 2)) {
      size_t s = p;
      while (s > 0 && (std::isalnum(static_cast<unsigned char>(b.text[s - 1])) || b.text[s - 1] == '_')) --s;
      if (s == p || (s > 0 && b.text[s - 1] == '$')) continue;
      const std::string ns = b.text.substr(s, p - s);
      if (ns == "Threads" || ns == "PkgConfig" || ns == "CMAKE") continue;
      add(ns, true, ns + "::", b.rel, lineOf(b.text, s));
    }
    // -lz, -luv (Makefiles, link flags)
    for (size_t p = b.text.find("-l"); p != std::string::npos; p = b.text.find("-l", p + 2)) {
      if (p > 0 && !(b.text[p - 1] == ' ' || b.text[p - 1] == '\t' || b.text[p - 1] == '"' || b.text[p - 1] == '='  || b.text[p - 1] == '(')) continue;
      size_t e = p + 2;
      while (e < b.text.size() && (std::isalnum(static_cast<unsigned char>(b.text[e])) || b.text[e] == '_' || b.text[e] == '+' || b.text[e] == '-' || b.text[e] == '.')) ++e;
      if (e == p + 2) continue;
      const std::string lib = b.text.substr(p + 2, e - p - 2);
      add(lib, false, "-l" + lib, b.rel, lineOf(b.text, p));
    }
  }
  // Vendored copies: deps/lua, third_party/zlib, external/googletest, git submodules
  for (const auto& d : vendoredDirs) {
    const size_t slash = d.rfind('/');
    add(slash == std::string::npos ? d : d.substr(slash + 1), false, d + "/", d, -1);
  }
  std::stable_sort(hits.begin(), hits.end(), [](const PortHit& a, const PortHit& b) { return a.self > b.self; });
  return hits;
}

}  // namespace qnxport
