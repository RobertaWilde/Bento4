#ifndef _AP4_SEEK_INDEX_H_
#define _AP4_SEEK_INDEX_H_

#include "Ap4Types.h"
#include "Ap4Array.h"
#include "Ap4Results.h"

class AP4_ByteStream;
class AP4_Track;
class AP4_Movie;
class AP4_SampleTable;

typedef enum AP4_IndexState {
    AP4_INDEX_STATE_MISSING          = 0,
    AP4_INDEX_STATE_BUILDING         = 1,
    AP4_INDEX_STATE_VALID            = 2,
    AP4_INDEX_STATE_INCONSISTENT     = 3,
    AP4_INDEX_STATE_TRUNCATED        = 4,
    AP4_INDEX_STATE_NO_KEYFRAMES      = 5,
    AP4_INDEX_STATE_FALLBACK          = 6,
    AP4_INDEX_STATE_READY             = AP4_INDEX_STATE_VALID,
    AP4_INDEX_STATE_INVALID           = AP4_INDEX_STATE_INCONSISTENT
} AP4_IndexState;

const char* AP4_IndexStateToString(AP4_IndexState state);

class AP4_KeyframeIndexEntry {
public:
    AP4_KeyframeIndexEntry();
    AP4_KeyframeIndexEntry(AP4_UI32       track_id,
                           AP4_UI64       keyframe_time,
                           AP4_UI64       keyframe_cts,
                           AP4_UI32       time_scale,
                           AP4_Ordinal    sample_index,
                           AP4_Position  offset,
                           AP4_Size       size,
                           AP4_IndexState index_state);

    AP4_UI64 GetKeyframeTimeMs() const;
    AP4_UI64 GetKeyframeCtsMs() const;
    AP4_UI32 GetTrackId() const          { return m_TrackId; }
    AP4_UI64 GetKeyframeTime() const     { return m_KeyframeTime; }
    AP4_UI64 GetKeyframeCts() const      { return m_KeyframeCts; }
    AP4_UI32 GetTimeScale() const        { return m_TimeScale; }
    AP4_Ordinal GetSampleIndex() const    { return m_SampleIndex; }
    AP4_Position GetOffset() const       { return m_Offset; }
    AP4_Size GetSize() const              { return m_Size; }
    AP4_IndexState GetIndexState() const  { return m_IndexState; }

    AP4_UI32        m_TrackId;
    AP4_UI64        m_KeyframeTime;
    AP4_UI64        m_KeyframeCts;
    AP4_UI32        m_TimeScale;
    AP4_Ordinal     m_SampleIndex;
    AP4_Position    m_Offset;
    AP4_Size        m_Size;
    AP4_IndexState  m_IndexState;
};

class AP4_TrackIndexInfo {
public:
    AP4_TrackIndexInfo();
    AP4_TrackIndexInfo(AP4_UI32       track_id,
                       AP4_UI32       time_scale,
                       AP4_Cardinal   sample_count,
                       AP4_Ordinal    first_entry,
                       AP4_Ordinal    entry_count,
                       AP4_IndexState index_state);

    AP4_UI32        m_TrackId;
    AP4_UI32        m_TimeScale;
    AP4_Cardinal    m_SampleCount;
    AP4_Ordinal     m_FirstEntry;
    AP4_Ordinal     m_EntryCount;
    AP4_IndexState  m_IndexState;
};

class AP4_SeekIndex {
public:
    static const AP4_UI32 MAGIC;
    static const AP4_UI32 VERSION;

    AP4_SeekIndex();
    ~AP4_SeekIndex();

    AP4_Result Clear();

    AP4_Result Build(AP4_Movie& movie, bool force = false);
    AP4_Result Build(AP4_Movie& movie, AP4_ByteStream& stream, bool force = false);
    AP4_Result Build(AP4_Track& track, bool force = false);
    AP4_Result Build(AP4_SampleTable& sample_table,
                     AP4_UI32         track_id,
                     AP4_UI32         time_scale,
                     bool             force = false);
    AP4_Result BuildForMovie(AP4_Movie& movie, bool force = false) {
        return Build(movie, force);
    }
    AP4_Result BuildForTrack(AP4_Track& track, bool force = false) {
        return Build(track, force);
    }

    AP4_Result AddTrack(AP4_UI32       track_id,
                        AP4_UI32       time_scale,
                        AP4_Cardinal   sample_count,
                        AP4_IndexState index_state = AP4_INDEX_STATE_MISSING);
    AP4_Result AddEntry(const AP4_KeyframeIndexEntry& entry);
    AP4_Result AddKeyframe(AP4_UI32       track_id,
                           AP4_UI32       time_scale,
                           AP4_UI64       keyframe_time,
                           AP4_UI64       keyframe_cts,
                           AP4_Ordinal    sample_index,
                           AP4_Position   offset,
                           AP4_Size       size,
                           AP4_IndexState index_state = AP4_INDEX_STATE_VALID);
    AP4_Result SetTrackState(AP4_UI32 track_id, AP4_IndexState state);
    AP4_Result Truncate(AP4_Ordinal max_entry_count);
    AP4_Result TruncateTrack(AP4_UI32 track_id, AP4_Ordinal entry_count);

    AP4_Result Validate(AP4_Movie& movie, bool deep = false);
    AP4_Result Validate(AP4_Track& track, bool deep = false);
    AP4_Result CheckConsistency(AP4_Movie& movie, bool deep = false) {
        return Validate(movie, deep);
    }
    AP4_Result CheckConsistency(AP4_Track& track, bool deep = false) {
        return Validate(track, deep);
    }

    AP4_Result Seek(AP4_UI32 track_id,
                    AP4_UI64 time_units,
                    bool     before,
                    AP4_KeyframeIndexEntry& entry);
    AP4_Result SeekMs(AP4_UI32 track_id,
                      AP4_UI32 time_ms,
                      bool     before,
                      AP4_KeyframeIndexEntry& entry);
    AP4_Result Lookup(AP4_UI32 track_id,
                       AP4_UI64 time_units,
                       bool     before,
                       AP4_KeyframeIndexEntry& entry) {
        return Seek(track_id, time_units, before, entry);
    }
    AP4_Result LookupMs(AP4_UI32 track_id,
                         AP4_UI32 time_ms,
                         bool     before,
                         AP4_KeyframeIndexEntry& entry) {
        return SeekMs(track_id, time_ms, before, entry);
    }
    AP4_Ordinal GetNearestSyncSampleIndex(AP4_UI32    track_id,
                                         AP4_Ordinal sample_index,
                                         bool        before,
                                         AP4_Cardinal sample_count);

    AP4_IndexState GetState() const;
    AP4_IndexState GetIndexState() const { return GetState(); }
    AP4_IndexState GetTrackState(AP4_UI32 track_id) const;
    AP4_IndexState GetTrackIndexState(AP4_UI32 track_id) const {
        return GetTrackState(track_id);
    }
    AP4_Cardinal GetTrackCount() const { return m_Tracks.ItemCount(); }
    AP4_Cardinal GetEntryCount() const { return m_Entries.ItemCount(); }
    AP4_Cardinal GetEntryCount(AP4_UI32 track_id) const;
    AP4_Cardinal GetKeyframeCount(AP4_UI32 track_id) const {
        return GetEntryCount(track_id);
    }

    AP4_KeyframeIndexEntry& UseEntry(AP4_Ordinal index);
    AP4_KeyframeIndexEntry& UseEntry(AP4_UI32 track_id, AP4_Ordinal local_index);
    const AP4_KeyframeIndexEntry& GetEntry(AP4_Ordinal index) const;
    const AP4_KeyframeIndexEntry& GetEntry(AP4_UI32 track_id, AP4_Ordinal local_index) const;
    AP4_Array<AP4_KeyframeIndexEntry>& GetEntries() { return m_Entries; }
    const AP4_Array<AP4_KeyframeIndexEntry>& GetEntries() const { return m_Entries; }
    AP4_Array<AP4_TrackIndexInfo>& GetTrackInfos() { return m_Tracks; }
    const AP4_Array<AP4_TrackIndexInfo>& GetTrackInfos() const { return m_Tracks; }
    AP4_TrackIndexInfo* GetTrackInfo(AP4_UI32 track_id);
    const AP4_TrackIndexInfo* GetTrackInfo(AP4_UI32 track_id) const;
    AP4_TrackIndexInfo* GetTrack(AP4_UI32 track_id) { return GetTrackInfo(track_id); }
    const AP4_TrackIndexInfo* GetTrack(AP4_UI32 track_id) const { return GetTrackInfo(track_id); }

    AP4_Result Write(AP4_ByteStream& stream) const;
    AP4_Result Read(AP4_ByteStream& stream);
    AP4_Result Serialize(AP4_ByteStream& stream) const { return Write(stream); }
    AP4_Result Deserialize(AP4_ByteStream& stream) { return Read(stream); }
    AP4_Result Save(AP4_ByteStream& stream) const { return Write(stream); }
    AP4_Result Load(AP4_ByteStream& stream) { return Read(stream); }

private:
    AP4_Result BuildTrack(AP4_Track& track);
    AP4_Result BuildFromSampleTable(AP4_SampleTable& sample_table,
                                    AP4_UI32         track_id,
                                    AP4_UI32         time_scale);
    AP4_TrackIndexInfo* FindTrackInfo(AP4_UI32 track_id);
    const AP4_TrackIndexInfo* FindTrackInfo(AP4_UI32 track_id) const;
    void ApplyTrackStateToEntries(AP4_TrackIndexInfo& track_info);
    AP4_IndexState AggregateState() const;
    AP4_Result RebuildTrackRanges();

    AP4_Array<AP4_KeyframeIndexEntry> m_Entries;
    AP4_Array<AP4_TrackIndexInfo>     m_Tracks;
    AP4_IndexState                    m_State;
    bool                              m_Truncated;
};

#endif // _AP4_SEEK_INDEX_H_
