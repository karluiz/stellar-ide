#include "run_digest.hpp"

namespace stellar {

RunDigest digest_run(const std::vector<ClaudeEvent>& events) {
    RunDigest digest;
    // Text streamed for the answer in progress; a complete message replaces it.
    std::string streaming;
    const auto add = [&digest](const std::string& text) {
        digest.messages.push_back({"ORCHESTRATOR", text, false});
        digest.transcript += "\n\nASSISTANT:\n" + text;
    };
    for (const auto& event : events) {
        // Subagent output belongs to the delegated task, not to the conversation.
        const bool lead = event.parent_tool_id.empty();
        switch (event.kind) {
        case EventKind::SessionStarted:
            digest.session_id = event.session_id;
            break;
        case EventKind::AssistantDelta:
            if (lead) streaming += event.text;
            break;
        case EventKind::AssistantMessage:
            if (!lead) break;
            add(event.text);
            streaming.clear();
            break;
        case EventKind::RunFinished:
            if (!streaming.empty()) add(streaming);
            streaming.clear();
            digest.finished = true;
            digest.failed = event.is_error;
            if (event.is_error) digest.error = event.text;
            break;
        default:
            break;
        }
    }
    // A run stopped mid-answer keeps what was written.
    if (!streaming.empty()) add(streaming);
    return digest;
}

} // namespace stellar
