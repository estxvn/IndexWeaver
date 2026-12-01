#include <omp_index>

native printf(const format[], {Float,_}:...);

#define PLAYER_SLOTS (1000)
#define PROPERTY_SLOTS (256)
#define LOAD_CHUNK (128)

new g_Accounts[IDX_HANDLE_CELLS];
new g_Clans[IDX_HANDLE_CELLS];
new g_Properties[IDX_HANDLE_CELLS];
new g_Vehicles[IDX_HANDLE_CELLS];

stock Report(const context[], IDX_STATUS:status)
{
    new message[32];
    if (idx_error_string(status, message) == IDX_OK)
    {
        printf("omp-index example %s: %s", context, message);
    }
    else
    {
        printf("omp-index example %s: %d", context, _:status);
    }
}

stock Release(handle[IDX_HANDLE_CELLS])
{
    if (handle[0] == 0)
    {
        return;
    }
    new IDX_STATUS:status = idx_destroy(handle);
    if (status == IDX_OK)
    {
        // The native leaves the old token in the array.
        handle[0] = 0;
        handle[1] = 0;
        handle[2] = 0;
    }
    else
    {
        Report("destroy", status);
    }
}

stock IDX_STATUS:CreateRegistries()
{
    new IDX_STATUS:status = idx_create(IDX_BIJECTIVE, g_Accounts);
    if (status == IDX_OK)
    {
        status = idx_create(IDX_DIRECT, g_Clans);
    }
    if (status == IDX_OK)
    {
        status = idx_create(IDX_DIRECT, g_Properties);
    }
    if (status == IDX_OK)
    {
        status = idx_create(IDX_BIJECTIVE, g_Vehicles);
    }
    if (status != IDX_OK)
    {
        Release(g_Vehicles);
        Release(g_Properties);
        Release(g_Clans);
        Release(g_Accounts);
    }
    return status;
}

// Call after verifying that the player session still owns this result and that
// the persistent account ID from the query fits in a signed Pawn cell.
stock IDX_STATUS:AccountLoaded(account_id, playerid)
{
    if (playerid < 0 || playerid >= PLAYER_SLOTS)
    {
        return IDX_ERROR_INVALID_ARGUMENT;
    }
    return idx_insert(g_Accounts, account_id, playerid);
}

stock IDX_STATUS:AccountDisconnected(account_id, playerid)
{
    return idx_remove_if(g_Accounts, account_id, playerid);
}

stock IDX_STATUS:LoadProperties(const ids[], const slots[], count, ids_capacity, slots_capacity)
{
    if (count < 0 || count > ids_capacity || count > slots_capacity)
    {
        return IDX_ERROR_INVALID_ARGUMENT;
    }
    new staging[IDX_HANDLE_CELLS];
    new IDX_STATUS:status = idx_create(IDX_DIRECT, staging);
    if (status != IDX_OK)
    {
        return status;
    }

    status = idx_reserve(staging, count);
    new chunk_ids[LOAD_CHUNK], chunk_slots[LOAD_CHUNK];
    for (new base = 0; base < count && status == IDX_OK; base += LOAD_CHUNK)
    {
        new rows = count - base;
        if (rows > LOAD_CHUNK)
        {
            rows = LOAD_CHUNK;
        }
        for (new row = 0; row < rows; ++row)
        {
            chunk_ids[row] = ids[base + row];
            chunk_slots[row] = slots[base + row];
            if (chunk_slots[row] < 0 || chunk_slots[row] >= PROPERTY_SLOTS)
            {
                status = IDX_ERROR_INVALID_ARGUMENT;
                break;
            }
        }
        if (status == IDX_OK)
        {
            new failed;
            status = idx_set_many(staging, rows, chunk_ids, sizeof chunk_ids,
                                  chunk_slots, sizeof chunk_slots, failed, IDX_INSERT_ONLY);
        }
    }
    if (status == IDX_OK)
    {
        // Publish the complete mapping. Publish any caller-owned array state
        // in the same synchronous Pawn operation.
        status = idx_swap(g_Properties, staging);
    }
    Release(staging);
    return status;
}

main()
{
    new IDX_STATUS:status = CreateRegistries();
    if (status != IDX_OK)
    {
        Report("create", status);
        return;
    }

    status = AccountLoaded(1200, 7);
    if (status == IDX_OK)
    {
        new account_id;
        status = idx_get_id(g_Accounts, 7, account_id);
        if (status == IDX_OK)
        {
            printf("Player 7 belongs to account %d", account_id);
            status = AccountDisconnected(account_id, 7);
        }
    }
    if (status == IDX_OK)
    {
        status = idx_insert(g_Clans, 401, 1);
    }
    if (status == IDX_OK)
    {
        status = idx_insert(g_Vehicles, 6003, 9);
    }
    if (status == IDX_OK)
    {
        status = idx_compare_exchange(g_Vehicles, 6003, 9, 12);
    }
    if (status == IDX_OK)
    {
        new property_ids[] = {1001, 2901};
        new property_slots[] = {0, 1};
        status = LoadProperties(property_ids, property_slots, sizeof property_ids,
                                sizeof property_ids, sizeof property_slots);
    }
    if (status != IDX_OK)
    {
        Report("operation", status);
    }

    Release(g_Vehicles);
    Release(g_Properties);
    Release(g_Clans);
    Release(g_Accounts);
}
