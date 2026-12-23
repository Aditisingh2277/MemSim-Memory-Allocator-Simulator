#include "metrics.hpp"
#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>

using namespace memsim;

namespace {

struct Options {
    std::size_t ops = 200000;
    std::size_t live_kb = 4096;
    std::size_t repeats = 5;
    std::uint64_t seed = 1;
    std::string out = "results";
};

const char* const kUsage =
    "usage:\n"
    "  memsim demo                     step through a tiny heap on all three allocators\n"
    "  memsim bench [options]          run every workload, print a table, write CSV files\n"
    "  memsim trace <file> [options]   replay your own trace (a <id> <bytes> / f <id>)\n"
    "options:\n"
    "  --ops N       operations per workload        (default 200000)\n"
    "  --live-kb N   requested memory kept live     (default 4096)\n"
    "  --repeats N   timed runs, median is reported (default 5)\n"
    "  --seed N      random seed                    (default 1)\n"
    "  --out DIR     where to write the CSV files   (default results)\n";

std::uint64_t parse_number(const std::string& flag, const char* text) {
    std::uint64_t v = 0;
    const char* end = text + std::strlen(text);
    const auto [stop, err] = std::from_chars(text, end, v);
    if (err != std::errc{} || stop != end) throw std::invalid_argument(flag + " needs a whole number");
    return v;
}

Options parse(int argc, char** argv, int first) {
    Options o;
    for (int i = first; i < argc; i += 2) {
        const std::string flag = argv[i];
        if (i + 1 >= argc) throw std::invalid_argument(flag + " needs a value");
        if (flag == "--out") { o.out = argv[i + 1]; continue; }
        const auto v = parse_number(flag, argv[i + 1]);
        if (flag == "--seed") { o.seed = v; continue; }
        if (v == 0) throw std::invalid_argument(flag + " must be at least 1");
        if (flag == "--ops") o.ops = v;
        else if (flag == "--live-kb") o.live_kb = v;
        else if (flag == "--repeats") o.repeats = v;
        else throw std::invalid_argument("unknown option " + flag);
    }
    return o;
}

std::ofstream open_csv(const std::string& dir, const char* file) {
    std::filesystem::create_directories(dir);
    std::ofstream f(std::filesystem::path(dir) / file);
    if (!f) throw std::runtime_error("cannot write to " + dir);
    return f;
}

void print_header() {
    std::printf("%-9s %-10s %10s %9s %9s %8s %8s %11s %10s\n", "workload", "allocator", "heap need",
                "internal", "external", "ns/op", "failed", "steps/alloc", "steps/free");
}

// Fragmentation and speed are measured in an arena of 2.5x peak live bytes, big enough
// that nobody fails; "heap need" finds each allocator's own minimum.
void run(const Trace& t, const Options& o, std::ostream* csv) {
    const std::size_t arena = t.peak_live * 5 / 2;
    for (Kind k : kAllKinds) {
        const double need = heap_needed(k, t);
        const FragStats f = measure_fragmentation(k, t, arena);
        const double ns = time_ns_per_op(k, t, arena, int(o.repeats));
        char need_text[32];
        if (need > 0) std::snprintf(need_text, sizeof need_text, "%.2fx", need);
        else std::snprintf(need_text, sizeof need_text, ">4x");
        std::printf("%-9s %-10s %10s %8.1f%% %8.1f%% %8.1f %8llu %11.1f %10.1f\n", t.name.c_str(),
                    kind_name(k), need_text, 100 * f.internal, 100 * f.external, ns,
                    static_cast<unsigned long long>(f.failed), f.alloc_steps, f.free_steps);
        std::fflush(stdout);
        if (csv)
            *csv << t.name << ',' << kind_name(k) << ',' << need << ',' << f.internal << ','
                 << f.external << ',' << ns << ',' << f.failed << ',' << f.failed_fragmented << ','
                 << f.alloc_steps << ',' << f.free_steps << '\n';
    }
}

int bench(const Options& o) {
    auto csv = open_csv(o.out, "summary.csv");
    csv << "workload,allocator,heap_needed,internal_frag,external_frag,ns_per_op,failed,"
           "failed_fragmented,steps_per_alloc,steps_per_free\n";
    std::printf("%zu operations per workload, %zu KB live, seed %llu\n\n", o.ops, o.live_kb,
                static_cast<unsigned long long>(o.seed));
    print_header();
    for (const auto& w : kWorkloads) run(make_trace(w.name, o.ops, o.live_kb * 1024, o.seed), o, &csv);

    std::printf("\nScaling (small workload): ns/op as the heap grows\n%12s", "live KB");
    for (Kind k : kAllKinds) std::printf(" %10s", kind_name(k));
    std::printf("\n");
    auto scale = open_csv(o.out, "scaling.csv");
    scale << "live_kb,allocator,ns_per_op,steps_per_alloc\n";
    for (std::size_t kb = 64; kb <= 8192; kb *= 2) {
        const Trace t = make_trace("small", o.ops, kb * 1024, o.seed);
        std::printf("%12zu", kb);
        for (Kind k : kAllKinds) {
            const std::size_t arena = t.peak_live * 5 / 2;
            const double ns = time_ns_per_op(k, t, arena, int(o.repeats));
            const FragStats f = measure_fragmentation(k, t, arena);
            std::printf(" %10.1f", ns);
            std::fflush(stdout);
            scale << kb << ',' << kind_name(k) << ',' << ns << ',' << f.alloc_steps << '\n';
        }
        std::printf("\n");
    }
    std::printf("\nWrote %s/summary.csv and %s/scaling.csv\n", o.out.c_str(), o.out.c_str());
    return 0;
}

int demo() {
    constexpr std::size_t kCell = 16, kArena = 1024;
    struct Step { char name; std::size_t size; };  // size 0 = free
    const Step steps[] = {{'A', 200}, {'B', 60}, {'C', 100}, {'D', 40}, {'A', 0},
                          {'C', 0},   {'E', 90}, {'F', 190}};
    std::printf("1024-byte heap, one character = 16 bytes, '.' = free\n");
    for (Kind k : kAllKinds) {
        auto a = make_allocator(k, kArena);
        std::map<char, void*> live;
        const std::size_t header = k == Kind::Buddy ? 0 : 16;
        std::printf("\n%s\n", kind_name(k));
        for (const Step& s : steps) {
            char label[40];
            bool ok = true;
            if (s.size) {
                std::snprintf(label, sizeof label, "alloc %c %zu", s.name, s.size);
                void* p = a->allocate(s.size);
                if (p) live[s.name] = p;
                ok = p != nullptr;
            } else {
                std::snprintf(label, sizeof label, "free  %c", s.name);
                a->deallocate(live[s.name]);
                live.erase(s.name);
            }
            std::string map(kArena / kCell, '.');
            for (const BlockView& b : a->blocks())
                for (const auto& [name, p] : live)
                    if (!b.free && a->offset_of(p) - header == b.offset)
                        std::fill_n(map.begin() + long(b.offset / kCell), b.size / kCell, name);
            std::printf("  %-12s |%s|%s\n", label, map.c_str(), ok ? "" : "  does not fit");
        }
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    try {
        const std::string cmd = argc > 1 ? argv[1] : "";
        if (cmd == "demo" && argc == 2) return demo();
        if (cmd == "bench") return bench(parse(argc, argv, 2));
        if (cmd == "trace" && argc > 2) {
            std::ifstream in(argv[2]);
            if (!in) throw std::runtime_error(std::string("cannot open ") + argv[2]);
            const Trace t = read_trace(in, std::filesystem::path(argv[2]).filename().string());
            print_header();
            run(t, parse(argc, argv, 3), nullptr);
            return 0;
        }
        std::cerr << kUsage;
        return cmd == "--help" || cmd == "-h" ? 0 : 2;
    } catch (const std::exception& e) {
        std::cerr << "memsim: " << e.what() << '\n';
        return 1;
    }
}
