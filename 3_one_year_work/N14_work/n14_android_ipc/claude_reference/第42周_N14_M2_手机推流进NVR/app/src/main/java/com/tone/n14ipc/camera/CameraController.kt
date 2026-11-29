package com.tone.n14ipc.camera

import android.annotation.SuppressLint
import android.content.Context
import android.hardware.camera2.CameraCaptureSession
import android.hardware.camera2.CameraCharacteristics
import android.hardware.camera2.CameraDevice
import android.hardware.camera2.CameraManager
import android.hardware.camera2.CaptureRequest
import android.os.Handler
import android.util.Log
import android.util.Range
import android.view.Surface
import com.tone.n14ipc.AppConfig

// Camera2：开后置摄像头，按给的 Surface 列表建会话（预览 + 编码器输入），发重复请求让相机一直出帧。
// 所有回调都在 cameraHandler 的线程里。和 V4L2 对照：openCamera ≈ open + S_FMT，会话的输出 Surface ≈ REQBUFS 的 buffer 队列，
// setRepeatingRequest ≈ STREAMON；不同的是 buffer 在相机和 Surface 消费者之间流转，我们不用 QBUF/DQBUF
class CameraController(
    context: Context,
    private val cameraHandler: Handler,
    private val onCameraError: (String) -> Unit,
) {
    private val cameraManager = context.getSystemService(Context.CAMERA_SERVICE) as CameraManager
    private var cameraDevice: CameraDevice? = null
    private var captureSession: CameraCaptureSession? = null
    private var pendingOutputSurfaces: List<Surface> = emptyList()

    fun findBackCameraId(): String? = cameraManager.cameraIdList.firstOrNull { cameraId ->
        cameraManager.getCameraCharacteristics(cameraId).get(CameraCharacteristics.LENS_FACING) ==
            CameraCharacteristics.LENS_FACING_BACK
    }

    // 调用前要有 CAMERA 权限（MainActivity 检查过）
    @SuppressLint("MissingPermission")
    fun open(cameraId: String, outputSurfaces: List<Surface>) {
        pendingOutputSurfaces = outputSurfaces
        cameraManager.openCamera(cameraId, object : CameraDevice.StateCallback() {
            override fun onOpened(camera: CameraDevice) {
                cameraDevice = camera
                createSession(pendingOutputSurfaces)
            }

            // 相机被别的 App 抢走（M3 故障注入）
            override fun onDisconnected(camera: CameraDevice) {
                camera.close()
                cameraDevice = null
                onCameraError("相机断开了（被别的 App 占用？）")
            }

            override fun onError(camera: CameraDevice, error: Int) {
                camera.close()
                cameraDevice = null
                onCameraError("相机出错：$error（${describeCameraError(error)}）")
            }
        }, cameraHandler)
    }

    // 换一组输出（开始/停止编码时）：会话的输出在创建时就定死了，只能关掉旧会话重建
    fun updateOutputs(outputSurfaces: List<Surface>) {
        pendingOutputSurfaces = outputSurfaces
        cameraHandler.post { createSession(outputSurfaces) }
    }

    @Suppress("DEPRECATION") // createCaptureSession(List<Surface>, ...) 在 API 30 标了过时，但 minSdk 26 用它最简单
    private fun createSession(outputSurfaces: List<Surface>) {
        val camera = cameraDevice ?: return
        captureSession?.close()
        captureSession = null
        camera.createCaptureSession(outputSurfaces, object : CameraCaptureSession.StateCallback() {
            override fun onConfigured(session: CameraCaptureSession) {
                captureSession = session
                // TEMPLATE_RECORD：录像用的默认参数（帧率稳定优先）；固定 30 fps，让编码器的帧率设置名副其实
                val request = camera.createCaptureRequest(CameraDevice.TEMPLATE_RECORD).apply {
                    outputSurfaces.forEach { addTarget(it) }
                    set(CaptureRequest.CONTROL_AE_TARGET_FPS_RANGE, Range(AppConfig.kFrameRate, AppConfig.kFrameRate))
                }
                session.setRepeatingRequest(request.build(), null, cameraHandler)
                Log.i(kTag, "会话建好了，${outputSurfaces.size} 个输出")
            }

            override fun onConfigureFailed(session: CameraCaptureSession) {
                onCameraError("会话配置失败（Surface 尺寸相机不支持？）")
            }
        }, cameraHandler)
    }

    fun close() {
        captureSession?.close()
        captureSession = null
        cameraDevice?.close()
        cameraDevice = null
    }

    companion object {
        private const val kTag = "CameraController"

        private fun describeCameraError(error: Int): String = when (error) {
            CameraDevice.StateCallback.ERROR_CAMERA_IN_USE -> "已被占用"
            CameraDevice.StateCallback.ERROR_MAX_CAMERAS_IN_USE -> "同时打开的相机太多"
            CameraDevice.StateCallback.ERROR_CAMERA_DISABLED -> "被策略禁用"
            CameraDevice.StateCallback.ERROR_CAMERA_DEVICE -> "相机设备故障"
            CameraDevice.StateCallback.ERROR_CAMERA_SERVICE -> "相机服务故障"
            else -> "未知"
        }
    }
}
