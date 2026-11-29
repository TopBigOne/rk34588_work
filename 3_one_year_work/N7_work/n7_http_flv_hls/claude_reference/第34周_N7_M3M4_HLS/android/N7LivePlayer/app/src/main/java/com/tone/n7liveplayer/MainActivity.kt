package com.tone.n7liveplayer

import android.app.Activity
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.view.SurfaceView
import android.widget.Button
import android.widget.EditText
import android.widget.TextView
import androidx.annotation.OptIn
import androidx.media3.common.C
import androidx.media3.common.MediaItem
import androidx.media3.common.PlaybackException
import androidx.media3.common.Player
import androidx.media3.common.util.UnstableApi
import androidx.media3.exoplayer.DefaultLoadControl
import androidx.media3.exoplayer.ExoPlayer
import androidx.media3.exoplayer.hls.HlsMediaSource
import androidx.media3.exoplayer.source.MediaSource
import androidx.media3.exoplayer.source.ProgressiveMediaSource
import androidx.media3.datasource.DefaultHttpDataSource

// M4：ExoPlayer 播板子的 HLS（/hls/live.m3u8）和 HTTP-FLV（/live.flv），各看一次延迟
@OptIn(UnstableApi::class)
class MainActivity : Activity() {
    private var player: ExoPlayer? = null
    private lateinit var statusText: TextView
    private val statusHandler = Handler(Looper.getMainLooper())
    private var currentProtocolName = ""

    private val statusUpdater = object : Runnable {
        override fun run() {
            showStatus()
            statusHandler.postDelayed(this, 500)
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_main)
        statusText = findViewById(R.id.statusText)
        val hostInput = findViewById<EditText>(R.id.hostInput)
        findViewById<Button>(R.id.playHlsButton).setOnClickListener {
            startPlayback("HLS", buildHlsSource("http://${hostInput.text}:8080/hls/live.m3u8"))
        }
        findViewById<Button>(R.id.playFlvButton).setOnClickListener {
            startPlayback("HTTP-FLV", buildFlvSource("http://${hostInput.text}:8080/live.flv"))
        }
    }

    private fun buildHlsSource(playlistUrl: String): MediaSource =
        HlsMediaSource.Factory(DefaultHttpDataSource.Factory()).createMediaSource(MediaItem.fromUri(playlistUrl))

    // HTTP-FLV 就是一个"永远下载不完"的 .flv 文件：Progressive + 默认解析器（里面有 FlvExtractor）
    private fun buildFlvSource(streamUrl: String): MediaSource =
        ProgressiveMediaSource.Factory(DefaultHttpDataSource.Factory()).createMediaSource(MediaItem.fromUri(streamUrl))

    private fun startPlayback(protocolName: String, mediaSource: MediaSource) {
        releasePlayer()
        currentProtocolName = protocolName
        // 默认缓冲策略要先攒够 2.5 秒才开播；HTTP-FLV 想低延迟就把"开播前要攒多少"调小（这里 HLS 也用同一套，便于对比）
        val loadControl = DefaultLoadControl.Builder()
            .setBufferDurationsMs(1000, 5000, 250, 500)
            .build()
        val newPlayer = ExoPlayer.Builder(this).setLoadControl(loadControl).build()
        newPlayer.setVideoSurfaceView(findViewById<SurfaceView>(R.id.videoSurface))
        newPlayer.addListener(object : Player.Listener {
            override fun onPlayerError(error: PlaybackException) {
                statusText.text = "出错：${error.errorCodeName} ${error.message}"
            }
        })
        newPlayer.setMediaSource(mediaSource)
        newPlayer.playWhenReady = true
        newPlayer.prepare()
        player = newPlayer
        statusHandler.removeCallbacks(statusUpdater)
        statusHandler.post(statusUpdater)
    }

    private fun showStatus() {
        val currentPlayer = player ?: return
        // currentLiveOffset：手机现在的时间 - 正在播的这一帧的 PROGRAM-DATE-TIME，只有 HLS 有。
        // 要求手机和板子的时钟对得上（都连网自动对时）；HTTP-FLV 没有墙上时间，这里拿不到，用网页（board_clock.js）那套测
        val liveOffsetMs = currentPlayer.currentLiveOffset
        val liveOffsetText = if (liveOffsetMs == C.TIME_UNSET) "拿不到" else "$liveOffsetMs ms"
        statusText.text = "$currentProtocolName  状态 ${currentPlayer.playbackState}  " +
            "缓冲 ${currentPlayer.totalBufferedDuration} ms\n离直播点（HLS 才有）：$liveOffsetText"
    }

    private fun releasePlayer() {
        statusHandler.removeCallbacks(statusUpdater)
        player?.release()
        player = null
    }

    override fun onStop() {
        super.onStop()
        releasePlayer()
    }
}
