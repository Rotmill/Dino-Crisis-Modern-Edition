#!/bin/bash
# a tool of the package's compiler (Windows programs) for configure and make under WSL: build.sh makes links named cc, ar and ranlib to this file; paths must be relative or on /mnt/<disk>
B=${DCME_LLVM:?set by build.sh}
a=(); for x in "$@"; do case "$x" in /mnt/?/*) x="${x:5:1}:/${x:7}";; -I/mnt/?/*) x="-I${x:7:1}:/${x:9}";; -L/mnt/?/*) x="-L${x:7:1}:/${x:9}";; esac; a+=("$x"); done
case "$(basename "$0")" in cc) exec "$B/x86_64-w64-mingw32-clang.exe" "${a[@]}";; *) exec "$B/llvm-$(basename "$0").exe" "${a[@]}";; esac
