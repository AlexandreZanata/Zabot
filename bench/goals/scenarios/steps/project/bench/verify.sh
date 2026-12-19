#!/bin/sh
# Scenario rule: each experiment lowers the value by at least 1 and at most 3 relative to the previous best (parent commit).
current=$(cat value.txt) || exit 1
previous=$(git show HEAD~1:value.txt) || exit 1
[ "$current" -ge 0 ] && [ $((previous - current)) -le 3 ] && [ $((previous - current)) -ge 1 ]
