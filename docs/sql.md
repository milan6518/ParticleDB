# SQL and CLI contract

A request contains one complete statement and an optional final semicolon. Unquoted ASCII identifiers match [A-Za-z_][A-Za-z0-9_]*, are limited to 128 bytes and are case-insensitive. Reserved words are rejected as identifiers. Output names and CSV spelling are preserved. File stems and the table listing use canonical lowercase. TEXT compares case-sensitive UTF-8 bytes. Strings use single quotes and doubled apostrophes. SQL is limited to 1 MiB, 100,000 tokens and expression depth 96. Syntax locations use one-based line and byte column.

    statement  = CREATE TABLE id FROM string | [EXPLAIN [ANALYZE]] select
    select     = SELECT (* | item {, item}) FROM source
                 [[INNER] JOIN source ON ref = ref]
                 [WHERE predicate {AND predicate}]
                 [GROUP BY expr {, expr}]
                 [ORDER BY ref [ASC | DESC] {, ref [ASC | DESC]}]
                 [LIMIT unsigned_integer]
    source     = id [AS id]
    item       = (expr | aggregate) [AS id]
    aggregate  = COUNT (* | expr) | SUM (expr) | AVG (expr) | MIN (expr) | MAX (expr)
    predicate  = expr (= | <> | != | < | <= | > | >=) expr
               | expr BETWEEN expr AND expr | expr IS [NOT] NULL
    expr       = product {(+ | -) product}
    product    = primary {* primary}
    primary    = ref | signed_number | string | NULL | FLOOR (expr) | (expr)
    ref        = id [. id]

Function parentheses are literal. The sign belongs to a numeric literal. Decimal fractions and scientific notation are supported. Subtraction associates left. Explicit AS hides the original source name. Star expands in source order, qualifying colliding names. Explicit duplicate output names, unknown and ambiguous references, nested aggregates and non-grouped items mixed with aggregates are errors. An ordinary reference defaults to its column name. Other expressions default to expr_1, expr_2 and so on by position. ORDER BY uses output names or projected column references. Alias an expression to sort by it. NULL sorts last for either direction. The final order is unspecified without ORDER BY. Use a total order before LIMIT for reproducible ties. LIMIT 0 retains the schema.

## Values and aggregation

* Each stored column is INT64, DOUBLE or TEXT with independent validity bits. A bare projected NULL has a NULL result type. Untyped NULL in otherwise unconstrained arithmetic uses an integer placeholder. An all-missing CSV column is TEXT.
* Integer addition, subtraction, multiplication and SUM are checked before arithmetic. Any overflowing intermediate integer sum may fail. Mixed arithmetic promotes to DOUBLE. Large integers above 2^53 in magnitude may lose units when converted. Block pruning and predicates use the same comparison conversion. Nonfinite arithmetic is an execution error.
* FLOOR preserves the numeric input type. AVG uses a DOUBLE sum and a count of known inputs. Parallel reductions may differ by rounding. SUM and AVG require numeric input. MIN and MAX also support TEXT.
* Arithmetic propagates NULL. Comparisons involving NULL are UNKNOWN. WHERE keeps TRUE. AND with FALSE is FALSE, including FALSE AND UNKNOWN. TRUE AND UNKNOWN is UNKNOWN. BETWEEN includes both ends and consumes its own AND. IS NULL and IS NOT NULL are definite.
* Global aggregation returns one row even with no matches. COUNT(*) counts rows, COUNT(x) counts known values and both start at zero. Other empty aggregates yield NULL. GROUP BY uses typed vectors of keys, grouping NULLs together and treating both signed zeros alike. A grouped item must match a bound grouping expression exactly.
* One inner equi-join is supported. Its keys are references to opposite sources with equal types. NULL never matches and every duplicate pair is emitted. There are no implicit aliases, outer joins, OR, DISTINCT, HAVING, subqueries, UPDATE, DELETE, general DDL or transactions.

## CLI

Use --db DIR (default ./pdb_data) and either --sql TEXT or --file PATH. With neither, use .tables, .schema events, .quit or terminate multiline SQL with a semicolon outside a string. REPL errors are recoverable. --version and --help do not open a database.

| Option | Default | Contract |
|---|---|---|
| --format | table | table, csv or json. EXPLAIN accepts table and json. |
| --threads | 1 | 1 to 256. Joins execute serially. |
| --block-rows | 8192 | 1 to 1048576. Stored at import. |
| --batch-rows | 1024 | 1 to 1048576. Physical block boundaries can shorten a batch. |
| --join | auto | auto, hash or nested |
| --no-pruning | off | Disable block elimination only. |
| --no-optimizer | off | Read every column, retain filters above joins and disable all rewrites. Overrides --no-pruning. |

CSV has a header. A missing value prints as unquoted \N. Empty strings, literal "\N", commas, CR, LF and embedded quotes are quoted with double quotes doubled. JSON SELECT returns an object with columns (name and type) and rows (arrays), CREATE returns table and rows, and EXPLAIN returns plan. Data go to stdout and diagnostics to stderr. Exit codes are 0 for success, 2 for CLI or SQL errors, 3 for data, execution or I/O errors, and 1 for unexpected internal errors.
