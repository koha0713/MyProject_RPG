#pragma once

#include <atomic>
#include <coroutine>
#include <exception>
#include <utility>

// Totalはキュー確定時に一度だけ設定し、Completedは処理済みの件数。
struct ScenePreloadProgress
{
    std::atomic_size_t Total{0};
    std::atomic_size_t Completed{0};
};

// Sceneの初期化をメインスレッド上で段階的に進める。
class SceneLoadTask
{
public:
    struct promise_type
    {
        std::exception_ptr Error;
        float Progress = 0.0f;
        std::suspend_always yield_value(float progress) noexcept
        {
            Progress = progress;
            return {};
        }
        SceneLoadTask get_return_object() { return SceneLoadTask(Handle::from_promise(*this)); }
        std::suspend_always initial_suspend() noexcept { return {}; }
        std::suspend_always final_suspend() noexcept { return {}; }
        void return_void() noexcept {}
        void unhandled_exception() noexcept { Error = std::current_exception(); }
    };

    using Handle = std::coroutine_handle<promise_type>;

    SceneLoadTask() = default;
    SceneLoadTask(SceneLoadTask&& other) noexcept : m_Handle(std::exchange(other.m_Handle, {})) {}
    SceneLoadTask& operator=(SceneLoadTask&& other) noexcept
    {
        if (this != &other)
        {
            if (m_Handle)
                m_Handle.destroy();
            m_Handle = std::exchange(other.m_Handle, {});
        }
        return *this;
    }
    ~SceneLoadTask() { if (m_Handle) m_Handle.destroy(); }

    // trueは処理完了。呼び出し1回で、次の中断点まで進む。
    bool Advance()
    {
        if (!m_Handle)
            return true;
        if (!m_Handle.done())
            m_Handle.resume();
        if (m_Handle.promise().Error)
            std::rethrow_exception(m_Handle.promise().Error);
        return m_Handle.done();
    }

    // 各Sceneが、完了した工程の割合を中断点で通知する。
    float Progress() const noexcept { return m_Handle ? m_Handle.promise().Progress : 0.0f; }

private:
    explicit SceneLoadTask(Handle handle) : m_Handle(handle) {}
    Handle m_Handle{};
};
