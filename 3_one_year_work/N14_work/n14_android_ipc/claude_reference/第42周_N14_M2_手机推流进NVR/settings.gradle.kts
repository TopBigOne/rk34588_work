pluginManagement {
    repositories {
        google()
        mavenCentral()
        gradlePluginPortal()
    }
}
dependencyResolutionManagement {
    repositories {
        google()
        mavenCentral()
        maven("https://jitpack.io") // RootEncoder（第 42 周起用）
    }
}
rootProject.name = "N14AndroidIpc"
include(":app")
