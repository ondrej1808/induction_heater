#!/bin/sh
# Run cppcheck + MISRA C:2012 addon over src/*.c; raw output -> tools/misra_raw.txt
# usage: tools/misra_check.sh <path to misra.py>
ADDON="$1"
"/c/Program Files/Cppcheck/cppcheck.exe" --project=build_new/compile_commands.json \
  --file-filter='*src/*.c' -D__GNUC__=13 -D__GNUC_MINOR__=2 -D__ARM_ARCH_6M__=1 \
  --addon="$ADDON" --addon-python=python --enable=warning,style,performance,portability \
  --inline-suppr -j 4 --template='{file}:{line}:{severity}:{id}:{message}' \
  --output-file=tools/misra_raw.txt >/dev/null 2>&1
grep '^src' tools/misra_raw.txt | awk -F: '{print $4}' | sort | uniq -c | sort -rn
