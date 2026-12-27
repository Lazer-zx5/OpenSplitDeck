#!/bin/sh
# Runs the PC checks. Needs gcc, for example in WSL.
cd "$(dirname "$0")" || exit 1
out=$(mktemp)
gcc -Wall -Wextra -fsanitize=address,undefined -I../src -I../../trackpad/include \
	session_test.c ../src/session.c ../src/report.c -o "$out" && "$out"
result=$?
rm "$out"
exit $result
