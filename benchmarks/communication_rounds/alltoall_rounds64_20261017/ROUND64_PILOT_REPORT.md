# All-to-All 64-round pilot

This isolated pilot keeps the original 64-byte record, XOR-pairwise algorithm,
and H2/H4/H8 host configurations, while increasing the logical repetition
count to 64 rounds. Each round has an independent mailbox page and the
doorbell remains in the low-offset layout used by the phase-delivery path.

| H | UBSIM OD Wall Time (s) | Parallel SST Wall Time (s) | UBSIM | SST | Records/rank | SST flushes |
|---:|---:|---:|---|---|---:|---:|
| 2 | 2.9799 | 6.577 | PASS | PASS | 64 | 256 |
| 4 | 10.8156 | 10.501 | PASS | PASS | 192 | 1536 |
| 8 | 38.0037* | 22.618 | PASS | PASS | 448 | 7168 |

*H8 UBSIM is the median of three corrected runs: 38.9774 s, 37.8606 s, and
38.0037 s. The original H8 abort was caused by the fixed event-alias virtual
address (`0x71000000`) overlapping the enlarged mailbox/recv-wait mapping, not
by a protocol or capacity limit.

The isolated fix moves only the event alias to `0x74000000`; the common kernel
object is byte-identical to the pre-fix 64-round build. The H2/H4 UBSIM cases
and all SST cases passed checksum and communication-count validation.

An isolated H8 32-round diagnostic also passed with an 8 MiB per-host mapping
(Wall Time 20.1891 s).

The current collective runner's concrete UBSIM setting remains
`gem5_quantum_ps=50000` (50 ns). No synchronization profiler was enabled for
this scaling pilot.
