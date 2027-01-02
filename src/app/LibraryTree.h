// The LIBRARY page's place: the drives with the playlists and folders of the open one, and the tracks of what the
// cursor is on. One column has the browse knob at a time. A push goes in and BACK goes out. Plain code, tested on the
// host (tests/library_tree_test.cpp).
#pragma once

#include "app/TrackSearch.h"
#include "link/Library.h"
#include "link/Titles.h"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace app
{
class LibraryTree
{
public:
    static constexpr int kSearch = -3, kDrive = -2, kAll = -1; // a row's entry, else a place in Listing::playlists
    struct Row
    {
        prolink::Drive drive;
        int entry = kDrive;
        bool operator==(const Row&) const = default;
    };
    enum class Push
    {
        None,
        Read, // a drive opened: its list is wanted
        Load, // the track in focus
        Type, // what to search for
    };

    // The drives in reach. An open one that left takes its list with it.
    void setDrives(std::vector<prolink::Drive> drives)
    {
        if (drives == drives_)
            return;
        drives_ = std::move(drives);
        if (open_ && ! has(opened_))
            shut();
        if (! has(cursor_.drive))
            moveTo({drives_.empty() ? prolink::Drive{} : drives_.front(), kDrive});
        build();
    }
    // The open drive's list. The place is kept when it was read again with as many playlists.
    void setListing(std::shared_ptr<const prolink::Listing> listing)
    {
        if (! open_ || listing == listing_ || ! listing)
            return;
        const bool same = listing_ && listing_->playlists.size() == listing->playlists.size();
        listing_ = std::move(listing);
        search_.setTracks(listing_->tracks);
        if (! same)
        {
            unfolded_.assign(listing_->playlists.size(), false);
            if (cursor_.entry > kAll)
                moveTo({opened_, kAll});
        }
        build();
        focus(focus_);
    }

    const std::vector<Row>& rows() const noexcept { return rows_; }
    int cursor() const noexcept // its row, -1 without a drive
    {
        const auto at = std::find(rows_.begin(), rows_.end(), cursor_);
        return at != rows_.end() ? static_cast<int>(at - rows_.begin()) : -1;
    }
    bool onDrive() const noexcept { return cursor_.entry == kDrive; }
    bool onSearch() const noexcept { return cursor_.entry == kSearch; }
    bool onFolder() const noexcept { return folder(cursor_.entry); }
    bool inTracks() const noexcept { return inTracks_; }
    bool isOpen() const noexcept { return open_; }
    const prolink::Drive& opened() const noexcept { return opened_; }
    bool folder(int entry) const noexcept { return entry >= 0 && listing_ && list(entry).folder; }
    bool unfolded(const Row& row) const noexcept // what is in it is in the rows
    {
        return row.entry == kDrive ? open_ && row.drive == opened_
                                   : folder(row.entry) && unfolded_[static_cast<std::size_t>(row.entry)];
    }
    const prolink::ListedPlaylist& list(int entry) const noexcept
    {
        return listing_->playlists[static_cast<std::size_t>(entry)];
    }
    // What the search row finds in the open drive
    void search(std::string text)
    {
        search_.search(std::move(text));
        focus(focus_);
    }
    const std::string& searched() const noexcept { return search_.text(); }
    int found() const noexcept { return static_cast<int>(search_.found().size()); }
    void toFound() noexcept // into the tracks it found
    {
        if (! open_)
            return;
        moveTo({opened_, kSearch});
        focusTrack(0);
    }
    // The rows that lead to the one the knob is on: its drive, the folders it is in, and itself
    std::vector<Row> path() const
    {
        std::vector<Row> way;
        if (rows_.empty())
            return way;
        for (int at = cursor_.entry; at != kDrive; at = parent(at))
            way.push_back({cursor_.drive, at});
        way.push_back({cursor_.drive, kDrive});
        std::reverse(way.begin(), way.end());
        return way;
    }
    // The tracks of a row that has some: the ones found, every track of the drive, or a playlist's
    int tracksOf(const Row& row) const noexcept
    {
        if (! listing_ || row.entry == kDrive)
            return 0;
        if (row.entry == kSearch)
            return found();
        return static_cast<int>(row.entry == kAll ? listing_->tracks.size() : list(row.entry).tracks.size());
    }
    int count() const noexcept { return tracksOf(cursor_); }
    int focus() const noexcept { return focus_; }
    const prolink::ListedTrack* track(int n) const noexcept
    {
        if (n < 0 || n >= count())
            return nullptr;
        auto at = static_cast<std::size_t>(n);
        if (cursor_.entry >= 0)
            at = list(cursor_.entry).tracks[at];
        else if (cursor_.entry == kSearch)
            at = search_.found()[at];
        return at < listing_->tracks.size() ? &listing_->tracks[at] : nullptr;
    }

    void turn(int steps) noexcept // in the column that has the knob
    {
        if (inTracks_)
            focus(focus_ + steps);
        else if (! rows_.empty())
            moveTo(
                rows_[static_cast<std::size_t>(std::clamp(cursor() + steps, 0, static_cast<int>(rows_.size()) - 1))]);
    }
    Push push()
    {
        if (inTracks_)
            return Push::Load;
        if (rows_.empty())
            return Push::None;
        if (onDrive())
        {
            const bool wasOpen = unfolded(cursor_);
            shut();
            if (! wasOpen)
            {
                open_ = true;
                opened_ = cursor_.drive;
                moveTo({opened_, kAll});
            }
            build();
            return wasOpen ? Push::None : Push::Read;
        }
        if (onSearch())
            return listing_ ? Push::Type : Push::None;
        if (onFolder())
        {
            const auto at = static_cast<std::size_t>(cursor_.entry);
            unfolded_[at] = ! unfolded_[at];
            build();
        }
        else
            inTracks_ = count() > 0;
        return Push::None;
    }
    // Out of the tracks, then of the folders, then of the drive. False when there is nothing more to leave.
    bool back() noexcept
    {
        if (inTracks_)
            inTracks_ = false;
        else if (onDrive())
            return false;
        else
            moveTo({cursor_.drive, parent(cursor_.entry)});
        return true;
    }
    // A touch moves there and pushes
    Push touchRow(int row)
    {
        if (row < 0 || row >= static_cast<int>(rows_.size()))
            return Push::None;
        inTracks_ = false;
        moveTo(rows_[static_cast<std::size_t>(row)]);
        return push();
    }
    Push touchTrack(int n) noexcept
    {
        focusTrack(n);
        return inTracks_ ? Push::Load : Push::None;
    }
    void focusTrack(int n) noexcept
    {
        inTracks_ = count() > 0;
        focus(n);
    }

private:
    bool has(const prolink::Drive& d) const noexcept
    {
        return std::find(drives_.begin(), drives_.end(), d) != drives_.end();
    }
    void focus(int n) noexcept
    {
        focus_ = std::clamp(n, 0, std::max(count() - 1, 0));
        inTracks_ = inTracks_ && count() > 0;
    }
    void moveTo(const Row& row) noexcept
    {
        if (row == cursor_)
            return;
        cursor_ = row;
        focus_ = 0;
        inTracks_ = false;
    }
    void shut() noexcept
    {
        open_ = false;
        listing_.reset();
        unfolded_.clear();
        search_.clear();
        if (cursor_.entry != kDrive)
            moveTo({cursor_.drive, kDrive});
    }
    int parent(int entry) const noexcept // the folder it is in, or the drive
    {
        if (entry >= 0 && listing_)
            for (int i = entry; i-- > 0;)
                if (list(i).folder && list(i).depth < list(entry).depth)
                    return i;
        return kDrive;
    }
    void build()
    {
        rows_.clear();
        for (const auto& d : drives_)
        {
            rows_.push_back({d, kDrive});
            if (! open_ || ! (d == opened_))
                continue;
            rows_.push_back({d, kSearch});
            rows_.push_back({d, kAll});
            int hidden = -1; // what is deeper than this is in a closed folder
            for (int i = 0; listing_ && i < static_cast<int>(listing_->playlists.size()); ++i)
            {
                const auto& p = list(i);
                if (hidden >= 0 && p.depth > hidden)
                    continue;
                hidden = p.folder && ! unfolded_[static_cast<std::size_t>(i)] ? p.depth : -1;
                rows_.push_back({d, i});
            }
        }
    }

    std::vector<prolink::Drive> drives_;
    bool open_ = false;
    prolink::Drive opened_{};
    std::shared_ptr<const prolink::Listing> listing_; // the open drive's, none while it is read
    std::vector<bool> unfolded_;                      // of its playlists, the folders that are open
    TrackSearch search_;                              // of its tracks
    std::vector<Row> rows_;
    Row cursor_;
    bool inTracks_ = false; // the knob is on the tracks
    int focus_ = 0;         // of them
};
} // namespace app
