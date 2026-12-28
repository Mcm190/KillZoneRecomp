// gow3: parallel copies of guest memory. Streaming a new area uploads 50-400 MB of textures
// and buffers per frame; copied on one thread that is tens of milliseconds (stutter).
#pragma once
#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace Gow3Copy {

/// Runs `task(i)` for every i in [0, count) on the copy threads and the caller; returns when
/// all are done. Runs inline when count is 1, the pool is disabled, or when called from a copy
/// thread (no nesting).
void ParallelFor(std::size_t count, const std::function<void(std::size_t)>& task);

/// True when ParallelFor would split work (more than one thread available).
bool Enabled();

/// Starts `task` on a copy thread now (inline when the pool is disabled). Tasks run in any
/// order and concurrently.
void Async(std::function<void()> task);

/// A small copy for QueueCopy(): `run(item)` does the work on a copy thread.
struct Item {
    void (*run)(const Item&);
    void* context;
    unsigned long long source, destination, size, extra;
};

/// Queues a small copy in the calling thread's batch; the batch is started with Async() once it
/// holds about 512 KiB or 256 items, or by FlushBatch()/WaitAsync(). One wakeup per batch
/// instead of one per copy (thousands of constant buffer copies per frame).
void QueueCopy(const Item& item);

/// Starts the calling thread's batch.
void FlushBatch();

/// Starts the calling thread's batch, then waits until every task passed to Async() so far
/// has finished.
void WaitAsync();

/// Diagnostics, GOW3_COPY_PROBE=1 (with GOW3_FRAME_STATS=1): true when the probe is on.
bool ProbeEnabled();

/// Pages of [address, address + size) that are not in the process's working set, so that a copy
/// touching them takes a page fault each. 0 where the system cannot tell (not Windows).
unsigned long long AbsentPages(unsigned long long address, unsigned long long size);

/// The same count, and `map` gets one byte per 4 KiB page of the range: 1 for a page that is not in
/// the working set.
unsigned long long AbsentMap(unsigned long long address, unsigned long long size,
                             std::vector<unsigned char>& map);

/// Of the pages marked in `map` (AbsentMap of the same range), those that hold only zeros. It reads
/// them, so it is called after the copy.
unsigned long long ZeroPages(unsigned long long address, unsigned long long size,
                             const std::vector<unsigned char>& map);

/// GOW3_COPY_PROBE=1: what is about to be uploaded from [address, address + size) (an image).
/// `kind` and `bytes` are for the census of the frame's uploads: the upload's kind and what it
/// copies (less than `size` when top levels are left out). No `kind`: not in the census.
void ProbeDescribe(unsigned long long address, unsigned long long size, std::string text,
                   std::string kind = {}, unsigned long long bytes = 0);

/// GOW3_COPY_PROBE=1: a copy from [address, address + size) found `absent` of its source pages
/// outside the working set; `zero` of those held only zeros.
void ProbeNote(unsigned long long address, unsigned long long size, unsigned long long absent,
               unsigned long long zero);

/// Prints (when `print`) what the two calls above collected since the last report, the uploads
/// with the most such pages first and at most `lines` of them, and forgets it. Before that, when
/// the uploads described since the last report copy 32 MB or more: their census by kind and the
/// largest of them.
void ProbeReport(bool print, unsigned lines);

/// The Windows page protection of the mapping at `address` (0x400 set = write-combined); 0 where
/// unknown.
unsigned long PageProtection(const void* address);

/// Starts the calling thread's batch and runs `callback` once every task passed to Async() so
/// far has finished (at once when none is pending), on whichever thread finishes last.
/// Callbacks run in the order they were registered.
void AfterCopies(std::function<void()> callback);

} // namespace Gow3Copy
