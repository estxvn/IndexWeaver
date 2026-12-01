#include <omp_index>

native print(const text[]);
native printf(const format[], {Float,_}:...);
native SendRconCommand(const command[]);
native SetTimer(const function[], interval, bool:repeating);
native CallRemoteFunction(const function[], const format[], {Float,_}:...);
native GetTickCount();

#define REQUIRE(%0) if (!(%0)) return IndexFixtureFail(__line)

stock IndexFixtureFail(line)
{
    printf("idx-runtime: FAIL line %d", line);
    SendRconCommand("exit");
    return 0;
}
