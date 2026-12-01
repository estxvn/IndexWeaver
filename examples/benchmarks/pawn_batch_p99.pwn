#include <omp_index>

native printf(const format[], {Float,_}:...);
native SendRconCommand(const command[]);
native SetTimer(const function[], interval, bool:repeating);
native GetTickCount();

#if !defined IDX_BATCH_SAMPLES
    #define IDX_BATCH_SAMPLES (128)
#endif

#define ROWS_PER_BATCH (4096)
#define FIXTURE_ROWS (65536)
#define GROUP_KEY (-2000000000)

enum BATCH_METHOD
{
    ELAPSED_CONTROL,
    ELAPSED_LOOKUP,
    ELAPSED_MIXED_LOOKUP,
    ELAPSED_REVERSE,
    ELAPSED_REMAP,
    ELAPSED_REMOVE,
    ELAPSED_REINSERT,
    ELAPSED_GROUP_PAGE,
    BATCH_METHOD_COUNT
};

new const g_MethodName[BATCH_METHOD_COUNT][] =
{
    "clock_control",
    "get_many_hits",
    "get_many_mixed",
    "get_ids_many",
    "set_many_remap",
    "remove_many",
    "set_many_reinsert",
    "group_read_page"
};

new g_Handle[IDX_HANDLE_CELLS];
new g_Members[ROWS_PER_BATCH], g_Indices[ROWS_PER_BATCH], g_Mixed[ROWS_PER_BATCH];
new g_Remapped[ROWS_PER_BATCH], g_Results[ROWS_PER_BATCH];
new IDX_STATUS:g_Statuses[ROWS_PER_BATCH];
new g_Elapsed[BATCH_METHOD_COUNT][IDX_BATCH_SAMPLES];
new g_Seen[FIXTURE_ROWS];

main() {}

stock IdAt(row)
{
    return -(row * 1543 + 1);
}

stock Fail(const step[], detail)
{
    printf("idx-batch-bench: FAIL step=%s detail=%d", step, detail);
    SendRconCommand("exit");
    return 0;
}

stock Fill()
{
    new IDX_STATUS:status = idx_create(IDX_BIJECTIVE, g_Handle);
    if (status != IDX_OK)
    {
        return Fail("create", _:status);
    }
    status = idx_reserve(g_Handle, FIXTURE_ROWS);
    if (status != IDX_OK)
    {
        return Fail("reserve", _:status);
    }
    for (new start = 0; start < FIXTURE_ROWS; start += ROWS_PER_BATCH)
    {
        for (new i = 0; i < ROWS_PER_BATCH; ++i)
        {
            g_Members[i] = IdAt(start + i);
            g_Indices[i] = start + i;
        }
        new failed = -2;
        status = idx_set_many(g_Handle, ROWS_PER_BATCH, g_Members, sizeof g_Members,
            g_Indices, sizeof g_Indices, failed, IDX_INSERT_ONLY);
        if (status != IDX_OK || failed != -1)
        {
            return Fail("fill", _:status);
        }
    }
    for (new i = 0; i < ROWS_PER_BATCH; ++i)
    {
        g_Members[i] = IdAt(i);
        g_Indices[i] = i;
        g_Mixed[i] = ((i & 3) == 0) ? IdAt(FIXTURE_ROWS + i) : IdAt(i);
        g_Remapped[i] = FIXTURE_ROWS + i;
    }
    return 1;
}

stock MeasureReads(sample)
{
    new begin = GetTickCount();
    new control = GetTickCount() - begin;
    begin = GetTickCount();
    new IDX_STATUS:status = idx_get_many(g_Handle, ROWS_PER_BATCH,
        g_Members, sizeof g_Members, g_Results, sizeof g_Results, g_Statuses, sizeof g_Statuses);
    new hits = GetTickCount() - begin;
    if (status != IDX_OK)
    {
        return Fail("get_many_hits", _:status);
    }
    for (new i = 0; i < ROWS_PER_BATCH; ++i)
    {
        if (g_Statuses[i] != IDX_OK || g_Results[i] != i)
        {
            return Fail("hit", i);
        }
        g_Results[i] = -3;
    }
    begin = GetTickCount();
    status = idx_get_many(g_Handle, ROWS_PER_BATCH,
        g_Mixed, sizeof g_Mixed, g_Results, sizeof g_Results, g_Statuses, sizeof g_Statuses);
    new mixed = GetTickCount() - begin;
    if (status != IDX_OK)
    {
        return Fail("get_many_mixed", _:status);
    }
    for (new i = 0; i < ROWS_PER_BATCH; ++i)
    {
        if ((i & 3) == 0)
        {
            if (g_Statuses[i] != IDX_ERROR_NOT_FOUND || g_Results[i] != -3)
            {
                return Fail("miss", i);
            }
        }
        else if (g_Statuses[i] != IDX_OK || g_Results[i] != i)
        {
            return Fail("mixed_hit", i);
        }
    }
    begin = GetTickCount();
    status = idx_get_ids_many(g_Handle, ROWS_PER_BATCH,
        g_Indices, sizeof g_Indices, g_Results, sizeof g_Results, g_Statuses, sizeof g_Statuses);
    new reverse = GetTickCount() - begin;
    if (status != IDX_OK)
    {
        return Fail("get_ids_many", _:status);
    }
    for (new i = 0; i < ROWS_PER_BATCH; ++i)
    {
        if (g_Statuses[i] != IDX_OK || g_Results[i] != g_Members[i])
        {
            return Fail("reverse", i);
        }
    }
    if (sample >= 0)
    {
        g_Elapsed[ELAPSED_CONTROL][sample] = control;
        g_Elapsed[ELAPSED_LOOKUP][sample] = hits;
        g_Elapsed[ELAPSED_MIXED_LOOKUP][sample] = mixed;
        g_Elapsed[ELAPSED_REVERSE][sample] = reverse;
    }
    return 1;
}

stock MeasureWrites(sample)
{
    new failed = -2, begin = GetTickCount();
    new IDX_STATUS:status = idx_set_many(g_Handle, ROWS_PER_BATCH, g_Members, sizeof g_Members,
        g_Remapped, sizeof g_Remapped, failed, IDX_UPDATE_ONLY);
    new remap = GetTickCount() - begin;
    if (status != IDX_OK || failed != -1)
    {
        return Fail("set_many_remap", _:status);
    }
    new index;
    if (idx_get(g_Handle, g_Members[0], index) != IDX_OK || index != g_Remapped[0])
    {
        return Fail("remap", index);
    }
    failed = -2;
    begin = GetTickCount();
    status = idx_remove_many(g_Handle, ROWS_PER_BATCH, g_Members, sizeof g_Members, failed);
    new removed = GetTickCount() - begin;
    if (status != IDX_OK || failed != -1)
    {
        return Fail("remove_many", _:status);
    }
    new count;
    if (idx_count(g_Handle, count) != IDX_OK || count != FIXTURE_ROWS - ROWS_PER_BATCH)
    {
        return Fail("removed_count", count);
    }
    failed = -2;
    begin = GetTickCount();
    status = idx_set_many(g_Handle, ROWS_PER_BATCH, g_Members, sizeof g_Members,
        g_Indices, sizeof g_Indices, failed, IDX_INSERT_ONLY);
    new inserted = GetTickCount() - begin;
    if (status != IDX_OK || failed != -1)
    {
        return Fail("set_many_reinsert", _:status);
    }
    if (sample >= 0)
    {
        g_Elapsed[ELAPSED_REMAP][sample] = remap;
        g_Elapsed[ELAPSED_REMOVE][sample] = removed;
        g_Elapsed[ELAPSED_REINSERT][sample] = inserted;
    }
    return 1;
}

stock MeasureGroup(sample)
{
    new written = -1, total = -1;
    new offset = (sample + 1) * 571 % (FIXTURE_ROWS - ROWS_PER_BATCH + 1);
    new begin = GetTickCount();
    new IDX_STATUS:status = idx_group_read(g_Handle, GROUP_KEY, offset,
        g_Results, sizeof g_Results, written, total);
    new elapsed = GetTickCount() - begin;
    if (status != IDX_OK || written != ROWS_PER_BATCH || total != FIXTURE_ROWS)
    {
        return Fail("group_read_page", _:status);
    }
    new stamp = sample + 2;
    for (new i = 0; i < written; ++i)
    {
        new member = g_Results[i];
        if (member > IdAt(0) || member < IdAt(FIXTURE_ROWS - 1))
        {
            return Fail("group_domain", member);
        }
        new row = (-member - 1) / 1543;
        if (member != IdAt(row) || g_Seen[row] == stamp)
        {
            return Fail("group_row", row);
        }
        g_Seen[row] = stamp;
    }
    if (sample >= 0)
    {
        g_Elapsed[ELAPSED_GROUP_PAGE][sample] = elapsed;
    }
    return 1;
}

stock RunGroup()
{
    new IDX_STATUS:status = idx_group_create(g_Handle);
    if (status != IDX_OK)
    {
        return Fail("group_create", _:status);
    }
    for (new i = 0; i < FIXTURE_ROWS; ++i)
    {
        status = idx_group_set(g_Handle, IdAt(i), GROUP_KEY, IDX_INSERT_ONLY);
        if (status != IDX_OK)
        {
            return Fail("group_set", _:status);
        }
    }
    if (!MeasureGroup(-1))
    {
        return 0;
    }
    for (new sample = 0; sample < IDX_BATCH_SAMPLES; ++sample)
    {
        if (!MeasureGroup(sample))
        {
            return 0;
        }
    }
    return idx_destroy(g_Handle) == IDX_OK ? 1 : Fail("group_destroy", 0);
}

forward OnGameModeInit();
public OnGameModeInit()
{
    return SetTimer("RunBatchLatency", 100, false);
}

forward RunBatchLatency();
public RunBatchLatency()
{
    if (!Fill() || !MeasureReads(-1) || !MeasureWrites(-1))
    {
        return 0;
    }
    for (new sample = 0; sample < IDX_BATCH_SAMPLES; ++sample)
    {
        if (!MeasureReads(sample) || !MeasureWrites(sample))
        {
            return 0;
        }
    }
    new count;
    if (idx_count(g_Handle, count) != IDX_OK || count != FIXTURE_ROWS)
    {
        return Fail("final_count", count);
    }
    if (idx_destroy(g_Handle) != IDX_OK)
    {
        return Fail("destroy", 0);
    }
    if (!RunGroup())
    {
        return 0;
    }
    for (new BATCH_METHOD:method = ELAPSED_CONTROL; method < BATCH_METHOD_COUNT; ++method)
    {
        for (new sample = 0; sample < IDX_BATCH_SAMPLES; ++sample)
        {
            printf("idx-batch-bench: %s,%d,%d,%d,%d", g_MethodName[method], sample,
                FIXTURE_ROWS, ROWS_PER_BATCH, g_Elapsed[method][sample]);
        }
    }
    printf("idx-batch-bench: complete");
    SendRconCommand("exit");
    return 1;
}
