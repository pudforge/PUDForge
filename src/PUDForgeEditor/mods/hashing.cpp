#include "mods/hashing.h"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <thread>

#include "mods/mod_package.h"

namespace pfe::mods {

std::map<std::filesystem::path, std::string> sha256Files(const std::vector<std::filesystem::path>& files) {
    std::vector<std::filesystem::path> wanted;
    for (const std::filesystem::path& f : files)
        if (std::find(wanted.begin(), wanted.end(), f) == wanted.end()) wanted.push_back(f);
    std::map<std::filesystem::path, std::string> out;
    std::mutex lock;
    std::atomic<size_t> next{0};
    auto work = [&] {
        for (size_t i; (i = next++) < wanted.size();) {
            std::string hex;
            if (!sha256File(wanted[i], hex)) continue;
            std::lock_guard<std::mutex> hold(lock);
            out[wanted[i]] = std::move(hex);
        }
    };
    // (one file is not worth a thread)
    const size_t threads = std::min<size_t>(wanted.size(), std::max(1u, std::thread::hardware_concurrency()));
    if (threads <= 1) {
        work();
        return out;
    }
    std::vector<std::thread> pool;
    for (size_t t = 0; t < threads; ++t) pool.emplace_back(work);
    for (std::thread& t : pool) t.join();
    return out;
}

}  // namespace pfe::mods
