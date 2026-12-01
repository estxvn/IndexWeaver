#include <omp_index>

native printf(const format[], {Float,_}:...);
native SendRconCommand(const command[]);
native SetTimer(const function[], interval, bool:repeating);
native GetTickCount();

#if !defined IDX_BENCH_SIZE
    #define IDX_BENCH_SIZE (1000)
#endif
#if !defined IDX_BENCH_BATCHES
    #define IDX_BENCH_BATCHES (32)
#endif
#if !defined IDX_BENCH_PASSES
    #define IDX_BENCH_PASSES (16)
#endif
#if !defined IDX_BENCH_REPEATS
    #define IDX_BENCH_REPEATS (5)
#endif
#if !defined IDX_BENCH_RUN_LINEAR
    #define IDX_BENCH_RUN_LINEAR (1)
#endif

#define BATCH_CELLS (64)
#define HASH_CELLS (262144)
#define HASH_EMPTY (0)
#define CHECK_MOD (1000003)

#if IDX_BENCH_SIZE < 1 || IDX_BENCH_SIZE > HASH_CELLS / 2
    #error IDX_BENCH_SIZE must fit the benchmark hash table at half capacity
#endif

enum BENCH_METHOD
{
    METHOD_ARRAY,
    METHOD_LINEAR,
    METHOD_BINARY,
    METHOD_HASH,
    METHOD_NATIVE,
    METHOD_BATCH,
    METHOD_COUNT
}

new const g_MethodName[METHOD_COUNT][] =
{
    "pawn_array",
    "pawn_linear",
    "pawn_binary",
    "pawn_hash",
    "native_get",
    "native_get_many"
};

new g_Handle[IDX_HANDLE_CELLS];
new g_Keys[IDX_BENCH_SIZE];
new g_Values[IDX_BENCH_SIZE];
new g_HashKeys[HASH_CELLS];
new g_HashRows[HASH_CELLS];
new g_HashMask, g_ExpectedPass;
new g_Queries[IDX_BENCH_BATCHES][BATCH_CELLS];
new g_Expected[IDX_BENCH_BATCHES][BATCH_CELLS];

main() {}

stock KeyAt(bool:sparse, row)
{
    return sparse ? 10243 + row * 1543 : row;
}

stock PawnHash(key)
{
    new mixed = (key ^ (key >>> 16)) * 0x045D9F3B;
    return (mixed ^ (mixed >>> 16)) & g_HashMask;
}

stock FinishFailure(const stage[], value)
{
    printf("idx-bench: FAIL stage=%s value=%d", stage, value);
    SendRconCommand("exit");
    return 0;
}

stock PrepareFixture(bool:sparse)
{
    new IDX_STATUS:status = idx_create(IDX_DIRECT, g_Handle);
    if (status != IDX_OK)
    {
        return FinishFailure("create", _:status);
    }
    status = idx_reserve(g_Handle, IDX_BENCH_SIZE);
    if (status != IDX_OK)
    {
        return FinishFailure("reserve", _:status);
    }

    new capacity = 1;
    while (capacity < 2 * IDX_BENCH_SIZE)
    {
        capacity *= 2;
    }
    g_HashMask = capacity - 1;
    for (new i = 0; i < capacity; ++i)
    {
        g_HashRows[i] = HASH_EMPTY;
    }
    for (new i = 0; i < IDX_BENCH_SIZE; ++i)
    {
        new key = KeyAt(sparse, i);
        g_Keys[i] = key;
        g_Values[i] = (i * 7) % IDX_BENCH_SIZE;

        new slot = PawnHash(key);
        while (g_HashRows[slot] != HASH_EMPTY)
        {
            slot = (slot + 1) & g_HashMask;
        }
        g_HashKeys[slot] = key;
        g_HashRows[slot] = g_Values[i] + 1;
        status = idx_set(g_Handle, key, g_Values[i], IDX_INSERT_ONLY);
        if (status != IDX_OK)
        {
            return FinishFailure("load", _:status);
        }
    }

    g_ExpectedPass = 0;
    new cursor = 104729;
    for (new batch = 0; batch < IDX_BENCH_BATCHES; ++batch)
    {
        for (new row = 0; row < BATCH_CELLS; ++row)
        {
            cursor = cursor * 1664525 + 1013904223;
            new ordinal = (cursor >>> 1) % IDX_BENCH_SIZE;
            if ((row & 3) == 3)
            {
                g_Queries[batch][row] = KeyAt(sparse, ordinal + IDX_BENCH_SIZE);
                g_Expected[batch][row] = -1;
            }
            else
            {
                g_Queries[batch][row] = KeyAt(sparse, ordinal);
                g_Expected[batch][row] = g_Values[ordinal];
                g_ExpectedPass = (g_ExpectedPass + g_Values[ordinal] + 1) % CHECK_MOD;
            }
        }
    }
    return 1;
}

stock Lookup(BENCH_METHOD:method, key)
{
    switch (method)
    {
        case METHOD_ARRAY:
        {
            if (key < IDX_BENCH_SIZE)
            {
                return g_Values[key];
            }
        }
        case METHOD_LINEAR:
        {
            for (new i = 0; i < IDX_BENCH_SIZE; ++i)
            {
                if (g_Keys[i] == key)
                {
                    return g_Values[i];
                }
            }
        }
        case METHOD_BINARY:
        {
            new left = 0, right = IDX_BENCH_SIZE;
            while (left < right)
            {
                new middle = left + (right - left) / 2;
                if (g_Keys[middle] < key)
                {
                    left = middle + 1;
                }
                else if (g_Keys[middle] > key)
                {
                    right = middle;
                }
                else
                {
                    return g_Values[middle];
                }
            }
        }
        case METHOD_HASH:
        {
            new slot = PawnHash(key);
            while (g_HashRows[slot] != HASH_EMPTY)
            {
                if (g_HashKeys[slot] == key)
                {
                    return g_HashRows[slot] - 1;
                }
                slot = (slot + 1) & g_HashMask;
            }
        }
        case METHOD_NATIVE:
        {
            new value;
            new IDX_STATUS:status = idx_get(g_Handle, key, value);
            if (status == IDX_OK)
            {
                return value;
            }
            if (status != IDX_ERROR_NOT_FOUND)
            {
                FinishFailure("get", _:status);
                return -2;
            }
        }
        default: return -1;
    }
    return -1;
}

stock bool:MethodEnabled(BENCH_METHOD:method, bool:sparse)
{
#if !IDX_BENCH_RUN_LINEAR
    if (method == METHOD_LINEAR)
    {
        return false;
    }
#endif
    return !sparse || method != METHOD_ARRAY;
}

stock ValidateFixture(bool:sparse)
{
    new values[BATCH_CELLS], IDX_STATUS:results[BATCH_CELLS];
    for (new batch = 0; batch < IDX_BENCH_BATCHES; ++batch)
    {
        new IDX_STATUS:status = idx_get_many(g_Handle, BATCH_CELLS, g_Queries[batch], BATCH_CELLS,
                                             values, sizeof values, results, sizeof results);
        if (status != IDX_OK)
        {
            return FinishFailure("validate_batch", _:status);
        }
        for (new row = 0; row < BATCH_CELLS; ++row)
        {
            new expected = g_Expected[batch][row];
            if ((expected < 0 && results[row] != IDX_ERROR_NOT_FOUND) ||
                (expected >= 0 && (results[row] != IDX_OK || values[row] != expected)))
            {
                return FinishFailure("validate_batch_row", row);
            }
            for (new BENCH_METHOD:method = METHOD_ARRAY; method < METHOD_BATCH; ++method)
            {
                if (MethodEnabled(method, sparse) && Lookup(method, g_Queries[batch][row]) != expected)
                {
                    return FinishFailure("validate_point", _:method);
                }
            }
        }
    }
    return 1;
}

stock Measure(BENCH_METHOD:method, bool:sparse, sample)
{
    new checksum = 0, values[BATCH_CELLS], IDX_STATUS:results[BATCH_CELLS];
    new start = GetTickCount();
    for (new pass = 0; pass < IDX_BENCH_PASSES; ++pass)
    {
        for (new batch = 0; batch < IDX_BENCH_BATCHES; ++batch)
        {
            if (method == METHOD_BATCH)
            {
                new IDX_STATUS:status = idx_get_many(g_Handle, BATCH_CELLS,
                                                     g_Queries[batch], BATCH_CELLS,
                                                     values, sizeof values, results, sizeof results);
                if (status != IDX_OK)
                {
                    return FinishFailure("get_many", _:status);
                }
                for (new row = 0; row < BATCH_CELLS; ++row)
                {
                    if (results[row] == IDX_OK)
                    {
                        checksum = (checksum + values[row] + 1) % CHECK_MOD;
                    }
                    else if (results[row] != IDX_ERROR_NOT_FOUND)
                    {
                        return FinishFailure("get_many_result", _:results[row]);
                    }
                }
            }
            else
            {
                for (new row = 0; row < BATCH_CELLS; ++row)
                {
                    new value = Lookup(method, g_Queries[batch][row]);
                    if (value < -1)
                    {
                        return 0;
                    }
                    checksum = (checksum + value + 1) % CHECK_MOD;
                }
            }
        }
    }
    new elapsed = GetTickCount() - start;
    if (checksum != (g_ExpectedPass * IDX_BENCH_PASSES) % CHECK_MOD)
    {
        return FinishFailure("checksum", checksum);
    }
    printf("idx-bench: %d,%s,%d,%d,%d,%d,%d", _:sparse, g_MethodName[method], sample,
           IDX_BENCH_SIZE, IDX_BENCH_PASSES * IDX_BENCH_BATCHES * BATCH_CELLS, elapsed, checksum);
    return 1;
}

forward OnGameModeInit();
public OnGameModeInit()
{
    return SetTimer("RunIndexBenchmark", 100, false);
}

forward RunIndexBenchmark();
public RunIndexBenchmark()
{
    printf("idx-bench: sparse,method,sample,size,queries,elapsed_ms,checksum");
    for (new density = 0; density <= 1; ++density)
    {
        if (!PrepareFixture(bool:density) || !ValidateFixture(bool:density))
        {
            return 0;
        }
        for (new sample = 0; sample < IDX_BENCH_REPEATS; ++sample)
        {
            for (new order = 0; order < _:METHOD_COUNT; ++order)
            {
                new BENCH_METHOD:method = BENCH_METHOD:((order + sample) % _:METHOD_COUNT);
                if (!MethodEnabled(method, bool:density))
                {
                    continue;
                }
                if (!Measure(method, bool:density, sample))
                {
                    return 0;
                }
            }
        }
        new IDX_STATUS:status = idx_destroy(g_Handle);
        if (status != IDX_OK)
        {
            return FinishFailure("destroy", _:status);
        }
    }
    printf("idx-bench: complete");
    SendRconCommand("exit");
    return 1;
}
