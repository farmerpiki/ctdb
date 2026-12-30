"""Measure fresh single-TU compilation, with warm filesystem caches, without linking.

Runs the compiler directly (no ccache/PCH/modules). Rotates variant order and
writes raw samples and separate GCC time reports under the ignored build tree.
"""
import argparse
import json
from pathlib import Path
import statistics
import subprocess
import time

ROOT = Path(__file__).resolve().parents[1]
RECORD = '''
struct Customer {
    [[= ctdb::primary_key{}]] std::uint64_t id;
    [[= ctdb::max_bytes{64}]] std::string_view email;
    std::int64_t credit_cents;
};
'''
DDL = '''
using Definition = ctdb::sql::create_table<
    "CREATE TABLE customers (id BIGINT PRIMARY KEY, email TEXT NOT NULL, credit_cents BIGINT NOT NULL)", 64>;
using Customer = Definition::row_type;
'''
TEMPLATE_QUERY = '''
inline constexpr ctdb::select_ge<Customer, ^^Customer::credit_cents,
    ^^Customer::id, ^^Customer::email> query;
std::uint64_t execute(Table const& table, std::int64_t minimum) {
    std::uint64_t sum = 0;
    query.for_each(table, minimum, [&](auto const& row) { sum += row.id; });
    return sum;
}
'''
SQL_QUERY = '''
using Catalog = ctdb::sql::catalog<ctdb::sql::relation<"customers", Customer>>;
inline constexpr ctdb::sql::query<
    "SELECT id, email FROM customers WHERE credit_cents >= $1", Catalog> query;
std::uint64_t execute(Table const& table, std::int64_t minimum) {
    auto database = ctdb::sql::bind<Catalog>(table);
    std::uint64_t sum = 0;
    query.for_each(database, {.p1 = minimum}, [&](auto const& row) { sum += row.id; });
    return sum;
}
'''


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", default="/usr/bin/g++-16")
    parser.add_argument("--runs", type=int, default=8)
    args = parser.parse_args()
    if args.runs < 1:
        parser.error("--runs must be positive")
    output = ROOT / "build" / "compile-measure"
    output.mkdir(parents=True, exist_ok=True)
    variants = {
        "template": ("ctdb/ctdb.hpp", RECORD, TEMPLATE_QUERY),
        "template_with_sql_headers": ("ctdb/sql.hpp", RECORD, TEMPLATE_QUERY),
        "sql_query": ("ctdb/sql.hpp", RECORD, SQL_QUERY),
        "sql_ddl_and_query": ("ctdb/sql.hpp", DDL, SQL_QUERY),
    }
    commands = {}
    for name, (header, record, query) in variants.items():
        source = output / f"{name}.cpp"
        source.write_text(f"#include <{header}>\n#include <cstdint>\n" + record +
                          "using Table = ctdb::table<Customer, 4096>;\n" + query)
        commands[name] = [args.compiler, "-std=c++26", "-freflection", "-O3", "-DNDEBUG",
                          "-I", str(ROOT / "include"), "-c", str(source), "-o", str(output / f"{name}.o")]

    def compile_one(name, report=False):
        command = commands[name] + (["-ftime-report"] if report else [])
        start = time.perf_counter()
        result = subprocess.run(command, text=True, capture_output=True, check=True)
        elapsed = time.perf_counter() - start
        if report:
            (output / f"{name}.time-report.txt").write_text(result.stderr)
        elif result.stderr:
            raise RuntimeError(result.stderr)
        return elapsed

    for name in variants:
        compile_one(name)  # Warm filesystem caches; fresh compiler on every invocation.
    samples = {name: [] for name in variants}
    names = list(variants)
    for trial in range(args.runs):
        shift = trial % len(names)
        for name in names[shift:] + names[:shift]:
            samples[name].append(compile_one(name))
    medians = {name: statistics.median(times) for name, times in samples.items()}
    version = subprocess.check_output([args.compiler, "--version"], text=True).splitlines()[0]
    result = {"compiler": version, "runs": args.runs, "commands": commands,
              "samples_seconds": samples, "median_seconds": medians}
    (output / "results.json").write_text(json.dumps(result, indent=2) + "\n")
    # GCC's instrumented timings are separate from the main wall-clock samples.
    for name in variants:
        compile_one(name, report=True)
    print(version)
    print(f"Median of {args.runs} fresh compilations per variant (seconds, no linking):")
    for name, value in medians.items():
        print(f"  {name}: {value:.4f}")
    print(f"Raw measurements and GCC reports: {output}")


if __name__ == "__main__":
    main()
