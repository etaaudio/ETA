# The receiver (eta-receiver), the sender (eta-sender) and the test tools, from the folders in this repository.
# Run from linux/: make, make test, sudo make install. CC, CFLAGS, WERROR= and DESTDIR reach all of them.
CC      ?= cc
CFLAGS  ?= -O2 -g
WERROR  ?= -Werror   # distribution builds: make WERROR= (newer compilers add warnings)
RX      := ../eta-receiver/linux
TX      := ../eta-sender/linux
PROTO   := ../eta-sender/eta-protocol

all: parts ../tools/eta-mkfile
	$(MAKE) -C $(RX) all
	$(MAKE) -C $(TX) all

# Stops with the reason when a part is missing or the two carry different protocol versions.
parts:
	sh ../packaging/check-parts.sh

eta-rx/eta-rx eta-hwstamp: parts
	$(MAKE) -C $(RX) $@

eta-send/eta-send eta-send/eta-send-stub eta-send-mac: parts
	$(MAKE) -C $(TX) $@

../tools/eta-mkfile: parts $(PROTO)/tools/eta-mkfile.c $(wildcard $(PROTO)/common/*.[ch])
	$(CC) $(CFLAGS) -std=c11 -Wall -Wextra $(WERROR) -D_GNU_SOURCE -I$(PROTO)/common $(PROTO)/tools/eta-mkfile.c \
	    $(PROTO)/common/eta_testsignal.c $(PROTO)/common/eta_proto.c -o $@ -lm

test:
	sh ../tests/run.sh

# The sender first: the receiver's install ends by starting the service, if it ran before.
install: parts
	$(MAKE) -C $(TX) install
	$(MAKE) -C $(RX) install

clean:
	$(MAKE) -C $(RX) clean
	$(MAKE) -C $(TX) clean
	rm -f ../tools/eta-mkfile

.PHONY: all parts eta-rx/eta-rx eta-hwstamp eta-send/eta-send eta-send/eta-send-stub eta-send-mac test install clean
