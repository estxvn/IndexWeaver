# omp-index 2.0.0 API and registry compatibility

The public API consists of 24 natives and six Pawn stocks. The component runs synchronously on the open.mp server thread. Registry calls validate the three-cell handle, live generation and AMX owner. A valid owned handle of an incompatible kind returns `IDX_ERROR_MODE`. [Pawn declarations](../include/omp_index.inc) · [Statuses and pair contracts](omp-index-v2-design.md#public-api)

## Native compatibility

`Yes` means the kind is supported. `Same kind` means both handles must be live, owned by the caller and of the indicated kind. `Creates` and `Global` identify calls without a live input registry.

| Native                 | Direct    | Bidirectional | Group     | Contract                                                                                                                             |
| ---------------------- | --------- | ------------- | --------- | ------------------------------------------------------------------------------------------------------------------------------------ |
| `idx_create`           | Creates   | Creates       | —         | Takes a pair mode. A live destination token is protected from overwrite.                                                             |
| `idx_destroy`          | Yes       | Yes           | Yes       | Releases the registry and invalidates all copies of the handle. The received Pawn array stays unchanged.                             |
| `idx_clear`            | Yes       | Yes           | Yes       | Removes every pair or membership. Pair table capacity and group root-table capacity are retained. Group member buffers are released. |
| `idx_reserve`          | Yes       | Yes           | —         | Reserves room for a requested pair count. Group allocation depends on both distinct keys and group sizes.                            |
| `idx_shrink`           | Yes       | Yes           | Yes       | Releases excess capacity. Group shrink compacts both root tables and eligible member buffers.                                        |
| `idx_count`            | Yes       | Yes           | Yes       | Counts logical pairs or memberships.                                                                                                 |
| `idx_swap`             | Same kind | Same kind     | Same kind | Exchanges payloads and retains the incoming handles, owner and kind. A valid handle swapped with itself succeeds.                    |
| `idx_set`              | Yes       | Yes           | —         | Inserts or updates ID-to-index pairs using a write policy.                                                                           |
| `idx_get`              | Yes       | Yes           | —         | Writes the nonnegative index of an ID on a hit.                                                                                      |
| `idx_get_id`           | —         | Yes           | —         | Writes the ID that owns an index.                                                                                                    |
| `idx_remove`           | Yes       | Yes           | Yes       | Removes the pair by ID or the membership by member ID. A missing ID returns `IDX_ERROR_NOT_FOUND`.                                   |
| `idx_remove_index`     | —         | Yes           | —         | Removes a pair by its unique inverse index.                                                                                          |
| `idx_remove_if`        | Yes       | Yes           | —         | Removes an ID only if its current index equals the expected value.                                                                   |
| `idx_compare_exchange` | Yes       | Yes           | —         | Remaps an ID only if its index equals the expected value.                                                                            |
| `idx_set_many`         | Yes       | Yes           | —         | Applies an atomic pair batch. Reports row-attributable failures through `failed_row`.                                                |
| `idx_get_many`         | Yes       | Yes           | —         | Writes per-row forward lookup statuses and hit values.                                                                               |
| `idx_get_ids_many`     | —         | Yes           | —         | Writes per-row inverse lookup statuses and hit values.                                                                               |
| `idx_remove_many`      | Yes       | Yes           | —         | Removes an atomic batch of IDs. Reports row-attributable failures through `failed_row`.                                              |
| `idx_get_stats`        | Layout 1  | Layout 1      | Layout 2  | Returns the versioned statistics payload.                                                                                            |
| `idx_get_version`      | Global    | Global        | Global    | Returns the loaded component's major, minor and patch versions.                                                                      |
| `idx_group_create`     | —         | —             | Creates   | Creates an empty group registry under the same handle and quota rules.                                                               |
| `idx_group_set`        | —         | —             | Yes       | Inserts a member or atomically moves it to a different key.                                                                          |
| `idx_group_get_key`    | —         | —             | Yes       | Writes the signed key for an existing member.                                                                                        |
| `idx_group_read`       | —         | —             | Yes       | Writes a bounded unordered page of member IDs, plus written and total counts.                                                        |

## Pawn stocks

| Stock              | Contract                                                                                                                                                                                                   |
| ------------------ | ---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `idx_validate`     | Checks a handle through `idx_count` on any registry kind.                                                                                                                                                  |
| `idx_insert`       | Calls `idx_set` with `IDX_INSERT_ONLY` on a pair registry.                                                                                                                                                 |
| `idx_update`       | Calls `idx_set` with `IDX_UPDATE_ONLY` on a pair registry.                                                                                                                                                 |
| `idx_has`          | Checks an ID in a pair registry. A hit or miss returns `IDX_OK` and writes a Boolean.                                                                                                                      |
| `idx_has_index`    | Checks an index in a bidirectional registry. A hit or miss returns `IDX_OK` and writes a Boolean.                                                                                                          |
| `idx_error_string` | Formats an `IDX_STATUS` as a null-terminated string in a caller-supplied buffer. An invalid status or negative capacity returns `IDX_ERROR_INVALID_ARGUMENT`. A short buffer returns `IDX_ERROR_CAPACITY`. |

## Pair batches

Each `idx_set_many` or `idx_remove_many` call is one atomic update to the pair registry. A failed call preserves all pairs. Use `failed_row` for the zero-based row identified by a row-attributable error. Pair readers return a call status plus one status for every requested row after validation. A result value is defined only for rows with `IDX_OK`. [Detailed pair batch contract](omp-index-v2-design.md#native-by-native-rationale-and-contracts)

`idx_get_ids_many` checks every accessed query index for nonnegative values before resolving ownership and mode, as the scalar inverse getter does. An invalid query preserves both output arrays.

## Group natives

```pawn
native IDX_STATUS:idx_group_create(handle[IDX_HANDLE_CELLS]);
native IDX_STATUS:idx_group_set(const handle[IDX_HANDLE_CELLS], member, key,
                               IDX_WRITE_MODE:mode = IDX_UPSERT);
native IDX_STATUS:idx_group_get_key(const handle[IDX_HANDLE_CELLS], member, &key);
native IDX_STATUS:idx_group_read(const handle[IDX_HANDLE_CELLS], key, offset,
                                members[], capacity, &written, &total);
```

Both `member` and `key` accept every signed 32-bit value. One member belongs to one key. A key may contain multiple members. `IDX_INSERT_ONLY` on an existing member returns `IDX_ERROR_DUPLICATE_ID`. `IDX_UPDATE_ONLY` on a missing member returns `IDX_ERROR_NOT_FOUND`. Upsert and update-only succeed without changes when the key already matches. A failed move preserves the relationship and group membership order. It can retain successfully allocated table capacity. Lookup misses preserve the scalar output.

### Group pages

The effective buffer length is `min(capacity, max_batch_rows)`. The native checks the complete effective writable span when its length is positive. The caller supplies the actual capacity of the Pawn array. VM address checks cannot infer the source-level array extent. The members span, both scalar outputs and the input handle must occupy disjoint ranges.

| Input or result                                               | Behavior                                                                                                                  |
| ------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------- |
| Negative offset or capacity                                   | `IDX_ERROR_INVALID_ARGUMENT`.                                                                                             |
| Capacity zero                                                 | The members address is ignored. With valid scalar outputs, returns the total and writes zero members.                     |
| Capacity greater than the configured row limit                | Clips the effective length to the configured limit.                                                                       |
| Valid buffer smaller than the remaining members               | Returns a short page with `IDX_OK`. The caller may make another call at `offset + written`.                               |
| Inaccessible or overlapping effective buffer or scalar output | `IDX_ERROR_INVALID_ARGUMENT`.                                                                                             |
| Missing group                                                 | `IDX_OK`, zero written and zero total.                                                                                    |
| Offset at or above the group count                            | `IDX_OK`, zero written and the existing total.                                                                            |
| Successful read                                               | Writes `min(effective length, max(total - offset, 0))` members and both counts. Leaves any unused buffer cells unchanged. |
| Any error                                                     | Preserves the members buffer, `written` and `total`.                                                                      |

Group member order is unspecified. Offsets visit all members exactly once while the group and registry payload stay unchanged. Insertion, removal, movement, swap or clear can invalidate a traversal across calls. A single read observes one synchronous state. Callers that yield across ticks must tolerate changes. The API exposes no cursor or cross-tick snapshot.

## Statistics payloads

Both layouts require a checked output buffer and write exactly their documented prefix. Insufficient declared capacity returns `IDX_ERROR_CAPACITY` and preserves the whole buffer. The mode or kind is interpreted after reading the layout ID.

`idx_get_stats` checks the declared capacity, writable range and handle overlap for the common seven-cell prefix before resolving the handle. For a resolved group registry it then validates access to the complete eight-cell payload before writing anything.

| Cell | Pair layout 1 with seven cells                       | Group layout 2 with eight cells                                         |
| ---: | ---------------------------------------------------- | ----------------------------------------------------------------------- |
|    0 | Layout ID 1                                          | Layout ID 2                                                             |
|    1 | Pair mode `IDX_DIRECT` (0) or `IDX_BIJECTIVE` (1)    | Group kind ID 2                                                         |
|    2 | Logical pair count                                   | Logical membership count                                                |
|    3 | Physical slots in the forward table                  | Physical slots in the member table                                      |
|    4 | Physical slots in the reverse table, zero for direct | Physical slots in the group table                                       |
|  5–6 | Low and high words of requested live table bytes     | Low and high words of requested live root-table and member-buffer bytes |
|    7 | Outside the layout                                   | Count of nonempty groups                                                |

Slot counts describe physical capacity. Actual association limits depend on the table load policy and configured quotas. Requested bytes exclude the registry object, AMX owner and slot metadata, allocator overhead and transient buffers outside the live payload. The common memory budget additionally accounts for component-owned metadata, staging records and overlapping allocations. [Resource and architecture details](omp-index-v2-design.md#resource-accounting)
