#include "runtime_shared.inc"

new g_Owned[IDX_HANDLE_CELLS];
new g_PreviousMode[IDX_HANDLE_CELLS];
new g_OwnedGroups[IDX_HANDLE_CELLS];
new g_PreviousGroups[IDX_HANDLE_CELLS];
new g_Visits;

forward OnFilterScriptInit();
public OnFilterScriptInit()
{
    REQUIRE(idx_create(IDX_BIJECTIVE, g_Owned) == IDX_OK);
    REQUIRE(idx_set(g_Owned, -487, 2) == IDX_OK);
    REQUIRE(idx_group_create(g_OwnedGroups) == IDX_OK);
    REQUIRE(idx_group_set(g_OwnedGroups, -777, -778) == IDX_OK);
    print("idx-runtime: survivor load");
    return 1;
}

forward OnFilterScriptExit();
public OnFilterScriptExit()
{
    new value;
    new IDX_STATUS:status = idx_get(g_Owned, -487, value);
    REQUIRE((status == IDX_OK && value == 2) || status == IDX_ERROR_INTERNAL);
    status = idx_group_get_key(g_OwnedGroups, -777, value);
    REQUIRE((status == IDX_OK && value == -778) || status == IDX_ERROR_INTERNAL);
    print("idx-runtime: survivor unload");
    return 1;
}

forward IndexSurvivorCycle(slot, low, high, group_slot, group_low, group_high);
public IndexSurvivorCycle(slot, low, high, group_slot, group_low, group_high)
{
    new value;
    REQUIRE(idx_get(g_Owned, -487, value) == IDX_OK && value == 2);
    REQUIRE(idx_group_get_key(g_OwnedGroups, -777, value) == IDX_OK && value == -778);
    if (g_Visits > 0)
    {
        REQUIRE(idx_validate(g_PreviousMode) == IDX_ERROR_INVALID_HANDLE);
        REQUIRE(idx_validate(g_PreviousGroups) == IDX_ERROR_INVALID_HANDLE);
        printf("idx-runtime: survivor reset %d", g_Visits);
    }

    g_PreviousMode[0] = slot;
    g_PreviousMode[1] = low;
    g_PreviousMode[2] = high;
    REQUIRE(idx_validate(g_PreviousMode) == IDX_ERROR_WRONG_OWNER);
    g_PreviousGroups[0] = group_slot;
    g_PreviousGroups[1] = group_low;
    g_PreviousGroups[2] = group_high;
    REQUIRE(idx_group_get_key(g_PreviousGroups, -801, value) == IDX_ERROR_WRONG_OWNER && value == -778);
    return ++g_Visits;
}

forward IndexSurvivorShare();
public IndexSurvivorShare()
{
    return CallRemoteFunction("IndexReceiveSurvivor", "iii", g_Owned[0], g_Owned[1], g_Owned[2]);
}

forward IndexSurvivorShareGroup();
public IndexSurvivorShareGroup()
{
    return CallRemoteFunction("IndexReceiveSurvivorGroup", "iii", g_OwnedGroups[0], g_OwnedGroups[1], g_OwnedGroups[2]);
}
