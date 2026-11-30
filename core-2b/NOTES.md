# core-2b

Lines in `core/src/signal_expr.cpp` and `core/src/export_events.cpp` that core-2 left unjudged, and the 118 core-2 candidates held because they hit either file (`held.txt`).

Two `mutants.yml` runs (46397560132, 46414886893) lost the shard holding each file whole: exit 143 about 5 minutes into mutating. A mutant there likely runs a case out of memory and the runner is killed.

Judge these after core-2 merges, under a memory cap: CI shards that split a file's lines, or skynet with `ulimit -v` when it is idle. Later plans (core-3 on) must not give one shard a whole large file.
