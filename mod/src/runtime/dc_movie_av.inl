// dc_movie_av.inl - a movie of any kind FFmpeg reads: the pictures and the sound (17.11.2026 for Linux; 28.12.2026 a file of its own). Taken in twice: by dc_movie.cpp on Linux and by dcme_av.cpp, the small library
// for the movies Windows itself cannot decode. Needs before it: the FFmpeg headers, struct Frame { px, w, h, t } and std::string utf8_path(const std::wstring&).
#if LIBAVUTIL_VERSION_INT >= AV_VERSION_INT(57, 24, 100)
#define DC_AV_CH_LAYOUT 1           // FFmpeg 5.1+: AVChannelLayout
#else
#define DC_AV_CH_LAYOUT 0
#endif

int codec_channels(const AVCodecContext* c) {
#if DC_AV_CH_LAYOUT
    return c->ch_layout.nb_channels;
#else
    return c->channels;
#endif
}

struct AvReader {
    AVFormatContext* fmt = nullptr;
    AVCodecContext* dec = nullptr;
    SwsContext* sws = nullptr;
    AVFrame* fr = nullptr;
    AVPacket* pkt = nullptr;
    int vs = -1;
    int w = 0, h = 0;
    double dur = 0;             // 28.12.2026: its length, s
    bool eof = false, flushing = false;
    bool open(const std::wstring& path) {
        close();
        const std::string p = utf8_path(path);
        if (avformat_open_input(&fmt, p.c_str(), nullptr, nullptr) < 0) { fmt = nullptr; return false; }
        if (avformat_find_stream_info(fmt, nullptr) < 0) { close(); return false; }
        const AVCodec* codec = nullptr;
        vs = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, &codec, 0);
        if (vs < 0 || !codec) { close(); return false; }
        dec = avcodec_alloc_context3(codec);
        if (!dec || avcodec_parameters_to_context(dec, fmt->streams[vs]->codecpar) < 0) { close(); return false; }
        dec->thread_count = 0;                   // FFmpeg picks
        if (avcodec_open2(dec, codec, nullptr) < 0) { close(); return false; }
        fr = av_frame_alloc();
        pkt = av_packet_alloc();
        w = dec->width; h = dec->height;
        dur = fmt->duration > 0 ? (double)fmt->duration / (double)AV_TIME_BASE : 0;
        eof = false; flushing = false;
        return fr && pkt && w > 0 && h > 0;
    }
    void close() {
        if (sws) { sws_freeContext(sws); sws = nullptr; }
        if (fr) av_frame_free(&fr);
        if (pkt) av_packet_free(&pkt);
        if (dec) avcodec_free_context(&dec);
        if (fmt) avformat_close_input(&fmt);
        vs = -1; eof = false; flushing = false;
    }
    bool rewind() { return seek(0); }
    bool seek(double t) {
        if (!fmt) return false;
        const int64_t s0 = fmt->streams[vs]->start_time != AV_NOPTS_VALUE ? fmt->streams[vs]->start_time : 0;
        const int r = av_seek_frame(fmt, vs, t > 0 ? s0 + (int64_t)(t / av_q2d(fmt->streams[vs]->time_base)) : 0, AVSEEK_FLAG_BACKWARD);
        avcodec_flush_buffers(dec);
        eof = false; flushing = false;
        return r >= 0;
    }
    // следующий кадр: пиксели BGRA сверху вниз и время (с)
    bool next(Frame& f) {
        if (!fmt || eof) return false;
        for (;;) {
            const int r = avcodec_receive_frame(dec, fr);
            if (r == 0) break;
            if (r == AVERROR_EOF) { eof = true; return false; }
            if (r != AVERROR(EAGAIN)) { eof = true; return false; }
            if (flushing) { eof = true; return false; }
            const int rd = av_read_frame(fmt, pkt);
            if (rd < 0) { flushing = true; avcodec_send_packet(dec, nullptr); continue; }
            if (pkt->stream_index == vs) avcodec_send_packet(dec, pkt);
            av_packet_unref(pkt);
        }
        sws = sws_getCachedContext(sws, fr->width, fr->height, (AVPixelFormat)fr->format, fr->width, fr->height,
                                   AV_PIX_FMT_BGRA, SWS_BILINEAR, nullptr, nullptr, nullptr);
        if (!sws) { av_frame_unref(fr); return false; }
        f.w = fr->width; f.h = fr->height;
        const int64_t ts = fr->best_effort_timestamp != AV_NOPTS_VALUE ? fr->best_effort_timestamp : fr->pts;
        const int64_t st = fmt->streams[vs]->start_time != AV_NOPTS_VALUE ? fmt->streams[vs]->start_time : 0;
        f.t = ts == AV_NOPTS_VALUE ? (f.t < 0 ? 0.0 : f.t + 1.0 / 30.0) : (double)(ts - st) * av_q2d(fmt->streams[vs]->time_base);
        if (f.t < 0) f.t = 0;
        f.px.resize((size_t)f.w * f.h);
        uint8_t* dst[4] = {(uint8_t*)f.px.data(), nullptr, nullptr, nullptr};
        int dst_stride[4] = {f.w * 4, 0, 0, 0};
        sws_scale(sws, fr->data, fr->linesize, 0, fr->height, dst, dst_stride);
        for (auto& c : f.px) c |= 0xFF000000u;
        w = f.w; h = f.h;
        av_frame_unref(fr);
        return true;
    }
};

// звуковая дорожка целиком: int16, первые два канала (или один), своя частота
bool decode_audio(const std::wstring& path, std::vector<int16_t>& out, int& out_ch, int& rate) {
    const std::string p = utf8_path(path);
    AVFormatContext* fmt = nullptr;
    if (avformat_open_input(&fmt, p.c_str(), nullptr, nullptr) < 0) return false;
    bool ok = false;
    AVCodecContext* dec = nullptr;
    SwrContext* swr = nullptr;
    AVFrame* fr = av_frame_alloc();
    AVPacket* pkt = av_packet_alloc();
    const AVCodec* codec = nullptr;
    int as = -1;
    if (avformat_find_stream_info(fmt, nullptr) >= 0)
        as = av_find_best_stream(fmt, AVMEDIA_TYPE_AUDIO, -1, -1, &codec, 0);
    if (as >= 0 && codec && fr && pkt && (dec = avcodec_alloc_context3(codec)) &&
        avcodec_parameters_to_context(dec, fmt->streams[as]->codecpar) >= 0 && avcodec_open2(dec, codec, nullptr) >= 0) {
        const int ch = codec_channels(dec);
        rate = dec->sample_rate;
        if (ch >= 1 && ch <= 8 && rate >= 4000) {
            out_ch = ch >= 2 ? 2 : 1;
#if DC_AV_CH_LAYOUT
            AVChannelLayout ol;
            av_channel_layout_default(&ol, out_ch);
            if (swr_alloc_set_opts2(&swr, &ol, AV_SAMPLE_FMT_S16, rate, &dec->ch_layout, dec->sample_fmt, rate, 0, nullptr) < 0)
                swr = nullptr;
#else
            const int64_t il = dec->channel_layout ? (int64_t)dec->channel_layout : av_get_default_channel_layout(ch);
            swr = swr_alloc_set_opts(nullptr, av_get_default_channel_layout(out_ch), AV_SAMPLE_FMT_S16, rate, il,
                                     dec->sample_fmt, rate, 0, nullptr);
#endif
            if (swr && swr_init(swr) >= 0) {
                bool flushing = false;
                for (;;) {
                    const int r = avcodec_receive_frame(dec, fr);
                    if (r == 0) {
                        const int cap = swr_get_out_samples(swr, fr->nb_samples);
                        const size_t o = out.size();
                        out.resize(o + (size_t)cap * out_ch);
                        uint8_t* dst = (uint8_t*)&out[o];
                        const int got = swr_convert(swr, &dst, cap, (const uint8_t**)fr->extended_data, fr->nb_samples);
                        out.resize(o + (size_t)(got > 0 ? got : 0) * out_ch);
                        av_frame_unref(fr);
                        continue;
                    }
                    if (r != AVERROR(EAGAIN) || flushing) break;
                    if (av_read_frame(fmt, pkt) < 0) { flushing = true; avcodec_send_packet(dec, nullptr); continue; }
                    if (pkt->stream_index == as) avcodec_send_packet(dec, pkt);
                    av_packet_unref(pkt);
                }
                ok = !out.empty();
            }
        }
    }
    if (swr) swr_free(&swr);
    if (pkt) av_packet_free(&pkt);
    if (fr) av_frame_free(&fr);
    if (dec) avcodec_free_context(&dec);
    avformat_close_input(&fmt);
    return ok;
}
