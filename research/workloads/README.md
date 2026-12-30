# pgbench-derived workload seed

`pgbench-select.sql` is the one-query select-only workload, with a configurable
account count. The query matches PostgreSQL 18.3's `pgbench --show-script=select-only`.
The custom fixture uses explicit nonnullable INTEGER/TEXT fields rather than the
stock pgbench CHAR/nullability layout. It is therefore labelled pgbench-derived.

`../benchmark_pgbench.py` runs two separate measurements:

* A compiled ctdb/libpq adapter replays the exact same pre-generated integer key
  trace on both engines (plus ctdb's native index as a separate access-path baseline), with prepared binary parameters/results for PostgreSQL
  and result checks on both. Distributions are uniform and 90% of requests in
  the first 1% of keys. Seeds, scales, compilation and warm-up are fixed.
* Real `pgbench`, one client/thread, prepared protocol, 2,000 executions of the
  custom script with its own fixed seed. That trace differs from the adapter's;
  it is a separate sanity measurement, not the denominator for a claimed ctdb
  speedup. Stock pgbench discards query rows; the adapter validates them.

Both use warm data in tmpfs. This read-only workload measures no persistence or
commit barrier. The adapter times 20 batches of 100 lookups; its p95 is a p95 of
batch averages, not individual latency. PostgreSQL's socket/protocol/client work
is included; ctdb is embedded. Initialization and C++ compilation are excluded.
The run retains a PostgreSQL EXPLAIN diagnostic identifying its access path.

Start with 4,096 and 100,000 accounts. Keep scale/distribution/result checks fixed
when comparing later primary-key access optimizations. Follow-up profiles should
add ranges, update mixes, sizes beyond cache, and maintenance-inclusive runs.

The simple-update/tpcb-like workload is explicitly not implemented yet: it needs
multiple compiled statements per transaction, mutation without RETURNING,
timestamp/history support, and a reviewed mapping of the remaining stock schema.
BenchBase SmallBank/YCSB ports, SQLancer-style generated cases and multi-session
isolation schedules remain tracked directions, not adopted suites.
