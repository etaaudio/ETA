#!/bin/sh
# tests/again.c: what it runs again on a machine that is always busy (LATE=0), and what it doesn't. sh tests/again_test.sh
set -e
cd "$(dirname "$0")"
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
cat > "$t/p.c" <<'C'
#include <assert.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int argc, char **argv)   /* p <how it ends> <file: a byte for each run> */
{
    FILE *f = fopen(argv[2], "a"); fputc('x', f); long runs = ftell(f); fclose(f);
    volatile int n = argc;
    char *volatile m = malloc(4);
    if (!strcmp(argv[1], "assert")) assert(n == 0);
    if (!strcmp(argv[1], "memory")) m[n + 1] = 1;
    if (!strcmp(argv[1], "overflow")) n = INT_MAX - 2 + n;
    if (!strcmp(argv[1], "signal")) { signal(SIGSEGV, SIG_DFL); raise(SIGSEGV); }
    free(m);
    return !strcmp(argv[1], "fail") || (!strcmp(argv[1], "third") && runs < 3);
}
C
${CC:-cc} -std=c11 -g -fsanitize=address,undefined -fno-sanitize-recover=all "$t/p.c" -o "$t/p"
for late in 0 1000000; do ${CC:-cc} -std=gnu11 -Wall -Wextra -Werror -DLATE=$late again.c -o "$t/again$late"; done
bad=0
check() {   # <LATE> <how it ends> <exit status> <runs>
    rm -f "$t/runs"; rc=0; "$t/again$1" "$t/p" "$2" "$t/runs" > "$t/said" 2>&1 || rc=$?
    n=$(wc -c < "$t/runs" | tr -d ' ')
    if [ "$rc $n" = "$3 $4" ]; then echo "ok   $2, LATE=$1: exit $rc after $n"; else echo "FAIL $2, LATE=$1: exit $rc after $n, not $3 after $4"; cat "$t/said"; bad=1; fi
}
check 0 pass 0 1
check 0 fail 1 9
check 0 assert 1 9
check 0 third 0 3
check 0 memory 1 1
check 0 overflow 1 1
check 0 signal 1 1
check 1000000 fail 1 1
exit $bad
