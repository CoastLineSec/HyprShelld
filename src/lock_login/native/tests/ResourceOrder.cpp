#include "src/defines.hpp"
#include <hyprgraphics/resource/resources/AsyncResource.hpp>
#include <chrono>
#include <functional>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

// Compile the actual native enqueue body; replace only its event-loop/GPU
// surroundings. These are the four qualified immediate/deferred order cases.
static void require(bool value) { if (!value) throw std::runtime_error("Native resource ordering regression"); }
class IWidget {};
namespace Log {
constexpr int ERR = 0;
struct Logger { template <typename... Args> void log(Args&&...) { require(false); } };
inline Logger loggerStorage;
inline Logger* logger = &loggerStorage;
}
struct MainLoop {
    std::vector<std::function<void()>> callbacks;
    template <typename Callback> void addTimer(std::chrono::milliseconds delay, Callback callback, void* data) {
        require(delay == std::chrono::milliseconds(0));
        callbacks.emplace_back([callback, data] { callback(nullptr, data); });
    }
    void drain() { for (const auto& callback : std::exchange(callbacks, {})) callback(); }
};
inline MainLoop* g_pHyprlock = nullptr;
struct Gatherer {
    bool immediate = true;
    std::function<void(const ASP<IAsyncResource>&)> beforeWork;
    void enqueue(const ASP<IAsyncResource>& resource) {
        beforeWork(resource);
        if (immediate) {
            resource->render();
            resource->m_ready = true;
            resource->m_events.finished.emit();
        }
    }
};
class CAsyncResourceManager {
public:
    std::mutex m_resourcesMutex;
    std::unordered_map<ResourceID, std::pair<ASP<IAsyncResource>, std::vector<AWP<IWidget>>>> m_resources;
    Gatherer m_gatherer;
    std::vector<ResourceID> completed;
    void enqueue(ResourceID, const ASP<IAsyncResource>&, const AWP<IWidget>&);
    void onResourceFinished(ResourceID id) {
        std::lock_guard lock(m_resourcesMutex);
        require(m_resources.contains(id));
        require(m_resources.at(id).first->m_ready);
        completed.push_back(id);
        m_resources.erase(id);
    }
};
inline CAsyncResourceManager* g_asyncResourceManager = nullptr;
#include "hsd_resource_enqueue_body.inc"
struct Resource : IAsyncResource { int renders = 0; void render() override { ++renders; } };
struct Fixture {
    MainLoop loop;
    CAsyncResourceManager manager;
    Fixture() {
        g_pHyprlock = &loop;
        g_asyncResourceManager = &manager;
        manager.m_gatherer.beforeWork = [&](const auto& resource) {
            require(manager.m_resourcesMutex.try_lock());
            std::lock_guard lock(manager.m_resourcesMutex, std::adopt_lock);
            bool recorded = false;
            for (const auto& [id, pending] : manager.m_resources) recorded |= pending.first == resource;
            require(recorded);
        };
    }
    ~Fixture() { g_pHyprlock = nullptr; g_asyncResourceManager = nullptr; }
};
int main() {
    try {
        for (const int count : {1, 2}) {
            Fixture f;
            for (int i = 0; i < count; ++i) {
                auto resource = makeAtomicShared<Resource>();
                f.manager.enqueue(11 + i, resource, nullptr);
                require(resource->renders == 1);
            }
            require(f.loop.callbacks.size() == size_t(count) && f.manager.completed.empty());
            require(f.manager.m_resources.size() == size_t(count));
            f.loop.drain();
            require(f.manager.completed.size() == size_t(count) && f.manager.m_resources.empty());
            for (int i = 0; i < count; ++i) require(f.manager.completed[i] == ResourceID(11 + i));
            f.loop.drain();
            require(f.manager.completed.size() == size_t(count));
        }
        {
            Fixture f;
            f.manager.m_gatherer.immediate = false;
            auto resource = makeAtomicShared<Resource>();
            f.manager.enqueue(33, resource, nullptr);
            require(f.loop.callbacks.empty() && f.manager.m_resources.contains(33));
            resource->render(); resource->m_ready = true; resource->m_events.finished.emit();
            require(f.loop.callbacks.size() == 1);
            f.loop.drain();
            require(f.manager.completed == std::vector<ResourceID>{33} && f.manager.m_resources.empty());
        }
        {
            Fixture f;
            g_pHyprlock = nullptr;
            auto resource = makeAtomicShared<Resource>();
            f.manager.enqueue(44, resource, nullptr);
            require(resource->renders == 1 && f.loop.callbacks.empty() && f.manager.completed.empty());
        }
        std::cout << "4 native resource-ordering cases passed\n";
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
