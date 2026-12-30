-- pgbench-derived select-only: configurable account count, same query as -S.
\set aid random(1, :accounts)
SELECT abalance FROM pgbench_accounts WHERE aid = :aid;
