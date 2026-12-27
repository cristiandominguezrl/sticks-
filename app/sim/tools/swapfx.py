# Replace an effect's V1 entry in effects.js with a V2 one: { id, name[, group], fn: V2.<name> }.
import sys, re
path, fid, v2name = sys.argv[1], sys.argv[2], sys.argv[3]
s = open(path).read()
start = s.index("    id: '%s'," % fid)
# the entry starts at the '{' line before
ob = s.rindex('  {', 0, start)
# find the matching closing '},' of this entry: scan braces from ob
depth = 0; k = ob
while True:
    ch = s[k]
    if ch == '{': depth += 1
    elif ch == '}':
        depth -= 1
        if depth == 0: break
    k += 1
end = k + 1
if s[end] == ',': end += 1
entry = s[ob:end]
head = re.search(r"id: '[^']+', name: '[^']+'(, group: '[^']+')?", entry).group(0)
comment = ''
m = re.match(r"\s*\{\s*\n(\s*//[^\n]*\n)", entry)
new = "  { %s, fn: V2.%s }," % (head, v2name)
s = s[:ob] + new + s[end:]
open(path, 'w').write(s)
print('swapped', fid, '->', new)
