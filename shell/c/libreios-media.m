/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include "libreios-media.h"

#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>
#import <UIKit/UIKit.h>
#import <VideoToolbox/VideoToolbox.h>

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/hwcontext.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>

/* FFmpeg reads and decodes on a thread of its own, H.264, HEVC and AV1 with the
 * decoder of the phone where it has one. The sound goes to a renderer of iOS,
 * whose clock says which picture is due. A place in the film is in microseconds
 * from its start everywhere.
 *
 * Seeking gives the thread a new round: what it still makes for the round
 * before is thrown away. */

#define LARGEST_SIDE 1920                  /* of a picture, in pixels */
#define PICTURES 6                         /* decoded in advance */
#define SOUND_AHEAD (3 * G_USEC_PER_SEC / 2)
#define LARGEST_QUEUE (64 * 1024 * 1024)   /* of packets that wait, in bytes */
#define LATE (G_USEC_PER_SEC / 10)

typedef struct
{
  GBytes *pixels;
  int width, height;
  gsize stride;
  gint64 start;
} Picture;

static void
picture_free (gpointer data)
{
  Picture *picture = data;

  g_bytes_unref (picture->pixels);
  g_free (picture);
}

/* What only the thread uses */
typedef struct
{
  AVFormatContext *format;
  AVStream *video, *audio;        /* NULL without */
  AVCodecContext *video_decoder, *audio_decoder;
  AVFrame *frame;
  AVFrame *skipped;               /* the last picture before the place looked for */
  GQueue packets;                 /* of the video */
  gsize packets_size;
  gint64 origin;                  /* the time stamp of the start */
  gint64 duration;                /* 0 if not known */
  int width, height;              /* as shown */
  int picture_width, picture_height;

  VTPixelTransferSessionRef transfer;
  CVPixelBufferPoolRef pool;
  struct SwsContext *scaler;
  struct SwrContext *resampler;
  AVChannelLayout layout;         /* of what the resampler takes */
  int rate, sample_format;
  CMAudioFormatDescriptionRef sound_format;

  /* of this round */
  guint round;
  gint64 target;
  gint64 video_end, sound_end;
  gint64 converted;               /* the place of the last picture made */
  gint64 samples;                 /* where the sound goes on; -1 at first */
  gboolean read_all, video_done, sound_done, told;
} Reader;

@interface LiMedia : NSObject
@end

/* what a program holds: it has the player, and the player knows it until it is freed */
struct _LibreiosMedia
{
  void *player; /* a LiMedia, retained */
  const LibreiosMediaEvents *events;
  gpointer user_data;
};

/* An event may free the film: after one, MEDIA is NULL then */
#define TELL(event, ...) \
  G_STMT_START { \
    if (media != NULL && media->events->event != NULL) \
      media->events->event (media, ##__VA_ARGS__, media->user_data); \
  } G_STMT_END

@implementation LiMedia
{
  LibreiosMedia *media;           /* NULL once it is freed */
  CADisplayLink *link;
  AVSampleBufferRenderSynchronizer *clock;
  AVSampleBufferAudioRenderer *sound;

  GMutex lock;
  GCond changed;
  /* under the lock */
  GQueue pictures;
  guint round;
  gint64 target;
  gint64 end;                     /* of the film, once all is decoded; -1 before */
  BOOL stopped, running;

  /* of the main thread */
  BOOL fresh;                     /* show the next picture, whenever it is due */
  BOOL arriving;                  /* the round has nothing to show yet */
  BOOL prepared, playing, at_end, failed;
  BOOL seeking;                   /* somebody waits for it */
  gint64 told;                    /* the last place that was told */
}

- (instancetype)init
{
  self = [super init];
  g_mutex_init (&lock);
  g_cond_init (&changed);
  g_queue_init (&pictures);
  end = -1;
  arriving = fresh = YES;
  clock = [AVSampleBufferRenderSynchronizer new];
  clock.delaysRateChangeUntilHasSufficientMediaData = NO;
  sound = [AVSampleBufferAudioRenderer new];
  [clock addRenderer:sound];
  return self;
}

- (void)dealloc
{
  g_queue_clear_full (&pictures, picture_free);
  g_mutex_clear (&lock);
  g_cond_clear (&changed);
}

- (gint64)now
{
  double seconds = CMTimeGetSeconds (CMTimebaseGetTime (clock.timebase));

  return isfinite (seconds) ? seconds * G_USEC_PER_SEC : 0;
}

/* ---- the thread ---- */

static gint64
to_usec (Reader   *reader,
         AVStream *stream,
         gint64    timestamp)
{
  return av_rescale_q (timestamp, stream->time_base, AV_TIME_BASE_Q) - reader->origin;
}

static AVCodecContext *
open_decoder (AVStream *stream)
{
  AVCodecParameters *parameters = stream->codecpar;
  const AVCodec *codec = avcodec_find_decoder (parameters->codec_id);
  AVCodecContext *decoder;

  /* FFmpeg's own decoder of AV1 works only with one in the phone */
  if (parameters->codec_id == AV_CODEC_ID_AV1)
    codec = avcodec_find_decoder_by_name (VTIsHardwareDecodeSupported (kCMVideoCodecType_AV1) ? "av1" : "libdav1d");
  if (codec == NULL)
    return NULL;
  decoder = avcodec_alloc_context3 (codec);
  if (avcodec_parameters_to_context (decoder, parameters) < 0)
    {
      avcodec_free_context (&decoder);
      return NULL;
    }
  decoder->pkt_timebase = stream->time_base;
  if (parameters->codec_type == AVMEDIA_TYPE_VIDEO)
    {
      decoder->thread_count = MIN (4, g_get_num_processors ());
      /* without one, or for a kind it does not know, FFmpeg decodes by itself */
      if (parameters->codec_id == AV_CODEC_ID_H264 || parameters->codec_id == AV_CODEC_ID_HEVC ||
          g_str_equal (codec->name, "av1"))
        av_hwdevice_ctx_create (&decoder->hw_device_ctx, AV_HWDEVICE_TYPE_VIDEOTOOLBOX, NULL, NULL, 0);
    }
  if (avcodec_open2 (decoder, codec, NULL) < 0)
    avcodec_free_context (&decoder);
  return decoder;
}

/* A film that was written while it was filmed does not say how long it is */
static void
measure (Reader *reader)
{
  AVPacket *packet = av_packet_alloc ();
  gint64 last = 0;

  while (av_read_frame (reader->format, packet) >= 0)
    {
      AVStream *stream = reader->format->streams[packet->stream_index];

      if (packet->pts != AV_NOPTS_VALUE && (stream == reader->video || stream == reader->audio))
        last = MAX (last, to_usec (reader, stream, packet->pts + packet->duration));
      av_packet_unref (packet);
    }
  av_packet_free (&packet);
  reader->duration = last;
}

static gboolean
reader_open (Reader     *reader,
             const char *path)
{
  char *address = g_strconcat ("file:", path, NULL);
  AVDictionary *options = NULL;
  int opened, index;

  av_log_set_level (AV_LOG_FATAL);
  av_dict_set (&options, "protocol_whitelist", "file", 0);
  opened = avformat_open_input (&reader->format, address, NULL, &options);
  av_dict_free (&options);
  g_free (address);
  if (opened < 0 || avformat_find_stream_info (reader->format, NULL) < 0)
    return FALSE;

  index = av_find_best_stream (reader->format, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
  if (index >= 0 && !(reader->format->streams[index]->disposition & AV_DISPOSITION_ATTACHED_PIC))
    reader->video = reader->format->streams[index];
  index = av_find_best_stream (reader->format, AVMEDIA_TYPE_AUDIO, -1, index, NULL, 0);
  if (index >= 0)
    reader->audio = reader->format->streams[index];
  for (guint i = 0; i < reader->format->nb_streams; i++)
    if (reader->format->streams[i] != reader->video && reader->format->streams[i] != reader->audio)
      reader->format->streams[i]->discard = AVDISCARD_ALL;

  if (reader->video != NULL)
    {
      AVCodecParameters *parameters = reader->video->codecpar;
      AVRational shape = av_guess_sample_aspect_ratio (reader->format, reader->video, NULL);
      double scale;

      reader->video_decoder = open_decoder (reader->video);
      if (reader->video_decoder == NULL || parameters->width <= 0 || parameters->height <= 0)
        reader->video = NULL;
      reader->height = MAX (1, parameters->height);
      reader->width = MAX (1, parameters->width);
      if (shape.num > 0 && shape.den > 0)
        reader->width = CLAMP (round (reader->width * av_q2d (shape)), 1, 65535);
      scale = MIN (1, (double) LARGEST_SIDE / MAX (reader->width, reader->height));
      reader->picture_width = MAX (1, round (reader->width * scale));
      reader->picture_height = MAX (1, round (reader->height * scale));
    }
  if (reader->audio != NULL)
    {
      reader->audio_decoder = open_decoder (reader->audio);
      if (reader->audio_decoder == NULL)
        reader->audio = NULL;
    }
  if (reader->video == NULL && reader->audio == NULL)
    return FALSE;

  reader->frame = av_frame_alloc ();
  reader->skipped = av_frame_alloc ();
  if (reader->format->start_time != AV_NOPTS_VALUE)
    reader->origin = reader->format->start_time;
  if (reader->format->duration != AV_NOPTS_VALUE && reader->format->duration > 0)
    reader->duration = reader->format->duration;
  else
    measure (reader);
  return TRUE;
}

static void
drop_packets (Reader *reader)
{
  AVPacket *packet;

  while ((packet = g_queue_pop_head (&reader->packets)) != NULL)
    av_packet_free (&packet);
  reader->packets_size = 0;
}

static void
reader_clear (Reader *reader)
{
  drop_packets (reader);
  avcodec_free_context (&reader->video_decoder);
  avcodec_free_context (&reader->audio_decoder);
  avformat_close_input (&reader->format);
  av_frame_free (&reader->frame);
  av_frame_free (&reader->skipped);
  sws_freeContext (reader->scaler);
  swr_free (&reader->resampler);
  av_channel_layout_uninit (&reader->layout);
  if (reader->transfer != NULL)
    {
      VTPixelTransferSessionInvalidate (reader->transfer);
      CFRelease (reader->transfer);
    }
  CVPixelBufferPoolRelease (reader->pool);
  if (reader->sound_format != NULL)
    CFRelease (reader->sound_format);
}

static void
reader_start_round (Reader *reader)
{
  gint64 place = reader->target + reader->origin;

  drop_packets (reader);
  if (av_seek_frame (reader->format, -1, place, AVSEEK_FLAG_BACKWARD) < 0 &&
      av_seek_frame (reader->format, -1, 0, AVSEEK_FLAG_BYTE) < 0)
    av_seek_frame (reader->format, -1, place, AVSEEK_FLAG_ANY);
  if (reader->video != NULL)
    {
      avcodec_flush_buffers (reader->video_decoder);
      reader->video_decoder->skip_frame = AVDISCARD_DEFAULT;
    }
  if (reader->audio != NULL)
    avcodec_flush_buffers (reader->audio_decoder);
  av_frame_unref (reader->skipped);
  swr_free (&reader->resampler);
  reader->video_end = reader->sound_end = reader->target;
  reader->converted = -1;
  reader->samples = -1;
  reader->read_all = reader->told = FALSE;
  reader->video_done = reader->video == NULL;
  reader->sound_done = reader->audio == NULL;
}

static void
release_buffer (gpointer data)
{
  CVPixelBufferUnlockBaseAddress (data, kCVPixelBufferLock_ReadOnly);
  CVPixelBufferRelease (data);
}

/* a picture of the phone's decoder */
static GBytes *
convert_buffer (Reader           *reader,
                CVPixelBufferRef  picture,
                gsize            *stride)
{
  CVPixelBufferRef buffer = NULL;

  if (reader->pool == NULL)
    {
      NSDictionary *attributes = @{
        (id) kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA),
        (id) kCVPixelBufferWidthKey: @(reader->picture_width),
        (id) kCVPixelBufferHeightKey: @(reader->picture_height),
        (id) kCVPixelBufferIOSurfacePropertiesKey: @{} };

      CVPixelBufferPoolCreate (NULL, NULL, (__bridge CFDictionaryRef) attributes, &reader->pool);
      VTPixelTransferSessionCreate (NULL, &reader->transfer);
    }
  if (reader->pool == NULL || reader->transfer == NULL ||
      CVPixelBufferPoolCreatePixelBuffer (NULL, reader->pool, &buffer) != kCVReturnSuccess)
    return NULL;
  if (VTPixelTransferSessionTransferImage (reader->transfer, picture, buffer) != noErr ||
      CVPixelBufferLockBaseAddress (buffer, kCVPixelBufferLock_ReadOnly) != kCVReturnSuccess)
    {
      CVPixelBufferRelease (buffer);
      return NULL;
    }
  *stride = CVPixelBufferGetBytesPerRow (buffer);
  return g_bytes_new_with_free_func (CVPixelBufferGetBaseAddress (buffer), *stride * reader->picture_height,
                                     release_buffer, buffer);
}

/* a picture in memory */
static GBytes *
convert_frame (Reader  *reader,
               AVFrame *frame,
               gsize   *stride)
{
  int colors = frame->colorspace;
  uint8_t *planes[4] = { NULL };
  int strides[4] = { reader->picture_width * 4 };

  if (frame->format == AV_PIX_FMT_VIDEOTOOLBOX)
    return convert_buffer (reader, (CVPixelBufferRef) frame->data[3], stride);

  reader->scaler = sws_getCachedContext (reader->scaler, frame->width, frame->height, frame->format,
                                         reader->picture_width, reader->picture_height, AV_PIX_FMT_BGR0,
                                         SWS_BILINEAR, NULL, NULL, NULL);
  if (reader->scaler == NULL)
    return NULL;
  /* a film that does not say its colours has those that are usual for its size */
  if (colors == AVCOL_SPC_UNSPECIFIED || colors == AVCOL_SPC_RGB)
    colors = frame->height >= 720 ? AVCOL_SPC_BT709 : AVCOL_SPC_SMPTE170M;
  sws_setColorspaceDetails (reader->scaler, sws_getCoefficients (colors), frame->color_range == AVCOL_RANGE_JPEG,
                            sws_getCoefficients (SWS_CS_DEFAULT), 1, 0, 1 << 16, 1 << 16);
  /* the scaler may write a little past the end of a line */
  *stride = strides[0];
  planes[0] = g_try_malloc (*stride * reader->picture_height + 64);
  if (planes[0] == NULL)
    return NULL;
  if (sws_scale (reader->scaler, (const uint8_t *const *) frame->data, frame->linesize, 0, frame->height,
                 planes, strides) <= 0)
    {
      g_free (planes[0]);
      return NULL;
    }
  return g_bytes_new_take (planes[0], *stride * reader->picture_height);
}

- (void)addPicture:(AVFrame *)frame at:(gint64)start of:(Reader *)reader
{
  gsize stride = 0;
  GBytes *pixels = convert_frame (reader, frame, &stride);
  Picture *picture;

  if (pixels == NULL)
    return;
  picture = g_new (Picture, 1);
  picture->pixels = pixels;
  picture->width = reader->picture_width;
  picture->height = reader->picture_height;
  picture->stride = stride;
  picture->start = start;
  reader->converted = start;
  g_mutex_lock (&lock);
  if (round == reader->round)
    g_queue_push_tail (&pictures, picture);
  else
    picture_free (picture);
  g_mutex_unlock (&lock);
}

- (void)takePicture:(Reader *)reader
{
  AVFrame *frame = reader->frame;
  gint64 start = reader->video_end, length = 0, late;
  AVRational rate = reader->video->avg_frame_rate;

  if (frame->best_effort_timestamp != AV_NOPTS_VALUE)
    start = to_usec (reader, reader->video, frame->best_effort_timestamp);
  if (frame->duration > 0)
    length = av_rescale_q (frame->duration, reader->video->time_base, AV_TIME_BASE_Q);
  else if (rate.num > 0 && rate.den > 0)
    length = av_rescale_q (1, av_inv_q (rate), AV_TIME_BASE_Q);
  if (length <= 0 || length > 10 * G_USEC_PER_SEC)
    length = G_USEC_PER_SEC / 25;
  reader->video_end = MAX (reader->video_end, start + length);

  if (start + length <= reader->target)
    {
      av_frame_unref (reader->skipped);
      av_frame_move_ref (reader->skipped, frame);
      return;
    }
  av_frame_unref (reader->skipped);

  /* a phone that cannot follow leaves out pictures, but shows some */
  late = self.isRunning ? self.now - start : 0;
  reader->video_decoder->skip_frame = late > 5 * LATE ? AVDISCARD_NONREF : AVDISCARD_DEFAULT;
  if (late <= LATE || reader->converted < 0 || start - reader->converted > 2 * LATE)
    [self addPicture:frame at:start of:reader];
  av_frame_unref (frame);
}

- (void)decodeVideo:(Reader *)reader
{
  AVPacket *packet = g_queue_pop_head (&reader->packets);
  int result;

  if (packet != NULL)
    reader->packets_size -= packet->size;
  /* no packet: what the decoder still has */
  while ((result = avcodec_send_packet (reader->video_decoder, packet)) == AVERROR (EAGAIN) &&
         avcodec_receive_frame (reader->video_decoder, reader->frame) >= 0)
    [self takePicture:reader];
  while ((result = avcodec_receive_frame (reader->video_decoder, reader->frame)) >= 0)
    [self takePicture:reader];
  if (packet == NULL || result == AVERROR_EOF)
    {
      /* the place was after the last picture */
      if (reader->skipped->buf[0] != NULL)
        [self addPicture:reader->skipped at:reader->target of:reader];
      av_frame_unref (reader->skipped);
      reader->video_done = TRUE;
    }
  av_packet_free (&packet);
}

static gboolean
prepare_resampler (Reader  *reader,
                   AVFrame *frame)
{
  AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
  AudioStreamBasicDescription description = {
    .mSampleRate = frame->sample_rate, .mFormatID = kAudioFormatLinearPCM,
    .mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked,
    .mBytesPerPacket = 8, .mFramesPerPacket = 1, .mBytesPerFrame = 8, .mChannelsPerFrame = 2, .mBitsPerChannel = 32
  };

  if (reader->resampler != NULL && reader->rate == frame->sample_rate && reader->sample_format == frame->format &&
      av_channel_layout_compare (&reader->layout, &frame->ch_layout) == 0)
    return TRUE;
  swr_free (&reader->resampler);
  g_clear_pointer (&reader->sound_format, CFRelease);
  reader->samples = -1;
  if (frame->sample_rate <= 0 || av_channel_layout_copy (&reader->layout, &frame->ch_layout) < 0 ||
      swr_alloc_set_opts2 (&reader->resampler, &stereo, AV_SAMPLE_FMT_FLT, frame->sample_rate,
                           &frame->ch_layout, frame->format, frame->sample_rate, 0, NULL) < 0 ||
      swr_init (reader->resampler) < 0 ||
      CMAudioFormatDescriptionCreate (NULL, &description, 0, NULL, 0, NULL, NULL, &reader->sound_format) != noErr)
    {
      swr_free (&reader->resampler);
      return FALSE;
    }
  reader->rate = frame->sample_rate;
  reader->sample_format = frame->format;
  return TRUE;
}

- (void)takeSound:(Reader *)reader
{
  AVFrame *frame = reader->frame;
  CMSampleBufferRef buffer = NULL;
  CMBlockBufferRef block = NULL;
  gint64 start = reader->sound_end;
  uint8_t *data;
  int count;

  if (frame->nb_samples <= 0 || !prepare_resampler (reader, frame))
    return;
  if (frame->best_effort_timestamp != AV_NOPTS_VALUE)
    start = to_usec (reader, reader->audio, frame->best_effort_timestamp);
  /* Matroska rounds to milliseconds, which would be heard: the sound goes on
   * where it was, unless there is a real gap */
  if (reader->samples < 0 ||
      ABS (av_rescale (reader->samples, G_USEC_PER_SEC, reader->rate) - start) > G_USEC_PER_SEC / 20)
    reader->samples = av_rescale (start, reader->rate, G_USEC_PER_SEC);

  data = malloc (frame->nb_samples * 8);
  count = data != NULL ? swr_convert (reader->resampler, &data, frame->nb_samples,
                                      (const uint8_t *const *) frame->extended_data, frame->nb_samples) : 0;
  if (count <= 0 ||
      CMBlockBufferCreateWithMemoryBlock (NULL, data, count * 8, kCFAllocatorMalloc, NULL, 0, count * 8, 0, &block) != noErr)
    {
      free (data);
      return;
    }
  start = reader->samples;
  reader->samples += count;
  reader->sound_end = av_rescale (reader->samples, G_USEC_PER_SEC, reader->rate);
  if (reader->sound_end > reader->target &&
      CMAudioSampleBufferCreateReadyWithPacketDescriptions (NULL, block, reader->sound_format, count,
                                                            CMTimeMake (start, reader->rate), NULL, &buffer) == noErr)
    {
      g_mutex_lock (&lock);
      if (round == reader->round && !stopped)
        [sound enqueueSampleBuffer:buffer];
      g_mutex_unlock (&lock);
      CFRelease (buffer);
    }
  CFRelease (block);
}

/* PACKET is NULL for what the decoder still has */
- (void)decodeSound:(AVPacket *)packet of:(Reader *)reader
{
  if (avcodec_send_packet (reader->audio_decoder, packet) >= 0)
    while (avcodec_receive_frame (reader->audio_decoder, reader->frame) >= 0)
      {
        [self takeSound:reader];
        av_frame_unref (reader->frame);
      }
  if (packet == NULL)
    reader->sound_done = TRUE;
}

- (void)readPacket:(Reader *)reader
{
  AVPacket *packet = av_packet_alloc ();

  if (av_read_frame (reader->format, packet) < 0)
    reader->read_all = TRUE;
  else if (reader->video != NULL && packet->stream_index == reader->video->index)
    {
      reader->packets_size += packet->size;
      g_queue_push_tail (&reader->packets, g_steal_pointer (&packet));
    }
  else if (reader->audio != NULL && packet->stream_index == reader->audio->index)
    [self decodeSound:packet of:reader];
  av_packet_free (&packet);
}

- (BOOL)isRunning
{
  BOOL result;

  g_mutex_lock (&lock);
  result = running;
  g_mutex_unlock (&lock);
  return result;
}

/* one step; FALSE if there is nothing to do now */
- (BOOL)step:(Reader *)reader pictures:(guint)ready
{
  BOOL waiting = !g_queue_is_empty (&reader->packets);

  if (!reader->video_done && ready < PICTURES && (waiting || reader->read_all))
    [self decodeVideo:reader];
  else if (!reader->read_all && reader->packets_size < LARGEST_QUEUE &&
           ((!reader->video_done && !waiting) ||
            (reader->audio != NULL && reader->sound_end < self.now + SOUND_AHEAD)))
    [self readPacket:reader];
  else if (reader->read_all && !reader->sound_done)
    [self decodeSound:NULL of:reader];
  else
    return NO;
  return YES;
}

- (void)run:(NSString *)path
{
  Reader reader = { .round = 0 };
  BOOL opened = reader_open (&reader, path.fileSystemRepresentation);

  if (opened)
    {
      int width = reader.width, height = reader.height;
      BOOL has_sound = reader.audio != NULL, has_video = reader.video != NULL;
      gint64 duration = reader.duration;

      reader_start_round (&reader);
      dispatch_async (dispatch_get_main_queue (), ^{
        [self opened:has_sound video:has_video width:width height:height duration:duration];
      });
    }
  else
    dispatch_async (dispatch_get_main_queue (), ^{ [self fail]; });

  while (opened)
    {
      guint ready, now_round;
      BOOL done, shown;

      g_mutex_lock (&lock);
      if (stopped)
        {
          g_mutex_unlock (&lock);
          break;
        }
      ready = g_queue_get_length (&pictures);
      now_round = round;
      reader.target = now_round != reader.round ? target : reader.target;
      g_mutex_unlock (&lock);

      if (now_round != reader.round)
        {
          reader.round = now_round;
          reader_start_round (&reader);
          continue;
        }

      @autoreleasepool
        {
          if ([self step:&reader pictures:ready])
            ready = G_MAXUINT;
        }

      done = reader.video_done && reader.sound_done;
      g_mutex_lock (&lock);
      if (round == reader.round && !stopped)
        {
          if (done)
            end = MAX (reader.video_end, reader.sound_end);
          shown = reader.video != NULL ? !g_queue_is_empty (&pictures) || reader.video_done
                                       : reader.sound_end > reader.target || done;
          if (shown && !reader.told)
            {
              reader.told = TRUE;
              dispatch_async (dispatch_get_main_queue (), ^{ [self arrived:now_round]; });
            }
          /* the clock goes on without a word: look again soon */
          if (ready != G_MAXUINT)
            g_cond_wait_until (&changed, &lock, g_get_monotonic_time () + G_USEC_PER_SEC / (done ? 1 : 20));
        }
      g_mutex_unlock (&lock);
    }
  reader_clear (&reader);
}

/* ---- the main thread ---- */

- (void)open:(NSString *)path for:(LibreiosMedia *)owner
{
  NSNotificationCenter *center = NSNotificationCenter.defaultCenter;
  NSThread *thread = [[NSThread alloc] initWithBlock:^{ [self run:path]; }];

  media = owner;
  [center addObserver:self selector:@selector (interrupted:) name:UIApplicationDidEnterBackgroundNotification object:nil];
  [center addObserver:self selector:@selector (cameBack:) name:UIApplicationWillEnterForegroundNotification object:nil];
  [center addObserver:self selector:@selector (interrupted:) name:AVAudioSessionInterruptionNotification object:nil];
  [center addObserver:self selector:@selector (interrupted:) name:AVAudioSessionRouteChangeNotification object:nil];
  [center addObserver:self selector:@selector (cameBack:)
                 name:AVSampleBufferAudioRendererWasFlushedAutomaticallyNotification object:sound];
  link = [CADisplayLink displayLinkWithTarget:self selector:@selector (tick:)];
  link.paused = YES;
  [link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
  thread.name = @"libreios-media";
  thread.qualityOfService = NSQualityOfServiceUserInitiated;
  thread.stackSize = 2 * 1024 * 1024;
  [thread start];
}

- (void)opened:(BOOL)has_sound video:(BOOL)has_video width:(int)width height:(int)height duration:(gint64)duration
{
  prepared = YES;
  TELL (prepared, has_sound, has_video, has_video ? width : 0, has_video ? height : 0, duration);
}

- (void)fail
{
  if (failed)
    return;
  failed = YES;
  playing = NO;
  [self halt];
  TELL (failed, "not a film or sound that can be played");
}

- (void)run
{
  g_mutex_lock (&lock);
  running = YES;
  g_mutex_unlock (&lock);
  clock.rate = 1;
  link.paused = NO;
}

- (void)halt
{
  g_mutex_lock (&lock);
  running = NO;
  g_mutex_unlock (&lock);
  clock.rate = 0;
  link.paused = YES;
}

- (void)moveTo:(gint64)position
{
  [self halt];
  [clock setRate:0 time:CMTimeMake (position, G_USEC_PER_SEC)];
  g_mutex_lock (&lock);
  round++;
  target = position;
  end = -1;
  g_queue_clear_full (&pictures, picture_free);
  [sound flush];
  g_cond_signal (&changed);
  g_mutex_unlock (&lock);
  arriving = fresh = YES;
  at_end = NO;
}

- (void)arrived:(guint)which
{
  if (media == NULL || failed || which != round)
    return;
  arriving = NO;
  [self showPicture];
  if (seeking)
    {
      seeking = NO;
      TELL (sought, target);
    }
  if (media != NULL && playing && !arriving)
    [self run];
}

- (void)play
{
  playing = !failed;
  if (at_end)
    [self moveTo:0];
  else if (playing && !arriving)
    [self run];
}

- (void)pause
{
  playing = NO;
  [self halt];
}

- (void)seek:(gint64)position
{
  if (failed)
    return;
  seeking = YES;
  [self moveTo:MAX (0, position)];
}

- (void)setVolume:(double)volume
{
  sound.volume = volume;
}

/* the last one that is due */
- (void)showPicture
{
  Picture *picture = NULL, *next;
  gint64 now = self.now;

  g_mutex_lock (&lock);
  while ((next = g_queue_peek_head (&pictures)) != NULL && (next->start <= now || (fresh && picture == NULL)))
    {
      g_clear_pointer (&picture, picture_free);
      picture = g_queue_pop_head (&pictures);
    }
  if (picture != NULL)
    g_cond_signal (&changed);
  g_mutex_unlock (&lock);
  if (picture == NULL)
    return;
  fresh = NO;
  TELL (picture, picture->pixels, picture->width, picture->height, picture->stride);
  picture_free (picture);
}

- (void)tick:(CADisplayLink *)sender
{
  /* the link lets go of the player when an event frees it */
  __attribute__ ((objc_precise_lifetime)) LiMedia *held = self;
  gint64 now = held.now, last;
  BOOL over;

  if (media == NULL || arriving)
    return;
  [self showPicture];
  g_mutex_lock (&lock);
  last = end;
  over = last >= 0 && now >= last && g_queue_is_empty (&pictures);
  g_mutex_unlock (&lock);
  /* the picture may have changed all */
  if (media == NULL || arriving || !playing)
    return;
  if (over && last == 0)
    /* a film by its first bytes, but not one picture or sound in it */
    [self fail];
  else if (over)
    {
      playing = NO;
      at_end = YES;
      [self halt];
      TELL (ended);
    }
  else if (ABS (now - told) >= G_USEC_PER_SEC / 10)
    {
      told = now;
      TELL (moved, MAX (0, now));
    }
}

/* A call, the background, or the headphones were pulled out. These come on any
 * thread. */
- (void)interrupted:(NSNotification *)notification
{
  NSDictionary *info = notification.userInfo;

  if (([notification.name isEqualToString:AVAudioSessionInterruptionNotification] &&
       [info[AVAudioSessionInterruptionTypeKey] unsignedIntegerValue] != AVAudioSessionInterruptionTypeBegan) ||
      ([notification.name isEqualToString:AVAudioSessionRouteChangeNotification] &&
       [info[AVAudioSessionRouteChangeReasonKey] unsignedIntegerValue] != AVAudioSessionRouteChangeReasonOldDeviceUnavailable))
    return;
  dispatch_async (dispatch_get_main_queue (), ^{
    if (self->media == NULL || !self->playing)
      return;
    [self pause];
    [self tellInterrupted];
  });
}

- (void)tellInterrupted
{
  TELL (interrupted);
}

/* the sound that was waiting is gone, and the phone's decoder may be too */
- (void)cameBack:(NSNotification *)notification
{
  dispatch_async (dispatch_get_main_queue (), ^{
    if (self->media != NULL && self->prepared && !self->failed && !self->at_end && !self->arriving)
      [self moveTo:MAX (0, self.now)];
  });
}

- (void)close
{
  [NSNotificationCenter.defaultCenter removeObserver:self];
  media = NULL;
  playing = NO;
  [self halt];
  [link invalidate];
  g_mutex_lock (&lock);
  stopped = YES;
  [sound flush];
  g_cond_signal (&changed);
  g_mutex_unlock (&lock);
}

@end

static LiMedia *
get_player (LibreiosMedia *media)
{
  return (__bridge LiMedia *) media->player;
}

LibreiosMedia *
libreios_media_new (const char                *path,
                    const LibreiosMediaEvents *events,
                    gpointer                   user_data)
{
  LibreiosMedia *media = g_new0 (LibreiosMedia, 1);
  LiMedia *player = [LiMedia new];

  media->player = (void *) CFBridgingRetain (player);
  media->events = events;
  media->user_data = user_data;
  [player open:@(path) for:media];
  return media;
}

void
libreios_media_play (LibreiosMedia *media)
{
  [get_player (media) play];
}

void
libreios_media_pause (LibreiosMedia *media)
{
  [get_player (media) pause];
}

void
libreios_media_seek (LibreiosMedia *media,
                     gint64         position)
{
  [get_player (media) seek:position];
}

void
libreios_media_set_volume (LibreiosMedia *media,
                           double         volume)
{
  [get_player (media) setVolume:volume];
}

gint64
libreios_media_get_position (LibreiosMedia *media)
{
  return MAX (0, get_player (media).now);
}

void
libreios_media_free (LibreiosMedia *media)
{
  LiMedia *player;

  if (media == NULL)
    return;
  player = CFBridgingRelease (media->player);
  [player close];
  g_free (media);
}
