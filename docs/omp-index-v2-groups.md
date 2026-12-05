# One-to-many registries and equality indexes

A group registry gives each signed 32-bit member ID one signed 32-bit key. Equal keys share a bucket. Use it to maintain properties by owner, accounts by clan, or entity IDs by model or virtual world. The gamemode owns source entities and calls `idx_group_set` on changes to the indexed attribute. Many-to-many relations, arbitrary ranges and composite or text keys require separate contracts.

Use `idx_group_create`, `idx_group_set`, `idx_group_get_key` and `idx_group_read`. `idx_remove` removes a membership by member ID. The shared manager handles destroy, clear, shrink, count, swap and statistics. See the [complete native compatibility matrix](omp-index-v2-api.md#native-compatibility) and the [Pawn example](../examples/group_equality.pwn).

## Storage and invariants

Two compact hash tables share the same scalar probing and backshift deletion implementation as the pair engine. One table maps the member ID to its signed key and an offset. The other maps the key to a packed bucket. A live member has exactly one member entry and occupies exactly one bucket position. The offset points back to that cell. Empty buckets are absent from the group table.

The bucket descriptor holds two members inline. Larger groups grow one allocation that holds a capacity cell and a contiguous member array. This uses the same descriptor representation for singletons and pairs and avoids a separate allocation for each of those groups. Removal replaces the vacated position with the last member and repairs that member's offset before reducing the count. The last removal drops the key and releases its bucket allocation. A formerly large, still populated bucket may retain its array until shrink. The group and member tables use equality on all 32 key or member bits.

Expected lookup and deletion take constant time. Insertion or movement can grow a table or bucket and is expected amortized constant time. A page finds the key and seeks directly to the requested offset, then copies at most the bounded number of members. Deletion and pagination use no allocations. Resetting a registry visits its occupied buckets and retains the root-table capacity. Shrink can visit each membership and allocate replacements. Table growth and large shrink run synchronously on the main server thread.

## Publication and allocation failures

An insertion or movement validates the write policy, resolves the previous placement, checks the logical limit and acquires required memory before publishing membership changes. Moving an existing member can succeed at a full logical quota. It can still need more bytes. The commit detaches the source, adds to the prepared destination and adjusts the member positions without allocation. Reserving one root table before a later allocation failure can change retained capacity. The association and current page order are preserved.

Each `idx_group_set` call changes one membership. For an all-or-nothing reload, populate a temporary group registry, check each write and call `idx_swap` to publish the complete replacement. Destroy the temporary handle to release the previous contents. Both payloads count toward the shared limits while staging.

Shrink prepares new root slabs and compact copies of eligible bucket arrays. It publishes the replacements only after all allocations succeed. On failure it releases only its temporary arrays and leaves the original contents, order and retained capacity intact. If a bucket has two or fewer members, shrink can demote it to inline storage. Clear releases all member arrays and keeps the empty root tables. Destroy releases both tables and any member arrays without allocating. Swap exchanges two groups' storage and accounting without allocating.

## Shared lifecycle and limits

Group, direct and bidirectional records own slots from the same free list. They use the same opaque handles, generation retirement policy and AMX cleanup. Records belonging to a surviving filterscript persist across GMX. Reloading a gamemode or filterscript creates a fresh owner. Handles from an unloaded AMX become stale even if a new AMX reuses its address or a different registry kind reuses its slot.

A membership consumes one count from both association limits. Owner metadata, slot storage, root-table slabs, retained member arrays and transient allocations all charge the same component budget. The requested byte limit can be reached before the logical limit, especially while both a live and staged registry coexist. A single hot group needs one large member array. A singleton-heavy registry needs one group table row for each member, and an old root slab overlaps the new one during growth. The registry has no common reserve contract because group cardinality and bucket size independently determine capacity. Budget behavior and the two default-budget staging shapes are recorded in the [validation report](omp-index-v2-validation.md).

Results are unordered. Offsets give bounded access to a group that remains unchanged throughout the traversal. Across server ticks the caller must tolerate concurrent application changes. A group move or removal can cause a later call to see a member at a different offset. The [pagination contract](omp-index-v2-api.md#group-pages) defines spans, limits and statuses.
