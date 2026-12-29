# EAI-Min memory lite API (`eai_min/memory_lite.h`)

Memory lite is a small key-value store of strings with a fixed size, kept entirely inside a caller-owned `eai_mem_lite_t` struct, with no heap allocation. It holds up to 128 entries, each with a key of at most 63 bytes and a value of at most 511 bytes. Each entry can be marked *persistent*. Persistent entries are written to a plain-text `key=value` file by `eai_mem_lite_save()` and read back by `eai_mem_lite_load()`. When the store is full, adding a new key evicts the non-persistent entry with the oldest write time. The EAI-Min agent uses it to keep the `"last_context"` key between runs. Lookups are linear scans. There is no locking, so it is not thread-safe as observed.

## Source files

- `min/include/eai_min/memory_lite.h`: constants, types, functions
- `min/src/memory_lite.c`: implementation
- `tests/test_min.c`: `test_memory_lite`, `test_memory_lite_long_key`

## Constants and bounds

| Macro | Value | Meaning |
|---|---|---|
| `EAI_MEM_MAX_ENTRIES` | `128` | Maximum number of entries |
| `EAI_MEM_KEY_MAX` | `64` | Key buffer size. Keys must have `strlen(key) < 64`, or they are **refused**. |
| `EAI_MEM_VALUE_MAX` | `512` | Value buffer size. Longer values are **silently cut** to 511 bytes. |

`sizeof(eai_mem_lite_t)` is 75,792 bytes (about 74 KiB) with 64-bit MinGW gcc: 128 entries of 592 bytes each, plus `count` and the path pointer. Declare it `static` or global, not on a small task stack. `test_memory_lite_long_key` in `tests/test_min.c` also declares it `static`.

## Types

```c
typedef struct {
    char     key[EAI_MEM_KEY_MAX];
    char     value[EAI_MEM_VALUE_MAX];
    uint64_t timestamp;
    bool     persistent;
} eai_mem_entry_t;

typedef struct {
    eai_mem_entry_t entries[EAI_MEM_MAX_ENTRIES];
    int             count;
    const char     *storage_path;  /* for persistent entries */
} eai_mem_lite_t;
```

- `timestamp` is `time(NULL)` (seconds) at the time of the last `set` of that key. Reading a key does not update it.
- `storage_path` is **borrowed**. The string is not copied and must stay valid while save/load may be called. NULL means there is no file, and save/load then return `EAI_ERR_INVALID`.
- Entries are stored packed in `entries[0..count-1]` in insertion order. Delete and eviction move later entries down by one with `memmove`.

## Functions

```c
eai_status_t eai_mem_lite_init(eai_mem_lite_t *mem, const char *storage_path);
eai_status_t eai_mem_lite_set(eai_mem_lite_t *mem, const char *key, const char *value, bool persistent);
const char  *eai_mem_lite_get(const eai_mem_lite_t *mem, const char *key);
eai_status_t eai_mem_lite_delete(eai_mem_lite_t *mem, const char *key);
eai_status_t eai_mem_lite_save(const eai_mem_lite_t *mem);
eai_status_t eai_mem_lite_load(eai_mem_lite_t *mem);
void         eai_mem_lite_clear(eai_mem_lite_t *mem);
int          eai_mem_lite_count(const eai_mem_lite_t *mem);
```

| Function | Behaviour | Returns |
|---|---|---|
| `eai_mem_lite_init` | Zeroes the whole struct and stores `storage_path` (which may be NULL). Does not read the file. | `EAI_ERR_INVALID` if `mem` is NULL, otherwise `EAI_OK` |
| `eai_mem_lite_set` | If the key exists, overwrites its value, timestamp and `persistent` flag in place. Otherwise appends a new entry, evicting one first if the store is full (see below). | `EAI_ERR_INVALID` if any pointer is NULL or `strlen(key) >= 64`. `EAI_ERR_NOMEM` if the store is full and every entry is persistent. Otherwise `EAI_OK`. |
| `eai_mem_lite_get` | Exact, case-sensitive `strcmp` match. | Pointer to the stored value inside `mem`, or NULL if not found or if an argument is NULL |
| `eai_mem_lite_delete` | Removes the entry and moves later entries down. | `EAI_ERR_INVALID` on NULL, `EAI_ERR_NOT_FOUND` if the key is absent, otherwise `EAI_OK` |
| `eai_mem_lite_save` | Writes every persistent entry to `storage_path` (format below). | `EAI_ERR_INVALID` if `mem` or `storage_path` is NULL, `EAI_ERR_IO` if the file cannot be opened, otherwise `EAI_OK` |
| `eai_mem_lite_load` | Reads `storage_path` and calls `eai_mem_lite_set(..., true)` for each line. | `EAI_ERR_INVALID` if `mem` or `storage_path` is NULL, `EAI_ERR_IO` if the file cannot be opened, otherwise `EAI_OK` |
| `eai_mem_lite_clear` | Sets `count = 0` and zeroes all entries. Keeps `storage_path`. No-op on NULL. | none |
| `eai_mem_lite_count` | Number of entries. | `mem->count`, or 0 if `mem` is NULL |

**Pointer lifetime from `get`:** the returned pointer points into `entries[]`. A later `set` of the same key changes the text it points to. A `delete`, an eviction, or a `load` that evicts can move entries, after which the pointer refers to a different entry's value. `clear` empties it. Copy the value if you need to keep it.

## Eviction

Eviction happens only when a **new** key is added while `count == 128`:

1. The store scans for the entry with the smallest `timestamp` among entries with `persistent == false`. If timestamps are equal, the lowest index wins, which is the oldest insertion.
2. If every entry is persistent, `set` returns `EAI_ERR_NOMEM` and nothing changes.
3. Otherwise that entry is removed, the new one is appended, and a warning `memory full (128 entries), evicting oldest` is logged.

This is "least recently **written**", not least recently used: `eai_mem_lite_get()` does not refresh the timestamp. Timestamps have one-second resolution, so entries written in the same second are evicted in insertion order. Persistent entries are never evicted.

## Persistence file format

`eai_mem_lite_save()` opens `storage_path` with `fopen(path, "w")`, which truncates the file, and writes one line per persistent entry, in store order:

```text
<key>=<value>\n
```

- It is text mode, so on Windows `\n` is written as `\r\n`.
- Keys and values are written as they are, with no escaping and no header, version or checksum.
- The file is written in place, not through a temporary file and rename. A crash or power loss during the write can leave a truncated or empty file. `fprintf` and `fclose` errors are not checked, so a full disk still returns `EAI_OK`.
- Non-persistent entries are not written.

`eai_mem_lite_load()` reads lines with `fgets` into a 578-byte buffer (`64 + 512 + 2`):

- Lines without `=` are skipped.
- The **first** `=` separates key from value. One trailing `\n` is removed from the value. On POSIX a `\r` from a CRLF file stays in the value.
- Each pair goes through `eai_mem_lite_set(mem, key, value, true)`. The result is ignored, so keys of 64 bytes or more are silently dropped, and so are pairs when the store is full of persistent entries.
- **Load merges.** It does not clear the store first. Existing keys are overwritten, and all loaded entries are marked persistent and timestamped now.

Things that do not round-trip, because there is no escaping:

| Stored | After save + load |
|---|---|
| key `k=x`, value `v` | key `k`, value `x=v` (checked locally) |
| value containing `\n` | split into several lines. Later fragments without `=` are dropped, and fragments with `=` become extra keys. |
| line longer than 577 bytes | cannot happen from `save` (63 + 1 + 511 + 1 bytes at most), but hand-edited files are split across `fgets` calls |

Avoid `=` in keys and line breaks in values.

## Example

```c
#include "eai_min/memory_lite.h"
#include <stdio.h>

static eai_mem_lite_t mem;   /* about 74 KiB: keep it off the stack */

int main(void)
{
    eai_mem_lite_init(&mem, "agent_mem.txt");
    eai_mem_lite_load(&mem);                      /* EAI_ERR_IO on first boot is fine */

    eai_mem_lite_set(&mem, "device.name", "sensor-node-7", true);
    eai_mem_lite_set(&mem, "scratch", "temporary", false);

    const char *v = eai_mem_lite_get(&mem, "device.name");
    printf("%s (count=%d)\n", v ? v : "(none)", eai_mem_lite_count(&mem));

    if (eai_mem_lite_save(&mem) != EAI_OK) {      /* only "device.name" is written */
        printf("save failed\n");
    }
    return 0;
}
```

## Limitations

- Not thread-safe as observed: there is no locking.
- O(n) lookups, insert-time duplicate scan, and `memmove` on delete or evict. This is fine for 128 entries.
- No escaping in the file format (see the table above). Writes are not atomic and write errors are not detected.
- Eviction order uses write time with one-second resolution, not access time.
- Values are cut without warning. Over-long keys are refused on `set` but dropped silently on `load`.
