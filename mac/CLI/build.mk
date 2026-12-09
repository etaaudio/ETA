# eta command (design item 49). Included by mac/Makefile.
cli: $(OUT)/eta

$(OUT)/eta: CLI/eta_main.c Shared/eta_xpc.h
	@mkdir -p $(OUT)
	$(CC) $(CFLAGS) CLI/eta_main.c -o $@
	codesign -s - -f $@
