#include "Ap4Chapters.h"
#include "Ap4AtomFactory.h"
#include "Ap4ByteStream.h"
#include "Ap4ContainerAtom.h"
#include "Ap4DataBuffer.h"
#include "Ap4HdlrAtom.h"
#include "Ap4MoovAtom.h"
#include "Ap4Movie.h"
#include "Ap4Sample.h"
#include "Ap4SampleEntry.h"
#include "Ap4SampleTable.h"
#include "Ap4SyntheticSampleTable.h"
#include "Ap4Track.h"
#include "Ap4TrakAtom.h"
#include "Ap4TrefTypeAtom.h"
#include "Ap4Utils.h"

#include <string.h>

AP4_DEFINE_DYNAMIC_CAST_ANCHOR(AP4_ChplAtom)

/*----------------------------------------------------------------------
|   AP4_ChapterStateToString
+---------------------------------------------------------------------*/
const char*
AP4_ChapterStateToString(AP4_ChapterState state)
{
    switch (state) {
        case AP4_CHAPTER_STATE_VALID:         return "valid";
        case AP4_CHAPTER_STATE_MISSING_START: return "missing-start";
        case AP4_CHAPTER_STATE_MISSING_END:   return "missing-end";
        case AP4_CHAPTER_STATE_MISSING_TITLE: return "missing-title";
        case AP4_CHAPTER_STATE_MISSING_TRACK: return "missing-track";
        case AP4_CHAPTER_STATE_FALLBACK:      return "fallback";
        case AP4_CHAPTER_STATE_INVALID:       return "invalid";
        default:                              return "unknown";
    }
}

/*----------------------------------------------------------------------
|   AP4_ChapterConvertTime
+---------------------------------------------------------------------*/
AP4_UI64
AP4_ChapterConvertTime(AP4_UI64 value,
                       AP4_UI32 from_time_scale,
                       AP4_UI32 to_time_scale)
{
    if (from_time_scale == 0 || to_time_scale == 0) return 0;
    if (from_time_scale == to_time_scale) return value;

    AP4_UI64 whole = value/from_time_scale;
    AP4_UI64 remainder = value%from_time_scale;

    AP4_UI64 maximum = ~((AP4_UI64)0);
    if (whole > maximum/to_time_scale) return maximum;

    AP4_UI64 converted = whole*to_time_scale;
    AP4_UI64 product = remainder*to_time_scale;
    AP4_UI64 fraction = product/from_time_scale;

    if ((product%from_time_scale) >= ((AP4_UI64)from_time_scale+1)/2) {
        ++fraction;
    }

    if (converted > maximum-fraction) return maximum;
    return converted+fraction;
}

/*----------------------------------------------------------------------
|   AP4_Chapter
+---------------------------------------------------------------------*/
AP4_Chapter::AP4_Chapter() :
    m_StartTime(AP4_CHAPTER_TIME_MISSING),
    m_EndTime(AP4_CHAPTER_TIME_MISSING),
    m_Title(),
    m_TrackId(0),
    m_TimeScale(AP4_CHAPTER_DEFAULT_TIME_SCALE),
    m_State(AP4_CHAPTER_STATE_MISSING_START)
{
}

AP4_Chapter::AP4_Chapter(AP4_UI64    start_time,
                         AP4_UI64    end_time,
                         const char* title,
                         AP4_UI32    track_id,
                         AP4_UI32    time_scale) :
    m_StartTime(start_time),
    m_EndTime(end_time),
    m_Title(title ? title : ""),
    m_TrackId(track_id),
    m_TimeScale(time_scale),
    m_State(AP4_CHAPTER_STATE_VALID)
{
    if (m_StartTime == AP4_CHAPTER_TIME_MISSING) {
        m_State = AP4_CHAPTER_STATE_MISSING_START;
    } else if (m_EndTime == AP4_CHAPTER_TIME_MISSING) {
        m_State = AP4_CHAPTER_STATE_MISSING_END;
    } else if (m_Title.GetLength() == 0) {
        m_State = AP4_CHAPTER_STATE_MISSING_TITLE;
    } else if (m_TrackId == 0) {
        m_State = AP4_CHAPTER_STATE_MISSING_TRACK;
    }
}

AP4_UI64
AP4_Chapter::GetStartTimeMs() const
{
    if (m_StartTime == AP4_CHAPTER_TIME_MISSING || m_TimeScale == 0) return 0;
    return AP4_ChapterConvertTime(m_StartTime, m_TimeScale, 1000);
}

AP4_UI64
AP4_Chapter::GetEndTimeMs() const
{
    if (m_EndTime == AP4_CHAPTER_TIME_MISSING || m_TimeScale == 0) return 0;
    return AP4_ChapterConvertTime(m_EndTime, m_TimeScale, 1000);
}

AP4_UI64
AP4_Chapter::GetDurationMs() const
{
    AP4_UI64 start = GetStartTimeMs();
    AP4_UI64 end = GetEndTimeMs();
    return end > start ? end-start : 0;
}

/*----------------------------------------------------------------------
|   AP4_ChplAtom::Create
+---------------------------------------------------------------------*/
AP4_ChplAtom*
AP4_ChplAtom::Create(AP4_Size size, AP4_ByteStream& stream)
{
    if (size < AP4_FULL_ATOM_HEADER_SIZE+1) return NULL;

    AP4_UI08 version;
    AP4_UI32 flags;
    if (AP4_FAILED(AP4_Atom::ReadFullHeader(stream, version, flags))) {
        return NULL;
    }

    return new AP4_ChplAtom(size, version, flags, stream);
}

/*----------------------------------------------------------------------
|   AP4_ChplAtom::AP4_ChplAtom
+---------------------------------------------------------------------*/
AP4_ChplAtom::AP4_ChplAtom() :
    AP4_Atom(AP4_ATOM_TYPE_CHPL,
             AP4_FULL_ATOM_HEADER_SIZE+4+1,
             1,
             0)
{
    m_Reserved[0] = m_Reserved[1] = m_Reserved[2] = m_Reserved[3] = 0;
}

/*----------------------------------------------------------------------
|   AP4_ChplAtom::AP4_ChplAtom
+---------------------------------------------------------------------*/
AP4_ChplAtom::AP4_ChplAtom(AP4_Size        size,
                           AP4_UI08        version,
                           AP4_UI32        flags,
                           AP4_ByteStream& stream) :
    AP4_Atom(AP4_ATOM_TYPE_CHPL, size, version, flags)
{
    m_Reserved[0] = m_Reserved[1] = m_Reserved[2] = m_Reserved[3] = 0;

    AP4_UI64 bytes_left = size > AP4_FULL_ATOM_HEADER_SIZE
                          ? size-AP4_FULL_ATOM_HEADER_SIZE
                          : 0;

    if (version >= 1) {
        if (bytes_left < 4) return;
        stream.Read(m_Reserved, 4);
        bytes_left -= 4;
    }

    if (bytes_left < 1) return;
    AP4_UI08 count = 0;
    stream.ReadUI08(count);
    bytes_left -= 1;

    for (AP4_UI08 index = 0; index < count; ++index) {
        if (bytes_left < 9) break;

        AP4_UI64 start_time = 0;
        AP4_UI08 title_length = 0;
        if (AP4_FAILED(stream.ReadUI64(start_time))) break;
        if (AP4_FAILED(stream.ReadUI08(title_length))) break;
        bytes_left -= 9;

        if (bytes_left < title_length) break;
        char title[256];
        AP4_SetMemory(title, 0, sizeof(title));
        if (title_length && AP4_FAILED(stream.Read(title, title_length))) break;
        title[title_length] = '\0';
        bytes_left -= title_length;

        m_Entries.Append(Entry(start_time, title));
    }

    UpdateSize();
}

/*----------------------------------------------------------------------
|   AP4_ChplAtom::Clear
+---------------------------------------------------------------------*/
AP4_Result
AP4_ChplAtom::Clear()
{
    m_Entries.Clear();
    UpdateSize();
    return AP4_SUCCESS;
}

/*----------------------------------------------------------------------
|   AP4_ChplAtom::UTF8 prefix helper
+---------------------------------------------------------------------*/
static AP4_Size
AP4_ChplTitleLength(const char* title)
{
    if (title == NULL || title[0] == '\0') return 0;

    AP4_Size length = (AP4_Size)strlen(title);
    if (length <= 255) return length;

    AP4_Size prefix = 255;
    while (prefix > 0 &&
           (static_cast<unsigned char>(title[prefix]) & 0xC0) == 0x80) {
        --prefix;
    }
    return prefix;
}

/*----------------------------------------------------------------------
|   AP4_ChplAtom::AddChapter
+---------------------------------------------------------------------*/
AP4_Result
AP4_ChplAtom::AddChapter(AP4_UI64 start_time_100ns, const char* title)
{
    const char* safe_title = title ? title : "";
    AP4_Size title_length = AP4_ChplTitleLength(safe_title);
    Entry entry(start_time_100ns,
                AP4_String(safe_title, title_length).GetChars());
    AP4_Result result = m_Entries.Append(entry);
    if (AP4_FAILED(result)) return result;
    UpdateSize();
    return AP4_SUCCESS;
}

/*----------------------------------------------------------------------
|   AP4_ChplAtom::SetChapter
+---------------------------------------------------------------------*/
AP4_Result
AP4_ChplAtom::SetChapter(AP4_Cardinal index,
                         AP4_UI64     start_time_100ns,
                         const char*  title)
{
    if (index >= m_Entries.ItemCount()) return AP4_ERROR_OUT_OF_RANGE;

    const char* safe_title = title ? title : "";
    AP4_Size title_length = AP4_ChplTitleLength(safe_title);
    m_Entries[index].m_StartTime = start_time_100ns;
    m_Entries[index].m_Title.Assign(safe_title, title_length);
    UpdateSize();
    return AP4_SUCCESS;
}

/*----------------------------------------------------------------------
|   AP4_ChplAtom::GetStartTime
+---------------------------------------------------------------------*/
AP4_UI64
AP4_ChplAtom::GetStartTime(AP4_Cardinal index) const
{
    return index < m_Entries.ItemCount() ? m_Entries[index].m_StartTime : 0;
}

/*----------------------------------------------------------------------
|   AP4_ChplAtom::GetTitle
+---------------------------------------------------------------------*/
const AP4_String&
AP4_ChplAtom::GetTitle(AP4_Cardinal index) const
{
    static AP4_String empty;
    return index < m_Entries.ItemCount() ? m_Entries[index].m_Title : empty;
}

/*----------------------------------------------------------------------
|   AP4_ChplAtom::UpdateSize
+---------------------------------------------------------------------*/
void
AP4_ChplAtom::UpdateSize()
{
    AP4_UI64 size = AP4_FULL_ATOM_HEADER_SIZE+4+1;
    for (AP4_Cardinal index = 0; index < m_Entries.ItemCount(); ++index) {
        size += 8+1+m_Entries[index].m_Title.GetLength();
    }
    if (size > 0xFFFFFFFF) {
        SetSize64(size);
    } else {
        SetSize32((AP4_UI32)size);
    }
}

/*----------------------------------------------------------------------
|   AP4_ChplAtom::WriteFields
+---------------------------------------------------------------------*/
AP4_Result
AP4_ChplAtom::WriteFields(AP4_ByteStream& stream)
{
    AP4_Result result = stream.Write(m_Reserved, 4);
    if (AP4_FAILED(result)) return result;

    AP4_Cardinal count = m_Entries.ItemCount();
    if (count > 255) count = 255;
    result = stream.WriteUI08((AP4_UI08)count);
    if (AP4_FAILED(result)) return result;

    for (AP4_Cardinal index = 0; index < count; ++index) {
        const Entry& entry = m_Entries[index];
        result = stream.WriteUI64(entry.m_StartTime);
        if (AP4_FAILED(result)) return result;

        AP4_Size title_length = entry.m_Title.GetLength();
        if (title_length > 255) title_length = 255;
        result = stream.WriteUI08((AP4_UI08)title_length);
        if (AP4_FAILED(result)) return result;
        if (title_length) {
            result = stream.Write(entry.m_Title.GetChars(), title_length);
            if (AP4_FAILED(result)) return result;
        }
    }

    return AP4_SUCCESS;
}

/*----------------------------------------------------------------------
|   AP4_ChplAtom::InspectFields
+---------------------------------------------------------------------*/
AP4_Result
AP4_ChplAtom::InspectFields(AP4_AtomInspector& inspector)
{
    inspector.AddField("chapter_count", m_Entries.ItemCount());
    for (AP4_Cardinal index = 0; index < m_Entries.ItemCount(); ++index) {
        inspector.AddField("start_time_100ns",
                           m_Entries[index].m_StartTime);
        inspector.AddField("title", m_Entries[index].m_Title.GetChars());
    }
    return AP4_SUCCESS;
}

/*----------------------------------------------------------------------
|   AP4_ChapterTable
+---------------------------------------------------------------------*/
AP4_ChapterTable::AP4_ChapterTable(AP4_UI32 time_scale, AP4_UI64 duration) :
    m_TimeScale(time_scale),
    m_Duration(duration)
{
}

/*----------------------------------------------------------------------
|   AP4_ChapterTable::Clear
+---------------------------------------------------------------------*/
AP4_Result
AP4_ChapterTable::Clear()
{
    return m_Chapters.Clear();
}

/*----------------------------------------------------------------------
|   AP4_ChapterTable::AddChapter
+---------------------------------------------------------------------*/
AP4_Result
AP4_ChapterTable::AddChapter(const AP4_Chapter& chapter)
{
    AP4_Chapter value = chapter;
    if (value.m_TimeScale == 0) value.m_TimeScale = m_TimeScale;
    return m_Chapters.Append(value);
}

/*----------------------------------------------------------------------
|   AP4_ChapterTable::AddChapter
+---------------------------------------------------------------------*/
AP4_Result
AP4_ChapterTable::AddChapter(AP4_UI64    start_time,
                             AP4_UI64    end_time,
                             const char* title,
                             AP4_UI32    track_id)
{
    return AddChapter(AP4_Chapter(start_time,
                                  end_time,
                                  title,
                                  track_id,
                                  m_TimeScale));
}

/*----------------------------------------------------------------------
|   AP4_ChapterTable::AddChapterMs
+---------------------------------------------------------------------*/
AP4_Result
AP4_ChapterTable::AddChapterMs(AP4_UI64    start_time_ms,
                               AP4_UI64    end_time_ms,
                               const char* title,
                               AP4_UI32    track_id)
{
    AP4_UI64 start = end_time_ms == AP4_CHAPTER_TIME_MISSING
                    ? AP4_CHAPTER_TIME_MISSING
                    : AP4_ChapterConvertTime(start_time_ms,
                                             AP4_CHAPTER_DEFAULT_TIME_SCALE,
                                             m_TimeScale);
    AP4_UI64 end = end_time_ms == AP4_CHAPTER_TIME_MISSING
                  ? AP4_CHAPTER_TIME_MISSING
                  : AP4_ChapterConvertTime(end_time_ms,
                                           AP4_CHAPTER_DEFAULT_TIME_SCALE,
                                           m_TimeScale);
    return AddChapter(start, end, title, track_id);
}

/*----------------------------------------------------------------------
|   AP4_ChapterTable::GetChapter
+---------------------------------------------------------------------*/
const AP4_Chapter&
AP4_ChapterTable::GetChapter(AP4_Ordinal index) const
{
    static AP4_Chapter empty;
    return index < m_Chapters.ItemCount() ? m_Chapters[index] : empty;
}

/*----------------------------------------------------------------------
|   AP4_ChapterTable::UseChapter
+---------------------------------------------------------------------*/
AP4_Chapter&
AP4_ChapterTable::UseChapter(AP4_Ordinal index)
{
    return m_Chapters[index];
}

/*----------------------------------------------------------------------
|   AP4_ChapterTable::SetTimeScale
+---------------------------------------------------------------------*/
AP4_Result
AP4_ChapterTable::SetTimeScale(AP4_UI32 time_scale)
{
    return ConvertToTimeScale(time_scale);
}

/*----------------------------------------------------------------------
|   AP4_ChapterTable::SetDuration
+---------------------------------------------------------------------*/
AP4_Result
AP4_ChapterTable::SetDuration(AP4_UI64 duration)
{
    m_Duration = duration;
    return AP4_SUCCESS;
}

/*----------------------------------------------------------------------
|   AP4_ChapterTable::ConvertToTimeScale
+---------------------------------------------------------------------*/
AP4_Result
AP4_ChapterTable::ConvertToTimeScale(AP4_UI32 target_time_scale)
{
    if (m_Chapters.ItemCount() > 0 && target_time_scale == 0) {
        return AP4_ERROR_INVALID_PARAMETERS;
    }

    for (AP4_Cardinal index = 0; index < m_Chapters.ItemCount(); ++index) {
        AP4_Chapter& chapter = m_Chapters[index];
        AP4_UI32 source_time_scale = chapter.m_TimeScale
                                     ? chapter.m_TimeScale
                                     : m_TimeScale;
        if (source_time_scale == 0) {
            return AP4_ERROR_INVALID_PARAMETERS;
        }
        if (chapter.m_StartTime != AP4_CHAPTER_TIME_MISSING) {
            chapter.m_StartTime = AP4_ChapterConvertTime(chapter.m_StartTime,
                                                         source_time_scale,
                                                         target_time_scale);
        }
        if (chapter.m_EndTime != AP4_CHAPTER_TIME_MISSING) {
            chapter.m_EndTime = AP4_ChapterConvertTime(chapter.m_EndTime,
                                                       source_time_scale,
                                                       target_time_scale);
        }
        chapter.m_TimeScale = target_time_scale;
    }

    if (m_Duration && m_TimeScale) {
        m_Duration = AP4_ChapterConvertTime(m_Duration,
                                            m_TimeScale,
                                            target_time_scale);
    }
    m_TimeScale = target_time_scale;
    return AP4_SUCCESS;
}

/*----------------------------------------------------------------------
|   chapter sort helper
+---------------------------------------------------------------------*/
static bool
AP4_ChapterComesBefore(const AP4_Chapter& left, const AP4_Chapter& right)
{
    if (left.m_StartTime != right.m_StartTime) {
        return left.m_StartTime < right.m_StartTime;
    }
    if (left.m_TrackId != right.m_TrackId) {
        return left.m_TrackId < right.m_TrackId;
    }
    return left.m_EndTime < right.m_EndTime;
}

static void
AP4_SortChapters(AP4_Array<AP4_Chapter>& chapters)
{
    for (AP4_Cardinal index = 1; index < chapters.ItemCount(); ++index) {
        AP4_Chapter value = chapters[index];
        AP4_Cardinal position = index;
        while (position > 0 &&
               AP4_ChapterComesBefore(value, chapters[position-1])) {
            chapters[position] = chapters[position-1];
            --position;
        }
        chapters[position] = value;
    }
}

/*----------------------------------------------------------------------
|   AP4_ChapterTable::Normalize
+---------------------------------------------------------------------*/
AP4_Result
AP4_ChapterTable::Normalize(AP4_UI64 duration,
                            AP4_UI32 fallback_track_id,
                            bool     default_titles,
                            bool     create_default_if_empty)
{
    if (m_TimeScale == 0) return AP4_ERROR_INVALID_PARAMETERS;

    AP4_Result result = ConvertToTimeScale(m_TimeScale);
    if (AP4_FAILED(result)) return result;

    AP4_UI64 effective_duration = duration ? duration : m_Duration;
    if (duration) m_Duration = duration;

    if (m_Chapters.ItemCount() == 0) {
        if (!create_default_if_empty || effective_duration == 0) {
            return AP4_SUCCESS;
        }
        AP4_Chapter chapter(0,
                            effective_duration,
                            "Full Video",
                            fallback_track_id,
                            m_TimeScale);
        chapter.m_State = AP4_CHAPTER_STATE_FALLBACK;
        return m_Chapters.Append(chapter);
    }

    AP4_SortChapters(m_Chapters);

    for (AP4_Cardinal index = 0; index < m_Chapters.ItemCount(); ++index) {
        AP4_Chapter& chapter = m_Chapters[index];

        if (chapter.m_TrackId == 0 && fallback_track_id != 0) {
            chapter.m_TrackId = fallback_track_id;
            if (chapter.m_State == AP4_CHAPTER_STATE_VALID) {
                chapter.m_State = AP4_CHAPTER_STATE_FALLBACK;
            }
        }

        if (chapter.m_StartTime == AP4_CHAPTER_TIME_MISSING) {
            chapter.m_StartTime = 0;
            chapter.m_State = AP4_CHAPTER_STATE_FALLBACK;
        }

        if (chapter.m_EndTime == AP4_CHAPTER_TIME_MISSING) {
            AP4_UI64 next_start = AP4_CHAPTER_TIME_MISSING;
            for (AP4_Cardinal next = index+1;
                 next < m_Chapters.ItemCount();
                 ++next) {
                if (m_Chapters[next].m_TrackId == chapter.m_TrackId) {
                    next_start = m_Chapters[next].m_StartTime;
                    break;
                }
            }
            if (next_start != AP4_CHAPTER_TIME_MISSING &&
                next_start != AP4_CHAPTER_TIME_MISSING) {
                chapter.m_EndTime = next_start;
            } else if (effective_duration != 0) {
                chapter.m_EndTime = effective_duration;
            }
            if (chapter.m_EndTime == AP4_CHAPTER_TIME_MISSING) {
                return AP4_ERROR_INVALID_PARAMETERS;
            }
            chapter.m_State = AP4_CHAPTER_STATE_FALLBACK;
        }

        if (default_titles && chapter.m_Title.GetLength() == 0) {
            char title[32];
            AP4_FormatString(title, sizeof(title), "Chapter %u", index+1);
            chapter.m_Title = title;
            if (chapter.m_State == AP4_CHAPTER_STATE_VALID) {
                chapter.m_State = AP4_CHAPTER_STATE_FALLBACK;
            }
        }

        if (chapter.m_EndTime <= chapter.m_StartTime) {
            return AP4_ERROR_INVALID_PARAMETERS;
        }
    }

    return AP4_SUCCESS;
}

/*----------------------------------------------------------------------
|   AP4_ChapterTable::Validate
+---------------------------------------------------------------------*/
AP4_Result
AP4_ChapterTable::Validate() const
{
    AP4_Movie* no_movie = NULL;
    return Validate(m_Duration, m_TimeScale, no_movie, false);
}

/*----------------------------------------------------------------------
|   AP4_ChapterTable::Validate
+---------------------------------------------------------------------*/
AP4_Result
AP4_ChapterTable::Validate(AP4_UI64 movie_duration,
                           AP4_UI32 movie_time_scale,
                           AP4_Movie* movie,
                           bool     check_track_refs) const
{
    if (m_TimeScale == 0 || movie_time_scale == 0) {
        return AP4_ERROR_INVALID_PARAMETERS;
    }

    if (m_Chapters.ItemCount() == 0) return AP4_SUCCESS;

    AP4_Array<AP4_Chapter> sorted;
    for (AP4_Cardinal index = 0; index < m_Chapters.ItemCount(); ++index) {
        const AP4_Chapter& chapter = m_Chapters[index];
        AP4_UI32 source_time_scale = chapter.m_TimeScale
                                     ? chapter.m_TimeScale
                                     : m_TimeScale;
        if (source_time_scale == 0) return AP4_ERROR_INVALID_PARAMETERS;
        if (chapter.m_StartTime == AP4_CHAPTER_TIME_MISSING ||
            chapter.m_EndTime == AP4_CHAPTER_TIME_MISSING) {
            return AP4_ERROR_INVALID_PARAMETERS;
        }
        if (chapter.m_Title.GetLength() == 0) {
            return AP4_ERROR_INVALID_PARAMETERS;
        }
        if (chapter.m_EndTime <= chapter.m_StartTime) {
            return AP4_ERROR_INVALID_PARAMETERS;
        }

        AP4_UI64 start = AP4_ChapterConvertTime(chapter.m_StartTime,
                                                source_time_scale,
                                                movie_time_scale);
        AP4_UI64 end = AP4_ChapterConvertTime(chapter.m_EndTime,
                                              source_time_scale,
                                              movie_time_scale);
        if (movie_duration != 0 &&
            (start > movie_duration || end > movie_duration)) {
            return AP4_ERROR_OUT_OF_RANGE;
        }

        if (check_track_refs && movie != NULL && chapter.m_TrackId != 0) {
            if (movie->GetTrack(chapter.m_TrackId) == NULL) {
                return AP4_ERROR_NO_SUCH_ITEM;
            }
        }

        AP4_Chapter converted = chapter;
        converted.m_StartTime = start;
        converted.m_EndTime = end;
        converted.m_TimeScale = movie_time_scale;
        sorted.Append(converted);
    }

    AP4_SortChapters(sorted);

    AP4_UI32 previous_track = 0;
    AP4_UI64 previous_end = 0;
    bool have_previous = false;
    for (AP4_Cardinal index = 0; index < sorted.ItemCount(); ++index) {
        const AP4_Chapter& chapter = sorted[index];
        if (have_previous && chapter.m_TrackId == previous_track) {
            if (chapter.m_StartTime < previous_end) {
                return AP4_ERROR_INVALID_PARAMETERS;
            }
        }
        previous_track = chapter.m_TrackId;
        previous_end = chapter.m_EndTime;
        have_previous = true;
    }

    return AP4_SUCCESS;
}

/*----------------------------------------------------------------------
|   AP4_ChapterTable::Validate
+---------------------------------------------------------------------*/
AP4_Result
AP4_ChapterTable::Validate(AP4_Movie& movie, bool check_track_refs) const
{
    return Validate(movie.GetDuration(),
                    movie.GetTimeScale(),
                    &movie,
                    check_track_refs);
}

/*----------------------------------------------------------------------
|   AP4_ChapterTable::BuildChplAtom
+---------------------------------------------------------------------*/
AP4_Result
AP4_ChapterTable::BuildChplAtom(AP4_ChplAtom*& atom,
                                AP4_Cardinal maximum_entries) const
{
    atom = NULL;

    AP4_Result result = Validate();
    if (AP4_FAILED(result)) return result;

    AP4_ChplAtom* chapters = new AP4_ChplAtom();
    if (chapters == NULL) return AP4_ERROR_OUT_OF_MEMORY;

    AP4_Cardinal count = m_Chapters.ItemCount();
    if (count > maximum_entries) count = maximum_entries;
    if (count > 255) count = 255;

    for (AP4_Cardinal index = 0; index < count; ++index) {
        const AP4_Chapter& chapter = m_Chapters[index];
        AP4_UI32 source_time_scale = chapter.m_TimeScale
                                     ? chapter.m_TimeScale
                                     : m_TimeScale;
        AP4_UI64 start = AP4_ChapterConvertTime(chapter.m_StartTime,
                                                source_time_scale,
                                                AP4_CHAPTER_CHPL_TIME_SCALE);
        result = chapters->AddChapter(start, chapter.m_Title.GetChars());
        if (AP4_FAILED(result)) {
            delete chapters;
            return result;
        }
    }

    atom = chapters;
    return AP4_SUCCESS;
}

/*----------------------------------------------------------------------
|   chapter wrapping helpers
+---------------------------------------------------------------------*/
static AP4_UI32
AP4_ChapterFindPreferredTrackId(AP4_Movie& movie)
{
    AP4_Track* video = movie.GetTrack(AP4_Track::TYPE_VIDEO, 0);
    if (video != NULL) return video->GetId();

    AP4_Track* audio = movie.GetTrack(AP4_Track::TYPE_AUDIO, 0);
    if (audio != NULL) return audio->GetId();

    AP4_Track* first = NULL;
    for (AP4_List<AP4_Track>::Item* item = movie.GetTracks().FirstItem();
         item;
         item = item->GetNext()) {
        if (first == NULL) first = item->GetData();
    }
    return first ? first->GetId() : 0;
}

static AP4_ContainerAtom*
AP4_ChapterGetOrCreateTref(AP4_TrakAtom* trak)
{
    if (trak == NULL) return NULL;

    AP4_Atom* atom = trak->GetChild(AP4_ATOM_TYPE_TREF);
    AP4_ContainerAtom* tref = AP4_DYNAMIC_CAST(AP4_ContainerAtom, atom);
    if (tref == NULL) {
        tref = new AP4_ContainerAtom(AP4_ATOM_TYPE_TREF);
        trak->AddChild(tref);
    }
    return tref;
}

static AP4_Result
AP4_ChapterAddTrackReference(AP4_TrakAtom* trak, AP4_UI32 chapter_track_id)
{
    AP4_ContainerAtom* tref = AP4_ChapterGetOrCreateTref(trak);
    if (tref == NULL) return AP4_ERROR_INVALID_STATE;

    AP4_TrefTypeAtom* chap = AP4_DYNAMIC_CAST(
        AP4_TrefTypeAtom,
        tref->GetChild(AP4_ATOM_TYPE_CHAP));
    if (chap == NULL) {
        chap = new AP4_TrefTypeAtom(AP4_ATOM_TYPE_CHAP);
        AP4_Result result = tref->AddChild(chap);
        if (AP4_FAILED(result)) {
            delete chap;
            return result;
        }
    }

    for (AP4_Cardinal index = 0;
         index < chap->GetTrackIds().ItemCount();
         ++index) {
        if (chap->GetTrackIds()[index] == chapter_track_id) {
            return AP4_SUCCESS;
        }
    }
    return chap->AddTrackId(chapter_track_id);
}

static AP4_Result
AP4_ChapterRemoveChpl(AP4_Movie& movie)
{
    AP4_MoovAtom* moov = movie.GetMoovAtom();
    if (moov == NULL) return AP4_ERROR_INVALID_STATE;

    AP4_Atom* udta_atom = moov->GetChild(AP4_ATOM_TYPE_UDTA);
    AP4_ContainerAtom* udta = AP4_DYNAMIC_CAST(AP4_ContainerAtom, udta_atom);
    if (udta == NULL) return AP4_SUCCESS;

    AP4_Atom* chpl = udta->GetChild(AP4_ATOM_TYPE_CHPL);
    if (chpl == NULL) return AP4_SUCCESS;

    AP4_Result result = udta->RemoveChild(chpl);
    if (AP4_FAILED(result)) return result;
    delete chpl;
    return AP4_SUCCESS;
}

static AP4_Result
AP4_ChapterAttachChpl(AP4_Movie& movie, AP4_ChplAtom* chpl)
{
    AP4_MoovAtom* moov = movie.GetMoovAtom();
    if (moov == NULL) return AP4_ERROR_INVALID_STATE;

    AP4_Atom* udta_atom = moov->GetChild(AP4_ATOM_TYPE_UDTA);
    AP4_ContainerAtom* udta = AP4_DYNAMIC_CAST(AP4_ContainerAtom, udta_atom);
    if (udta == NULL) {
        udta = new AP4_ContainerAtom(AP4_ATOM_TYPE_UDTA);
        AP4_Result result = moov->AddChild(udta);
        if (AP4_FAILED(result)) {
            delete udta;
            return result;
        }
    }

    AP4_Result result = AP4_ChapterRemoveChpl(movie);
    if (AP4_FAILED(result)) return result;

    return udta->AddChild(chpl);
}

static AP4_Result
AP4_ChapterCollectOwnerTrackIds(const AP4_ChapterTable& chapters,
                                AP4_Movie&              movie,
                                AP4_Array<AP4_UI32>&    track_ids)
{
    for (AP4_Cardinal index = 0; index < chapters.GetChapterCount(); ++index) {
        AP4_UI32 track_id = chapters.GetChapter(index).GetTrackId();
        if (track_id == 0) continue;
        if (movie.GetTrack(track_id) == NULL) {
            return AP4_ERROR_NO_SUCH_ITEM;
        }
        bool found = false;
        for (AP4_Cardinal i = 0; i < track_ids.ItemCount(); ++i) {
            if (track_ids[i] == track_id) {
                found = true;
                break;
            }
        }
        if (!found) track_ids.Append(track_id);
    }
    return AP4_SUCCESS;
}

static AP4_Result
AP4_ChapterAttachReferences(AP4_Movie&            movie,
                            const AP4_Array<AP4_UI32>& track_ids,
                            AP4_UI32              chapter_track_id)
{
    for (AP4_Cardinal index = 0; index < track_ids.ItemCount(); ++index) {
        AP4_Track* owner = movie.GetTrack(track_ids[index]);
        if (owner == NULL || owner->GetId() == chapter_track_id) continue;
        AP4_Result result = AP4_ChapterAddTrackReference(owner->UseTrakAtom(),
                                                         chapter_track_id);
        if (AP4_FAILED(result)) return result;
    }
    return AP4_SUCCESS;
}

static const AP4_UI08 AP4_CHAPTER_TEXT_SAMPLE_ENTRY[] = {
    0x00, 0x00, 0x00, 0x01,
    0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x01,
    0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x0D,
    'f', 't', 'a', 'b',
    0x00, 0x01,
    0x00, 0x01,
    0x00
};

static const AP4_UI08 AP4_CHAPTER_TEXT_ENCD[] = {
    0x00, 0x00, 0x00, 0x0C,
    'e', 'n', 'c', 'd',
    0x00, 0x00, 0x01, 0x00
};

static AP4_Size
AP4_ChapterTextTitleLength(const AP4_String& title)
{
    AP4_Size length = title.GetLength();
    if (length > 65535) length = 65535;
    return length;
}

static AP4_Size
AP4_ChapterTextSampleSize(const AP4_String& title)
{
    return 2+AP4_ChapterTextTitleLength(title)+sizeof(AP4_CHAPTER_TEXT_ENCD);
}

static AP4_Size
AP4_ChapterWriteTextSample(AP4_Byte* data, AP4_Size offset,
                           const AP4_String& title)
{
    AP4_Size length = AP4_ChapterTextTitleLength(title);
    data[offset]   = (AP4_UI08)(length>>8);
    data[offset+1] = (AP4_UI08)(length&0xFF);
    if (length) {
        AP4_CopyMemory(data+offset+2, title.GetChars(), length);
    }
    offset += 2+length;
    AP4_CopyMemory(data+offset,
                   AP4_CHAPTER_TEXT_ENCD,
                   sizeof(AP4_CHAPTER_TEXT_ENCD));
    return offset+sizeof(AP4_CHAPTER_TEXT_ENCD);
}

static AP4_Result
AP4_ChapterCreateQuickTimeTrack(AP4_Movie&              movie,
                                const AP4_ChapterTable& chapters,
                                AP4_Track*&             chapter_track)
{
    chapter_track = NULL;

    AP4_UI32 movie_time_scale = movie.GetTimeScale();
    AP4_UI32 table_time_scale = chapters.GetTimeScale();
    AP4_UI32 chapter_time_scale = movie_time_scale
                                  ? movie_time_scale
                                  : table_time_scale;
    if (chapter_time_scale == 0) {
        chapter_time_scale = AP4_CHAPTER_DEFAULT_TIME_SCALE;
    }
    if (chapter_time_scale > AP4_CHAPTER_DEFAULT_TIME_SCALE) {
        chapter_time_scale = AP4_CHAPTER_DEFAULT_TIME_SCALE;
    }

    AP4_UI64 first_start = 0;
    if (chapters.GetChapterCount() > 0) {
        const AP4_Chapter& first = chapters.GetChapter(0);
        AP4_UI32 first_scale = first.GetTimeScale()
                               ? first.GetTimeScale()
                               : table_time_scale;
        first_start = AP4_ChapterConvertTime(first.GetStartTime(),
                                             first_scale,
                                             chapter_time_scale);
    }

    AP4_DataBuffer* data = new AP4_DataBuffer();
    if (data == NULL) return AP4_ERROR_OUT_OF_MEMORY;
    AP4_Size total_size = 0;
    if (first_start > 0) {
        total_size += 2+sizeof(AP4_CHAPTER_TEXT_ENCD);
    }
    for (AP4_Cardinal index = 0; index < chapters.GetChapterCount(); ++index) {
        total_size += AP4_ChapterTextSampleSize(
            chapters.GetChapter(index).GetTitle());
    }
    if (total_size == 0) {
        delete data;
        return AP4_SUCCESS;
    }

    AP4_Result result = data->SetDataSize(total_size);
    if (AP4_FAILED(result)) {
        delete data;
        return result;
    }

    AP4_Size offset = 0;
    if (first_start > 0) {
        offset = AP4_ChapterWriteTextSample(data->UseData(),
                                            offset,
                                            AP4_String());
    }

    for (AP4_Cardinal index = 0; index < chapters.GetChapterCount(); ++index) {
        offset = AP4_ChapterWriteTextSample(data->UseData(),
                                            offset,
                                            chapters.GetChapter(index).GetTitle());
    }

    AP4_MemoryByteStream* sample_stream = new AP4_MemoryByteStream(data);
    if (sample_stream == NULL) {
        delete data;
        return AP4_ERROR_OUT_OF_MEMORY;
    }

    AP4_SyntheticSampleTable* sample_table = new AP4_SyntheticSampleTable();
    if (sample_table == NULL) {
        sample_stream->Release();
        return AP4_ERROR_OUT_OF_MEMORY;
    }

    AP4_DataBuffer entry_payload(AP4_CHAPTER_TEXT_SAMPLE_ENTRY,
                                 sizeof(AP4_CHAPTER_TEXT_SAMPLE_ENTRY));
    AP4_UnknownSampleEntry entry(AP4_SAMPLE_FORMAT_TEXT, entry_payload);
    result = sample_table->AddSampleDescription(entry.ToSampleDescription(), true);
    if (AP4_FAILED(result)) {
        delete sample_table;
        sample_stream->Release();
        return result;
    }

    AP4_UI64 media_duration = 0;
    AP4_Size sample_offset = 0;
    if (first_start > 0) {
        AP4_UI32 duration = first_start > 0xFFFFFFFF
                            ? 0xFFFFFFFF
                            : (AP4_UI32)first_start;
        result = sample_table->AddSample(*sample_stream,
                                         0,
                                         AP4_ChapterTextSampleSize(AP4_String()),
                                         duration,
                                         0,
                                         0,
                                         0,
                                         true);
        if (AP4_FAILED(result)) {
            delete sample_table;
            sample_stream->Release();
            return result;
        }
        sample_offset += AP4_ChapterTextSampleSize(AP4_String());
        media_duration = first_start;
    }

    for (AP4_Cardinal index = 0; index < chapters.GetChapterCount(); ++index) {
        const AP4_Chapter& chapter = chapters.GetChapter(index);
        AP4_UI32 source_time_scale = chapter.GetTimeScale()
                                     ? chapter.GetTimeScale()
                                     : table_time_scale;
        AP4_UI64 start = AP4_ChapterConvertTime(chapter.GetStartTime(),
                                                source_time_scale,
                                                chapter_time_scale);
        AP4_UI64 end = AP4_ChapterConvertTime(chapter.GetEndTime(),
                                              source_time_scale,
                                              chapter_time_scale);
        if (end <= start || end-start > 0xFFFFFFFF) {
            delete sample_table;
            sample_stream->Release();
            return AP4_ERROR_OUT_OF_RANGE;
        }
        AP4_Size sample_size = AP4_ChapterTextSampleSize(chapter.GetTitle());
        result = sample_table->AddSample(*sample_stream,
                                         (AP4_Position)sample_offset,
                                         sample_size,
                                         (AP4_UI32)(end-start),
                                         0,
                                         start,
                                         0,
                                         true);
        if (AP4_FAILED(result)) {
            delete sample_table;
            sample_stream->Release();
            return result;
        }
        sample_offset += sample_size;
        media_duration = end;
    }

    AP4_UI64 movie_duration = movie.GetDuration();
    if (movie_duration == 0 && movie_time_scale != 0) {
        movie_duration = AP4_ChapterConvertTime(media_duration,
                                                chapter_time_scale,
                                                movie_time_scale);
    }

    chapter_track = new AP4_Track(AP4_Track::TYPE_TEXT,
                                  sample_table,
                                  0,
                                  movie_time_scale,
                                  movie_duration,
                                  chapter_time_scale,
                                  media_duration,
                                  "und",
                                  0,
                                  0);
    if (chapter_track == NULL) {
        sample_stream->Release();
        return AP4_ERROR_OUT_OF_MEMORY;
    }

    result = movie.AddTrack(chapter_track);
    sample_stream->Release();
    if (AP4_FAILED(result)) {
        delete chapter_track;
        chapter_track = NULL;
        return result;
    }

    return AP4_SUCCESS;
}

/*----------------------------------------------------------------------
|   AP4_ChapterTable::Wrap
+---------------------------------------------------------------------*/
AP4_Result
AP4_ChapterTable::Wrap(AP4_Movie& movie,
                       bool       write_quicktime_track,
                       bool       apply_fallbacks,
                       bool       create_default_if_empty)
{
    AP4_UI32 preferred_track_id = AP4_ChapterFindPreferredTrackId(movie);

    if (apply_fallbacks) {
        AP4_Result result = Normalize(movie.GetDuration(),
                                      preferred_track_id,
                                      true,
                                      create_default_if_empty);
        if (AP4_FAILED(result)) return result;
    } else if (create_default_if_empty &&
               GetChapterCount() == 0 &&
               movie.GetDuration() != 0) {
        AP4_Result result = Normalize(movie.GetDuration(),
                                      preferred_track_id,
                                      true,
                                      true);
        if (AP4_FAILED(result)) return result;
    }

    AP4_ChapterTable packed(*this);

    if (packed.GetChapterCount() == 0) {
        return AP4_ChapterRemoveChpl(movie);
    }

    if (movie.GetTimeScale() == 0 || movie.GetMoovAtom() == NULL) {
        return AP4_ERROR_INVALID_PARAMETERS;
    }

    AP4_Result result = packed.Validate(movie.GetDuration(),
                                        movie.GetTimeScale(),
                                        &movie,
                                        true);
    if (AP4_FAILED(result)) return result;

    AP4_ChplAtom* chpl = NULL;
    result = packed.BuildChplAtom(chpl, AP4_CHAPTER_CHPL_MAX_ENTRIES);
    if (AP4_FAILED(result)) return result;

    result = AP4_ChapterAttachChpl(movie, chpl);
    if (AP4_FAILED(result)) {
        delete chpl;
        return result;
    }

    if (!write_quicktime_track) return AP4_SUCCESS;

    AP4_Array<AP4_UI32> owner_track_ids;
    result = AP4_ChapterCollectOwnerTrackIds(packed, movie, owner_track_ids);
    if (AP4_FAILED(result)) return result;

    AP4_Track* chapter_track = NULL;
    result = AP4_ChapterCreateQuickTimeTrack(movie,
                                             packed,
                                             chapter_track);
    if (AP4_FAILED(result)) return result;
    if (chapter_track == NULL) return AP4_SUCCESS;

    if (owner_track_ids.ItemCount() == 0) {
        for (AP4_List<AP4_Track>::Item* item = movie.GetTracks().FirstItem();
             item;
             item = item->GetNext()) {
            AP4_Track* track = item->GetData();
            if (track == NULL || track->GetId() == chapter_track->GetId()) {
                continue;
            }
            if (track->GetType() == AP4_Track::TYPE_TEXT) continue;
            owner_track_ids.Append(track->GetId());
        }
    }

    return AP4_ChapterAttachReferences(movie,
                                       owner_track_ids,
                                       chapter_track->GetId());
}

/*----------------------------------------------------------------------
|   chapter reading helpers
+---------------------------------------------------------------------*/
static AP4_ChplAtom*
AP4_ChapterFindChpl(AP4_Movie& movie)
{
    AP4_MoovAtom* moov = movie.GetMoovAtom();
    if (moov == NULL) return NULL;

    AP4_Atom* udta_atom = moov->GetChild(AP4_ATOM_TYPE_UDTA);
    AP4_ContainerAtom* udta = AP4_DYNAMIC_CAST(AP4_ContainerAtom, udta_atom);
    if (udta == NULL) return NULL;

    return AP4_DYNAMIC_CAST(AP4_ChplAtom,
                            udta->GetChild(AP4_ATOM_TYPE_CHPL));
}

static AP4_Result
AP4_ChapterCollectTrackRefs(AP4_Movie&          movie,
                            AP4_Array<AP4_UI32>& chapter_track_ids,
                            AP4_Array<AP4_UI32>& owner_track_ids)
{
    for (AP4_List<AP4_Track>::Item* item = movie.GetTracks().FirstItem();
         item;
         item = item->GetNext()) {
        AP4_Track* owner = item->GetData();
        if (owner == NULL) continue;

        AP4_TrakAtom* trak = owner->UseTrakAtom();
        AP4_ContainerAtom* tref = AP4_DYNAMIC_CAST(
            AP4_ContainerAtom,
            trak ? trak->GetChild(AP4_ATOM_TYPE_TREF) : NULL);
        if (tref == NULL) continue;

        AP4_TrefTypeAtom* chap = AP4_DYNAMIC_CAST(
            AP4_TrefTypeAtom,
            tref->GetChild(AP4_ATOM_TYPE_CHAP));
        if (chap == NULL) continue;

        for (AP4_Cardinal index = 0;
             index < chap->GetTrackIds().ItemCount();
             ++index) {
            AP4_UI32 chapter_track_id = chap->GetTrackIds()[index];
            bool found = false;
            for (AP4_Cardinal i = 0;
                 i < chapter_track_ids.ItemCount();
                 ++i) {
                if (chapter_track_ids[i] == chapter_track_id) {
                    found = true;
                    break;
                }
            }
            if (!found) {
                chapter_track_ids.Append(chapter_track_id);
                owner_track_ids.Append(owner->GetId());
            }
        }
    }
    return AP4_SUCCESS;
}

static AP4_Result
AP4_ChapterReadTextSample(AP4_Track& track,
                          AP4_Ordinal sample_index,
                          AP4_String& title)
{
    AP4_Sample sample;
    AP4_DataBuffer data;
    AP4_Result result = track.ReadSample(sample_index, sample, data);
    if (AP4_FAILED(result)) return result;

    title.Assign("", 0);
    const AP4_Byte* bytes = data.GetData();
    AP4_Size size = data.GetDataSize();
    if (bytes == NULL || size == 0) return AP4_SUCCESS;

    if (size >= 2) {
        AP4_Size title_length = ((AP4_Size)bytes[0] << 8) | bytes[1];
        if (title_length <= size-2) {
            title.Assign((const char*)bytes+2, title_length);
            return AP4_SUCCESS;
        }
    }

    title.Assign((const char*)bytes, size);
    return AP4_SUCCESS;
}

static AP4_Result
AP4_ChapterReadQuickTimeTrack(AP4_Movie&     movie,
                              AP4_UI32       owner_track_id,
                              AP4_UI32       chapter_track_id,
                              AP4_ChapterTable& chapters)
{
    AP4_Track* chapter_track = movie.GetTrack(chapter_track_id);
    if (chapter_track == NULL) return AP4_ERROR_NO_SUCH_ITEM;

    AP4_UI32 media_time_scale = chapter_track->GetMediaTimeScale();
    AP4_UI32 table_time_scale = chapters.GetTimeScale();
    if (media_time_scale == 0) media_time_scale = table_time_scale;
    if (media_time_scale == 0) return AP4_ERROR_INVALID_PARAMETERS;

    AP4_Cardinal sample_count = chapter_track->GetSampleCount();
    for (AP4_Ordinal index = 0; index < sample_count; ++index) {
        AP4_Sample sample;
        AP4_Result result = chapter_track->GetSample(index, sample);
        if (AP4_FAILED(result)) return result;

        AP4_String title;
        result = AP4_ChapterReadTextSample(*chapter_track, index, title);
        if (AP4_FAILED(result)) return result;
        if (title.GetLength() == 0) continue;

        AP4_UI64 start = sample.GetDts();
        AP4_UI64 end = 0;
        if (index+1 < sample_count) {
            AP4_Sample next;
            result = chapter_track->GetSample(index+1, next);
            if (AP4_FAILED(result)) return result;
            end = next.GetDts();
        } else {
            end = sample.GetDts()+sample.GetDuration();
        }

        start = AP4_ChapterConvertTime(start,
                                       media_time_scale,
                                       table_time_scale);
        end = AP4_ChapterConvertTime(end,
                                     media_time_scale,
                                     table_time_scale);
        result = chapters.AddChapter(start,
                                     end,
                                     title.GetChars(),
                                     owner_track_id);
        if (AP4_FAILED(result)) return result;
    }

    return AP4_SUCCESS;
}

/*----------------------------------------------------------------------
|   AP4_ChapterMetadata
+---------------------------------------------------------------------*/
AP4_ChapterMetadata::AP4_ChapterMetadata() :
    m_Chapters()
{
}

AP4_ChapterMetadata::AP4_ChapterMetadata(AP4_Movie& movie) :
    m_Chapters()
{
    Read(movie, true, false);
}

AP4_ChapterMetadata::AP4_ChapterMetadata(const AP4_ChapterTable& chapters) :
    m_Chapters(chapters)
{
}

AP4_ChapterMetadata::~AP4_ChapterMetadata()
{
}

/*----------------------------------------------------------------------
|   AP4_ChapterMetadata::Read
+---------------------------------------------------------------------*/
AP4_Result
AP4_ChapterMetadata::Read(AP4_Movie& movie,
                          bool       fallback_to_quicktime_track,
                          bool       create_default_if_empty)
{
    AP4_UI32 movie_time_scale = movie.GetTimeScale();
    AP4_UI64 movie_duration = movie.GetDuration();
    AP4_UI32 table_time_scale = movie_time_scale
                                ? movie_time_scale
                                : AP4_CHAPTER_DEFAULT_TIME_SCALE;

    m_Chapters.Clear();
    m_Chapters.SetTimeScale(table_time_scale);
    m_Chapters.SetDuration(movie_duration);

    AP4_ChplAtom* chpl = AP4_ChapterFindChpl(movie);
    if (chpl != NULL && chpl->GetChapterCount() > 0) {
        AP4_Array<AP4_UI32> chapter_track_ids;
        AP4_Array<AP4_UI32> owner_track_ids;
        AP4_ChapterCollectTrackRefs(movie,
                                    chapter_track_ids,
                                    owner_track_ids);
        AP4_UI32 owner_track_id = owner_track_ids.ItemCount()
                                  ? owner_track_ids[0]
                                  : 0;

        AP4_UI64 duration_100ns = movie_time_scale
                                  ? AP4_ChapterConvertTime(
                                        movie_duration,
                                        movie_time_scale,
                                        AP4_CHAPTER_CHPL_TIME_SCALE)
                                  : 0;
        for (AP4_Cardinal index = 0;
             index < chpl->GetChapterCount();
             ++index) {
            AP4_UI64 start = chpl->GetStartTime(index);
            AP4_UI64 end = 0;
            if (index+1 < chpl->GetChapterCount()) {
                end = chpl->GetStartTime(index+1);
            } else {
                end = duration_100ns;
            }
            if (end <= start) {
                end = start+1;
            }
            AP4_UI64 table_start = AP4_ChapterConvertTime(
                start,
                AP4_CHAPTER_CHPL_TIME_SCALE,
                table_time_scale);
            AP4_UI64 table_end = AP4_ChapterConvertTime(
                end,
                AP4_CHAPTER_CHPL_TIME_SCALE,
                table_time_scale);
            AP4_Result result = m_Chapters.AddChapter(
                table_start,
                table_end,
                chpl->GetTitle(index).GetChars(),
                owner_track_id);
            if (AP4_FAILED(result)) return result;
        }
    } else if (fallback_to_quicktime_track) {
        AP4_Array<AP4_UI32> chapter_track_ids;
        AP4_Array<AP4_UI32> owner_track_ids;
        AP4_ChapterCollectTrackRefs(movie,
                                    chapter_track_ids,
                                    owner_track_ids);
        for (AP4_Cardinal index = 0;
             index < chapter_track_ids.ItemCount();
             ++index) {
            AP4_Result result = AP4_ChapterReadQuickTimeTrack(
                movie,
                owner_track_ids[index],
                chapter_track_ids[index],
                m_Chapters);
            if (AP4_FAILED(result)) return result;
        }
    }

    if (m_Chapters.GetChapterCount() == 0 &&
        create_default_if_empty &&
        movie_duration != 0) {
        AP4_UI32 fallback_track_id = AP4_ChapterFindPreferredTrackId(movie);
        return m_Chapters.Normalize(movie_duration,
                                    fallback_track_id,
                                    true,
                                    true);
    }

    return AP4_SUCCESS;
}

/*----------------------------------------------------------------------
|   AP4_ChapterMetadata::Write
+---------------------------------------------------------------------*/
AP4_Result
AP4_ChapterMetadata::Write(AP4_Movie& movie,
                           bool       write_quicktime_track,
                           bool       apply_fallbacks,
                           bool       create_default_if_empty)
{
    return m_Chapters.Wrap(movie,
                           write_quicktime_track,
                           apply_fallbacks,
                           create_default_if_empty);
}

/*----------------------------------------------------------------------
|   AP4_ChapterMetadata::Validate
+---------------------------------------------------------------------*/
AP4_Result
AP4_ChapterMetadata::Validate(AP4_Movie& movie, bool deep) const
{
    AP4_Result result = m_Chapters.Validate(movie, true);
    if (AP4_FAILED(result)) return result;

    if (m_Chapters.GetChapterCount() == 0) return AP4_SUCCESS;

    AP4_ChplAtom* chpl = AP4_ChapterFindChpl(movie);
    if (chpl == NULL) return AP4_ERROR_INVALID_STATE;

    AP4_Cardinal expected_count = m_Chapters.GetChapterCount();
    if (expected_count > AP4_CHAPTER_CHPL_MAX_ENTRIES) {
        expected_count = AP4_CHAPTER_CHPL_MAX_ENTRIES;
    }
    if (chpl->GetChapterCount() != expected_count) {
        return AP4_ERROR_INVALID_STATE;
    }

    for (AP4_Cardinal index = 0; index < expected_count; ++index) {
        const AP4_Chapter& chapter = m_Chapters.GetChapter(index);
        AP4_UI32 source_time_scale = chapter.GetTimeScale()
                                     ? chapter.GetTimeScale()
                                     : m_Chapters.GetTimeScale();
        AP4_UI64 start = AP4_ChapterConvertTime(
            chapter.GetStartTime(),
            source_time_scale,
            AP4_CHAPTER_CHPL_TIME_SCALE);
        if (start != chpl->GetStartTime(index)) {
            return AP4_ERROR_INVALID_STATE;
        }
        AP4_String expected_title(chapter.GetTitle().GetChars(),
                                  AP4_ChplTitleLength(
                                      chapter.GetTitle().GetChars()));
        if (expected_title != chpl->GetTitle(index)) {
            return AP4_ERROR_INVALID_STATE;
        }
    }

    if (deep) {
        AP4_Array<AP4_UI32> chapter_track_ids;
        AP4_Array<AP4_UI32> owner_track_ids;
        AP4_ChapterCollectTrackRefs(movie,
                                    chapter_track_ids,
                                    owner_track_ids);
        if (chapter_track_ids.ItemCount() == 0) {
            return AP4_ERROR_INVALID_STATE;
        }
        AP4_Track* chapter_track = movie.GetTrack(chapter_track_ids[0]);
        if (chapter_track == NULL) return AP4_ERROR_NO_SUCH_ITEM;

        AP4_Cardinal expected_samples = m_Chapters.GetChapterCount();
        if (m_Chapters.GetChapter(0).GetStartTime() != 0) {
            ++expected_samples;
        }
        if (chapter_track->GetSampleCount() < expected_samples) {
            return AP4_ERROR_INVALID_STATE;
        }
    }

    return AP4_SUCCESS;
}
