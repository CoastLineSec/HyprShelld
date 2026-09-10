# Searchd performance qualification

Status: Current Searchd application, filesystem query, and unified-service idle
gates passed on 2026-09-05

The Searchd application gate is a warm application-query p95 no greater than
15 ms for a 10,000-entry catalog. The reproducible qualifier is the explicit
`hyprshelld-searchd-performance-qualification` target. It creates 10,000
deterministic application records, performs 18 warmups, then records 120
queries across prefix, word/substring, generic-name, keyword, subsequence, and
no-match workloads with a result limit of 64.

Use a Release build; a Debug timing is not a product performance result:

```sh
cmake -S . -B build/searchd-release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/searchd-release \
  --target hyprshelld-searchd-performance-qualification \
           hyprshelld-searchd-filesystem-performance-qualification
build/searchd-release/tests/hyprshelld-searchd-performance-qualification
build/searchd-release/tests/hyprshelld-searchd-filesystem-performance-qualification
```

## Recorded environment

- CPU: 11th Gen Intel Core i9-11900K, 8 cores and 16 threads
- OS: Linux 7.2.2-zen1-1-zen, x86-64
- Compiler: GCC 16.2.1
- Qt: 6.11.2
- Build: CMake Release (`NDEBUG`), no CPU isolation
- Catalog: 10,000 records; 64-result limit

## Recorded result

The current unified Searchd application-ranking implementation passed at
2.644 ms p95 on 2026-09-05. Its median was 1.969 ms, p99 was 2.707 ms, and the
largest observed query was 2.797 ms.

For comparison, the 2026-09-03 baseline run's complete sorted distribution,
in microseconds, was:

```text
325,329,338,342,348,352,356,359,363,366,369,370,379,393,399,408,414,496,548,571,
1248,1249,1263,1266,1272,1283,1284,1298,1325,1347,1363,1369,1380,1390,1397,1406,
1455,1480,1501,1507,1622,1625,1651,1669,1689,1691,1734,1735,1742,1742,1764,1766,
1779,1791,1799,1823,1827,1828,1855,1859,2222,2252,2264,2266,2288,2299,2335,2348,
2357,2360,2376,2376,2383,2386,2393,2401,2404,2408,2409,2419,2419,2425,2425,2434,
2450,2454,2475,2479,2483,2488,2499,2501,2503,2513,2513,2514,2526,2526,2532,2536,
2542,2544,2559,2584,2590,2609,2616,2618,2619,2631,2654,2656,2661,2665,2696,2700,
2735,2743,2755,2812
```

This is a synthetic core-ranking measurement, not an end-to-end D-Bus or QML
latency claim. Functional tests separately cover paging, cancellation,
generation replacement, model publication, and surface interaction.

## Filesystem query qualification

The filesystem gate is a warm local-query p95 no greater than 50 ms against a
25,000-file private SQLite generation. The explicit
`hyprshelld-searchd-filesystem-performance-qualification` target creates a
temporary flat corpus plus nested folder rows, builds the same descriptor-safe
name index used by Searchd, and records 120 exact, word/substring, bounded
subsequence, folder, no-match, and blank-browse queries with a result limit of
64. Optional content and metadata extraction are excluded from this query
latency workload and have separate resource-bound tests.

On the recorded environment above, the current Release build indexed 25,000
files and four folders, then passed at 14.399 ms p95. Median was 13.928 ms, p99
was 14.486 ms, and the largest observed query was 14.827 ms. The faster exact
and browse samples ranged from 0.310 to 0.421 ms. A Debug build is not accepted
as a timing result.

## Idle service qualification

The accepted service gate is idle CPU below 0.5 percent. On 2026-09-05, the
current Release `hyprshelld-searchd` executable ran for 60 seconds on an
isolated private session bus and temporary private cache, with no live
HyprShelld installation or compositor integration. The measurement included
the unified application catalog startup and then idle event-loop time:

```text
real 60.006 s
user 0.011 s
sys  0.007 s
```

Combined user and system time was approximately 0.030 percent of elapsed time,
below the 0.5-percent gate. The expected timeout exit was 124, a follow-up
exact process-name check found no Searchd process, and the empty temporary cache
was removed. This is a service-idle qualification, not live layer-shell
acceptance.
