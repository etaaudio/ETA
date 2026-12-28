#!/bin/sh
# Design item 60: eta-send -> eta-rx over a veth pair; every run must verify bit-perfect.
# Runs both bindings: raw Ethernet (SPEC 2) and IPv6 link-local UDP (SPEC 2.5).
# Not root? It re-runs itself in a user + network namespace (unshare -rn), so no sudo is needed.
# Knobs: SECS (default 20), PPM (simulated DAC offset, default 0), PAIRS, SIZES, UDP_PAIRS,
#        BINDINGS ("raw udp multi move buffer" by default; "multi" = two paired senders taking turns,
#        "pair" = a second sender pairing by HOST_ID and a third let in by SET PAIR_ID (revision 1.8),
#        "move" = one sender changing interface, recognised by DEVICE_ID; "buffer" = a 200 ms buffer level; "set" = a paired sender's SET changing it; "cycle" = 250 us and 4 ms send cycles;
#        "player" = eta-send --player playing test-signal FLAC, WAV and AIFF files sent over its status socket;
#        "group" = one sender, two receivers in sync within 100 us (revision 1.9);
#        "join" = a second receiver joins the first one's running stream (SPEC 11.8);
#        "dacs" = one receiver playing two DACs in sync within 100 us (revision 1.10);
#        "reopen" = the receiver ending a stream mid-play, as `output` and `buffer` do: the sender opens a new one at once;
#        "idle" = the DAC is released 5 s after a stream ends, and the next stream opens it again; with hog = on it is kept;
#        "identity" = a receiver set up again (new DEVICE_ID, same address): the sender follows it, and switches to another one there;
#        "rate" = the sound device at a rate the DAC doesn't take: a file still plays, and the device once it is at another rate;
#        "refuse" = a SET the receiver refuses (ERROR BAD_SETTING) mid-stream: the stream plays on, SPEC 7.4;
#        "auto" = mode = auto on a kernel without PREEMPT_RT: sleep mode with the reason in status, and mode = busy refused).
set -u
if [ "$(id -u)" != 0 ] && [ -z "${ETA_IN_NS:-}" ]; then
    exec env ETA_IN_NS=1 unshare -rn sh "$0" "$@"
fi
cd "$(dirname "$0")/../linux" || exit 1
export RX=../eta-receiver/linux/eta-rx/eta-rx TX=../eta-sender/linux/eta-send/eta-send
SECS=${SECS:-20}
PPM=${PPM:-0}
D=$(mktemp -d)
trap 'rm -rf "$D"' EXIT
fail=0 runs=0

report() {   # report <binding> <format> <rate> <max_packet> <rc>
    runs=$((runs + 1))
    printf '%-3s %-8s %6s Hz  max_packet %4s  %s\n' "$1" "$2" "$3" "$4" "$(tr '\n' ' ' < "$D/rx.out")"
    if [ "$5" -ne 0 ]; then
        fail=1
        tail -n 40 "$D/rx.err" "$D/tx.err"
    fi
}

# Raw Ethernet: both ends in this namespace, on a veth pair.
raw_pass() {
    ip link add name wa type veth peer name wb && ip link set wa mtu 9000 && ip link set wb mtu 9000 &&
        ip link set wa up && ip link set wb up || exit 1
    printf 'interface = wb\nmode = sleep\ndnssd = off\nstate_dir = %s\nsim_ppm = %s\n' "$D" "$PPM" > "$D/rx.conf"
    for pair in ${PAIRS:-S16_LE:44100 S16_LE:48000 S32_LE:44100 S32_LE:96000 S32_LE:192000 S32_LE:384000 S32_LE:768000 S32_LE:1411200 S24_3LE:192000}; do
        for mp in ${SIZES:-1500 8960}; do
            f=${pair%:*}
            r=${pair#*:}
            $RX --config "$D/rx.conf" --no-alsa --verify --seconds $((SECS + 10)) \
                --status-socket "$D/s.sock" > "$D/rx.out" 2> "$D/rx.err" &
            rxp=$!
            sleep 0.3
            $TX --device-id-file "$D/id.tx" --iface wa --format "$f" --rate "$r" --max-packet "$mp" --seconds "$SECS" > "$D/tx.err" 2>&1
            wait "$rxp"
            report raw "$f" "$r" "$mp" $?
        done
    done
    ip link del wa
}

# Wait until $1 has a usable (non-tentative) IPv6 link-local address.
wait_ll() {
    i=0
    while [ $i -lt 100 ]; do
        ip -6 addr show dev "$1" scope link 2>/dev/null | grep -q inet6 &&
            ! ip -6 addr show dev "$1" tentative 2>/dev/null | grep -q inet6 && return 0
        sleep 0.1
        i=$((i + 1))
    done
    echo "no IPv6 link-local address on $1"
    return 1
}

# UDP: the receiver runs in its own nested network namespace, joined by a fresh veth pair
# per run, so link-local traffic really crosses the link (two addresses of one host would
# be delivered through loopback). Leaving the namespace deletes the pair.
udp_pass() {
    printf 'interface = ub\nmode = sleep\ndnssd = off\nstate_dir = %s\nsim_ppm = %s\n' "$D" "$PPM" > "$D/rx.conf"
    for pair in ${UDP_PAIRS:-S16_LE:44100 S32_LE:192000}; do
        for mp in ${SIZES:-1500 8960}; do
            f=${pair%:*}
            r=${pair#*:}
            rm -f "$D/rx.pid" "$D/rx.ready" "$D/peer"   # a fresh veth pair is a new sender address: start unpaired
            ip link add name ua type veth peer name ub && ip link set ua mtu 9000 && ip link set ub mtu 9000 || exit 1
            # Receiver namespace: wait for ub to arrive, bring it up, then run eta-rx.
            unshare -n sh -c '
                echo $$ > "$1/rx.pid"
                while ! ip link show ub >/dev/null 2>&1; do sleep 0.05; done
                ip link set lo up && ip link set ub up
                i=0; while [ $i -lt 100 ] && { ! ip -6 addr show dev ub scope link | grep -q inet6 || ip -6 addr show dev ub tentative | grep -q inet6; }; do sleep 0.1; i=$((i+1)); done
                touch "$1/rx.ready"
                exec $RX --config "$1/rx.conf" --no-alsa --verify --seconds "$2" --status-socket "$1/s.sock"
            ' sh "$D" $((SECS + 10)) > "$D/rx.out" 2> "$D/rx.err" &
            rxp=$!
            while [ ! -s "$D/rx.pid" ]; do sleep 0.05; done
            ip link set ub netns "$(cat "$D/rx.pid")" && ip link set ua up || exit 1
            wait_ll ua || { fail=1; kill "$rxp"; continue; }
            while [ ! -e "$D/rx.ready" ]; do sleep 0.05; done
            sleep 0.3
            $TX --device-id-file "$D/id.tx" --udp --iface ua --format "$f" --rate "$r" --max-packet "$mp" --seconds "$SECS" > "$D/tx.err" 2>&1
            wait "$rxp"
            report udp "$f" "$r" "$mp" $?
            ip link del ua 2>/dev/null
        done
    done
}

# Two paired senders, one receiver (SPEC 1.7 TAKEOVER, 9.1 BUSY): sender A plays; sender B, on a
# macvlan with its own MAC, starts and takes over; A is told TAKEN_OVER, gets BUSY while B
# plays, and resumes when B closes.
multi_pass() {
    ip link add name wa type veth peer name wb && ip link set wa up && ip link set wb up &&
        ip link add link wa name wa2 type macvlan mode bridge && ip link set wa2 up || exit 1
    printf 'interface = wb\nmode = sleep\ndnssd = off\nstate_dir = %s\n' "$D" > "$D/rx.conf"
    mac() { ip -o link show "$1" | sed 's/.*link\/ether \([0-9a-f:]*\).*/\1/'; }   # /sys isn't this namespace's
    printf 'mac %s\nmac %s\n' "$(mac wa)" "$(mac wa2)" > "$D/peer"
    $RX --config "$D/rx.conf" --no-alsa --seconds 16 --status-socket "$D/s.sock" > "$D/rx.out" 2> "$D/rx.err" &
    rxp=$!
    sleep 0.3
    $TX --device-id-file "$D/id.a" --iface wa --format S32_LE --rate 48000 --seconds 4 > "$D/txa.err" 2>&1 &
    ap=$!
    sleep 1
    $TX --device-id-file "$D/id.b" --iface wa2 --format S32_LE --rate 48000 --seconds 3 > "$D/tx.err" 2>&1
    brc=$?
    wait "$ap"
    arc=$?
    wait "$rxp"
    streams=$(grep -c ': stream ' "$D/rx.err")
    if [ $arc -eq 0 ] && [ $brc -eq 0 ] && [ "$streams" -eq 3 ] && grep -q 'took over from' "$D/rx.err" &&
        grep -q 'another sender started playing' "$D/txa.err" && grep -q 'playing from another sender; waiting' "$D/txa.err" &&
        grep -q 'streaming generation' "$D/tx.err"; then
        echo "multi: PASS: A played, B took over, A waited (BUSY) and resumed; 3 streams, both senders finished" > "$D/rx.out"
        report mul S32_LE 48000 1500 0
    else
        echo "multi: FAIL: A rc $arc, B rc $brc, $streams streams" > "$D/rx.out"
        cat "$D/txa.err" >> "$D/tx.err"; cat "$D/peer" >> "$D/rx.err"
        report mul S32_LE 48000 1500 1
    fi
    rm -f "$D/peer"
    ip link del wa
}

# Pairing more senders (revision 1.8, SPEC 11.3). A pairs first. B, another device on the same
# computer (same /etc/machine-id, so the same HOST_ID), pairs by itself and plays. Then a sender
# from "another computer" (a HELLO built here, with its own HOST_ID) waits, and a SET PAIR_ID from
# A's address lets it in. All three end up in the pairing file.
pair_pass() {
    ip link add name wa type veth peer name wb && ip link set wa up && ip link set wb up &&
        ip link add link wa name wa2 type macvlan mode bridge && ip link set wa2 up &&
        ip link add link wa name wa3 type macvlan mode bridge && ip link set wa3 up || exit 1
    printf 'interface = wb\nmode = sleep\ndnssd = off\nstate_dir = %s\npair_all = off\n' "$D" > "$D/rx.conf"
    rm -f "$D/peer"
    mac() { ip -o link show "$1" | sed 's/.*link\/ether \([0-9a-f:]*\).*/\1/'; }
    $RX --config "$D/rx.conf" --no-alsa --seconds 16 --status-socket "$D/s.sock" > "$D/rx.out" 2> "$D/rx.err" &
    rxp=$!
    sleep 0.3
    $TX --device-id-file "$D/id.a" --iface wa --format S32_LE --rate 48000 --seconds 8 > "$D/txa.err" 2>&1 &
    ap=$!
    sleep 1.5
    $TX --device-id-file "$D/id.b" --iface wa2 --format S32_LE --rate 48000 --seconds 2 > "$D/tx.err" 2>&1
    brc=$?
    python3 -c '
import socket, struct, sys, time
other, a_if, a_mac, rx_mac = sys.argv[1:5]
mac = lambda m: bytes.fromhex(m.replace(":", ""))
def ctrl(typ, tlvs):
    body = b"".join(bytes([t, len(v)]) + v for t, v in tlvs)
    return b"WF" + bytes([1, typ]) + struct.pack("<HH", 0x1234, len(body)) + body
def send(ifname, src, dst, pkt):
    s = socket.socket(socket.AF_PACKET, socket.SOCK_RAW)
    s.bind((ifname, 0))
    s.send(mac(dst) + mac(src) + struct.pack(">H", 0x88B5) + pkt)
x = bytes(range(0x40, 0x50))
hello = ctrl(0x10, [(0x01, b"\x01"), (0x02, b"Other PC"), (0x19, x), (0x1E, b"\x77" * 16)])
for _ in range(3):
    send(other, sys.argv[5], "ff:ff:ff:ff:ff:ff", hello)
    time.sleep(0.3)
send(a_if, a_mac, rx_mac, ctrl(0x17, [(0x1F, x)]))   # SET PAIR_ID from paired sender A
' wa3 wa "$(mac wa)" "$(mac wb)" "$(mac wa3)"
    sleep 0.5
    wait "$ap"
    arc=$?
    wait "$rxp"
    n=$(grep -c . "$D/peer" 2>/dev/null || echo 0)
    if [ $arc -eq 0 ] && [ $brc -eq 0 ] && grep -q 'same computer as' "$D/rx.err" && grep -q 'streaming generation' "$D/tx.err" &&
        grep -q 'Other PC, allowed by' "$D/rx.err" && [ "$n" -eq 3 ] && [ "$(grep -c ' host ' "$D/peer")" -eq 3 ]; then
        echo "pair: PASS: B on the same computer paired by itself and played; another computer let in by A's SET PAIR_ID; 3 paired" > "$D/rx.out"
        report par S32_LE 48000 1500 0
    else
        echo "pair: FAIL: A rc $arc, B rc $brc, $n paired" > "$D/rx.out"
        cat "$D/txa.err" >> "$D/tx.err"; cat "$D/peer" >> "$D/rx.err" 2>/dev/null
        report par S32_LE 48000 1500 1
    fi
    rm -f "$D/peer"
    ip link del wa
}

# One sender changes path (SPEC 11.1): it pairs and streams on wa, vanishes without CLOSE
# (a pulled cable), and the same DEVICE_ID says HELLO from wa2, another MAC. The receiver
# must move the pairing there, end the old stream, and play from the new path.
move_pass() {
    ip link add name wa type veth peer name wb && ip link set wa up && ip link set wb up &&
        ip link add link wa name wa2 type macvlan mode bridge && ip link set wa2 up || exit 1
    printf 'interface = wb\nmode = sleep\ndnssd = off\nstate_dir = %s\n' "$D" > "$D/rx.conf"
    rm -f "$D/peer"
    $RX --config "$D/rx.conf" --no-alsa --seconds 9 --status-socket "$D/s.sock" > "$D/rx.out" 2> "$D/rx.err" &
    rxp=$!
    sleep 0.3
    $TX --device-id-file "$D/id.m" --iface wa --format S32_LE --rate 48000 --seconds 6 > "$D/txa.err" 2>&1 &
    ap=$!
    sleep 1.5
    kill -9 "$ap"
    $TX --device-id-file "$D/id.m" --iface wa2 --format S32_LE --rate 48000 --seconds 3 > "$D/tx.err" 2>&1
    brc=$?
    wait "$rxp"
    mac2=$(ip -o link show wa2 | sed 's/.*link\/ether \([0-9a-f:]*\).*/\1/')
    streams=$(grep -c ': stream ' "$D/rx.err")
    if [ $brc -eq 0 ] && [ "$streams" -eq 2 ] && grep -q ' moved from ' "$D/rx.err" &&
        grep -q 'ending the stream on the old path' "$D/rx.err" && [ "$(wc -l < "$D/peer")" -eq 1 ] &&
        grep -q "^mac $mac2 id [0-9a-f]\{32\}\( host [0-9a-f]\{32\}\)\?\$" "$D/peer"; then
        echo "move: PASS: streaming on wa, same DEVICE_ID on wa2: pairing moved, old stream ended, new one played" > "$D/rx.out"
        report mov S32_LE 48000 1500 0
    else
        echo "move: FAIL: B rc $brc, $streams streams" > "$D/rx.out"
        cat "$D/txa.err" >> "$D/tx.err"; cat "$D/peer" >> "$D/rx.err"
        report mov S32_LE 48000 1500 1
    fi
    rm -f "$D/peer"
    ip link del wa
}

# Buffer level (SPEC 1.4): a receiver set to 200 ms says so in CAPS, starts at 200 ms, and the
# sender's clock loop holds that level instead of 50 ms; still bit-perfect.
buffer_pass() {
    ip link add name wa type veth peer name wb && ip link set wa up && ip link set wb up || exit 1
    printf 'interface = wb\nmode = sleep\ndnssd = off\nbuffer_ms = 200\nstate_dir = %s\n' "$D" > "$D/rx.conf"
    $RX --config "$D/rx.conf" --no-alsa --verify --seconds $((SECS + 10)) --status-socket "$D/s.sock" \
        > "$D/rx.out" 2> "$D/rx.err" &
    rxp=$!
    sleep 0.3
    $TX --device-id-file "$D/id.tx" --iface wa --format S32_LE --rate 48000 --seconds "$SECS" > "$D/tx.err" 2>&1
    wait "$rxp"
    rc=$?
    lvl=$(sed -n 's/.*level \([0-9.]*\) ms.*/\1/p' "$D/tx.err" | tail -n 1)
    echo "buffer level at the end: ${lvl:-?} ms (target 200)" >> "$D/rx.out"
    case ${lvl%.*} in 1[89][0-9]|2[01][0-9]) ;; *) rc=1 ;; esac
    report buf S32_LE 48000 1500 "$rc"
    ip link del wa
}

# mode = auto (Pi receiver design, item 21): the CI kernel isn't PREEMPT_RT, so the receiver falls
# back to sleep mode, says why in status, and still plays bit-perfect. mode = busy refuses to start.
auto_pass() {
    ip link add name wa type veth peer name wb && ip link set wa up && ip link set wb up || exit 1
    printf 'interface = wb\nmode = auto\ndnssd = off\nstate_dir = %s\n' "$D" > "$D/rx.conf"
    $RX --config "$D/rx.conf" --no-alsa --verify --seconds $((SECS + 10)) --status-socket "$D/s.sock" \
        > "$D/rx.out" 2> "$D/rx.err" &
    rxp=$!
    sleep 0.3
    $TX --device-id-file "$D/id.tx" --iface wa --format S32_LE --rate 48000 --seconds "$SECS" > "$D/tx.err" 2>&1 &
    txp=$!
    sleep 2
    st=$($RX --status --status-socket "$D/s.sock")
    wait "$txp"
    wait "$rxp"
    rc=$?
    for want in '"mode":"auto"' '"realtime":false' '"realtime_reason":"not PREEMPT_RT"'; do
        case $st in *"$want"*) ;; *) echo "status lacks $want: $st" >> "$D/rx.out"; rc=1 ;; esac
    done
    [ "$(grep -c 'running sleep mode' "$D/rx.err")" -eq 1 ] || { echo "want one 'running sleep mode' line" >> "$D/rx.out"; rc=1; }
    ! grep -q 'refusing busy mode' "$D/rx.err" || { echo "auto refused busy mode" >> "$D/rx.out"; rc=1; }
    sed -i 's/^mode = auto/mode = busy/' "$D/rx.conf"
    if $RX --config "$D/rx.conf" --no-alsa --seconds 1 2> "$D/busy.err"; then
        echo "mode = busy started on a kernel without PREEMPT_RT" >> "$D/rx.out"; rc=1
    elif ! grep -q 'refusing busy mode' "$D/busy.err"; then
        echo "mode = busy: no 'refusing busy mode' line" >> "$D/rx.out"; rc=1
    fi
    report auto S32_LE 48000 1500 "$rc"
    ip link del wa
}

# Remote settings (SPEC 7.4): the paired sender's SET changes the receiver's buffer level, which
# is saved. The SET is built here (eta-send doesn't send it) and
# multicast from the sender's own link-local address on UDP, which is what pairing matches.
set_pass() {
    printf 'interface = ub\nmode = sleep\ndnssd = off\nstate_dir = %s\n' "$D" > "$D/rx.conf"
    rm -f "$D/rx.pid" "$D/rx.ready" "$D/peer" "$D/buffer_ms"
    ip link add name ua type veth peer name ub || exit 1
    unshare -n sh -c '
        echo $$ > "$1/rx.pid"
        while ! ip link show ub >/dev/null 2>&1; do sleep 0.05; done
        ip link set lo up && ip link set ub up
        i=0; while [ $i -lt 100 ] && { ! ip -6 addr show dev ub scope link | grep -q inet6 || ip -6 addr show dev ub tentative | grep -q inet6; }; do sleep 0.1; i=$((i+1)); done
        touch "$1/rx.ready"
        exec $RX --config "$1/rx.conf" --no-alsa --seconds 12 --status-socket "$1/s.sock"
    ' sh "$D" > "$D/rx.out" 2> "$D/rx.err" &
    rxp=$!
    while [ ! -s "$D/rx.pid" ]; do sleep 0.05; done
    ip link set ub netns "$(cat "$D/rx.pid")" && ip link set ua up || exit 1
    wait_ll ua || { fail=1; kill "$rxp"; return; }
    while [ ! -e "$D/rx.ready" ]; do sleep 0.05; done
    $TX --device-id-file "$D/id.tx" --udp --iface ua --format S32_LE --rate 48000 --seconds 8 > "$D/tx.err" 2>&1 &
    txp=$!
    sleep 3
    python3 -c '
import socket, struct, sys
ms = int(sys.argv[1])
tlv = bytes([0x1A, 2]) + struct.pack("<H", ms)
pkt = b"WF" + bytes([1, 0x17]) + struct.pack("<HH", 0x1234, len(tlv)) + tlv
s = socket.socket(socket.AF_INET6, socket.SOCK_DGRAM)
ifi = socket.if_nametoindex("ua")
s.setsockopt(socket.IPPROTO_IPV6, socket.IPV6_MULTICAST_IF, ifi)
# The scope as the 4th element: Python ignores a "%ua" suffix in a 2-tuple (sets scope 0),
# and with scope 0 the packet leaves by the default multicast route, not ua.
s.sendto(pkt, ("ff02::1", 47111, 0, ifi))
' 120
    sleep 2
    wait "$txp"; wait "$rxp"
    rc=0
    grep -q "buffer level 120 ms" "$D/rx.err" || rc=1
    [ "$(cat "$D/buffer_ms" 2>/dev/null)" = 120 ] || rc=1
    echo "SET buffer 120 from the paired sender: $(grep -c 'buffer level 120 ms' "$D/rx.err") change(s), saved: $(cat "$D/buffer_ms" 2>/dev/null || echo none)" > "$D/rx.out"
    report set S32_LE 48000 1500 "$rc"
    ip link del ua 2>/dev/null
}

# Send cycle (SPEC 1.6): 250 us and 4 ms streams verify bit-perfect, and the receiver's arrival
# spacing (p50) follows the chosen cycle.
cycle_pass() {
    ip link add name wa type veth peer name wb && ip link set wa mtu 9000 && ip link set wb mtu 9000 &&
        ip link set wa up && ip link set wb up || exit 1
    printf 'interface = wb\nmode = sleep\ndnssd = off\nstate_dir = %s\n' "$D" > "$D/rx.conf"
    for cyc in 125 250 4000; do
        $RX --config "$D/rx.conf" --no-alsa --verify --seconds $((SECS + 10)) --status-socket "$D/s.sock" \
            > "$D/rx.out" 2> "$D/rx.err" &
        rxp=$!
        sleep 0.3
        $TX --device-id-file "$D/id.tx" --iface wa --format S32_LE --rate 48000 --cycle "$cyc" --seconds "$SECS" > "$D/tx.err" 2>&1
        wait "$rxp"
        rc=$?
        p50=$(sed -n 's/.*arrival us: p50 \([0-9]*\).*/\1/p' "$D/rx.out")
        # within 20% of the cycle (10 us resolution)
        [ -n "$p50" ] && [ "$p50" -ge $((cyc * 8 / 10)) ] && [ "$p50" -le $((cyc * 12 / 10)) ] || rc=1
        grep -q "per $cyc us cycle" "$D/rx.err" || rc=1
        report c$cyc S32_LE 48000 1500 "$rc"
    done
    ip link del wa
}

# The file player: eta-send --player, a test-signal file sent over its status socket as eta-tui
# does (`play files`), decoded by common/eta_decode.c; the receiver checks every sample. The queue
# ends, the stream closes, and the receiver reports. Needs the flac command for the FLAC runs.
player_pass() {
    ip link add name wa type veth peer name wb && ip link set wa mtu 9000 && ip link set wb mtu 9000 &&
        ip link set wa up && ip link set wb up || exit 1
    printf 'interface = wb\nmode = sleep\ndnssd = off\nstate_dir = %s\n' "$D" > "$D/rx.conf"
    for spec in S16:44100:flac S24:96000:flac S32:192000:flac S24:48000:wav S16:44100:aiff; do
        f=${spec%%:*}; rest=${spec#*:}; r=${rest%%:*}; kind=${rest#*:}
        ../tools/eta-mkfile --format "$f" --rate "$r" --seconds 3 --seed 1 --out "$D/t.wav" || exit 1
        case $kind in
            flac) command -v flac >/dev/null || { echo "player: skipped $spec (no flac command)"; continue; }
                  flac -s -f -o "$D/t.$kind" "$D/t.wav" ;;
            aiff) command -v flac >/dev/null || { echo "player: skipped $spec (no flac command)"; continue; }
                  flac -s -f -o "$D/t.flac" "$D/t.wav" && flac -s -f -d --force-aiff-format -o "$D/t.aiff" "$D/t.flac" ;;
        esac
        $RX --config "$D/rx.conf" --no-alsa --verify --seconds 20 --status-socket "$D/s.sock" > "$D/rx.out" 2> "$D/rx.err" &
        rxp=$!
        $TX --device-id-file "$D/id.tx" --iface wa --player --status-socket "$D/tx.sock" > "$D/tx.err" 2>&1 &
        txp=$!
        i=0; while [ ! -S "$D/tx.sock" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i + 1)); done
        sleep 1   # paired and READY
        python3 -c 'import socket, sys
s = socket.socket(socket.AF_UNIX); s.connect(sys.argv[1]); s.sendall(("play files 0\t" + sys.argv[2] + "\n").encode())
r = s.recv(4096).decode(); print(r.strip(), file=sys.stderr); sys.exit(0 if "\"ok\":true" in r else 1)' "$D/tx.sock" "$D/t.$kind" 2>> "$D/tx.err"
        sent=$?
        wait "$rxp"
        rc=$?
        kill "$txp" 2>/dev/null; wait "$txp" 2>/dev/null
        [ "$sent" -eq 0 ] || rc=1
        n=$(sed -n 's/^verify: PASS: \([0-9]*\) frames.*/\1/p' "$D/rx.out")
        [ -n "$n" ] && [ "$n" -ge $((r * 5 / 2)) ] || rc=1   # the whole 3 s file (less the preamble), not just part of it
        report "pl" "$kind$f" "$r" auto "$rc"
        rm -f "$D/tx.sock" "$D/t.wav" "$D/t.flac" "$D/t.aiff"
    done
    ip link del wa
}

# Group sync (revision 1.9, SPEC 10.3, 11.4): one sender plays to two receivers behind a bridge,
# their simulated DACs 100 ppm apart. rx1 leads the clock; rx2 follows with SYNC and single-frame
# slips. tests/group_offset.py compares which test-signal frame each plays at the same instant:
# within 100 us from 5 s to 30 s, with about as many slips as the clocks' difference needs.
group_pass() {
    ip link add name gbr type bridge && ip link set gbr up || exit 1
    for x in wa r1 r2; do
        ip link add name $x type veth peer name ${x}p && ip link set ${x}p master gbr &&
            ip link set ${x}p up && ip link set $x up || exit 1
    done
    for i in 1 2; do
        mkdir -p "$D/g$i"
        ppm=60; [ $i = 2 ] && ppm=-40
        printf 'interface = r%s\nname = rx%s\nmode = sleep\ndnssd = off\nstate_dir = %s\nsim_ppm = %s\n' $i $i "$D/g$i" $ppm > "$D/g$i/rx.conf"
        $RX --config "$D/g$i/rx.conf" --no-alsa --verify --seconds 50 --status-socket "$D/g$i/s.sock" \
            > "$D/g$i/rx.out" 2> "$D/g$i/rx.err" &
        eval "rx$i=\$!"
    done
    sleep 0.3
    $TX --device-id-file "$D/id.g" --iface wa --format S32_LE --rate 48000 --receivers rx1,rx2 --seconds 42 \
        > "$D/tx.err" 2>&1 &
    txp=$!
    python3 ../tests/group_offset.py "$D/g1/s.sock" "$D/g2/s.sock" 48000 100 > "$D/rx.out" 2>&1
    rc=$?
    wait "$txp" || rc=1
    wait "$rx1" || rc=1
    wait "$rx2" || rc=1
    for i in 1 2; do grep -q 'verify: PASS' "$D/g$i/rx.out" || rc=1; done
    grep -q 'sync error' "$D/tx.err" || rc=1   # the sender's own view of the followers
    if [ $rc -ne 0 ]; then cat "$D/g1/rx.err" > "$D/rx.err"; cat "$D/g2/rx.err" "$D/g1/rx.out" "$D/g2/rx.out" >> "$D/rx.err"; fi
    report grp S32_LE 48000 1500 "$rc"
    for x in wa r1 r2; do ip link del $x; done
    ip link del gbr
}

# Several DACs on one receiver (revision 1.10, SPEC 10.1): two simulated DACs 100 ppm apart, the
# first leading. The second is held to it by slips, on the receiver alone; group_offset.py --dacs
# compares which test-signal frame each plays at the same instant: within 100 us from 5 s to 30 s.
dacs_pass() {
    ip link add name wa type veth peer name wb && ip link set wa up && ip link set wb up || exit 1
    mkdir -p "$D/d"
    printf 'interface = wb\nmode = sleep\ndnssd = off\nstate_dir = %s\nsim_ppm = 60 -40\n' "$D/d" > "$D/d/rx.conf"
    $RX --config "$D/d/rx.conf" --no-alsa --verify --seconds 50 --status-socket "$D/d/s.sock" \
        > "$D/d/rx.out" 2> "$D/rx.err" &
    rxp=$!
    sleep 0.3
    $TX --device-id-file "$D/id.d" --iface wa --format S32_LE --rate 48000 --seconds 42 > "$D/tx.err" 2>&1 &
    txp=$!
    python3 ../tests/group_offset.py --dacs "$D/d/s.sock" 48000 100 > "$D/rx.out" 2>&1
    rc=$?
    wait "$txp" || rc=1
    wait "$rxp" || rc=1
    grep -q 'verify: PASS' "$D/d/rx.out" || rc=1
    [ $rc -ne 0 ] && cat "$D/d/rx.out" >> "$D/rx.err"
    report dac S32_LE 48000 1500 "$rc"
    ip link del wa
}

# The receiver ends a stream while it plays (`output` switching DACs, `buffer`: SPEC 1.4, T_IDLE). The sender
# must open a new one within a second, not wait for its next track or format change. `buffer` stands in for
# `output`, which --no-alsa refuses: both end the stream and send CAPS. --seconds counts each stream anew: 4 + 8 s.
reopen_pass() {
    ip link add name wa type veth peer name wb && ip link set wa up && ip link set wb up || exit 1
    printf 'interface = wb\nmode = sleep\ndnssd = off\nstate_dir = %s\n' "$D" > "$D/rx.conf"
    $RX --config "$D/rx.conf" --no-alsa --seconds 22 --status-socket "$D/s.sock" > "$D/rx.out" 2> "$D/rx.err" &
    rxp=$!
    sleep 0.3
    $TX --device-id-file "$D/id.re" --iface wa --format S32_LE --rate 48000 --seconds 8 > "$D/tx.err" 2>&1 &
    txp=$!
    python3 -c 'import json, socket, sys, time
def ask(c):
    s = socket.socket(socket.AF_UNIX); s.connect(sys.argv[1]); s.sendall(c.encode() + b"\n")
    b = b""
    while not b.endswith(b"\n"):
        k = s.recv(65536)
        if not k: break
        b += k
    return json.loads(b)
def gen():
    st = ask("status")
    return st["stream"]["generation"] if st["state"] == "STREAMING" and st.get("stream") else None
time.sleep(4)
g0 = gen()
assert g0 is not None, "not streaming before the change"
assert ask("buffer 100")["ok"]
for _ in range(20):   # within 2 s, a new stream (a new generation)
    time.sleep(0.1)
    g = gen()
    if g is not None and g != g0: print("reopened: generation %d -> %d" % (g0, g)); sys.exit(0)
print("the sender never opened a new stream (generation %s)" % g0); sys.exit(1)' "$D/s.sock" > "$D/rx.out" 2>&1
    rc=$?
    wait "$txp" || rc=1
    wait "$rxp"
    report reo S32_LE 48000 1500 "$rc"
    ip link del wa
}

# Between streams the receiver lets go of the DAC, for other players on the machine: not in the gap
# between two tracks (2 s here), but after 5 s; the next stream opens it again.
idle_pass() {   # idle_pass <hog> <what the log must show>
    ip link add name wa type veth peer name wb && ip link set wa up && ip link set wb up || exit 1
    printf 'interface = wb\nmode = sleep\ndnssd = off\nstate_dir = %s\nhog = %s\n' "$D" "$1" > "$D/rx.conf"
    $RX --config "$D/rx.conf" --no-alsa --seconds 16 --status-socket "$D/s.sock" > "$D/rx.out" 2> "$D/rx.err" &
    rxp=$!
    sleep 0.3
    : > "$D/tx.err"
    rc=0
    for gap in 2 7 0; do
        $TX --device-id-file "$D/id.i" --iface wa --format S32_LE --rate 48000 --seconds 2 >> "$D/tx.err" 2>&1 || rc=1
        sleep "$gap"
    done
    wait "$rxp" || rc=1
    seen=$(sed -n 's/.*eta-rx: stream .*/open/p; s/.*DAC released.*/release/p' "$D/rx.err" | tr '\n' ' ')
    [ "$seen" = "$2 " ] || rc=1
    echo "hog $1: $seen" > "$D/rx.out"
    report idl S32_LE 48000 1500 "$rc"
    ip link del wa
}

# A receiver set up again answers at the same address with a new DEVICE_ID (SPEC 11.1). With the same
# name the sender takes the new ID; another name is another card in the same computer: it switches at once
# and says so (SPEC 11.5).
identity_pass() {
    ip link add name wa type veth peer name wb && ip link set wa up && ip link set wb up || exit 1
    for x in first again other; do
        mkdir -p "$D/$x"
        n=living; [ $x = other ] && n=kitchen
        printf 'interface = wb\nmode = sleep\ndnssd = off\nname = %s\nstate_dir = %s\n' $n "$D/$x" > "$D/$x.conf"
    done
    (   for x in first again other; do
            $RX --config "$D/$x.conf" --no-alsa --seconds 4 --status-socket "$D/s.sock" 2>> "$D/rx.err"
        done ) &
    rxp=$!
    sleep 0.3
    $TX --device-id-file "$D/id.n" --iface wa --player --status-socket "$D/tx.sock" > "$D/tx.err" 2>&1 &
    txp=$!
    sleep 1
    python3 -c 'import json, socket, sys, time
def ask(c):
    s = socket.socket(socket.AF_UNIX); s.connect(sys.argv[1]); s.sendall(c.encode() + b"\n")
    b = b""
    while not b.endswith(b"\n"):
        k = s.recv(65536)
        if not k: break
        b += k
    return json.loads(b)
def until(what, ok, t=6):
    end = time.time() + t
    while time.time() < end:
        st, pr = ask("status"), ([m["id"] for m in ask("peers")["group"]] or [None])[0]
        if ok(st, pr): return pr
        time.sleep(0.05)
    print("identity: FAIL: %s: %s, id %s" % (what, {k: st.get(k) for k in ("state", "receiver", "last_error")}, pr)); sys.exit(1)
ready = lambda st: st["state"] == "READY" and not st.get("last_error")
a = until("not paired", lambda st, pr: ready(st) and pr and len(pr) == 32)
b = until("did not follow the receiver set up again", lambda st, pr: ready(st) and pr and pr != a)
until("did not switch to the other receiver there", lambda st, pr: ready(st) and st["receiver"] == "kitchen" and st.get("switched_from") == "living" and pr not in (a, b))
print("identity: PASS: followed the receiver set up again, and switched to another one at its address")' "$D/tx.sock" > "$D/rx.out" 2>&1
    rc=$?
    kill "$txp"; wait "$txp" 2>/dev/null
    wait "$rxp"
    report ide S32_LE 48000 1500 "$rc"
    rm -f "$D/tx.sock"
    ip link del wa
}

# A SET the receiver refuses changes nothing (SPEC 7.4): `rx pair` with a sender it never heard gets ERROR
# BAD_SETTING, and the sender must keep the same stream playing (no FAULT, no new generation), saying why in
# last_error. Still bit-perfect.
refuse_pass() {
    ip link add name wa type veth peer name wb && ip link set wa up && ip link set wb up || exit 1
    printf 'interface = wb\nmode = sleep\ndnssd = off\nstate_dir = %s\n' "$D" > "$D/rx.conf"
    $RX --config "$D/rx.conf" --no-alsa --verify --seconds 12 --status-socket "$D/s.sock" > "$D/rx.out" 2> "$D/rx.err" &
    rxp=$!
    sleep 0.3
    $TX --device-id-file "$D/id.rf" --iface wa --format S32_LE --rate 48000 --seconds 8 \
        --status-socket "$D/tx.sock" > "$D/tx.err" 2>&1 &
    txp=$!
    python3 -c 'import json, socket, sys, time
def ask(c):
    s = socket.socket(socket.AF_UNIX); s.connect(sys.argv[1]); s.sendall(c.encode() + b"\n")
    b = b""
    while not b.endswith(b"\n"):
        k = s.recv(65536)
        if not k: break
        b += k
    return json.loads(b)
time.sleep(3)
st = ask("status")
assert st["state"] == "STREAMING", "not streaming before the SET: %s" % st["state"]
g0 = st["generation"]
assert ask("rx pair " + "0" * 32)["ok"]
refused = False
for _ in range(20):   # 2 s: the same stream all along
    time.sleep(0.1)
    st = ask("status")
    if st["state"] != "STREAMING" or st["generation"] != g0:
        print("the refused SET stopped the stream: %s, generation %d -> %d" % (st["state"], g0, st["generation"])); sys.exit(1)
    refused = refused or "refused" in (st.get("last_error") or "")
if not refused: print("no BAD_SETTING reported in last_error"); sys.exit(1)
print("refused SET: stream %d played on" % g0)' "$D/tx.sock" > "$D/tx.out" 2>&1
    rc=$?
    wait "$txp" || rc=1
    wait "$rxp" || rc=1
    grep -q 'verify: PASS' "$D/rx.out" || rc=1
    cat "$D/tx.out" >> "$D/rx.out"
    report ref S32_LE 48000 1500 "$rc"
    rm -f "$D/tx.sock"
    ip link del wa
}

# The sound device (tests/stub_drv.c) sits at a rate no DAC takes, with nothing playing to it, as
# Windows' may after ETA is installed: a file sent to the player must play all the same, every
# sample checked. Then an app plays at that rate (nothing to send), and at 48 kHz (sent).
rate_pass() {
    ip link add name wa type veth peer name wb && ip link set wa mtu 9000 && ip link set wb mtu 9000 &&
        ip link set wa up && ip link set wb up || exit 1
    make -s eta-send/eta-send-stub || exit 1
    printf 'interface = wb\nmode = sleep\ndnssd = off\nstate_dir = %s\n' "$D" > "$D/rx.conf"
    ../tools/eta-mkfile --format S16 --rate 44100 --seconds 3 --seed 1 --out "$D/t.wav" || exit 1
    echo "12345 0" > "$D/dev"
    $RX --config "$D/rx.conf" --no-alsa --verify --seconds 12 --status-socket "$D/s.sock" > "$D/rx.out" 2> "$D/rx.err" &
    rxp=$!
    STUB_DRV="$D/dev" $TX-stub --device-id-file "$D/id.tx" --iface wa --driver --status-socket "$D/tx.sock" > "$D/tx.err" 2>&1 &
    txp=$!
    i=0; while [ ! -S "$D/tx.sock" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i + 1)); done
    sleep 1   # paired and READY
    ask() { python3 -c 'import socket, sys
s = socket.socket(socket.AF_UNIX); s.connect(sys.argv[1]); s.sendall((sys.argv[2] + "\n").encode()); print(s.recv(65536).decode().strip())' "$D/tx.sock" "$1"; }
    ask "$(printf 'play files 0\t%s' "$D/t.wav")" >> "$D/tx.err"
    wait "$rxp"
    rc=$?
    n=$(sed -n 's/^verify: PASS: \([0-9]*\) frames.*/\1/p' "$D/rx.out")
    [ -n "$n" ] && [ "$n" -ge $((44100 * 5 / 2)) ] || rc=1
    $RX --config "$D/rx.conf" --no-alsa --seconds 10 --status-socket "$D/s.sock" > /dev/null 2>> "$D/rx.err" &
    rxp=$!
    sleep 3
    echo "12345 1" > "$D/dev"; sleep 1.5
    ask status | grep -q '"state":"READY"' || { rc=1; echo "device at 12,345 Hz: not READY"; } >> "$D/rx.out"
    echo "48000 1" > "$D/dev"; sleep 1.5
    ask status | grep -q '"state":"STREAMING"' || { rc=1; echo "device at 48 kHz: not STREAMING"; } >> "$D/rx.out"
    kill "$txp" "$rxp" 2>/dev/null; wait "$txp" "$rxp" 2>/dev/null
    report rat S16_LE 44100 9000 "$rc"
    rm -f "$D/tx.sock"
    ip link del wa
}

# SPEC 11.8: eta-send's player plays to one receiver; a second one is turned on and joins, without a break at the first.
# Once with the same buffer, once asking for a larger one, which grows it at once.
join_pass() {
    for buf in 50 200; do
        ip link add name gbr type bridge && ip link set gbr up || exit 1
        for x in wa r1 r2; do
            ip link add name $x type veth peer name ${x}p && ip link set ${x}p master gbr &&
                ip link set ${x}p up && ip link set $x up || exit 1
        done
        J="$D/join$buf"
        for i in 1 2; do
            mkdir -p "$J/$i"
            ppm=60; b=50; [ $i = 2 ] && ppm=-40 && b=$buf
            printf 'interface = r%s\nname = rx%s\nmode = sleep\ndnssd = off\nstate_dir = %s\nsim_ppm = %s\nbuffer_ms = %s\n' $i $i "$J/$i" $ppm $b > "$J/$i/rx.conf"
        done
        ../tools/eta-mkfile --format S32 --rate 48000 --seconds 40 --seed 1 --out "$J/t.wav" || exit 1
        $RX --config "$J/1/rx.conf" --no-alsa --verify --seconds 28 --status-socket "$J/1/s.sock" > "$J/1/rx.out" 2> "$J/1/rx.err" &
        rx1=$!
        sleep 0.3
        XDG_STATE_HOME="$J" $TX --device-id-file "$J/id" --iface wa --player --status-socket "$J/tx.sock" > "$D/tx.err" 2>&1 &
        txp=$!
        sleep 1.5   # paired and READY
        python3 -c 'import socket, sys
s = socket.socket(socket.AF_UNIX); s.connect(sys.argv[1]); s.sendall(("play files 0\t" + sys.argv[2] + "\n").encode()); s.recv(4096)' "$J/tx.sock" "$J/t.wav"
        sleep 3
        $RX --config "$J/2/rx.conf" --no-alsa --seconds 22 --status-socket "$J/2/s.sock" > "$J/2/rx.out" 2> "$J/2/rx.err" &
        rx2=$!
        python3 ../tests/join_offset.py "$J/1/s.sock" "$J/2/s.sock" "$D/tx.err" 18 > "$D/rx.out" 2>&1
        rc=$?
        kill "$txp" 2>/dev/null; wait "$txp" "$rx1" "$rx2" 2>/dev/null
        grep -q 'rx2 joined' "$D/tx.err" || rc=1
        [ "$(grep -c ': stream ' "$J/1/rx.err")" -eq 1 ] || rc=1   # the first one's stream was never opened again
        [ $buf = 200 ] || grep -q 'verify: PASS' "$J/1/rx.out" || rc=1   # and it got every frame (a larger buffer is silence in between)
        cat "$J/1/rx.err" "$J/2/rx.err" "$J/1/rx.out" > "$D/rx.err"
        report "jn$buf" S32_LE 48000 1500 "$rc"
        for x in wa r1 r2; do ip link del $x; done
        ip link del gbr
    done
}

for b in ${BINDINGS:-raw udp multi pair move buffer set cycle player group join dacs reopen idle identity rate refuse auto}; do
    before=$runs
    case $b in
        raw) raw_pass ;;
        udp) udp_pass ;;
        multi) multi_pass ;;
        pair) pair_pass ;;
        move) move_pass ;;
        buffer) buffer_pass ;;
        set) set_pass ;;
        cycle) cycle_pass ;;
        player) player_pass ;;
        group) group_pass ;;
        join) join_pass ;;
        dacs) dacs_pass ;;
        reopen) reopen_pass ;;
        idle) idle_pass off "open open release open"; idle_pass on "open open open" ;;
        identity) identity_pass ;;
        rate) rate_pass ;;
        refuse) refuse_pass ;;
        auto) auto_pass ;;
    esac
    [ "$runs" -gt "$before" ] || { echo "$b: nothing was run"; fail=1; }
done
[ "$fail" -eq 0 ] && echo "all runs bit-perfect" || echo "FAILED"
exit "$fail"
