---
title: CATM sample
tags: [demo, markdown]
---

# CATM Element Sample

Plain paragraph with **bold**, *italic*, ***both***, ~~strike~~, `inline code`, a [link](https://example.com/docs) and a
bare URL https://example.com/path. Wikilink: [[KB/Topic|Topic Label]]. Image: ![diagram](a.png).
Hard break here  
second line after break.

## Headings

### Third level

#### Fourth level

##### Fifth level

## 1. Findings

- Finding one
- Finding two with a long line that must wrap when the terminal is narrow enough to need it, to prove hanging indents.
  - Nested bullet
    - Deeper bullet
1. First ordered
2. Second ordered
- [ ] Open task
- [x] Done task

## Open Questions

> Plain quote line one
> continues here
>> nested quote

> [!NOTE] Custom title
> Note body text.

> [!WARNING]
> Careful with this.

> [!TIP]
> A tip.

> [!IMPORTANT]
> Important.

> [!CAUTION]
> Dangerous.

> [!UNKNOWN]
> Stays a plain quote.

## Risks and Mitigations

| Risk | Impact | Mitigation |
|:-----|:------:|-----------:|
| Parser gaps | Low | Golden tests |
| 日本語 wide text | Medium | Width-aware layout 🚀 |

## Decision

Use C++17 with no third-party dependencies.

## Implementation Plan

```csharp
// comment
public class UserService : IService
{
    public async Task<string> GetAsync(int id) => $"user {id}"; /* block */
}
```

```json
{ "name": "catm", "count": 3, "ok": true, "none": null }
```

```sql
SELECT Id, Name FROM Users WHERE Active = 1 -- active only
```

```yaml
# config
key: value
list:
  - item: 1
```

```powershell
Get-ChildItem -Path $env:TEMP | Where-Object { $_.Length -gt 10 } # big files
```

```bash
if [ -f "$FILE" ]; then echo "found $FILE"; fi
```

```ts
const x: number = 42; // answer
```

```cpp
#include <vector>
int main() { return 0; }
```

```diff
@@ -1,2 +1,2 @@
-old
+new
```

```text
Unknown language stays plain
```

---

## Out of Scope

- Interactive pager
- Dimmed body text

## Next section

Back to normal.
