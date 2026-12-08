#ifndef _AP4_CHAPTERS_H_
#define _AP4_CHAPTERS_H_

/*----------------------------------------------------------------------
|   includes
+---------------------------------------------------------------------*/
#include "Ap4Types.h"
#include "Ap4Array.h"
#include "Ap4String.h"
#include "Ap4Results.h"
#include "Ap4Atom.h"

/*----------------------------------------------------------------------
|   class references
+---------------------------------------------------------------------*/
class AP4_ByteStream;
class AP4_Movie;
class AP4_Track;

/*----------------------------------------------------------------------
|   constants
+---------------------------------------------------------------------*/
const AP4_UI32   AP4_CHAPTER_DEFAULT_TIME_SCALE = 1000;
const AP4_UI32   AP4_CHAPTER_CHPL_TIME_SCALE    = 10000000;
const AP4_Cardinal AP4_CHAPTER_CHPL_MAX_ENTRIES = 255;
const AP4_UI64   AP4_CHAPTER_TIME_MISSING       = ~((AP4_UI64)0);

/*----------------------------------------------------------------------
|   AP4_ChapterState
+---------------------------------------------------------------------*/
typedef enum {
    AP4_CHAPTER_STATE_VALID         = 0,
    AP4_CHAPTER_STATE_MISSING_START = 1,
    AP4_CHAPTER_STATE_MISSING_END   = 2,
    AP4_CHAPTER_STATE_MISSING_TITLE = 3,
    AP4_CHAPTER_STATE_MISSING_TRACK = 4,
    AP4_CHAPTER_STATE_FALLBACK      = 5,
    AP4_CHAPTER_STATE_INVALID       = 6
} AP4_ChapterState;

const char* AP4_ChapterStateToString(AP4_ChapterState state);

/*----------------------------------------------------------------------
|   AP4_ChapterConvertTime
|
|   Integer time scale conversion with half-up rounding. A zero source
|   time scale is rejected by callers instead of being silently treated
|   as zero time.
+---------------------------------------------------------------------*/
AP4_UI64 AP4_ChapterConvertTime(AP4_UI64 value,
                                AP4_UI32 from_time_scale,
                                AP4_UI32 to_time_scale);

/*----------------------------------------------------------------------
|   AP4_Chapter
|
|   One row of the chapter table:
|   chapter index - start time - end time - title - owning track.
---------------------------------------------------------------------*/
class AP4_Chapter {
public:
    AP4_Chapter();
    AP4_Chapter(AP4_UI64       start_time,
                AP4_UI64       end_time,
                const char*    title,
                AP4_UI32       track_id,
                AP4_UI32       time_scale = AP4_CHAPTER_DEFAULT_TIME_SCALE);

    AP4_UI64             GetStartTime() const { return m_StartTime; }
    AP4_UI64             GetEndTime() const   { return m_EndTime;   }
    AP4_UI64             GetStartTimeMs() const;
    AP4_UI64             GetEndTimeMs() const;
    AP4_UI64             GetDurationMs() const;
    AP4_UI32             GetTrackId() const   { return m_TrackId;   }
    AP4_UI32             GetTimeScale() const { return m_TimeScale; }
    const AP4_String&    GetTitle() const     { return m_Title;     }
    AP4_ChapterState     GetState() const     { return m_State;     }

    void SetStartTime(AP4_UI64 start_time) { m_StartTime = start_time; }
    void SetEndTime(AP4_UI64 end_time)     { m_EndTime = end_time;     }
    void SetTrackId(AP4_UI32 track_id)     { m_TrackId = track_id;     }
    void SetTimeScale(AP4_UI32 time_scale) { m_TimeScale = time_scale; }
    void SetTitle(const char* title)       { m_Title = title ? title : ""; }
    void SetState(AP4_ChapterState state)  { m_State = state; }

    bool IsValid() const {
        return m_State == AP4_CHAPTER_STATE_VALID ||
               m_State == AP4_CHAPTER_STATE_FALLBACK;
    }

    AP4_UI64        m_StartTime;
    AP4_UI64        m_EndTime;
    AP4_String      m_Title;
    AP4_UI32        m_TrackId;
    AP4_UI32        m_TimeScale;
    AP4_ChapterState m_State;
};

typedef AP4_Chapter AP4_ChapterEntry;
typedef AP4_Chapter AP4_ChapterInfo;

/*----------------------------------------------------------------------
|   AP4_ChplAtom
|
|   Nero/QuickTime chapter list ('chpl'). Entries are stored in 100ns
|   units. Version 1 includes the reserved 32-bit field used by common
|   writers; version 0 is also accepted when reading.
---------------------------------------------------------------------*/
class AP4_ChplAtom : public AP4_Atom {
public:
    AP4_IMPLEMENT_DYNAMIC_CAST_D(AP4_ChplAtom, AP4_Atom)

    struct Entry {
        Entry() : m_StartTime(0), m_Title() {}
        Entry(AP4_UI64 start_time, const char* title) :
            m_StartTime(start_time), m_Title(title ? title : "") {}
        AP4_UI64   m_StartTime;
        AP4_String m_Title;
    };

    static AP4_ChplAtom* Create(AP4_Size size, AP4_ByteStream& stream);

    AP4_ChplAtom();

    virtual AP4_Result WriteFields(AP4_ByteStream& stream);
    virtual AP4_Result InspectFields(AP4_AtomInspector& inspector);

    AP4_Result Clear();
    AP4_Result AddChapter(AP4_UI64 start_time_100ns, const char* title);
    AP4_Result SetChapter(AP4_Cardinal index,
                          AP4_UI64 start_time_100ns,
                          const char* title);

    AP4_Cardinal       GetChapterCount() const { return m_Entries.ItemCount(); }
    AP4_UI64           GetStartTime(AP4_Cardinal index) const;
    const AP4_String&  GetTitle(AP4_Cardinal index) const;
    const AP4_Array<Entry>& GetEntries() const { return m_Entries; }
    AP4_Array<Entry>&  GetEntries()             { return m_Entries; }

private:
    AP4_ChplAtom(AP4_Size size,
                 AP4_UI08 version,
                 AP4_UI32 flags,
                 AP4_ByteStream& stream);

    void UpdateSize();

    AP4_Array<Entry> m_Entries;
    AP4_UI08         m_Reserved[4];
};

/*----------------------------------------------------------------------
|   AP4_ChapterTable
|
|   Chapters are kept in a caller supplied timescale. Validation and
|   wrapping convert row times to the movie timescale and to the fixed
|   100ns 'chpl' timescale.
---------------------------------------------------------------------*/
class AP4_ChapterTable {
public:
    AP4_ChapterTable(AP4_UI32 time_scale = AP4_CHAPTER_DEFAULT_TIME_SCALE,
                     AP4_UI64 duration = 0);

    AP4_Result Clear();
    AP4_Result AddChapter(const AP4_Chapter& chapter);
    AP4_Result AddChapter(AP4_UI64 start_time,
                          AP4_UI64 end_time,
                          const char* title,
                          AP4_UI32 track_id = 0);
    AP4_Result AddChapterMs(AP4_UI64 start_time_ms,
                            AP4_UI64 end_time_ms,
                            const char* title,
                            AP4_UI32 track_id = 0);

    AP4_Cardinal GetChapterCount() const { return m_Chapters.ItemCount(); }
    AP4_Cardinal GetCount() const        { return m_Chapters.ItemCount(); }
    AP4_UI32     GetTimeScale() const    { return m_TimeScale; }
    AP4_UI64     GetDuration() const     { return m_Duration;   }

    const AP4_Chapter& GetChapter(AP4_Ordinal index) const;
    AP4_Chapter&       UseChapter(AP4_Ordinal index);
    const AP4_Array<AP4_Chapter>& GetChapters() const { return m_Chapters; }
    AP4_Array<AP4_Chapter>&       GetChapters()       { return m_Chapters; }

    AP4_Result SetTimeScale(AP4_UI32 time_scale);
    AP4_Result SetDuration(AP4_UI64 duration);
    AP4_Result SetMovieDuration(AP4_UI64 duration) {
        return SetDuration(duration);
    }
    AP4_Result ConvertToTimeScale(AP4_UI32 target_time_scale);

    AP4_Result Normalize(AP4_UI64 duration = 0,
                         AP4_UI32 fallback_track_id = 0,
                         bool     default_titles = true,
                         bool     create_default_if_empty = false);
    AP4_Result ApplyFallbacks(AP4_UI64 duration = 0,
                              AP4_UI32 fallback_track_id = 0,
                              bool     default_titles = true,
                              bool     create_default_if_empty = false) {
        return Normalize(duration,
                         fallback_track_id,
                         default_titles,
                         create_default_if_empty);
    }

    AP4_Result Validate() const;
    AP4_Result Validate(AP4_UI64 movie_duration,
                        AP4_UI32 movie_time_scale,
                        AP4_Movie* movie = NULL,
                        bool check_track_refs = true) const;
    AP4_Result Validate(AP4_Movie& movie,
                        bool check_track_refs = true) const;
    AP4_Result CheckConsistency(AP4_Movie& movie,
                                bool check_track_refs = true) const {
        return Validate(movie, check_track_refs);
    }
    AP4_Result CheckConsistency() const { return Validate(); }

    AP4_Result BuildChplAtom(AP4_ChplAtom*& atom,
                             AP4_Cardinal maximum_entries =
                                 AP4_CHAPTER_CHPL_MAX_ENTRIES) const;
    AP4_Result CreateChplAtom(AP4_ChplAtom*& atom,
                              AP4_Cardinal maximum_entries =
                                  AP4_CHAPTER_CHPL_MAX_ENTRIES) const {
        return BuildChplAtom(atom, maximum_entries);
    }

    AP4_Result Wrap(AP4_Movie& movie,
                    bool write_quicktime_track = true,
                    bool apply_fallbacks = true,
                    bool create_default_if_empty = false);
    AP4_Result Write(AP4_Movie& movie,
                     bool write_quicktime_track = true,
                     bool apply_fallbacks = true,
                     bool create_default_if_empty = false) {
        return Wrap(movie,
                    write_quicktime_track,
                    apply_fallbacks,
                    create_default_if_empty);
    }

private:
    AP4_Array<AP4_Chapter> m_Chapters;
    AP4_UI32               m_TimeScale;
    AP4_UI64               m_Duration;
};

typedef AP4_ChapterTable AP4_ChapterList;

/*----------------------------------------------------------------------
|   AP4_ChapterMetadata
|
|   Read/write facade. Reading prefers 'chpl' and falls back to a
|   QuickTime chapter track referenced through 'tref/chap'.
---------------------------------------------------------------------*/
class AP4_ChapterMetadata {
public:
    AP4_ChapterMetadata();
    AP4_ChapterMetadata(AP4_Movie& movie);
    AP4_ChapterMetadata(const AP4_ChapterTable& chapters);
    virtual ~AP4_ChapterMetadata();

    AP4_Result Read(AP4_Movie& movie,
                    bool fallback_to_quicktime_track = true,
                    bool create_default_if_empty = false);
    AP4_Result Load(AP4_Movie& movie,
                    bool fallback_to_quicktime_track = true,
                    bool create_default_if_empty = false) {
        return Read(movie,
                    fallback_to_quicktime_track,
                    create_default_if_empty);
    }
    AP4_Result ReadFromMovie(AP4_Movie& movie,
                             bool fallback_to_quicktime_track = true,
                             bool create_default_if_empty = false) {
        return Read(movie,
                    fallback_to_quicktime_track,
                    create_default_if_empty);
    }

    AP4_Result Write(AP4_Movie& movie,
                     bool write_quicktime_track = true,
                     bool apply_fallbacks = true,
                     bool create_default_if_empty = false);
    AP4_Result Wrap(AP4_Movie& movie,
                    bool write_quicktime_track = true,
                    bool apply_fallbacks = true,
                    bool create_default_if_empty = false) {
        return Write(movie,
                     write_quicktime_track,
                     apply_fallbacks,
                     create_default_if_empty);
    }
    AP4_Result WriteToMovie(AP4_Movie& movie,
                            bool write_quicktime_track = true,
                            bool apply_fallbacks = true,
                            bool create_default_if_empty = false) {
        return Write(movie,
                     write_quicktime_track,
                     apply_fallbacks,
                     create_default_if_empty);
    }

    AP4_Result Validate(AP4_Movie& movie, bool deep = false) const;
    AP4_Result CheckConsistency(AP4_Movie& movie, bool deep = false) const {
        return Validate(movie, deep);
    }

    AP4_ChapterTable&       GetChapters()       { return m_Chapters; }
    const AP4_ChapterTable& GetChapters() const { return m_Chapters; }
    AP4_ChapterTable&       GetTable()          { return m_Chapters; }
    const AP4_ChapterTable& GetTable() const    { return m_Chapters; }

private:
    AP4_ChapterTable m_Chapters;
};

#endif // _AP4_CHAPTERS_H_
