#ifndef NG_MEMORY_HEADROOM_H
#define NG_MEMORY_HEADROOM_H

// A sample only credits heap growth that can fit below both the executable's
// heap maximum and the system reserve. Heap growth since the sample consumes
// the sampled free RAM; shrinking the heap is not credited until resampling.
static inline int
NgMemoryGrowth(int heapSize, int sampleHeapSize, int freeRam, int heapLimit, int systemReserve)
{
    if(heapSize < 0 || sampleHeapSize < 0 || freeRam < 0 || heapLimit <= heapSize || systemReserve < 0)
        return 0;
    int growth = heapLimit - heapSize;
    int spent = heapSize > sampleHeapSize ? heapSize - sampleHeapSize : 0;
    int available = freeRam > systemReserve ? freeRam - systemReserve : 0;
    available = available > spent ? available - spent : 0;
    return growth < available ? growth : available;
}

static inline int
NgMemoryEstimatedGrowth(int heapSize, int sampleHeapSize, int freeRam, int heapLimit, int systemReserve,
                        int fallbackCeiling, bool measured, bool failureCooldown)
{
    if(failureCooldown)
        return 0;
    if(measured)
        return NgMemoryGrowth(heapSize, sampleHeapSize, freeRam, heapLimit, systemReserve);
    return heapSize >= 0 && fallbackCeiling > heapSize ? fallbackCeiling - heapSize : 0;
}

static inline unsigned
NgMemoryRecoverBudget(unsigned budget, int room, int reserve, bool fresh, bool measured, bool failureCooldown)
{
    const unsigned maximum = 5 * 1024 * 1024;
    const unsigned step = 32 * 1024;
    if(!fresh || !measured || failureCooldown || room < reserve + 512 * 1024 || budget >= maximum)
        return budget;
    return budget > maximum - step ? maximum : budget + step;
}

#endif
