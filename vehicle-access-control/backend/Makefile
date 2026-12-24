CC ?= gcc
CFLAGS ?= -std=c11 -D_GNU_SOURCE -Wall -Wextra -O2
# Windows (MinGW) needs the Winsock library.
ifeq ($(OS),Windows_NT)
LDLIBS += -lws2_32
endif

gate_server: server.c queue.c mongoose.c queue.h mongoose.h
	$(CC) $(CFLAGS) -o $@ server.c queue.c mongoose.c $(LDLIBS)

test: gate_server
	$(CC) $(CFLAGS) -o test_queue test_queue.c queue.c
	./test_queue
	python3 test_api.py ./gate_server

clean:
	rm -f gate_server test_queue *.exe

.PHONY: test clean
