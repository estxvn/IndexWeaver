#define Q_TICK_MS (100)
#define Q_SAMPLE_MS (60000)
#define Q_PAIR_ROWS (16384)
#define Q_GROUP_ROWS (32768)
#define Q_HOT_ROWS (24576)
#define Q_SIDE_GROUPS (64)
#define Q_BATCH (32)
#define Q_PAGE (128)

new q_Pairs[IDX_HANDLE_CELLS], q_Groups[IDX_HANDLE_CELLS], q_Scratch[IDX_HANDLE_CELLS];
new q_PairIndex[Q_PAIR_ROWS], q_MemberGroup[Q_GROUP_ROWS], q_GroupSize[Q_SIDE_GROUPS + 1];
new q_Seen[Q_GROUP_ROWS], q_FullChecks;
new q_Start, q_Ticks, q_Operations, q_Moves, q_Reuses, q_CapacityCycles;
new q_NextSample = Q_SAMPLE_MS, q_LastTick, q_WorstTick, q_WorstGap;

stock QualificationId(row)
{
    return row * 8191 - 1000001;
}

stock QualificationKey(group)
{
    return -300001 - group * 1009;
}

// Each sampled page is checked against the model at the time of its call.
// Only the full synchronous scans below use a snapshot of the entire order.
stock CheckQualificationPage(group, offset, bool:fullScan)
{
    new members[Q_PAGE], written, total;
    new remaining = q_GroupSize[group] - offset;
    new expected = remaining < Q_PAGE ? remaining : Q_PAGE;
    REQUIRE(idx_group_read(q_Groups, QualificationKey(group), offset, members, \
                           sizeof members, written, total) == IDX_OK);
    REQUIRE(total == q_GroupSize[group] && written == expected);
    for (new i = 0; i < written; ++i)
    {
        new encoded = members[i] + 1000001;
        REQUIRE(encoded >= 0 && encoded % 8191 == 0);
        new row = encoded / 8191;
        REQUIRE(row < Q_GROUP_ROWS && q_MemberGroup[row] == group);
        if (fullScan)
        {
            REQUIRE(q_Seen[row] != q_FullChecks);
            q_Seen[row] = q_FullChecks;
        }
    }
    return 1;
}

stock CheckQualificationAll()
{
    ++q_FullChecks;
    new value;
    REQUIRE(idx_count(q_Pairs, value) == IDX_OK && value == Q_PAIR_ROWS);
    REQUIRE(idx_count(q_Groups, value) == IDX_OK && value == Q_GROUP_ROWS);
    for (new row = 0; row < Q_PAIR_ROWS; ++row)
    {
        REQUIRE(idx_get(q_Pairs, QualificationId(row), value) == IDX_OK && value == q_PairIndex[row]);
        REQUIRE(idx_get_id(q_Pairs, value, value) == IDX_OK && value == QualificationId(row));
    }
    for (new group = 0; group <= Q_SIDE_GROUPS; ++group)
    {
        if (q_GroupSize[group] == 0)
        {
            REQUIRE(CheckQualificationPage(group, 0, true));
        }
        for (new offset = 0; offset < q_GroupSize[group]; offset += Q_PAGE)
        {
            REQUIRE(CheckQualificationPage(group, offset, true));
        }
    }
    for (new row = 0; row < Q_GROUP_ROWS; ++row)
    {
        REQUIRE(q_Seen[row] == q_FullChecks);
        REQUIRE(idx_group_get_key(q_Groups, QualificationId(row), value) == IDX_OK && \
                value == QualificationKey(q_MemberGroup[row]));
    }
    return 1;
}

stock ExerciseQualificationPairs()
{
    new ids[Q_BATCH], indices[Q_BATCH], actual[Q_BATCH], IDX_STATUS:statuses[Q_BATCH];
    new first = (q_Ticks * 127) % Q_PAIR_ROWS;
    for (new i = 0; i < Q_BATCH; ++i)
    {
        new row = (first + i) % Q_PAIR_ROWS;
        ids[i] = QualificationId(row);
        indices[i] = q_PairIndex[row] ^ 1;
    }
    new failed;
    REQUIRE(idx_set_many(q_Pairs, Q_BATCH, ids, sizeof ids, indices, sizeof indices, failed, \
                         IDX_UPDATE_ONLY) == IDX_OK && failed == -1);
    REQUIRE(idx_get_many(q_Pairs, Q_BATCH, ids, sizeof ids, actual, sizeof actual, \
                         statuses, sizeof statuses) == IDX_OK);
    for (new i = 0; i < Q_BATCH; ++i)
    {
        REQUIRE(statuses[i] == IDX_OK && actual[i] == indices[i]);
        q_PairIndex[(first + i) % Q_PAIR_ROWS] = indices[i];
    }
    REQUIRE(idx_get_ids_many(q_Pairs, Q_BATCH, indices, sizeof indices, actual, sizeof actual, \
                             statuses, sizeof statuses) == IDX_OK);
    for (new i = 0; i < Q_BATCH; ++i)
    {
        REQUIRE(statuses[i] == IDX_OK && actual[i] == ids[i]);
    }
    new untouched = -8;
    REQUIRE(idx_remove_index(q_Pairs, indices[0]) == IDX_OK);
    REQUIRE(idx_get(q_Pairs, ids[0], untouched) == IDX_ERROR_NOT_FOUND && untouched == -8);
    REQUIRE(idx_insert(q_Pairs, ids[0], indices[0]) == IDX_OK);
    q_Operations += 3 * Q_BATCH + 3;
    return 1;
}

stock ExerciseQualificationGroups()
{
    for (new i = 0; i < 8; ++i)
    {
        new row = (q_Ticks * 67 + i) % Q_GROUP_ROWS;
        new old = q_MemberGroup[row], target = old ? 0 : 1 + (row % Q_SIDE_GROUPS);
        REQUIRE(idx_group_set(q_Groups, QualificationId(row), QualificationKey(target), \
                              IDX_UPDATE_ONLY) == IDX_OK);
        --q_GroupSize[old];
        ++q_GroupSize[target];
        q_MemberGroup[row] = target;
        new actual;
        REQUIRE(idx_group_get_key(q_Groups, QualificationId(row), actual) == IDX_OK && \
                actual == QualificationKey(target));
        // Delete a moved member and reinsert it into the same target group.
        if (i == 0)
        {
            REQUIRE(idx_remove(q_Groups, QualificationId(row)) == IDX_OK);
            REQUIRE(idx_group_get_key(q_Groups, QualificationId(row), actual) == \
                    IDX_ERROR_NOT_FOUND && actual == QualificationKey(target));
            REQUIRE(idx_group_set(q_Groups, QualificationId(row), QualificationKey(target), \
                                  IDX_INSERT_ONLY) == IDX_OK);
        }
    }
    REQUIRE(q_GroupSize[0] > Q_PAGE);
    REQUIRE(CheckQualificationPage(0, (q_Ticks * 51) % q_GroupSize[0], false));
    REQUIRE(CheckQualificationPage(1 + (q_Ticks % Q_SIDE_GROUPS), 0, false));
    q_Moves += 8;
    q_Operations += 8 * 2 + 3 + 2;
    return 1;
}

stock ExerciseQualificationSlots()
{
    for (new i = 0; i < 8; ++i)
    {
        REQUIRE(idx_create(IDX_DIRECT, q_Scratch) == IDX_OK);
        REQUIRE(idx_set(q_Scratch, -1, 1) == IDX_OK && idx_set(q_Scratch, 1, 1) == IDX_OK);
        new count;
        REQUIRE(idx_count(q_Scratch, count) == IDX_OK && count == 2);
        new stale[IDX_HANDLE_CELLS];
        for (new cell = 0; cell < IDX_HANDLE_CELLS; ++cell)
        {
            stale[cell] = q_Scratch[cell];
        }
        REQUIRE(idx_destroy(q_Scratch) == IDX_OK && idx_group_create(q_Scratch) == IDX_OK);
        REQUIRE(q_Scratch[0] == stale[0] && \
                (q_Scratch[1] != stale[1] || q_Scratch[2] != stale[2]));
        REQUIRE(idx_validate(stale) == IDX_ERROR_INVALID_HANDLE);
        REQUIRE(idx_group_set(q_Scratch, -1, -7) == IDX_OK && \
                idx_group_set(q_Scratch, 1, -7) == IDX_OK && \
                idx_group_set(q_Scratch, -1, 7, IDX_UPDATE_ONLY) == IDX_OK);
        REQUIRE(idx_destroy(q_Scratch) == IDX_OK && idx_validate(q_Scratch) == IDX_ERROR_INVALID_HANDLE);
    }
    q_Reuses += 8;
    q_Operations += 8 * 12;
    return 1;
}

stock ExerciseQualificationCapacity()
{
    new pairs[IDX_HANDLE_CELLS], groups[IDX_HANDLE_CELLS];
    REQUIRE(idx_create(IDX_BIJECTIVE, pairs) == IDX_OK && idx_group_create(groups) == IDX_OK);
    REQUIRE(idx_reserve(pairs, 4096) == IDX_OK);
    for (new i = 0; i < 1024; ++i)
    {
        REQUIRE(idx_insert(pairs, QualificationId(i), i) == IDX_OK);
        REQUIRE(idx_group_set(groups, QualificationId(i), -1, IDX_INSERT_ONLY) == IDX_OK);
    }
    new pairBefore[IDX_STATS_V1_CELLS], groupBefore[IDX_GROUP_STATS_CELLS];
    REQUIRE(idx_get_stats(pairs, pairBefore, sizeof pairBefore) == IDX_OK);
    REQUIRE(idx_get_stats(groups, groupBefore, sizeof groupBefore) == IDX_OK);
    for (new i = 32; i < 1024; ++i)
    {
        REQUIRE(idx_remove(pairs, QualificationId(i)) == IDX_OK);
        REQUIRE(idx_remove(groups, QualificationId(i)) == IDX_OK);
    }
    REQUIRE(idx_shrink(pairs) == IDX_OK && idx_shrink(groups) == IDX_OK);
    new pairAfter[IDX_STATS_V1_CELLS], groupAfter[IDX_GROUP_STATS_CELLS];
    REQUIRE(idx_get_stats(pairs, pairAfter, sizeof pairAfter) == IDX_OK);
    REQUIRE(idx_get_stats(groups, groupAfter, sizeof groupAfter) == IDX_OK);
    REQUIRE(pairAfter[IDX_STATS_COUNT] == 32 && groupAfter[IDX_STATS_COUNT] == 32);
    REQUIRE(pairAfter[IDX_STATS_BYTES_HIGH] == 0 && groupAfter[IDX_STATS_BYTES_HIGH] == 0);
    REQUIRE(pairAfter[IDX_STATS_BYTES_LOW] < pairBefore[IDX_STATS_BYTES_LOW] && \
            groupAfter[IDX_STATS_BYTES_LOW] < groupBefore[IDX_STATS_BYTES_LOW]);
    for (new i = 0; i < 32; ++i)
    {
        new actual;
        REQUIRE(idx_get_id(pairs, i, actual) == IDX_OK && actual == QualificationId(i));
        REQUIRE(idx_group_get_key(groups, QualificationId(i), actual) == IDX_OK && actual == -1);
    }
    REQUIRE(idx_destroy(pairs) == IDX_OK && idx_destroy(groups) == IDX_OK);
    ++q_CapacityCycles;
    q_Operations += 2 * (1024 + 992 + 32) + 11;
    return 1;
}

stock ReportQualification(elapsed)
{
    new pairs[IDX_STATS_V1_CELLS], groups[IDX_GROUP_STATS_CELLS];
    REQUIRE(idx_get_stats(q_Pairs, pairs, sizeof pairs) == IDX_OK && pairs[IDX_STATS_COUNT] == Q_PAIR_ROWS);
    REQUIRE(idx_get_stats(q_Groups, groups, sizeof groups) == IDX_OK && groups[IDX_STATS_COUNT] == Q_GROUP_ROWS);
    REQUIRE(pairs[IDX_STATS_BYTES_HIGH] == 0 && groups[IDX_STATS_BYTES_HIGH] == 0);
    printf("idx-qualification: sample elapsed_ms=%d ticks=%d operations=%d moves=%d reuses=%d capacity=%d checks=%d hot=%d tick_ms=%d gap_ms=%d pairs_bytes=%d groups_bytes=%d",
           elapsed, q_Ticks, q_Operations, q_Moves, q_Reuses, q_CapacityCycles, q_FullChecks,
           q_GroupSize[0], q_WorstTick, q_WorstGap, pairs[IDX_STATS_BYTES_LOW], groups[IDX_STATS_BYTES_LOW]);
    q_WorstTick = 0;
    q_WorstGap = 0;
    return 1;
}

forward IndexFixtureSoak();
public IndexFixtureSoak()
{
    new tickStarted = GetTickCount();
    new elapsed = tickStarted - q_Start, gap = tickStarted - q_LastTick;
    if (gap > q_WorstGap)
    {
        q_WorstGap = gap;
    }
    q_LastTick = tickStarted;
    if (elapsed >= 1000 * IDX_RUNTIME_SECONDS)
    {
        REQUIRE(CheckQualificationAll());
        REQUIRE(ReportQualification(elapsed));
        printf("idx-runtime: soak complete seconds=%d operations=%d", elapsed / 1000, q_Operations);
        REQUIRE(idx_destroy(q_Pairs) == IDX_OK && idx_destroy(q_Groups) == IDX_OK);
        REQUIRE(idx_validate(q_Pairs) == IDX_ERROR_INVALID_HANDLE && \
                idx_validate(q_Groups) == IDX_ERROR_INVALID_HANDLE);
        print("idx-runtime: complete");
        SendRconCommand("exit");
        return 1;
    }
    ++q_Ticks;
    REQUIRE(ExerciseQualificationPairs() && ExerciseQualificationGroups() && ExerciseQualificationSlots());
    if (q_Ticks == 1 || q_Ticks % 256 == 0)
    {
        REQUIRE(ExerciseQualificationCapacity());
    }
    new bool:sampleDue = elapsed >= q_NextSample;
    if (sampleDue)
    {
        REQUIRE(CheckQualificationAll());
    }
    new tickDuration = GetTickCount() - tickStarted;
    if (tickDuration > q_WorstTick)
    {
        q_WorstTick = tickDuration;
    }
    if (sampleDue)
    {
        REQUIRE(ReportQualification(elapsed));
        q_NextSample += Q_SAMPLE_MS;
    }
    return 1;
}

stock StartQualification()
{
    REQUIRE(idx_create(IDX_BIJECTIVE, q_Pairs) == IDX_OK && idx_group_create(q_Groups) == IDX_OK);
    REQUIRE(idx_reserve(q_Pairs, Q_PAIR_ROWS) == IDX_OK);
    for (new row = 0; row < Q_PAIR_ROWS; ++row)
    {
        q_PairIndex[row] = row * 2;
        REQUIRE(idx_insert(q_Pairs, QualificationId(row), q_PairIndex[row]) == IDX_OK);
    }
    for (new row = 0; row < Q_GROUP_ROWS; ++row)
    {
        new group = row < Q_HOT_ROWS ? 0 : 1 + (row % Q_SIDE_GROUPS);
        q_MemberGroup[row] = group;
        ++q_GroupSize[group];
        REQUIRE(idx_group_set(q_Groups, QualificationId(row), QualificationKey(group), \
                              IDX_INSERT_ONLY) == IDX_OK);
    }
    REQUIRE(CheckQualificationAll());
    q_Start = GetTickCount();
    q_LastTick = q_Start;
    printf("idx-qualification: begin profile=1 pair_rows=%d group_rows=%d tick_ms=%d sample_ms=%d",
           Q_PAIR_ROWS, Q_GROUP_ROWS, Q_TICK_MS, Q_SAMPLE_MS);
    REQUIRE(ReportQualification(0));
    REQUIRE(SetTimer("IndexFixtureSoak", Q_TICK_MS, true));
    return 1;
}
