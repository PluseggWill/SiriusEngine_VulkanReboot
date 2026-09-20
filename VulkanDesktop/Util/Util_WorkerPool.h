#pragma once

#include <condition_variable>
#include <cstddef>
#include <functional>
#include <future>
#include <mutex>
#include <queue>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

// Small, bounded worker pool used by asset streaming.
//
// Workers are deliberately CPU-only: jobs may read and decode files, but must
// never create Vulkan objects. The render thread consumes the returned futures
// and owns every Vulkan/VMA call.
class Util_WorkerPool {
public:
    explicit Util_WorkerPool( size_t aWorkerCount ) {
        const size_t workerCount = aWorkerCount > 0 ? aWorkerCount : 1;
        myWorkers.reserve( workerCount );
        for ( size_t i = 0; i < workerCount; ++i ) {
            myWorkers.emplace_back( [ this ]() { WorkerMain(); } );
        }
    }

    Util_WorkerPool( const Util_WorkerPool& )            = delete;
    Util_WorkerPool& operator=( const Util_WorkerPool& ) = delete;

    ~Util_WorkerPool() {
        {
            std::lock_guard< std::mutex > lock( myMutex );
            myStopping = true;
        }
        myWake.notify_all();
        for ( std::thread& worker : myWorkers ) {
            worker.join();
        }
    }

    template < typename Function > auto Enqueue( Function&& aFunction ) -> std::future< typename std::invoke_result_t< Function > > {
        using Result                 = typename std::invoke_result_t< Function >;
        auto                  task   = std::make_shared< std::packaged_task< Result() > >( std::forward< Function >( aFunction ) );
        std::future< Result > result = task->get_future();
        {
            std::lock_guard< std::mutex > lock( myMutex );
            myTasks.emplace( [ task ]() { ( *task )(); } );
        }
        myWake.notify_one();
        return result;
    }

    size_t WorkerCount() const {
        return myWorkers.size();
    }

private:
    void WorkerMain() {
        for ( ;; ) {
            std::function< void() > task;
            {
                std::unique_lock< std::mutex > lock( myMutex );
                myWake.wait( lock, [ this ]() { return myStopping || !myTasks.empty(); } );
                if ( myStopping && myTasks.empty() ) {
                    return;
                }
                task = std::move( myTasks.front() );
                myTasks.pop();
            }
            task();
        }
    }

    std::vector< std::thread >            myWorkers;
    std::queue< std::function< void() > > myTasks;
    std::mutex                            myMutex;
    std::condition_variable               myWake;
    bool                                  myStopping = false;
};
