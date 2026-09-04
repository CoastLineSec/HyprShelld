# Launchd application-query performance qualification

Status: Application-query pass on 2026-09-03; idle-service pass on 2026-09-04

The accepted Launchd gate is a warm application-query p95 no greater than
15 ms for a 10,000-entry catalog. The reproducible qualifier is the explicit
`hyprshelld-launchd-performance-qualification` target. It creates 10,000
deterministic application records, performs 18 warmups, then records 120
queries across prefix, word/substring, generic-name, keyword, subsequence, and
no-match workloads with a result limit of 64.

Use a Release build; a Debug timing is not a product performance result:

```sh
cmake -S . -B build/launcher-release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/launcher-release \
  --target hyprshelld-launchd-performance-qualification
build/launcher-release/tests/hyprshelld-launchd-performance-qualification
```

## Recorded environment

- CPU: 11th Gen Intel Core i9-11900K, 8 cores and 16 threads
- OS: Linux 7.2.2-zen1-1-zen, x86-64
- Compiler: GCC 16.2.1
- Qt: 6.11.2
- Build: CMake Release (`NDEBUG`), no CPU isolation
- Catalog: 10,000 records; 64-result limit

## Recorded result

The qualification run passed at 2.665 ms p95. Five immediate independent
confirmation runs also passed with p95 values of 2.833, 2.768, 2.722, 2.714,
and 2.720 ms. Their largest single observed query was 2.962 ms.

The first run's complete sorted distribution, in microseconds, was:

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

## Idle service qualification

The accepted service gate is idle CPU below 0.5 percent. On 2026-09-04, the
source-built `hyprshelld-launchd` process ran for 60 seconds on an isolated
private session bus with no live HyprShelld installation or compositor
integration. The measurement included catalog startup and then idle event-loop
time:

```text
real 60.00
user 0.00
sys 0.00
```

At the timer's two-decimal reporting precision, this is below the 0.5-percent
gate. The process was terminated by the qualification timeout and a follow-up
process check confirmed that it was no longer running. This is a service CPU
measurement, not live layer-shell acceptance.
