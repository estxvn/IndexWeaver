#if defined _omp_index_included
    #endinput
#endif
#define _omp_index_included

#define IDX_HANDLE_CELLS    (3)
#define IDX_VERSION_CELLS   (3)
#define IDX_STATS_V1_CELLS  (7)
#define IDX_GROUP_STATS_CELLS (8)

#define IDX_INCLUDE_VERSION "2.0.0"
#define IDX_VERSION_FIELD_MAJOR (0)
#define IDX_VERSION_FIELD_MINOR (1)
#define IDX_VERSION_FIELD_PATCH (2)

#define IDX_STATS_LAYOUT        (0)
#define IDX_STATS_MODE          (1)
#define IDX_STATS_COUNT         (2)
#define IDX_STATS_FORWARD_SLOTS (3)
#define IDX_STATS_REVERSE_SLOTS (4)
#define IDX_STATS_BYTES_LOW     (5)
#define IDX_STATS_BYTES_HIGH    (6)

// Check IDX_STATS_LAYOUT before interpreting the mode-specific slots.
#define IDX_GROUP_STATS_LAYOUT_ID    (2)
#define IDX_GROUP_STATS_KIND_ID      (2)
#define IDX_GROUP_STATS_MEMBER_SLOTS (3)
#define IDX_GROUP_STATS_GROUP_SLOTS  (4)
#define IDX_GROUP_STATS_GROUP_COUNT  (7)

enum IDX_MODE
{
    IDX_DIRECT = 0,
    IDX_BIJECTIVE = 1
}

enum IDX_WRITE_MODE
{
    IDX_UPSERT = 0,
    IDX_INSERT_ONLY = 1,
    IDX_UPDATE_ONLY = 2
}

enum IDX_STATUS
{
    IDX_OK = 0,
    IDX_ERROR_INVALID_ARGUMENT = -1,
    IDX_ERROR_INVALID_HANDLE = -2,
    IDX_ERROR_WRONG_OWNER = -3,
    IDX_ERROR_NOT_FOUND = -4,
    IDX_ERROR_DUPLICATE_ID = -5,
    IDX_ERROR_OCCUPIED_INDEX = -6,
    IDX_ERROR_MODE = -7,
    IDX_ERROR_CONFLICT = -8,
    IDX_ERROR_ALLOCATION = -9,
    IDX_ERROR_CAPACITY = -10,
    IDX_ERROR_INTERNAL = -11
}

// A live token in the destination yields a conflict and remains unchanged.
native IDX_STATUS:idx_create(IDX_MODE:mode, handle[IDX_HANDLE_CELLS]);
// Invalidation applies to every copy of the token. The array is read only.
native IDX_STATUS:idx_destroy(const handle[IDX_HANDLE_CELLS]);
native IDX_STATUS:idx_clear(const handle[IDX_HANDLE_CELLS]);
native IDX_STATUS:idx_reserve(const handle[IDX_HANDLE_CELLS], capacity);
native IDX_STATUS:idx_shrink(const handle[IDX_HANDLE_CELLS]);
native IDX_STATUS:idx_count(const handle[IDX_HANDLE_CELLS], &count);
native IDX_STATUS:idx_swap(const left[IDX_HANDLE_CELLS], const right[IDX_HANDLE_CELLS]);

native IDX_STATUS:idx_set(const handle[IDX_HANDLE_CELLS], id, index,
                         IDX_WRITE_MODE:mode = IDX_UPSERT);
native IDX_STATUS:idx_get(const handle[IDX_HANDLE_CELLS], id, &index);
native IDX_STATUS:idx_get_id(const handle[IDX_HANDLE_CELLS], index, &id);
native IDX_STATUS:idx_remove(const handle[IDX_HANDLE_CELLS], id);
native IDX_STATUS:idx_remove_index(const handle[IDX_HANDLE_CELLS], index);
native IDX_STATUS:idx_remove_if(const handle[IDX_HANDLE_CELLS], id, expected_index);
native IDX_STATUS:idx_compare_exchange(const handle[IDX_HANDLE_CELLS], id,
                                      expected_index, replacement_index);

// Batch writes are atomic. See the API contract for failed_row diagnostics.
native IDX_STATUS:idx_set_many(const handle[IDX_HANDLE_CELLS], count,
                             const ids[], ids_capacity, const indices[], indices_capacity,
                             &failed_row, IDX_WRITE_MODE:mode = IDX_UPSERT);
native IDX_STATUS:idx_get_many(const handle[IDX_HANDLE_CELLS], count,
                             const ids[], ids_capacity, indices[], indices_capacity,
                             IDX_STATUS:results[], results_capacity);
native IDX_STATUS:idx_get_ids_many(const handle[IDX_HANDLE_CELLS], count,
                                 const indices[], indices_capacity, ids[], ids_capacity,
                                 IDX_STATUS:results[], results_capacity);
native IDX_STATUS:idx_remove_many(const handle[IDX_HANDLE_CELLS], count,
                                const ids[], ids_capacity, &failed_row);

native IDX_STATUS:idx_get_stats(const handle[IDX_HANDLE_CELLS], stats[], stats_capacity);
native IDX_STATUS:idx_get_version(version[IDX_VERSION_CELLS]);

// Group registries use a signed member ID and one signed key per member.
native IDX_STATUS:idx_group_create(handle[IDX_HANDLE_CELLS]);
native IDX_STATUS:idx_group_set(const handle[IDX_HANDLE_CELLS], member, key,
                               IDX_WRITE_MODE:mode = IDX_UPSERT);
native IDX_STATUS:idx_group_get_key(const handle[IDX_HANDLE_CELLS], member, &key);

// Member order is unspecified. Finish a traversal before changing a group.
// An absent key returns zero written and total. Zero capacity queries the total.
// The output span is bounded by capacity and the server's max_batch_rows.
native IDX_STATUS:idx_group_read(const handle[IDX_HANDLE_CELLS], key, offset,
                                members[], capacity, &written, &total);

stock IDX_STATUS:idx_validate(const handle[IDX_HANDLE_CELLS])
{
    new unused_count;
    return idx_count(handle, unused_count);
}

stock IDX_STATUS:idx_insert(const handle[IDX_HANDLE_CELLS], id, index)
{
    return idx_set(handle, id, index, IDX_INSERT_ONLY);
}

stock IDX_STATUS:idx_update(const handle[IDX_HANDLE_CELLS], id, index)
{
    return idx_set(handle, id, index, IDX_UPDATE_ONLY);
}

// A hit or miss sets present and returns IDX_OK. Other errors preserve present.
stock IDX_STATUS:idx_has(const handle[IDX_HANDLE_CELLS], id, &bool:present)
{
    new unused_index;
    new IDX_STATUS:status = idx_get(handle, id, unused_index);
    if (status != IDX_OK && status != IDX_ERROR_NOT_FOUND)
    {
        return status;
    }
    present = (status == IDX_OK);
    return IDX_OK;
}

stock IDX_STATUS:idx_has_index(const handle[IDX_HANDLE_CELLS], index, &bool:present)
{
    new unused_id;
    new IDX_STATUS:status = idx_get_id(handle, index, unused_id);
    if (status != IDX_OK && status != IDX_ERROR_NOT_FOUND)
    {
        return status;
    }
    present = (status == IDX_OK);
    return IDX_OK;
}

stock IDX_STATUS:idx_error_string(IDX_STATUS:status, output[], capacity = sizeof output)
{
    static const messages[][] =
    {
        "OK",
        "Invalid argument",
        "Invalid handle",
        "Wrong owner",
        "Not found",
        "Duplicate ID",
        "Occupied index",
        "Incompatible mode",
        "Conflict",
        "Allocation failure",
        "Capacity limit",
        "Internal error"
    };
    if (status > IDX_OK || status < IDX_ERROR_INTERNAL || capacity < 0)
    {
        return IDX_ERROR_INVALID_ARGUMENT;
    }

    new message = -_:status;
    new size = 0;
    while (messages[message][size] != 0)
    {
        ++size;
    }
    if (size >= capacity)
    {
        return IDX_ERROR_CAPACITY;
    }
    for (new i = 0; i <= size; ++i)
    {
        output[i] = messages[message][i];
    }
    return IDX_OK;
}
