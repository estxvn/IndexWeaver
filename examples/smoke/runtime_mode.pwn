#include "runtime_shared.inc"

#if !defined IDX_RUNTIME_CYCLES
    #define IDX_RUNTIME_CYCLES (3)
#endif
#if !defined IDX_RUNTIME_SECONDS
    #define IDX_RUNTIME_SECONDS (0)
#endif

new g_Mode[IDX_HANDLE_CELLS];
new g_Survivor[IDX_HANDLE_CELLS];
new g_Groups[IDX_HANDLE_CELLS];
new g_SurvivorGroups[IDX_HANDLE_CELLS];

main() {}

stock RunErrorStringCases()
{
    static const expected[][] =
    {
        "OK", "Invalid argument", "Invalid handle", "Wrong owner", "Not found", "Duplicate ID",
        "Occupied index", "Incompatible mode", "Conflict", "Allocation failure", "Capacity limit",
        "Internal error"
    };
    new output[32];
    for (new code = 0; code < sizeof expected; ++code)
    {
        new length = 0;
        while (expected[code][length] != 0)
        {
            ++length;
        }
        for (new i = 0; i < sizeof output; ++i)
        {
            output[i] = 100 + i;
        }
        new IDX_STATUS:status = IDX_STATUS:(-code);
        REQUIRE(idx_error_string(status, output, length) == IDX_ERROR_CAPACITY);
        for (new i = 0; i < sizeof output; ++i)
        {
            REQUIRE(output[i] == 100 + i);
        }
        REQUIRE(idx_error_string(status, output, length + 1) == IDX_OK);
        for (new i = 0; i <= length; ++i)
        {
            REQUIRE(output[i] == expected[code][i]);
        }
        for (new i = length + 1; i < sizeof output; ++i)
        {
            REQUIRE(output[i] == 100 + i);
        }
    }

    for (new i = 0; i < sizeof output; ++i)
    {
        output[i] = 100 + i;
    }
    REQUIRE(idx_error_string(IDX_STATUS:1, output) == IDX_ERROR_INVALID_ARGUMENT);
    REQUIRE(idx_error_string(IDX_STATUS:-12, output) == IDX_ERROR_INVALID_ARGUMENT);
    REQUIRE(idx_error_string(IDX_OK, output, -1) == IDX_ERROR_INVALID_ARGUMENT);
    REQUIRE(idx_error_string(IDX_OK, output, 0) == IDX_ERROR_CAPACITY);
    for (new i = 0; i < sizeof output; ++i)
    {
        REQUIRE(output[i] == 100 + i);
    }
    return 1;
}

stock RunIndexCases()
{
    new version[IDX_VERSION_CELLS] = {91, 92, 93};
    REQUIRE(idx_get_version(version) == IDX_OK && version[IDX_VERSION_FIELD_MAJOR] == 2);
    REQUIRE(version[IDX_VERSION_FIELD_MINOR] == 0 && version[IDX_VERSION_FIELD_PATCH] == 0);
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
    REQUIRE(idx_has(g_Mode, 0, present) == IDX_OK && !present);
    REQUIRE(idx_has_index(g_Mode, 1, present) == IDX_OK && present);
    REQUIRE(idx_has_index(g_Mode, -1, present) == IDX_ERROR_INVALID_ARGUMENT && present);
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
    present = true;
    REQUIRE(idx_has_index(direct, 12, present) == IDX_ERROR_MODE && present);
    REQUIRE(idx_clear(direct) == IDX_OK && idx_shrink(direct) == IDX_OK);
    REQUIRE(idx_count(direct, result) == IDX_OK && result == 0);
    REQUIRE(idx_insert(staging, 55, 7) == IDX_OK);
    REQUIRE(idx_update(staging, 55, 6) == IDX_OK);
    REQUIRE(idx_get_id(staging, 7, result) == IDX_ERROR_NOT_FOUND);
    REQUIRE(idx_swap(g_Mode, staging) == IDX_OK);
    REQUIRE(idx_get(g_Mode, 55, result) == IDX_OK && result == 6);
    REQUIRE(idx_remove_index(g_Mode, 6) == IDX_OK);
    REQUIRE(idx_set(g_Mode, 51, 8) == IDX_OK && idx_remove(g_Mode, 51) == IDX_OK);
    REQUIRE(idx_set(g_Mode, 55, 9) == IDX_OK);
    REQUIRE(idx_destroy(direct) == IDX_OK);
    REQUIRE(idx_destroy(staging) == IDX_OK);

    new cell0 = staging[0], cell1 = staging[1], cell2 = staging[2];
    REQUIRE(idx_destroy(staging) == IDX_ERROR_INVALID_HANDLE);
    REQUIRE(idx_has(staging, 55, present) == IDX_ERROR_INVALID_HANDLE && present);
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

stock RunGroupCases()
{
    new min_cell = -2147483647 - 1, max_cell = 2147483647;
    REQUIRE(idx_group_create(g_Groups) == IDX_OK);
    REQUIRE(idx_validate(g_Groups) == IDX_OK);
    REQUIRE(idx_group_create(g_Groups) == IDX_ERROR_CONFLICT);
    REQUIRE(idx_reserve(g_Groups, 0) == IDX_ERROR_MODE);
    REQUIRE(idx_group_set(g_Groups, min_cell, -401, IDX_UPDATE_ONLY) == IDX_ERROR_NOT_FOUND);
    REQUIRE(idx_group_set(g_Groups, min_cell, -401, IDX_INSERT_ONLY) == IDX_OK);
    REQUIRE(idx_group_set(g_Groups, min_cell, -401, IDX_INSERT_ONLY) == IDX_ERROR_DUPLICATE_ID);
    REQUIRE(idx_group_set(g_Groups, max_cell, -401) == IDX_OK);

    new key = 41, page[2] = {413, 414}, written = 42, total = 43;
    REQUIRE(idx_group_get_key(g_Groups, 0, key) == IDX_ERROR_NOT_FOUND && key == 41);
    REQUIRE(idx_group_get_key(g_Groups, min_cell, key) == IDX_OK && key == -401);
    REQUIRE(idx_group_read(g_Groups, -401, -1, page, sizeof page, written, total) == IDX_ERROR_INVALID_ARGUMENT);
    REQUIRE(idx_group_read(g_Groups, -401, 0, page, -1, written, total) == IDX_ERROR_INVALID_ARGUMENT);
    REQUIRE(idx_group_read(g_Groups, -401, 0, page, sizeof page, written, written) == IDX_ERROR_INVALID_ARGUMENT);
    REQUIRE(idx_group_read(g_Groups, -401, 0, page, sizeof page, page[0], total) == IDX_ERROR_INVALID_ARGUMENT);
    REQUIRE(key == -401 && page[0] == 413 && page[1] == 414 && written == 42 && total == 43);
    REQUIRE(idx_group_read(g_Groups, -402, 0, page, sizeof page, written, total) == IDX_OK);
    REQUIRE(written == 0 && total == 0 && page[0] == 413);
    REQUIRE(idx_group_read(g_Groups, -401, 0, page, 0, written, total) == IDX_OK);
    REQUIRE(written == 0 && total == 2 && page[0] == 413);
    REQUIRE(idx_group_read(g_Groups, -401, max_cell, page, sizeof page, written, total) == IDX_OK);
    REQUIRE(written == 0 && total == 2 && page[0] == 413);
    REQUIRE(idx_group_read(g_Groups, -401, 0, page, 1, written, total) == IDX_OK);
    REQUIRE(written == 1 && total == 2 && page[1] == 414);
    new first_member = page[0];
    REQUIRE(idx_group_read(g_Groups, -401, 1, page, 1, written, total) == IDX_OK);
    REQUIRE(written == 1 && total == 2 && page[1] == 414);
    REQUIRE((first_member == min_cell && page[0] == max_cell) || (first_member == max_cell && page[0] == min_cell));

    REQUIRE(idx_group_set(g_Groups, min_cell, min_cell, IDX_UPDATE_ONLY) == IDX_OK);
    REQUIRE(idx_group_get_key(g_Groups, min_cell, key) == IDX_OK && key == min_cell);
    REQUIRE(idx_group_read(g_Groups, -401, 0, page, sizeof page, written, total) == IDX_OK);
    REQUIRE(written == 1 && total == 1 && page[0] == max_cell && page[1] == 414);
    REQUIRE(idx_remove(g_Groups, max_cell) == IDX_OK);
    REQUIRE(idx_group_read(g_Groups, -401, 0, page, sizeof page, written, total) == IDX_OK);
    REQUIRE(written == 0 && total == 0);

    new stats[IDX_GROUP_STATS_CELLS];
    stats[IDX_STATS_LAYOUT] = 308;
    REQUIRE(idx_get_stats(g_Groups, stats, IDX_STATS_V1_CELLS) == IDX_ERROR_CAPACITY);
    REQUIRE(stats[IDX_STATS_LAYOUT] == 308);
    REQUIRE(idx_get_stats(g_Groups, stats, sizeof stats) == IDX_OK);
    REQUIRE(stats[IDX_STATS_LAYOUT] == IDX_GROUP_STATS_LAYOUT_ID && stats[IDX_STATS_MODE] == IDX_GROUP_STATS_KIND_ID);
    REQUIRE(stats[IDX_STATS_COUNT] == 1 && stats[IDX_GROUP_STATS_GROUP_COUNT] == 1);
    REQUIRE(stats[IDX_GROUP_STATS_MEMBER_SLOTS] >= 1 && stats[IDX_GROUP_STATS_GROUP_SLOTS] >= 1);
    REQUIRE(idx_get(g_Groups, min_cell, key) == IDX_ERROR_MODE);
    REQUIRE(idx_group_get_key(g_Mode, -37, key) == IDX_ERROR_MODE);
    REQUIRE(idx_swap(g_Groups, g_Mode) == IDX_ERROR_MODE);

    new staging[IDX_HANDLE_CELLS];
    REQUIRE(idx_group_create(staging) == IDX_OK);
    REQUIRE(idx_group_set(staging, -801, -903) == IDX_OK);
    REQUIRE(idx_swap(g_Groups, staging) == IDX_OK);
    REQUIRE(idx_group_get_key(g_Groups, -801, key) == IDX_OK && key == -903);
    REQUIRE(idx_group_get_key(staging, min_cell, key) == IDX_OK && key == min_cell);
    REQUIRE(idx_clear(staging) == IDX_OK && idx_shrink(staging) == IDX_OK);
    REQUIRE(idx_count(staging, total) == IDX_OK && total == 0);
    new slot = staging[0], generation_low = staging[1], generation_high = staging[2];
    REQUIRE(idx_destroy(staging) == IDX_OK);
    REQUIRE(staging[0] == slot && staging[1] == generation_low && staging[2] == generation_high);
    REQUIRE(idx_group_get_key(staging, min_cell, key) == IDX_ERROR_INVALID_HANDLE);
    REQUIRE(idx_group_create(staging) == IDX_OK);
    REQUIRE(staging[0] == slot && (staging[1] != generation_low || staging[2] != generation_high));
    REQUIRE(idx_destroy(staging) == IDX_OK);
    print("idx-runtime: group associations passed");
    return 1;
}

forward OnGameModeInit();
public OnGameModeInit()
{
    REQUIRE(RunIndexCases() && RunGroupCases() && RunErrorStringCases());
    print("idx-runtime: gamemode passed");
    REQUIRE(SetTimer("IndexFixtureStep", 120, false));
    return 1;
}

forward OnGameModeExit();
public OnGameModeExit()
{
    new IDX_STATUS:status = idx_validate(g_Mode);
    REQUIRE(status == IDX_OK || status == IDX_ERROR_INTERNAL);
    new key;
    status = idx_group_get_key(g_Groups, -801, key);
    REQUIRE((status == IDX_OK && key == -903) || status == IDX_ERROR_INTERNAL);
    print("idx-runtime: gamemode exit");
    return 1;
}

forward IndexReceiveSurvivor(slot, low, high);
public IndexReceiveSurvivor(slot, low, high)
{
    g_Survivor[0] = slot;
    g_Survivor[1] = low;
    g_Survivor[2] = high;
    new bool:present = true;
    return idx_validate(g_Survivor) == IDX_ERROR_WRONG_OWNER
        && idx_has_index(g_Survivor, 2, present) == IDX_ERROR_WRONG_OWNER && present;
}

forward IndexReceiveSurvivorGroup(slot, low, high);
public IndexReceiveSurvivorGroup(slot, low, high)
{
    g_SurvivorGroups[0] = slot;
    g_SurvivorGroups[1] = low;
    g_SurvivorGroups[2] = high;
    new key = 67;
    return idx_group_get_key(g_SurvivorGroups, -777, key) == IDX_ERROR_WRONG_OWNER && key == 67;
}

forward IndexFixtureStep();
public IndexFixtureStep()
{
    new cycle = CallRemoteFunction("IndexSurvivorCycle", "iiiiii", g_Mode[0], g_Mode[1], g_Mode[2],
                                   g_Groups[0], g_Groups[1], g_Groups[2]);
    REQUIRE(cycle > 0 && cycle <= IDX_RUNTIME_CYCLES);
    if (cycle < IDX_RUNTIME_CYCLES)
    {
        SendRconCommand("gmx");
        return 1;
    }

    REQUIRE(CallRemoteFunction("IndexSurvivorShare", "") == 1);
    REQUIRE(CallRemoteFunction("IndexSurvivorShareGroup", "") == 1);
    new stale[IDX_HANDLE_CELLS], stale_groups[IDX_HANDLE_CELLS];
    for (new i = 0; i < IDX_HANDLE_CELLS; ++i)
    {
        stale[i] = g_Survivor[i];
        stale_groups[i] = g_SurvivorGroups[i];
    }
    SendRconCommand("reloadfs runtime_survivor");
    REQUIRE(idx_validate(stale) == IDX_ERROR_INVALID_HANDLE);
    REQUIRE(idx_validate(stale_groups) == IDX_ERROR_INVALID_HANDLE);
    REQUIRE(CallRemoteFunction("IndexSurvivorShare", "") == 1);
    REQUIRE(CallRemoteFunction("IndexSurvivorShareGroup", "") == 1);
    REQUIRE(idx_validate(g_Survivor) == IDX_ERROR_WRONG_OWNER);
    REQUIRE(g_Survivor[0] == stale[0] && (g_Survivor[1] != stale[1] || g_Survivor[2] != stale[2]));
    REQUIRE(g_SurvivorGroups[0] == stale_groups[0] && (g_SurvivorGroups[1] != stale_groups[1] || g_SurvivorGroups[2] != stale_groups[2]));
    print("idx-runtime: filterscript reload passed");
    return IndexFinish();
}

#if IDX_RUNTIME_SECONDS > 0
#include "runtime_qualification.inc"
#endif

stock IndexFinish()
{
#if IDX_RUNTIME_SECONDS > 0
    REQUIRE(StartQualification());
#else
    print("idx-runtime: complete");
    SendRconCommand("exit");
#endif
    return 1;
}
