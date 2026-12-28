#!/bin/sh
# Runs the PC checks. Needs gcc, for example in WSL.
cd "$(dirname "$0")" || exit 1
out=$(mktemp)
result=0
for name in session halves; do
	printf '%s: ' "$name"
	gcc -Wall -Wextra -fsanitize=address,undefined -I../src -I../../trackpad/include \
		${name}_test.c ../src/halves.c ../src/session.c ../src/report.c -o "$out" &&
		"$out" || result=1
done
rm "$out"
exit $result
