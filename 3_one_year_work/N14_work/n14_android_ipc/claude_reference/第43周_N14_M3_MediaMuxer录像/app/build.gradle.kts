// AGP 9 自带 Kotlin 支持（built-in Kotlin），不用再加 org.jetbrains.kotlin.android 插件
plugins {
    id("com.android.application")
}

android {
    namespace = "com.tone.n14ipc"
    compileSdk = 36
    defaultConfig {
        applicationId = "com.tone.n14ipc"
        minSdk = 26 // MediaCodec.Callback 是 API 21、MediaMuxer 是 API 18；26 起 Camera2 在各机型上比较稳（推断）
        targetSdk = 36
        versionCode = 1
        versionName = "1.0"
    }
    testOptions {
        // JVM 单测里用到 android.* 类时（例如 MediaCodec.BufferInfo）不抛 “Method ... not mocked”，返回默认值
        unitTests.isReturnDefaultValues = true
        // RTMP 集成测试（推一段文件到 SRS）默认跳过；gradle testDebugUnitTest -Pn14RtmpTestUrl=rtmp://127.0.0.1:1935/live/jvm
        unitTests.all { test ->
            test.systemProperty("n14.rtmpTestUrl", project.findProperty("n14RtmpTestUrl") ?: "")
            test.systemProperty("n14.testH264Path", project.findProperty("n14TestH264Path")
                ?: "/Users/dev/Documents/AV/rk_test_data/aaa.264")
            test.systemProperty("n14.pushSeconds", project.findProperty("n14PushSeconds") ?: "10")
        }
    }
}

dependencies {
    // RootEncoder 只用它的 RTMP 客户端模块：送我们自己编好的 H.264（2026-11-29 读 2.8.2 源码确认：
    // RtmpClient.setVideoInfo(sps, pps, null) + sendVideo(ByteBuffer, MediaCodec.BufferInfo)）
    implementation("com.github.pedroSG94.RootEncoder:rtmp:2.8.2")
    testImplementation("junit:junit:4.13.2")
    // RootEncoder 的连接回调走 Dispatchers.Main，JVM 单测里要用 setMain 换掉
    testImplementation("org.jetbrains.kotlinx:kotlinx-coroutines-test:1.11.0")
}
