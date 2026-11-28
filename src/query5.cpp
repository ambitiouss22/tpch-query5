#include "query5.hpp"
#include <iostream>
#include <fstream>
#include <sstream>
#include <thread>
#include <mutex>
#include <algorithm>
#include <unordered_map>
#include <utility>
#include <iomanip>
#include <cstdlib>
#include <cstring>

// ---------------------------------------------------------------------------
// Reading .tbl files
//
// Each line looks like   1|abc|15|...|
// Speed tricks (WSL reads Windows drives slowly in small pieces):
//   * read the file in big 4 MB blocks instead of 8 KB
//   * split lines/fields on raw bytes (no std::string copy per field)
// ---------------------------------------------------------------------------
struct Field { const char* p; size_t n; };

static int toInt(const Field& x) {
    int v = 0;
    size_t i = 0;
    bool neg = false;
    if (x.n > 0 && x.p[0] == '-') { neg = true; i = 1; }
    for (; i < x.n; ++i) v = v * 10 + (x.p[i] - '0');
    return neg ? -v : v;
}

// "12345.67" -> 12345.67  (digits as integer / 10^decimals is exactly what strtod gives for short numbers)
static double toDouble(const Field& x) {
    unsigned long long mant = 0;
    int frac = 0, digits = 0;
    bool seen_dot = false, neg = false, ok = true;
    for (size_t i = 0; i < x.n; ++i) {
        char c = x.p[i];
        if (c == '-' && i == 0) neg = true;
        else if (c == '.' && !seen_dot) seen_dot = true;
        else if (c >= '0' && c <= '9') { mant = mant * 10 + (c - '0'); ++digits; if (seen_dot) ++frac; }
        else { ok = false; break; }
    }
    if (!ok || digits > 15 || frac > 15) {            // unusual number: use the slow, always-correct way
        char tmp[64];
        size_t n = x.n < 63 ? x.n : 63;
        std::memcpy(tmp, x.p, n);
        tmp[n] = 0;
        return std::strtod(tmp, NULL);
    }
    double scale = 1.0;
    for (int i = 0; i < frac; ++i) scale *= 10.0;
    double v = static_cast<double>(mant) / scale;
    return neg ? -v : v;
}

// "1994-01-01" -> 19940101  (so dates compare as plain integers)
static int dateToInt(const char* s, size_t n) {
    if (n < 10) return 0;
    return ((s[0] - '0') * 1000 + (s[1] - '0') * 100 + (s[2] - '0') * 10 + (s[3] - '0')) * 10000 +
           ((s[5] - '0') * 10 + (s[6] - '0')) * 100 +
           ((s[8] - '0') * 10 + (s[9] - '0'));
}
static int dateToInt(const std::string& d) { return dateToInt(d.data(), d.size()); }

template <typename Handler>
static bool forEachRow(const std::string& file, int ncols, Handler handler) {
    std::ifstream in(file.c_str(), std::ios::in | std::ios::binary);
    if (!in.is_open()) {
        std::cerr << "Cannot open file: " << file << std::endl;
        return false;
    }
    const size_t BLOCK = 4u << 20;                 // 4 MB per read
    std::vector<char> buf(BLOCK);
    std::vector<Field> f(ncols);
    size_t filled = 0;                             // valid bytes currently in buf

    for (;;) {
        in.read(buf.data() + filled, BLOCK - filled);
        size_t got = static_cast<size_t>(in.gcount());
        filled += got;
        bool last = (got == 0) || in.eof();        // fewer bytes than asked => end of file

        size_t pos = 0;
        while (pos < filled) {
            const char* base = buf.data() + pos;
            const char* nl = static_cast<const char*>(std::memchr(base, '\n', filled - pos));
            size_t len;
            if (nl) len = static_cast<size_t>(nl - base);
            else if (last) len = filled - pos;     // final line without '\n'
            else break;                            // line continues in the next block
            if (len > 0) {
                const char* start = base;
                const char* end = base + len;
                int n = 0;
                while (n < ncols) {
                    const char* bar = static_cast<const char*>(std::memchr(start, '|', end - start));
                    if (!bar) break;
                    f[n].p = start;
                    f[n].n = static_cast<size_t>(bar - start);
                    ++n;
                    start = bar + 1;
                }
                if (n < ncols) {
                    std::cerr << "Bad line in " << file << std::endl;
                    return false;
                }
                handler(f);
            }
            pos += nl ? len + 1 : len;
        }
        size_t rest = filled - pos;                // unfinished line: move it to the front
        if (rest > 0) std::memmove(buf.data(), buf.data() + pos, rest);
        filled = rest;
        if (last) break;
    }
    return true;
}

// Run body(thread_id, begin, end) on `nthreads` threads, each on its own slice of [0,total).
template <typename F>
static void parallelFor(size_t total, int nthreads, F body) {
    if (nthreads <= 1) { body(0, 0, total); return; }      // single-thread run: no threads created
    std::vector<std::thread> workers;
    for (int t = 0; t < nthreads; ++t) {
        size_t b = total * t / nthreads;
        size_t e = total * (t + 1) / nthreads;
        workers.push_back(std::thread([&body, t, b, e]() { body(t, b, e); }));
    }
    for (size_t i = 0; i < workers.size(); ++i) workers[i].join();
}

// Function to parse command line arguments
bool parseArgs(int argc, char* argv[], std::string& r_name, std::string& start_date, std::string& end_date, int& num_threads, std::string& table_path, std::string& result_path) {
    num_threads = 0;
    for (int i = 1; i < argc; ++i) {
        std::string flag = argv[i];
        if (i + 1 >= argc) {
            std::cerr << "Missing value for " << flag << std::endl;
            return false;
        }
        std::string value = argv[++i];
        if (flag == "--r_name") r_name = value;
        else if (flag == "--start_date") start_date = value;
        else if (flag == "--end_date") end_date = value;
        else if (flag == "--threads") num_threads = std::atoi(value.c_str());
        else if (flag == "--table_path") table_path = value;
        else if (flag == "--result_path") result_path = value;
        else {
            std::cerr << "Unknown option: " << flag << std::endl;
            return false;
        }
    }
    if (r_name.empty() || start_date.empty() || end_date.empty() ||
        table_path.empty() || result_path.empty() || num_threads < 1) {
        std::cerr << "Usage: --r_name ASIA --start_date 1994-01-01 --end_date 1995-01-01 "
                     "--threads 4 --table_path <dir> --result_path <dir>" << std::endl;
        return false;
    }
    return true;
}

// Function to read TPCH data from the specified paths
bool readTPCHData(const std::string& table_path,
                  std::vector<Customer>& customer_data,
                  std::vector<Order>& orders_data,
                  std::vector<LineItem>& lineitem_data,
                  std::vector<Supplier>& supplier_data,
                  std::vector<Nation>& nation_data,
                  std::vector<Region>& region_data) {
    std::string dir = table_path;
    if (!dir.empty() && dir[dir.size() - 1] != '/') dir += "/";

    // column positions inside each .tbl file (see TPC-H spec / dbgen)
    bool ok =
        forEachRow(dir + "region.tbl", 2, [&](const std::vector<Field>& f) {
            Region r; r.regionkey = toInt(f[0]); r.name.assign(f[1].p, f[1].n);
            region_data.push_back(r);
        }) &&
        forEachRow(dir + "nation.tbl", 3, [&](const std::vector<Field>& f) {
            Nation n; n.nationkey = toInt(f[0]); n.name.assign(f[1].p, f[1].n); n.regionkey = toInt(f[2]);
            nation_data.push_back(n);
        }) &&
        forEachRow(dir + "supplier.tbl", 4, [&](const std::vector<Field>& f) {
            Supplier s; s.suppkey = toInt(f[0]); s.nationkey = toInt(f[3]);
            supplier_data.push_back(s);
        }) &&
        forEachRow(dir + "customer.tbl", 4, [&](const std::vector<Field>& f) {
            Customer c; c.custkey = toInt(f[0]); c.nationkey = toInt(f[3]);
            customer_data.push_back(c);
        }) &&
        forEachRow(dir + "orders.tbl", 5, [&](const std::vector<Field>& f) {
            Order o; o.orderkey = toInt(f[0]); o.custkey = toInt(f[1]); o.orderdate = dateToInt(f[4].p, f[4].n);
            orders_data.push_back(o);
        }) &&
        forEachRow(dir + "lineitem.tbl", 7, [&](const std::vector<Field>& f) {
            LineItem l;
            l.orderkey = toInt(f[0]);
            l.suppkey = toInt(f[2]);
            l.extendedprice = toDouble(f[5]);
            l.discount = toDouble(f[6]);
            lineitem_data.push_back(l);
        });
    return ok;
}

// Function to execute TPCH Query 5 using multithreading
bool executeQuery5(const std::string& r_name, const std::string& start_date, const std::string& end_date, int num_threads,
                   const std::vector<Customer>& customer_data,
                   const std::vector<Order>& orders_data,
                   const std::vector<LineItem>& lineitem_data,
                   const std::vector<Supplier>& supplier_data,
                   const std::vector<Nation>& nation_data,
                   const std::vector<Region>& region_data,
                   std::map<std::string, double>& results) {
    if (num_threads < 1) num_threads = 1;
    const int d_start = dateToInt(start_date);
    const int d_end = dateToInt(end_date);

    // Step 1: region name -> region key
    int region_key = -1;
    for (size_t i = 0; i < region_data.size(); ++i) {
        if (region_data[i].name == r_name) { region_key = region_data[i].regionkey; break; }
    }
    if (region_key < 0) {
        std::cerr << "Region not found: " << r_name << std::endl;
        return false;
    }

    // Step 2: nations of that region (nationkey -> name)
    std::unordered_map<int, std::string> nation_name;
    for (size_t i = 0; i < nation_data.size(); ++i) {
        if (nation_data[i].regionkey == region_key)
            nation_name[nation_data[i].nationkey] = nation_data[i].name;
    }

    // Step 3: suppliers in those nations (suppkey -> nationkey)
    std::unordered_map<int, int> supp_nation;
    for (size_t i = 0; i < supplier_data.size(); ++i) {
        if (nation_name.count(supplier_data[i].nationkey))
            supp_nation[supplier_data[i].suppkey] = supplier_data[i].nationkey;
    }

    // Step 4: customers in those nations (custkey -> nationkey)
    std::unordered_map<int, int> cust_nation;
    for (size_t i = 0; i < customer_data.size(); ++i) {
        if (nation_name.count(customer_data[i].nationkey))
            cust_nation[customer_data[i].custkey] = customer_data[i].nationkey;
    }

    // Step 5 (parallel): orders in the date range whose customer is in the region
    //         (orderkey -> customer's nationkey). Each thread fills its own small map, then we merge.
    std::vector<std::unordered_map<int, int>> order_parts(num_threads);
    parallelFor(orders_data.size(), num_threads, [&](int t, size_t begin, size_t end) {
        std::unordered_map<int, int>& local = order_parts[t];
        for (size_t i = begin; i < end; ++i) {
            const Order& o = orders_data[i];
            if (o.orderdate >= d_start && o.orderdate < d_end) {
                std::unordered_map<int, int>::const_iterator it = cust_nation.find(o.custkey);
                if (it != cust_nation.end()) local[o.orderkey] = it->second;
            }
        }
    });
    std::unordered_map<int, int> order_nation;
    for (int t = 0; t < num_threads; ++t)
        order_nation.insert(order_parts[t].begin(), order_parts[t].end());

    // Step 6 (parallel): scan lineitem. Every thread has its OWN local sums -> no locking needed.
    //         The lookup maps are only READ here, which is safe from many threads.
    std::vector<std::map<int, double>> partial(num_threads);
    parallelFor(lineitem_data.size(), num_threads, [&](int t, size_t begin, size_t end) {
        std::map<int, double>& local = partial[t];
        for (size_t i = begin; i < end; ++i) {
            const LineItem& l = lineitem_data[i];
            std::unordered_map<int, int>::const_iterator o = order_nation.find(l.orderkey);
            if (o == order_nation.end()) continue;
            std::unordered_map<int, int>::const_iterator s = supp_nation.find(l.suppkey);
            if (s == supp_nation.end()) continue;
            if (o->second != s->second) continue;   // customer and supplier must be in the same nation
            local[o->second] += l.extendedprice * (1.0 - l.discount);
        }
    });

    // Step 7: merge the per-thread results
    results.clear();
    for (int t = 0; t < num_threads; ++t) {
        for (std::map<int, double>::const_iterator it = partial[t].begin(); it != partial[t].end(); ++it)
            results[nation_name[it->first]] += it->second;
    }
    return true;
}

// Function to output results to the specified path
bool outputResults(const std::string& result_path, const std::map<std::string, double>& results) {
    // std::map is sorted by NAME; we need revenue DESC
    std::vector<std::pair<std::string, double>> rows(results.begin(), results.end());
    std::sort(rows.begin(), rows.end(),
              [](const std::pair<std::string, double>& a, const std::pair<std::string, double>& b) {
                  return a.second > b.second;
              });

    std::string path = result_path;
    if (!path.empty() && path[path.size() - 1] != '/') path += "/";
    path += "query5_result.txt";

    std::ofstream out(path.c_str());
    if (!out.is_open()) {
        std::cerr << "Cannot write to " << path << " (does the folder exist? try mkdir -p)" << std::endl;
        return false;
    }
    std::ostringstream text;
    text << std::fixed << std::setprecision(4);
    text << "n_name|revenue\n";
    for (size_t i = 0; i < rows.size(); ++i) text << rows[i].first << "|" << rows[i].second << "\n";

    out << text.str();
    std::cout << text.str();
    return true;
}
