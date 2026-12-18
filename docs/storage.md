# PDBCOL01 storage

## Import and publication

The CSV reader recognizes an optional leading UTF-8 BOM, LF and CRLF, quoted commas, doubled quotes, embedded line breaks and a final record without LF. Header names are trimmed and unique ignoring ASCII case. In data, spaces are preserved. Empty unquoted fields and unquoted \N are missing. A quoted empty field is a known empty string. Quoting numbers does not force TEXT. Blank physical lines outside quoted fields are skipped only in multi-column data.

The first pass infers each column from all records. Integers fit in signed 64 bits. Decimal or exponent notation promotes numeric columns to finite binary64. Other tokens yield TEXT, as do entirely unknown columns. Out-of-range numeric tokens are errors even if the rest of a column is text. NaN and Inf are never treated as numbers. The second pass checks field names, inferred types, record counts and widths and writes one block at a time. A source should stay unchanged through both passes.

The catalog checks canonical file names and reads only completed .pdb files. CREATE refuses an existing name. The writer creates a temporary sibling, checks writes and close, reopens and verifies the full structure, recomputes statistics and renames the file. Failure removes only its temporary path. The single-writer design provides no crash recovery or power-loss durability guarantee. There is no checksum in version 1.

## Layout

All integers are little-endian. No C++ object padding is stored. Offsets refer to the beginning of the file unless explicitly relative.

| Start | Width | Value |
|---:|---:|---|
|0|8|ASCII PDBCOL01|
|8|4|Version 1|
|12|4|Column count C, 1 through 65535|
|16|8|Row count R|
|24|4|Maximum block size B, 1 through 1048576|
|28|4|Block count K, ceil(R/B)|
|32|8|Directory offset D|
|40|variable|C entries of u16 name length, UTF-8 name bytes, u8 type 1 INT64, 2 DOUBLE, 3 TEXT|
|after schema|variable|K blocks, one contiguous segment per column in schema order|
|D|K × (4 + 37C)|Exact directory ending at EOF|

Each directory record starts with a u32 row count n followed by C descriptors. Each descriptor stores u64 offset, u64 size, u32 null_count, u8 has_stats, 8-byte min and 8-byte max. Numeric statistics ignore NULL and use the column type. Text or all-NULL segments have no statistics and both slots are zero. An empty table has no blocks.

A segment begins with ceil(n/8) validity bytes, least significant bit first. Unused bits are zero. For numbers, n eight-byte two's-complement integers or IEEE binary64 values follow, including zero placeholders for NULL. For TEXT, n+1 relative u32 offsets begin at zero. UTF-8 bytes start immediately after that array. Offsets are nondecreasing and the final offset equals the byte length. A missing string has length zero, distinguishable from an empty string by the mask. The writer rejects text exceeding the u32 limit before narrowing.

## Two-row example

For events at B=2 the schema ends at byte 72. Each segment is 1+16 bytes, so block 0 starts at 72 and block 1 at 140. M in block 1 starts at 174, with mask 03 followed by 91.8 and 105.0. Block 2 has M at 242 with mask 01, 92.1 and eight zero bytes. Min and max are both 92.1. D is 344 and the directory spans 608 bytes. Total size is 952 bytes. This lets a query eliminate blocks 0 and 2 for M >= 100 before fetching any of their segments.

Metadata opening bounds counts and lengths, checks file-size arithmetic, exact contiguous segment offsets, block coverage, types and statistic shape. Reads check masks, missing counts, placeholders, finite numeric ranges, text offsets and UTF-8. Metadata::verify rereads all columns and recomputes extrema. An in-range value change may pass every check. Range pruning trusts stored statistics on previously verified immutable files.
