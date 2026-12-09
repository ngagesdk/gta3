#include "ng_collision_steps.h"
#include <cstdio>

int main()
{
    int failures = 0;
    for(int requested = 1; requested <= 300; requested++) {
        int expected = requested < 3 ? requested : 3;
        if(NgCollisionSteps(requested, true, 3) != expected ||
           NgCollisionSteps(requested, false, 3) != requested)
            failures++;
    }
    if(NgCollisionSteps(7, true, 5) != 5 || NgCollisionSteps(4, true, 5) != 4)
        failures++;
    std::printf(failures ? "FAILED %d\n" : "ALL PASS\n", failures);
    return failures != 0;
}
