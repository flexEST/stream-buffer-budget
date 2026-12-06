# Stream Buffer Budget

A dependency-free C++17 replay CLI for comparing media playback buffer budgets
without fetching streams or running a player. Give it an exported or synthetic
chunk arrival trace, then compare several memory caps and startup strategies
against exactly the same delivery timing.

```sh
make
./stream-buffer-budget examples/jitter.csv 200:1 300:2 100:2
make test
```

Each scenario argument is `CAP_BYTES:STARTUP_CHUNKS`. The bundled fixture has
an out-of-order arrival, a long delivery gap and a retransmission. In that
fixture `200:1` starts immediately but stalls for 50 ms; `300:2` starts at
150 ms and plays uninterrupted; `100:2` never accumulates enough queued data
to start. The output labels each scenario, lists observed stall intervals,
and reports peak buffered bytes, rejections, evictions and duplicate arrivals.

## Input

Use plain, comma-separated integers with exactly this header:

```csv
at_ms,chunk,duration_ms,bytes
0,0,100,100
90,1,100,100
```

Chunk IDs start at zero and have no gaps across the file. A later arrival
can repeat an ID as a resend, but its bytes and duration must match the
original. Rows need not be sorted; equal timestamps keep their input order.
There is a limit of 100,000 arrival rows. Time is relative to the trace's
zero; durations and bytes must be strictly positive. Each of those numeric
measurements is capped at 10^12.

## Model and output

- Playback waits for a contiguous startup prefix (or the whole stream if the
  requested threshold is larger). Then it starts each chunk as soon as the
  previous chunk finishes. Arrival events at a timestamp are buffered before
  playback decisions at that timestamp.
- The cap measures **queued** bytes; playing a chunk releases its queue
  memory. When full, new arrivals can evict higher-numbered queued chunks
  from farthest to nearest, but only if sufficient space can be recovered.
  Rejected or evicted chunks need a later arrival record to recover.
- An `underflow` reports start and end milliseconds relative to the trace,
  or `open` if playback cannot resume. The observed stall total counts an
  open stall only up to the last replay event. Startup delay is separate
  from stalls.
- A `summary` status is `complete`, `incomplete`, or `not_started`. Inspect
  these per scenario (successful replay exits 0 regardless of outcome;
  invalid input exits 2).
- The model does not fetch media, estimate network speed, invent resends or
  model memory used by a decoder. Results are deterministic comparisons of
  the provided trace, not real player measurements.

MIT licensed. Tests use only synthetic traces.
