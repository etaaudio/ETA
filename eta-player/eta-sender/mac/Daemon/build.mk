# etad (design items 38-46). Included by mac/Makefile.
UPDATE_SRC := $(COMMON)/eta_update.c $(addprefix ../eta-protocol/third_party/,monocypher/monocypher.c monocypher/monocypher-ed25519.c sha-2/sha-256.c)
ETAD_SRC := $(wildcard Daemon/*.c) \
            $(COMMON)/eta_proto.c $(COMMON)/eta_timeline.c $(COMMON)/eta_clock.c $(COMMON)/eta_format.c \
            $(COMMON)/eta_histo.c $(COMMON)/eta_conf.c $(COMMON)/eta_testsignal.c \
            $(COMMON)/eta_decode.c $(COMMON)/eta_flac.c $(UPDATE_SRC)
UPDATE_INC := -I../eta-protocol/third_party/monocypher -I../eta-protocol/third_party/sha-2

daemon: $(OUT)/etad

$(OUT)/etad: $(ETAD_SRC) Daemon/etad.h Daemon/update.h Daemon/etad_log.h ../linux/eta-send/switch.h ../linux/eta-send/eta_up.h $(wildcard Daemon/wma/*) Shared/eta_shm.h Shared/eta_xpc.h $(wildcard $(COMMON)/*.h)
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -IDaemon $(UPDATE_INC) $(ETAD_SRC) -framework CoreFoundation -framework SystemConfiguration -framework AudioToolbox -o $@
	codesign -s - -f $@

# etad tests (tests/test_etad_*.c), under ASan/UBSan. No root needed.
test-etad:
	@mkdir -p $(OUT)
	$(CC) -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -fno-sanitize-recover=all ../tests/test_etad_log.c -o $(OUT)/test_etad_log
	$(OUT)/test_etad_log
	$(CC) -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -fno-sanitize-recover=all -I$(COMMON) -IShared -IDaemon \
	    ../tests/test_etad_sender.c Daemon/sender.c Daemon/caps.c $(COMMON)/eta_proto.c $(COMMON)/eta_timeline.c \
	    $(COMMON)/eta_format.c $(COMMON)/eta_histo.c -o $(OUT)/test_etad_sender
	$(OUT)/test_etad_sender
	@mkdir -p $(OUT)
	$(CC) -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -fno-sanitize-recover=all -I$(COMMON) -IShared -IDaemon \
	    ../tests/test_etad_group.c Daemon/sender.c Daemon/caps.c $(COMMON)/eta_proto.c $(COMMON)/eta_timeline.c \
	    $(COMMON)/eta_format.c $(COMMON)/eta_histo.c -o $(OUT)/test_etad_group
	$(OUT)/test_etad_group
	$(CC) -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -fno-sanitize-recover=all -I$(COMMON) -IShared -IDaemon \
	    ../tests/test_etad_ifaces.c Daemon/transport_bpf.c Daemon/json.c Daemon/dnssd.c \
	    -framework CoreFoundation -framework SystemConfiguration -o $(OUT)/test_etad_ifaces
	$(OUT)/test_etad_ifaces
	$(CC) -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -fno-sanitize-recover=all -I$(COMMON) -IShared -IDaemon \
	    ../tests/test_etad_peers.c Daemon/peers.c Daemon/json.c $(COMMON)/eta_proto.c -o $(OUT)/test_etad_peers
	$(OUT)/test_etad_peers
	$(CC) -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -fno-sanitize-recover=all -I$(COMMON) -IShared -IDaemon \
	    ../tests/test_etad_pairing.c Daemon/pairing.c -o $(OUT)/test_etad_pairing
	$(OUT)/test_etad_pairing
	$(CC) -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -fno-sanitize-recover=all -I$(COMMON) -IShared -IDaemon $(UPDATE_INC) \
	    ../tests/test_switch_mac.c Daemon/ahead.c Daemon/update.c $(UPDATE_SRC) Daemon/pairing.c Daemon/peers.c Daemon/json.c Daemon/caps.c $(COMMON)/eta_proto.c $(COMMON)/eta_timeline.c \
	    $(COMMON)/eta_clock.c $(COMMON)/eta_format.c $(COMMON)/eta_histo.c $(COMMON)/eta_conf.c \
	    -framework CoreFoundation -framework SystemConfiguration -o $(OUT)/test_switch_mac
	$(OUT)/test_switch_mac
	$(CC) -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -fno-sanitize-recover=all -I$(COMMON) -IShared -IDaemon $(UPDATE_INC) \
	    ../tests/test_update_mac.c Daemon/ahead.c Daemon/update.c Daemon/pairing.c Daemon/peers.c Daemon/json.c Daemon/caps.c $(COMMON)/eta_proto.c $(COMMON)/eta_timeline.c \
	    $(COMMON)/eta_clock.c $(COMMON)/eta_format.c $(COMMON)/eta_histo.c $(COMMON)/eta_conf.c $(UPDATE_SRC) \
	    -framework CoreFoundation -framework SystemConfiguration -o $(OUT)/test_update_mac
	$(OUT)/test_update_mac
	$(CC) -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -fno-sanitize-recover=all -I$(COMMON) -IShared -IDaemon \
	    ../tests/test_etad_dnssd.c Daemon/dnssd.c -o $(OUT)/test_etad_dnssd
	$(OUT)/test_etad_dnssd
	$(CC) -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -fno-sanitize-recover=all -I$(COMMON) -IShared -IDaemon \
	    ../tests/test_etad_decode.c Daemon/decode.c $(COMMON)/eta_decode.c $(COMMON)/eta_flac.c $(COMMON)/eta_testsignal.c $(COMMON)/eta_proto.c \
	    -framework AudioToolbox -framework CoreFoundation -o $(OUT)/test_etad_decode
	$(CC) -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -fno-sanitize-recover=all -I$(COMMON) -IShared -IDaemon \
	    ../tests/test_play_pause.c Daemon/sender.c Daemon/ahead.c Daemon/caps.c Daemon/decode.c $(COMMON)/eta_proto.c $(COMMON)/eta_timeline.c $(COMMON)/eta_format.c \
	    $(COMMON)/eta_histo.c $(COMMON)/eta_decode.c $(COMMON)/eta_flac.c $(COMMON)/eta_testsignal.c \
	    -framework AudioToolbox -framework CoreFoundation -o $(OUT)/test_play_pause
	$(CC) -std=c11 -Wall -Wextra -Werror -O2 -D_DARWIN_C_SOURCE ../tests/again.c -o $(OUT)/again
	$(OUT)/again $(OUT)/test_play_pause
	$(CC) -std=c11 -Wall -Wextra -Werror -O2 -I$(COMMON) -IShared -IDaemon -I../linux/eta-send ../tests/test_notes_mac.c \
	    $(addprefix Daemon/,control.c sender.c ahead.c source_test.c decode.c caps.c json.c pairing.c peers.c update.c) $(UPDATE_SRC) $(UPDATE_INC) \
	    $(addprefix $(COMMON)/,eta_proto.c eta_timeline.c eta_clock.c eta_format.c eta_histo.c eta_conf.c eta_testsignal.c eta_decode.c eta_flac.c) \
	    -framework AudioToolbox -framework CoreFoundation -framework SystemConfiguration -o $(OUT)/test_notes_mac
	$(OUT)/again $(OUT)/test_notes_mac   # real time, and a very busy Mac can spoil a fade
	$(CC) -std=c11 -Wall -Wextra -Werror -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all -I$(COMMON) -IShared -IDaemon -I../linux/eta-send "-DPIECE=((size_t)16384)" "-DROOM=(mem_room()*0)" -DGIVE_UP=300 ../tests/test_ahead_mac.c \
	    $(addprefix Daemon/,control.c sender.c ahead.c source_test.c decode.c caps.c json.c pairing.c peers.c update.c) $(UPDATE_SRC) $(UPDATE_INC) \
	    $(addprefix $(COMMON)/,eta_proto.c eta_timeline.c eta_clock.c eta_format.c eta_histo.c eta_conf.c eta_testsignal.c eta_decode.c eta_flac.c) \
	    -framework AudioToolbox -framework CoreFoundation -framework SystemConfiguration -o $(OUT)/test_ahead_mac
	$(OUT)/test_ahead_mac
	$(CC) -std=c11 -Wall -Wextra -Werror -O2 -I$(COMMON) ../eta-protocol/tools/eta-mkfile.c $(COMMON)/eta_testsignal.c $(COMMON)/eta_proto.c -o $(OUT)/eta-mkfile
	ETA_MKFILE=$(OUT)/eta-mkfile $(OUT)/test_etad_decode

.PHONY: test-etad
