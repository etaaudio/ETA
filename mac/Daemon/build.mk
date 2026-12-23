# etad (design items 38-46). Included by mac/Makefile.
ETAD_SRC := $(wildcard Daemon/*.c) \
            $(COMMON)/eta_proto.c $(COMMON)/eta_timeline.c $(COMMON)/eta_clock.c $(COMMON)/eta_format.c \
            $(COMMON)/eta_histo.c $(COMMON)/eta_conf.c $(COMMON)/eta_testsignal.c \
            $(COMMON)/eta_decode.c $(COMMON)/eta_flac.c

daemon: $(OUT)/etad

$(OUT)/etad: $(ETAD_SRC) Daemon/etad.h Shared/eta_shm.h Shared/eta_xpc.h $(wildcard $(COMMON)/*.h)
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) -IDaemon $(ETAD_SRC) -framework CoreFoundation -framework SystemConfiguration -framework AudioToolbox -o $@
	codesign -s - -f $@

# etad tests (tests/test_etad_*.c), under ASan/UBSan. No root needed.
test-etad:
	@mkdir -p $(OUT)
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
	$(CC) -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -fno-sanitize-recover=all -I$(COMMON) -IShared -IDaemon \
	    ../tests/test_etad_dnssd.c Daemon/dnssd.c -o $(OUT)/test_etad_dnssd
	$(OUT)/test_etad_dnssd
	$(CC) -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -fno-sanitize-recover=all -I$(COMMON) -IShared -IDaemon \
	    ../tests/test_etad_decode.c Daemon/decode.c $(COMMON)/eta_decode.c $(COMMON)/eta_flac.c $(COMMON)/eta_testsignal.c $(COMMON)/eta_proto.c \
	    -framework AudioToolbox -framework CoreFoundation -o $(OUT)/test_etad_decode
	$(CC) -std=c11 -Wall -Wextra -Werror -O2 -I$(COMMON) ../tools/eta-mkfile.c $(COMMON)/eta_testsignal.c $(COMMON)/eta_proto.c -o $(OUT)/eta-mkfile
	ETA_MKFILE=$(OUT)/eta-mkfile $(OUT)/test_etad_decode

.PHONY: test-etad
