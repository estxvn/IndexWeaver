#include <omp_index>

native printf(const format[], {Float,_}:...);

stock IDX_STATUS:PrintPropertiesForOwner(const groups[IDX_HANDLE_CELLS], owner_key)
{
    new page[2], offset, written, total;
    // Complete this traversal synchronously before changing any memberships.
    do
    {
        new IDX_STATUS:status = idx_group_read(groups, owner_key, offset, page, sizeof page, written, total);
        if (status != IDX_OK)
        {
            return status;
        }
        for (new index = 0; index < written; ++index)
        {
            printf("Owner %d has property ID %d", owner_key, page[index]);
        }
        offset += written;
    }
    while (written > 0 && offset < total);
    return IDX_OK;
}

stock IDX_STATUS:UpdateExample(const groups[IDX_HANDLE_CELLS])
{
    new IDX_STATUS:status = idx_group_set(groups, 714, 21, IDX_INSERT_ONLY);
    if (status == IDX_OK)
    {
        status = idx_group_set(groups, 911, 21, IDX_INSERT_ONLY);
    }
    if (status == IDX_OK)
    {
        status = idx_group_set(groups, 1218, 21, IDX_INSERT_ONLY);
    }
    if (status != IDX_OK)
    {
        return status;
    }

    status = PrintPropertiesForOwner(groups, 21);
    if (status != IDX_OK)
    {
        return status;
    }

    // Update a property's single owner key after the application changes it.
    status = idx_group_set(groups, 714, -55, IDX_UPDATE_ONLY);
    if (status != IDX_OK)
    {
        return status;
    }
    new owner_key;
    status = idx_group_get_key(groups, 714, owner_key);
    if (status != IDX_OK)
    {
        return status;
    }
    printf("Property 714 now belongs to owner %d", owner_key);
    return idx_remove(groups, 911);
}

main()
{
    new groups[IDX_HANDLE_CELLS];
    new IDX_STATUS:status = idx_group_create(groups);
    if (status != IDX_OK)
    {
        printf("Property index creation failed with status %d", _:status);
        return;
    }
    status = UpdateExample(groups);
    if (status != IDX_OK)
    {
        printf("Property index operation failed with status %d", _:status);
    }
    status = idx_destroy(groups);
    if (status != IDX_OK)
    {
        printf("Property index cleanup failed with status %d", _:status);
    }
}
