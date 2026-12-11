# All-to-All 16-round pilot

This isolated pilot keeps the original All-to-All payload and XOR-pairwise
algorithm, and changes only the logical communication repetition count from
one run to 16 runs. H2/H4/H8 are all functional: every rank reports the
expected checksum, sends and receives the expected number of records, and the
SST flush count matches the protocol count.

| H | UBSIM OD Wall Time (s) | Parallel SST Wall Time (s) | Records/rank | Total records | SST flushes |
|---:|---:|---:|---:|---:|---:|
| 2 | 1.4105 | 6.329 | 16 | 32 | 64 |
| 4 | 3.3342 | 8.459 | 48 | 192 | 384 |
| 8 | 11.6316 | 14.544 | 112 | 896 | 1792 |

The communication record remains the original 64-byte record (four 64-bit
payload words plus metadata). The pilot uses isolated per-round mailbox pages,
so later rounds cannot overwrite earlier records; doorbells remain in the
low-offset slots supported by the phase-delivery path. Formal benchmark
directories were not modified.

The current collective runner's concrete UBSIM setting is
`gem5_quantum_ps=50000` (50 ns); this is recorded explicitly rather than
assuming that the directory name alone defines a TQ value. No synchronization
profiler was enabled for this first pilot, so these are functional/timing
validation samples, not a synchronization-time decomposition.
