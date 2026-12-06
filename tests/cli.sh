#!/bin/sh
set -eu
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT HUP INT TERM
bin=./stream-buffer-budget
$bin examples/jitter.csv 200:1 300:2 100:2 > "$d/actual"
diff -u examples/expected.csv "$d/actual"

# A nearer chunk evicts a later chunk; a resend avoids a permanent stall.
printf 'at_ms,chunk,duration_ms,bytes\n0,1,30,12\n1,0,10,12\n20,1,30,12\n' > "$d/trace"
$bin "$d/trace" 12:1 > "$d/actual"
grep -Fx 'underflow,11,20,chunk,1' "$d/actual"
grep -Fx 'summary,status,complete,start_ms,1,end_ms,50,stall_ms_observed,9,played_chunks,2,peak_bytes,12,rejected,0,evicted,1,duplicates,0' "$d/actual"

# An oversized chunk at exactly the boundary cannot be admitted.
printf 'at_ms,chunk,duration_ms,bytes\n0,0,20,10\n20,1,20,11\n' > "$d/trace"
$bin "$d/trace" 10:1 > "$d/actual"
grep -Fx 'underflow,20,open,chunk,1' "$d/actual"

# Arrival exactly at the boundary never produces an underflow.
printf 'at_ms,chunk,duration_ms,bytes\r\n20,1,20,10\r\n0,0,20,10\r\n' > "$d/trace"
$bin "$d/trace" 10:1 > "$d/actual"
! grep -q '^underflow' "$d/actual"
grep -Fq 'status,complete,start_ms,0,end_ms,40' "$d/actual"

# Failed admission must not evict data it could never make enough room to hold.
printf 'at_ms,chunk,duration_ms,bytes\n0,0,10,8\n0,2,10,2\n0,1,10,6\n10,1,10,6\n' > "$d/trace"
$bin "$d/trace" 10:1 > "$d/actual"
grep -Fq 'status,complete,start_ms,0,end_ms,30' "$d/actual"
grep -Fq 'rejected,1,evicted,0' "$d/actual"

# Invalid retry metadata, missing chunks and malformed scenarios.
fail_with_invalid() {
    code=0
    $bin "$@" > "$d/actual" 2>"$d/error" || code=$?
    test "$code" -eq 2
    test ! -s "$d/actual"
}
printf 'at_ms,chunk,duration_ms,bytes\n0,0,20,10\n20,0,20,11\n' > "$d/invalid"
fail_with_invalid "$d/invalid" 100:1
grep -Fq 'conflicting retry metadata' "$d/error"
printf 'at_ms,chunk,duration_ms,bytes\n0,1,20,10\n' > "$d/invalid"
fail_with_invalid "$d/invalid" 100:1
fail_with_invalid "$d/trace" 10:0
printf 'PASS: eight CLI scenarios\n'
