#!/bin/sh
# Linux sender device (ETA loopback card): aplay -> snd-aloop -> eta-send --driver -> eta-rx --verify.
# Run on Linux as a user with sudo, from the repo root, after make -C linux all.
set -u
D=$(mktemp -d)
sudo modprobe snd-aloop id=ETA pcm_substreams=1 index=7 2>/dev/null
./tools/eta-mkfile --format S24 --rate 96000 --seconds 12 --out "$D/t.wav" >/dev/null
python3 -c "import wave,sys; w=wave.open(sys.argv[1],'wb'); w.setnchannels(2); w.setsampwidth(3); w.setframerate(96000); w.writeframes(bytes(96000*6*3))" "$D/s.wav"
sudo ip link add name wa type veth peer name wb && sudo ip link set wa up && sudo ip link set wb up || exit 1
printf 'interface = wb\nmode = sleep\ndnssd = off\nstate_dir = %s\n' "$D" > "$D/rx.conf"
sudo ./eta-receiver/linux/eta-rx/eta-rx --config "$D/rx.conf" --no-alsa --verify --seconds 22 --status-socket "$D/s.sock" > "$D/rx.out" 2> "$D/rx.err" &
rx=$!
sleep 0.5
sudo timeout 25 ./eta-sender/linux/eta-send/eta-send --device-id-file "$D/id.tx" --iface wa --driver --seconds 18 > "$D/tx.err" 2>&1 &
sleep 1
aplay -q -D hw:ETA,0,0 "$D/s.wav" "$D/t.wav"   # 3 s lead-in: the preamble must play after the stream opens
wait $rx
grep -E "driver:" "$D/tx.err" | tail -2
cat "$D/rx.out"
sudo ip link del wa
# Bit-exact up to the file's end, give or take the last 30 ms: when the player closes the
# device, the tail still queued in the capture comes through as silence (ponytail: known).
# After the file, the receiver keeps expecting test signal, so silence there counts as mismatches.
first=$(sed -n 's/.*first mismatch at signal frame \([0-9]*\).*/\1/p' "$D/rx.out")
grep -q " 0 frames missing, 0 gaps, 0 underruns" "$D/rx.out" && [ -n "$first" ] && [ "$first" -ge $((1152000 - 2880)) ] &&
    echo "PASS: bit-exact through frame $first of 1152000"
