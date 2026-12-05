#include "echotrace/analysis/benchmark.hpp"
#include "echotrace/analysis/baseline.hpp"
#include "echotrace/core/version.hpp"
#include "echotrace/utilities/thread_pool.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <random>
#include <sstream>
#include <thread>
#include <unordered_map>

namespace echotrace::analysis
{

namespace
{

double round2(double v) noexcept
{
    return std::round(v * 100.0) / 100.0;
}

double round4(double v) noexcept
{
    return std::round(v * 10000.0) / 10000.0;
}

std::string platform_summary()
{
    std::ostringstream os;
#if defined(_WIN32)
    os << "Windows";
#elif defined(__linux__)
    os << "Linux";
#elif defined(__APPLE__)
    os << "macOS";
#else
    os << "POSIX";
#endif
#if defined(__x86_64__) || defined(_M_X64)
    os << " x86_64";
#elif defined(__aarch64__) || defined(_M_ARM64)
    os << " arm64";
#endif
    os << " (" << std::max(1u, std::thread::hardware_concurrency()) << " hw threads)";
    return os.str();
}

struct GroundTruthDoc
{
    std::string filename;
    Language language = Language::Cpp;
    std::string source;
    std::size_t clone_group = 0; // Non-zero group ID within same language -> positive clone pair.
    std::string category;
};

struct AlgoParts
{
    std::string fn_a;
    std::string fn_b;
};

AlgoParts build_cpp_group(Language lang,
                          std::size_t group_variant,
                          std::mt19937_64& rng,
                          std::size_t padding_lines,
                          const std::string& pfx,
                          bool comments,
                          bool alt_fmt,
                          bool renamed,
                          bool lit_changed,
                          bool inserted_stmt,
                          bool deleted_stmt,
                          bool modified_expr)
{
    const std::string v0 = renamed ? "arr_data" : "items";
    const std::string v1 = renamed ? "len_n" : "count";
    const std::string v2 = renamed ? "acc_out" : "result";
    const std::string v3 = renamed ? "cursor" : "idx";
    const std::string c1 = std::to_string(lit_changed ? (rng() % 70 + 17) : (rng() % 13 + 3));
    const std::string c2 = std::to_string(lit_changed ? (rng() % 90 + 31) : (rng() % 11 + 5));
    const std::string sp = alt_fmt ? "  " : "    ";
    const std::string cmt = comments ? " /* clone variant */ " : "";
    const std::string op1 = modified_expr ? "*" : "+";
    const std::string cls_head = (lang == Language::Java)
        ? ("class " + pfx + "Unit" + (renamed ? "Alt" : "Ref") + " {\n")
        : "";
    const std::string cls_tail = (lang == Language::Java) ? "}\n" : "";

    AlgoParts out;
    std::ostringstream fa;
    std::ostringstream fb;
    const std::size_t algo = group_variant % 3;

    if (algo == 0)
    {
        fa << "int " << pfx << (renamed ? "_search_renamed(" : "_search_base(")
           << "const int* " << v0 << ", int " << v1 << ", int key) {\n";
        if (comments) fa << sp << "// binary search phase\n";
        fa << sp << "int lo = 0, hi = " << v1 << " - 1;\n";
        if (inserted_stmt) fa << sp << "int probes = 0;\n";
        fa << sp << "while (lo <= hi) {\n";
        if (inserted_stmt) fa << sp << "    ++probes;\n";
        fa << sp << "    int mid = lo + (hi - lo) / 2;" << cmt << "\n"
           << sp << "    if (" << v0 << "[mid] == key) return mid;\n"
           << sp << "    if (" << v0 << "[mid] < key) lo = mid + 1;\n"
           << sp << "    else hi = mid - 1;\n"
           << sp << "}\n";
        if (!deleted_stmt) fa << sp << "int " << v2 << " = (" << v1 << " " << op1 << " " << c1 << ") + " << c2 << ";\n";
        else fa << sp << "int " << v2 << " = " << c2 << ";\n";
        for (std::size_t p = 0; p < padding_lines / 10; ++p)
        {
            fa << sp << "if (" << v2 << " > " << (p + 2) << ") " << v2 << " -= " << c1 << ";\n";
        }
        fa << sp << "return " << v2 << ";\n}\n";

        fb << "int " << pfx << (renamed ? "_score_renamed(" : "_score_base(")
           << "const int* " << v0 << ", int " << v1 << ") {\n"
           << sp << "int " << v2 << " = 0;\n"
           << sp << "for (int " << v3 << " = 0; " << v3 << " < " << v1 << "; ++" << v3 << ") {\n"
           << sp << "    " << v2 << " += " << v0 << "[" << v3 << "] " << op1 << " " << c1 << ";\n"
           << sp << "}\n"
           << sp << "return " << v2 << ";\n}\n";
    }
    else if (algo == 1)
    {
        fa << "unsigned int " << pfx << (renamed ? "_crc_alt(" : "_crc_ref(")
           << "const unsigned char* " << v0 << ", int " << v1 << ") {\n";
        if (comments) fa << sp << "// tableless CRC step\n";
        fa << sp << "unsigned int crc = 0xFFFFFFFFU;\n";
        if (inserted_stmt) fa << sp << "unsigned int rounds = 0U;\n";
        fa << sp << "for (int " << v3 << " = 0; " << v3 << " < " << v1 << "; ++" << v3 << ") {\n"
           << sp << "    crc ^= static_cast<unsigned int>(" << v0 << "[" << v3 << "]);\n"
           << sp << "    for (int bit = 0; bit < 8; ++bit) {\n";
        if (inserted_stmt) fa << sp << "        ++rounds;\n";
        fa << sp << "        crc = (crc & 1U) ? ((crc >> 1) ^ 0xEDB88320U) : (crc >> 1);\n"
           << sp << "    }\n"
           << sp << "}\n";
        if (!deleted_stmt) fa << sp << "crc ^= static_cast<unsigned int>(" << c1 << " " << op1 << " " << c2 << ");\n";
        fa << sp << "return ~crc;\n}\n";

        fb << "int " << pfx << (renamed ? "_histogram_alt(" : "_histogram_ref(")
           << "const int* " << v0 << ", int " << v1 << ", int buckets) {\n"
           << sp << "int non_zero = 0;\n"
           << sp << "for (int " << v3 << " = 0; " << v3 << " < " << v1 << "; ++" << v3 << ") {\n"
           << sp << "    if (" << v0 << "[" << v3 << "] >= 0 && " << v0 << "[" << v3 << "] < buckets) ++non_zero;\n"
           << sp << "}\n"
           << sp << "return non_zero;\n}\n";
    }
    else
    {
        fa << "double " << pfx << (renamed ? "_interp_alt(" : "_interp_ref(")
           << "const double* xs, const double* ys, int " << v1 << ", double xq) {\n";
        if (comments) fa << sp << "// piecewise linear interpolation\n";
        fa << sp << "if (" << v1 << " <= 0) return 0.0;\n"
           << sp << "if (xq <= xs[0]) return ys[0];\n"
           << sp << "if (xq >= xs[" << v1 << " - 1]) return ys[" << v1 << " - 1];\n";
        if (inserted_stmt) fa << sp << "int span = 0;\n";
        fa << sp << "for (int " << v3 << " = 1; " << v3 << " < " << v1 << "; ++" << v3 << ") {\n";
        if (inserted_stmt) fa << sp << "    ++span;\n";
        fa << sp << "    if (xq <= xs[" << v3 << "]) {\n"
           << sp << "        double t = (xq - xs[" << v3 << " - 1]) / (xs[" << v3 << "] - xs[" << v3 << " - 1]);\n"
           << sp << "        return ys[" << v3 << " - 1] + t * (ys[" << v3 << "] - ys[" << v3 << " - 1]);\n"
           << sp << "    }\n"
           << sp << "}\n";
        if (!deleted_stmt) fa << sp << "return ys[" << v1 << " - 1] + " << c1 << ".0;\n}\n";
        else fa << sp << "return ys[" << v1 << " - 1];\n}\n";

        fb << "int " << pfx << (renamed ? "_rle_alt(" : "_rle_ref(")
           << "const int* " << v0 << ", int " << v1 << ") {\n"
           << sp << "int runs = (" << v1 << " > 0) ? 1 : 0;\n"
           << sp << "for (int " << v3 << " = 1; " << v3 << " < " << v1 << "; ++" << v3 << ") {\n"
           << sp << "    if (" << v0 << "[" << v3 << "] != " << v0 << "[" << v3 << " - 1]) ++runs;\n"
           << sp << "}\n"
           << sp << "return runs " << op1 << " " << c2 << ";\n}\n";
    }

    out.fn_a = fa.str();
    out.fn_b = fb.str();
    if (lang == Language::Java)
    {
        out.fn_a = cls_head + out.fn_a + out.fn_b + cls_tail;
        out.fn_b.clear();
    }
    return out;
}

std::string emit_negative_idiom(Language lang, std::size_t idiom, const std::string& fn)
{
    if (lang == Language::C || lang == Language::Cpp)
    {
        switch (idiom % 19)
        {
        case 0:
            return "struct " + fn + "_P { double x; double y; double z; };\n"
                   "static double " + fn + "(struct " + fn + "_P u, struct " + fn + "_P w) {\n"
                   "    return u.x * w.x + u.y * w.y + u.z * w.z;\n}\n";
        case 1:
            return "static int " + fn + "(int code, int flags) {\n"
                   "    switch (code & 3) {\n"
                   "        case 0: return flags & 15;\n"
                   "        case 1: return (flags << 2) | 1;\n"
                   "        case 2: return flags >> 1;\n"
                   "        default: return -99;\n    }\n}\n";
        case 2:
            return "static double " + fn + "(double a, double b, int depth) {\n"
                   "    if (depth <= 0) return a - b;\n"
                   "    return " + fn + "((a + b) * 0.5, b * 0.25, depth - 1) + 1.5;\n}\n";
        case 3:
            return "static unsigned long " + fn + "(unsigned long p, unsigned long q) {\n"
                   "    while (q != 0UL) { unsigned long r = p % q; p = q; q = r; }\n"
                   "    return p;\n}\n";
        case 4:
            return "static long " + fn + "(long n) {\n"
                   "    long rev = 0L;\n"
                   "    do { rev = rev * 10L + (n % 10L); n /= 10L; } while (n > 0L);\n"
                   "    return rev;\n}\n";
        case 5:
            return "static int " + fn + "(int a, int b, int c) {\n"
                   "    int lo = (a < b) ? a : b;\n"
                   "    int hi = (a > b) ? a : b;\n"
                   "    return (c < lo) ? lo : ((c > hi) ? hi : c);\n}\n";
        case 6:
            return "static void " + fn + "(int* a, int n) {\n"
                   "    for (int i = 1; i < n; ++i) {\n"
                   "        if (a[i - 1] > a[i]) { int t = a[i - 1]; a[i - 1] = a[i]; a[i] = t; }\n    }\n}\n";
        case 7:
            return "static double " + fn + "(const double mat[4][4], int dim) {\n"
                   "    double tr = 0.0;\n"
                   "    for (int r = 0; r < dim; ++r) { tr += mat[r][r]; }\n"
                   "    return tr;\n}\n";
        case 8:
            return "static int " + fn + "(char ch) {\n"
                   "    if (ch >= '0' && ch <= '9') return 1;\n"
                   "    if (ch >= 'a' && ch <= 'z') return 2;\n"
                   "    return (ch >= 'A' && ch <= 'Z') ? 3 : 0;\n}\n";
        case 9:
            return "static unsigned int " + fn + "(const unsigned char* buf, int len) {\n"
                   "    unsigned int h = 2166136261U;\n"
                   "    for (int i = 0; i < len; ++i) { h = (h ^ buf[i]) * 16777619U; }\n"
                   "    return h;\n}\n";
        case 10:
            return "static unsigned long " + fn + "(unsigned long base, unsigned long exp, unsigned long mod) {\n"
                   "    unsigned long res = 1UL;\n"
                   "    for (; exp > 0UL; exp >>= 1) {\n"
                   "        if (exp & 1UL) res = (res * base) % mod;\n"
                   "        base = (base * base) % mod;\n    }\n    return res;\n}\n";
        case 11:
            return "static int " + fn + "(unsigned int x) {\n"
                   "    int parity = 0;\n"
                   "    while (x != 0U) { parity ^= 1; x &= (x - 1U); }\n"
                   "    return parity;\n}\n";
        case 12:
            return "static float " + fn + "(float lo, float hi, float t) {\n"
                   "    float u = (t < 0.0f) ? 0.0f : ((t > 1.0f) ? 1.0f : t);\n"
                   "    return lo + (hi - lo) * u;\n}\n";
        case 13:
            return "static unsigned int " + fn + "(unsigned int byte) {\n"
                   "    return ((byte >> 4) & 0x0FU) | ((byte & 0x0FU) << 4);\n}\n";
        case 14:
            return "static long " + fn + "(int steps) {\n"
                   "    long a = 0L, b = 1L;\n"
                   "    while (steps-- > 0) { long c = a + b; a = b; b = c; }\n    return a;\n}\n";
        case 15:
            return "static double " + fn + "(int terms) {\n"
                   "    double p = 1.0;\n"
                   "    for (int k = 1; k <= terms; ++k) { double f = 4.0 * k * k; p *= f / (f - 1.0); }\n    return p;\n}\n";
        case 16:
            return "static double " + fn + "(double ax, double ay, double bx, double by) {\n"
                   "    double c = ax * by - ay * bx;\n    return (c < 0.0) ? -c : c;\n}\n";
        case 17:
            return "static int " + fn + "(unsigned long mask, int idx) {\n"
                   "    return (idx >= 0 && idx < 32 && ((mask >> idx) & 1UL) != 0UL) ? 1 : 0;\n}\n";
        default:
            return "static double " + fn + "(double x, double tol) {\n"
                   "    double g = 1.0;\n    while (g * g - x > tol || x - g * g > tol) { g = 0.5 * (g + x / g); }\n    return g;\n}\n";
        }
    }

    if (lang == Language::Python)
    {
        switch (idiom % 19)
        {
        case 0:
            return "class " + fn + "Pt:\n"
                   "    def __init__(self, x, y, z):\n        self.x, self.y, self.z = x, y, z\n"
                   "    def dot(self, o):\n        return self.x * o.x + self.y * o.y + self.z * o.z\n";
        case 1:
            return "def " + fn + "(code, flags):\n"
                   "    if code == 0:\n        return flags & 15\n"
                   "    elif code == 1:\n        return (flags << 2) | 1\n"
                   "    return -99 if code != 2 else (flags >> 1)\n";
        case 2:
            return "def " + fn + "(a, b, depth):\n"
                   "    if depth <= 0:\n        return a - b\n"
                   "    return " + fn + "((a + b) * 0.5, b * 0.25, depth - 1) + 1.5\n";
        case 3:
            return "def " + fn + "(p, q):\n    while q != 0:\n        p, q = q, p % q\n    return p\n";
        case 4:
            return "def " + fn + "(words):\n"
                   "    counts = {}\n"
                   "    for w in words:\n        counts[w] = counts.get(w, 0) + 1\n"
                   "    return counts\n";
        case 5:
            return "def " + fn + "(a, b, c):\n"
                   "    lo = a if a < b else b\n"
                   "    hi = a if a > b else b\n"
                   "    return lo if c < lo else (hi if c > hi else c)\n";
        case 6:
            return "def " + fn + "(xs):\n    return [v * v for v in xs if v % 2 == 0]\n";
        case 7:
            return "def " + fn + "(mat):\n    return sum(mat[i][i] for i in range(len(mat)))\n";
        case 8:
            return "def " + fn + "(ch):\n    if '0' <= ch <= '9':\n        return 1\n    return 2 if 'a' <= ch <= 'z' else 0\n";
        case 9:
            return "def " + fn + "(data):\n"
                   "    h = 2166136261\n"
                   "    for byte in data:\n        h = ((h ^ byte) * 16777619) & 0xFFFFFFFF\n"
                   "    return h\n";
        case 10:
            return "def " + fn + "(base, exp, mod):\n"
                   "    res = 1\n"
                   "    while exp > 0:\n"
                   "        if exp & 1:\n            res = (res * base) % mod\n"
                   "        base = (base * base) % mod\n        exp >>= 1\n    return res\n";
        case 11:
            return "def " + fn + "(x):\n    par = 0\n    while x != 0:\n        par ^= 1\n        x &= x - 1\n    return par\n";
        case 12:
            return "def " + fn + "(lo, hi, t):\n"
                   "    u = 0.0 if t < 0.0 else (1.0 if t > 1.0 else t)\n    return lo + (hi - lo) * u\n";
        case 13:
            return "def " + fn + "(byte):\n    return ((byte >> 4) & 15) | ((byte & 15) << 4)\n";
        case 14:
            return "def " + fn + "(steps):\n    a, b = 0, 1\n    for _ in range(steps):\n        a, b = b, a + b\n    return a\n";
        case 15:
            return "def " + fn + "(terms):\n    p = 1.0\n    for k in range(1, terms + 1):\n        f = 4.0 * k * k\n        p *= f / (f - 1.0)\n    return p\n";
        case 16:
            return "def " + fn + "(ax, ay, bx, by):\n    return abs(ax * by - ay * bx)\n";
        case 17:
            return "def " + fn + "(mask, idx):\n    return 1 if 0 <= idx < 32 and ((mask >> idx) & 1) else 0\n";
        default:
            return "def " + fn + "(x, tol):\n    g = 1.0\n    while abs(g * g - x) > tol:\n        g = 0.5 * (g + x / g)\n    return g\n";
        }
    }

    if (lang == Language::Java)
    {
        switch (idiom % 19)
        {
        case 0:
            return "static double " + fn + "(double ax, double ay, double bx, double by) { return ax * bx + ay * by; }\n";
        case 1:
            return "static int " + fn + "(int code, int flags) {\n"
                   "    switch (code & 3) { case 0: return flags & 15; case 1: return (flags << 2) | 1; default: return -99; }\n}\n";
        case 2:
            return "static double " + fn + "(double a, double b, int d) {\n"
                   "    if (d <= 0) return a - b;\n    return " + fn + "((a + b) * 0.5, b * 0.25, d - 1) + 1.5;\n}\n";
        case 3:
            return "static long " + fn + "(long p, long q) { while (q != 0L) { long r = p % q; p = q; q = r; } return p; }\n";
        case 4:
            return "static long " + fn + "(long n) { long r = 0L; do { r = r * 10L + (n % 10L); n /= 10L; } while (n > 0L); return r; }\n";
        case 5:
            return "static int " + fn + "(int a, int b, int c) { int lo = (a < b) ? a : b; int hi = (a > b) ? a : b; return (c < lo) ? lo : ((c > hi) ? hi : c); }\n";
        case 6:
            return "static void " + fn + "(int[] a) { for (int i = 1; i < a.length; i++) { if (a[i - 1] > a[i]) { int t = a[i - 1]; a[i - 1] = a[i]; a[i] = t; } } }\n";
        case 7:
            return "static double " + fn + "(double[][] m) { double tr = 0.0; for (int i = 0; i < m.length; i++) tr += m[i][i]; return tr; }\n";
        case 8:
            return "static int " + fn + "(char ch) { if (ch >= '0' && ch <= '9') return 1; return (ch >= 'a' && ch <= 'z') ? 2 : 0; }\n";
        case 9:
            return "static int " + fn + "(byte[] buf) { int h = 0x811c9dc5; for (byte b : buf) h = (h ^ (b & 0xff)) * 0x01000193; return h; }\n";
        case 10:
            return "static long " + fn + "(long base, long exp, long mod) { long r = 1L; while (exp > 0L) { if ((exp & 1L) != 0L) r = (r * base) % mod; base = (base * base) % mod; exp >>= 1; } return r; }\n";
        case 11:
            return "static int " + fn + "(int x) { int p = 0; while (x != 0) { p ^= 1; x &= x - 1; } return p; }\n";
        case 12:
            return "static float " + fn + "(float lo, float hi, float t) { float u = (t < 0f) ? 0f : ((t > 1f) ? 1f : t); return lo + (hi - lo) * u; }\n";
        case 13:
            return "static int " + fn + "(int v) { return ((v >> 4) & 15) | ((v & 15) << 4); }\n";
        case 14:
            return "static long " + fn + "(int steps) { long a = 0L, b = 1L; while (steps-- > 0) { long c = a + b; a = b; b = c; } return a; }\n";
        case 15:
            return "static double " + fn + "(int terms) { double p = 1.0; for (int k = 1; k <= terms; k++) { double f = 4.0 * k * k; p *= f / (f - 1.0); } return p; }\n";
        case 16:
            return "static double " + fn + "(double x1, double y1, double x2, double y2) { double z = x1 * y2 - y1 * x2; return z < 0 ? -z : z; }\n";
        case 17:
            return "static boolean " + fn + "(long mask, int idx) { return idx >= 0 && idx < 32 && ((mask >> idx) & 1L) != 0L; }\n";
        default:
            return "static double " + fn + "(double x, double tol) { double g = 1.0; while (Math.abs(g * g - x) > tol) g = 0.5 * (g + x / g); return g; }\n";
        }
    }

    const bool is_ts = (lang == Language::TypeScript);
    const std::string num = is_ts ? ": number" : "";
    switch (idiom % 19)
    {
    case 0:
        return "class " + fn + "Vec { constructor(x" + num + ", y" + num + ") { this.x = x; this.y = y; } }\n";
    case 1:
        return "function " + fn + "(code" + num + ", flags" + num + ")" + num +
               " { switch (code & 3) { case 0: return flags & 15; case 1: return (flags << 2) | 1; default: return -99; } }\n";
    case 2:
        return "function " + fn + "(a" + num + ", b" + num + ", d" + num + ")" + num +
               " { if (d <= 0) return a - b; return " + fn + "((a + b) * 0.5, b * 0.25, d - 1) + 1.5; }\n";
    case 3:
        return "function " + fn + "(p" + num + ", q" + num + ")" + num +
               " { while (q !== 0) { const r = p % q; p = q; q = r; } return p; }\n";
    case 4:
        return "function " + fn + "(n" + num + ")" + num +
               " { let r = 0; do { r = r * 10 + (n % 10); n = Math.trunc(n / 10); } while (n > 0); return r; }\n";
    case 5:
        return "function " + fn + "(a" + num + ", b" + num + ", c" + num + ")" + num +
               " { const lo = a < b ? a : b; const hi = a > b ? a : b; return c < lo ? lo : (c > hi ? hi : c); }\n";
    case 6:
        return "function " + fn + "(arr" + (is_ts ? ": number[]" : "") + ")" + (is_ts ? ": void" : "") +
               " { for (let i = 1; i < arr.length; i++) { if (arr[i - 1] > arr[i]) { const t = arr[i - 1]; arr[i - 1] = arr[i]; arr[i] = t; } } }\n";
    case 7:
        return "function " + fn + "(m" + (is_ts ? ": number[][]" : "") + ")" + num +
               " { let tr = 0; for (let i = 0; i < m.length; i++) tr += m[i][i]; return tr; }\n";
    case 8:
        return "const " + fn + " = (ch" + (is_ts ? ": string" : "") + ")" + num +
               " => (ch >= '0' && ch <= '9' ? 1 : (ch >= 'a' && ch <= 'z' ? 2 : 0));\n";
    case 9:
        return "function " + fn + "(bytes" + (is_ts ? ": number[]" : "") + ")" + num +
               " { let h = 2166136261; for (const b of bytes) h = Math.imul(h ^ b, 16777619); return h >>> 0; }\n";
    case 10:
        return "function " + fn + "(base" + num + ", exp" + num + ", mod" + num + ")" + num +
               " { let r = 1; while (exp > 0) { if (exp & 1) r = (r * base) % mod; base = (base * base) % mod; exp >>= 1; } return r; }\n";
    case 11:
        return "function " + fn + "(x" + num + ")" + num +
               " { let p = 0; while (x !== 0) { p ^= 1; x &= x - 1; } return p; }\n";
    case 12:
        return "function " + fn + "(lo" + num + ", hi" + num + ", t" + num + ")" + num +
               " { const u = t < 0 ? 0 : (t > 1 ? 1 : t); return lo + (hi - lo) * u; }\n";
    case 13:
        return "function " + fn + "(v" + num + ")" + num + " { return ((v >> 4) & 15) | ((v & 15) << 4); }\n";
    case 14:
        return "function " + fn + "(steps" + num + ")" + num +
               " { let a = 0, b = 1; while (steps-- > 0) { const c = a + b; a = b; b = c; } return a; }\n";
    case 15:
        return "function " + fn + "(terms" + num + ")" + num +
               " { let p = 1; for (let k = 1; k <= terms; k++) { const f = 4 * k * k; p *= f / (f - 1); } return p; }\n";
    case 16:
        return "const " + fn + " = (ax" + num + ", ay" + num + ", bx" + num + ", by" + num + ")" + num +
               " => Math.abs(ax * by - ay * bx);\n";
    case 17:
        return "function " + fn + "(mask" + num + ", idx" + num + ")" + (is_ts ? ": boolean" : "") +
               " { return idx >= 0 && idx < 32 && ((mask >> idx) & 1) !== 0; }\n";
    default:
        return "function " + fn + "(x" + num + ", tol" + num + ")" + num +
               " { let g = 1; while (Math.abs(g * g - x) > tol) { g = 0.5 * (g + x / g); } return g; }\n";
    }
}

// Combinatorially generate non-repeating unordered tuples over 19 idioms without
// modular repeat every 57 negative files, while mixing in seeded ordering/permutation.
std::string build_negative_source(Language lang,
                                  std::size_t neg_idx,
                                  std::size_t total_neg,
                                  const std::string& pfx,
                                  std::uint64_t seed)
{
    std::mt19937_64 local_rng(
        static_cast<std::uint64_t>(seed) ^
        (static_cast<std::uint64_t>(lang) * std::uint64_t{0x9e3779b97f4a7c15ULL}) ^
        (static_cast<std::uint64_t>(neg_idx + 1) * std::uint64_t{0xbf58476d1ce4e5b9ULL}));

    std::array<std::size_t, 19> perm{};
    for (std::size_t i = 0; i < 19; ++i) perm[i] = i;
    // Seed-derived Fisher-Yates shuffle keeps assignments distinct across --seed values.
    std::mt19937_64 lang_rng(
        static_cast<std::uint64_t>(seed) ^
        (static_cast<std::uint64_t>(lang) * std::uint64_t{0x517cc1b727220a95ULL}));
    for (std::size_t i = 18; i > 0; --i)
    {
        const std::size_t j = static_cast<std::size_t>(lang_rng() % (i + 1));
        std::swap(perm[i], perm[j]);
    }

    std::vector<std::size_t> idioms;
    if (total_neg <= 19)
    {
        idioms.push_back(perm[neg_idx]);
    }
    else
    {
        // Use the 57 blocks of cyclic STS(19) first so no two files among the first 57 negatives
        // per language share more than 1 idiom (base blocks: {0,1,4}, {0,2,9}, {0,5,11} mod 19).
        static constexpr std::array<std::array<std::size_t, 3>, 3> kSts19Bases = {{
            {{0, 1, 4}},
            {{0, 2, 9}},
            {{0, 5, 11}},
        }};
        const std::size_t target = neg_idx % 969;
        if (target < 57)
        {
            const auto& base = kSts19Bases[target / 19];
            const std::size_t shift = target % 19;
            idioms = {
                perm[(base[0] + shift) % 19],
                perm[(base[1] + shift) % 19],
                perm[(base[2] + shift) % 19],
            };
        }
        else
        {
            // Beyond 57 negative files per language, sample from remaining C(19,3) triples
            // without repeating any STS(19) triple (shuffled deterministically by seed).
            std::vector<std::array<std::size_t, 3>> rest;
            rest.reserve(912);
            for (std::size_t a = 0; a < 19; ++a)
            {
                for (std::size_t b = a + 1; b < 19; ++b)
                {
                    for (std::size_t c = b + 1; c < 19; ++c)
                    {
                        bool in_sts = false;
                        for (const auto& base : kSts19Bases)
                        {
                            for (std::size_t s = 0; s < 19; ++s)
                            {
                                std::array<std::size_t, 3> blk = {
                                    (base[0] + s) % 19,
                                    (base[1] + s) % 19,
                                    (base[2] + s) % 19,
                                };
                                std::sort(blk.begin(), blk.end());
                                if (blk[0] == a && blk[1] == b && blk[2] == c)
                                {
                                    in_sts = true;
                                    break;
                                }
                            }
                            if (in_sts) break;
                        }
                        if (!in_sts) rest.push_back({a, b, c});
                    }
                }
            }
            for (std::size_t i = rest.size() - 1; i > 0; --i)
            {
                const std::size_t j = static_cast<std::size_t>(lang_rng() % (i + 1));
                std::swap(rest[i], rest[j]);
            }
            const auto& pick = rest[(target - 57) % rest.size()];
            idioms = {perm[pick[0]], perm[pick[1]], perm[pick[2]]};
        }
        // Reverse order on even/odd seeded selector for additional diversity.
        if ((local_rng() & 1ULL) != 0ULL && idioms.size() == 3)
        {
            std::swap(idioms[0], idioms[2]);
        }
    }

    std::ostringstream os;
    if (lang == Language::Java) os << "class " << pfx << "Bench {\n";
    for (std::size_t j = 0; j < idioms.size(); ++j)
    {
        os << emit_negative_idiom(lang, idioms[j], pfx + "_f" + std::to_string(j));
    }
    if (neg_idx >= 969)
    {
        const std::size_t tier = neg_idx / 969;
        const std::size_t extra = perm[(tier + neg_idx) % 19];
        os << emit_negative_idiom(lang, extra, pfx + "_ext" + std::to_string(tier));
    }
    if (lang == Language::Java) os << "}\n";
    return os.str();
}

std::string build_positive_source(Language lang,
                                  std::size_t group_variant,
                                  std::uint64_t seed,
                                  const std::string& pfx,
                                  bool comments,
                                  bool alt_fmt,
                                  bool renamed,
                                  bool lit_changed,
                                  bool inserted_stmt,
                                  bool deleted_stmt,
                                  bool modified_expr,
                                  bool reorder_funcs,
                                  std::size_t extra_lines)
{
    if (lang == Language::Python)
    {
        const std::string a = renamed ? "arr_vals" : "items";
        const std::string k = renamed ? "target_v" : "key";
        const std::string c = std::to_string(lit_changed ? 47 : 13);
        const std::string cmt = comments ? "# Python clone sample\n" : "";
        const std::string op = modified_expr ? "*" : "+";
        if (group_variant % 2 == 0)
        {
            std::string f1 = cmt +
                "def " + pfx + (renamed ? "_find_alt(" : "_find(") + a + ", " + k + "):\n" +
                "    lo, hi = 0, len(" + a + ") - 1\n" +
                (inserted_stmt ? "    probes = 0\n" : "") +
                "    while lo <= hi:\n" +
                (inserted_stmt ? "        probes += 1\n" : "") +
                "        mid = (lo + hi) // 2\n" +
                "        if " + a + "[mid] == " + k + ":\n" +
                "            return mid\n" +
                "        if " + a + "[mid] < " + k + ":\n" +
                "            lo = mid + 1\n" +
                "        else:\n" +
                "            hi = mid - 1\n" +
                (deleted_stmt ? "    return -1\n" : ("    return (len(" + a + ") " + op + " " + c + ") - 1\n"));
            std::string f2 =
                "def " + pfx + (renamed ? "_sum_alt(" : "_sum(") + a + "):\n" +
                "    acc = 0\n" +
                "    for v in " + a + ":\n" +
                "        acc += v " + op + " " + c + "\n" +
                "    return acc\n";
            return reorder_funcs ? (f2 + "\n" + f1) : (f1 + "\n" + f2);
        }
        std::string f1 = cmt +
            "def " + pfx + (renamed ? "_smooth_alt(" : "_smooth(") + a + ", win):\n" +
            "    out = []\n" +
            (inserted_stmt ? "    skipped = 0\n" : "") +
            "    for idx in range(len(" + a + ")):\n" +
            "        lo = 0 if idx < win else idx - win\n" +
            "        hi = len(" + a + ") if idx + win + 1 > len(" + a + ") else idx + win + 1\n" +
            "        cur = sum(" + a + "[lo:hi]) / (hi - lo)\n" +
            "        out.append(cur " + op + " " + c + ")\n" +
            (deleted_stmt ? "    return out\n" : "    return out + [" + c + "]\n");
        std::string f2 =
            "def " + pfx + (renamed ? "_span_alt(" : "_span(") + a + "):\n" +
            "    best = 0\n" +
            "    for v in " + a + ":\n" +
            "        if v > best:\n            best = v\n" +
            "    return best\n";
        return reorder_funcs ? (f2 + "\n" + f1) : (f1 + "\n" + f2);
    }

    if (lang == Language::JavaScript || lang == Language::TypeScript)
    {
        const std::string num = (lang == Language::TypeScript) ? ": number" : "";
        const std::string arr = (lang == Language::TypeScript) ? ": number[]" : "";
        const std::string a = renamed ? "arrVals" : "items";
        const std::string k = renamed ? "targetVal" : "key";
        const std::string c = std::to_string(lit_changed ? 47 : 13);
        const std::string sp = alt_fmt ? "  " : "    ";
        const std::string op = modified_expr ? "*" : "+";
        if (group_variant % 2 == 0)
        {
            std::string f1 = std::string(comments ? "// JS/TS binary search\n" : "") +
                "function " + pfx + (renamed ? "_findAlt(" : "_find(") + a + arr + ", " + k + num + ")" + num + " {\n" +
                sp + "let lo = 0, hi = " + a + ".length - 1;\n" +
                (inserted_stmt ? (sp + "let probes = 0;\n") : "") +
                sp + "while (lo <= hi) {\n" +
                (inserted_stmt ? (sp + "    probes++;\n") : "") +
                sp + "    const mid = (lo + hi) >> 1;\n" +
                sp + "    if (" + a + "[mid] === " + k + ") return mid;\n" +
                sp + "    if (" + a + "[mid] < " + k + ") lo = mid + 1;\n" +
                sp + "    else hi = mid - 1;\n" +
                sp + "}\n" +
                (deleted_stmt ? (sp + "return -1;\n}\n") : (sp + "return (" + a + ".length " + op + " " + c + ") - 1;\n}\n"));
            std::string f2 =
                "function " + pfx + (renamed ? "_sumAlt(" : "_sum(") + a + arr + ")" + num + " {\n" +
                sp + "let acc = 0;\n" +
                sp + "for (let i = 0; i < " + a + ".length; i++) { acc += " + a + "[i] " + op + " " + c + "; }\n" +
                sp + "return acc;\n}\n";
            return reorder_funcs ? (f2 + "\n" + f1) : (f1 + "\n" + f2);
        }
        std::string f1 = std::string(comments ? "// JS/TS sliding window\n" : "") +
            "function " + pfx + (renamed ? "_windowAlt(" : "_window(") + a + arr + ", w" + num + ")" + num + " {\n" +
            sp + "let best = 0, cur = 0;\n" +
            (inserted_stmt ? (sp + "let updates = 0;\n") : "") +
            sp + "for (let i = 0; i < " + a + ".length; i++) {\n" +
            sp + "    cur += " + a + "[i];\n" +
            sp + "    if (i >= w) cur -= " + a + "[i - w];\n" +
            sp + "    if (cur > best) { best = cur; " + (inserted_stmt ? "updates++; " : "") + "}\n" +
            sp + "}\n" +
            (deleted_stmt ? (sp + "return best;\n}\n") : (sp + "return (best " + op + " " + c + ");\n}\n"));
        std::string f2 =
            "function " + pfx + (renamed ? "_normAlt(" : "_norm(") + a + arr + ")" + num + " {\n" +
            sp + "let sq = 0;\n" +
            sp + "for (const v of " + a + ") sq += v * v;\n" +
            sp + "return Math.sqrt(sq);\n}\n";
        return reorder_funcs ? (f2 + "\n" + f1) : (f1 + "\n" + f2);
    }

    std::mt19937_64 pos_rng(seed ^ (static_cast<std::uint64_t>(group_variant + 1) * 0x9e3779b97f4a7c15ULL));
    auto parts = build_cpp_group(
        lang, group_variant, pos_rng, extra_lines, pfx, comments, alt_fmt, renamed,
        lit_changed, inserted_stmt, deleted_stmt, modified_expr);
    return reorder_funcs ? (parts.fn_b + "\n" + parts.fn_a) : (parts.fn_a + "\n" + parts.fn_b);
}

void finalize_confusion(ConfusionMatrix& cm) noexcept
{
    const double tp_fp = static_cast<double>(cm.tp + cm.fp);
    const double tp_fn = static_cast<double>(cm.tp + cm.fn);
    cm.precision = (tp_fp > 0.0) ? (static_cast<double>(cm.tp) / tp_fp) : 1.0;
    cm.recall    = (tp_fn > 0.0) ? (static_cast<double>(cm.tp) / tp_fn) : 1.0;
    const double pr = cm.precision + cm.recall;
    cm.f1 = (pr > 0.0) ? (2.0 * cm.precision * cm.recall / pr) : 0.0;
}

} // namespace

BenchmarkReport run_benchmark_suite(const BenchmarkConfig& config)
{
    BenchmarkReport rep;
    rep.config = config;
    rep.hardware_summary = platform_summary();

    const std::size_t total_files = std::max<std::size_t>(12, config.files);
    const std::size_t lines = std::max<std::size_t>(20, config.lines_per_file);

    std::vector<GroundTruthDoc> corpus;
    corpus.reserve(total_files);

    const std::size_t per_lang_target = std::max<std::size_t>(2, total_files / 6);
    const Language langs[6] = {
        Language::Cpp, Language::C, Language::Python,
        Language::Java, Language::JavaScript, Language::TypeScript
    };

    struct TransformSpec
    {
        const char* category;
        bool comments;
        bool alt_fmt;
        bool renamed;
        bool lit;
        bool ins;
        bool del;
        bool mod_expr;
        bool reorder;
    };
    static const TransformSpec kTransforms[] = {
        {"exact",               false, false, false, false, false, false, false, false},
        {"formatting_comments", true,  true,  false, false, false, false, false, false},
        {"renamed_identifiers", false, false, true,  false, false, false, false, false},
        {"literal_changes",     false, false, true,  true,  false, false, false, false},
        {"inserted_statements", false, false, false, false, true,  false, false, false},
        {"deleted_statements",  false, false, false, false, false, true,  false, false},
        {"modified_expressions",false, false, false, false, false, false, true,  false},
        {"reordered_functions", false, false, false, false, false, false, false, true}
    };

    std::size_t next_group = 1;
    for (std::size_t li = 0; li < 6 && corpus.size() < total_files; ++li)
    {
        const Language lang = langs[li];
        const char* ext = ".cpp";
        switch (lang)
        {
        case Language::C:          ext = ".c"; break;
        case Language::Cpp:        ext = ".cpp"; break;
        case Language::Python:     ext = ".py"; break;
        case Language::Java:       ext = ".java"; break;
        case Language::JavaScript: ext = ".js"; break;
        case Language::TypeScript: ext = ".ts"; break;
        default: break;
        }

        const std::size_t remaining = total_files - corpus.size();
        const std::size_t count = (li == 5) ? remaining : std::min(per_lang_target, remaining);

        // Scale number of positive clone groups with corpus size (~20-25% positives in groups of <=4).
        const std::size_t desired_pos = (count >= 16) ? std::max<std::size_t>(4, count / 4) : (count >= 6 ? 4 : 2);
        const std::size_t pos_per_group = (count >= 6 ? 4 : 2);
        const std::size_t max_algo_groups = (lang == Language::Python ||
                                             lang == Language::JavaScript ||
                                             lang == Language::TypeScript) ? 2 : 3;
        const std::size_t num_groups = std::min<std::size_t>(
            max_algo_groups,
            std::max<std::size_t>(1, desired_pos / pos_per_group));
        const std::size_t total_pos = std::min(count, num_groups * pos_per_group);

        std::vector<std::size_t> group_ids(num_groups);
        for (std::size_t g = 0; g < num_groups; ++g)
        {
            group_ids[g] = next_group++;
        }

        for (std::size_t k = 0; k < count; ++k)
        {
            GroundTruthDoc d;
            d.language = lang;
            d.filename = std::string(language_slug(lang)) + "_" + std::to_string(k) + ext;

            if (k < total_pos)
            {
                const std::size_t g = k / pos_per_group;
                const std::size_t in_g = k % pos_per_group;
                const auto& ts = kTransforms[(in_g == 0) ? 0 : ((in_g + li + g) % 7 + 1)];
                d.source = build_positive_source(
                    lang, g, config.seed, "clone_g" + std::to_string(g),
                    ts.comments, ts.alt_fmt, ts.renamed, ts.lit, ts.ins, ts.del,
                    ts.mod_expr, ts.reorder, lines);
                d.clone_group = group_ids[g];
                d.category = (in_g == 0) ? "base_positive" : ts.category;
            }
            else
            {
                const std::size_t neg_idx = k - total_pos;
                const std::size_t total_neg = count - total_pos;
                d.source = build_negative_source(
                    lang, neg_idx, total_neg, "uniq" + std::to_string(k), config.seed);
                d.clone_group = 0;
                d.category = "unrelated_negative";
            }
            corpus.push_back(std::move(d));
        }
    }

    rep.generated_files = corpus.size();

    std::vector<ParsedSource> parsed_docs;
    parsed_docs.reserve(corpus.size());
    ParseOptions parse_opts;
    parse_opts.k = std::max<std::size_t>(1, config.k);
    parse_opts.window = std::max<std::size_t>(1, config.window);
    parse_opts.ast_k = parse_opts.k;
    parse_opts.ast_window = parse_opts.window;

    for (const auto& doc : corpus)
    {
        parsed_docs.push_back(parse_source(doc.source, doc.language, doc.filename, parse_opts));
    }

    for (const auto& s : parsed_docs)
    {
        rep.total_source_bytes += s.size_bytes;
        rep.total_tokens += s.tokens.size();
        rep.total_ast_symbols += s.ast_symbols.size();
        rep.total_fingerprints += s.effective_token_fp().set.size() + s.effective_ast_fp().set.size();
    }

    AnalysisOptions eval_opts;
    eval_opts.k = parse_opts.k;
    eval_opts.window = parse_opts.window;
    eval_opts.ast_k = parse_opts.ast_k;
    eval_opts.ast_window = parse_opts.ast_window;
    eval_opts.mode = ComparisonMode::Exhaustive;
    eval_opts.similarity_mode = config.similarity_mode;
    eval_opts.threads = 1;
    eval_opts.threshold = 0.0;

    const auto eval_res = analyze(parsed_docs, eval_opts);

    std::unordered_map<int, LanguageEval> lang_evals;
    std::map<std::string, CategoryEval> cat_evals;
    std::map<std::string, double> cat_sim_sum;

    for (const auto& doc : corpus)
    {
        auto& le = lang_evals[static_cast<int>(doc.language)];
        le.language = language_name(doc.language);
        ++le.file_count;
    }

    for (const auto& m : eval_res.matches)
    {
        const auto& a = corpus[m.lhs];
        const auto& b = corpus[m.rhs];
        const bool ground_truth_pos = (a.clone_group != 0 && a.clone_group == b.clone_group);
        const bool predicted_pos = (m.similarity + 1e-9 >= config.detection_threshold);

        auto& le = lang_evals[static_cast<int>(a.language)];
        if (ground_truth_pos && predicted_pos) { ++rep.overall.tp; ++le.matrix.tp; }
        else if (!ground_truth_pos && predicted_pos) { ++rep.overall.fp; ++le.matrix.fp; }
        else if (!ground_truth_pos && !predicted_pos) { ++rep.overall.tn; ++le.matrix.tn; }
        else { ++rep.overall.fn; ++le.matrix.fn; }

        // Deterministic symmetric category assignment invariant to (lhs, rhs) order.
        std::string cat;
        if (!ground_truth_pos)
        {
            cat = "unrelated_negative";
        }
        else if (a.category == "base_positive")
        {
            cat = b.category;
        }
        else if (b.category == "base_positive")
        {
            cat = a.category;
        }
        else
        {
            cat = (a.category <= b.category)
                ? (a.category + "+" + b.category)
                : (b.category + "+" + a.category);
        }

        auto& ce = cat_evals[cat];
        ce.category = cat;
        ++ce.total_pairs;
        if (predicted_pos) ++ce.detected;
        cat_sim_sum[cat] += m.similarity;
    }

    finalize_confusion(rep.overall);
    for (auto& [lk, le] : lang_evals)
    {
        (void)lk;
        finalize_confusion(le.matrix);
        rep.by_language.push_back(le);
    }
    std::sort(rep.by_language.begin(), rep.by_language.end(),
              [](const LanguageEval& a, const LanguageEval& b) { return a.language < b.language; });

    for (auto& [cat, ce] : cat_evals)
    {
        ce.detection_rate = (ce.total_pairs > 0)
            ? static_cast<double>(ce.detected) / static_cast<double>(ce.total_pairs)
            : 0.0;
        ce.avg_similarity = (ce.total_pairs > 0)
            ? cat_sim_sum[cat] / static_cast<double>(ce.total_pairs)
            : 0.0;
        rep.by_category.push_back(ce);
    }

    const std::size_t mt_threads = (config.threads > 0) ? config.threads : resolve_worker_count(0);
    struct RunSpec { std::string label; ComparisonMode mode; std::size_t threads; };
    std::vector<RunSpec> runs = {
        {"Exhaustive (1 thread)", ComparisonMode::Exhaustive, 1},
        {"Indexed (1 thread)",    ComparisonMode::Indexed,    1},
        {"Indexed (" + std::to_string(mt_threads) + " threads)", ComparisonMode::Indexed, mt_threads}
    };

    for (std::size_t ri = 0; ri < runs.size(); ++ri)
    {
        if (ri == 2 && mt_threads == 1) continue;
        AnalysisOptions popts;
        popts.k = parse_opts.k;
        popts.window = parse_opts.window;
        popts.ast_k = parse_opts.ast_k;
        popts.ast_window = parse_opts.ast_window;
        popts.mode = runs[ri].mode;
        popts.similarity_mode = config.similarity_mode;
        popts.threads = runs[ri].threads;
        popts.threshold = 0.0;

        auto r = analyze(parsed_docs, popts);
        PerformanceRun pr;
        pr.label = runs[ri].label;
        pr.mode = (runs[ri].mode == ComparisonMode::Indexed) ? "indexed" : "exhaustive";
        pr.threads = runs[ri].threads;
        pr.possible_pairs = r.summary.possible_pairs;
        pr.same_language_pairs = r.summary.same_language_pairs;
        pr.candidate_pairs = r.summary.candidate_pairs;
        pr.evaluated_pairs = r.summary.evaluated_pairs;
        pr.pruned_pairs = r.summary.pruned_pairs;
        pr.timings = r.summary.timings;
        rep.performance.push_back(std::move(pr));
    }

    return rep;
}

std::string render_benchmark_text(const BenchmarkReport& r)
{
    std::ostringstream os;
    char buf[64];
    auto fmt = [&](double v, int dec = 2)
    {
        std::snprintf(buf, sizeof(buf), "%.*f", dec, v);
        return std::string(buf);
    };

    os << "EchoTrace Benchmark & Detection Evaluation (v" << kVersion << ")\n";
    os << "==============================================================\n";
    os << "Environment:     " << r.hardware_summary << "\n";
    os << "Configuration:   files=" << r.generated_files
       << ", lines/file=" << r.config.lines_per_file
       << ", k=" << r.config.k
       << ", w=" << r.config.window
       << ", seed=" << r.config.seed
       << ", threshold=" << fmt(r.config.detection_threshold) << "%"
       << ", mode=" << similarity_mode_name(r.config.similarity_mode) << "\n";
    os << "Corpus stats:    bytes=" << r.total_source_bytes
       << ", tokens=" << r.total_tokens
       << ", ast_symbols=" << r.total_ast_symbols
       << ", fingerprints=" << r.total_fingerprints << "\n\n";

    os << "Quality Evaluation (Synthetic Seeded Ground Truth)\n";
    os << "--------------------------------------------------\n";
    os << "TP=" << r.overall.tp << "  FP=" << r.overall.fp
       << "  TN=" << r.overall.tn << "  FN=" << r.overall.fn << "\n";
    os << "Precision=" << fmt(r.overall.precision * 100.0) << "%"
       << "  Recall=" << fmt(r.overall.recall * 100.0) << "%"
       << "  F1=" << fmt(r.overall.f1 * 100.0) << "%\n\n";

    os << "By Category:\n";
    for (const auto& c : r.by_category)
    {
        os << "  - " << c.category << ": " << c.detected << "/" << c.total_pairs
           << " (" << fmt(c.detection_rate * 100.0) << "%, avg_sim=" << fmt(c.avg_similarity) << "%)\n";
    }

    os << "\nPerformance Runs:\n";
    for (const auto& p : r.performance)
    {
        os << "  - " << p.label << ": total=" << fmt(p.timings.total_ms) << " ms"
           << " (index=" << fmt(p.timings.indexing_ms) << "ms, cmp=" << fmt(p.timings.comparison_ms)
           << "ms, frag=" << fmt(p.timings.fragments_ms) << "ms, graph=" << fmt(p.timings.graph_ms) << "ms)"
           << " | eval=" << p.evaluated_pairs << ", pruned=" << p.pruned_pairs << "\n";
    }
    return os.str();
}

std::string render_benchmark_json(const BenchmarkReport& r)
{
    nlohmann::json j;
    j["tool"] = "EchoTrace";
    j["version"] = kVersion;
    j["algorithm_version"] = kAlgorithmVersion;
    j["environment"] = r.hardware_summary;
    j["config"] = {
        {"files", r.config.files},
        {"lines_per_file", r.config.lines_per_file},
        {"k", r.config.k},
        {"window", r.config.window},
        {"seed", r.config.seed},
        {"threads", r.config.threads},
        {"detection_threshold", round2(r.config.detection_threshold)},
        {"similarity_mode", similarity_mode_name(r.config.similarity_mode)}
    };
    j["corpus"] = {
        {"files", r.generated_files},
        {"total_bytes", r.total_source_bytes},
        {"total_tokens", r.total_tokens},
        {"total_ast_symbols", r.total_ast_symbols},
        {"total_fingerprints", r.total_fingerprints}
    };
    j["quality"] = {
        {"tp", r.overall.tp},
        {"fp", r.overall.fp},
        {"tn", r.overall.tn},
        {"fn", r.overall.fn},
        {"precision", round4(r.overall.precision)},
        {"recall", round4(r.overall.recall)},
        {"f1", round4(r.overall.f1)}
    };

    nlohmann::json cats = nlohmann::json::array();
    for (const auto& c : r.by_category)
    {
        cats.push_back({
            {"category", c.category},
            {"total_pairs", c.total_pairs},
            {"detected", c.detected},
            {"detection_rate", round4(c.detection_rate)},
            {"avg_similarity", round2(c.avg_similarity)}
        });
    }
    j["by_category"] = std::move(cats);

    nlohmann::json langs = nlohmann::json::array();
    for (const auto& l : r.by_language)
    {
        langs.push_back({
            {"language", l.language},
            {"file_count", l.file_count},
            {"tp", l.matrix.tp},
            {"fp", l.matrix.fp},
            {"tn", l.matrix.tn},
            {"fn", l.matrix.fn},
            {"precision", round4(l.matrix.precision)},
            {"recall", round4(l.matrix.recall)},
            {"f1", round4(l.matrix.f1)}
        });
    }
    j["by_language"] = std::move(langs);

    nlohmann::json perf = nlohmann::json::array();
    for (const auto& p : r.performance)
    {
        perf.push_back({
            {"label", p.label},
            {"mode", p.mode},
            {"threads", p.threads},
            {"possible_pairs", p.possible_pairs},
            {"same_language_pairs", p.same_language_pairs},
            {"candidate_pairs", p.candidate_pairs},
            {"evaluated_pairs", p.evaluated_pairs},
            {"pruned_pairs", p.pruned_pairs},
            {"timings", {
                {"indexing_ms", round2(p.timings.indexing_ms)},
                {"comparison_ms", round2(p.timings.comparison_ms)},
                {"fragments_ms", round2(p.timings.fragments_ms)},
                {"graph_ms", round2(p.timings.graph_ms)},
                {"total_ms", round2(p.timings.total_ms)}
            }}
        });
    }
    j["performance"] = std::move(perf);
    return j.dump(2) + "\n";
}

} // namespace echotrace::analysis
