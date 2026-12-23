# memsim: a memory allocator simulator

Compares **first fit**, **best fit** and the **binary buddy system** on fragmentation and speed.
Each allocator manages a real block of memory, with real headers and pointers, and all three
replay exactly the same requests.

## Build and run

Needs CMake 3.16+ and a C++20 compiler. Charts need Python with matplotlib.

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build               # tests

./build/memsim demo                  # watch a tiny heap, step by step
./build/memsim bench                 # full comparison, about a minute
python3 scripts/plot.py              # charts from results/*.csv
./build/memsim trace examples/sample.trace   # your own trace
```

With Visual Studio on Windows, add `--config Release` to the build command; the program is
then `build\Release\memsim.exe`. For a sanitizer build (GCC or Clang), configure with
`-DSANITIZE=ON`.

## How each one works

| | Finds a block by | Allocate | Free |
|---|---|---|---|
| First fit | first free block that is big enough, lowest address first | O(free blocks) | merge O(1); else walk back to keep address order |
| Best fit | smallest free block that is big enough | O(free blocks) | same as first fit |
| Buddy | rounding up to 2^k, then splitting a larger block | O(log heap) | O(log heap) merges |

First fit and best fit share one class (`free_list.cpp`), including splitting and merging, so
the search policy is the only thing that differs. A boundary tag in each header makes merging
with neighbours O(1). Buddy finds a block's partner with one XOR: `buddy = offset ^ size`.

## What is measured

- **Heap need**: the smallest heap that serves every request, divided by peak live bytes.
  This is the fairest single number, because it includes every kind of waste.
- **Internal fragmentation**: space lost inside allocated blocks (headers, padding, rounding).
- **External fragmentation**: `1 - largest free block / total free`. Free memory that exists
  but is in pieces.
- **ns/op**: median time per operation over full replays, with no measurement code inside the loop.
- **steps/alloc, steps/free**: blocks inspected or walked (or buddy splits and merges). Unlike
  time, this does not depend on the machine.

Fragmentation and time use a heap of 2.5x peak live bytes, so that no request fails.

## Workloads

| Name | Pattern |
|---|---|
| `uniform` | 16-4096 B, random lifetimes |
| `small` | mostly 16-256 B, 1 in 50 up to 8 KB |
| `pow2` | exact powers of two, 32-4096 B |
| `mixed` | small long-lived objects between large short-lived buffers |
| `phases` | the size range changes completely every phase |

## Results

200,000 operations per workload, 4 MB live, seed 1, GCC 13 `-O3`, on a shared cloud machine.
Your times will differ; heap need will not.

| Workload | Heap need: first / best / buddy | ns/op: first / best / buddy |
|---|---|---|
| uniform | 1.16 / **1.08** / 1.38 | 1133 / 1427 / **16** |
| small | 1.38 / **1.23** / 1.40 | 2437 / 916 / **15** |
| pow2 | 1.18 / 1.08 / **1.05** | 707 / 255 / **12** |
| mixed | **1.27** / 1.58 / 1.42 | 2563 / 2952 / **14** |
| phases | 1.76 / **1.73** / 2.27 | 1636 / 2305 / **21** |

![Heap need](results/heap_needed.png)
![Scaling](results/scaling.png)

1. **Buddy is far faster and stays flat as the heap grows.** The list allocators slow down
   because they search more free blocks.
2. **Buddy pays in memory.** Rounding up wastes about 25% of allocated space, except when sizes
   are already powers of two; there it needs the least memory of all.
3. **Best fit usually wastes least, but not always.** On `mixed` it needs more than first fit.
   A likely reason is that it drops small long-lived objects into leftovers all over the heap,
   where they stop neighbouring blocks from merging. This is not proven here; a good extension
   would be to plot where the small objects end up.
4. **Best fit can be faster than first fit**, even though it looks like more work. On `small`
   and `pow2` it often meets an exact match and stops, and its free list is easier to search
   (148 steps per allocation against 722 on `small`).

The heap-need ranking in every workload was the same for seeds 1 to 5.

## Limits

- Single-threaded, and the workloads are synthetic. Use `trace` for a recorded one.
- Buddy's block table costs an extra 3.1% of the heap that is **not** in the figures. The list
  allocators' 16-byte headers are included.
- Best fit here scans a list. Real allocators use trees or size classes to avoid that, so its
  *time* is not the best possible.
- Double frees and stray pointers are detected on a best-effort basis only.

## Ideas for extending it

Next fit; best fit with a balanced tree; segregated free lists; a slab layer on top of buddy;
recording a trace from a real program with `LD_PRELOAD`.
