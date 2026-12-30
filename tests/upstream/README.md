# Audited PostgreSQL seed corpus

This is a small selected manifest, **not the full PostgreSQL regression suite**.
[`3rd_party/postgresql/SOURCE.json`](../../3rd_party/postgresql/SOURCE.json) pins full source-file SHA-256 values and the `REL_18_3`
tag. Copied SQL is covered by the adjacent PostgreSQL COPYRIGHT notice.

`cases.json` records original SQL and source lines, adapted SQL when needed,
fixture changes, capacities, explicit ordering, and supported/blocked status.
The generator checks hashes and exact source excerpts from `3rd_party/postgresql/source/src/test/regress/sql` before producing C++ SQL
literal instantiations. Builds/tests require no network. No SQL is parsed at
runtime by ctdb. The reference uses libpq against a private PostgreSQL instance,
so correctness is checked independently of psql's output formatting.

Currently 938 selected SQL cases are supported, and 13 remain blocked. 867 keep
upstream SQL unchanged; all use adapted bounded fixtures. Adaptations include
explicit result aliases, an added primary key, one-row tables for table-free
expressions, and typed fixture columns in place of casts. The manifest records
these individually. Original SQL, expected outputs and fixtures remain unchanged
in the vendored tree; these comparisons do not claim original transcripts pass.

The manifest records expected errors including numeric overflow (`22003`), division by zero
(`22012`), excess non-space CHAR input (`22001`), negative substring length
(`22011`), zero split_part index (`22023`), NULL format identifiers (`22004`), invalid WIDTH_BUCKET arguments (`2201G`), invalid text representation (`22P02`), CHECK violation (`23514`), unique violation (`23505`), and cardinality violation (`21000`). The runner requires PostgreSQL's exact SQLSTATE, and the compiled
fixture requires the corresponding ctdb error and zero result callbacks. Final
state is compared after success or failure. This covers query runtime failures;
it does not yet establish multi-statement transaction error-state compatibility
or planning-time versus execution-time error timing.

The fixture generator supports nullable columns, NULL seed values and literal
`default_sql` declarations. UPDATE DEFAULT retains the upstream default 10 and
implicit NULL default; LEAST RETURNING includes NULL and both comparison outcomes.
The CHAR/GROUP BY/HAVING case now preserves its CHAR columns and original
logical rows, using explicit C collation for ordering. Nine char.sql cases cover
comparisons, padding, excess spaces and overlength rejection. Eleven strings.sql
cases now cover length, strpos boundary cases and standard/set-based trimming;
these preserve expressions and add one-row FROM fixtures and result aliases.
Twenty-two further strings.sql cases cover substring and split_part, including
negative indexes, empty delimiters and the two expected errors. Thirteen join.sql
cases preserve original duplicate/NULL fixtures across multiple tables. Two keep
original ON queries; eight outer-join cases now use native USING, and three new
cases cover INNER JOIN USING, JOIN USING and NATURAL JOIN. Explicit projections
exclude added fixture keys; NATURAL fixtures use distinct key names so only the
original shared columns participate. Every participating table has its final
rows and type OIDs compared.

Sixty-five integer/boolean input cases now preserve original typed string literals,
including radix prefixes, separators, signed limits, boolean abbreviations and
malformed input. They add one-row fixtures and result aliases.

Five further unchanged `strings.sql` statements cover text `||` with unknown
literals, TEXT, CHAR and VARCHAR operands. Two unchanged `text.sql` queries
cover implicit integer conversion and arithmetic precedence. All retain their
original SQL; an unused empty table supplies the compile-time catalog. See
[text concatenation](../../docs/TEXT_CONCATENATION.md). The numeric-only error
from the same upstream script is checked as a compile-time rejection.

Three further queries cover DISTINCT count, grouped DISTINCT sum, and a self-join
with four independent distinct counts. Two preserve original SQL; fixtures are
bounded projections of onek.data and the tuplesort product-generation rule. Query
workspace capacity can be set independently when joins expand stored rows.

Four unchanged integer `AVG` queries cover standalone SMALLINT/INTEGER input
and grouped queries with AVG in HAVING. Fixtures retain bounded source values;
the partitioned-table setup is not reproduced. See [integer AVG](../../docs/INTEGER_AVG.md).

Six further `aggregates.sql` cases compare floating SUM/AVG/MAX. Three keep the
upstream SQL unchanged; three remove unsupported cast or `ONLY` syntax and
are recorded as source rewrites. See [floating aggregates](../../docs/FLOAT_AGGREGATES.md).

Ten unchanged `aggregates.sql` cases compare FLOAT4 and FLOAT8 population/sample variance
and standard deviation, including singleton, Infinity and NaN inputs. See
[floating statistics](../../docs/FLOAT_STATISTICS.md).

Thirty-six unchanged `float4.sql` statements cover REAL input, errors, casts,
comparison predicates and arithmetic against the original FLOAT4 column type.
The original `aggtest.b` FLOAT4 fixture is also retained in seven aggregate
comparisons. See [REAL/FLOAT4 storage](../../docs/REAL_STORAGE.md).

Four unchanged `numeric.sql` INSERT SELECT statements compare exact NUMERIC
addition, subtraction, multiplication, and division over bounded input rows. Final
computed result rows are checked against PostgreSQL; see
[bounded NUMERIC arithmetic](../../docs/NUMERIC_ARITHMETIC.md). Four more
unchanged INSERT SELECT statements cover decimal-scale ROUND, and one unchanged
standalone statement covers MOD.

Fourteen integer cases cover scalar bitwise operations, shifts, GCD/LCM matrices
and eight overflow errors. The matrices preserve every original VALUES row;
adaptations add keyed fixtures and distinct result aliases.

Four select_distinct_on.sql queries now cover ordered representative selection,
reordered keys and a partial ordering prefix. Original SQL is unchanged; bounded
tenk.data projections and the series fixture are documented in the manifest.

Four collate.sql cases cover text MIN/MAX and GREATEST using the original rows.
Fixture collation declarations map to the engine's C/POSIX extrema policy; these
do not claim general PostgreSQL collation propagation support.

Thirteen limit.sql/select.sql cases cover FETCH ONLY/WITH TIES, offset clause
order, NULL counts and ORDER BY USING. Fixture projections retain original
values; view excerpts contribute SELECT bodies without claiming view support.

Cases compare typed JSON-compatible values (including aggregate NULL), returned
rows, every final table row, and result/state column type OIDs. Empty successful
results still have their types checked. Typmods, collations and declared
nullability metadata are not compared. Ordered results preserve order; others compare
row multisets. Both append and preallocated WAL layouts are exercised. CMake
builds `ctdb_upstream_cases` and registers `upstream_postgres_differential` when
Python and PostgreSQL tools are available. The runner skips with code 77 if libpq
is unavailable or it cannot initialize PostgreSQL as the current root user.

```
cmake --build --preset release
ctest --test-dir build/release -R upstream --output-on-failure
```

To promote a blocked case, implement its listed prerequisites, give it an audited
standalone fixture and set its status to supported. An unrecognized status,
source drift, compiler failure, PostgreSQL error, or result mismatch fails the
build/test. Blocked entries are reported, not counted as passes. There is no
whole-upstream-suite coverage percentage and no benchmark timer in this runner.
The error oracle currently maps overflow, division by zero, excessive text length,
negative substring length, invalid split_part index and invalid text representation; other
SQLSTATE categories, richer type metadata and broader sqllogictest-format support
remain follow-up work.

Each feature pass must import related cases and revisit cases it unblocks; see
the [required feature-change workflow](../../docs/UPSTREAM_TESTING_STRATEGY.md#required-workflow-for-feature-changes).

The complete pinned PostgreSQL source release is local under
`3rd_party/postgresql/source`, including expected outputs, fixtures, schedules
and all other test suites. Browse the [full inventory](../../docs/POSTGRESQL_TEST_INVENTORY.md)
and [early semantic review plan](../../docs/POSTGRESQL_TEST_ADOPTION.md).
Regenerate accounting with `python3 tools/inventory_postgres.py`;
`--check` verifies source integrity and freshness without a PostgreSQL server.

Counts refer to individual adopted SQL queries/statements, not complete PostgreSQL
regression files or coverage of isolation/TAP/recovery suites. Repeating cases
with different WAL allocation policies does not increase that count. The local
CTest count is separate: it includes native tests, compile-failure tests, tooling
checks and differential runners, each potentially covering many SQL cases.

Five further update.sql/join.sql cases cover UPDATE FROM and grouped SET,
including self joins, source CTEs and DEFAULT. The manifest explicitly records
VALUES-source, EXPLAIN-body and source-RETURNING adaptations.

Fourteen further cases cover explicit CTE names, NULL counters, ASCII code
points, prefix matching and CHAR-to-TEXT conversion. Source queries remain pinned;
SP-GiST examples exercise predicates only, without claiming index compatibility.

Twelve standalone SELECT cases now execute without a synthetic FROM clause; see
[standalone queries and expression extensions](../../docs/STANDALONE_SELECT.md).

Fourteen rowtypes.sql cases now cover constructor predicates and their NULL
semantics; see [row predicates](../../docs/ROW_PREDICATES.md).

Four aggregates.sql ANY_VALUE cases now retain their inline VALUES data in a
named CTE; see [VALUES sources and ANY_VALUE](../../docs/VALUES_AND_ANY_VALUE.md).

Twenty-seven constraints.sql statements cover immediate single/composite UNIQUE,
NULLS NOT DISTINCT and unique-key upserts. All preserve their original SQL;
trailing synthetic identity keys and prior-state fixtures are recorded explicitly.

Seven select.sql statements exercise unique-key lookup eligibility and residual/OR
semantics. Manifest expectations are asserted at compile time, and fixture index
adaptations are explicit. See [unique lookups](../../docs/UNIQUE_LOOKUPS.md).

Four composite unique-join cases extract SELECT from upstream EXPLAIN statements;
fixture key adaptations and probe expectations are recorded per case.

Twenty-seven unchanged foreign_key.sql statements exercise insert checks and parent
restrictions, including composite and nullable UNIQUE targets. The fixture adaptations
and omitted referential-action coverage are explicit in the manifest.

## Complete logical scripts

`whole_scripts.json` and `whole_script.py` separately cover `delete.sql` (10/10
statements), core `md5.sql` (14/14), `comments.sql` (6/6),
`contrib/pgcrypto/sql/md5.sql` (7/7), `sha1.sql` (7/7), `sha2.sql` (22/22),
`hmac-md5.sql` (7/7), and `hmac-sha1.sql` (7/7): eight scripts and 80 statements, using unchanged source
SQL and one evolving database per script. MD5 checks all RFC 1321 text/BYTEA vectors using the
normal, non-FIPS expected result variant. Source and
expected-output hashes are pinned; the alias-binding failure is checked by separate
compilation and PostgreSQL SQLSTATE 42P01. CREATE/DROP map to the static database
lifetime. This is complete logical coverage, not psql transcript or TOAST compatibility.
Both WAL layouts and PostgreSQL use `/dev/shm`; storage benchmarks may explicitly
choose real storage. Excerpt counts above remain separate from script counts.

The complete-script splitter preserves every source byte for nonempty scripts,
including comments and trailing trivia. It recognizes nested block comments,
LF/CR/CRLF line endings, standard quoted strings and doubled identifier quotes.
Escape strings, dollar syntax and psql commands outside comments/quoted tokens
remain rejected explicitly. Comments-only input contains no executable statements;
unterminated comments/quotes or statements are errors. C++ raw-string delimiters
are selected without colliding with source text.

Whole-script registration is driven by the manifest's source root and file name,
so extension suites use their preserved upstream paths. The pgcrypto oracle loads
the extension as explicit setup; ctdb compiles its supported DIGEST expressions
directly. BYTEA result metadata and hex output are compared against PostgreSQL.

Singleton HAVING adopts three further unchanged queries from `select_having.sql`,
including its no-scan zero-divisor case. Empty grouping adds one SELECT extracted
from EXPLAIN in `groupingsets.sql`; plan text is not compared. Both retain explicit
fixture adaptations and neither is counted as a complete script.

Derived VALUES adds two unchanged SELECT cases and lets four ANY_VALUE cases use
their original FROM sources instead of named-CTE rewrites. Source and result
checks continue through the same manifest/oracle; complete-script counts do not
change.

Derived SELECT composition adds six excerpts from `subselect.sql`,
`select_distinct.sql` and `join.sql`: four unchanged queries and two SELECTs
extracted from EXPLAIN. They cover hidden sort keys, nested DISTINCT/grouping
and join sources, including a nested self-join. No additional complete script
is claimed; details are in [derived queries](../../docs/DERIVED_QUERIES.md).

Set operations add 27 excerpts: 26 unchanged queries in `union.sql`, plus a
SELECT extracted from EXPLAIN in `join.sql`. Coverage includes duplicate counts,
parentheses, derived/grouped sources and CHAR/VARCHAR/TEXT compatibility. The
complete `union.sql` script remains unadopted; see [the supported boundary](../../docs/SET_OPERATIONS.md).

Four further unchanged `with.sql` statements cover nested/parenthesized query
sources, set-expression scope, an identifier and shadowed INSERT targets. The
existing double-reference WITH case now runs through the read-only query API.

String editing adds 23 unchanged queries from `strings.sql` and `text.sql`. The
[feature report](../../docs/STRING_EDITING.md) records composition, inline ownership
and the full partial-script inventory; this is not a whole-script adoption.

Six further unchanged queries from `numeric.sql` and `float8.sql` exercise
FLOOR/CEIL/CEILING/TRUNC/SIGN and the existing ROUND path with original finite
fixtures. [Numeric functions](../../docs/NUMERIC_FUNCTIONS.md) documents shared
quantization, overloads, bounds and the full local partial-script inventories.
These additions are excerpts; whole-script coverage remains 16 scripts and
513 SQL statements plus one display command.

18 unchanged `numeric.sql` bucket queries add exact/floating histogram boundary
checks, the complete 19-row COPY operand fixture, and expected argument/INTEGER
overflow errors. See [WIDTH_BUCKET](../../docs/WIDTH_BUCKET.md). The complete
script remains unadopted; its full lexical inventory separates the COPY fixture
block from executable SQL.

Fifteen additional unchanged `numeric.sql` queries cover exact DIV/MOD corner cases, oversized integral-looking literals, reconstruction identities and division-by-zero. See [exact numeric division](../../docs/NUMERIC_DIVISION.md). Full-script blockers remain in the retained numeric inventory.

The grouping-sets batch retains a complete 217-statement lexical inventory and
adopts 49 unchanged queries with the original small gstest1/gstest2 data and
empty-input fixtures. ROLLUP/CUBE/nested sets, ALL/DISTINCT policies, GROUPING,
HAVING, joins and derived sources share existing execution. Peer-aware ordering
is checked where recorded; the complex hidden ORDER BY excerpt uses a multiset
comparison. See [grouping semantics and remaining blockers](../../docs/GROUPING_SETS.md).

The complete SIMILAR TO section of `strings.sql` adds 17 excerpts: seven unchanged
statements, nine SELECT bodies extracted from EXPLAIN with the original keyless
TEXT_TBL rows, and one runtime escape-error rewrite. The unchanged invalid
constant is separately checked as a compile-time rejection. See
[SIMILAR TO](../../docs/SIMILAR_TO.md); generated matrix comparisons are additional
checks and do not count as adopted excerpts.

The complete SQL-pattern-SUBSTRING section of `strings.sql` contributes 14 cases
(13 unchanged SQL queries and one adapted runtime error); see
[pattern extraction](../../docs/PATTERN_SUBSTRING.md). Generated matrix comparisons
remain separate from adopted upstream counts.

The [OID/MAC batch](../../docs/FIXED_SCALAR_UPSTREAM_SCRIPTS.md) covers every
statement of `oid.sql` (37), `macaddr.sql` (35), and `macaddr8.sql` (71) in
source order, with original table definitions and inserts. Complete-script
manifests now total 27 scripts and 1557 SQL statements plus two display contracts.
Four nonunique B-tree/hash index declarations use explicit ordering/hash contract
adaptations; runtime index DDL and PostgreSQL plan behavior are not claimed.
Selected-excerpt counts remain unchanged because whole scripts are tracked
separately. An additional 873-input differential matrix is not counted as
adopted upstream statements.

The complete [BIT script](../../docs/BIT_UPSTREAM_SCRIPT.md) retains all 132 SQL
statements and both COPY payloads. COPY fixtures lower through the shared atomic
INSERT path; the oracle uses libpq COPY. Explicit catalog phases preserve repeated
table definitions, and the schema display checks reflected widths/defaults. A
268-input boundary matrix is additional validation, not adopted upstream SQL.

The complete [numeric conversion script](../../docs/NUMEROLOGY_UPSTREAM_SCRIPT.md)
retains all 89 statements and the three original numeric setup tables. Its one
procedural loop is an explicit series/NOTICE contract, and invalid PREPARE bodies
are compiled as rejected SELECTs. GCC/Ninja module builds reuse CMIs for rejection
probes; header builds keep their existing checks. Excerpt counts are unchanged.

The [bounded text-formatting batch](../../docs/SQL_FORMAT_UPSTREAM_CASES.md) adds
43 unchanged `text.sql` queries/errors and a 215-contract dynamic-format and
keyword-quoting oracle. The complete runner retains these cases; the focused
`ctdb_upstream_format_cases` target reuses its generator/oracle with the
`text_output_` prefix. This does not count as another complete upstream script.

The [complete TEXT script](../../docs/TEXT_UPSTREAM_SCRIPT.md) covers all 73
original statements, including arrays/VARIADIC, collection aggregates and numeric
TO_DATE. Its unchanged TEXT_TBL setup fixture is pinned by hash and source slices.
Values, names/OIDs, errors and sequential state are checked under both WAL layouts.
General array storage, aggregate-local ordering/DISTINCT collection aggregates and
non-numeric TO_DATE templates remain unsupported; these bounds are explicit.

The complete [floating-point script contracts](../../docs/FLOAT_UPSTREAM_SCRIPTS.md)
cover FLOAT4 (100 statements) and FLOAT8 (184), including all 509 original
bit-pattern rows, both WAL layouts and compaction/reopen. Hidden identity keys,
custom-type fixture casts, bounded VALUES slices and float display settings are
explicit adapters; they are not general PostgreSQL DDL/session syntax support.

The complete [NAME/MONEY batch](../../docs/NAME_MONEY_UPSTREAM_SCRIPTS.md) adds
40 + 109 source-order SQL statements. Its pinned procedural-notice and hidden-key
fixture adapters are explicit; every successful edit verifies compaction and
recovery in append/preallocated WAL modes. A separate runtime input/pattern
matrix extends boundary checks without increasing upstream adoption counts.
