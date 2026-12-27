#!/bin/sh
# Runs the PC checks. Needs gcc, for example in WSL.
cd "$(dirname "$0")" || exit 1
out=$(mktemp -d)
for name in position rules haptics; do
	gcc -Wall -Wextra -fsanitize=address,undefined -I../include -I../src \
		"${name}_test.c" "../src/$name.c" -lm -o "$out/$name" || exit 1
	printf "%s: " "$name"
	"$out/$name" || exit 1
done
rm -r "$out"
