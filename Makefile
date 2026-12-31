CFLAGS ?= -g -O2
OPTIONS = -std=gnu11 -Wall -Wextra -Wformat-security -fstack-protector-strong -pthread
OBJETS = src/webteld.o src/datathread.o src/navwebtel.o src/journal.o

webteld: $(OBJETS)
	$(CC) $(OPTIONS) $(CFLAGS) $(LDFLAGS) -o $@ $(OBJETS) -lssh

src/%.o: src/%.c $(wildcard src/*.h)
	$(CC) $(OPTIONS) $(CFLAGS) -c $< -o $@

test: webteld
	bash tests/test.sh

clean:
	rm -f src/*.o webteld core *.csv

.PHONY: test clean
