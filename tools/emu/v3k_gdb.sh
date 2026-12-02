#!/bin/bash
# Vita3K (Debug build, symbols) under gdb: host backtrace, then the guest's registers and 128 stack words on a crash
exec gdb -q -batch -ex "handle SIGSEGV nostop noprint pass" -ex "handle SIGBUS nostop noprint pass" -ex "handle SIGPIPE nostop noprint pass" -ex run -ex "bt 20" \
  -ex 'frame function call_import' -ex 'call (void)v3k_dump_cpu(&cpu, 128)' \
  --args "${V3K_DEBUG:?set V3K_DEBUG to a Debug build of Vita3K}" "$@"
