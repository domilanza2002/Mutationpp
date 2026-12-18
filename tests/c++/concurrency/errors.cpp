#include <Errors.h>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <exception>
#include <future>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
namespace
{
/** Require a diagnostic invariant; report failures through the test boundary. */
void require(bool value, const char *message)
{
    if (!value)
        throw std::runtime_error(message);
}
/** Mark delegation to the application's original termination handler. */
void previousHandler()
{
    std::cout << "PREVIOUS_HANDLER_MARKER" << std::endl;
    std::_Exit(73);
}
/** Copy an immutable Error concurrently, then extend only each owned copy. */
void copies()
{
    const auto previous = std::get_terminate();
    {
        const Mutation::Error original = Mutation::Error("copy source") << "ORIGINAL_MARKER";
        std::atomic<int> missing{0};
        std::vector<std::thread> workers;
        for (int rank = 0; rank < 4; ++rank)
            workers.emplace_back(
                [&]
                {
                    for (int i = 0; i < 1000; ++i)
                    {
                        Mutation::Error copy(original);
                        copy << " OWNED_SUFFIX";
                        if (std::string(copy.what()).find("ORIGINAL_MARKER") == std::string::npos)
                            ++missing;
                    }
                });
        for (auto &worker : workers)
            worker.join();
        require(missing == 0, "Copy lost or consumed the immutable source text");
    }
    require(std::get_terminate() == previous, "Copy lifetime did not restore the previous handler");
}
/** Destroy the final exception_ptr on another thread, preserving process-wide counts. */
void transfer()
{
    const auto previous = std::get_terminate();
    std::exception_ptr cause;
    try
    {
        throw Mutation::Error("cross-thread ownership");
    }
    catch (...)
    {
        cause = std::current_exception();
    }
    std::thread receiver([owned = std::move(cause)]() mutable { owned = nullptr; });
    receiver.join();
    require(std::get_terminate() == previous,
            "Cross-thread exception destruction did not restore handler");
}
/** Terminate with a native exception while another thread holds a different live Error. */
[[noreturn]] void nativeWithPeer()
{
    std::set_terminate(previousHandler);
    std::exception_ptr actual;
    try
    {
        throw Mutation::Error("actual exception") << "ACTUAL_NATIVE_MARKER";
    }
    catch (...)
    {
        actual = std::current_exception();
    }
    std::promise<void> ready;
    auto started = ready.get_future();
    std::thread peer(
        [&]
        {
            Mutation::Error unrelated("peer error");
            unrelated << "UNRELATED_PEER_MARKER";
            ready.set_value();
            std::this_thread::sleep_for(std::chrono::seconds(30));
        });
    peer.detach();
    started.wait();
    std::rethrow_exception(actual);
}
} // namespace
/** Execute one diagnostic path in an isolated process; two modes intentionally terminate. */
int main(int argc, char **argv)
{
    if (argc != 2)
        return 64;
    const std::string mode = argv[1];
    if (mode == "native")
        nativeWithPeer();
    if (mode == "foreign")
    {
        std::set_terminate(previousHandler);
        Mutation::Error live("an unrelated live Mutation object");
        throw std::runtime_error("FOREIGN_EXCEPTION_MARKER");
    }
    try
    {
        if (mode == "copy")
            copies();
        else if (mode == "transfer")
            transfer();
        else
            return 64;
        std::cout << "ERROR_PATH_PASS" << std::endl;
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
