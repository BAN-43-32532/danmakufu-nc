module;
#include <cerrno>
#include <cstdio>
#include <dr_flac.h>
#include <dr_mp3.h>
#include <opusfile.h>
#include <vorbis/vorbisfile.h>
export module dnc.vendor.codecs;
// libvorbisfile checks errno after a short read from its C callback.
export inline void vorbis_read_error() noexcept { errno = EIO; }
export using ::drflac;
export using ::drflac_open;
export using ::drflac_close;
export using ::drflac_bool32;
export using ::drflac_int64;
export using ::drflac_seek_origin;
export using ::DRFLAC_SEEK_CUR;
export using ::DRFLAC_SEEK_END;
export using ::drflac_read_pcm_frames_f32;
export using ::drflac_seek_to_pcm_frame;
export using ::drmp3;
export using ::drmp3_bind_seek_table;
export using ::drmp3_bool32;
export using ::drmp3_calculate_seek_points;
export using ::drmp3_get_pcm_frame_count;
export using ::drmp3_init;
export using ::drmp3_int64;
export using ::drmp3_read_pcm_frames_f32;
export using ::DRMP3_SEEK_CUR;
export using ::DRMP3_SEEK_END;
export using ::drmp3_seek_origin;
export using ::drmp3_seek_point;
export using ::drmp3_seek_to_pcm_frame;
export using ::drmp3_uint32;
export using ::drmp3_uninit;
export using ::OggOpusFile;
export using ::OpusFileCallbacks;
export using OpusOffset = opus_int64;
export using ::op_open_callbacks;
export using ::op_free;
export using ::op_pcm_total;
export using ::op_pcm_tell;
export using ::op_pcm_seek;
export using ::op_read_float;
export using ::op_head;
export using ::op_link_count;
export using ::ogg_int64_t;
export using ::OggVorbis_File;
export using ::ov_callbacks;
export using ::ov_clear;
export using ::ov_info;
export using ::ov_open_callbacks;
export using ::ov_pcm_seek;
export using ::ov_pcm_tell;
export using ::ov_pcm_total;
export using ::ov_read_float;
export using ::ov_streams;
export inline constexpr auto ov_seek_set = SEEK_SET;
export inline constexpr auto ov_seek_cur = SEEK_CUR;
export inline constexpr auto ov_seek_end = SEEK_END;
export inline constexpr auto ov_hole = OV_HOLE;
export inline constexpr auto drmp3_true = DRMP3_TRUE;
export inline constexpr auto drmp3_uint64_max = DRMP3_UINT64_MAX;
