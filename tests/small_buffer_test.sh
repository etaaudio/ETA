#!/bin/bash
# Revision 1.12: two senders on different computers both pair with one receiver by themselves, and a buffer
# under 10 ms is asked for over the network and held. With "off": pair_all = off, only the first pairs. Simulated DAC.
# Run on Linux as root after make -C linux all: unshare -n tests/small_buffer_test.sh [off]
set -u
cd "$(dirname "$0")/.."
D=$(mktemp -d); fails=0
trap 'kill $(jobs -p) 2>/dev/null' EXIT
ok() { if eval "$2"; then echo "ok: $1"; else echo "FAIL: $1"; fails=$((fails + 1)); fi; }
st() { python3 - "$1" "$2" <<'P'
import json,socket,sys
s=socket.socket(socket.AF_UNIX); s.connect(sys.argv[1]); s.sendall((sys.argv[2]+"\n").encode()); s.shutdown(1)
b=b""
while (c:=s.recv(65536)): b+=c
print(b.decode().strip())
P
}
get() { st "$1" status | python3 -c "import json,sys; v=json.load(sys.stdin); print($2)"; }
ip link add br9 type bridge; ip link set br9 up
for n in a b r; do ip link add e$n type veth peer name p$n; ip link set p$n master br9 up; ip link set e$n up; done
printf 'interface = er\nmode = sleep\ndnssd = off\nbuffer_ms = 20\nstate_dir = %s/rx\npair_all = %s\n' "$D" "${1:-on}" > "$D/rx.conf"; mkdir "$D/rx"
eta-receiver/linux/eta-rx/eta-rx --config "$D/rx.conf" --no-alsa --seconds 60 --status-socket "$D/rx.sock" 2> "$D/rx.err" & rx=$!; sleep 0.5
send() {   # name: a computer of its own (HOST_ID comes from /etc/machine-id)
    mkdir -p "$D/$1"; echo "$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1$1" > "$D/$1/mid"
    unshare -m sh -c "mount --bind $D/$1/mid /etc/machine-id; exec eta-sender/linux/eta-send/eta-send --device-id-file $D/$1/id --iface e$1 --format S16_LE --rate 44100 --cycle 250 --seconds 45 --status-socket $D/$1.sock" 2> "$D/$1.err" &
}
send a; sleep 2; send b; sleep 2
[ "${1:-on}" = on ] && want=2 || want=1
ok "computers paired: $want of 2" '[ "$(get $D/rx.sock "len(v[\"senders\"])")" = $want ]'
if [ $want = 1 ]; then
    ok "the other one waits to be let in" 'grep -q "waiting" "$D/rx.err" || [ "$(get $D/a.sock "len(v[\"rx_waiting\"])")" = 1 ]'
    exit $fails
fi
ok "the sender learns the smallest buffer" '[ "$(get $D/a.sock "v[\"buffer_min_ms\"]")" = 0.35 ]'
level() { get "$D/rx.sock" '"%g %.2f %d" % (v["buffer_ms"], v["stream"]["buffered_ms"], v["counters"]["underruns"])'; }
near() { python3 -c "import sys; l, b, u = map(float, sys.argv[2:]); sys.exit(l != float(sys.argv[1]) or not l - 0.6 < b < l * 1.5 + 0.6)" "$@"; }   # above: the backlog trim's slack (poll.c)
for ms in 6 3 1.5; do   # a busy computer can run it dry; the level must hold all the same
    st "$D/a.sock" "rx buffer $ms" > /dev/null; sleep 5
    now=$(level); ok "asked for $ms ms; level, buffered ms, times run dry: $now" "near $ms $now"
done
for i in 1 2 3; do kill -STOP $rx; sleep 0.06; kill -CONT $rx; sleep 0.3; done
sleep 1; now=$(level); ok "after three pauses of 60 ms: $now" "near 1.5 $now && [ ${now##* } -ge 3 ]"
tx=$(pgrep -f "eta-send --device-id-file $D/" | tr '\n' ' ')
for i in 1 2 3; do kill -STOP $tx; sleep 0.06; kill -CONT $tx; sleep 0.3; done
sleep 1; now=$(level); ok "after the senders pause three times: $now" "near 1.5 $now"   # it plays silence then: a gap, not a dry run
st "$D/a.sock" "rx buffer 0.3" > /dev/null; sleep 0.5
ok "below the smallest is refused" '[ "$(get $D/rx.sock "v[\"buffer_ms\"]")" = 1.5 ]'
st "$D/a.sock" "rx buffer 0.35" > /dev/null; sleep 0.5   # two 0.25 ms sends don't fit in it: the sender keeps it back
ok "0.35 ms is refused at a 0.25 ms cycle" '[ "$(get $D/rx.sock "v[\"buffer_ms\"]")" = 1.5 ]'
for x in a b; do st "$D/$x.sock" "cycle 125" > /dev/null; done; sleep 1; st "$D/a.sock" "rx buffer 0.35" > /dev/null; sleep 2
ok "0.35 ms is taken at a 0.125 ms cycle, and it plays" '[ "$(get $D/rx.sock "v[\"buffer_ms\"], v[\"stream\"][\"cycle_us\"]")" = "0.35 125" ]'   # a simulated DAC can't prove it stays clean
id=$(get "$D/rx.sock" '[p["id"] for p in v["senders"] if not p["active"]][0]')
st "$D/rx.sock" "unpair $id" > /dev/null; sleep 4
ok "one unpaired by hand stays out" '[ "$(get $D/rx.sock "len(v[\"senders\"])")" = 1 ]'
[ $fails = 0 ] || for f in "$D"/*.err; do echo "-- $f"; tail -n 6 "$f"; done
exit $fails
