# One-to-many associations and equality indexes

This proposal is open for review. The approved 20-native nucleus can ship independently of this addition. Neither the public include nor the component native table allocates symbols or mode values for groups until the design is approved.

## Contract and practical use

A group registry maps one signed 32-bit member ID to one signed 32-bit grouping key. Any key can own many members. An equality index represents the same relation when the grouping key is an attribute value. For example, a property ID is the member and the owner's account ID is the key. Reassigning a property updates its old and new owner buckets together. The application still owns the source entities, the meaning of temporary keys, and the changes to their indexed attributes.

| Workload | Key | Member | Practical result |
| --- | --- | --- | --- |
| Load a player's persistent vehicles | Account ID | Persistent vehicle ID | Fetch the owner's IDs without inspecting other accounts' vehicles. |
| Enumerate a clan's roster | Clan ID | Account ID | Move an account between clans and preserve a unique membership. |
| Find live entities by world or model | World ID or model | Stable entity ID | Treat a changed attribute as a single reindex operation. |
| Find users by tag or event sign-up | One tag or event | User ID | Defer when the same user can belong to several keys simultaneously. This requires a different N:M contract. |

This is more capable than a forward/reverse pair table because each key supports bounded retrieval of a variable number of members. The hard part in Pawn is maintaining the forward membership, group adjacency, deletion, movement, and storage limits together. The trade-off is extra membership metadata and intentionally unordered results.

## Minimal API candidate

All capacities and addresses follow the approved core AMX boundary contract. Store both member and key as full signed cells without reserving an ID sentinel. The three-cell handle and owner checks apply unchanged.

```pawn
native IDX_STATUS:idx_group_create(handle[IDX_HANDLE_CELLS]);
native IDX_STATUS:idx_group_set(const handle[IDX_HANDLE_CELLS], member, key,
                               IDX_WRITE_MODE:mode = IDX_UPSERT);
native IDX_STATUS:idx_group_get_key(const handle[IDX_HANDLE_CELLS], member, &key);
native IDX_STATUS:idx_group_read(const handle[IDX_HANDLE_CELLS], key, offset,
                                members[], capacity, &written, &total);
```

| Operation | Semantics and reason |
| --- | --- |
| `idx_group_create` | Creates a separate group registry kind. Rejects overwriting any exact live handle, even when it belongs to another kind. The owned lifetime and resource limits are the same as the core. |
| `idx_group_set` | Insert-only rejects an existing member, including the exact same pair. Update-only requires an existing member. Upsert or update to the same key succeeds. Changing a key is an atomic move. Reuses the approved enum. |
| `idx_group_get_key` | Writes the current signed key or returns `IDX_ERROR_NOT_FOUND` with output preserved. It resolves the existing key in constant expected time without enumerating a group. |
| `idx_group_read` | Reports total members for one key and writes at most `min(capacity, configured batch limit, max(total - offset, 0))` members. An absent group is a successful empty result and an offset at or past the end writes zero. An empty buffer can request the total. Each call sees one synchronous state. Preserve unused output cells and reject overlap before any write. Invalid offsets or capacities are errors. |
| Existing `idx_remove` | Removes the unique member specified by the ID argument. A miss returns `IDX_ERROR_NOT_FOUND`. No additional native is needed for ungrouping. |
| Existing lifecycle natives | `idx_destroy`, `idx_clear`, `idx_count` and `idx_swap` work for groups. Counts are membership rows. Swap requires the same registry kind and owner. The validation stock works through count. |

The first design iteration would leave `idx_reserve`, `idx_shrink`, `idx_get_stats` and the association-specific natives restricted to their existing kinds. In particular, a single membership count says nothing about the largest group or expected number of keys, so stretching reserve into a misleading capacity guarantee is undesirable. Group limits and internal metrics remain available in component-level diagnostics until a use case justifies a kind-specific statistics contract.

Member order within a group is unspecified. When the group remains unchanged, successive offsets visit each member once. Insertions, moves or deletions affecting the group can reorder members, so a script must finish a consistent multi-page read during a synchronous interval without writes to that group. For reads that must span server ticks while writes continue, evaluate a checked revision parameter. A record-wide revision is simple, but unrelated group writes force restarts. A per-group revision requires a fresh incarnation on group deletion and recreation as well as a policy for saturation. An unversioned offset is not a snapshot across ticks. Do not expose C++ iterators or unbounded export operations.

## Storage and integrity

The leading candidate uses a member table `member -> (key, offset-in-group)`, a group table `key -> bucket`, and a packed cell sequence per group. An empty group has no map entry. Erase a member by swapping the last item into the removed position and updating the moved member's position. Enumeration seeks directly to an offset and reads a contiguous span. A group with one or two members can fit inline if measurements show that eliminating the extra allocation outweighs larger group table slots.

For insertion or a move, validate the old and new states, check limits, and acquire all needed capacity before mutation. If any allocation fails, the original member remains in its old group and no empty group entry becomes observable. Commit the member lookup, group membership and any moved member's offset without allocation. An empty bucket releases its storage when removed. Large nonempty buckets may retain geometric capacity across deletes. Direct counts and diagnostics distinguish occupied positions from capacity.

| Candidate | Expected time | Memory considerations and trade-offs |
| --- | --- | --- |
| Packed bucket and member-to-offset table | Lookup O(1), append/move/remove amortized O(1), page O(k) after finding the group. Bucket growth can cost O(n) for that group. | One 32-bit member in each packed bucket plus one map row containing the member and its key and offset. Idle capacity and group descriptors matter at high group cardinality. |
| Pool of linked membership nodes with two hash indexes | Lookup and mutation expected O(1). First page O(k); offset seek O(offset) unless indexing adds structure. | Avoids one heap allocation per group. Link fields and lookup indirection increase per-member cost. A stable bounded continuation needs explicit invalidation and revision policy. |
| Ordered index with a reverse map | O(log n) updates plus a range lookup. Offset may still require a scan through preceding members. | Node storage and an additional ordering guarantee buy functionality deferred from 2.0.0. |

For sizing, a 32-bit-key member row needs three cells of payload. Packed lists need one cell per live member. At one million memberships, that is about 16 MB of raw member and list data before allocator, load factor, bucket descriptors, empty positions and rehash overlap. For an illustrative 75%-load, power-of-two flat layout, that count uses a 2,097,152-slot member table. At 13 bytes per slot including occupancy, that table alone requests about 26 MiB. An x86 group table with a 16-byte key-plus-descriptor and one occupancy byte asks for roughly 34 MiB at a million groups, compared with just 34 KiB at a thousand groups. More singleton groups favor inline or pooled allocation. One large group favors packed layout. Budget requested peak bytes from the shared allocator, including owner and slot metadata, retained bucket capacity, scratch, and active plus staging registries. The same logical pair budget charges one membership once. These are estimates for illustrative layouts and have yet to be measured.

## Approval criteria

- Verify empty and large groups, full signed key/member ranges, idempotence, stale tokens, exact counts, owner isolation and simultaneous stage/swap.
- Compare reference-model membership and per-group output across randomized moves, removals, each failure point, bad AMX spans and eviction of empty groups.
- Measure one hot group, distinct singleton keys, skewed cardinalities, sparse keys and mixed scripts. Include peak bytes during moves and bucket growth, fragmentation, result throughput, and p99 on native Windows and Linux x86.
- Include the mode only if bounded reads and atomic moves provide useful Pawn ergonomics, pass the same fault and lifecycle gates as the nucleus, and fit the server's x86 resource budgets. Defer N:M, ordering, composite keys, set operations, bulk group mutation and related helper overloads until driven by a validated workload.
