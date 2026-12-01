#include "runtime_shared.inc"

#if !defined IDX_RUNTIME_CYCLES
    #define IDX_RUNTIME_CYCLES (3)
#endif
#if !defined IDX_RUNTIME_SECONDS
    #define IDX_RUNTIME_SECONDS (0)
#endif

new g_Mode[IDX_HANDLE_CELLS];
new g_Survivor[IDX_HANDLE_CELLS];

main() {}

stock RunIndexCases()
{
    new version[IDX_VERSION_CELLS];
    REQUIRE(idx_get_version(version) == IDX_OK && version[IDX_VERSION_FIELD_MAJOR] == 2);
    REQUIRE(idx_create(IDX_BIJECTIVE, g_Mode) == IDX_OK);
    REQUIRE(idx_create(IDX_DIRECT, g_Mode) == IDX_ERROR_CONFLICT);
    REQUIRE(idx_validate(g_Mode) == IDX_OK);
    REQUIRE(idx_reserve(g_Mode, 32) == IDX_OK);
    REQUIRE(idx_insert(g_Mode, -37, 1) == IDX_OK);
    REQUIRE(idx_insert(g_Mode, -37, 1) == IDX_ERROR_DUPLICATE_ID);
    REQUIRE(idx_insert(g_Mode, 77, 1) == IDX_ERROR_OCCUPIED_INDEX);
    REQUIRE(idx_set(g_Mode, 11, 2) == IDX_OK);
    REQUIRE(idx_update(g_Mode, 77, 3) == IDX_ERROR_NOT_FOUND);

    new result = 95;
    REQUIRE(idx_get(g_Mode, 0, result) == IDX_ERROR_NOT_FOUND && result == 95);
    REQUIRE(idx_get(g_Mode, -37, result) == IDX_OK && result == 1);
    REQUIRE(idx_get_id(g_Mode, 1, result) == IDX_OK && result == -37);
    new bool:present;
    REQUIRE(idx_has(g_Mode, -37, present) == IDX_OK && present);
    REQUIRE(idx_has_index(g_Mode, 3, present) == IDX_OK && !present);
    REQUIRE(idx_remove_if(g_Mode, -37, 2) == IDX_ERROR_CONFLICT);
    REQUIRE(idx_compare_exchange(g_Mode, -37, 1, 2) == IDX_ERROR_OCCUPIED_INDEX);
    REQUIRE(idx_compare_exchange(g_Mode, 11, 2, 3) == IDX_OK);

    new ids[] = {-37, 11};
    new indices[] = {3, 1};
    new failed = 80;
    REQUIRE(idx_set_many(g_Mode, 2, ids, sizeof ids, indices, 1, failed) == IDX_ERROR_CAPACITY);
    REQUIRE(failed == 80);
    REQUIRE(idx_set_many(g_Mode, 2, ids, sizeof ids, indices, sizeof indices, failed) == IDX_OK);
    REQUIRE(failed == -1);
    indices[1] = 3;
    REQUIRE(idx_set_many(g_Mode, 2, ids, sizeof ids, indices, sizeof indices, failed) == IDX_ERROR_OCCUPIED_INDEX);
    REQUIRE(failed == 1);

    new lookup_ids[] = {11, 0, -37};
    new lookup_indices[] = {31, 32, 33};
    new IDX_STATUS:results[3];
    new IDX_STATUS:read_status = idx_get_many(g_Mode, 3, lookup_ids, sizeof lookup_ids,
                                             lookup_ids, sizeof lookup_ids, results, sizeof results);
    REQUIRE(read_status == IDX_ERROR_INVALID_ARGUMENT);
    REQUIRE(lookup_ids[0] == 11 && lookup_ids[1] == 0 && lookup_ids[2] == -37);
    read_status = idx_get_many(g_Mode, 3, lookup_ids, sizeof lookup_ids,
                              lookup_indices, sizeof lookup_indices, results, sizeof results);
    REQUIRE(read_status == IDX_OK);
    REQUIRE(results[0] == IDX_OK && results[1] == IDX_ERROR_NOT_FOUND && results[2] == IDX_OK);
    REQUIRE(lookup_indices[0] == 1 && lookup_indices[1] == 32 && lookup_indices[2] == 3);
    read_status = idx_get_ids_many(g_Mode, 3, lookup_indices, sizeof lookup_indices,
                                  lookup_ids, sizeof lookup_ids, results, sizeof results);
    REQUIRE(read_status == IDX_OK);
    REQUIRE(lookup_ids[0] == 11 && lookup_ids[1] == 0 && lookup_ids[2] == -37);

    new stats[IDX_STATS_V1_CELLS];
    REQUIRE(idx_get_stats(g_Mode, stats, sizeof stats) == IDX_OK);
    REQUIRE(stats[IDX_STATS_LAYOUT] == 1 && stats[IDX_STATS_COUNT] == 2);
    REQUIRE(stats[IDX_STATS_FORWARD_SLOTS] > 0 && stats[IDX_STATS_REVERSE_SLOTS] > 0);
    REQUIRE(idx_remove_many(g_Mode, 3, lookup_ids, sizeof lookup_ids, failed) == IDX_ERROR_NOT_FOUND);
    REQUIRE(failed == 1 && idx_get(g_Mode, -37, result) == IDX_OK && result == 3);
    REQUIRE(idx_remove_many(g_Mode, 2, ids, sizeof ids, failed) == IDX_OK && failed == -1);
    REQUIRE(idx_count(g_Mode, result) == IDX_OK && result == 0);

    new staging[IDX_HANDLE_CELLS], direct[IDX_HANDLE_CELLS];
    REQUIRE(idx_create(IDX_BIJECTIVE, staging) == IDX_OK);
    REQUIRE(idx_create(IDX_DIRECT, direct) == IDX_OK);
    REQUIRE(idx_swap(g_Mode, direct) == IDX_ERROR_MODE);
    REQUIRE(idx_get_id(direct, 3, result) == IDX_ERROR_MODE);
    REQUIRE(idx_set(direct, -9, 12) == IDX_OK && idx_set(direct, -8, 12) == IDX_OK);
    REQUIRE(idx_clear(direct) == IDX_OK && idx_shrink(direct) == IDX_OK);
    REQUIRE(idx_count(direct, result) == IDX_OK && result == 0);
    REQUIRE(idx_insert(staging, 55, 7) == IDX_OK);
    REQUIRE(idx_swap(g_Mode, staging) == IDX_OK);
    REQUIRE(idx_get(g_Mode, 55, result) == IDX_OK && result == 7);
    REQUIRE(idx_remove_index(g_Mode, 7) == IDX_OK);
    REQUIRE(idx_set(g_Mode, 51, 8) == IDX_OK && idx_remove(g_Mode, 51) == IDX_OK);
    REQUIRE(idx_set(g_Mode, 55, 9) == IDX_OK);
    REQUIRE(idx_destroy(direct) == IDX_OK);
    REQUIRE(idx_destroy(staging) == IDX_OK);

    new cell0 = staging[0], cell1 = staging[1], cell2 = staging[2];
    REQUIRE(idx_destroy(staging) == IDX_ERROR_INVALID_HANDLE);
    REQUIRE(staging[0] == cell0 && staging[1] == cell1 && staging[2] == cell2);
    REQUIRE(idx_create(IDX_BIJECTIVE, staging) == IDX_OK);
    REQUIRE(idx_destroy(staging) == IDX_OK);
    REQUIRE(staging[0] == cell0 && (staging[1] != cell1 || staging[2] != cell2));
    new message[16];
    REQUIRE(idx_error_string(IDX_OK, message) == IDX_OK && message[0] == 'O');
    REQUIRE(idx_error_string(IDX_ERROR_ALLOCATION, message, 1) == IDX_ERROR_CAPACITY);
    REQUIRE(message[0] == 'O');
    return 1;
}

forward OnGameModeInit();
public OnGameModeInit()
{
    REQUIRE(RunIndexCases());
    print("idx-runtime: gamemode passed");
    REQUIRE(SetTimer("IndexFixtureStep", 120, false));
    return 1;
}

forward OnGameModeExit();
public OnGameModeExit()
{
    new IDX_STATUS:status = idx_validate(g_Mode);
    REQUIRE(status == IDX_OK || status == IDX_ERROR_INTERNAL);
    print("idx-runtime: gamemode exit");
    return 1;
}

forward IndexReceiveSurvivor(slot, low, high);
public IndexReceiveSurvivor(slot, low, high)
{
    g_Survivor[0] = slot;
    g_Survivor[1] = low;
    g_Survivor[2] = high;
    return idx_validate(g_Survivor) == IDX_ERROR_WRONG_OWNER;
}

forward IndexFixtureStep();
public IndexFixtureStep()
{
    new cycle = CallRemoteFunction("IndexSurvivorCycle", "iii", g_Mode[0], g_Mode[1], g_Mode[2]);
    REQUIRE(cycle > 0 && cycle <= IDX_RUNTIME_CYCLES);
    if (cycle < IDX_RUNTIME_CYCLES)
    {
        SendRconCommand("gmx");
        return 1;
    }

    REQUIRE(CallRemoteFunction("IndexSurvivorShare", "") == 1);
    new stale[IDX_HANDLE_CELLS];
    for (new i = 0; i < IDX_HANDLE_CELLS; ++i)
    {
        stale[i] = g_Survivor[i];
    }
    SendRconCommand("reloadfs runtime_survivor");
    REQUIRE(idx_validate(stale) == IDX_ERROR_INVALID_HANDLE);
    REQUIRE(CallRemoteFunction("IndexSurvivorShare", "") == 1);
    REQUIRE(idx_validate(g_Survivor) == IDX_ERROR_WRONG_OWNER);
    REQUIRE(g_Survivor[0] == stale[0] && (g_Survivor[1] != stale[1] || g_Survivor[2] != stale[2]));
    print("idx-runtime: filterscript reload passed");
    return IndexFinish();
}

#if IDX_RUNTIME_SECONDS > 0
new g_Soak[IDX_HANDLE_CELLS], g_Start, g_Operations, g_NextSample = 60000;
forward IndexFixtureSoak();
public IndexFixtureSoak()
{
    new elapsed = GetTickCount() - g_Start;
    if (elapsed >= 1000 * IDX_RUNTIME_SECONDS)
    {
        printf("idx-runtime: soak complete seconds=%d operations=%d", elapsed / 1000, g_Operations);
        print("idx-runtime: complete");
        SendRconCommand("exit");
        return 1;
    }
    new ids[] = {-1, 1, 2, 3}, indices[] = {1, 2, 3, 4};
    for (new i = 0; i < 32; ++i)
    {
        new failed, found;
        REQUIRE(idx_create(IDX_BIJECTIVE, g_Soak) == IDX_OK);
        REQUIRE(idx_set_many(g_Soak, 4, ids, sizeof ids, indices, sizeof indices, failed) == IDX_OK);
        REQUIRE(idx_get_id(g_Soak, 1, found) == IDX_OK && found == -1);
        REQUIRE(idx_set(g_Soak, -1, 0) == IDX_OK);
        REQUIRE(idx_remove_many(g_Soak, 4, ids, sizeof ids, failed) == IDX_OK);
        REQUIRE(idx_destroy(g_Soak) == IDX_OK);
        REQUIRE(idx_validate(g_Soak) == IDX_ERROR_INVALID_HANDLE);
        g_Operations += 7;
    }
    if (elapsed >= g_NextSample)
    {
        printf("idx-runtime: soak elapsed=%d operations=%d", elapsed, g_Operations);
        g_NextSample += 60000;
    }
    return 1;
}
#endif

stock IndexFinish()
{
#if IDX_RUNTIME_SECONDS > 0
    g_Start = GetTickCount();
    REQUIRE(SetTimer("IndexFixtureSoak", 100, true));
#else
    print("idx-runtime: complete");
    SendRconCommand("exit");
#endif
    return 1;
}
