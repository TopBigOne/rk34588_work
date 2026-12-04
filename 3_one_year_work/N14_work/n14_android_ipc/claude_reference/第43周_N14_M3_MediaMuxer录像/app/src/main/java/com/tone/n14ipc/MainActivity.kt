package com.tone.n14ipc

import android.Manifest
import android.app.Activity
import android.content.pm.PackageManager
import android.graphics.Color
import android.os.Bundle
import android.os.Handler
import android.os.HandlerThread
import android.os.Looper
import android.util.Log
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.widget.Button
import android.widget.LinearLayout
import android.widget.TextView
import com.tone.n14ipc.camera.CameraController
import com.tone.n14ipc.encoder.EncoderConfig
import com.tone.n14ipc.encoder.H264SurfaceEncoder
import com.tone.n14ipc.pipeline.EncodedFrameFanOut
import com.tone.n14ipc.playback.Mp4Player
import com.tone.n14ipc.sink.AnnexBFileSink
import com.tone.n14ipc.sink.EncodedFrameSink
import com.tone.n14ipc.sink.Mp4MuxerSink
import com.tone.n14ipc.sink.RtmpPushSink
import java.io.File
import java.util.concurrent.ExecutorService
import java.util.concurrent.Executors

// 界面：左边预览，右边按钮和状态。
// 线程：主线程管界面；camera 线程跑 Camera2 回调；encoder 线程跑 MediaCodec 回调（文件写入也在这里）；
// control 线程做开始/停止（停止要等编码器排空，会阻塞，不能放在主线程或 encoder 线程）。
// 编码器按需启动：第一个 sink 加进来时启动并把它的 Surface 加进相机会话，最后一个 sink 拿掉时排空、停止
class MainActivity : Activity() {
    private lateinit var previewView: SurfaceView
    private lateinit var statusText: TextView
    private lateinit var buttonColumn: LinearLayout
    private lateinit var cameraThread: HandlerThread
    private lateinit var encoderThread: HandlerThread
    private lateinit var playerThread: HandlerThread
    private lateinit var playerHandler: Handler
    private lateinit var playbackView: SurfaceView
    private var player: Mp4Player? = null
    private lateinit var cameraHandler: Handler
    private lateinit var encoderHandler: Handler
    private val mainHandler = Handler(Looper.getMainLooper())
    private val controlExecutor: ExecutorService = Executors.newSingleThreadExecutor()

    private var cameraController: CameraController? = null
    private var isPreviewSurfaceReady = false
    @Volatile private var encoder: H264SurfaceEncoder? = null
    private val fanOut = EncodedFrameFanOut()
    @Volatile private var fileSink: AnnexBFileSink? = null
    @Volatile private var rtmpSink: RtmpPushSink? = null
    @Volatile private var mp4Sink: Mp4MuxerSink? = null

    private var lastStatusFrameCount = 0L
    private var lastStatusBytes = 0L
    private var lastStatusTimeMs = 0L

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        buildLayout()
        cameraThread = HandlerThread("camera").apply { start() }
        encoderThread = HandlerThread("encoder").apply { start() }
        cameraHandler = Handler(cameraThread.looper)
        encoderHandler = Handler(encoderThread.looper)
        playerThread = HandlerThread("player").apply { start() }
        playerHandler = Handler(playerThread.looper)
        addButtons()
        if (checkSelfPermission(Manifest.permission.CAMERA) != PackageManager.PERMISSION_GRANTED) {
            requestPermissions(arrayOf(Manifest.permission.CAMERA), kCameraPermissionRequestCode)
        }
    }

    private fun addButtons() {
        addToggleButton("录 .h264（CBR）", "停止录 .h264") { isStarting ->
            if (isStarting) startFileRecording(AppConfig.kCbrMode, "n14_m1_cbr.h264") else stopFileRecording()
        }
        addToggleButton("录 .h264（VBR）", "停止录 .h264") { isStarting ->
            if (isStarting) startFileRecording(AppConfig.kVbrMode, "n14_m1_vbr.h264") else stopFileRecording()
        }
        // 推流和录像可以同时开：共用一个编码器（先开的那个决定码控模式），EncodedFrameFanOut 分给两边
        addToggleButton("推 RTMP 到 Mac", "停止推流") { isStarting -> if (isStarting) startRtmpPush() else stopRtmpPush() }
        addToggleButton("录 MP4", "停止录 MP4") { isStarting -> if (isStarting) startMp4Recording() else stopMp4Recording() }
        addToggleButton("回放 MP4", "停止回放") { isStarting -> if (isStarting) startPlayback() else stopPlayback() }
        addToggleButton("暂停", "继续") { isStarting -> if (isStarting) player?.pause() else player?.play() }
        addToggleButton("后退 5 秒", "后退 5 秒") { _ -> player?.let { it.seekTo(maxOf(0L, it.currentPositionUs - 5_000_000)) } }
        addToggleButton("前进 5 秒", "前进 5 秒") { _ -> player?.let { it.seekTo(it.currentPositionUs + 5_000_000) } }
    }

    override fun onRequestPermissionsResult(requestCode: Int, permissions: Array<out String>, grantResults: IntArray) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        if (grantResults.firstOrNull() == PackageManager.PERMISSION_GRANTED) openCameraIfReady() else showStatus("没有相机权限")
    }

    override fun onResume() {
        super.onResume()
        openCameraIfReady()
        mainHandler.postDelayed(statusRefresher, AppConfig.kStatusRefreshMs)
    }

    // 切后台就停：停掉所有 sink、编码器、相机（不做前台 Service，见计划第 8 节）
    override fun onPause() {
        mainHandler.removeCallbacks(statusRefresher)
        mainHandler.removeCallbacksAndMessages(kAutoActionToken)
        // 等 control 线程把编码器排空、文件关好再关相机（最多约 2 秒，在 ANR 的 5 秒以内）
        controlExecutor.submit { stopAllSinks() }.get()
        cameraController?.close()
        cameraController = null
        resetToggleButtons()
        super.onPause()
    }

    override fun onDestroy() {
        stopPlayback()
        playerThread.quitSafely()
        controlExecutor.shutdown()
        cameraThread.quitSafely()
        encoderThread.quitSafely()
        super.onDestroy()
    }

    // ===== 编码器和 sink 的管理（都在 control 线程里调）=====

    // 加一个 sink；编码器没在跑就先按 bitrateMode 启动它。返回 false = 编码器起不来
    private fun addSinkStartingEncoder(sink: EncodedFrameSink, bitrateMode: Int): Boolean {
        if (encoder == null) {
            // 故障注入：--ei encodeWidth 8192 --ei encodeHeight 8192 配一个编码器不支持的尺寸，看 App 怎么报错（不能崩）
            val config = EncoderConfig(intent.getIntExtra("encodeWidth", AppConfig.kWidth),
                intent.getIntExtra("encodeHeight", AppConfig.kHeight), AppConfig.kBitRateBps, AppConfig.kFrameRate,
                AppConfig.kIFrameIntervalSeconds, bitrateMode)
            val newEncoder = H264SurfaceEncoder(config, fanOut, encoderHandler) { message -> showStatus(message) }
            if (!newEncoder.start()) return false
            encoder = newEncoder
            cameraController?.updateOutputs(listOf(previewView.holder.surface, newEncoder.inputSurface))
            showStatus("编码器 ${newEncoder.codecName}，${newEncoder.actualBitrateModeText}")
        }
        fanOut.addSink(sink)
        encoder?.requestKeyFrame() // 新加进来的 sink 尽快拿到关键帧
        return true
    }

    // 拿掉一个 sink；它是最后一个时先排空编码器，让最后几帧也进到它里面
    private fun removeSinkStoppingEncoder(sink: EncodedFrameSink) {
        if (fanOut.sinkCount == 1) {
            cameraController?.updateOutputs(listOf(previewView.holder.surface))
            encoder?.stopAndDrain()
            encoder = null
        }
        fanOut.removeSink(sink)
    }

    private fun stopAllSinks() {
        fileSink?.let { removeSinkStoppingEncoder(it) }
        fileSink = null
        rtmpSink?.let { removeSinkStoppingEncoder(it) }
        rtmpSink = null
        mp4Sink?.let { removeSinkStoppingEncoder(it) }
        mp4Sink = null
    }

    private fun mp4File() = File(getExternalFilesDir(null), "n14_m3.mp4")

    private fun startMp4Recording() = controlExecutor.execute {
        if (mp4Sink != null) return@execute
        val newSink = Mp4MuxerSink(mp4File())
        if (addSinkStartingEncoder(newSink, AppConfig.kCbrMode)) {
            mp4Sink = newSink
            showStatus("开始录 MP4：${mp4File().absolutePath}")
        } else {
            newSink.close()
        }
    }

    private fun stopMp4Recording() = controlExecutor.execute {
        val sink = mp4Sink ?: return@execute
        removeSinkStoppingEncoder(sink) // 里面会 MediaMuxer.stop()：这时才写 moov
        mp4Sink = null
        showStatus("MP4 录好了：${sink.writtenFrameCount} 帧，${sink.outputFile.length()} 字节")
    }

    private fun startPlayback() {
        if (player != null) return
        val newPlayer = Mp4Player(playbackView.holder.surface, playerHandler) { message -> showStatus(message) }
        if (newPlayer.open(mp4File()) < 0) return
        newPlayer.play()
        player = newPlayer
    }

    private fun stopPlayback() {
        player?.release()
        player = null
    }

    private fun startRtmpPush() = controlExecutor.execute {
        if (rtmpSink != null) return@execute
        val rtmpUrl = intent.getStringExtra("rtmpUrl") ?: AppConfig.kDefaultRtmpUrl
        // 连上的回调在主线程；请求关键帧要碰编码器，转到 control 线程
        val newSink = RtmpPushSink(rtmpUrl, onNeedKeyFrame = { controlExecutor.execute { encoder?.requestKeyFrame() } },
            onStatus = { message -> showStatus(message) })
        if (addSinkStartingEncoder(newSink, AppConfig.kCbrMode)) rtmpSink = newSink else newSink.close()
    }

    private fun stopRtmpPush() = controlExecutor.execute {
        val sink = rtmpSink ?: return@execute
        removeSinkStoppingEncoder(sink)
        rtmpSink = null
        showStatus("推流停了，共发 ${sink.sentFrameCount} 帧")
    }

    private fun startFileRecording(bitrateMode: Int, fileName: String) = controlExecutor.execute {
        if (fileSink != null) return@execute
        val outputFile = File(getExternalFilesDir(null), fileName)
        val newSink = AnnexBFileSink(outputFile)
        if (addSinkStartingEncoder(newSink, bitrateMode)) {
            fileSink = newSink
            showStatus("开始录 ${outputFile.absolutePath}")
        } else {
            newSink.close()
        }
    }

    private fun stopFileRecording() = controlExecutor.execute {
        val sink = fileSink ?: return@execute
        removeSinkStoppingEncoder(sink)
        fileSink = null
        showStatus("录好了：${sink.outputFile.absolutePath}，${sink.writtenFrameCount} 帧，${sink.outputFile.length()} 字节")
    }

    private fun runPlaybackSelfTest() {
        startPlayback()
        val currentPlayer = player ?: return
        mainHandler.postDelayed({ currentPlayer.seekTo(currentPlayer.durationUs / 2) }, 3000)
        mainHandler.postDelayed({ currentPlayer.seekTo(1_000_000) }, 5000)
        mainHandler.postDelayed({ showStatus("回放位置 ${currentPlayer.currentPositionUs / 1000} ms") }, 7000)
    }

    // ===== 界面 =====

    private fun buildLayout() {
        previewView = SurfaceView(this)
        // 预览 Surface 的尺寸要是相机支持的输出尺寸：和编码一样用 1920x1080
        previewView.holder.setFixedSize(AppConfig.kWidth, AppConfig.kHeight)
        previewView.holder.addCallback(object : SurfaceHolder.Callback {
            override fun surfaceCreated(holder: SurfaceHolder) {
                isPreviewSurfaceReady = true
                openCameraIfReady()
            }

            override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {}
            override fun surfaceDestroyed(holder: SurfaceHolder) {
                isPreviewSurfaceReady = false
            }
        })
        statusText = TextView(this).apply { setTextColor(Color.WHITE); textSize = 12f }
        buttonColumn = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(16, 16, 16, 16) }
        buttonColumn.addView(statusText)
        // 回放用的小窗口（在按钮下面）：解码器直接渲染到它的 Surface
        playbackView = SurfaceView(this)
        buttonColumn.addView(playbackView, LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, 270))
        val rootLayout = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            setBackgroundColor(Color.BLACK)
            addView(previewView, LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.MATCH_PARENT, 3f))
            addView(buttonColumn, LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.MATCH_PARENT, 1.2f))
        }
        setContentView(rootLayout)
    }

    private val toggleButtons = mutableListOf<Pair<Button, String>>()

    // 一个按钮两种状态：点一下开始（文字变成 stopText），再点一下停止
    private fun addToggleButton(startText: String, stopText: String, onToggle: (isStarting: Boolean) -> Unit) {
        val button = Button(this).apply { text = startText; isAllCaps = false }
        button.setOnClickListener {
            val isStarting = button.text == startText
            button.text = if (isStarting) stopText else startText
            onToggle(isStarting)
        }
        buttonColumn.addView(button, buttonColumn.childCount - 2) // 按钮放在状态文字和回放窗口上面
        toggleButtons.add(button to startText)
    }

    private fun resetToggleButtons() = toggleButtons.forEach { (button, startText) -> button.text = startText }

    private fun openCameraIfReady() {
        if (cameraController != null || !isPreviewSurfaceReady ||
            checkSelfPermission(Manifest.permission.CAMERA) != PackageManager.PERMISSION_GRANTED) return
        val controller = CameraController(this, cameraHandler) { message -> showStatus(message) }
        val cameraId = controller.findBackCameraId() ?: run { showStatus("没有后置摄像头"); return }
        controller.open(cameraId, listOf(previewView.holder.surface))
        cameraController = controller
        scheduleAutoAction()
    }

    // 给 Mac 上的脚本用：adb shell am start -n com.tone.n14ipc/.MainActivity --es autoAction record_cbr --ei seconds 30
    // autoAction：record_cbr、record_vbr、push、push_and_record、record_mp4、play_mp4；推流地址可以加 --es rtmpUrl rtmp://...
    // 相机打开 1.5 秒后自动开始，seconds 秒后自动停止（人不用碰手机）
    private fun scheduleAutoAction() {
        val autoAction = intent.getStringExtra("autoAction") ?: return
        val seconds = intent.getIntExtra("seconds", 30)
        intent.removeExtra("autoAction") // 只执行一次：回到前台时不再重复
        val startStopPair: Pair<() -> Unit, () -> Unit> = when (autoAction) {
            "record_cbr" -> Pair({ startFileRecording(AppConfig.kCbrMode, "n14_m1_cbr.h264") }, { stopFileRecording() })
            "record_vbr" -> Pair({ startFileRecording(AppConfig.kVbrMode, "n14_m1_vbr.h264") }, { stopFileRecording() })
            "push" -> Pair({ startRtmpPush() }, { stopRtmpPush() })
            "record_mp4" -> Pair({ startMp4Recording() }, { stopMp4Recording() })
            // 回放 + seek 自测：放 3 秒 → 跳到一半 → 放 2 秒 → 跳回 1 秒处 → 放到结束，每次实际落点打到 logcat
            "play_mp4" -> Pair({ runPlaybackSelfTest() }, { stopPlayback() })
            "push_and_record" -> Pair({ startRtmpPush(); startFileRecording(AppConfig.kCbrMode, "n14_m2_while_push.h264") },
                { stopFileRecording(); stopRtmpPush() })
            else -> { showStatus("不认识的 autoAction：$autoAction"); return }
        }
        showStatus("自动执行 $autoAction，$seconds 秒")
        mainHandler.postAtTime({ startStopPair.first() }, kAutoActionToken, android.os.SystemClock.uptimeMillis() + 1500)
        mainHandler.postAtTime({ startStopPair.second() }, kAutoActionToken,
            android.os.SystemClock.uptimeMillis() + 1500 + seconds * 1000L)
    }

    private fun showStatus(message: String) {
        Log.i(kStatusTag, message)
        mainHandler.post { statusText.text = message }
    }

    // 每秒刷新一次：帧数、关键帧数、最近 1 秒的码率和帧率（同时打到 logcat，Mac 上 adb logcat -s N14Status 能看）
    private val statusRefresher = object : Runnable {
        override fun run() {
            val nowMs = System.currentTimeMillis()
            if (encoder != null && lastStatusTimeMs > 0) {
                val seconds = (nowMs - lastStatusTimeMs) / 1000.0
                val kbps = (fanOut.totalBytes - lastStatusBytes) * 8 / 1000.0 / seconds
                val fps = (fanOut.frameCount - lastStatusFrameCount) / seconds
                val line = "帧 ${fanOut.frameCount}（关键帧 ${fanOut.keyFrameCount}），%.1f fps，%.0f kbps，sink %d 个"
                    .format(fps, kbps, fanOut.sinkCount)
                Log.i(kStatusTag, line)
                statusText.text = line
            }
            lastStatusTimeMs = nowMs
            lastStatusFrameCount = fanOut.frameCount
            lastStatusBytes = fanOut.totalBytes
            mainHandler.postDelayed(this, AppConfig.kStatusRefreshMs)
        }
    }

    companion object {
        private const val kStatusTag = "N14Status"
        private const val kCameraPermissionRequestCode = 1
        private val kAutoActionToken = Any()
    }
}
