#include "Ap4.h"

#include <stdio.h>
#include <cstdlib>
#include <sys/time.h>

static int g_failures = 0;

#define SEEK_CHECK(condition) do { \
    if (!(condition)) { \
        printf("CHECK failed %s:%d: %s\n", __FILE__, __LINE__, #condition); \
        ++g_failures; \
        return 1; \
    } \
} while (0)

#define SEEK_CHECK_RC(expression) do { \
    AP4_Result seek_test_result = (expression); \
    if (AP4_FAILED(seek_test_result)) { \
        printf("CHECK_RC failed %s:%d: %s -> %d\n", \
               __FILE__, __LINE__, #expression, seek_test_result); \
        ++g_failures; \
        return 1; \
    } \
} while (0)

static double
SeekTestNowMs()
{
    struct timeval now;
    gettimeofday(&now, NULL);
    return (double)now.tv_sec * 1000.0 + (double)now.tv_usec / 1000.0;
}

class SeekTestMemoryStream : public AP4_MemoryByteStream {
public:
    SeekTestMemoryStream(AP4_Size size) : AP4_MemoryByteStream(size) {}
    SeekTestMemoryStream(const AP4_UI08* data, AP4_Size size) :
        AP4_MemoryByteStream(data, size) {}
    ~SeekTestMemoryStream() {}
};

static void
SeekTestAddSamples(AP4_SyntheticSampleTable& table,
                    AP4_ByteStream& stream,
                    AP4_Cardinal sample_count,
                    AP4_UI32 duration,
                    AP4_Cardinal keyframe_interval,
                    AP4_Size sample_size = 128)
{
    for (AP4_Cardinal index = 0; index < sample_count; ++index) {
        bool sync = keyframe_interval == 0
                    ? false
                    : (index % keyframe_interval == 0);
        AP4_Result result = table.AddSample(stream,
                                            (AP4_Position)index * sample_size,
                                            sample_size,
                                            duration,
                                            0,
                                            (AP4_UI64)index * duration,
                                            0,
                                            sync);
        if (AP4_FAILED(result)) {
            printf("AddSample failed at %u: %d\n", index, result);
            exit(1);
        }
    }
}

static AP4_Track*
SeekTestMakeTrack(AP4_SyntheticSampleTable* table,
                   AP4_UI32 track_id,
                   AP4_UI32 time_scale,
                   AP4_Cardinal sample_count,
                   AP4_UI32 duration,
                   AP4_Track::Type type = AP4_Track::TYPE_VIDEO)
{
    AP4_UI64 media_duration = (AP4_UI64)sample_count * duration;
    return new AP4_Track(type,
                         table,
                         track_id,
                         time_scale,
                         media_duration,
                         time_scale,
                         media_duration,
                         "und",
                         type == AP4_Track::TYPE_VIDEO ? (160 << 16) : 0,
                         type == AP4_Track::TYPE_VIDEO ? (120 << 16) : 0);
}

static int
TestNoKeyframes()
{
    SeekTestMemoryStream stream(4096);
    AP4_SyntheticSampleTable* table = new AP4_SyntheticSampleTable(10);
    SeekTestAddSamples(*table, stream, 200, 1000, 0);
    AP4_Track* track = SeekTestMakeTrack(table, 1, 1000, 200, 1000);

    SEEK_CHECK_RC(track->BuildSeekIndex(false));
    SEEK_CHECK(track->GetSeekIndex() != NULL);
    SEEK_CHECK(track->GetSeekIndex()->GetTrackState(1) ==
               AP4_INDEX_STATE_NO_KEYFRAMES);
    SEEK_CHECK(track->GetSeekIndex()->GetEntryCount(1) == 0);

    AP4_KeyframeIndexEntry entry;
    SEEK_CHECK_RC(track->SeekToTime(100000, true, entry, true));
    SEEK_CHECK(entry.m_IndexState == AP4_INDEX_STATE_NO_KEYFRAMES);
    SEEK_CHECK(entry.m_SampleIndex == 0);

    delete track;
    return 0;
}

static int
TestOffsetMismatchAndFallback()
{
    SeekTestMemoryStream stream(4096);
    AP4_SyntheticSampleTable* table = new AP4_SyntheticSampleTable(10);
    SeekTestAddSamples(*table, stream, 600, 1000, 30);
    AP4_Track* track = SeekTestMakeTrack(table, 2, 1000, 600, 1000);

    SEEK_CHECK_RC(track->BuildSeekIndex(false));
    SEEK_CHECK(track->GetSeekIndex()->GetEntryCount(2) == 20);

    AP4_KeyframeIndexEntry& corrupted = track->GetSeekIndex()->UseEntry(2, 1);
    SEEK_CHECK(corrupted.m_SampleIndex == 30);
    SEEK_CHECK(corrupted.m_Offset == 30 * 128);
    corrupted.m_Offset += 1;

    SEEK_CHECK(AP4_FAILED(track->ValidateSeekIndex(true)));
    SEEK_CHECK(track->GetSeekIndex()->GetTrackState(2) ==
               AP4_INDEX_STATE_INCONSISTENT);

    AP4_KeyframeIndexEntry recovered;
    SEEK_CHECK_RC(track->SeekToTime(30000, true, recovered, true));
    SEEK_CHECK(recovered.m_SampleIndex == 30);
    SEEK_CHECK(recovered.m_Offset == 30 * 128);
    SEEK_CHECK(recovered.m_IndexState == AP4_INDEX_STATE_FALLBACK);

    delete track;

    SeekTestMemoryStream missing_stream(4096);
    AP4_SyntheticSampleTable* missing_table = new AP4_SyntheticSampleTable(10);
    SeekTestAddSamples(*missing_table, missing_stream, 600, 1000, 30);
    AP4_Track* missing_track =
        SeekTestMakeTrack(missing_table, 3, 1000, 600, 1000);
    AP4_KeyframeIndexEntry missing_entry;
    SEEK_CHECK_RC(missing_track->SeekToTime(30000, true, missing_entry, false));
    SEEK_CHECK(missing_entry.m_SampleIndex == 30);
    SEEK_CHECK(missing_entry.m_Offset == 30 * 128);
    SEEK_CHECK(missing_entry.m_IndexState == AP4_INDEX_STATE_FALLBACK);

    delete missing_track;
    return 0;
}

static int
TestMultipleTracksAndRoundtrip()
{
    SeekTestMemoryStream video_stream(4096);
    SeekTestMemoryStream audio_stream(4096);
    AP4_SyntheticSampleTable* video_table = new AP4_SyntheticSampleTable(10);
    AP4_SyntheticSampleTable* audio_table = new AP4_SyntheticSampleTable(10);
    SeekTestAddSamples(*video_table, video_stream, 1000, 1000, 30, 128);
    SeekTestAddSamples(*audio_table, audio_stream, 1000, 1000, 1, 64);

    AP4_Track* video = SeekTestMakeTrack(video_table, 10, 1000, 1000, 1000,
                                         AP4_Track::TYPE_VIDEO);
    AP4_Track* audio = SeekTestMakeTrack(audio_table, 11, 1000, 1000, 1000,
                                         AP4_Track::TYPE_AUDIO);
    AP4_Movie movie(1000, 0);
    SEEK_CHECK_RC(movie.AddTrack(video));
    SEEK_CHECK_RC(movie.AddTrack(audio));

    SEEK_CHECK_RC(movie.BuildSeekIndex(false, false));
    SEEK_CHECK(movie.GetSeekIndex() != NULL);
    SEEK_CHECK(movie.GetSeekIndex()->GetTrackCount() == 2);
    SEEK_CHECK(movie.GetSeekIndex()->GetEntryCount(10) == 34);
    SEEK_CHECK(movie.GetSeekIndex()->GetEntryCount(11) == 1000);
    SEEK_CHECK_RC(movie.ValidateSeekIndex(true));
    SEEK_CHECK(movie.GetSeekIndex()->GetEntryCount(10) ==
               video->GetSeekIndex()->GetEntryCount());

    AP4_KeyframeIndexEntry video_entry;
    SEEK_CHECK_RC(movie.SeekTrack(10, 480000, true, video_entry, true));
    SEEK_CHECK(video_entry.m_SampleIndex == 480);
    SEEK_CHECK(video_entry.m_Offset == 480 * 128);
    SEEK_CHECK(video_entry.m_IndexState == AP4_INDEX_STATE_VALID);

    AP4_KeyframeIndexEntry audio_entry;
    SEEK_CHECK_RC(movie.SeekTrack(11, 500000, true, audio_entry, true));
    SEEK_CHECK(audio_entry.m_SampleIndex == 500);
    SEEK_CHECK(audio_entry.m_Offset == 500 * 64);

    AP4_SeekIndex full_index;
    SEEK_CHECK_RC(full_index.Build(*video, true));
    SEEK_CHECK_RC(full_index.Validate(*video, true));
    SEEK_CHECK(full_index.GetEntryCount() == video->GetSeekIndex()->GetEntryCount());

    SeekTestMemoryStream serialized(8192);
    SEEK_CHECK_RC(full_index.Write(serialized));
    AP4_Position written = 0;
    SEEK_CHECK_RC(serialized.Tell(written));

    SeekTestMemoryStream roundtrip_stream(serialized.GetData(), (AP4_Size)written);
    AP4_SeekIndex roundtrip;
    SEEK_CHECK_RC(roundtrip.Read(roundtrip_stream));
    SEEK_CHECK(roundtrip.GetState() == AP4_INDEX_STATE_VALID);
    AP4_KeyframeIndexEntry roundtrip_entry;
    SEEK_CHECK_RC(roundtrip.SeekMs(10, 30000, true, roundtrip_entry));
    SEEK_CHECK(roundtrip_entry.m_SampleIndex == 30);
    SEEK_CHECK(roundtrip_entry.m_Offset == 30 * 128);

    return 0;
}

static int
TestTruncatedSerialization()
{
    SeekTestMemoryStream stream(4096);
    AP4_SyntheticSampleTable* table = new AP4_SyntheticSampleTable(10);
    SeekTestAddSamples(*table, stream, 600, 1000, 30);
    AP4_Track* track = SeekTestMakeTrack(table, 20, 1000, 600, 1000);
    SEEK_CHECK_RC(track->BuildSeekIndex(false));
    AP4_Cardinal full_count = track->GetSeekIndex()->GetEntryCount(20);
    SEEK_CHECK(full_count == 20);

    SeekTestMemoryStream serialized(8192);
    SEEK_CHECK_RC(track->GetSeekIndex()->Write(serialized));
    AP4_Position written = 0;
    SEEK_CHECK_RC(serialized.Tell(written));

    SeekTestMemoryStream truncated_stream(serialized.GetData(),
                                          (AP4_Size)(written * 7 / 10));
    AP4_SeekIndex truncated_index;
    SEEK_CHECK(AP4_FAILED(truncated_index.Read(truncated_stream)));
    SEEK_CHECK(truncated_index.GetState() == AP4_INDEX_STATE_TRUNCATED);
    SEEK_CHECK(truncated_index.GetEntryCount() < full_count);

    SeekTestMemoryStream header_stream(serialized.GetData(), 8);
    AP4_SeekIndex header_index;
    SEEK_CHECK(AP4_FAILED(header_index.Read(header_stream)));
    SEEK_CHECK(header_index.GetState() == AP4_INDEX_STATE_TRUNCATED);

    delete track;
    return 0;
}

static int
TestTwoHourPerformance()
{
    const AP4_Cardinal sample_count = 216000;
    const AP4_UI32 media_time_scale = 30000;
    const AP4_UI32 sample_duration = 1000;

    SeekTestMemoryStream stream(4096);
    AP4_SyntheticSampleTable table(10);
    SeekTestAddSamples(table, stream, sample_count, sample_duration, 60, 128);

    AP4_SeekIndex index;
    double start = SeekTestNowMs();
    SEEK_CHECK_RC(index.Build(table, 30, media_time_scale, true));
    double elapsed = SeekTestNowMs() - start;

    printf("2h index build: %.2f ms (entries=%u)\n",
           elapsed, index.GetEntryCount());
    SEEK_CHECK(index.GetEntryCount() == 3600);
    SEEK_CHECK(elapsed <= 500.0);

    AP4_KeyframeIndexEntry entry;
    SEEK_CHECK_RC(index.SeekMs(30, 120000, true, entry));
    SEEK_CHECK(entry.m_SampleIndex == 3600);
    SEEK_CHECK(entry.m_KeyframeTime == (AP4_UI64)3600 * sample_duration);

    return 0;
}

int
main()
{
    int result = 0;
    result |= TestNoKeyframes();
    result |= TestOffsetMismatchAndFallback();
    result |= TestMultipleTracksAndRoundtrip();
    result |= TestTruncatedSerialization();
    result |= TestTwoHourPerformance();

    if (result != 0 || g_failures != 0) {
        printf("SeekIndex tests failed: %d check failures\n", g_failures);
        return 1;
    }
    printf("SeekIndex tests passed\n");
    return 0;
}
