// The headless runtime: chat turns run through a stand-in `claude` on PATH and land in the
// workspace's threads, without any interface.
#include "service.hpp"
#include "workspace.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

#include <unistd.h>

namespace {

void expect(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

// Runs the service until every turn has ended, or fails after ten seconds.
void settle(stellar::CoreService& service) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!service.running_threads().empty()) {
        service.poll();
        expect(std::chrono::steady_clock::now() < deadline, "a turn never ended");
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
}

} // namespace

int main() {
    try {
        const auto root = std::filesystem::temp_directory_path() / ("stellar-service-tests-" + std::to_string(getpid()));
        std::filesystem::remove_all(root);
        const auto bin = root / "bin";
        const auto workspace = root / "workspace";
        std::filesystem::create_directories(bin);
        std::filesystem::create_directories(workspace);
        stellar::write_file(bin / "claude",
            "#!/bin/sh\n"
            "cat >/dev/null\n"
            "echo '{\"type\":\"system\",\"subtype\":\"init\",\"session_id\":\"fake-session\",\"model\":\"fake\"}'\n"
            "echo '{\"type\":\"stream_event\",\"session_id\":\"fake-session\",\"event\":{\"type\":\"content_block_delta\",\"delta\":{\"type\":\"text_delta\",\"text\":\"Hel\"}}}'\n"
            // printf, not echo: sh's echo turns \\n into a newline in dash but not in bash.
            "printf '%s\\n' '{\"type\":\"assistant\",\"parent_tool_use_id\":null,\"message\":{\"id\":\"m1\",\"content\":[{\"type\":\"text\",\"text\":\"Hello from the server\\n\\nFor the team: said hello.\"}]}}'\n"
            "echo '{\"type\":\"result\",\"subtype\":\"success\",\"result\":\"done\",\"is_error\":false}'\n");
        std::filesystem::permissions(bin / "claude", std::filesystem::perms::owner_all);
        const std::string path = bin.string() + ":" + (std::getenv("PATH") ? std::getenv("PATH") : "");
        setenv("PATH", path.c_str(), 1);

        stellar::CoreService service(workspace, bin / "knowledge");
        stellar::TurnRequest request;
        request.prompt = "Say hello to the team";
        request.harness = stellar::Harness::ClaudeCode;
        std::string thread_id, error;
        expect(service.start_turn(request, thread_id, error), "a turn did not start");
        expect(!thread_id.empty() && service.running(thread_id), "a new turn has no running chat");
        settle(service);

        auto thread = service.thread(thread_id);
        expect(thread.has_value(), "the chat was not stored");
        expect(thread->title == "Say hello to the team", "the chat was not titled from its prompt");
        expect(thread->session_id == "fake-session", "the agent session was not recorded");
        expect(thread->messages.size() == 3 && thread->messages[0].user && thread->messages[1].role == "ORCHESTRATOR" &&
               thread->messages[2].has_close, "the conversation was not recorded as a question, an answer and a close");
        expect(thread->has_last_run_close && thread->last_run_close.team_note == "said hello." && thread->messages[2].close.elapsed_seconds > 0.0,
               "the run's close did not keep its team note and time");
        expect(thread->messages[1].text == "Hello from the server", "the team note was not split off the answer");
        expect(!thread->failed, "a successful turn was marked failed");
        expect(service.threads().size() == 1, "the chat list does not show the new chat");

        // A follow-up resumes the same chat and session.
        request.thread_id = thread_id;
        request.prompt = "Again";
        expect(service.start_turn(request, thread_id, error), "a follow-up did not start");
        settle(service);
        thread = service.thread(thread_id);
        expect(thread->messages.size() == 6, "the follow-up was not added to the same chat");

        // A harness that is not installed fails the turn and says so in the chat.
        request.harness = stellar::Harness::Copilot;
        setenv("PATH", bin.string().c_str(), 1);
        expect(!service.start_turn(request, thread_id, error) && !error.empty(), "a missing harness did not fail");
        thread = service.thread(thread_id);
        expect(thread->failed && thread->messages.back().role == "RUN ERROR", "a start failure was not recorded");

        // A hosted run (the desktop Chat's): its owner drains it, and poll() hands the same events to
        // clients under its chat, with the chat counted as running until it ends.
        {
            setenv("PATH", path.c_str(), 1);
            stellar::HostedRun hosted(service);
            hosted.set_thread("desktop-chat");
            stellar::RunOptions options;
            options.working_directory = workspace;
            options.prompt = "Hosted";
            options.harness = stellar::Harness::ClaudeCode;
            expect(hosted.start(options, error), "a hosted run did not start");
            bool owner_finished = false, client_saw = false, client_ended = false, counted = false;
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
            while (!(owner_finished && client_ended) && std::chrono::steady_clock::now() < deadline) {
                counted = counted || service.running("desktop-chat");
                for (const auto& event : hosted.drain()) owner_finished = owner_finished || event.kind == stellar::EventKind::RunFinished;
                for (const auto& event : service.poll()) {
                    if (event.thread_id != "desktop-chat") continue;
                    client_saw = client_saw || event.kind == stellar::ServiceEvent::Kind::Agent;
                    client_ended = client_ended || event.kind == stellar::ServiceEvent::Kind::TurnEnded;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
            expect(owner_finished, "the owner of a hosted run did not get its events");
            expect(client_saw && client_ended, "clients did not follow a hosted run under its chat");
            expect(counted, "a hosted run's chat did not count as running");
            service.notify_thread_changed("desktop-chat");
            bool told = false;
            for (const auto& event : service.poll()) told = told || (event.kind == stellar::ServiceEvent::Kind::ThreadChanged && event.thread_id == "desktop-chat");
            expect(told, "a chat saved outside the service was not announced");
        }

        // The desktop app's store, loaded before the service added its chat, must not drop it on save.
        {
            stellar::ThreadStore stale(workspace);
            stale.load();
            const auto before = stale.threads().size();
            setenv("PATH", path.c_str(), 1);
            request = {};
            request.prompt = "A chat the desktop app has not seen";
            std::string other;
            expect(service.start_turn(request, other, error), "a second chat did not start");
            settle(service);
            stellar::ConversationThread mine;
            mine.id = "thread-desktop";
            mine.title = "Desktop chat";
            mine.updated_at = 1;
            stale.upsert(mine);
            stale.save();
            stellar::ThreadStore fresh(workspace);
            fresh.load();
            expect(fresh.threads().size() == before + 2 && fresh.find(other) && fresh.find("thread-desktop"),
                   "saving a stale store dropped a chat another process added");
            expect(fresh.find(thread_id)->messages.size() == service.thread(thread_id)->messages.size(),
                   "saving a stale store replaced a newer chat");
        }

        std::filesystem::remove_all(root);
        std::cout << "All service tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
