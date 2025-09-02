# Makefile – build & test the two-process Reverse-Polish Calculator

CC      := gcc
CFLAGS  := -Wall -Wextra -g
EXE     := frpc
LIBS    := commlib.a -lm          # commlib.a supplied by instructor

all: $(EXE)

$(EXE): frpc.c commlib.a
	$(CC) $(CFLAGS) -o $(EXE) frpc.c $(LIBS)

# --- run 50-line batch of expressions and write results
tests: $(EXE)
	@mkdir -p testcases
	./$(EXE) -i testcases/expressions.txt -o testcases/results.txt
	@echo "Tests finished.  See testcases/results.txt"

# Extra-credit target: launches interactive calculator
run: $(EXE)
	./$(EXE)

format:
	clang-format -i frpc.c

clean:
	rm -f $(EXE) testcases/results.txt
