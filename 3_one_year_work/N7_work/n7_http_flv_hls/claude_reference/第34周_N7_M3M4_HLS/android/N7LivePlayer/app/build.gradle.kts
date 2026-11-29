// AGP 9 自带 Kotlin 支持（built-in Kotlin），不用再加 org.jetbrains.kotlin.android 插件
plugins {
    id("com.android.application")
}

android {
    namespace = "com.tone.n7liveplayer"
    compileSdk = 36
    defaultConfig {
        applicationId = "com.tone.n7liveplayer"
        minSdk = 24
        targetSdk = 36
        versionCode = 1
        versionName = "1.0"
    }
}

dependencies {
    val media3Version = "1.7.1"
    implementation("androidx.media3:media3-exoplayer:$media3Version")     // 里面带 FlvExtractor：HTTP-FLV 走普通的 Progressive 播放
    implementation("androidx.media3:media3-exoplayer-hls:$media3Version") // HLS
}
