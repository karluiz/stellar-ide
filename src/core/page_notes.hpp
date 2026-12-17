#pragma once

#include "checkpoints.hpp"
#include "claude.hpp"

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace stellar {

// Notes left on a page shown in the preview: where they point, what they ask, and, once an agent
// worked through them, which steps of its run answer each, so one can be compared and undone alone.
struct PageNote {
    int id = 0;
    std::string page;          // the file, relative to the workspace
    std::string text;          // what should change
    std::string name;          // "Heading · Workshop 1", as the person sees it
    std::string selector;      // finds the element again
    std::string html;          // how it begins in the page as drawn
    std::string words;         // its text, or the words selected in it
    std::string place;         // the page's #place when the note was made (a slide)
    std::array<float, 4> area{};   // the part of the element pointed at, in fractions; all of it when empty
    std::array<int, 2> window{};   // the page's size then
    std::string picture;       // a PNG of the spot, relative to the workspace
    // "new", "waiting", "working", "landed" (its part of a run still going is over), "done", "nothing" (the run changed nothing for it), "kept", "undone"
    std::string state = "new";
    std::string thread, checkpoint;
    std::vector<size_t> steps;     // of the checkpoint, from 1
    std::vector<int> together;     // the notes whose changes cannot be told from its own
    bool before = false;       // its changes are taken back for a look
    bool open() const { return state == "new"; }
    bool running() const { return state == "waiting" || state == "working" || state == "landed"; }
    bool changed() const { return state == "done" || state == "kept" || state == "undone"; }
};

// .stellar/page-notes.json
class PageNoteStore {
public:
    PageNoteStore() = default;
    explicit PageNoteStore(std::filesystem::path workspace);
    void load();
    void save() const;
    PageNote* find(int id);
    int next_id() const;
    std::vector<PageNote> notes;

private:
    std::filesystem::path path_;
};

// What the agent is told: each note with where it points, one at a time and in order. `source` is
// the page's file, to say the line each element is on.
std::string page_notes_prompt(const std::string& page, const std::vector<PageNote>& notes, const std::string& source);
// The line (from 1) of `source` an element is written on; 0 when that cannot be told.
int page_note_line(const std::string& source, const PageNote& note);

// Which note each recorded step answers (an index, or -1 before the first is named), from what the
// agent said between them: it opens each with a line "Note 2: …". `current` is the last one named.
std::vector<int> page_note_steps(const std::vector<ClaudeEvent>& events, const std::vector<CheckpointStep>& steps, size_t count, int& current);
// Gives the notes their steps once the run ended. Notes the agent did not tell apart share them all.
void settle_page_notes(std::vector<PageNote*> notes, const std::vector<int>& owner);

// `current` with the difference between `from` and `to` made in it. None when the place is no
// longer there, or is in more than one.
std::optional<std::string> carry_change(const std::string& current, const std::string& from, const std::string& to);
// Takes a note's changes back (or makes them again) in the workspace's files: all of them or none.
// Throws when another change since stands on the same words. Returns the files written.
std::vector<std::string> swap_page_note(const CheckpointStore& checkpoints, const std::filesystem::path& root, const PageNote& note, bool to_before);

// The task's own copy of a file with a note's changes taken out of it (or put back in): Review then
// shows what is left. None when they cannot be told apart there.
std::optional<std::string> task_without_note(const CheckpointStore& checkpoints, const PageNote& note, const std::string& path, bool without);

// The text of an element written over in its file. Only when it is there once, as plain text.
// `places`: how many times it was found.
std::optional<std::string> retype_text(const std::string& source, const std::string& old_text, const std::string& new_text, int& places);

} // namespace stellar
