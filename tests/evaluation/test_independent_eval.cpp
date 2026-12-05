#include "test_framework.hpp"
#include "echotrace/analysis/analysis.hpp"
#include "echotrace/parsing/document.hpp"

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

using namespace echotrace;
using namespace echotrace::analysis;

namespace
{

struct EvalDoc
{
    std::string id;
    Language lang;
    std::string ext;
    int group; // > 0 means clone group within same language; 0 means independent negative
    std::string code;
};

} // namespace

TEST(IndependentMultiLanguageEvaluationPrecisionRecallAndNegativeDiscrimination)
{
    // Independent handcrafted corpus (never shared with synthetic benchmark.cpp generators)
    // testing Type 1, Type 2, Type 3 clones AND hard same-variable near-miss negatives across
    // C++, Python, JavaScript, and Java.
    const std::vector<EvalDoc> dataset = {
        // ---- C++ Group 1: Dijkstra relax + binary heap extract (orig vs renamed+reordered Type 2/3) ----
        {"cpp_g1_a", Language::Cpp, ".cpp", 1, R"cpp(
            void heap_sift_down(int* heap, int size, int pos) {
                while (true) {
                    int left = pos * 2 + 1;
                    int right = left + 1;
                    int smallest = pos;
                    if (left < size && heap[left] < heap[smallest]) smallest = left;
                    if (right < size && heap[right] < heap[smallest]) smallest = right;
                    if (smallest == pos) break;
                    int tmp = heap[pos];
                    heap[pos] = heap[smallest];
                    heap[smallest] = tmp;
                    pos = smallest;
                }
            }
            int relax_edges(const int* u, const int* v, const int* w, int m, int* dist) {
                int relaxed = 0;
                for (int i = 0; i < m; ++i) {
                    if (dist[u[i]] + w[i] < dist[v[i]]) {
                        dist[v[i]] = dist[u[i]] + w[i];
                        ++relaxed;
                    }
                }
                return relaxed;
            }
        )cpp"},
        {"cpp_g1_b", Language::Cpp, ".cpp", 1, R"cpp(
            int relax_all(const int* src, const int* dst, const int* cost, int edge_count, int* best_d) {
                int updates = 0;
                for (int k = 0; k < edge_count; ++k) {
                    if (best_d[src[k]] + cost[k] < best_d[dst[k]]) {
                        best_d[dst[k]] = best_d[src[k]] + cost[k];
                        ++updates;
                    }
                }
                return updates;
            }
            // Commented & renamed heap restore
            void min_heapify(int* pq, int len, int cur) {
                while (true) {
                    int lc = cur * 2 + 1;
                    int rc = lc + 1;
                    int pick = cur;
                    if (lc < len && pq[lc] < pq[pick]) pick = lc;
                    if (rc < len && pq[rc] < pq[pick]) pick = rc;
                    if (pick == cur) break;
                    int swap_v = pq[cur];
                    pq[cur] = pq[pick];
                    pq[pick] = swap_v;
                    cur = pick;
                }
            }
        )cpp"},

        // ---- C++ Hard Negatives: Matrix transpose + 0/1 Knapsack DP + Ring Buffer + RLE + GCD/LC ----
        {"cpp_neg_dp", Language::Cpp, ".cpp", 0, R"cpp(
            int knapsack_dp(const int* weights, const int* values, int n, int cap, int* dp) {
                for (int i = 0; i < n; ++i) {
                    for (int c = cap; c >= weights[i]; --c) {
                        int cand = dp[c - weights[i]] + values[i];
                        if (cand > dp[c]) dp[c] = cand;
                    }
                }
                return dp[cap];
            }
        )cpp"},
        {"cpp_neg_mat", Language::Cpp, ".cpp", 0, R"cpp(
            void mat_mul_4x4(const double* a, const double* b, double* out) {
                for (int row = 0; row < 4; ++row) {
                    for (int col = 0; col < 4; ++col) {
                        double acc = 0.0;
                        for (int k = 0; k < 4; ++k) {
                            acc += a[row * 4 + k] * b[k * 4 + col];
                        }
                        out[row * 4 + col] = acc;
                    }
                }
            }
        )cpp"},
        {"cpp_neg_ring", Language::Cpp, ".cpp", 0, R"cpp(
            struct Ring { int buf[64]; int head; int tail; };
            bool ring_push(Ring& r, int v) {
                int next = (r.tail + 1) & 63;
                if (next == r.head) return false;
                r.buf[r.tail] = v;
                r.tail = next;
                return true;
            }
            bool ring_pop(Ring& r, int& out) {
                if (r.head == r.tail) return false;
                out = r.buf[r.head];
                r.head = (r.head + 1) & 63;
                return true;
            }
        )cpp"},

        // ---- Python Group 2: CSV quote tokenizer (orig vs inserted validation Type 3) ----
        {"py_g2_a", Language::Python, ".py", 2, R"py(
def split_csv_row(line):
    fields = []
    cur = []
    in_quotes = False
    for ch in line:
        if ch == '"':
            in_quotes = not in_quotes
        elif ch == ',' and not in_quotes:
            fields.append(''.join(cur))
            cur = []
        else:
            cur.append(ch)
    fields.append(''.join(cur))
    return fields
)py"},
        {"py_g2_b", Language::Python, ".py", 2, R"py(
def parse_record(text_line):
    cols = []
    buf = []
    quoted = False
    if not text_line:
        return []
    for sym in text_line:
        if sym == '"':
            quoted = not quoted
        elif sym == ',' and not quoted:
            cols.append(''.join(buf))
            buf = []
        else:
            buf.append(sym)
    cols.append(''.join(buf))
    return cols
)py"},
        // Python hard negative: JSON balanced bracket depth scanner using similar loop style
        {"py_neg_json", Language::Python, ".py", 0, R"py(
def extract_top_objects(raw_stream):
    depth = 0
    start = -1
    results = []
    for idx, ch in enumerate(raw_stream):
        if ch == '{':
            if depth == 0:
                start = idx
            depth += 1
        elif ch == '}':
            depth -= 1
            if depth == 0 and start >= 0:
                results.append(raw_stream[start:idx + 1])
                start = -1
    return results
)py"},

        // ---- JavaScript Group 3: Query string parser (renamed vs Type 1 formatting) ----
        {"js_g3_a", Language::JavaScript, ".js", 3, R"js(
function parseQueryParams(rawUrl) {
  const out = {};
  const qIdx = rawUrl.indexOf('?');
  if (qIdx < 0) return out;
  const parts = rawUrl.slice(qIdx + 1).split('&');
  for (const part of parts) {
    if (!part) continue;
    const eq = part.indexOf('=');
    const key = eq >= 0 ? part.slice(0, eq) : part;
    const val = eq >= 0 ? part.slice(eq + 1) : '';
    out[decodeURIComponent(key)] = decodeURIComponent(val);
  }
  return out;
}
)js"},
        {"js_g3_b", Language::JavaScript, ".js", 3, R"js(
function decodeSearchPairs(hrefText) {
  const map = {};
  const pos = hrefText.indexOf('?');
  if (pos < 0) return map;
  const segments = hrefText.slice(pos + 1).split('&');
  for (const seg of segments) {
    if (!seg) continue;
    const sep = seg.indexOf('=');
    const k = sep >= 0 ? seg.slice(0, sep) : seg;
    const v = sep >= 0 ? seg.slice(sep + 1) : '';
    map[decodeURIComponent(k)] = decodeURIComponent(v);
  }
  return map;
}
)js"},
        // JS hard negative: debounce timer utility
        {"js_neg_debounce", Language::JavaScript, ".js", 0, R"js(
function createDebouncer(fn, delayMs) {
  let timerId = null;
  return function (...args) {
    if (timerId !== null) clearTimeout(timerId);
    timerId = setTimeout(() => {
      timerId = null;
      fn.apply(this, args);
    }, delayMs);
  };
}
)js"},

        // ---- Java Group 4: Version comparator (orig vs variant) + Neg ----
        {"java_g4_a", Language::Java, ".java", 4, R"java(
class SemVerUtil {
    static int compareVersions(String left, String right) {
        String[] a = left.split("\\.");
        String[] b = right.split("\\.");
        int n = Math.max(a.length, b.length);
        for (int i = 0; i < n; i++) {
            int va = i < a.length ? Integer.parseInt(a[i]) : 0;
            int vb = i < b.length ? Integer.parseInt(b[i]) : 0;
            if (va != vb) return va < vb ? -1 : 1;
        }
        return 0;
    }
}
)java"},
        {"java_g4_b", Language::Java, ".java", 4, R"java(
class ReleaseOrder {
    static int cmpTags(String lhsVer, String rhsVer) {
        String[] xs = lhsVer.split("\\.");
        String[] ys = rhsVer.split("\\.");
        int len = Math.max(xs.length, ys.length);
        for (int idx = 0; idx < len; idx++) {
            int p = idx < xs.length ? Integer.parseInt(xs[idx]) : 0;
            int q = idx < ys.length ? Integer.parseInt(ys[idx]) : 0;
            if (p != q) return p < q ? -1 : 1;
        }
        return 0;
    }
}
)java"},
        {"java_neg_lru", Language::Java, ".java", 0, R"java(
class SimpleStack {
    private final int[] data;
    private int top = 0;
    SimpleStack(int cap) { this.data = new int[cap]; }
    void push(int v) { if (top < data.length) data[top++] = v; }
    int pop() { return top > 0 ? data[--top] : -1; }
    boolean empty() { return top == 0; }
}
)java"}
    };

    std::vector<ParsedSource> docs;
    docs.reserve(dataset.size());
    for (const auto& d : dataset)
    {
        docs.push_back(parse_source(d.code, d.lang, d.id + d.ext));
    }

    AnalysisOptions opts;
    opts.mode = ComparisonMode::Exhaustive;
    opts.similarity_mode = SimilarityMode::Hybrid;
    opts.threshold = 0.0;
    opts.threads = 2;

    const auto res = analyze(std::move(docs), opts);

    std::size_t tp = 0, fp = 0, tn = 0, fn = 0;
    constexpr double kThreshold = 35.0;

    for (const auto& m : res.matches)
    {
        const auto& a = dataset[m.lhs];
        const auto& b = dataset[m.rhs];
        const bool is_pos = (a.group != 0 && a.group == b.group);
        const bool pred_pos = (m.similarity >= kThreshold);
        if (is_pos && pred_pos) ++tp;
        else if (!is_pos && pred_pos) ++fp;
        else if (!is_pos && !pred_pos) ++tn;
        else ++fn;
    }

    const double precision = (tp + fp > 0) ? static_cast<double>(tp) / static_cast<double>(tp + fp) : 1.0;
    const double recall = (tp + fn > 0) ? static_cast<double>(tp) / static_cast<double>(tp + fn) : 1.0;
    const double f1 = (precision + recall > 0.0) ? (2.0 * precision * recall / (precision + recall)) : 0.0;

    ASSERT_EQ(tp, static_cast<std::size_t>(4));
    ASSERT_EQ(fp, static_cast<std::size_t>(0));
    ASSERT_EQ(fn, static_cast<std::size_t>(0));
    ASSERT_GE(tn, static_cast<std::size_t>(10));
    ASSERT_NEAR(f1, 1.0, 1e-6);
}
