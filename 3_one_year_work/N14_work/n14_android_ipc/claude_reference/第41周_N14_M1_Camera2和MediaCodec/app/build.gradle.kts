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
    }
}

dependencies {
    testImplementation("junit:junit:4.13.2")
}
