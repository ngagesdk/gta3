#include "ng_memory_headroom.h"
#include <cstdio>

int main()
{
    const int K = 1024;
    int failures = 0;
    if(NgMemoryGrowth(6000*K, 6000*K, 3000*K, 9000*K, 1000*K) != 2000*K) failures++;
    if(NgMemoryGrowth(7000*K, 6000*K, 3000*K, 9000*K, 1000*K) != 1000*K) failures++;
    if(NgMemoryGrowth(5000*K, 6000*K, 3000*K, 9000*K, 1000*K) != 2000*K) failures++;
    if(NgMemoryGrowth(8900*K, 8900*K, 3000*K, 9000*K, 1000*K) != 100*K) failures++;
    if(NgMemoryGrowth(9000*K, 9000*K, 3000*K, 9000*K, 1000*K) != 0) failures++;
    if(NgMemoryGrowth(6000*K, 6000*K, 1000*K, 9000*K, 1000*K) != 0) failures++;
    if(NgMemoryGrowth(8000*K, 6000*K, 2000*K, 9000*K, 1000*K) != 0) failures++;
    if(NgMemoryGrowth(6000*K, 6000*K, -1, 9000*K, 1000*K) != 0) failures++;
    if(NgMemoryEstimatedGrowth(6000*K, 6000*K, 3000*K, 9000*K, 1000*K, 6500*K, true, false) != 2000*K) failures++;
    if(NgMemoryEstimatedGrowth(6000*K, 6000*K, 0, 9000*K, 1000*K, 6500*K, false, false) != 500*K) failures++;
    if(NgMemoryEstimatedGrowth(7000*K, 6000*K, 0, 9000*K, 1000*K, 6500*K, false, false) != 0) failures++;
    if(NgMemoryEstimatedGrowth(6000*K, 6000*K, 3000*K, 9000*K, 1000*K, 6500*K, true, true) != 0) failures++;
    const unsigned budget = 3000*K;
    if(NgMemoryRecoverBudget(budget, 832*K, 320*K, true, true, false) != budget + 32*K) failures++;
    if(NgMemoryRecoverBudget(budget, 832*K-1, 320*K, true, true, false) != budget) failures++;
    if(NgMemoryRecoverBudget(budget, 832*K, 320*K, false, true, false) != budget) failures++;
    if(NgMemoryRecoverBudget(budget, 832*K, 320*K, true, false, false) != budget) failures++;
    if(NgMemoryRecoverBudget(budget, 832*K, 320*K, true, true, true) != budget) failures++;
    if(NgMemoryRecoverBudget(5*1024*K-1, 832*K, 320*K, true, true, false) != 5*1024*K) failures++;
    std::printf(failures ? "FAILED %d\n" : "ALL PASS\n", failures);
    return failures != 0;
}
