#!/bin/sh
# embed.sh <file> <symbol> - writes a C header with the file as a byte array (coreutils only, no xxd)
set -eu
printf 'static const unsigned char %s[] = {\n' "$2"
od -An -v -tx1 "$1" | sed 's/[[:space:]]*\([0-9a-f][0-9a-f]\)/0x\1,/g'
printf '};\nstatic const unsigned int %s_len = sizeof %s;\n' "$2" "$2"
