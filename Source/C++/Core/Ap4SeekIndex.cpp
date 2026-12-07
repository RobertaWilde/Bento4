#include "Ap4SeekIndex.h"
#include "Ap4Track.h"
#include "Ap4Movie.h"
#include "Ap4SampleTable.h"
#include "Ap4Sample.h"
#include "Ap4ByteStream.h"
#include "Ap4Utils.h"

const AP4_UI32 AP4_SeekIndex::MAGIC   = 0x42344958;
const AP4_UI32 AP4_SeekIndex::VERSION = 1;

const char*
AP4_IndexStateToString(AP4_IndexState state)
{
    switch (state) {
        case AP4_INDEX_STATE_MISSING:         return "missing";
        case AP4_INDEX_STATE_BUILDING:         return "building";
        case AP4_INDEX_STATE_VALID:            return "valid";
        case AP4_INDEX_STATE_INCONSISTENT:     return "inconsistent";
        case AP4_INDEX_STATE_TRUNCATED:        return "truncated";
        case AP4_INDEX_STATE_NO_KEYFRAMES:     return "no-keyframes";
        case AP4_INDEX_STATE_FALLBACK:         return "fallback";
        default:                               return "unknown";
    }
}

AP4_KeyframeIndexEntry::AP4_KeyframeIndexEntry() :
    m_TrackId(0),
    m_KeyframeTime(0),
    m_KeyframeCts(0),
    m_TimeScale(0),
    m_SampleIndex(0),
    m_Offset(0),
    m_Size(0),
    m_IndexState(AP4_INDEX_STATE_MISSING)
{
}

AP4_KeyframeIndexEntry::AP4_KeyframeIndexEntry(AP4_UI32       track_id,
                                               AP4_UI64       keyframe_time,
                                               AP4_UI64       keyframe_cts,
                                               AP4_UI32       time_scale,
                                               AP4_Ordinal    sample_index,
                                               AP4_Position   offset,
                                               AP4_Size       size,
                                               AP4_IndexState index_state) :
    m_TrackId(track_id),
    m_KeyframeTime(keyframe_time),
    m_KeyframeCts(keyframe_cts),
    m_TimeScale(time_scale),
    m_SampleIndex(sample_index),
    m_Offset(offset),
    m_Size(size),
    m_IndexState(index_state)
{
}

AP4_UI64
AP4_KeyframeIndexEntry::GetKeyframeTimeMs() const
{
    return AP4_ConvertTime(m_KeyframeTime, m_TimeScale, 1000);
}

AP4_UI64
AP4_KeyframeIndexEntry::GetKeyframeCtsMs() const
{
    return AP4_ConvertTime(m_KeyframeCts, m_TimeScale, 1000);
}

AP4_TrackIndexInfo::AP4_TrackIndexInfo() :
    m_TrackId(0),
    m_TimeScale(0),
    m_SampleCount(0),
    m_FirstEntry(0),
    m_EntryCount(0),
    m_IndexState(AP4_INDEX_STATE_MISSING)
{
}

AP4_TrackIndexInfo::AP4_TrackIndexInfo(AP4_UI32       track_id,
                                       AP4_UI32       time_scale,
                                       AP4_Cardinal   sample_count,
                                       AP4_Ordinal    first_entry,
                                       AP4_Ordinal    entry_count,
                                       AP4_IndexState index_state) :
    m_TrackId(track_id),
    m_TimeScale(time_scale),
    m_SampleCount(sample_count),
    m_FirstEntry(first_entry),
    m_EntryCount(entry_count),
    m_IndexState(index_state)
{
}

AP4_SeekIndex::AP4_SeekIndex() :
    m_State(AP4_INDEX_STATE_MISSING),
    m_Truncated(false)
{
}

AP4_SeekIndex::~AP4_SeekIndex()
{
}

AP4_Result
AP4_SeekIndex::Clear()
{
    m_Entries.Clear();
    m_Tracks.Clear();
    m_State = AP4_INDEX_STATE_MISSING;
    m_Truncated = false;
    return AP4_SUCCESS;
}

AP4_TrackIndexInfo*
AP4_SeekIndex::FindTrackInfo(AP4_UI32 track_id)
{
    for (AP4_Cardinal index = 0; index < m_Tracks.ItemCount(); ++index) {
        if (m_Tracks[index].m_TrackId == track_id) return &m_Tracks[index];
    }
    return NULL;
}

const AP4_TrackIndexInfo*
AP4_SeekIndex::FindTrackInfo(AP4_UI32 track_id) const
{
    for (AP4_Cardinal index = 0; index < m_Tracks.ItemCount(); ++index) {
        if (m_Tracks[index].m_TrackId == track_id) return &m_Tracks[index];
    }
    return NULL;
}

AP4_IndexState
AP4_SeekIndex::AggregateState() const
{
    if (m_Truncated) return AP4_INDEX_STATE_TRUNCATED;
    if (m_Tracks.ItemCount() == 0) return AP4_INDEX_STATE_MISSING;

    bool has_building = false;
    bool has_missing = false;
    bool has_no_keyframes = false;
    bool has_fallback = false;
    bool all_valid = true;

    for (AP4_Cardinal index = 0; index < m_Tracks.ItemCount(); ++index) {
        switch (m_Tracks[index].m_IndexState) {
            case AP4_INDEX_STATE_TRUNCATED:
                return AP4_INDEX_STATE_TRUNCATED;
            case AP4_INDEX_STATE_INCONSISTENT:
                return AP4_INDEX_STATE_INCONSISTENT;
            case AP4_INDEX_STATE_NO_KEYFRAMES:
                has_no_keyframes = true;
                all_valid = false;
                break;
            case AP4_INDEX_STATE_FALLBACK:
                has_fallback = true;
                all_valid = false;
                break;
            case AP4_INDEX_STATE_BUILDING:
                has_building = true;
                all_valid = false;
                break;
            case AP4_INDEX_STATE_MISSING:
                has_missing = true;
                all_valid = false;
                break;
            case AP4_INDEX_STATE_VALID:
            default:
                break;
        }
    }

    if (has_building) return AP4_INDEX_STATE_BUILDING;
    if (has_missing) return AP4_INDEX_STATE_MISSING;
    if (has_no_keyframes) return AP4_INDEX_STATE_NO_KEYFRAMES;
    if (has_fallback) return AP4_INDEX_STATE_FALLBACK;
    if (all_valid) return AP4_INDEX_STATE_VALID;
    return AP4_INDEX_STATE_MISSING;
}

void
AP4_SeekIndex::ApplyTrackStateToEntries(AP4_TrackIndexInfo& track_info)
{
    for (AP4_Ordinal local = 0; local < track_info.m_EntryCount; ++local) {
        AP4_Ordinal global_index = track_info.m_FirstEntry + local;
        if (global_index < m_Entries.ItemCount()) {
            m_Entries[global_index].m_IndexState = track_info.m_IndexState;
        }
    }
}

AP4_Result
AP4_SeekIndex::AddTrack(AP4_UI32       track_id,
                        AP4_UI32       time_scale,
                        AP4_Cardinal   sample_count,
                        AP4_IndexState index_state)
{
    AP4_TrackIndexInfo* existing = FindTrackInfo(track_id);
    if (existing != NULL) {
        existing->m_TimeScale = time_scale;
        existing->m_SampleCount = sample_count;
        existing->m_IndexState = index_state;
        m_State = AggregateState();
        return AP4_SUCCESS;
    }

    AP4_TrackIndexInfo info(track_id,
                            time_scale,
                            sample_count,
                            m_Entries.ItemCount(),
                            0,
                            index_state);
    AP4_Result result = m_Tracks.Append(info);
    if (AP4_FAILED(result)) return result;
    m_State = AggregateState();
    return AP4_SUCCESS;
}

AP4_Result
AP4_SeekIndex::AddEntry(const AP4_KeyframeIndexEntry& entry)
{
    AP4_TrackIndexInfo* track_info = FindTrackInfo(entry.m_TrackId);
    if (track_info == NULL) return AP4_ERROR_NO_SUCH_ITEM;

    AP4_Result result = m_Entries.Append(entry);
    if (AP4_FAILED(result)) return result;

    ++track_info->m_EntryCount;
    m_State = AggregateState();
    return AP4_SUCCESS;
}

AP4_Result
AP4_SeekIndex::AddKeyframe(AP4_UI32       track_id,
                           AP4_UI32       time_scale,
                           AP4_UI64       keyframe_time,
                           AP4_UI64       keyframe_cts,
                           AP4_Ordinal    sample_index,
                           AP4_Position   offset,
                           AP4_Size       size,
                           AP4_IndexState index_state)
{
    AP4_KeyframeIndexEntry entry(track_id,
                                 keyframe_time,
                                 keyframe_cts,
                                 time_scale,
                                 sample_index,
                                 offset,
                                 size,
                                 index_state);
    return AddEntry(entry);
}

AP4_Result
AP4_SeekIndex::SetTrackState(AP4_UI32 track_id, AP4_IndexState state)
{
    AP4_TrackIndexInfo* track_info = FindTrackInfo(track_id);
    if (track_info == NULL) return AP4_ERROR_NO_SUCH_ITEM;

    track_info->m_IndexState = state;
    ApplyTrackStateToEntries(*track_info);
    m_State = AggregateState();
    return AP4_SUCCESS;
}

AP4_Result
AP4_SeekIndex::RebuildTrackRanges()
{
    AP4_Ordinal cursor = 0;
    for (AP4_Cardinal track_index = 0; track_index < m_Tracks.ItemCount(); ++track_index) {
        AP4_Ordinal count = 0;
        while (cursor + count < m_Entries.ItemCount() &&
               m_Entries[cursor + count].m_TrackId == m_Tracks[track_index].m_TrackId) {
            ++count;
        }
        m_Tracks[track_index].m_FirstEntry = cursor;
        m_Tracks[track_index].m_EntryCount = count;
        cursor += count;
    }
    return AP4_SUCCESS;
}

AP4_Result
AP4_SeekIndex::Truncate(AP4_Ordinal max_entry_count)
{
    if (max_entry_count >= m_Entries.ItemCount()) return AP4_SUCCESS;

    AP4_Array<AP4_KeyframeIndexEntry> kept;
    for (AP4_Ordinal index = 0; index < max_entry_count; ++index) {
        AP4_Result result = kept.Append(m_Entries[index]);
        if (AP4_FAILED(result)) return result;
    }
    m_Entries = kept;
    RebuildTrackRanges();
    m_Truncated = true;
    m_State = AP4_INDEX_STATE_TRUNCATED;
    return AP4_SUCCESS;
}

AP4_Result
AP4_SeekIndex::TruncateTrack(AP4_UI32 track_id, AP4_Ordinal entry_count)
{
    AP4_TrackIndexInfo* track_info = FindTrackInfo(track_id);
    if (track_info == NULL) return AP4_ERROR_NO_SUCH_ITEM;
    if (entry_count >= track_info->m_EntryCount) return AP4_SUCCESS;

    AP4_Array<AP4_KeyframeIndexEntry> kept;
    for (AP4_Cardinal track_index = 0; track_index < m_Tracks.ItemCount(); ++track_index) {
        const AP4_TrackIndexInfo& info = m_Tracks[track_index];
        for (AP4_Ordinal local = 0; local < info.m_EntryCount; ++local) {
            if (info.m_TrackId == track_id && local >= entry_count) continue;
            AP4_Result result = kept.Append(GetEntry(info.m_TrackId, local));
            if (AP4_FAILED(result)) return result;
        }
    }
    m_Entries = kept;
    RebuildTrackRanges();
    m_Truncated = true;
    m_State = AP4_INDEX_STATE_TRUNCATED;
    return AP4_SUCCESS;
}

AP4_Cardinal
AP4_SeekIndex::GetEntryCount(AP4_UI32 track_id) const
{
    const AP4_TrackIndexInfo* info = FindTrackInfo(track_id);
    return info != NULL ? info->m_EntryCount : 0;
}

AP4_IndexState
AP4_SeekIndex::GetState() const
{
    return AggregateState();
}

AP4_IndexState
AP4_SeekIndex::GetTrackState(AP4_UI32 track_id) const
{
    const AP4_TrackIndexInfo* info = FindTrackInfo(track_id);
    return info != NULL ? info->m_IndexState : AP4_INDEX_STATE_MISSING;
}

AP4_TrackIndexInfo*
AP4_SeekIndex::GetTrackInfo(AP4_UI32 track_id)
{
    return FindTrackInfo(track_id);
}

const AP4_TrackIndexInfo*
AP4_SeekIndex::GetTrackInfo(AP4_UI32 track_id) const
{
    return FindTrackInfo(track_id);
}

AP4_KeyframeIndexEntry&
AP4_SeekIndex::UseEntry(AP4_Ordinal index)
{
    static AP4_KeyframeIndexEntry invalid_entry;
    if (index >= m_Entries.ItemCount()) return invalid_entry;
    return m_Entries[index];
}

AP4_KeyframeIndexEntry&
AP4_SeekIndex::UseEntry(AP4_UI32 track_id, AP4_Ordinal local_index)
{
    static AP4_KeyframeIndexEntry invalid_entry;
    AP4_TrackIndexInfo* info = FindTrackInfo(track_id);
    if (info == NULL || local_index >= info->m_EntryCount ||
        info->m_FirstEntry + local_index >= m_Entries.ItemCount()) {
        return invalid_entry;
    }
    return m_Entries[info->m_FirstEntry + local_index];
}

const AP4_KeyframeIndexEntry&
AP4_SeekIndex::GetEntry(AP4_Ordinal index) const
{
    static const AP4_KeyframeIndexEntry invalid_entry;
    if (index >= m_Entries.ItemCount()) return invalid_entry;
    return m_Entries[index];
}

const AP4_KeyframeIndexEntry&
AP4_SeekIndex::GetEntry(AP4_UI32 track_id, AP4_Ordinal local_index) const
{
    static const AP4_KeyframeIndexEntry invalid_entry;
    const AP4_TrackIndexInfo* info = FindTrackInfo(track_id);
    if (info == NULL || local_index >= info->m_EntryCount ||
        info->m_FirstEntry + local_index >= m_Entries.ItemCount()) {
        return invalid_entry;
    }
    return m_Entries[info->m_FirstEntry + local_index];
}

AP4_Result
AP4_SeekIndex::BuildTrack(AP4_Track& track)
{
    AP4_UI32 track_id = track.GetId();
    AP4_UI32 time_scale = track.GetMediaTimeScale();
    AP4_Cardinal sample_count = track.GetSampleCount();

    AP4_Result result = AddTrack(track_id,
                                  time_scale,
                                  sample_count,
                                  AP4_INDEX_STATE_BUILDING);
    if (AP4_FAILED(result)) return result;

    AP4_Cardinal keyframe_count = 0;
    AP4_Sample sample;
    for (AP4_Ordinal sample_index = 0; sample_index < sample_count; ++sample_index) {
        result = track.GetSample(sample_index, sample);
        if (AP4_FAILED(result)) return result;
        if (!sample.IsSync()) continue;

        AP4_KeyframeIndexEntry entry(track_id,
                                      sample.GetDts(),
                                      sample.GetCts(),
                                      time_scale,
                                      sample_index,
                                      sample.GetOffset(),
                                      sample.GetSize(),
                                      AP4_INDEX_STATE_VALID);
        result = AddEntry(entry);
        if (AP4_FAILED(result)) return result;
        ++keyframe_count;
    }

    return SetTrackState(track_id,
                         keyframe_count > 0 ? AP4_INDEX_STATE_VALID
                                            : AP4_INDEX_STATE_NO_KEYFRAMES);
}

AP4_Result
AP4_SeekIndex::BuildFromSampleTable(AP4_SampleTable& sample_table,
                                    AP4_UI32         track_id,
                                    AP4_UI32         time_scale)
{
    AP4_Cardinal sample_count = sample_table.GetSampleCount();
    AP4_Result result = AddTrack(track_id,
                                 time_scale,
                                 sample_count,
                                 AP4_INDEX_STATE_BUILDING);
    if (AP4_FAILED(result)) return result;

    AP4_Cardinal keyframe_count = 0;
    AP4_Sample sample;
    for (AP4_Ordinal sample_index = 0; sample_index < sample_count; ++sample_index) {
        result = sample_table.GetSample(sample_index, sample);
        if (AP4_FAILED(result)) return result;
        if (!sample.IsSync()) continue;

        AP4_KeyframeIndexEntry entry(track_id,
                                     sample.GetDts(),
                                     sample.GetCts(),
                                     time_scale,
                                     sample_index,
                                     sample.GetOffset(),
                                     sample.GetSize(),
                                     AP4_INDEX_STATE_VALID);
        result = AddEntry(entry);
        if (AP4_FAILED(result)) return result;
        ++keyframe_count;
    }

    return SetTrackState(track_id,
                         keyframe_count > 0 ? AP4_INDEX_STATE_VALID
                                            : AP4_INDEX_STATE_NO_KEYFRAMES);
}

AP4_Result
AP4_SeekIndex::Build(AP4_Track& track, bool force)
{
    if (!force && m_Tracks.ItemCount() > 0) return AP4_SUCCESS;
    Clear();
    m_State = AP4_INDEX_STATE_BUILDING;
    AP4_Result result = BuildTrack(track);
    if (AP4_FAILED(result)) {
        m_State = AP4_INDEX_STATE_INCONSISTENT;
        return result;
    }
    m_State = AggregateState();
    return AP4_SUCCESS;
}

AP4_Result
AP4_SeekIndex::Build(AP4_SampleTable& sample_table,
                     AP4_UI32         track_id,
                     AP4_UI32         time_scale,
                     bool             force)
{
    if (!force && m_Tracks.ItemCount() > 0) return AP4_SUCCESS;
    Clear();
    m_State = AP4_INDEX_STATE_BUILDING;
    AP4_Result result = BuildFromSampleTable(sample_table, track_id, time_scale);
    if (AP4_FAILED(result)) {
        m_State = AP4_INDEX_STATE_INCONSISTENT;
        return result;
    }
    m_State = AggregateState();
    return AP4_SUCCESS;
}

AP4_Result
AP4_SeekIndex::Build(AP4_Movie& movie, bool force)
{
    if (!force && m_Tracks.ItemCount() > 0) return AP4_SUCCESS;
    Clear();
    m_State = AP4_INDEX_STATE_BUILDING;

    AP4_List<AP4_Track>& tracks = movie.GetTracks();
    for (AP4_List<AP4_Track>::Item* item = tracks.FirstItem();
         item != NULL;
         item = item->GetNext()) {
        AP4_Track* track = item->GetData();
        if (track == NULL) continue;
        AP4_Result result = BuildTrack(*track);
        if (AP4_FAILED(result)) {
            m_State = AP4_INDEX_STATE_INCONSISTENT;
            return result;
        }
    }

    m_State = AggregateState();
    return AP4_SUCCESS;
}

AP4_Result
AP4_SeekIndex::Build(AP4_Movie& movie, AP4_ByteStream& stream, bool force)
{
    (void)stream;
    return Build(movie, force);
}

AP4_Result
AP4_SeekIndex::Validate(AP4_Track& track, bool deep)
{
    AP4_TrackIndexInfo* info = FindTrackInfo(track.GetId());
    if (info == NULL) return AP4_ERROR_NO_SUCH_ITEM;

    AP4_Result result = AP4_SUCCESS;
    AP4_UI64 previous_time = 0;

    for (AP4_Ordinal local = 0; local < info->m_EntryCount; ++local) {
        const AP4_KeyframeIndexEntry& entry = GetEntry(track.GetId(), local);
        if (entry.m_TrackId != track.GetId() ||
            entry.m_TimeScale != track.GetMediaTimeScale() ||
            entry.m_SampleIndex >= track.GetSampleCount()) {
            result = AP4_ERROR_INVALID_FORMAT;
            break;
        }
        if (local > 0 && entry.m_KeyframeTime < previous_time) {
            result = AP4_ERROR_INVALID_FORMAT;
            break;
        }
        previous_time = entry.m_KeyframeTime;

        if (deep && AP4_FAILED(track.ValidateIndexEntry(entry, true))) {
            result = AP4_ERROR_INVALID_FORMAT;
            break;
        }
    }

    if (AP4_FAILED(result)) {
        info->m_IndexState = AP4_INDEX_STATE_INCONSISTENT;
        ApplyTrackStateToEntries(*info);
        m_State = AggregateState();
        return result;
    }

    info->m_IndexState = info->m_EntryCount > 0
                         ? AP4_INDEX_STATE_VALID
                         : AP4_INDEX_STATE_NO_KEYFRAMES;
    ApplyTrackStateToEntries(*info);
    m_State = AggregateState();
    return AP4_SUCCESS;
}

AP4_Result
AP4_SeekIndex::Validate(AP4_Movie& movie, bool deep)
{
    AP4_List<AP4_Track>& tracks = movie.GetTracks();
    for (AP4_List<AP4_Track>::Item* item = tracks.FirstItem();
         item != NULL;
         item = item->GetNext()) {
        AP4_Track* track = item->GetData();
        if (track == NULL) continue;
        AP4_Result result = Validate(*track, deep);
        if (AP4_FAILED(result)) return result;
    }
    return AP4_SUCCESS;
}

AP4_Result
AP4_SeekIndex::Seek(AP4_UI32 track_id,
                    AP4_UI64 time_units,
                    bool     before,
                    AP4_KeyframeIndexEntry& entry)
{
    const AP4_TrackIndexInfo* info = FindTrackInfo(track_id);
    if (info == NULL || info->m_EntryCount == 0) return AP4_ERROR_OUT_OF_RANGE;
    if (info->m_FirstEntry + info->m_EntryCount > m_Entries.ItemCount()) {
        return AP4_ERROR_INVALID_STATE;
    }

    AP4_Ordinal low = 0;
    AP4_Ordinal high = info->m_EntryCount;
    while (low < high) {
        AP4_Ordinal middle = low + (high - low) / 2;
        const AP4_KeyframeIndexEntry& candidate =
            m_Entries[info->m_FirstEntry + middle];
        if (candidate.m_KeyframeTime <= time_units) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }

    AP4_Ordinal chosen;
    if (before) {
        chosen = (low == 0) ? 0 : low - 1;
    } else {
        chosen = (low >= info->m_EntryCount) ? info->m_EntryCount - 1 : low;
    }

    entry = m_Entries[info->m_FirstEntry + chosen];
    return AP4_SUCCESS;
}

AP4_Result
AP4_SeekIndex::SeekMs(AP4_UI32 track_id,
                      AP4_UI32 time_ms,
                      bool     before,
                      AP4_KeyframeIndexEntry& entry)
{
    const AP4_TrackIndexInfo* info = FindTrackInfo(track_id);
    if (info == NULL || info->m_TimeScale == 0) return AP4_ERROR_INVALID_PARAMETERS;
    AP4_UI64 time_units = AP4_ConvertTime((AP4_UI64)time_ms, 1000, info->m_TimeScale);
    return Seek(track_id, time_units, before, entry);
}

AP4_Ordinal
AP4_SeekIndex::GetNearestSyncSampleIndex(AP4_UI32    track_id,
                                         AP4_Ordinal sample_index,
                                         bool        before,
                                         AP4_Cardinal sample_count)
{
    (void)sample_count;
    const AP4_TrackIndexInfo* info = FindTrackInfo(track_id);
    if (info == NULL || info->m_EntryCount == 0) {
        return before ? 0 : sample_count;
    }

    if (before) {
        AP4_Ordinal low = 0;
        AP4_Ordinal high = info->m_EntryCount;
        while (low < high) {
            AP4_Ordinal middle = low + (high - low) / 2;
            if (GetEntry(track_id, middle).m_SampleIndex <= sample_index) {
                low = middle + 1;
            } else {
                high = middle;
            }
        }
        return GetEntry(track_id, low == 0 ? 0 : low - 1).m_SampleIndex;
    }

    AP4_Ordinal low = 0;
    AP4_Ordinal high = info->m_EntryCount;
    while (low < high) {
        AP4_Ordinal middle = low + (high - low) / 2;
        if (GetEntry(track_id, middle).m_SampleIndex < sample_index) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    if (low >= info->m_EntryCount) return GetEntry(track_id, info->m_EntryCount - 1).m_SampleIndex;
    return GetEntry(track_id, low).m_SampleIndex;
}

AP4_Result
AP4_SeekIndex::Write(AP4_ByteStream& stream) const
{
    AP4_CHECK(stream.WriteUI32(MAGIC));
    AP4_CHECK(stream.WriteUI32(VERSION));
    AP4_CHECK(stream.WriteUI32((AP4_UI32)GetState()));
    AP4_CHECK(stream.WriteUI32(m_Tracks.ItemCount()));

    for (AP4_Cardinal track_index = 0; track_index < m_Tracks.ItemCount(); ++track_index) {
        const AP4_TrackIndexInfo& info = m_Tracks[track_index];
        AP4_CHECK(stream.WriteUI32(info.m_TrackId));
        AP4_CHECK(stream.WriteUI32(info.m_TimeScale));
        AP4_CHECK(stream.WriteUI32(info.m_SampleCount));
        AP4_CHECK(stream.WriteUI32((AP4_UI32)info.m_IndexState));
        AP4_CHECK(stream.WriteUI32(info.m_EntryCount));

        for (AP4_Ordinal local = 0; local < info.m_EntryCount; ++local) {
            const AP4_KeyframeIndexEntry& entry = GetEntry(info.m_TrackId, local);
            AP4_CHECK(stream.WriteUI32(entry.m_TrackId));
            AP4_CHECK(stream.WriteUI64(entry.m_KeyframeTime));
            AP4_CHECK(stream.WriteUI64(entry.m_KeyframeCts));
            AP4_CHECK(stream.WriteUI32(entry.m_TimeScale));
            AP4_CHECK(stream.WriteUI32(entry.m_SampleIndex));
            AP4_CHECK(stream.WriteUI64(entry.m_Offset));
            AP4_CHECK(stream.WriteUI32(entry.m_Size));
            AP4_CHECK(stream.WriteUI32((AP4_UI32)entry.m_IndexState));
        }
    }

    return AP4_SUCCESS;
}

AP4_Result
AP4_SeekIndex::Read(AP4_ByteStream& stream)
{
    Clear();

    AP4_UI32 magic = 0;
    AP4_UI32 version = 0;
    AP4_UI32 state = 0;
    AP4_UI32 track_count = 0;
    AP4_Result result = stream.ReadUI32(magic);
    if (AP4_FAILED(result)) {
        m_Truncated = true;
        m_State = AP4_INDEX_STATE_TRUNCATED;
        return AP4_ERROR_NOT_ENOUGH_DATA;
    }
    result = stream.ReadUI32(version);
    if (AP4_FAILED(result)) {
        m_Truncated = true;
        m_State = AP4_INDEX_STATE_TRUNCATED;
        return AP4_ERROR_NOT_ENOUGH_DATA;
    }
    if (magic != MAGIC || version != VERSION) {
        m_State = AP4_INDEX_STATE_INCONSISTENT;
        return AP4_ERROR_INVALID_FORMAT;
    }

    if (AP4_FAILED(stream.ReadUI32(state)) ||
        AP4_FAILED(stream.ReadUI32(track_count))) {
        m_Truncated = true;
        m_State = AP4_INDEX_STATE_TRUNCATED;
        return AP4_ERROR_NOT_ENOUGH_DATA;
    }

    for (AP4_UI32 track_index = 0; track_index < track_count; ++track_index) {
        AP4_UI32 track_id = 0;
        AP4_UI32 time_scale = 0;
        AP4_UI32 sample_count = 0;
        AP4_UI32 track_state = 0;
        AP4_UI32 entry_count = 0;
        if (AP4_FAILED(stream.ReadUI32(track_id)) ||
            AP4_FAILED(stream.ReadUI32(time_scale)) ||
            AP4_FAILED(stream.ReadUI32(sample_count)) ||
            AP4_FAILED(stream.ReadUI32(track_state)) ||
            AP4_FAILED(stream.ReadUI32(entry_count))) {
            m_Truncated = true;
            m_State = AP4_INDEX_STATE_TRUNCATED;
            return AP4_ERROR_NOT_ENOUGH_DATA;
        }

        result = AddTrack(track_id,
                          time_scale,
                          sample_count,
                          (AP4_IndexState)track_state);
        if (AP4_FAILED(result)) {
            m_State = AP4_INDEX_STATE_INCONSISTENT;
            return result;
        }

        for (AP4_UI32 entry_index = 0; entry_index < entry_count; ++entry_index) {
            AP4_UI32 entry_track_id = 0;
            AP4_UI64 keyframe_time = 0;
            AP4_UI64 keyframe_cts = 0;
            AP4_UI32 entry_time_scale = 0;
            AP4_UI32 sample_index = 0;
            AP4_UI64 offset = 0;
            AP4_UI32 size = 0;
            AP4_UI32 entry_state = 0;
            if (AP4_FAILED(stream.ReadUI32(entry_track_id)) ||
                AP4_FAILED(stream.ReadUI64(keyframe_time)) ||
                AP4_FAILED(stream.ReadUI64(keyframe_cts)) ||
                AP4_FAILED(stream.ReadUI32(entry_time_scale)) ||
                AP4_FAILED(stream.ReadUI32(sample_index)) ||
                AP4_FAILED(stream.ReadUI64(offset)) ||
                AP4_FAILED(stream.ReadUI32(size)) ||
                AP4_FAILED(stream.ReadUI32(entry_state))) {
                m_Truncated = true;
                m_State = AP4_INDEX_STATE_TRUNCATED;
                return AP4_ERROR_NOT_ENOUGH_DATA;
            }

            AP4_KeyframeIndexEntry entry(entry_track_id,
                                          keyframe_time,
                                          keyframe_cts,
                                          entry_time_scale,
                                          sample_index,
                                          (AP4_Position)offset,
                                          size,
                                          (AP4_IndexState)entry_state);
            result = AddEntry(entry);
            if (AP4_FAILED(result)) {
                m_State = AP4_INDEX_STATE_INCONSISTENT;
                return result;
            }
        }
    }

    m_Truncated = false;
    m_State = AggregateState();
    (void)state;
    return AP4_SUCCESS;
}
